#define _GNU_SOURCE
#include "pluginscreen.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/futex.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "pluginrun.h"
#include "plugins.h"
#include "src/system/audio/audio.h"
#include "src/system/core/logging.h"
#include "src/system/core/utils.h"

#define PROGRAM_MEMORY (40 * 1024 * 1024) // of its own; the shared pictures are not in it
#define LEAVE_MS 2000					  // from being asked to being killed
#define SILENT_MS 8000					  // without an answer it is taken for hung
#define PING_MS 2000
#define DRY_MS 3000		 // no sound for this long, and the card is given back
#define QUIET_MS 200	 // for this long, and the next sound is a new beginning
#define CHUNK_FRAMES 512 // handed to the card at once

typedef struct {
	char id[PLUGIN_ID_SIZE], argument[512];
	pluginscreen_look_t look;
	pluginscreen_ops_t ops;
	unsigned run;
} job_t;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t gone = PTHREAD_COND_INITIALIZER;
static pthread_mutex_t one_at_a_time = PTHREAD_MUTEX_INITIALIZER; // the link thread, all of it
static unsigned runs, live; // the number of the one that runs, 0: none
static int link_fd = -1;
static bool leaving, awake;
static screenlink_memory_t *memory; // while it runs or its picture is on the screen
static size_t memory_size;
static bool memory_shown; // the screen may be reading it
static uint32_t front;	  // the picture on the screen
static uint32_t shown;	  // its number, 0: none yet
static screenlink_message_t writing;
static bool writing_wanted;

static long now_ms(void) {
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (long)(t.tv_sec * 1000 + t.tv_nsec / 1000000);
}

static uint32_t now_us(void) {
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint32_t)((uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u);
}

// Both sides sleep on a number in the shared memory that the other one moves.
static void number_wait(volatile uint32_t *number, uint32_t seen, int ms) {
	struct timespec most = {ms / 1000, (long)(ms % 1000) * 1000000L};
	syscall(SYS_futex, number, FUTEX_WAIT, seen, &most, NULL, 0);
}

static void number_moved(volatile uint32_t *number) { syscall(SYS_futex, number, FUTEX_WAKE, 1, NULL, NULL, 0); }

// ---------------------------------------------------------------------------
// the memory both see
// ---------------------------------------------------------------------------

static int shared_file(size_t size) {
	int fd = -1;
#ifdef SYS_memfd_create
	fd = (int)syscall(SYS_memfd_create, "sonix-plugin", 0u);
#elif defined(__mips__)
	fd = (int)syscall(4354, "sonix-plugin", 0u); // the toolchain's headers are older than the kernel
#endif
	for (int i = 0; fd < 0 && i < 2; i++) {
		char path[] = "/dev/shm/sonix-plugin-XXXXXX", other[] = "/tmp/sonix-plugin-XXXXXX";
		char *name = i ? other : path;
		fd = mkstemp(name);
		if (fd >= 0)
			unlink(name);
	}
	// Pages of it exist once something is written to them, and not before.
	if (fd >= 0 && ftruncate(fd, (off_t)size)) {
		close(fd);
		fd = -1;
	}
	return fd;
}

static screenlink_memory_t *memory_make(const pluginscreen_look_t *look, int *fd, size_t *size) {
	size_t page = 4096, picture = (size_t)look->width * (size_t)look->height * 2;
	size_t sound_at = page, text_at = sound_at + SCREENLINK_SOUND_FRAMES * 4, pictures_at = text_at + SCREENLINK_TEXT_BYTES;
	*size = pictures_at + picture * SCREENLINK_PICTURES;
	*fd = shared_file(*size);
	void *at = *fd >= 0 ? mmap(NULL, *size, PROT_READ | PROT_WRITE, MAP_SHARED, *fd, 0) : MAP_FAILED;
	if (at == MAP_FAILED) {
		fprintf(stderr, "plugins: no memory for a screen (%zu bytes): %s\n", *size, strerror(errno));
		if (*fd >= 0)
			close(*fd);
		return NULL;
	}
	screenlink_memory_t *made = at;
	made->version = SCREENLINK_VERSION;
	made->bytes = (uint32_t)*size;
	made->width = (uint32_t)look->width;
	made->height = (uint32_t)look->height;
	made->sound_at = (uint32_t)sound_at;
	made->text_at = (uint32_t)text_at;
	made->pictures_at = (uint32_t)pictures_at;
	made->dark = look->dark;
	made->text_size = (uint32_t)look->text_size;
	made->background = look->background;
	made->surface = look->surface;
	made->text = look->text;
	made->dim = look->dim;
	made->accent = look->accent;
	made->on_accent = look->on_accent;
	snprintf(made->language, sizeof(made->language), "%s", plugins_language());
	// The program draws into 0 first, the middle one is 1, the screen has 2.
	made->middle = 1;
	return made;
}

