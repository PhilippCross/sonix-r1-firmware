#include "storepage.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lvgl/src/misc/cache/instance/lv_image_cache.h"
#include "plugintile.h"
#include "src/gui/fonts/fonts.h"
#include "src/gui/nowplaying/player.h"
#include "src/gui/shell/confirm.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/main_menu.h"
#include "src/gui/shell/settingsrow.h"
#include "src/gui/shell/switcher.h"
#include "src/gui/shell/sx_card.h"
#include "src/gui/shell/sx_styles.h"
#include "src/gui/shell/sx_toast.h"
#include "src/gui/shell/theme.h"
#include "src/gui/shell/toast.h"
#include "src/gui/shell/units.h"
#include "src/gui/streaming/streaming.h"
#include "src/gui/streaming/svcui.h"
#include "src/system/core/lang.h"
#include "src/system/plugins/pluginstore.h"

#define POLL_MS 250
#define ICON_BYTES (PLUGIN_ICON_ROW * PLUGIN_ICON_ROW)
#define FRESH_MS (30 * 60 * 1000) // what the catalog said is good for this long

static gui_config_t *cfg;
static lv_obj_t *list_screen, *column, *spinner;
static lv_timer_t *poll_timer;
static bool asked;		   // the catalog was asked for since the player was turned on
static uint32_t asked_at;
static const char *asked_in; // the language it was read in
static pluginstore_result_t said; // of the last look at the catalog

static lv_obj_t *plugin_screen, *plugin_title, *card, *bar, *button, *open_button, *tile_card, *tile_switch, *text_card, *text_label, *remove_row;
static lv_obj_t *plugin_column;
static char open_id[PLUGIN_ID_SIZE];

static const char *result_tag(pluginstore_result_t result) {
	switch (result) {
	case PLUGINSTORE_NO_NETWORK:
		return "plugins_no_wifi";
	case PLUGINSTORE_NO_CARD:
		return "system_no_card";
	case PLUGINSTORE_NO_SPACE:
		return "system_update_no_space";
	case PLUGINSTORE_NOT_LOADED:
		return "plugins_not_loaded";
	case PLUGINSTORE_NOT_WRITTEN:
		return "plugins_not_written";
	case PLUGINSTORE_NOT_OURS:
		return "plugins_not_ours";
	default:
		return NULL;
	}
}

// A swipe that began on something is not a tap on it.
static bool dragged(void) { return player_sheet_drag_active() || switcher_back_drag_active(); }

static bool installed(const char *id, plugin_t *out) { return plugins_at(plugins_slot(id), out); }

static bool working_on(const char *id) {
	pluginstore_state_t state = pluginstore_state();
	return (state == PLUGINSTORE_INSTALLING || state == PLUGINSTORE_REMOVING) && !strcmp(pluginstore_working_on(), id);
}

// ---------------------------------------------------------------------------
// one plugin
// ---------------------------------------------------------------------------

typedef enum { DO_NOTHING, DO_INSTALL, DO_UPDATE, DO_REPAIR, DO_OPEN, DO_CANCEL } what_t;

// What the button of the open page does now.
static what_t what_now(const pluginstore_entry_t *entry, bool have, const plugin_t *plugin) {
	if (working_on(open_id))
		return pluginstore_state() == PLUGINSTORE_INSTALLING ? DO_CANCEL : DO_NOTHING;
	if (have && plugin->here && !plugin->damaged)
		return pluginstore_newer(plugin) && pluginstore_fits(entry) ? DO_UPDATE : DO_OPEN;
	if (!entry || !pluginstore_fits(entry))
		return DO_NOTHING;
	return have && plugin->here ? DO_REPAIR : DO_INSTALL;
}

static void line_add(char *line, size_t size, const char *more) {
	size_t used = strlen(line);
	if (more[0])
		snprintf(line + used, size - used, "%s%s", used ? "\n" : "", more);
}

