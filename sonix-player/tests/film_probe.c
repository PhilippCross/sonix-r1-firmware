// A player for one: runs the video plugin's program as the player does, looks at every
// picture and listens to every sound, and tells how well they go together.
//
//   SONIX_CARD=<folder> SONIX_DATA=<folder> film_probe [qemu-mipsel -L <root>] video_play FILM
//       [-t seconds] [-s sound's delay after the card, ms] [-w w h fps] [-p prefix] [seconds:what ...]
//
// `what`: next, prev, play, quit, hide, show, shot, down.X.Y, up. The film is one of
// tests/film_make.c. For each piece of the time between two of these it prints how many
// pictures there were of how many, and by how much each came before (-) or after (+) its
// sound: the mean, the least and the most, in milliseconds.
#include "src/system/plugins/screenlink.h"

#include <fcntl.h>
#include <linux/futex.h>
#include <math.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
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

#define W 480
#define H 800
#define BEEPS 4000

static screenlink_memory_t *memory;
static int fd, rate, buffer_ms;
static volatile bool over;
static int film_w = 480, film_h = 272, fps = 24;

static struct {
	double at; // seconds, when it is heard
} beep[BEEPS];
static volatile int beeps;
static volatile double dry; // seconds there was nothing though the film ran
static double sound_first; // after the last jump