const uint16_t *pluginscreen_picture(screenlink_area_t *changed) {
	*changed = (screenlink_area_t){0, 0, 0, 0};
	pthread_mutex_lock(&lock);
	screenlink_memory_t *from = memory;
	const uint16_t *picture = NULL;
	if (from) {
		size_t bytes = (size_t)from->width * from->height * 2;
		if (__atomic_load_n(&from->middle, __ATOMIC_ACQUIRE) & SCREENLINK_FRESH) {
			uint32_t taken = __atomic_exchange_n(&from->middle, front, __ATOMIC_ACQ_REL) & 3u;
			front = taken < SCREENLINK_PICTURES ? taken : 0;
			uint32_t number = from->number[front];
			int x1 = 0, y1 = 0, x2 = (int)from->width, y2 = (int)from->height;
			if (shown && number - shown <= SCREENLINK_CHANGED && number != shown) {
				int l = x2, t = y2, r = 0, b = 0;
				for (uint32_t n = shown + 1; n != number + 1; n++) {
					screenlink_area_t one = from->changed[n % SCREENLINK_CHANGED];
					l = one.x < l ? one.x : l;
					t = one.y < t ? one.y : t;
					r = one.x + one.w > r ? one.x + one.w : r;
					b = one.y + one.h > b ? one.y + one.h : b;
				}
				x1 = l > 0 ? l : 0;
				y1 = t > 0 ? t : 0;
				x2 = r < x2 ? r : x2;
				y2 = b < y2 ? b : y2;
			}
			if (x2 > x1 && y2 > y1)
				*changed = (screenlink_area_t){(int16_t)x1, (int16_t)y1, (int16_t)(x2 - x1), (int16_t)(y2 - y1)};
			shown = number ? number : 1;
			memory_shown = true;
		}
		if (shown)
			picture = (const uint16_t *)((const uint8_t *)from + from->pictures_at + bytes * front);
	}
	pthread_mutex_unlock(&lock);
	return picture;
}

// Lock held.
static void memory_drop(void) {
	if (memory)
		munmap(memory, memory_size);
	memory = NULL;
	memory_shown = false;
	shown = 0;
}

void pluginscreen_forget(void) {
	pthread_mutex_lock(&lock);
	memory_shown = false;
	if (!live)
		memory_drop();
	pthread_mutex_unlock(&lock);
}

// ---------------------------------------------------------------------------
// talking to it
// ---------------------------------------------------------------------------

static void say(const screenlink_message_t *what, size_t size) {
	pthread_mutex_lock(&lock);
	if (link_fd >= 0 && send(link_fd, what, size, MSG_DONTWAIT | MSG_NOSIGNAL) < 0 && errno == EAGAIN)
		printf("plugins: the program does not read what it is told\n");
	pthread_mutex_unlock(&lock);
}

static void say_kind(uint16_t kind, int a, int b) {
	screenlink_message_t message = {.kind = kind, .a = a, .b = b};
	say(&message, SCREENLINK_HEAD);
}

void pluginscreen_touch(const screenlink_contact_t *at, int count) {
	screenlink_message_t message = {.kind = SCREENLINK_TOUCH};
	count = count > SCREENLINK_CONTACTS ? SCREENLINK_CONTACTS : count;
	message.count = (uint16_t)count;
	if (count > 0)
		memcpy(message.at, at, (size_t)count * sizeof(*at));
	say(&message, SCREENLINK_HEAD + (size_t)count * sizeof(*at));
}

