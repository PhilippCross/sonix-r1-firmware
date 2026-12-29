#ifdef SONIX_ZVUK

#include "zvukwaveset.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "src/system/core/config.h"

// See zvukwaveset.h.

// The names of the request, in the order the site shows them. The names are
// what is saved, so a genre added between two others moves nobody's choice.
static const struct {
	const char *name, *key;
} GENRES[ZVUKWAVE_GENRES] = {
	{"classical", "zvuk_wave_classical"},
	{"easy_listening_ambient", "zvuk_wave_ambient"},
	{"electronic", "zvuk_wave_electronic"},
	{"folk_world_country", "zvuk_wave_folk"},
	{"hip_hop", "zvuk_wave_hip_hop"},
	{"indie", "zvuk_wave_indie"},
	{"instrumental_acoustic", "zvuk_wave_instrumental"},
	{"metal", "zvuk_wave_metal"},
	{"pop", "zvuk_wave_pop"},
	{"rock", "zvuk_wave_rock"},
	{"soundtrack", "zvuk_wave_soundtracks"},
};

static const struct {
	const char *name, *key, *options;
} LANGUAGES[ZVUKWAVE_LANGUAGES] = {
	[ZVUKWAVE_ANY_LANGUAGE] = {"all", "zvuk_wave_any_language", ""},
	[ZVUKWAVE_FOREIGN] = {"foreign", "zvuk_wave_foreign", ",\"language\":\"foreign\",\"vocal\":1"},
	[ZVUKWAVE_RUSSIAN] = {"russian", "zvuk_wave_russian", ",\"language\":\"russian\",\"vocal\":1"},
	[ZVUKWAVE_WORDLESS] = {"voiceless", "zvuk_wave_wordless", ",\"vocal\":0"},
};

void zvukwave_settings_default(zvukwave_settings_t *s) {
	*s = (zvukwave_settings_t){.x = ZVUKWAVE_CENTRE, .y = ZVUKWAVE_CENTRE};
}

bool zvukwave_settings_is_default(const zvukwave_settings_t *s) {
	return s->x == ZVUKWAVE_CENTRE && s->y == ZVUKWAVE_CENTRE && s->fame == ZVUKWAVE_ANY_FAME && !s->genres && s->language == ZVUKWAVE_ANY_LANGUAGE;
}

static int on_pad(long v) { return v < 0 ? 0 : v > ZVUKWAVE_PAD ? ZVUKWAVE_PAD : (int)v; }

void zvukwave_settings_load(zvukwave_settings_t *s) {
	zvukwave_settings_default(s);
	s->x = on_pad(config_get_int("zvuk", "wave_x", ZVUKWAVE_CENTRE));
	s->y = on_pad(config_get_int("zvuk", "wave_y", ZVUKWAVE_CENTRE));
	long fame = config_get_int("zvuk", "wave_fame", 0);
	s->fame = fame < 0 ? ZVUKWAVE_RARE : fame > 0 ? ZVUKWAVE_POPULAR : ZVUKWAVE_ANY_FAME;
	char text[CONFIG_VALUE_SIZE];
	if (config_get_copy("zvuk", "wave_language", "", text, sizeof(text))) {
		for (int i = 0; i < ZVUKWAVE_LANGUAGES; i++) {
			if (!strcmp(text, LANGUAGES[i].name)) {
				s->language = (zvukwave_language_t)i;
			}
		}
	}
	for (int i = 0; i < ZVUKWAVE_GENRES; i++) {
		char key[48];
		snprintf(key, sizeof(key), "wave_%s", GENRES[i].name);
		if (config_get_bool("zvuk", key, false)) {
			s->genres |= 1u << i;
		}
	}
}

void zvukwave_settings_save(const zvukwave_settings_t *s) {
	config_set_int("zvuk", "wave_x", s->x);
	config_set_int("zvuk", "wave_y", s->y);
	config_set_int("zvuk", "wave_fame", s->fame);
	config_set("zvuk", "wave_language", LANGUAGES[s->language].name);
	for (int i = 0; i < ZVUKWAVE_GENRES; i++) {
		char key[48];
		snprintf(key, sizeof(key), "wave_%s", GENRES[i].name);
		bool on = s->genres & (1u << i);
		// One never chosen is not written: the file holds what was asked for.
		if (on != config_get_bool("zvuk", key, false)) {
			config_set_bool("zvuk", key, on);
		}
	}
	config_save();
}