static void refresh_plugin(void) {
	if (!plugin_screen || !open_id[0])
		return;
	const pluginstore_entry_t *entry = pluginstore_find(open_id);
	plugin_t plugin;
	bool have = installed(open_id, &plugin);
	what_t what = what_now(entry, have, &plugin);
	const char *name = have ? plugintile_name(plugins_slot(open_id)) : entry ? entry->plugin.name : open_id;
	settingsrow_title_text(plugin_title, name);

	char line[400] = "", part[200], size[32] = "";
	const char *author = entry ? entry->plugin.author : "", *version = have && plugin.version[0] ? plugin.version : entry ? entry->plugin.version : "";
	snprintf(part, sizeof(part), tr("plugins_version"), version);
	sx_card_title(card, version[0] ? part : name);
	if (entry && what != DO_OPEN)
		units_bytes(size, sizeof(size), entry->size);
	snprintf(line, sizeof(line), "%s%s%s", size, size[0] && author[0] ? " \xC2\xB7 " : "", author);
	if (!entry && !have)
		line_add(line, sizeof(line), pluginstore_state() == PLUGINSTORE_LOADING ? tr("loading") : tr(result_tag(said) ? result_tag(said) : "plugins_no_catalog"));
	if (what == DO_CANCEL) {
		char got[32];
		units_bytes(got, sizeof(got), (long long)entry->size * pluginstore_percent() / 100);
		snprintf(part, sizeof(part), "%s: %s / %s", tr("downloading"), got, size);
		line_add(line, sizeof(line), part);
	} else if (have && !plugin.here)
		line_add(line, sizeof(line), tr("plugins_not_here"));
	else if (have && plugin.damaged)
		line_add(line, sizeof(line), tr("plugins_damaged"));
	if (entry && !pluginstore_fits(entry)) {
		snprintf(part, sizeof(part), tr("plugins_needs"), entry->plugin.needs);
		line_add(line, sizeof(line), part);
	}
	sx_card_subtitle(card, line, false);
	lv_obj_set_hidden(bar, what != DO_CANCEL);
	if (what == DO_CANCEL)
		sx_card_bar_set(bar, pluginstore_percent());

	char update[96];
	snprintf(update, sizeof(update), tr("plugins_update_to"), entry ? entry->plugin.version : "");
	const char *const caption[] = {[DO_NOTHING] = "", [DO_INSTALL] = tr("plugins_install"), [DO_UPDATE] = update, [DO_REPAIR] = tr("plugins_reinstall"), [DO_OPEN] = tr("plugins_open"), [DO_CANCEL] = tr("cancel")};
	lv_obj_set_hidden(button, what == DO_NOTHING);
	lv_label_set_text(lv_obj_get_child(button, 0), caption[what]);
	sx_pill_set_active(button, what != DO_CANCEL);
	lv_obj_set_hidden(open_button, what != DO_UPDATE); // the one it has works meanwhile
	lv_label_set_text(lv_obj_get_child(open_button, 0), caption[DO_OPEN]);

	bool settled = have && !working_on(open_id);
	lv_obj_set_hidden(tile_card, !settled);
	lv_obj_set_hidden(remove_row, !settled);
	if (settled)
		lv_obj_set_state(tile_switch, LV_STATE_CHECKED, main_menu_contains(plugintile_home(plugins_slot(open_id))));

	// The catalog tells it at length; without one there is the line of the tile.
	const char *text = entry ? entry->plugin.text[0] ? entry->plugin.text : entry->plugin.about : have ? plugin.about : "";
	lv_obj_set_hidden(text_card, !text[0]);
	sx_set_text(text_label, text);
}

static void start_poll(void) { lv_timer_resume(poll_timer); }
static void look(void);

static void button_cb(lv_event_t *e) {
	(void)e;
	if (dragged())
		return;
	const pluginstore_entry_t *entry = pluginstore_find(open_id);
	plugin_t plugin;
	bool have = installed(open_id, &plugin);
	switch (what_now(entry, have, &plugin)) {
	case DO_OPEN:
		plugintile_open(plugins_slot(open_id));
		return;
	case DO_CANCEL:
		pluginstore_cancel();
		return;
	case DO_INSTALL:
	case DO_UPDATE:
	case DO_REPAIR: {
		int here = 0;
		plugin_t other;
		for (int i = 0; i < PLUGIN_SLOTS; i++)
			here += plugins_at(i, &other) && other.here;
		if (!have && here == PLUGIN_SLOTS) {
			toast_error("plugins_full");
			return;
		}
		if (!pluginstore_install(open_id)) {
			toast_plain("system_update_busy");
			return;
		}
		start_poll();
		refresh_plugin();
		return;
	}
	default:
		return;
	}
}

