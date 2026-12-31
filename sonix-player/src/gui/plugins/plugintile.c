#include "plugintile.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lvgl/src/misc/cache/instance/lv_image_cache.h"
#include "pluginpage.h"
#include "screenpage.h"
#include "src/gui/shell/icons.h"
#include "src/gui/streaming/spotifypage.h"
#include "src/gui/streaming/streaming.h"
#include "src/system/core/lang.h"
#include "src/system/core/utils.h"
#include "storepage.h"

typedef struct {
	bool taken, here, only_screen;
	plugin_kind_t kind;
	char id[PLUGIN_ID_SIZE], name[64], about[160];
	uint8_t *bits;
	lv_image_dsc_t tile, row;
} shown_t;

static shown_t shown[PLUGIN_SLOTS];

// The services whose pages the firmware has, and their tiles.
static const struct {
	const char *id;
	home_item_t home;
	void (*open)(void);
} SERVICE[] = {{"spotify", HOME_SPOTIFY, spotifypage_open}};

// What was a part of the player once has the tile it had, where it was put.
static const struct {
	const char *id;
	home_item_t home;
} WAS_OURS[] = {{"gameboy", HOME_GEARBOY}, {"metronome", HOME_METRONOME}};

static int service_of(const shown_t *plugin) {
	for (int i = 0; plugin->kind == PLUGIN_SERVICE && i < (int)(sizeof(SERVICE) / sizeof(SERVICE[0])); i++)
		if (!strcmp(SERVICE[i].id, plugin->id))
			return i;
	return -1;
}

static void picture(lv_image_dsc_t *out, const uint8_t *bits, int side) {
	*out = (lv_image_dsc_t){.header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_A8, .w = (uint32_t)side, .h = (uint32_t)side, .stride = (uint32_t)side}, .data_size = (uint32_t)(side * side), .data = bits};
}

static void read_all(void) {
	for (int i = 0; i < PLUGIN_SLOTS; i++) {
		shown_t *to = &shown[i];
		plugin_t plugin;
		to->taken = plugins_at(i, &plugin);
		if (!to->taken)
			continue;
		to->here = plugin.here;
		to->only_screen = plugin.only_screen;
		to->kind = plugin.kind;
		snprintf(to->id, sizeof(to->id), "%s", plugin.id);
		snprintf(to->name, sizeof(to->name), "%s", plugin.name);
		snprintf(to->about, sizeof(to->about), "%s", plugin.about);
		uint8_t bits[PLUGIN_ICON_BYTES];
		bool has = plugins_icon(i, bits);
		if (has && !to->bits)
			to->bits = malloc(sizeof(bits));
		if (has && to->bits) {
			lv_image_cache_drop(&to->tile);
			lv_image_cache_drop(&to->row);
			memcpy(to->bits, bits, sizeof(bits));
			picture(&to->tile, to->bits, PLUGIN_ICON_TILE);
			picture(&to->row, to->bits + PLUGIN_ICON_TILE * PLUGIN_ICON_TILE, PLUGIN_ICON_ROW);
			sx_glyph_pair(i, &to->row, &to->tile);
		} else if (!has) {
			// Not freed while a widget may still be showing it: the size is kept
			// for whoever takes the place next.
			to->tile.data = NULL;
		}
	}
}

static void changed_async(void *unused) {
	(void)unused;
	read_all();
	main_menu_reload();
	streaming_plugins_changed();
	storepage_plugins_changed();
}

static void changed(void) { gui_post(changed_async, NULL); }

void plugintile_init(void) {
	plugins_set_listener(changed);
	read_all();
}

static bool slot_ok(int slot) { return slot >= 0 && slot < PLUGIN_SLOTS && shown[slot].taken; }

const char *plugintile_name(int slot) { return slot_ok(slot) ? shown[slot].name : ""; }
const lv_image_dsc_t *plugintile_icon(int slot) { return slot_ok(slot) && shown[slot].tile.data ? &shown[slot].tile : &icon_menu_plugins_tile; }
const lv_image_dsc_t *plugintile_icon_row(int slot) { return slot_ok(slot) && shown[slot].tile.data ? &shown[slot].row : &icon_menu_plugins; }

home_item_t plugintile_home(int slot) {
	int service = slot_ok(slot) ? service_of(&shown[slot]) : -1;
	if (service >= 0)
		return SERVICE[service].home;
	for (size_t i = 0; slot_ok(slot) && i < sizeof(WAS_OURS) / sizeof(WAS_OURS[0]); i++)
		if (!strcmp(shown[slot].id, WAS_OURS[i].id))
			return WAS_OURS[i].home;
	return (home_item_t)(HOME_PLUGIN_1 + slot);
}

int plugintile_at(home_item_t item) {
	for (int i = 0; i < PLUGIN_SLOTS; i++)
		if (slot_ok(i) && plugintile_home(i) == item)
			return i;
	return -1;
}

void plugintile_open(int slot) {
	if (!slot_ok(slot))
		return;
	gui_init_rest();
	int service = service_of(&shown[slot]);
	if (service >= 0)
		SERVICE[service].open();
	else if (shown[slot].kind == PLUGIN_PAGES && shown[slot].here) {
		if (shown[slot].only_screen)
			screenpage_open(shown[slot].id, shown[slot].name, "");
		else
			pluginpage_open(shown[slot].id, shown[slot].name);
	}
	else
		storepage_open_plugin(shown[slot].id); // which says what is wrong
}

static void describe(int slot, char *text, size_t size) { snprintf(text, size, "%s", shown[slot].here ? shown[slot].about : tr("plugins_not_here")); }

// A tile's callbacks are told nothing about the tile.
#define PLACE(n)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                       \
	static void open_##n(void) { plugintile_open(n); }                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                         \
	static void describe_##n(char *text, size_t size) { describe(n, text, size); }
PLACE(0)
PLACE(1)
PLACE(2)
PLACE(3)
PLACE(4)
PLACE(5)
PLACE(6)
PLACE(7)
PLACE(8)
PLACE(9)
PLACE(10)
PLACE(11)
PLACE(12)
PLACE(13)
PLACE(14)
PLACE(15)
#undef PLACE

bool plugintile_entry(int slot, grid_entry_t *out) {
	static void (*const open[])(void) = {open_0, open_1, open_2, open_3, open_4, open_5, open_6, open_7, open_8, open_9, open_10, open_11, open_12, open_13, open_14, open_15};
	static void (*const about[])(char *, size_t) = {describe_0, describe_1, describe_2, describe_3, describe_4, describe_5, describe_6, describe_7, describe_8, describe_9, describe_10, describe_11, describe_12, describe_13, describe_14, describe_15};
	_Static_assert(sizeof(open) / sizeof(open[0]) == PLUGIN_SLOTS, "a place without its callbacks");
	if (!slot_ok(slot) || service_of(&shown[slot]) >= 0)
		return false;
	if (out)
		*out = (grid_entry_t){.label = shown[slot].name, .icon = plugintile_icon(slot), .action = open[slot], .subtitle = about[slot]};
	return true;
}

static void *rescan(void *unused) {
	(void)unused;
	thread_be_background("plugins");
	plugins_rescan();
	return NULL;
}

void plugintile_language_changed(void) {
	pthread_t thread;
	if (plugins_count() && pthread_create(&thread, NULL, rescan, NULL) == 0)
		pthread_detach(thread);
}
