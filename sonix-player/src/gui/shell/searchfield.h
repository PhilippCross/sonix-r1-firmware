#ifndef SEARCHFIELD_H
#define SEARCHFIELD_H

#include "lvgl/lvgl.h"
#include "src/gui/shell/gui.h"
#include "src/gui/shell/keyboard.h"

// The player's one search field: a pill under the heading with the magnifier
// at its left and, once something is typed, the cross that empties it at its
// right. The library, the search over everything and every service build it
// here, so that asking for music looks the same wherever it is asked for.

#define SEARCHFIELD_HEIGHT 60
// What the page puts under the field begins here, from the field's top: as near
// as leaves two results clear of the keyboard on the shorter screen.
#define SEARCHFIELD_BELOW (SEARCHFIELD_HEIGHT + 8)

// `hint` is a key of the language files. The field stands where a page's body
// begins, as wide as the body.
lv_obj_t *searchfield_create(lv_obj_t *screen, gui_config_t *cfg, const char *hint);

// Another hint, by its key: fitted to the field at any size of the text.
void searchfield_set_hint(lv_obj_t *field, const char *hint);

// The cross empties the field and brings the keyboard back. A page with more to
// put away than that says what here, and is asked instead.
void searchfield_on_clear(lv_obj_t *field, void (*clear)(void));

// The keyboard of the page, with the magnifier on its accent key.
keyboard_t *searchfield_keyboard(lv_obj_t *field, lv_event_cb_t on_accept);

// The field for a value that is put in place and not looked for: without the magnifier,
// and the accent key says "yes". Instead of searchfield_keyboard().
keyboard_t *searchfield_value(lv_obj_t *field, lv_event_cb_t on_accept);

// A fresh visit: the keyboard up and on its letters, the caret in the field.
void searchfield_begin(lv_obj_t *field);

// The row of filters under the field ("Tracks", "Albums", "Artists"): pills one
// after another over the whole width, sliding sideways where the language makes
// them longer than the screen. Fill it with sx_pill().
lv_obj_t *searchfield_filters(lv_obj_t *screen);

#endif