static void open_cb(lv_event_t *e) {
	(void)e;
	if (!dragged())
		plugintile_open(plugins_slot(open_id));
}

static void tile_cb(lv_event_t *e) {
	(void)e;
	int slot = plugins_slot(open_id);
	if (slot < 0)
		return;
	home_item_t item = plugintile_home(slot);
	if (!lv_obj_has_state(tile_switch, LV_STATE_CHECKED))
		main_menu_hide(item);
	else if (!main_menu_move(item, main_menu_count())) {
		toast_error("hometiles_full");
		lv_obj_set_state(tile_switch, LV_STATE_CHECKED, false);
	}
}

static void remove_confirmed(void *unused) {
	(void)unused;
	int slot = plugins_slot(open_id);
	if (slot < 0)
		return;
	if (!pluginstore_remove(open_id)) {
		toast_plain("system_update_busy");
		return;
	}
	main_menu_hide(plugintile_home(slot));
	start_poll();
	refresh_plugin();
}

static void remove_cb(lv_event_t *e) {
	(void)e;
	confirm_show("plugins_remove", "plugins_remove_confirm", "delete", remove_confirmed, NULL);
}

static void plugin_loaded_cb(lv_event_t *e) {
	(void)e;
	refresh_plugin();
}

static void build_plugin(void) {
	if (plugin_screen)
		return;
	plugin_screen = lv_obj_create(NULL);
	plugin_column = settingsrow_page(plugin_screen, cfg, "plugins");
	plugin_title = settingsrow_page_title(plugin_screen);
	settingsrow_title_corner_slots(plugin_title, cfg, 0);
	card = sx_card_create(plugin_column);
	sx_card_title(card, "");
	sx_card_subtitle(card, "", false);
	bar = sx_card_bar(card, 0);
	button = sx_card_action(card, "", button_cb, NULL);
	open_button = sx_card_action(card, "", open_cb, NULL);
	tile_card = settingsrow_switch_card(plugin_column, "plugins_home_tile", "plugins_home_tile_note", &tile_switch, tile_cb);
	text_card = sx_card_create(plugin_column);
	text_label = lv_label_create(text_card);
	lv_label_set_long_mode(text_label, LV_LABEL_LONG_WRAP);
	lv_obj_set_width(text_label, lv_pct(100));
	lv_obj_add_style(text_label, &sx_style_panel_text, 0);
	lv_obj_set_style_text_font(text_label, &font_ui_22, 0);
	lv_obj_set_style_text_line_space(text_label, 4, 0);
	remove_row = settingsrow_action(plugin_column, "plugins_remove", remove_cb, NULL);
	switcher_attach_back_gesture(plugin_screen);
	lv_obj_add_event_cb(plugin_screen, plugin_loaded_cb, LV_EVENT_SCREEN_LOADED, NULL);
}

void storepage_open_plugin(const char *id) {
	gui_init_rest();
	build_plugin();
	snprintf(open_id, sizeof(open_id), "%s", id);
	refresh_plugin();
	lv_obj_scroll_to_y(plugin_column, 0, LV_ANIM_OFF);
	switch_screen(plugin_screen);
	// Named by something else than the list, which was not read yet.
	if (!pluginstore_find(id) && !plugins_known(id) && pluginstore_available() && !pluginstore_busy())
		look();
}

// ---------------------------------------------------------------------------
// all of them
// ---------------------------------------------------------------------------

static char row_ids[PLUGIN_SLOTS + 64][PLUGIN_ID_SIZE];
static lv_image_dsc_t row_icons[PLUGIN_SLOTS + 64];
static uint8_t *row_bits; // the pictures of the rows: the catalog they came in may be read anew

