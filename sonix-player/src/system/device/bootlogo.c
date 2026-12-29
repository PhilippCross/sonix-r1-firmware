#include "bootlogo.h"

#include "src/system/core/run.h"
#include "src/system/core/utils.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// See bootlogo.h for where these numbers come from -- they are the stock
// firmware's own, read out of its init script and its binary, not guesses.
#define MTD_DEVICE "/dev/mtd5"
#define MARKER_OFFSET "0x20000"
#define MARKER_LENGTH 7 // "theme:N"

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static volatile bool worker_running;
static volatile int pending_theme; // what the worker should write

int bootlogo_current(void) {
	if (access(MTD_DEVICE, R_OK) != 0) {
		return 0;
	}

	// The stock player's own nanddump command. Its stdout is read straight
	// through a pipe: the stock player sent it to a temp file in /tmp and read
	// that back. Only the first page matters, and of it only the marker.
	char length[16];
	snprintf(length, sizeof(length), "%d", MARKER_LENGTH);
	const char *const argv[] = {"nanddump", "-q", "-s", MARKER_OFFSET, "-l", length, MTD_DEVICE, "-a", NULL};
	char buf[MARKER_LENGTH + 1] = {0};
	if (run_program(argv, NULL, 0, buf, sizeof(buf), true) != 0) {
		return 0;
	}
	size_t got = strlen(buf);

	if (got < MARKER_LENGTH || strncmp(buf, "theme:", 6) != 0) {
		return 0;
	}
	if (buf[6] == '1') {
		return 1;
	}
	if (buf[6] == '2') {
		return 2;
	}
	return 0;
}

static void *write_main(void *arg) {
	(void)arg;
	thread_be_background("boot logo");

	for (;;) {
		int want = pending_theme;

		// Already right: nothing is written. A theme switched back and forth
		// must not cost an erase cycle each time.
		if (bootlogo_current() == want) {
			break;
		}

		const char *const erase[] = {"flash_erase", "-q", MTD_DEVICE, MARKER_OFFSET, "1", NULL};
		if (run_argv(erase) != 0) {
			fprintf(stderr, "bootlogo: flash_erase failed\n");
			break;
		}

		// The stock player's own nandwrite command, fed the seven bytes of the
		// marker on its stdin; -p pads the rest of the page. (The stock command
		// line was `printf %-256s | nandwrite ...` with the marker padded to 256
		// columns by the C format, and the shell dropped that padding again when
		// it split the words: the same seven bytes are what landed.)
		char marker[32];
		int marker_len = snprintf(marker, sizeof(marker), "theme:%d", want);
		const char *const write_argv[] = {"nandwrite", "-q", "-s", MARKER_OFFSET, "-p", MTD_DEVICE, "-", NULL};
		if (run_program(write_argv, marker, (size_t)marker_len, NULL, 0, false) != 0) {
			fprintf(stderr, "bootlogo: nandwrite failed\n");
			break;
		}

		printf("bootlogo: theme:%d marker written to %s\n", want, MTD_DEVICE);

		// The theme may have been switched again while the flash was busy.
		if (pending_theme == want) {
			break;
		}
	}

	pthread_mutex_lock(&lock);
	worker_running = false;
	pthread_mutex_unlock(&lock);
	return NULL;
}

void bootlogo_follow_theme(bool dark) {
	// logo1 is the pale image, logo2 the dark one.
	int want = dark ? 2 : 1;

	if (access(MTD_DEVICE, W_OK) != 0) {
		return; // no such flash here (the host build, or a different device)
	}

	pthread_mutex_lock(&lock);
	pending_theme = want;
	if (worker_running) {
		pthread_mutex_unlock(&lock); // the one already running will pick it up
		return;
	}
	worker_running = true;
	pthread_mutex_unlock(&lock);

	pthread_t thread;
	if (pthread_create(&thread, NULL, write_main, NULL) != 0) {
		pthread_mutex_lock(&lock);
		worker_running = false;
		pthread_mutex_unlock(&lock);
		return;
	}
	pthread_detach(thread);
}
