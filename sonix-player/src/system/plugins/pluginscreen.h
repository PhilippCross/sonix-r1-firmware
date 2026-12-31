#ifndef SONIX_PLUGINSCREEN_H
#define SONIX_PLUGINSCREEN_H

#include <stdbool.h>
#include <stdint.h>

#include "screenlink.h"

// A plugin's program with the whole screen: a game, a film. It is a process of its own,
// so whatever happens in it the player goes on, and all it took is free once it is
// gone. It draws finished pictures and makes sound into memory shared with the player
// (screenlink.h); this side starts it, gives its sound to the headphones, tells it how
// much of that was heard, and ends it. src/gui/plugins/screenpage.c is the screen.
//
//     <screen> <argument>
//
// with the same environment as a page (pluginrun.h).

typedef enum {
	PLUGINSCREEN_LEFT,	   // by itself, all is well
	PLUGINSCREEN_NOT_HERE, // no card, or not the one with it
	PLUGINSCREEN_DAMAGED,  // its files are not the signed ones
	PLUGINSCREEN_FAILED,   // it could not be started, broke, or stopped answering
} pluginscreen_end_t;

typedef struct {
	int width, height; // of the panel
	bool dark;
	int text_size;
	uint32_t background, surface, text, dim, accent, on_accent; // 0xRRGGBB
} pluginscreen_look_t;

// What it wants of the screen. All of them on a thread of the link's own.
typedef struct {
	void (*picture)(void); // there is a new one: pluginscreen_picture()
	void (*write)(void);   // a text to be drawn: pluginscreen_writing()
	void (*say)(const char *text);
	void (*ended)(pluginscreen_end_t how, unsigned run);
} pluginscreen_ops_t;

// Starts it in the background; what runs already is ended first. The number that
// `ended` will say, 0 when there is no thread for it.
unsigned pluginscreen_start(const char *id, const char *argument, const pluginscreen_look_t *look, const pluginscreen_ops_t *ops);

// Ends it: it is asked to leave, and killed when it has not after two seconds.
// pluginscreen_leave() does not wait for that; pluginscreen_stop() does.
void pluginscreen_leave(void);
void pluginscreen_stop(void);

bool pluginscreen_running(void);
bool pluginscreen_awake(void); // it asked that the screen stays on, and it is what is on it
bool pluginscreen_sounds(void); // something of it is being played: with the screen dark as well

// The newest picture and what changed in it since the last one taken, which this lets
// go of. NULL when there is none yet; the same one again, with nothing changed, when
// there is no newer. On one thread only. It stays as it is until the next call, and
// may not be used after pluginscreen_forget().
const uint16_t *pluginscreen_picture(screenlink_area_t *changed);

// No picture is on the screen any more: the memory may go.
void pluginscreen_forget(void);

void pluginscreen_touch(const screenlink_contact_t *at, int count);
void pluginscreen_key(int key);
void pluginscreen_pad(uint32_t held, int pads); // SCREENLINK_PAD_UP...
void pluginscreen_seen(bool seen);

// The text to be drawn: its message, and where the points go, one byte of opacity each,
// SCREENLINK_TEXT_BYTES at most. False: there is none. Always answered.
bool pluginscreen_writing(screenlink_message_t *what, uint8_t **to);
void pluginscreen_written(int width, int height);

#endif