static double now(void) {
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static void moved(volatile uint32_t *number) { syscall(SYS_futex, number, FUTEX_WAKE, 1, NULL, NULL, 0); }

static void clock_set(uint32_t heard) {
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	uint32_t turn = memory->clock_turn;
	__atomic_store_n(&memory->clock_turn, turn + 1, __ATOMIC_SEQ_CST);
	memory->sound_heard = heard;
	memory->sound_heard_at = (uint32_t)((uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u);
	__atomic_store_n(&memory->clock_turn, turn + 2, __ATOMIC_SEQ_CST);
}

// The card: it holds buffer_ms and plays them in their time.
static void *card(void *unused) {
	(void)unused;
	const int16_t *ring = (const int16_t *)((const uint8_t *)memory + memory->sound_at);
	double ends = now(); // when what it holds is over
	int quiet = 1 << 30;
	while (!over) {
		uint32_t put = __atomic_load_n(&memory->sound_put, __ATOMIC_ACQUIRE), taken = memory->sound_taken, skip = memory->sound_skip - taken;
		if (skip && skip <= put - taken) {
			__atomic_store_n(&memory->sound_taken, taken + skip, __ATOMIC_RELEASE);
			moved(&memory->sound_taken);
			sound_first = 0;
			continue;
		}
		double t = now();
		int held = ends > t ? (int)((ends - t) * rate) : 0, ready = memory->sound_hold ? 0 : (int)(put - taken), most = rate * buffer_ms / 1000 - held;
		int count = ready < most ? ready : most;
		count = count > 512 ? 512 : count;
		if (count <= 0 || (count < 256 && ready > count)) {
			clock_set(taken - (uint32_t)held);
			usleep(1000);
			continue;
		}
		if (ends < t) {
			if (t - ends < 0.5)
				dry += t - ends;
			ends = t;
		}
		if (!sound_first)
			sound_first = ends;
		for (int i = 0; i < count; i++) {
			int s = ring[2 * ((taken + (uint32_t)i) % SCREENLINK_SOUND_FRAMES)];
			if (abs(s) < 3000)
				quiet++;
			else {
				if (quiet > rate / 4 && beeps < BEEPS)
					beep[beeps++].at = ends + (double)i / rate;
				quiet = 0;
			}
		}
		ends += (double)count / rate;
		__atomic_store_n(&memory->sound_taken, taken + (uint32_t)count, __ATOMIC_RELEASE);
		clock_set(taken + (uint32_t)count - (uint32_t)((ends - now()) * rate));
		moved(&memory->sound_taken);
	}
	return NULL;
}

static uint16_t point(const uint16_t *picture, double x, double y) { // of the film's, lying with its top to the right
	double scale = 800.0 / film_w < 480.0 / film_h ? 800.0 / film_w : 480.0 / film_h, w = film_w * scale, h = film_h * scale;
	int px = (int)((800 - w) / 2 + x * scale), py = (int)((480 - h) / 2 + y * scale);
	return picture[px * W + (W - 1 - py)];
}

static int number_on(const uint16_t *picture) {
	int box = film_w / 20, n = 0;
	for (int bit = 0; bit < 16; bit++)
		n |= ((point(picture, 2 * box + bit * box + box / 2, film_h * 3 / 10) >> 5 & 63) > 32) << bit;
	return n;
}

static void shot(const uint16_t *picture, const char *prefix, int number) {
	char name[300];
	snprintf(name, sizeof(name), "%s%d.ppm", prefix, number);
	FILE *file = fopen(name, "wb");
	fprintf(file, "P6 %d %d 255\n", W, H);
	for (int i = 0; i < W * H; i++) {
		uint8_t c[3] = {(uint8_t)(picture[i] >> 11 << 3), (uint8_t)((picture[i] >> 5 & 63) << 2), (uint8_t)((picture[i] & 31) << 3)};
		fwrite(c, 3, 1, file);
	}
	fclose(file);
}

static void say(int kind, int a, int count, int x, int y) {
	screenlink_message_t message = {.kind = (uint16_t)kind, .count = (uint16_t)count, .a = a};
	message.at[0] = (screenlink_contact_t){(int16_t)x, (int16_t)y, 1};
	send(fd, &message, SCREENLINK_HEAD + (size_t)count * sizeof(message.at[0]), MSG_NOSIGNAL);
}

// All of one piece: who came when.
static struct {
	int n;
	double at;
} seen[200000];
static int seen_count, seen_from, beeps_from;
static double piece_at;

static void piece_end(const char *name) {
	int first = seen_from, count = seen_count - first, jumps = 0, skipped = 0;
	double sum = 0, least = 1e9, most = -1e9;
	int known = 0;
	for (int i = first; i < seen_count; i++) {
		int step = i > first ? seen[i].n - seen[i - 1].n : 1;
		jumps += step < 0 || step > fps;
		skipped += step > 1 && step <= fps ? step - 1 : 0;
		// The beep nearest to it is of a whole second: which one, the picture's own number says.
		double best = 1e9;
		for (int k = beeps_from; k < beeps; k++) {
			double sound_time = seen[i].at - beep[k].at, film_time = (double)seen[i].n / fps;
			double off = sound_time - (film_time - floor(film_time)); // by this much later than its sound
			off -= round(off);
			if (fabs(seen[i].at - beep[k].at) < 1.2 && fabs(off) < fabs(best))
				best = off;
		}
		if (best > 1e8)
			continue;
		sum += best;
		known++;
		least = best < least ? best : least;
		most = best > most ? best : most;

	}

	// The first picture and the first sound after a jump belong together.
	double lag = 0, lag_most = 0;
	int lags = 0, origin = first;
	for (int i = first + 1; i < seen_count; i++)
		if (seen[i].n < seen[i - 1].n || (i == first + 1 && seen[i].n - seen[first].n > fps))
			origin = i;
	for (int i = origin; i < seen_count && sound_first > piece_at; i++) {
		if (seen[i].at < sound_first)
			continue;
		double by = seen[i].at - sound_first - (double)(seen[i].n - seen[origin].n) / fps;
		lag += by;
		lags++;
		lag_most = by > lag_most ? by : lag_most;
	}
	double wait = count ? seen[first].at - piece_at : 0;
	printf("%-10s %5d pictures, %d left out, %d jumps; first after %.0f ms, sound after %.0f ms; %+.1f ms (%+.1f to %+.1f); dry %.0f ms; behind %.0f ms, at most %.0f\n", name, count, skipped, jumps, 1000 * wait, sound_first > piece_at ? 1000 * (sound_first - piece_at) : 0.0, known ? 1000 * sum / known : 0.0, known ? 1000 * least : 0.0, known ? 1000 * most : 0.0, 1000 * dry, lags ? 1000 * lag / lags : 0.0, 1000 * lag_most);
	seen_from = seen_count;
	beeps_from = beeps;
	piece_at = now();
	dry = 0;
}

int main(int argc, char **argv) {
	double length = 10;
	const char *prefix = "/tmp/film-", *program[16] = {0};
	char *does[64];
	int programs = 0, doing = 0, does_count = 0, shots = 0;
	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "-t"))
			length = atof(argv[++i]);
		else if (!strcmp(argv[i], "-p"))
			prefix = argv[++i];
		else if (!strcmp(argv[i], "-w"))
			film_w = atoi(argv[i + 1]), film_h = atoi(argv[i + 2]), fps = atoi(argv[i + 3]), i += 3;
		else if (argv[i][0] >= '0' && argv[i][0] <= '9' && strchr(argv[i], ':'))
			does[does_count++] = argv[i];
		else
			program[programs++] = argv[i];
	}
	size_t sound_at = 4096, text_at = sound_at + SCREENLINK_SOUND_FRAMES * 4, pictures_at = text_at + SCREENLINK_TEXT_BYTES, size = pictures_at + W * H * 2 * SCREENLINK_PICTURES;
	int shared = memfd_create("film", 0), pair[2];
	if (shared < 0 || ftruncate(shared, (off_t)size) || socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, pair))
		return 1;
	memory = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, shared, 0);
	*memory = (screenlink_memory_t){.version = SCREENLINK_VERSION, .bytes = (uint32_t)size, .width = W, .height = H, .pictures_at = (uint32_t)pictures_at, .sound_at = (uint32_t)sound_at, .text_at = (uint32_t)text_at, .dark = 1, .background = 0x101418, .surface = 0x182428, .text = 0xffffff, .dim = 0xa0a8b0, .accent = 0x2f7093, .on_accent = 0xffffff, .language = "ru", .middle = 1};
	double started = now();
	pid_t pid = fork();
	if (!pid) {
		int a = fcntl(pair[1], F_DUPFD, 10), b = fcntl(shared, F_DUPFD, 10);
		dup2(a, SCREENLINK_SOCKET);
		dup2(b, SCREENLINK_MEMORY);
		execvp(program[0], (char *const *)program);
		_exit(127);
	}
	close(pair[1]);
	fd = pair[0];
	pthread_t thread;
	bool card_runs = false, first = true;
	uint32_t front = 2;
	double hello = 0;
	piece_at = started;
	char piece[64] = "start";
	while (now() - started < length + 5) {
		struct pollfd on = {.fd = fd, .events = POLLIN};
		if (doing < does_count && now() - started > atof(does[doing])) {
			char *what = strchr(does[doing++], ':') + 1;
			int x, y;
			if (!strcmp(what, "shot"))
				shot((uint16_t *)((uint8_t *)memory + pictures_at) + front * W * H, prefix, shots++);
			else if (sscanf(what, "down.%d.%d", &x, &y) == 2)
				say(SCREENLINK_TOUCH, 0, 1, x, y);
			else if (!strcmp(what, "up")) {
				piece_end(piece);
				snprintf(piece, sizeof(piece), "touched");
				say(SCREENLINK_TOUCH, 0, 0, 0, 0);
			} else {
				piece_end(piece);
				snprintf(piece, sizeof(piece), "%s", what);
				say(!strcmp(what, "quit") ? SCREENLINK_QUIT : !strcmp(what, "hide") ? SCREENLINK_HIDE : !strcmp(what, "show") ? SCREENLINK_SHOW : SCREENLINK_KEY, !strcmp(what, "next") ? SCREENLINK_KEY_NEXT : !strcmp(what, "prev") ? SCREENLINK_KEY_PREV : SCREENLINK_KEY_PLAY, 0, 0, 0);
			}
		}
		if (now() - started > length && first) {
			first = false;
			piece_end(piece);
			say(SCREENLINK_QUIT, 0, 0, 0, 0);
		}
		if (poll(&on, 1, 2) <= 0)
			continue;
		screenlink_message_t message;
		ssize_t got = recv(fd, &message, sizeof(message) - 1, 0);
		if (got <= 0)
			break;
		if (message.kind == SCREENLINK_HELLO) {
			hello = now() - started;
			rate = message.a, buffer_ms = message.b;
			if (rate && !card_runs)
				card_runs = !pthread_create(&thread, NULL, card, NULL);
		} else if (message.kind == SCREENLINK_WRITE) {
			((char *)&message)[got] = '\0';
			int length_ = (int)strlen(message.text), w = length_ * message.a / 2 + 8, h = message.a * 5 / 4; // a grey bar will do
			w = w > message.b ? message.b : w;
			memset((uint8_t *)memory + text_at, 110, (size_t)(w * h));
			screenlink_message_t back = {.kind = SCREENLINK_WRITTEN, .a = w, .b = h};
			send(fd, &back, SCREENLINK_HEAD, MSG_NOSIGNAL);
		} else if (message.kind == SCREENLINK_SAY) {
			((char *)&message)[got] = '\0';
			printf("says: %s\n", message.text);
		} else if (message.kind == SCREENLINK_PICTURE && memory->middle & SCREENLINK_FRESH) {
			front = __atomic_exchange_n(&memory->middle, front, __ATOMIC_ACQ_REL) & 3u;
			int n = number_on((uint16_t *)((uint8_t *)memory + pictures_at) + front * W * H);
			if (seen_count < 200000 && (seen_count == seen_from || seen[seen_count - 1].n != n)) {
				seen[seen_count].n = n;
				seen[seen_count++].at = now();
			}
		}
	}
	over = true;
	int status = 0;
	struct rusage used;
	double asked = now();
	wait4(pid, &status, 0, &used);
	printf("hello after %.0f ms, %d a second, %d ms; left with %d in %.0f ms; processor %.2f s, memory %ld KB\n", 1000 * hello, rate, buffer_ms, WIFEXITED(status) ? WEXITSTATUS(status) : -WTERMSIG(status), 1000 * (now() - asked), (double)used.ru_utime.tv_sec + (double)used.ru_utime.tv_usec / 1e6 + (double)used.ru_stime.tv_sec, used.ru_maxrss);
	return 0;
}
