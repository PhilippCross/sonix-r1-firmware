#ifndef ZVUKWAVESET_H
#define ZVUKWAVESET_H

#include <stdbool.h>
#include <stddef.h>

// What the listener asked of Zvuk's "My wave" (Мой поток): the mood as a point
// on a square, how known the tracks may be, the genres and the language -- the
// four settings of zvuk.com's own page -- and what they are in the request
// (PersonalWaveOptions, ZVUK-API.md).
//
// Kept in [zvuk] wave_* of device_config.ini, as the site keeps them in the
// browser: the account holds none of it. Any thread but for load and save, which
// are the GUI's.

typedef enum { ZVUKWAVE_RARE = -1, ZVUKWAVE_ANY_FAME = 0, ZVUKWAVE_POPULAR = 1 } zvukwave_fame_t;

typedef enum { ZVUKWAVE_ANY_LANGUAGE = 0, ZVUKWAVE_FOREIGN, ZVUKWAVE_RUSSIAN, ZVUKWAVE_WORDLESS, ZVUKWAVE_LANGUAGES } zvukwave_language_t;

#define ZVUKWAVE_GENRES 11

// The mood's square: 0..PAD both ways from the top left corner, energetic,
// to the bottom right one, calm; cheerful is top right and sad bottom left.
#define ZVUKWAVE_PAD 100
#define ZVUKWAVE_CENTRE (ZVUKWAVE_PAD / 2)

typedef struct {
	int x, y;
	zvukwave_fame_t fame;
	unsigned genres; // a bit for each, none for any
	zvukwave_language_t language;
} zvukwave_settings_t;

void zvukwave_settings_default(zvukwave_settings_t *s);
bool zvukwave_settings_is_default(const zvukwave_settings_t *s);
void zvukwave_settings_load(zvukwave_settings_t *s);
void zvukwave_settings_save(const zvukwave_settings_t *s);

// The mood of a point, in hundredths.
void zvukwave_mood(int x, int y, int *energy, int *fun);

// Language keys: what a mood, a genre, a language and a fame are called.
const char *zvukwave_mood_key(const zvukwave_settings_t *s);
const char *zvukwave_genre_key(int genre);
const char *zvukwave_language_key(zvukwave_language_t language);
const char *zvukwave_fame_key(zvukwave_fame_t fame);

// The request's "options", as JSON. False when `size` is too small; 640 holds
// all of it.
#define ZVUKWAVE_OPTIONS_MAX 640
bool zvukwave_options(const zvukwave_settings_t *s, char *out, size_t size);

#endif /* ZVUKWAVESET_H */
