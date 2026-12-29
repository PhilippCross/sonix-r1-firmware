#ifdef SONIX_ZVUK

#include "zvukwave.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "src/system/core/utils.h"
#include "src/system/streaming/zvukwaveset.h"

// See zvukwave.h.

// Two tracks are five minutes or more: time for a request, its retries and the
// first track's file.
#define REFILL_AT 2

static const int RETRY_SECS[] = {5, 10, 20, 40, 60};
#define RETRY_STEPS ((int)(sizeof(RETRY_SECS) / sizeof(RETRY_SECS[0])))

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t asked = PTHREAD_COND_INITIALIZER;
static bool running, in_flight, wanted, worker_started;
// Which wave a request belongs to: one of the wave before has no business with
// this one, neither its tracks nor its failure.
static unsigned serial;
static char wave_options[ZVUKWAVE_OPTIONS_MAX];
static zvukwave_batch_cb batch_cb;
static int strikes;
static long next_try_ms;

static long monotonic_ms(void) {
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	return (long)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

// Call with `lock` held.
static void failed_locked(const char *why) {
	int pause = RETRY_SECS[strikes < RETRY_STEPS ? strikes : RETRY_STEPS - 1];
	strikes++;
	next_try_ms = monotonic_ms() + pause * 1000L;
	in_flight = false;
	fprintf(stderr, "zvuk: wave: no new tracks (%s), asking again in %d s\n", why, pause);
}

static void *worker_main(void *arg) {
	(void)arg;
	thread_be_low_priority("zvuk wave");
	for (;;) {
		char options[ZVUKWAVE_OPTIONS_MAX];
		pthread_mutex_lock(&lock);
		while (!wanted) {
			pthread_cond_wait(&asked, &lock);
		}
		wanted = false;
		unsigned mine = serial;
		snprintf(options, sizeof(options), "%s", wave_options);
		pthread_mutex_unlock(&lock);

		zvuk_track_t *tracks = calloc(ZVUKWAVE_BATCH, sizeof(*tracks));
		int got = tracks ? zvuk_wave_tracks(options, tracks, ZVUKWAVE_BATCH) : -1;

		pthread_mutex_lock(&lock);
		bool still = running && serial == mine;
		if (still && got <= 0) {
			failed_locked(got < 0 ? zvuk_last_error() : "an empty batch");
		}
		zvukwave_batch_cb cb = batch_cb;
		pthread_mutex_unlock(&lock);
		if (still && got > 0) {
			cb(tracks, got); // in_flight stays up until zvukwave_batch_done()
		}
		free(tracks);
	}
	return NULL;
}

void zvukwave_begin(const char *options, zvukwave_batch_cb batch) {
	pthread_mutex_lock(&lock);
	serial++;
	running = true;
	in_flight = wanted = false;
	strikes = 0;
	next_try_ms = 0;
	batch_cb = batch;
	snprintf(wave_options, sizeof(wave_options), "%s", options);
	pthread_mutex_unlock(&lock);
}

void zvukwave_end(void) {
	pthread_mutex_lock(&lock);
	serial++;
	running = in_flight = wanted = false;
	pthread_mutex_unlock(&lock);
}

void zvukwave_watch(int remaining) {
	pthread_mutex_lock(&lock);
	if (running && !in_flight && remaining <= REFILL_AT && monotonic_ms() >= next_try_ms) {
		if (!worker_started) {
			pthread_t thread;
			pthread_attr_t attr;
			pthread_attr_init(&attr);
			pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
			pthread_attr_setstacksize(&attr, 256 * 1024); // TLS, as the page's worker
			worker_started = pthread_create(&thread, &attr, worker_main, NULL) == 0;
			pthread_attr_destroy(&attr);
		}
		if (worker_started) {
			in_flight = wanted = true;
			pthread_cond_signal(&asked);
			printf("zvuk: wave: %d left after this one, asking for more\n", remaining);
		} else {
			failed_locked("no thread");
		}
	}
	pthread_mutex_unlock(&lock);
}

void zvukwave_batch_done(int added) {
	pthread_mutex_lock(&lock);
	if (running && in_flight) {
		if (added > 0) {
			in_flight = false;
			strikes = 0;
		} else {
			failed_locked("nothing the queue does not have");
		}
	}
	pthread_mutex_unlock(&lock);
	printf("zvuk: wave: %d tracks added to the queue\n", added);
}

bool zvukwave_requesting(void) {
	pthread_mutex_lock(&lock);
	bool r = running && in_flight;
	pthread_mutex_unlock(&lock);
	return r;
}

#endif /* SONIX_ZVUK */
