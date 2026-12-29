#ifndef GRIDPAGE_H
#define GRIDPAGE_H

#include <stdbool.h>
#include <stddef.h>

#include "src/gui/shell/gui.h"

#include "lvgl/lvgl.h"

// The tiled page layout, shared by the main menu and the Music section so the
// two look and behave identically.

typedef struct {
	const char *label;
	const lv_image_dsc_t *icon;

	// Where the tile goes. NULL for a section that does not exist yet: the
	// tile is dimmed and says so when tapped, rather than silently doing
	// nothing.
	lv_obj_t **target;

	// Alternative to `target` for tiles whose destination needs preparing
	// before it can be shown (the library index pages load their list first).
	// Checked only when `target` is NULL; entries that set neither are the
	// dimmed not-yet-available tiles.
	void (*action)(void);
	void (*subtitle)(char *text, size_t size);

	// Asked for by holding the tile rather than tapping it: the page's own
	// business, offered where the finger rested instead of choosing a section.
	// A tile that sets it answers a long press; the tap this LVGL still sends
	// when the finger lifts after the hold is swallowed, so holding a tile never
	// also opens it.
	void (*hold)(void);

	// For a tile that stands for something with a switch of its own (the
	// Networks page): whether it is on. Its plate then takes the accent. Such a
	// tile wears the extended look whichever one is chosen: what it says under
	// its name is what the page is opened for.
	bool (*active)(void);
} grid_entry_t;

// How tiles are drawn, on every page of them: the glyph large and in the
// middle with the name under it, or the glyph on a plate in the corner with
// the name and a line of what is behind the tile. Settings > Appearance.
typedef enum { GRID_LOOK_MINIMAL, GRID_LOOK_EXTENDED } grid_look_t;
grid_look_t gridpage_look(void);
// Kept, and put on every tile there is at once.
void gridpage_set_look(grid_look_t look);

// The word from a page that answers a hold itself: see gridpage.c.
void gridpage_hold_answered(void);

// Fills `screen` with a `columns` x `rows` grid of tiles sized from the config.
// The grid is also a surface the player can be dragged in from, including from
// the tiles themselves.
// `clear_corner_buttons` starts the grid below the floating back button and
// any icon in the opposite corner, so the cards never sit under them.
// Repaints one tile in place: its picture and its caption, so a page whose
// tiles change does not have to build its grid again.
void gridpage_set_tile(lv_obj_t *grid, int index, const lv_image_dsc_t *icon, const char *label);

lv_obj_t *gridpage_build(lv_obj_t *screen, gui_config_t *cfg, const grid_entry_t *entries, int count, int columns, int rows,
					bool clear_corner_buttons);

// Puts a different set of tiles on a grid gridpage_build() made, with the same
// arguments as it took: for a page whose tiles the user arranges.
void gridpage_set_entries(lv_obj_t *grid, gui_config_t *cfg, const grid_entry_t *entries, int count, int columns,
						  int rows, bool clear_corner_buttons);

// Lets a grid built with more entries than `columns` x `rows` scroll to the
// rest, the tiles keeping the size that grid gives them.
void gridpage_set_scrolling(lv_obj_t *grid);

// Shows the scrollbar of a grid that scrolls for a moment, so a page whose
// tiles run past the screen says so when it is opened. Nothing when the tiles
// all fit.
void gridpage_hint_scroll(lv_obj_t *grid);

// Puts a grid's subtitles back over what their sections say now. gridpage_build
// does this itself when the page loads, watching the screen it was given; a
// grid that lives inside a page of another screen never sees those events, so
// its owner calls this instead (the home screen's two pages).
void gridpage_refresh(lv_obj_t *grid);

// The tiles of a grid at `scale`/256 of their height, gathered to the middle of the
// page: the rearranging mode's step back (tileedit.c). It is the height the strip
// under them is made of; across they give up half as much, and the names need what
// is left. They really are that size --
// laid out and drawn as any tile is, nothing is scaled while it is drawn. What is
// written on them is laid out for `words`/256, which an animation gives as the size
// it is on its way to, so the names are fitted once and not on every step.
void gridpage_set_scale(lv_obj_t *grid, int scale, int words);

// Keeps `room` pixels at the bottom of a grid clear of tiles, for something of
// the owner's that lives there: the home screen's grids end above the two dots
// that say which of its pages is open.
void gridpage_reserve_bottom(lv_obj_t *grid, int room);

// What a section page shows instead of its tiles while its index is empty: a
// picture, a line saying a scan is needed and a Scan button calling `scan_cb`.
// Hidden until gridpage_show_empty() is told otherwise.
lv_obj_t *gridpage_empty_panel(lv_obj_t *screen, gui_config_t *cfg, const lv_image_dsc_t *icon, const char *text,
							   lv_event_cb_t scan_cb);

// Either the tiles or the panel.
void gridpage_show_empty(lv_obj_t *grid, lv_obj_t *panel, bool empty);

// The same panel saying there is no card instead -- none in the slot, or the
// card is at a computer over USB -- with no Scan button: the index lives on
// the card, so there is nothing to scan. While it shows, the card is looked
// for every second; when it is back, `card_back` is called (the page decides
// again between its tiles and the scan panel).
void gridpage_show_no_card(lv_obj_t *grid, lv_obj_t *panel, void (*card_back)(void));

#endif /* GRIDPAGE_H */
