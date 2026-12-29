/* Zvuk's "My wave" (zvukwaveset.c, zvukwave.c): what the settings are in the
 * request, how they are kept, and when the next tracks are asked for. The mood's
 * numbers below come from zvuk.com's own formula, run apart from the C, and no
 * more than one.
 *
 * cc -std=gnu11 -D_GNU_SOURCE -DSONIX_ZVUK -Wall -Wextra -Werror -I. tests/zvuk_wave_test.c -pthread -lm -o /tmp/zvuk_wave_test && /tmp/zvuk_wave_test
 */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

// The runner's clock is the test's: its pauses are a minute long.
static long now_ms = 1000;
static int fake_clock_gettime(clockid_t id, struct timespec *out) {
	(void)id;
	out->tv_sec = now_ms / 1000;
	out->tv_nsec = now_ms % 1000 * 1000000;
	return 0;
}

#include "src/system/streaming/zvukwaveset.c"
#define clock_gettime fake_clock_gettime
#include "src/system/streaming/zvukwave.c"
#undef clock_gettime

// --- the config -----------------------------------------------------------

static struct {
	char key[48], value[CONFIG_VALUE_SIZE];
} saved[32];
static int saved_count, saves;

const char *config_get_copy(const char *section, const char *key, const char *fallback, char *out, size_t size) {
	assert(!strcmp(section, "zvuk"));
	for (int i = 0; i < saved_count; i++) {
		if (!strcmp(saved[i].key, key)) {
			fallback = saved[i].value;
		}
	}
	return fallback ? (snprintf(out, size, "%s", fallback), out) : NULL;
}
long config_get_int(const char *section, const char *key, long fallback) {
	char text[CONFIG_VALUE_SIZE];
	return config_get_copy(section, key, NULL, text, sizeof(text)) ? atol(text) : fallback;
}
bool config_get_bool(const char *section, const char *key, bool fallback) { return config_get_int(section, key, fallback); }
void config_set(const char *section, const char *key, const char *value) {
	assert(!strcmp(section, "zvuk"));
	int i = 0;
	while (i < saved_count && strcmp(saved[i].key, key)) {
		i++;
	}
	assert(i < 32);
	saved_count += i == saved_count;
	snprintf(saved[i].key, sizeof(saved[i].key), "%s", key);
	snprintf(saved[i].value, sizeof(saved[i].value), "%s", value);
}
void config_set_int(const char *section, const char *key, long value) {
	char text[24];
	snprintf(text, sizeof(text), "%ld", value);
	config_set(section, key, text);
}
void config_set_bool(const char *section, const char *key, bool value) { config_set_int(section, key, value); }
bool config_save(void) { return ++saves; }

// --- the service ----------------------------------------------------------

void thread_be_low_priority(const char *name) { (void)name; }
const char *zvuk_last_error(void) { return "fixture"; }
static pthread_mutex_t told = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
static int requests, answered, answer = ZVUKWAVE_BATCH, handed;
static bool hold;
static char asked_with[ZVUKWAVE_OPTIONS_MAX];
int zvuk_wave_tracks(const char *options, zvuk_track_t *out, int max) {
	assert(max == ZVUKWAVE_BATCH);
	pthread_mutex_lock(&told);
	requests++;
	snprintf(asked_with, sizeof(asked_with), "%s", options);
	pthread_cond_broadcast(&changed);
	while (hold) {
		pthread_cond_wait(&changed, &told);
	}
	int n = answer;
	for (int i = 0; i < n; i++) {
		snprintf(out[i].id, sizeof(out[i].id), "%d", i + 1);
	}
	answered++;
	pthread_cond_broadcast(&changed);
	pthread_mutex_unlock(&told);
	return n;
}
static void take(const zvuk_track_t *tracks, int count) {
	assert(count == ZVUKWAVE_BATCH && !strcmp(tracks[count - 1].id, "15"));
	pthread_mutex_lock(&told);
	handed++;
	pthread_cond_broadcast(&changed);
	pthread_mutex_unlock(&told);
}
static void until(int *what, int n) {
	pthread_mutex_lock(&told);
	while (*what < n) {
		pthread_cond_wait(&changed, &told);
	}
	pthread_mutex_unlock(&told);
}
static void settle(void) { // a failure is written down after the answer
	for (int i = 0; i < 2000 && zvukwave_requesting(); i++) {
		nanosleep(&(struct timespec){.tv_nsec = 1000000}, NULL);
	}
	assert(!zvukwave_requesting());
}