void pluginscreen_key(int key) { say_kind(SCREENLINK_KEY, key, 0); }
void pluginscreen_pad(uint32_t held, int pads) { say_kind(SCREENLINK_PAD, (int)held, pads); }
static bool hidden;
void pluginscreen_seen(bool seen) {
	hidden = !seen;
	say_kind(seen ? SCREENLINK_SHOW : SCREENLINK_HIDE, 0, 0);
}

bool pluginscreen_writing(screenlink_message_t *what, uint8_t **to) {
	pthread_mutex_lock(&lock);
	bool wanted = writing_wanted && memory;
	if (wanted) {
		*what = writing;
		*to = (uint8_t *)memory + memory->text_at;
		writing_wanted = false;
	}
	pthread_mutex_unlock(&lock);
	return wanted;
}

void pluginscreen_written(int width, int height) { say_kind(SCREENLINK_WRITTEN, width, height); }

// ---------------------------------------------------------------------------
// its sound
// ---------------------------------------------------------------------------

typedef struct {
	screenlink_memory_t *of;
	int rate, buffer_ms;
	volatile bool over;
	volatile bool silent; // what is not to be heard any more: the program is leaving
	pthread_t thread;
	bool started;
} sound_t;

// How much of what was taken has been heard: all but what the card still holds, less
// the silence that was put after it.
static void clock_set(screenlink_memory_t *of, uint32_t taken, int held) {
	uint32_t turn = of->clock_turn;
	__atomic_store_n(&of->clock_turn, turn + 1, __ATOMIC_RELEASE);
	__sync_synchronize();
	of->sound_heard = taken - (held > 0 ? (uint32_t)held : 0);
	of->sound_heard_at = now_us();
	__sync_synchronize();
	__atomic_store_n(&of->clock_turn, turn + 2, __ATOMIC_RELEASE);
}

static volatile bool sounds;
bool pluginscreen_sounds(void) { return sounds; }

