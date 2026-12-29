// The way down to off and to a restart (src/system/device/powerdown.c), the
// device's branch: every module it calls, init, the raw system call and the
// time are replaced below. Nothing on the machine is touched.
// cc -std=gnu11 -Wall -Wextra -Werror -I. -Ilvgl tests/power_down_test.c -pthread -o /tmp/power_down_test
//
// Each case runs in a process of its own, since the way down has no way back:
// it ends in the raw reboot(), which here writes down what it was given.
#include <assert.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/reboot.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#ifdef HOST_BUILD
#error Exercise the device branch with intercepted operations
#endif

static unsigned fake_sleep(unsigned seconds);
static int fake_system(const char *command);
static int fake_reboot(int command);
static void fake_sync(void);
#define sleep fake_sleep
#define system fake_system
#define reboot fake_reboot
#define sync fake_sync
#include "src/system/device/powerdown.c"
#undef sleep
#undef system
#undef reboot
#undef sync

#define SECOND_US 4000 // a second of the code under test

// What happened, in order, shared with the parent.
static struct trail {
	pthread_mutex_t lock;
	char text[1024];
	int raw;
	bool raw_by_guard;
} *trail;
static pthread_t interface_thread;

static void did(const char *fmt, ...) {
	pthread_mutex_lock(&trail->lock);
	size_t used = strlen(trail->text);
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(trail->text + used, sizeof(trail->text) - used, fmt, ap);
	va_end(ap);
	pthread_mutex_unlock(&trail->lock);
}

static bool cable, mark_fails, recovery, playing;
static const char *stuck_at; // this step never ends, with the log's lock held
static int slow_s;			 // every step takes this long

static void step(const char *name) {
	did("%s ", name);
	if (slow_s)
		fake_sleep((unsigned)slow_s);
	if (stuck_at && strcmp(stuck_at, name) == 0) {
		flockfile(stdout);
		flockfile(stderr);
		for (;;)
			pause();
	}
}

static unsigned fake_sleep(unsigned seconds) {
	usleep(seconds * SECOND_US);
	return 0;
}
static int fake_system(const char *command) {
	did("init:%s%s ", command, pthread_equal(pthread_self(), interface_thread) ? "" : "(guard)");
	return 0;
}
static int fake_reboot(int command) {
	trail->raw = command;
	trail->raw_by_guard = !pthread_equal(pthread_self(), interface_thread);
	_exit(0);
}
static void fake_sync(void) { step("sync"); }

bool recovery_prep_active(void) { return recovery; }
void power_screen_off(void) { step("dark"); }
void power_charging_release(void) { step("charger"); }
void device_state_remember_flush(void) { step("position"); }
audio_status_t audio_get_status(void) { return playing ? AUDIO_STATUS_PLAYING : AUDIO_STATUS_STOPPED; }
void audio_pause(void) { step("pause"); }
void clock_shutdown(void) { step("clock"); }
void radio_store_close(void) { step("radio"); }
void stream_provider_clear_on_exit_all(void) { step("streams"); }
void podcastcache_clear_on_exit(void) { step("podcasts"); }
void dlna_clear_on_exit(void) { step("dlna"); }
void storage_release_for_shutdown(void) { step("card"); }
bool usb_vbus_present(void) { return cable; }
bool chargescreen_mark(int mark) {
	did("mark:%d ", mark);
	return !mark_fails;
}
bool chargescreen_request(void) {
	did("request ");
	return !mark_fails;
}

static void expect(const char *name, bool restart, const char *want, int raw) {
	memset(trail->text, 0, sizeof(trail->text));
	trail->raw = -1;
	fflush(NULL);
	pid_t pid = fork();
	assert(pid >= 0);
	if (pid == 0) {
		interface_thread = pthread_self();
		alarm(20);
		if (!freopen("/dev/null", "w", stdout) || !freopen("/dev/null", "w", stderr))
			_exit(3);
		restart ? power_restart() : power_shutdown();
		_exit(power_going_down() ? 2 : 0); // came back
	}
	int status;
	assert(waitpid(pid, &status, 0) == pid);
	if (!WIFEXITED(status) || WEXITSTATUS(status) != 0 || strcmp(trail->text, want) != 0 || trail->raw != raw) {
		printf("FAIL %s: status %d, raw %d (want %d)\n  got  %s\n  want %s\n", name, status, trail->raw, raw, trail->text, want);
		exit(1);
	}
	printf("PASS %s\n", name);
}

#define SAVED "position clock radio streams podcasts dlna "

int main(void) {
	trail = mmap(NULL, sizeof(*trail), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	assert(trail != MAP_FAILED);
	pthread_mutexattr_t shared;
	pthread_mutexattr_init(&shared);
	pthread_mutexattr_setpshared(&shared, PTHREAD_PROCESS_SHARED);
	pthread_mutex_init(&trail->lock, &shared);

	expect("off: the screen first, init last", false, "dark " SAVED "charger card sync mark:0 init:poweroff ", RB_POWER_OFF);
	expect("restart: the same way, no charging screen", true, "dark " SAVED "card sync init:reboot ", RB_AUTOBOOT);
	playing = true;
	expect("off while playing: silent once the position is kept", false, "dark position pause clock radio streams podcasts dlna charger card sync mark:0 init:poweroff ", RB_POWER_OFF);
	playing = false;

	cable = true;
	expect("off on the cable: the charging screen", false, "dark " SAVED "charger card sync request init:reboot ", RB_AUTOBOOT);
	expect("restart on the cable: the player, not the charging screen", true, "dark " SAVED "card sync init:reboot ", RB_AUTOBOOT);
	mark_fails = true;
	expect("off on the cable, no mark: off", false, "dark " SAVED "charger card sync request mark:0 init:poweroff ", RB_POWER_OFF);
	mark_fails = false;
	cable = false;

	stuck_at = "streams";
	expect("off, stuck on a cache: the guard asks init", false, "dark position clock radio streams mark:0 init:poweroff(guard) ", RB_POWER_OFF);
	assert(trail->raw_by_guard);
	cable = true;
	expect("off on the cable, stuck: the charging screen all the same", false, "dark position clock radio streams mark:2 init:reboot(guard) ", RB_AUTOBOOT);
	cable = false;
	stuck_at = "card";
	expect("restart, stuck on the card: a restart", true, "dark " SAVED "card init:reboot(guard) ", RB_AUTOBOOT);
	assert(trail->raw_by_guard);
	stuck_at = "dark";
	expect("off, stuck on the very first step", false, "dark mark:0 init:poweroff(guard) ", RB_POWER_OFF);
	stuck_at = NULL;

	slow_s = DOWN_STEP_MAX_S / 5; // a slow card, over a minute in all, is not a stuck one
	expect("off, slow: left to finish", false, "dark " SAVED "charger card sync mark:0 init:poweroff ", RB_POWER_OFF);
	slow_s = 0;

	recovery = true;
	expect("a recovery being prepared: nothing at all", false, "", -1);
	expect("and no restart either", true, "", -1);
	return 0;
}
