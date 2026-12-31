#ifndef SONIX_SCREENLINK_H
#define SONIX_SCREENLINK_H

#include <stdint.h>

// What the player and a plugin's program with the whole screen say to each other
// ("screen" in plugin.json; docs/guides/PLUGINS.md). Both sides are built from this
// file; a program talks through plugins/sdk/sonix.h rather than this.
//
// The program is started with two descriptors open: a socket, one message a packet,
// and memory it shares with the player. Pictures and sound go through the memory,
// everything else through the socket. All numbers are this processor's own.

#define SCREENLINK_VERSION 1
#define SCREENLINK_SOCKET 3
#define SCREENLINK_MEMORY 4

#define SCREENLINK_PICTURES 3
#define SCREENLINK_CHANGED 8
#define SCREENLINK_CONTACTS 5
#define SCREENLINK_SOUND_FRAMES 32768u // a power of two; a frame is two samples of 16 bits
#define SCREENLINK_TEXT_BYTES (128u * 1024u)

// Three pictures the size of the panel, RGB565 without gaps. One is on the screen, one
// is being drawn, and the third is `middle`: who finishes a picture trades it for the
// middle one with this bit set, who shows one trades its own for a middle with the bit.
// So neither side ever waits for the other or sees half a picture.
#define SCREENLINK_FRESH 4u

typedef struct {
	int16_t x, y, w, h;
} screenlink_area_t;

typedef struct {
	uint32_t version;
	uint32_t bytes;			// of all of it
	uint32_t width, height; // of the panel
	uint32_t pictures_at, sound_at, text_at;

	// How the player looks, colours as 0xRRGGBB.
	uint32_t dark, text_size; // 0, 1, 2
	uint32_t background, surface, text, dim, accent, on_accent;
	char language[8]; // "ru"

	volatile uint32_t middle;
	uint32_t number[SCREENLINK_PICTURES];		   // which one is in each, counted from 1
	screenlink_area_t changed[SCREENLINK_CHANGED]; // what the last ones changed, by number

	volatile uint32_t sound_put;	 // frames the program put into the ring, ever
	volatile uint32_t sound_taken;	 // frames the player took out of it
	volatile uint32_t sound_skip;	 // the ones before this are not wanted any more
	volatile uint32_t sound_hold;	 // not 0: take nothing, a pause
	volatile uint32_t clock_turn;	 // odd while the two below are being written
	volatile uint32_t sound_heard;	 // frames that have left the headphones
	volatile uint32_t sound_heard_at; // when that was: microseconds, CLOCK_MONOTONIC, cut to 32 bits
} screenlink_memory_t;

enum {
	// the player to the program
	SCREENLINK_TOUCH = 1, // `count` fingers are on the glass, `at` says where: all of them, every time
	SCREENLINK_KEY,		  // `a`: which button
	SCREENLINK_HIDE,	  // the screen went dark, or something of the player's is above it
	SCREENLINK_SHOW,	  // it is seen again
	SCREENLINK_MUTE,	  // the sound was given to somebody else; `a` 1: it was not to be had at all
	SCREENLINK_QUIT,	  // leave now
	SCREENLINK_PING,	  // are you there
	SCREENLINK_WRITTEN,	  // the text asked for, `a` x `b`, one byte of opacity a point
	SCREENLINK_PAD,		  // a gamepad: `a` all the buttons held (SCREENLINK_PAD_UP...), `b` how many pads there are

	// the program to the player
	SCREENLINK_HELLO = 64, // `a`: sound, frames a second, 0 for none; `b`: how many ms of it the card may hold
	SCREENLINK_PICTURE,	   // there is a new one
	SCREENLINK_WRITE,	   // draw `text`: `a` its size, `b` the width it may take, `c` SCREENLINK_BOLD...
	SCREENLINK_AWAKE,	   // `a`: the screen is not to go dark by itself
	SCREENLINK_SAY,		   // a short message over the picture
	SCREENLINK_PONG,
};

enum { SCREENLINK_KEY_PLAY = 1, SCREENLINK_KEY_NEXT, SCREENLINK_KEY_PREV };

// A gamepad's buttons by where they are, whatever is printed on them. YES and NO come
// together with the one of the four that means it: which one that is, differs.
enum {
	SCREENLINK_PAD_UP = 1 << 0,
	SCREENLINK_PAD_DOWN = 1 << 1,
	SCREENLINK_PAD_LEFT = 1 << 2,
	SCREENLINK_PAD_RIGHT = 1 << 3,
	SCREENLINK_PAD_SOUTH = 1 << 4,
	SCREENLINK_PAD_EAST = 1 << 5,
	SCREENLINK_PAD_WEST = 1 << 6,
	SCREENLINK_PAD_NORTH = 1 << 7,
	SCREENLINK_PAD_L = 1 << 8,
	SCREENLINK_PAD_R = 1 << 9,
	SCREENLINK_PAD_L2 = 1 << 10,
	SCREENLINK_PAD_R2 = 1 << 11,
	SCREENLINK_PAD_SELECT = 1 << 12,
	SCREENLINK_PAD_START = 1 << 13,
	SCREENLINK_PAD_HOME = 1 << 14, // also Select and Start together: not every pad has one
	SCREENLINK_PAD_L3 = 1 << 15,
	SCREENLINK_PAD_R3 = 1 << 16,
	SCREENLINK_PAD_YES = 1 << 17,
	SCREENLINK_PAD_NO = 1 << 18,
};

enum { SCREENLINK_BOLD = 1, SCREENLINK_CENTRE = 2, SCREENLINK_LINES = 8 }; // how many lines it may take, times this

typedef struct {
	int16_t x, y, id;
} screenlink_contact_t;

#define SCREENLINK_TEXT_MAX 480

typedef struct {
	uint16_t kind;
	uint16_t count; // of contacts, or bytes of text
	int32_t a, b, c;
	union {
		screenlink_contact_t at[SCREENLINK_CONTACTS];
		char text[SCREENLINK_TEXT_MAX];
	};
} screenlink_message_t;

#define SCREENLINK_HEAD 16 // a message without contacts or text

#endif
