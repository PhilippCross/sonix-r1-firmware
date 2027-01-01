#ifndef CONSOLE_H
#define CONSOLE_H

#include "../sdk/sonix.h"

// What games consoles have in common here: the cross and the buttons on the glass, the
// menu over the game, the pace, saves, the list of games. A console brings a machine
// that runs a frame at a time.

enum { KEY_RIGHT = 0x01, KEY_LEFT = 0x02, KEY_UP = 0x04, KEY_DOWN = 0x08, KEY_A = 0x10, KEY_B = 0x20, KEY_SELECT = 0x40, KEY_START = 0x80, KEY_C = 0x100, KEY_X = 0x200, KEY_Y = 0x400, KEY_Z = 0x800, KEY_L = 0x1000, KEY_R = 0x2000 };

// Which buttons there are, beside the cross and Start: A B Select; A B C; those and X Y Z
// Mode (KEY_SELECT); A B X Y L R Select.
typedef enum { PAD_TWO, PAD_THREE, PAD_SIX, PAD_FOUR } console_pad_t;

#define CONSOLE_RATE 44100
#define CONSOLE_SOUND 4096 // frames of it: the most one picture may bring

typedef struct {
	bool (*load)(const char *game); // from the card's root; once
	// A picture's worth of time. How much sound it made goes to `sounds`; false: the
	// picture is the same as before.
	bool (*frame)(int keys, int16_t *sound, int *sounds);
	void (*draw)(const sonix_surface_t *on, int x, int y); // the last picture, its corner at x, y
	void (*keep)(void);									   // the cartridge's own memory, to the card
	bool (*save)(void);
	bool (*restore)(void);
	void (*apply)(void);				   // takes in what was set
	void (*aim)(int x, int y, bool pressed); // a finger on the picture, for a light gun
} console_t;

// What the machine says about itself; any time, taken in before the next picture.
extern struct {
	int width, height; // of the picture as it is shown
	int side;		   // as for sonix_turned()
	bool rapid;		   // A and B held are A and B pressed again and again
	bool gun;		   // the picture is shot at
	console_pad_t pad;
	uint16_t color; // of A and B, or of A, B and C
	bool skip;		// set here before frame(): there is no time to draw this one
} console_now;

// A picture as the machine made it, and that drawn as w by h at (x, y), its points two by
// two or shared where they meet. `lines`: the gaps between those of a TV, 1 or 2, or 0.
typedef struct {
	const void *at;			// its first point
	int pitch;				// from one line to the next, in points
	int width, height;		// 800 at most
	const uint16_t *colors; // points are bytes that say which of these; or NULL, and they are colours
} console_picture_t;
void console_draw(const sonix_surface_t *on, int x, int y, int w, int h, const console_picture_t *from, int lines);

// <card>/Games/Saves/<the game's file>, its ending changed for `ending`.
const char *console_save_path(const char *game, const char *ending);

// --- the files, also the one in a .zip: endings are {".nes", ..., NULL}

bool console_ends(const char *name, const char *const *endings);
char *console_read(const char *game, const char *const *endings, size_t *size); // as sonix_read()

typedef struct {
	uint32_t crc, size, packed, at;
	bool plain;
	char ending[8];
} console_zipped_t;
bool console_zipped(const char *path, const char *const *endings, console_zipped_t *out);

// --- the page: the games there are

typedef struct {
	const char *folder; // from the card's root
	const char *title;	// of its tab
	const char *empty;
} console_shelf_t;

typedef struct {
	const console_shelf_t *shelf;
	int shelves;
	const char *const *endings;
	long long least, most; // of a file that is not a .zip
	// Which shelf one is for, when that is not the one of its folder; or NULL.
	int (*of)(const char *name, int shelf);
	bool named; // names.bin has what cartridges are called, by the CRC-32 of the file
} console_games_t;

#endif