static void *sound_main(void *user) {
	sound_t *sound = user;
	screenlink_memory_t *of = sound->of;
	const int16_t *ring = (const int16_t *)((const uint8_t *)of + of->sound_at);
	static const int16_t nothing[CHUNK_FRAMES * 2];
	const int margin = sound->rate / 60; // the card is not let to run drier than this
	bool open = false, refused = false;
	bool begins = true; // it was silent: what sounds next has the card, whoever has it now
	long dry_since = now_ms(), try_again = 0;
	int silence = 0; // frames of it at the end of what the card holds
	uint32_t virtual_at = now_us();
	thread_be_realtime("plugin sound", 10);

	while (!sound->over) {
		uint32_t put = __atomic_load_n(&of->sound_put, __ATOMIC_ACQUIRE), taken = of->sound_taken;
		uint32_t ready = put - taken, skip = of->sound_skip - taken;
		if (ready > SCREENLINK_SOUND_FRAMES)
			ready = 0; // it writes nonsense
		if (skip && skip <= ready) {
			__atomic_store_n(&of->sound_taken, taken + skip, __ATOMIC_RELEASE);
			number_moved(&of->sound_taken);
			continue;
		}
		if (of->sound_hold)
			ready = 0;
		if (!ready) {
			int held = open ? audio_external_delay() : 0;
			if (open)
				clock_set(of, taken, held - silence);
			if (open && now_ms() - dry_since > DRY_MS) {
				audio_external_end();
				open = false;
				silence = 0;
			}
			if (!open && now_ms() - dry_since > QUIET_MS) {
				begins = true;
				refused = false;
				try_again = 0;
			}
			sounds = open && now_ms() - dry_since < QUIET_MS;
			if (open && held <= margin) { // a pause of the program's is silence, not a crackle
				silence = (held < silence ? held : silence) + sound->rate / 100;
				if (!audio_external_write(nothing, sound->rate / 100 < CHUNK_FRAMES ? sound->rate / 100 : CHUNK_FRAMES))
					usleep(10000); // the card has a trouble of its own
			} else
				number_wait(&of->sound_put, put, open ? 1000 * (held - margin) / sound->rate + 1 : 100);
			virtual_at = now_us();
			continue;
		}
		dry_since = now_ms();
		if (!open && now_ms() >= try_again) {
			if (begins && audio_get_status() == AUDIO_STATUS_PLAYING)
				audio_pause(); // the track keeps its place
			open = audio_external_begin_yielding(sound->rate, 2, 16, sound->buffer_ms);
			silence = 0;
			if (!open && !refused) {
				fprintf(stderr, "plugins: no sound for the program\n");
				if (begins)
					say_kind(SCREENLINK_MUTE, 1, 0);
			}
			refused = !open;
			begins = false;
			try_again = now_ms() + 3000;
			virtual_at = now_us();
		}
		uint32_t at = taken % SCREENLINK_SOUND_FRAMES, count = ready;
		if (count > CHUNK_FRAMES)
			count = CHUNK_FRAMES;
		if (count > SCREENLINK_SOUND_FRAMES - at)
			count = SCREENLINK_SOUND_FRAMES - at;
		int held = 0;
		if (open) {
			if (!audio_external_write(sound->silent ? nothing : ring + at * 2, (int)count))
				usleep(10000); // what cannot be played is gone all the same
			held = audio_external_delay();
			silence = 0;
		} else {
			// Nowhere to play it. It still takes its time, which is what the program
			// goes by.
			virtual_at += (uint32_t)((uint64_t)count * 1000000u / (uint32_t)sound->rate);
			int32_t early = (int32_t)(virtual_at - now_us());
			if (early > 0)
				usleep((useconds_t)early);
			else if (early < -200000)
				virtual_at = now_us();
		}
		sounds = open;
		__atomic_store_n(&of->sound_taken, taken + count, __ATOMIC_RELEASE);
		clock_set(of, taken + count, held);
		number_moved(&of->sound_taken);
		if (open && audio_external_wanted()) {
			audio_external_end();
			open = false;
			try_again = now_ms() + 3000;
			say_kind(SCREENLINK_MUTE, 0, 0);
		}
	}
	sounds = false;
	if (open)
		audio_external_end();
	return NULL;
}

static void sound_start(sound_t *sound, screenlink_memory_t *of, int rate, int buffer_ms) {
	if (sound->started || rate < 8000 || rate > 96000)
		return;
	*sound = (sound_t){.of = of, .rate = rate, .buffer_ms = buffer_ms < 20 ? 20 : buffer_ms > 1000 ? 1000 : buffer_ms};
	sound->started = pthread_create(&sound->thread, NULL, sound_main, sound) == 0;
}

// ---------------------------------------------------------------------------
// the program
// ---------------------------------------------------------------------------

static pid_t program_start(const char *path, const char *argument, char *const env[], const char *folder, int socket, int shared) {
	pid_t pid = fork();
	if (pid != 0)
		return pid;
	// Only async-signal-safe calls between here and the program.
	logging_child_stdio();
	setpgid(0, 0);
	signal(SIGPIPE, SIG_DFL);
	struct rlimit most = {PROGRAM_MEMORY, PROGRAM_MEMORY}, core = {0, 0};
#ifndef __mips__
	if (getenv("SONIX_PLUGIN_NO_LIMIT")) // the player's own programs in qemu, which wants more for itself
		most.rlim_cur = most.rlim_max = RLIM_INFINITY;
#endif
	setrlimit(RLIMIT_DATA, &most);
	setrlimit(RLIMIT_CORE, &core);
	if (setpriority(PRIO_PROCESS, 0, 2)) { // behind the interface, before the background
	}
	// When memory runs out, this and not the player.
	int score = open("/proc/self/oom_score_adj", O_WRONLY);
	if (score >= 0) {
		if (write(score, "800", 3) < 0) {
		}
		close(score);
	}
	// To their places by way of numbers that are neither's place.
	int a = fcntl(socket, F_DUPFD, 10), b = fcntl(shared, F_DUPFD, 10);
	int empty = open("/dev/null", O_RDONLY);
	if (a < 0 || b < 0 || empty < 0 || dup2(empty, STDIN_FILENO) < 0 || dup2(a, SCREENLINK_SOCKET) < 0 || dup2(b, SCREENLINK_MEMORY) < 0 || chdir(folder))
		_exit(126);
	close(a);
	close(b);
	if (empty > SCREENLINK_MEMORY)
		close(empty);
	char *const argv[] = {(char *)path, (char *)argument, NULL};
	execve(path, argv, env);
	_exit(127);
}