// The site's own arithmetic, its 3.14 and its hundredths included, so that a
// point asks for the same music there and here. Energy and cheer run along the
// diagonals, so the middle of a side stands for both corners beside it: a point
// towards it is drawn out, past the square, until it has as much of each. Near
// those middles the site itself comes to a little more than one; one is the most
// there is, so that is what is asked for here.
void zvukwave_mood(int px, int py, int *energy, int *fun) {
	double x = px, y = py;
	double r = x - ZVUKWAVE_CENTRE, n = y - ZVUKWAVE_CENTRE;
	double far = sqrt(r * r + n * n);
	double turn = fmod(180.0 * acos(r / (far + 1e-4)) / 3.14, 90.0);
	turn = 1.0 - (turn > 45.0 ? 90.0 - turn : turn) / 45.0;
	double pull = far / ZVUKWAVE_CENTRE * turn;
	x += r * pull;
	y += n * pull;
	*energy = (int)fmin(100.0, floor(100.0 * fabs((ZVUKWAVE_PAD - (x + y) / 2.0) / ZVUKWAVE_PAD) + 0.5));
	*fun = (int)fmin(100.0, floor(100.0 * fabs((x - y + ZVUKWAVE_PAD) / (2.0 * ZVUKWAVE_PAD)) + 0.5));
}

const char *zvukwave_mood_key(const zvukwave_settings_t *s) {
	int energy, fun;
	zvukwave_mood(s->x, s->y, &energy, &fun);
	bool lively = energy >= 60, calm = energy <= 40, cheerful = fun >= 60, sad = fun <= 40;
	if (lively) {
		return cheerful ? "zvuk_wave_energetic_cheerful" : sad ? "zvuk_wave_energetic_sad" : "zvuk_wave_energetic";
	}
	if (calm) {
		return cheerful ? "zvuk_wave_calm_cheerful" : sad ? "zvuk_wave_calm_sad" : "zvuk_wave_calm";
	}
	return cheerful ? "zvuk_wave_cheerful" : sad ? "zvuk_wave_sad" : "zvuk_wave_any_mood";
}

const char *zvukwave_genre_key(int genre) { return genre >= 0 && genre < ZVUKWAVE_GENRES ? GENRES[genre].key : ""; }

const char *zvukwave_language_key(zvukwave_language_t language) { return LANGUAGES[(unsigned)language < ZVUKWAVE_LANGUAGES ? language : 0].key; }

const char *zvukwave_fame_key(zvukwave_fame_t fame) { return fame < 0 ? "zvuk_wave_rare" : fame > 0 ? "zvuk_wave_popular" : "zvuk_wave_any_fame"; }

__attribute__((format(printf, 4, 5))) static bool put(char *out, size_t size, size_t *used, const char *fmt, ...) {
	va_list ap;
	va_start(ap, fmt);
	int n = vsnprintf(out + *used, size - *used, fmt, ap);
	va_end(ap);
	if (n < 0 || (size_t)n >= size - *used) {
		out[0] = '\0';
		return false;
	}
	*used += (size_t)n;
	return true;
}

// Hundredths as JavaScript writes the number: 1, 0.5, 0.07.
static const char *hundredths(int v, char out[16]) {
	if (v % 100 == 0) {
		snprintf(out, 16, "%d", v / 100);
	} else if (v % 10 == 0) {
		snprintf(out, 16, "0.%d", v / 10 % 10);
	} else {
		snprintf(out, 16, "0.%02d", v % 100);
	}
	return out;
}

bool zvukwave_options(const zvukwave_settings_t *s, char *out, size_t size) {
	size_t used = 0;
	int energy, fun;
	char e[16], f[16];
	zvukwave_mood(s->x, s->y, &energy, &fun);
	if (!size || !put(out, size, &used, "{\"popular\":%s,\"mood\":\"energy:%s,fun:%s\"%s", s->fame < 0 ? "0" : s->fame > 0 ? "1" : "null", hundredths(energy, e), hundredths(fun, f), LANGUAGES[(unsigned)s->language < ZVUKWAVE_LANGUAGES ? s->language : 0].options)) {
		return false;
	}
	bool first = true;
	for (int i = 0; i < ZVUKWAVE_GENRES; i++) {
		if (s->genres & (1u << i)) {
			if (!put(out, size, &used, "%s{\"name\":\"%s\",\"type\":\"LVL1\"}", first ? ",\"genre\":[" : ",", GENRES[i].name)) {
				return false;
			}
			first = false;
		}
	}
	return put(out, size, &used, "%s}", first ? "" : "]");
}

#endif /* SONIX_ZVUK */