// energy and fun, 0 to 100 by tens each way, a row of the pad a line
static const unsigned char SITE[11][11][2] = {
	{{100, 50}, {100, 56}, {100, 64}, {100, 73}, {100, 85}, {100, 100}, {85, 100}, {73, 100}, {64, 100}, {56, 100}, {50, 100}},
	{{100, 44}, {90, 50}, {91, 56}, {91, 64}, {89, 73}, {86, 86}, {74, 89}, {64, 91}, {56, 91}, {50, 90}, {44, 100}},
	{{100, 36}, {91, 44}, {80, 50}, {80, 56}, {77, 64}, {74, 74}, {64, 77}, {56, 80}, {50, 80}, {44, 91}, {36, 100}},
	{{100, 27}, {91, 36}, {80, 44}, {70, 50}, {68, 56}, {64, 64}, {56, 68}, {50, 70}, {44, 80}, {36, 91}, {27, 100}},
	{{100, 15}, {89, 26}, {77, 36}, {68, 44}, {60, 50}, {56, 56}, {50, 60}, {44, 68}, {36, 77}, {26, 89}, {15, 100}},
	{{100, 0}, {86, 14}, {74, 26}, {64, 36}, {56, 44}, {50, 50}, {44, 56}, {36, 64}, {26, 74}, {14, 86}, {0, 100}},
	{{85, 3}, {74, 11}, {64, 23}, {56, 32}, {50, 40}, {44, 44}, {40, 50}, {32, 56}, {23, 64}, {11, 74}, {3, 85}},
	{{73, 5}, {64, 9}, {56, 20}, {50, 30}, {44, 32}, {36, 36}, {32, 44}, {30, 50}, {20, 56}, {9, 64}, {4, 73}},
	{{64, 5}, {56, 9}, {50, 20}, {44, 20}, {36, 23}, {26, 26}, {23, 36}, {20, 44}, {20, 50}, {9, 56}, {5, 64}},
	{{56, 3}, {50, 10}, {44, 9}, {36, 9}, {27, 11}, {14, 14}, {11, 26}, {9, 36}, {9, 44}, {10, 50}, {3, 56}},
	{{50, 0}, {44, 3}, {36, 4}, {27, 4}, {15, 3}, {0, 0}, {3, 15}, {4, 27}, {5, 36}, {3, 44}, {0, 50}},
};

static void moods(void) {
	int e, f;
	for (int y = 0; y <= 10; y++) {
		for (int x = 0; x <= 10; x++) {
			zvukwave_mood(x * 10, y * 10, &e, &f);
			assert(e == SITE[y][x][0] && f == SITE[y][x][1]);
		}
	}
	unsigned hash = 2166136261u; // and every point between them
	for (int y = 0; y <= 100; y++) {
		for (int x = 0; x <= 100; x++) {
			zvukwave_mood(x, y, &e, &f);
			assert(e >= 0 && e <= 100 && f >= 0 && f <= 100);
			hash = (hash ^ (unsigned)e) * 16777619u;
			hash = (hash ^ (unsigned)f) * 16777619u;
		}
	}
	assert(hash == 1907565033u);
	static const struct {
		int x, y;
		const char *key;
	} NAMES[] = {
		{50, 50, "any_mood"}, {0, 0, "energetic"}, {100, 0, "cheerful"}, {0, 100, "sad"}, {100, 100, "calm"},
		{50, 0, "energetic_cheerful"}, {0, 50, "energetic_sad"}, {100, 50, "calm_cheerful"}, {50, 100, "calm_sad"},
	};
	for (size_t i = 0; i < sizeof(NAMES) / sizeof(NAMES[0]); i++) {
		zvukwave_settings_t s = {.x = NAMES[i].x, .y = NAMES[i].y};
		assert(!strcmp(zvukwave_mood_key(&s) + strlen("zvuk_wave_"), NAMES[i].key));
	}
}

static void options(void) {
	char out[ZVUKWAVE_OPTIONS_MAX];
	zvukwave_settings_t s;
	zvukwave_settings_default(&s);
	assert(zvukwave_settings_is_default(&s) && zvukwave_options(&s, out, sizeof(out)));
	assert(!strcmp(out, "{\"popular\":null,\"mood\":\"energy:0.5,fun:0.5\"}"));
	s = (zvukwave_settings_t){.x = 0, .y = 0, .fame = ZVUKWAVE_POPULAR, .genres = 1u << 9 | 1u << 7, .language = ZVUKWAVE_RUSSIAN};
	assert(!zvukwave_settings_is_default(&s) && zvukwave_options(&s, out, sizeof(out)));
	assert(!strcmp(out, "{\"popular\":1,\"mood\":\"energy:1,fun:0.5\",\"language\":\"russian\",\"vocal\":1,\"genre\":[{\"name\":\"metal\",\"type\":\"LVL1\"},{\"name\":\"rock\",\"type\":\"LVL1\"}]}"));
	s = (zvukwave_settings_t){.x = 100, .y = 100, .fame = ZVUKWAVE_RARE, .language = ZVUKWAVE_WORDLESS};
	assert(zvukwave_options(&s, out, sizeof(out)) && !strcmp(out, "{\"popular\":0,\"mood\":\"energy:0,fun:0.5\",\"vocal\":0}"));
	s.language = ZVUKWAVE_FOREIGN;
	s.genres = (1u << ZVUKWAVE_GENRES) - 1;
	assert(zvukwave_options(&s, out, sizeof(out)) && strstr(out, "\"language\":\"foreign\",\"vocal\":1") && strstr(out, "soundtrack\",\"type\":\"LVL1\"}]}"));
	char little[40];
	assert(!zvukwave_options(&s, little, sizeof(little)) && !little[0]);
	char text[16];
	assert(!strcmp(hundredths(7, text), "0.07") && !strcmp(hundredths(70, text), "0.7") && !strcmp(hundredths(100, text), "1") && !strcmp(hundredths(0, text), "0"));
}