static bool still_wanted(void) {
	pthread_mutex_lock(&lock);
	bool wanted = !leaving;
	pthread_mutex_unlock(&lock);
	return wanted;
}

// Until it is gone, or has to be: what it says is passed on. How it went.
static bool listen_to(const job_t *job, int fd, pid_t pid, screenlink_memory_t *shared) {
	sound_t sound = {.of = shared};
	long heard = now_ms(), pinged = heard, asked = 0;
	bool hung = false, said_hello = false;
	while (!hung) {
		struct pollfd on = {.fd = fd, .events = POLLIN};
		int ready = poll(&on, 1, 100);
		long now = now_ms();
		if (!still_wanted()) {
			sound.silent = true;
			if (!asked)
				asked = now;
			if (now - asked > LEAVE_MS) {
				printf("plugins: %s does not leave\n", job->id);
				break;
			}
		} else if (now - heard > SILENT_MS) {
			fprintf(stderr, "plugins: %s does not answer\n", job->id);
			hung = true;
			break;
		}
		if (now - pinged > PING_MS) {
			pinged = now;
			say_kind(SCREENLINK_PING, 0, 0);
		}
		if (ready <= 0)
			continue;
		screenlink_message_t message;
		memset(&message, 0, SCREENLINK_HEAD);
		ssize_t got = recv(fd, &message, sizeof(message) - 1, MSG_DONTWAIT);
		if (got == 0 || (got < 0 && errno != EAGAIN && errno != EINTR))
			break; // it closed its end: it is on its way out
		if (got < SCREENLINK_HEAD)
			continue;
		((char *)&message)[got] = '\0';
		heard = now;
		switch (message.kind) {
		case SCREENLINK_HELLO:
			if (message.a > 0)
				sound_start(&sound, shared, message.a, message.b);
			said_hello = true;
			break;
		case SCREENLINK_PICTURE:
			job->ops.picture();
			break;
		case SCREENLINK_WRITE:
			pthread_mutex_lock(&lock);
			writing = message;
			writing_wanted = true;
			pthread_mutex_unlock(&lock);
			job->ops.write();
			break;
		case SCREENLINK_AWAKE:
			awake = message.a != 0;
			break;
		case SCREENLINK_SAY:
			job->ops.say(message.text);
			break;
		default:
			break;
		}
	}
	sound.silent = true;

	// It closed the socket or had its time; a moment to be gone by itself.
	int status = 0;
	pid_t left = 0;
	for (int i = 0; !hung && i < 50 && (left = waitpid(pid, &status, WNOHANG)) == 0; i++)
		usleep(20000);
	kill(-pid, SIGKILL);
	if (left != pid)
		while ((left = waitpid(pid, &status, 0)) < 0 && errno == EINTR) {
		}
	sound.over = true;
	if (sound.started) {
		number_moved(&shared->sound_put);
		pthread_join(sound.thread, NULL);
	}
	if (!still_wanted())
		return true;
	bool well = !hung && said_hello && WIFEXITED(status) && WEXITSTATUS(status) == 0;
	if (!well)
		fprintf(stderr, "plugins: %s: the program with the screen %s %d\n", job->id, hung ? "hung" : WIFEXITED(status) ? "ended with" : "was ended by signal", WIFEXITED(status) ? WEXITSTATUS(status) : WTERMSIG(status));
	return well;
}