static void row_cb(lv_event_t *e) {
	if (dragged())
		return;
	storepage_open_plugin(lv_event_get_user_data(e));
}

static void add_row(int at, const char *id, const char *name, const char *about, const char *value, bool lit, const lv_image_dsc_t *icon) {
	snprintf(row_ids[at], sizeof(row_ids[at]), "%s", id);
	lv_obj_t *row = sx_card_create(column);
	sx_card_title(row, name);
	if (about[0])
		sx_card_subtitle(row, about, false);
	lv_obj_t *glyph = sx_card_icon(row, icon);
	lv_obj_add_style(glyph, &sx_style_icon_accent, 0);
	lv_obj_t *label = sx_card_value(row, value);
	if (lit)
		lv_obj_add_style(label, &sx_style_text_accent, 0);
	sx_card_chevron(row);
	sx_card_on_click(row, row_cb, row_ids[at]);
}

static void retry_cb(lv_event_t *e);

static void refresh_list(void) {
	if (!column)
		return;
	int scroll = lv_obj_get_scroll_y(column);
	lv_obj_clean(column);
	free(row_bits);
	row_bits = NULL;
	int at = 0, have = 0, others = 0;
	plugin_t plugin;
	for (int i = 0; i < PLUGIN_SLOTS; i++)
		have += plugins_at(i, NULL);
	for (int i = 0; i < pluginstore_count(); i++)
		others += !plugins_known(pluginstore_at(i)->plugin.id);

	const char *trouble = pluginstore_state() == PLUGINSTORE_LOADING ? NULL : result_tag(said);
	if (trouble) {
		lv_obj_t *note = sx_card_create(column);
		sx_card_title(note, tr("plugins_no_catalog"));
		sx_card_subtitle(note, tr(trouble), false);
		sx_card_action(note, tr("stream_retry"), retry_cb, NULL);
	}
	if (have)
		settingsrow_group(column, "plugins_installed", -1);
	for (int i = 0; i < PLUGIN_SLOTS; i++) {
		if (!plugins_at(i, &plugin))
			continue;
		bool newer = pluginstore_newer(&plugin);
		add_row(at++, plugin.id, plugin.name, !plugin.here ? tr("plugins_not_here") : plugin.damaged ? tr("plugins_damaged") : plugin.about, newer ? tr("plugins_newer") : plugin.version, newer, plugintile_icon_row(i));
	}
	if (others) {
		settingsrow_group(column, "plugins_available", -1);
		row_bits = malloc((size_t)others * ICON_BYTES);
	}
	int drawn = 0;
	for (int i = 0; i < pluginstore_count() && at < (int)(sizeof(row_ids) / sizeof(row_ids[0])); i++) {
		const pluginstore_entry_t *entry = pluginstore_at(i);
		if (plugins_known(entry->plugin.id))
			continue;
		char size[32];
		units_bytes(size, sizeof(size), entry->size);
		const lv_image_dsc_t *icon = &icon_menu_plugins;
		if (entry->plugin.has_icon && row_bits) {
			uint8_t *bits = row_bits + drawn++ * ICON_BYTES;
			memcpy(bits, entry->plugin.icon + PLUGIN_ICON_TILE * PLUGIN_ICON_TILE, ICON_BYTES);
			lv_image_cache_drop(&row_icons[at]);
			row_icons[at] = (lv_image_dsc_t){.header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_A8, .w = PLUGIN_ICON_ROW, .h = PLUGIN_ICON_ROW, .stride = PLUGIN_ICON_ROW}, .data_size = ICON_BYTES, .data = bits};
			icon = &row_icons[at];
		}
		add_row(at, entry->plugin.id, entry->plugin.name, entry->plugin.about, size, false, icon);
		at++;
	}
	if (!at && !trouble && pluginstore_state() != PLUGINSTORE_LOADING)
		svcui_note(column, tr("plugins_none"));
	else if (at)
		svcui_note(column, tr("plugins_note"));
	lv_obj_set_hidden(spinner, pluginstore_state() != PLUGINSTORE_LOADING || at > 0);
	lv_obj_update_layout(column);
	lv_obj_scroll_to_y(column, scroll, LV_ANIM_OFF);
}