static void kept(void) {
	zvukwave_settings_t s, back;
	zvukwave_settings_load(&s);
	assert(zvukwave_settings_is_default(&s));
	s = (zvukwave_settings_t){.x = 12, .y = 88, .fame = ZVUKWAVE_RARE, .genres = 1u << 1 | 1u << 10, .language = ZVUKWAVE_FOREIGN};
	zvukwave_settings_save(&s);
	zvukwave_settings_load(&back);
	assert(saves == 1 && back.x == 12 && back.y == 88 && back.fame == ZVUKWAVE_RARE && back.genres == s.genres && back.language == ZVUKWAVE_FOREIGN);
	int keys = saved_count;
	zvukwave_settings_default(&s);
	zvukwave_settings_save(&s);
	zvukwave_settings_load(&back);
	assert(zvukwave_settings_is_default(&back) && saved_count == keys);
	config_set("zvuk", "wave_x", "900"); // a file edited by hand
	config_set("zvuk", "wave_language", "klingon");
	config_set("zvuk", "wave_fame", "-7");
	zvukwave_settings_load(&back);
	assert(back.x == ZVUKWAVE_PAD && back.language == ZVUKWAVE_ANY_LANGUAGE && back.fame == ZVUKWAVE_RARE);
}

static void runner(void) {
	zvukwave_watch(0); // no wave: nobody asks
	assert(!requests && !zvukwave_requesting());
	zvukwave_begin("{one}", take);
	zvukwave_watch(3);
	assert(!zvukwave_requesting());
	zvukwave_watch(2);
	until(&handed, 1);
	assert(zvukwave_requesting() && !strcmp(asked_with, "{one}"));
	zvukwave_watch(0); // its tracks are on their way into the queue
	assert(requests == 1);
	zvukwave_batch_done(15);
	assert(!zvukwave_requesting());

	// Nothing new, then no answer, then an empty one: longer waits each time.
	static const int PAUSES[] = {5, 10, 20, 40, 60, 60};
	for (int i = 0; i < 6; i++) {
		answer = i % 3 == 0 ? ZVUKWAVE_BATCH : i % 3 == 1 ? -1 : 0;
		int before = requests, taken = handed;
		zvukwave_watch(1);
		if (answer > 0) {
			until(&handed, taken + 1);
			zvukwave_batch_done(0);
		} else {
			until(&answered, before + 1);
			settle();
			assert(handed == taken);
		}
		now_ms += PAUSES[i] * 1000 - 1;
		zvukwave_watch(1);
		assert(requests == before + 1 && !zvukwave_requesting());
		now_ms += 1;
	}
	answer = ZVUKWAVE_BATCH;
	int taken = handed;
	zvukwave_watch(1);
	until(&handed, taken + 1);
	zvukwave_batch_done(3); // the waits start over

	// Another wave while a request of this one is out: its answer is nobody's.
	hold = true;
	int before = requests;
	taken = handed;
	zvukwave_watch(0);
	until(&requests, before + 1);
	zvukwave_begin("{two}", take);
	assert(!zvukwave_requesting());
	zvukwave_watch(0);
	pthread_mutex_lock(&told);
	hold = false;
	pthread_cond_broadcast(&changed);
	pthread_mutex_unlock(&told);
	until(&handed, taken + 1);
	assert(requests == before + 2 && handed == taken + 1 && !strcmp(asked_with, "{two}"));
	zvukwave_batch_done(1);

	zvukwave_end();
	zvukwave_watch(0);
	assert(!zvukwave_requesting() && requests == before + 2);
}

int main(void) {
	moods();
	options();
	kept();
	runner();
	puts("PASS Zvuk wave: the site's moods, request options, settings kept, refill, pauses, one wave over another");
	return 0;
}
