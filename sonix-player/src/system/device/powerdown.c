// Switching off and restarting: power_shutdown() and power_restart() of power.h.
// On its own so that tests/power_down_test.c can take it down a stuck card.

#include "power.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/reboot.h>
#include <time.h>
#include <unistd.h>

#include "src/system/audio/audio.h"
#include "src/system/device/chargescreen.h"
#include "src/system/device/clock.h"
#include "src/system/device/recoveryprep.h"
#include "src/system/device/system.h"
#include "src/system/device/usb.h"
#include "src/system/playback/device_state.h"
#include "src/system/remote/dlna.h"
#include "src/system/streaming/podcastcache.h"
#include "src/system/streaming/provider.h"
#include "src/system/streaming/radio.h"

// ---------------------------------------------------------------------------
// The way down
//
// Off and restart are one road with two ends. It runs on the interface thread
// and takes as long as the card does -- a cache of a thousand files to delete,
// a library check to stop, a file system to write out -- so:
//
//   - the panel goes dark first. What follows would otherwise be a frozen page,
//     which reads as a swipe that did nothing.
//   - a guard stands beside it from the very start. A card that stops answering
//     holds this thread for ever, and the device would stay on, dark, until the
//     battery ran out. Every step passed is a sign of life; without one for
//     DOWN_STEP_MAX_S the guard asks init by itself, and init's own time after
//     that is DOWN_INIT_MAX_S, whoever asked.
//   - every step says in the log when it was over, which is the only way to
//     learn what a slow shutdown was slow at.
// ---------------------------------------------------------------------------

static bool g_going_down;

bool power_going_down(void) { return g_going_down; }

#ifdef HOST_BUILD

power_host_asked_t power_host_asked;

// The build machine stays up, and its files stay where they are.
static void go_down(bool restart) {
	power_host_asked = restart ? POWER_HOST_ASKED_RESTART : POWER_HOST_ASKED_OFF;
	printf("power: (host build) would %s\n", restart ? "restart" : "power off");
	fflush(stdout);
}

#else

#define DOWN_STEP_MAX_S 30
#define DOWN_INIT_MAX_S 8

static atomic_uint g_down_steps;   // passed so far
static atomic_bool g_down_handed;  // init has been asked
static atomic_bool g_down_to_boot; // the way down ends in a start: a restart, or the charging screen
static uint32_t g_down_since;

static uint32_t boottime_ms(void) {
	struct timespec ts;
	clock_gettime(CLOCK_BOOTTIME, &ts);
	return (uint32_t)((uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u);
}

static void down_step(const char *what) {
	atomic_fetch_add(&g_down_steps, 1);
	printf("power: down: %s, %u ms\n", what, boottime_ms() - g_down_since);
}

// Asks init to take the machine down. Once: the interface thread gets here at
// the end of its road, the guard when that thread does not.
//
// The guard comes with `quiet`: the thread it stands in for may be stuck with
// the log or the settings locked, and either would hold the guard as well.
static void down_ask_init(bool restart, bool quiet) {
	if (atomic_exchange(&g_down_handed, true)) {
		return;
	}
	bool to_boot = restart;
	if (!restart) {
		// With the cable in, off is the charging screen, as on the stock player:
		// the device restarts into it (chargescreen.h) rather than powering down.
		bool cable = usb_vbus_present();
		to_boot = cable && (quiet ? chargescreen_mark(CHARGESCREEN_MARK_REQUESTED) : chargescreen_request());
		if (!to_boot) {
			chargescreen_mark(CHARGESCREEN_MARK_NONE);
		}
	}
	atomic_store(&g_down_to_boot, to_boot);
	if (!quiet) {
		printf("power: %s\n", restart ? "restarting" : to_boot ? "restarting into the charging screen" : "powering off");
		fflush(NULL);
	}

	// Through init, whose shutdown hooks stop the daemons and unmount what is
	// left; and with USB attached the raw system call leaves the PMIC to start
	// the device straight back up.
	int rc = system(to_boot ? "reboot" : "poweroff");
	(void)rc;
}

static void *down_guard_thread(void *arg) {
	bool restart = arg != NULL;
	unsigned seen = atomic_load(&g_down_steps);
	for (int still = 0; still < DOWN_STEP_MAX_S && !atomic_load(&g_down_handed);) {
		sleep(1);
		unsigned now = atomic_load(&g_down_steps);
		still = now == seen ? still + 1 : 0;
		seen = now;
	}
	down_ask_init(restart, true);
	sleep(DOWN_INIT_MAX_S);

	// Last resort if init never got there.
	reboot(atomic_load(&g_down_to_boot) ? RB_AUTOBOOT : RB_POWER_OFF);
	return NULL;
}

static void go_down(bool restart) {
	g_going_down = true;
	g_down_since = boottime_ms();
	pthread_t guard;
	if (pthread_create(&guard, NULL, down_guard_thread, restart ? &g_going_down : NULL) == 0) {
		pthread_detach(guard);
	} else {
		fprintf(stderr, "power: no thread to guard the way down\n");
	}

	power_screen_off();
	down_step("screen off");

	// Where the music had got to, before anything else stops. The player's own
	// poll writes this only every thirty seconds while playing and on a change
	// of state, so without this flush a power-off loses up to that much -- and a
	// position seeked to while paused, which changes no state at all, would
	// never be written.
	device_state_remember_flush();

	// And then the sound, or a dark player goes on playing for as long as the
	// rest takes. A pause, not a stop: the position stays readable for whoever
	// writes it down once more on the way (card_databases_detach).
	if (audio_get_status() == AUDIO_STATUS_PLAYING) {
		audio_pause();
	}
	down_step("position saved");

	// The time goes into the RTC before anything else, exactly as the stock
	// player does on its way out: whatever the clock has learned since it was
	// last set is otherwise lost the moment the power goes.
	clock_shutdown();

	// The radio database is on the card: close it so its journal is tidied
	// away before the power goes, rather than left for the next boot to find.
	radio_store_close();
	down_step("clock and radio");

	// Streamed and downloaded tracks are transient and must not survive a
	// power cycle: without this the hidden folders carry a gigabyte of files
	// the user never put there and will not listen to again.
	stream_provider_clear_on_exit_all();
	down_step("streaming caches");
	podcastcache_clear_on_exit();
	dlna_clear_on_exit();
	down_step("podcast and DLNA caches");

	// The charger back on before the power goes: the driver keeps that bit
	// across a shutdown -- mp2731_shutdown writes it from the property it has
	// stored -- and a device put away at its charge limit would meet the next
	// cable with a charger that does nothing.
	if (!restart) {
		power_charging_release();
	}

	// Last, after everything above that writes to the card: a library check
	// running in the background is stopped, the databases closed and the card
	// unmounted.
	storage_release_for_shutdown();
	down_step("card released");
	sync();
	down_step("written out");

	down_ask_init(restart, false);
	sleep(DOWN_INIT_MAX_S);

	// The guard is about to say the same; this is for a player that had none.
	reboot(atomic_load(&g_down_to_boot) ? RB_AUTOBOOT : RB_POWER_OFF);
}

#endif

void power_shutdown(void) {
	if (recovery_prep_active())
		return;
	go_down(false);
}

void power_restart(void) {
	if (recovery_prep_active())
		return;
	go_down(true);
}