static pluginscreen_end_t run(const job_t *job) {
	char path[700], folder[600];
	pluginrun_env_t env;
	if (!plugins_screen_program(job->id, path, sizeof(path), folder, sizeof(folder)) || !pluginrun_env(job->id, folder, &env)) {
		plugin_t plugin;
		return plugins_at(plugins_slot(job->id), &plugin) && plugin.damaged ? PLUGINSCREEN_DAMAGED : PLUGINSCREEN_NOT_HERE;
	}
	pluginscreen_end_t how = PLUGINSCREEN_FAILED;
	int pair[2] = {-1, -1}, shared_fd = -1;
	size_t size = 0;
	screenlink_memory_t *shared = memory_make(&job->look, &shared_fd, &size);
	if (shared && socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, pair) == 0) {
		pthread_mutex_lock(&lock);
		memory_drop(); // of the one before, if its picture was still up
		memory = shared;
		memory_size = size;
		front = 2;
		shown = 0;
		writing_wanted = false;
		awake = false;
		bool wanted = !leaving;
		pthread_mutex_unlock(&lock);
		pid_t pid = wanted ? program_start(path, job->argument, env.list, folder, pair[1], shared_fd) : -1;
		close(pair[1]);
		if (pid > 0) {
			setpgid(pid, pid);
			pthread_mutex_lock(&lock);
			link_fd = pair[0];
			bool late = leaving; // it was asked to leave before there was anyone to ask
			pthread_mutex_unlock(&lock);
			if (late)
				say_kind(SCREENLINK_QUIT, 0, 0);
			if (listen_to(job, pair[0], pid, shared))
				how = PLUGINSCREEN_LEFT;
			pthread_mutex_lock(&lock);
			link_fd = -1;
			pthread_mutex_unlock(&lock);
		} else if (!wanted)
			how = PLUGINSCREEN_LEFT;
		close(pair[0]);
	} else if (shared)
		munmap(shared, size);
	if (shared_fd >= 0)
		close(shared_fd);
	return how;
}

static void *link_main(void *user) {
	job_t *job = user;
	pthread_mutex_lock(&one_at_a_time);
	pthread_mutex_lock(&lock);
	bool wanted = runs == job->run;
	if (wanted) {
		live = job->run;
		leaving = false;
	}
	pthread_mutex_unlock(&lock);
	pluginscreen_end_t how = wanted ? run(job) : PLUGINSCREEN_LEFT;
	pthread_mutex_lock(&lock);
	live = 0;
	awake = false;
	if (!memory_shown)
		memory_drop();
	pthread_cond_broadcast(&gone);
	pthread_mutex_unlock(&lock);
	pthread_mutex_unlock(&one_at_a_time);
	job->ops.ended(how, job->run);
	free(job);
	return NULL;
}

unsigned pluginscreen_start(const char *id, const char *argument, const pluginscreen_look_t *look, const pluginscreen_ops_t *ops) {
	static bool told;
	if (!told) {
		plugins_on_stop("", pluginscreen_stop);
		told = true;
	}
	pluginscreen_leave();
	job_t *job = calloc(1, sizeof(*job));
	if (!job)
		return 0;
	snprintf(job->id, sizeof(job->id), "%s", id);
	snprintf(job->argument, sizeof(job->argument), "%s", argument);
	job->look = *look;
	job->ops = *ops;
	pthread_mutex_lock(&lock);
	if (++runs == 0)
		runs++;
	unsigned number = job->run = runs;
	pthread_mutex_unlock(&lock);
	pthread_t thread;
	if (pthread_create(&thread, NULL, link_main, job)) {
		free(job);
		return 0;
	}
	pthread_detach(thread);
	return number;
}

void pluginscreen_leave(void) {
	pthread_mutex_lock(&lock);
	if (++runs == 0) // nor the one that is only about to start
		runs++;
	bool ask = live && !leaving;
	leaving = true;
	pthread_mutex_unlock(&lock);
	if (ask)
		say_kind(SCREENLINK_QUIT, 0, 0);
}

void pluginscreen_stop(void) {
	pluginscreen_leave();
	pthread_mutex_lock(&lock);
	while (live)
		pthread_cond_wait(&gone, &lock);
	pthread_mutex_unlock(&lock);
}

bool pluginscreen_running(void) {
	pthread_mutex_lock(&lock);
	bool is = live != 0;
	pthread_mutex_unlock(&lock);
	return is;
}

bool pluginscreen_awake(void) { return awake && !hidden && pluginscreen_running(); }
