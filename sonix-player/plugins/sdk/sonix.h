#ifndef SONIX_H
#define SONIX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// What a plugin written in C is made with (docs/guides/PLUGINS.md). Two parts, for the
// two programs a plugin may have:
//
//   the page   writes one page of lines as JSON and ends: page_...() below;
//   the screen has the whole panel, the fingers, the buttons and the sound until it
//              ends: sonix_...().

// ---------------------------------------------------------------------------
// for both: where things are, and what is remembered
// ---------------------------------------------------------------------------

// Paths; "" when the program was not started by the player.
const char *sonix_card(void); // the root of the card
const char *sonix_own(void);  // the folder the plugin's files are in
const char *sonix_data(void); // the plugin's own folder for what it keeps

// "ru"; and which column of a table of texts that is, by the order of SONIX_LANGUAGES.
const char *sonix_language(void);
int sonix_language_index(void);
#define SONIX_LANGUAGES {"en", "ru", "de", "es", "fr", "it", "nl", "pl", "pt", "cs", "zh", "ja"}
#define SONIX_LANGUAGES_COUNT 12

// Numbers by name, in <data>/settings. Read once; each change is written at once.
long sonix_setting(const char *name, long fallback);
void sonix_setting_put(const char *name, long value);

// For what was a part of the player once: takes over the numbers it kept in a section of
// its settings the first time this is called. What each was called there and is called
// here; {NULL} after the last.
void sonix_settings_were(const char *section, const char *const names[][2]);

// A file in one piece, and put in place in one piece. sonix_read() ends it with a zero.
char *sonix_read(const char *path, size_t *size);
bool sonix_write(const char *path, const void *data, size_t size);

// ---------------------------------------------------------------------------
// the page
// ---------------------------------------------------------------------------

// JSON as it goes: a key of NULL inside an array. Texts are escaped here.
void page_open(const char *key, char bracket); // '{' or '['
void page_close(void);
void page_text(const char *key, const char *format, ...) __attribute__((format(printf, 2, 3)));
void page_number(const char *key, long value);
void page_flag(const char *key, bool value);
// Closes what is open and writes it all out; for the end of main().
int page_end(void);

// ---------------------------------------------------------------------------
// the screen
// ---------------------------------------------------------------------------

typedef struct {
	int width, height; // of the panel, always standing
	bool dark;
	int text_size; // 0, 1, 2
	uint16_t background, surface, text, dim, accent;
	uint16_t on_accent; // for what stands on the accent
} sonix_look_t;

// First of all. `rate` in frames a second, 0 for no sound; `buffer_ms` is how much of it
// the sound card may hold: little for a game, more for a film. NULL when there is no
// player at the other end.
const sonix_look_t *sonix_open(int rate, int buffer_ms);

const sonix_look_t *sonix_look(void); // the same again

void sonix_say(const char *text); // a short message over the picture
void sonix_awake(bool on);		  // the screen is not to go dark by itself

typedef enum {
	SONIX_NOTHING,
	SONIX_TOUCH, // `count` fingers, all of them every time; 0 when the last one left
	SONIX_KEY,	 // `key`
	SONIX_HIDE,	 // not seen any more: the screen is dark, or a menu of the player's is up
	SONIX_SHOW,
	SONIX_PAD,	// a gamepad: `key` has all the buttons held (SONIX_PAD_UP...), `count` is how many pads there are
	SONIX_MUTE, // somebody else has the sound now; `key` is 1 when it could not be had at all
	SONIX_QUIT, // from now on every call says this
} sonix_event_kind_t;

enum { SONIX_KEY_PLAY = 1, SONIX_KEY_NEXT, SONIX_KEY_PREV };

// A gamepad's buttons, by where they are and not by what is printed on them. YES or NO
// is there together with the one of the four that has that meaning on this pad. HOME is
// for the menu; Select and Start together are it as well.
enum {
	SONIX_PAD_UP = 1 << 0,
	SONIX_PAD_DOWN = 1 << 1,
	SONIX_PAD_LEFT = 1 << 2,
	SONIX_PAD_RIGHT = 1 << 3,
	SONIX_PAD_SOUTH = 1 << 4,
	SONIX_PAD_EAST = 1 << 5,
	SONIX_PAD_WEST = 1 << 6,
	SONIX_PAD_NORTH = 1 << 7,
	SONIX_PAD_L = 1 << 8,
	SONIX_PAD_R = 1 << 9,
	SONIX_PAD_L2 = 1 << 10,
	SONIX_PAD_R2 = 1 << 11,
	SONIX_PAD_SELECT = 1 << 12,
	SONIX_PAD_START = 1 << 13,
	SONIX_PAD_HOME = 1 << 14,
	SONIX_PAD_L3 = 1 << 15,
	SONIX_PAD_R3 = 1 << 16,
	SONIX_PAD_YES = 1 << 17,
	SONIX_PAD_NO = 1 << 18,
};