static void look(void) {
	if (!pluginstore_load())
		return;
	asked = true;
	asked_at = lv_tick_get();
	asked_in = plugins_language();
	said = PLUGINSTORE_OK;
	start_poll();
	refresh_list();
}

static void retry_cb(lv_event_t *e) {
	(void)e;
	look();
}

static void refresh_cb(lv_event_t *e) {
	(void)e;
	if (pluginstore_busy())
		toast_plain("system_update_busy");
	else
		look();
}

static void finished(void) {
	char id[PLUGIN_ID_SIZE], text[256];
	snprintf(id, sizeof(id), "%s", pluginstore_working_on());
	pluginstore_result_t result = pluginstore_result();
	pluginstore_acknowledge();
	lv_timer_pause(poll_timer);
	if (!id[0]) {
		said = result;
		asked = asked && result != PLUGINSTORE_CANCELLED;
		refresh_list();
		refresh_plugin();
		main_menu_refresh(); // the tile says how many are waiting to be renewed
		return;
	}
	const pluginstore_entry_t *entry = pluginstore_find(id);
	plugin_t plugin;
	bool have = installed(id, &plugin);
	if (result == PLUGINSTORE_OK) {
		snprintf(text, sizeof(text), tr(have ? "plugins_done" : "plugins_removed"), have ? plugin.name : entry ? entry->plugin.name : id);
		sx_toast(text);
		if (have && plugin.kind == PLUGIN_SERVICE)
			streaming_service_add(plugin.id);
		if (!have && !entry && plugin_screen && lv_screen_active() == plugin_screen && !strcmp(id, open_id))
			storepage_open();
	} else if (result_tag(result))
		toast_error(result_tag(result));
	refresh_list();
	refresh_plugin();
}

static void poll_cb(lv_timer_t *timer) {
	(void)timer;
	pluginstore_state_t state = pluginstore_state();
	if (state == PLUGINSTORE_FINISHED)
		finished();
	else if (state == PLUGINSTORE_INSTALLING && lv_screen_active() == plugin_screen)
		refresh_plugin();
	else if (state == PLUGINSTORE_LOADING && column && lv_screen_active() == list_screen && !lv_obj_is_hidden(spinner) && pluginstore_count())
		refresh_list(); // the copy on the card, while the page is asked
}

static void list_loaded_cb(lv_event_t *e) {
	(void)e;
	refresh_list();
	if (pluginstore_available() && (!asked || asked_in != plugins_language() || lv_tick_elaps(asked_at) > FRESH_MS || said != PLUGINSTORE_OK))
		look();
}

static void build_list(void) {
	if (list_screen)
		return;
	list_screen = lv_obj_create(NULL);
	column = settingsrow_page(list_screen, cfg, "plugins");
	settingsrow_title_corner_slots(settingsrow_page_title(list_screen), cfg, 1);
	svcui_header_button(list_screen, cfg, 0, &icon_refresh, refresh_cb, NULL);
	spinner = svcui_spinner(list_screen);
	switcher_attach_back_gesture(list_screen);
	lv_obj_add_event_cb(list_screen, list_loaded_cb, LV_EVENT_SCREEN_LOADED, NULL);
}

void storepage_open(void) {
	gui_init_rest();
	build_list();
	refresh_list();
	if (lv_screen_active() == plugin_screen && plugin_screen)
		switch_screen_return_to(list_screen); // the plugin it stood for is gone
	else
		switch_screen(list_screen);
}

void storepage_description(char *text, size_t size) {
	int newer = pluginstore_updates(), have = plugins_count();
	if (newer)
		snprintf(text, size, tr("plugins_updates_n"), newer);
	else if (have)
		snprintf(text, size, tr("plugins_installed_n"), have);
	else
		snprintf(text, size, "%s", tr("plugins_tile_sub"));
}

void storepage_plugins_changed(void) {
	refresh_list();
	refresh_plugin();
}

void storepage_init(gui_config_t *config) {
	cfg = config;
	poll_timer = lv_timer_create(poll_cb, POLL_MS, NULL);
	lv_timer_pause(poll_timer);
}
