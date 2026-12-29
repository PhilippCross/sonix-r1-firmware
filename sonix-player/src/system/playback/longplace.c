#define _GNU_SOURCE 1 // strcasestr
#include "longplace.h"

#include "src/system/core/config.h"
#include "src/system/library/audiobookdb.h"

#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#define LONG_SECONDS (20 * 60.0)

// A place in the first seconds is the beginning, and one this close to the end
// is the end: the recording starts over. Never more than a twentieth of it, so
// a short chapter does not count as heard a third early.
#define KEEP_FROM 15.0
#define DONE_MARGIN 45.0

#define SAVE_EVERY_MS 30000

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static char loaded[512]; // "" when the loaded track keeps no place here
static bool spoken;		 // it qualifies whatever its length
static bool started_by_hand;

// What the card says about it, read when the track turns out to qualify: most
// tracks are songs and never ask.
static bool known;
static double stored;
static double guarded; // a place the queue has not played past yet; 0 for none
static long long saved_ms;

bool longplace_enabled(void) { return config_get_int("audiobook", "long_places", 1) != 0; }

void longplace_set_enabled(bool on) {
	config_set_int("audiobook", "long_places", on ? 1 : 0);
	config_save();
	if (!on) {
		longplace_track_changed(NULL, NULL, false); // the one playing keeps no more of it either
	}
}

static long long now_ms(void) {
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

// The names spoken word goes by, in a genre tag or in a folder's name.
// strcasestr() folds Latin letters only, so the Cyrillic one is looked for
// without its first letter.
static bool names_books(const char *text) {
	static const char *const NAMES[] = {"audiobook", "audio book", "spoken", "speech", "rbuch", "audiolibro", "audiolivre", "удиокниг", "УДИОКНИГ"};
	for (size_t i = 0; i < sizeof(NAMES) / sizeof(NAMES[0]); i++) {
		if (strcasestr(text, NAMES[i])) {
			return true;
		}
	}
	return false;
}

static bool spoken_word(const char *path, const char *genre) {
	const char *dot = strrchr(path, '.');
	if ((dot && strcasecmp(dot, ".m4b") == 0) || (genre && names_books(genre))) {
		return true;
	}
	// The folders it is under, one name at a time. "Books" has to be the whole
	// of one: within a longer name it is as likely the title of a record.
	static const char *const WHOLE[] = {"books", "Книги", "книги", "КНИГИ"};
	char folder[256];
	for (const char *from = path, *slash; (slash = strchr(from, '/')); from = slash + 1) {
		size_t length = (size_t)(slash - from);
		if (length == 0 || length >= sizeof(folder)) {
			continue;
		}
		memcpy(folder, from, length);
		folder[length] = '\0';
		for (size_t i = 0; i < sizeof(WHOLE) / sizeof(WHOLE[0]); i++) {
			if (strcasecmp(folder, WHOLE[i]) == 0) {
				return true;
			}
		}
		if (names_books(folder)) {
			return true;
		}
	}
	return false;
}

void longplace_track_changed(const char *path, const char *genre, bool by_hand) {
	pthread_mutex_lock(&lock);
	loaded[0] = '\0';
	if (path && path[0] && strlen(path) < sizeof(loaded) && longplace_enabled()) {
		snprintf(loaded, sizeof(loaded), "%s", path);
		spoken = spoken_word(path, genre);
		started_by_hand = by_hand;
		known = false;
	}
	pthread_mutex_unlock(&lock);
}

// Under `lock`.
static double saved_place(void) {
	double seconds = 0;
	return audiobookdb_get_position(loaded, NULL, 0, &seconds) && seconds >= KEEP_FROM ? seconds : 0;
}

double longplace_resume_point(bool by_hand) {
	pthread_mutex_lock(&lock);
	double seconds = loaded[0] && (by_hand || spoken) ? saved_place() : 0;
	pthread_mutex_unlock(&lock);
	return seconds;
}

static void note(const char *path, double seconds, double total, bool now, bool through) {
	pthread_mutex_lock(&lock);
	if (!loaded[0] || !path || strcmp(path, loaded) != 0 || seconds < 0 || total <= 0 || (!spoken && total < LONG_SECONDS)) {
		pthread_mutex_unlock(&lock);
		return;
	}
	if (!known) {
		known = true;
		stored = saved_place();
		guarded = started_by_hand || spoken ? 0 : stored;
		saved_ms = now_ms();
	}
	if (seconds < guarded) {
		pthread_mutex_unlock(&lock);
		return;
	}
	guarded = 0;

	double margin = total / 20 < DONE_MARGIN ? total / 20 : DONE_MARGIN;
	if (seconds < KEEP_FROM || seconds >= total - margin) {
		seconds = 0;
	}
	long long tick = now_ms();
	// Nothing moved: a paused recording polled again, or one left where it began.
	if (seconds == stored || (!now && tick - saved_ms < SAVE_EVERY_MS)) {
		pthread_mutex_unlock(&lock);
		return;
	}
	stored = seconds;
	saved_ms = tick;
	pthread_mutex_unlock(&lock);

	if (through) {
		audiobookdb_save_position(path, path, seconds);
	} else {
		audiobookdb_queue_position(path, path, seconds);
	}
}

void longplace_note(const char *path, double seconds, double total, bool now) { note(path, seconds, total, now, false); }

void longplace_flush(const char *path, double seconds, double total) { note(path, seconds, total, true, true); }
