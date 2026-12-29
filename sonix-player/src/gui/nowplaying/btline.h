#ifndef BTLINE_H
#define BTLINE_H

#include <stdbool.h>
#include <stddef.h>

#include "lvgl/lvgl.h"

// ---------------------------------------------------------------------------
// What the Bluetooth link carries
//
// "LDAC 990 · 96 kHz", the same words as the headphones' row on the Bluetooth
// page, and when the track does not leave at its own rate, from which rate to
// which: "LDAC 990 · 44.1 → 48 kHz". That is the one thing about the sound a
// listener cannot otherwise see, and it changes with the "Sample rate" setting
// and with every track on "Follow the music".
//
// btline_compose() is what the rest of the interface asks for: the mini
// player's signal chain (sx_chain.h) says these words, and so does the block
// that a track's menu opens on the player.
//
// The line this module drew under the artist is gone from Now Playing, and
// with it the switch in Bluetooth audio settings that turned it off -- a switch
// for a line nobody is shown is only a thing to wonder about. btline_enabled()
// stays as the remembered answer ([bluetooth] nowplaying_details, on by
// default) for the widgets still built from it and for the interface test,
// which puts it either way and looks at what the block says then.
//
// UI thread only.
// ---------------------------------------------------------------------------

// Builds the line, hidden, as the last child of `parent` (the player's column
// with the title and the artist), so it follows them through every layout.
void btline_create(lv_obj_t *parent);

// Shows, hides or rewrites the line from the output and the track as they are
// now. Cheap: a few cached numbers when Bluetooth is not the output.
void btline_refresh(void);

// The line's text as it would be shown now -- "LDAC 990 · 96 kHz", "LDAC 990
// · 44.1 → 48 kHz" -- into `out`, or "" and false when the sound is not going
// to Bluetooth headphones. Whether the line is switched on does not matter
// here: this is for the 2.0 mini
// player's signal chain (sx_chain.h), which says the same thing.
bool btline_compose(char *out, size_t size);

bool btline_enabled(void);
void btline_set_enabled(bool on);

#endif /* BTLINE_H */
