#ifndef GUI_PLUGINTILE_H
#define GUI_PLUGINTILE_H

#include <stdbool.h>

#include "lvgl/lvgl.h"
#include "src/gui/shell/gridpage.h"
#include "src/gui/shell/main_menu.h"
#include "src/gui/shell/sx_sheet.h"
#include "src/system/plugins/plugins.h"

// A plugin as the interface shows it: its name, its picture and what a tap on it
// opens, by the place the player keeps for it (plugins.h). UI thread only.

// Before the home screen: the tiles ask from here on.
void plugintile_init(void);

// Good until the plugins change, when every page that shows them is told.
const char *plugintile_name(int slot);
const lv_image_dsc_t *plugintile_icon(int slot);	  // the size of a tile
const lv_image_dsc_t *plugintile_icon_row(int slot); // the size of a row

// The tile a plugin can have on the home screen: one of its own, or the one that was
// there before there were plugins, for the engine of a service and the Game Boy.
home_item_t plugintile_home(int slot);
int plugintile_at(home_item_t item); // and whose a tile is, -1: nobody's

// Whether the place has a tile of its own to offer, and the tile.
bool plugintile_entry(int slot, grid_entry_t *out);

void plugintile_open(int slot);

// What the plugins on the card have for a track, as lines of its menu, or, `album`, for
// the album whose first track it is. `path` is copied; only a file of its own on the
// card gets any. `player`: the menu is the player's, which is where going back leads
// then. Returns how many lines went in.
int plugintile_track_items(sx_sheet_item_t *items, int room, const char *path, bool album, bool player);

// The texts of the plugins are read again, in the other language.
void plugintile_language_changed(void);

#endif
