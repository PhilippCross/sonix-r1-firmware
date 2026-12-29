#include "morepage.h"

#include "lvgl/lvgl.h"

#include "src/gui/audio/dacpage.h"
#include "src/gui/audio/metronomepage.h"
#include "src/gui/bluetooth/btreceiverpage.h"
#include "src/gui/ebook/ebookpage.h"
#include "src/gui/flappybird/flappybird.h"
#include "src/gui/gearboy/gearboypage.h"
#include "src/gui/shell/icons.h"
#include "src/system/audio/metronome.h"
#include "src/system/core/lang.h"

#include <stdio.h>

// What stands under a tool's name in the extended look of the tiles: what the
// tool is for. None of these has a count or a state worth a line -- both kinds
// of DAC are off whenever the tiles can be seen, being pages the player stays
// on while they run.
static void dac_description(char *text, size_t size) { snprintf(text, size, "%s", tr("tile_dac_sub")); }
static void bt_dac_description(char *text, size_t size) { snprintf(text, size, "%s", tr("tile_bt_dac_sub")); }
static void metronome_description(char *text, size_t size) { snprintf(text, size, "%d %s", metronome_bpm(), tr("unit_bpm")); }
#if GB_CORE
static void gearboy_description(char *text, size_t size) { snprintf(text, size, "%s", tr("tile_gearboy_sub")); }
#endif
static void books_description(char *text, size_t size) { snprintf(text, size, "%s", tr("tile_books_sub")); }
static void flappy_description(char *text, size_t size) { snprintf(text, size, "%s", tr("tile_flappy_sub")); }

bool morepage_tool_entry(home_item_t item, grid_entry_t *out) {
	if (!out)
		return false;
	switch (item) {
	case HOME_DAC:
		// Named for what it is wired with: the same mark answers two different
		// things now, this and the Bluetooth receiver below, and a tile that
		// says only "ЦАП" says nothing about which one you are opening.
		*out = (grid_entry_t){"home_dac_tile", &icon_menu_dac_tile, &dacpage_screen, NULL, dac_description};
		return true;
	case HOME_BT_DAC:
		// The receiver: the player as somebody else's speakers.  A screen rather
		// than an action, the same as the wired one -- it is a place the device
		// stays while it is being played through.
		*out = (grid_entry_t){"home_bt_dac", &icon_menu_bt_dac_tile, &btreceiverpage_screen, NULL, bt_dac_description};
		return true;
	case HOME_METRONOME:
		*out = (grid_entry_t){"metronome", &icon_menu_metronome_tile, &metronomepage_screen, NULL, metronome_description};
		return true;
#if GB_CORE
	// The Game Boy emulator. Present only when the binary was built with
	// GB=1 (see the Makefile).
	case HOME_GEARBOY:
		*out = (grid_entry_t){"gearboy", &icon_menu_gearboy_tile, &gearboypage_screen, NULL, gearboy_description};
		return true;
#endif
	case HOME_EBOOKS:
		// An action rather than a screen: the shelf reads the Ebook folder again
		// every time it is opened, so a book copied onto the card turns up
		// without a restart.
		*out = (grid_entry_t){"books", &icon_menu_books_tile, NULL, ebookpage_open, books_description};
		return true;
	case HOME_FLAPPY:
		// An action: the artwork is read from the resource tree on the way in.
		*out = (grid_entry_t){"flappy_bird", &icon_menu_flappy_bird_tile, NULL, flappybird_open, flappy_description};
		return true;
	default:
		return false;
	}
}

bool morepage_tool_available(home_item_t item) {
	grid_entry_t entry;
	return morepage_tool_entry(item, &entry);
}