typedef struct {
	int x, y, id;
} sonix_finger_t;

typedef struct {
	sonix_event_kind_t kind;
	int key, count;
	int down; // for SONIX_PAD: which of `key` were not held the last time
	sonix_finger_t at[5];
} sonix_event_t;

// What happened next, waiting up to `ms` for it. Call it at least once in a few seconds:
// a program that does not answer is taken for hung. From one thread only.
sonix_event_kind_t sonix_next(sonix_event_t *event, int ms);

int sonix_fingers(void); // how many there are on the glass, by the last SONIX_TOUCH
bool sonix_by_pad(void); // a gamepad was used last, and not the glass

// --- pictures

typedef struct {
	int x, y, w, h;
} sonix_area_t;

// Something to draw on. The point (x, y) is at[x * step_x + y * step_y], so the same
// drawing works on a turned one.
typedef struct {
	uint16_t *at;
	int width, height;
	int step_x, step_y;
} sonix_surface_t;

// The next picture, holding what the last one did except inside `own` (may be NULL):
// that part is to be drawn anew. Then sonix_show() with the area that changed, `own`
// included. The picture is not to be touched after that.
sonix_surface_t sonix_begin(const sonix_area_t *own);
void sonix_show(sonix_area_t changed);

// The same picture for a player that lies on its side: 1 with its top to the right,
// -1 to the left; 0 standing. And what that makes of an area and of a finger.
sonix_surface_t sonix_turned(sonix_surface_t standing, int side);
sonix_area_t sonix_turned_area(sonix_area_t area, int side); // to the panel's
void sonix_turned_finger(sonix_finger_t *finger, int side);	 // from the panel's

#define SONIX_RGB(r, g, b) ((uint16_t)(((r) & 0xf8) << 8 | ((g) & 0xfc) << 3 | (b) >> 3))
uint16_t sonix_mix(uint16_t a, uint16_t b, int of_b); // 0 to 255

// All are cut to the surface; `opa` is 0 to 255.
void sonix_fill(const sonix_surface_t *on, int x, int y, int w, int h, uint16_t color);
void sonix_round(const sonix_surface_t *on, int x, int y, int w, int h, int radius, uint16_t color, int opa);
void sonix_shape(const sonix_surface_t *on, const float (*points)[2], int count, uint16_t color);
void sonix_shade(const sonix_surface_t *on, int x, int y, int w, int h, int opa); // towards black

// Words, in the player's letters: every language it has. Asks the player for them, so
// it takes some milliseconds: keep them.
typedef struct {
	int width, height;
	uint8_t *at;
} sonix_words_t;

enum { SONIX_BOLD = 1, SONIX_CENTRE = 2 };
bool sonix_words(sonix_words_t *out, const char *text, int size, int width, int lines, int flags);
void sonix_words_draw(const sonix_surface_t *on, const sonix_words_t *words, int x, int y, uint16_t color);
void sonix_words_free(sonix_words_t *words);

// For what changes many times a second, a clock or a counter: each letter of `of` is
// asked for once, and any text made of them is put together here.
#define SONIX_LETTERS 16
typedef struct {
	char of[SONIX_LETTERS + 1];
	sonix_words_t at[SONIX_LETTERS];
	int step[SONIX_LETTERS]; // to where the next one begins
	int air, height;		 // around each in its picture
} sonix_letters_t;
void sonix_letters(sonix_letters_t *out, const char *of, int size, int flags);
int sonix_letters_width(const sonix_letters_t *letters, const char *text);
void sonix_letters_draw(const sonix_surface_t *on, const sonix_letters_t *letters, const char *text, int x, int y, uint16_t color);

// --- a menu over the picture

#define SONIX_MENU_LINES 8
typedef struct {
	int side; // as for sonix_turned()
	const char *title;
	int count;
	const char *text[SONIX_MENU_LINES];
	const char *value[SONIX_MENU_LINES]; // to the right, or NULL
	bool shown;							 // set by the first call: the picture below is dimmed already
	int at;								 // the line a gamepad is on
} sonix_menu_t;

// Which line was chosen; -1: none, it was closed or there is to be an end. The picture
// has the menu on it when this returns: draw all of it anew, or ask again.
int sonix_menu(sonix_menu_t *menu);

// --- sound: two samples of 16 bits a frame

#define SONIX_SOUND_ROOM 32768 // frames

int sonix_sound(const int16_t *frames, int count); // as many as there is room for
int sonix_sound_waiting(void);					   // how many the player has not taken yet
bool sonix_sound_wait(int most, int ms);		   // until there are no more than that
void sonix_sound_hold(bool on);					   // a pause: what waits, waits
void sonix_sound_drop(void);					   // what waits is not wanted any more
uint32_t sonix_sound_given(void);				   // frames put in, ever
uint32_t sonix_sound_heard(void);				   // frames that have left the headphones: a clock

int64_t sonix_now_us(void);

#endif
