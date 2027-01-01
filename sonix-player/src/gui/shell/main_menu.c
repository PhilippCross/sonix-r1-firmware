#include "main_menu.h"
#include "bookresume.h"
#include "confirm.h"
#include "icons.h"
#include "morepage.h"
#include "playbackplace.h"
#include "settingsrow.h"
#include "lvgl/src/misc/lv_area_private.h"
#include "src/gui/fonts/fonts.h"
#include "src/gui/library/audiobooks.h"
#include "src/gui/library/browser.h"
#include "src/gui/library/filespage.h"
#include "src/gui/library/medialist.h"
#include "src/gui/library/music.h"
#include "src/gui/library/search.h"
#include "src/gui/library/searchall.h"
#include "src/gui/library/searchsource.h"
#include "src/gui/library/shufflecard.h"
#include "src/gui/nowplaying/coverflow.h"
#include "src/gui/nowplaying/player.h"
#include "src/gui/plugins/plugintile.h"
#include "src/gui/plugins/storepage.h"
#include "src/gui/settings/hometiles.h"
#include "src/gui/settings/settings.h"
#include "src/gui/streaming/streaming.h"
#include "src/gui/streaming/yandexpage.h"
#include "switcher.h"
#include "src/gui/shell/sx_fade.h"
#include "sx_frame.h"
#include "sx_mini.h"
#include "sx_palette.h"
#include "sx_sheet.h"
#include "sx_toast.h"
#include "sx_styles.h"
#include "sx_toast.h"
#include "sx_tokens.h"
#include "tileedit.h"

#include <stdlib.h>
#include "theme.h"
#include "toast.h"
#include "touch.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#ifdef SONIX_ZVUK
#include "src/gui/streaming/zvukpage.h"
#endif
#include "src/gui/wireless/wireless.h"
#include "src/system/bluetooth/bluetooth.h"
#include "src/system/core/config.h"
#include "src/system/core/lang.h"
#include "src/system/library/audiobookdb.h"
#include "src/system/net/wifi.h"
#include "src/system/plugins/pluginstore.h"
#include "src/system/streaming/yandex.h"
#ifdef SONIX_ZVUK
#include "src/system/streaming/zvuk.h"
#endif

lv_obj_t *main_menu_screen;
static gui_config_t *page_cfg;

// The home screen is a row of pages, six tiles to a page, and slides between
// them the way a launcher does: the tiles run from one page into the next in
// the order they are arranged in. The search has a page to itself so it never
// stands over a tile, and that page stands to the LEFT of the tiles: from the
// first page a swipe to the right brings it out, a swipe back to the left puts
// it away. A swipe turns a page; a dot for every page says which one is under
// your eyes.
#define HOME_PAGES_MAX 8
static lv_obj_t *pager;
static lv_obj_t *page_box[HOME_PAGES_MAX];	// one page, six tiles to it
static lv_obj_t *page_grid[HOME_PAGES_MAX];
static lv_obj_t *page_dot[HOME_PAGES_MAX + 1];
static int pages_n;	// pages of tiles there are
static int dots_n;	// the pages of tiles the row can show
static int settled_page;	// the page the row came to rest on: how far a swipe may take it
static lv_obj_t *empty_box; // what the launcher says with no tile left on it

#define PAGE_DOT_D 8	// a dot's diameter
#define PAGE_DOT_GAP 12	// between two dots
// Above the bottom slot, whatever stands in it: the mini player once something
// has played, the "Shuffle all music" card before that.
#define PAGE_DOT_BOTTOM 16
// The room the dots take, kept clear at the bottom of every page so a scrolled
// page does not leave its last row under them.
#define PAGE_DOT_ROOM 24
static home_item_t order[HOME_ITEM_COUNT];
static int drawn_at[HOME_ITEM_COUNT]; // slot on the screen -> place in the row of names

// Where a tile stands in the row of them; -1 when it is on no page.
static int position_of(home_item_t item);
// The page the row of tiles is turned to, asked by the rearranging mode when a
// carrying hand comes to the edge of what is shown.
static void page_show(int page);
// The page of the row that is in front, which is where the mode measures from.
static lv_obj_t *edit_anchor(void);
// The dots, laid out again whenever the bottom slot changes its height.
static void page_dots_place(void);
// Which of them is the page under your eyes.
static void page_dots_update(void);
// The page the row of tiles is lying on now.
static int page_current(void);
static int order_n;
static bool loaded;
static void row_put_back(void);
// UI-thread-only preference for this process; no configuration writes.
static int last_search_scope = -1;
static struct {
	home_item_t source;
	lv_obj_t *screen;
	lv_obj_t *field;
	lv_obj_t *title;
} search_inputs[SEARCH_SOURCE_MAX + 2];
static char shared_search_query[256];
static int search_input_count;
static const char *ids[] = {"music", "streaming", "networks", "audiobooks", "settings", "continue_book", "tidal", "qobuz", "radio", "podcasts", "subsonic", "yandex", "zvuk", "music_all", "music_albums", "music_artists", "music_album_artists", "music_genres", "music_years", "music_favourites", "music_most_played", "music_recent_added", "music_recent_played", "music_playlists", "music_browse", "search", "files", "yandex_wave", "yandex_liked", "spotify", "zvuk_wave", "dac", "metronome", "gearboy", "ebook", "flappy", "bt_dac", "plugins", "plugin1", "plugin2", "plugin3", "plugin4", "plugin5", "plugin6", "plugin7", "plugin8", "plugin9", "plugin10", "plugin11", "plugin12", "plugin13", "plugin14", "plugin15", "plugin16"};
static const char *tags[] = {"music", "streaming", "wireless", "audiobooks", "settings", "home_resume_book_short", "tidal", "qobuz", "radio", "podcasts", "subsonic", "yandex", "zvuk", "music_all_tracks", "albums", "artists", "music_album_artists", "music_genres", "music_year", "favourites", "music_most_played", "music_recently_added", "queue_history", "playlists", "music_browse", "home_search", "tile_files", "yandex_my_wave", "yandex_liked", "spotify", "zvuk_wave", "home_dac_tile", "", "", "books", "flappy_bird", "home_bt_dac", "plugins", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", ""}; // a plugin has a name of its own
static const lv_image_dsc_t *icons[] = {&icon_menu_music_tile, &icon_menu_streaming_tile, &icon_menu_wireless_tile, &icon_menu_audiobooks_tile, &icon_menu_settings_tile, &icon_menu_audiobook_continue_tile};

_Static_assert(sizeof(ids) / sizeof(ids[0]) == HOME_ITEM_COUNT, "Home IDs must match items");
_Static_assert(sizeof(tags) / sizeof(tags[0]) == HOME_ITEM_COUNT, "Home tags must match items");
_Static_assert(HOME_ITEM_COUNT - HOME_PLUGIN_1 == PLUGIN_SLOTS, "A tile for every plugin");
_Static_assert(HOME_MUSIC_BROWSE - HOME_MUSIC_ALL + 1 == MUSIC_TILE_COUNT, "Music shortcuts must match tiles");

static bool valid(home_item_t item) { return item >= 0 && item < HOME_ITEM_COUNT; }
// The Game Boy and the metronome were parts of the player once: the plugins they became
// have those tiles, where they were put.
static bool is_plugin(home_item_t item) { return (item >= HOME_PLUGIN_1 && item <= HOME_PLUGIN_16) || item == HOME_GEARBOY || item == HOME_METRONOME; }
static bool contains(home_item_t item) {
	for (int i = 0; i < order_n; i++)
		if (order[i] == item)
			return true;
	return false;
}
// What every player shows, arranged or not: the sections, then the tools. The
// music shortcuts and the streaming services a player is not subscribed to
// wait in the "add" list until something asks for them.
// None of them may go missing from that list: a tile taken off has to be
// somewhere to be put back from (hometiles.c, the categories).
static const home_item_t canonical[] = {HOME_MUSIC, HOME_STREAMING, HOME_NETWORKS, HOME_AUDIOBOOKS, HOME_SETTINGS, HOME_CONTINUE_BOOK, HOME_DAC, HOME_BT_DAC, HOME_EBOOKS, HOME_FILES, HOME_FLAPPY, HOME_PLUGINS};

// The tiles of that list the listener took off the launcher. Remembered by
// name next to the row itself: without it a tile taken off was a tile the
// saved row did not mention, which is what a newly gained one looks like, and
// every restart brought it back.
static bool taken_off[HOME_ITEM_COUNT];

static bool is_canonical(home_item_t item) {
	for (unsigned i = 0; i < sizeof(canonical) / sizeof(canonical[0]); i++)
		if (canonical[i] == item)
			return true;
	return false;
}

// A player that gained a section or a tool since the tiles were last laid out
// shows it on a page of its own rather than hiding it somewhere unreachable.
// A launcher already full keeps what it has: the newcomer waits in the "add"
// list, and is not sprung on the listener the day a place falls free.
static void fill_missing(void) {
	for (unsigned i = 0; i < sizeof(canonical) / sizeof(canonical[0]); i++) {
		home_item_t item = canonical[i];
		if (taken_off[item] || contains(item) || !main_menu_available(item))
			continue;
		if (order_n < HOME_TILE_LIMIT)
			order[order_n++] = item;
		else
			taken_off[item] = true;
	}
}
static void defaults(void) {
	memset(taken_off, 0, sizeof(taken_off));
	order_n = 0;
	fill_missing();
}

// The settings the row of names is kept in. One holds 127 characters and the
// twenty-four longest names take 309 with their commas, so the row runs on from
// one into the next, always between two names: a break wastes no more than the
// longest name and its comma, and three settings hold 341 at the worst.
static const char *const row_keys[] = {"tiles", "tiles_more", "tiles_rest"};
#define ROW_KEYS_N ((int)(sizeof(row_keys) / sizeof(row_keys[0])))

// One setting's worth of names: into the row of tiles, or among those taken off.
static void parse_saved(const char *key, bool off) {
	char value[CONFIG_VALUE_SIZE] = "";
	config_get_copy("home", key, "", value, sizeof(value));
	for (const char *at = value; *at;) {
		size_t length = strcspn(at, ",");
		for (int i = 0; i < HOME_ITEM_COUNT; i++) {
			home_item_t item = (home_item_t)i;
			if (strlen(ids[i]) != length || strncmp(at, ids[i], length) != 0)
				continue;
			if (off)
				taken_off[item] = true;
			// The search has a page of its own beside the tiles and is never one
			// of them; an old row that still names it would lose a place to it.
			else if (item != HOME_SEARCH && order_n < HOME_TILE_LIMIT && !contains(item) && main_menu_available(item))
				order[order_n++] = item;
		}
		at += length;
		if (*at == ',')
			at++;
	}
}
static void load(void) {
	if (loaded)
		return;
	loaded = true;
	memset(taken_off, 0, sizeof(taken_off));
	order_n = 0;
	for (int k = 0; k < ROW_KEYS_N; k++)
		parse_saved(row_keys[k], false);
	parse_saved("tiles_hidden", true);
	// Nothing saved at all is a player that has never been arranged, and gets
	// every section and tool this way; a launcher emptied on purpose stays so.
	fill_missing();
}
int main_menu_count(void) {
	load();
	return order_n;
}
home_item_t main_menu_at(int pos) {
	load();
	return pos >= 0 && pos < order_n ? order[pos] : HOME_ITEM_COUNT;
}
bool main_menu_contains(home_item_t item) {
	load();
	return contains(item);
}
bool main_menu_available(home_item_t item) {
	if (item == HOME_YANDEX_WAVE || item == HOME_YANDEX_LIKED)
		return streaming_home_entry("yandex", NULL);
	// A service like the others, only numbered after the music shortcuts: a
	// player without its engine has no such tile to offer.
	if (item == HOME_SPOTIFY)
		return streaming_home_entry(ids[item], NULL);
	if (item == HOME_ZVUK_WAVE)
		return streaming_home_entry("zvuk", NULL);
	if (item == HOME_PLUGINS)
		return pluginstore_available() || plugins_count();
	if (is_plugin(item))
		return plugintile_entry(plugintile_at(item), NULL);
	if (item >= HOME_DAC)
		return morepage_tool_available(item);
	return valid(item) && (item <= HOME_CONTINUE_BOOK || item >= HOME_MUSIC_ALL || streaming_home_entry(ids[item], NULL));
}
const char *main_menu_tag(home_item_t item) { return is_plugin(item) ? plugintile_name(plugintile_at(item)) : valid(item) ? tags[item] : "more"; }
static const lv_image_dsc_t *home_tile_glyph(home_item_t item) {
	if (item == HOME_YANDEX_WAVE || item == HOME_ZVUK_WAVE)
		return &icon_menu_tidal_tile;
	if (item == HOME_YANDEX_LIKED)
		return &icon_menu_favourites_tile;
	grid_entry_t entry;
	if (item >= HOME_MUSIC_ALL && item <= HOME_MUSIC_BROWSE && music_home_entry((music_tile_t)(item - HOME_MUSIC_ALL), &entry))
		return entry.icon;
	if (item == HOME_SEARCH)
		return &icon_search_tile;
	if (item == HOME_FILES)
		return &icon_menu_file_explorer_tile;
	if (item == HOME_PLUGINS)
		return &icon_menu_plugins_tile;
	if (is_plugin(item))
		return plugintile_icon(plugintile_at(item));
	if (item >= HOME_DAC && morepage_tool_entry(item, &entry))
		return entry.icon;
	if (((item > HOME_CONTINUE_BOOK && item <= HOME_ZVUK) || item == HOME_SPOTIFY) && streaming_home_entry(ids[item], &entry))
		return entry.icon;
	return item >= 0 && item <= HOME_CONTINUE_BOOK ? icons[item] : &icon_menu_more_tile;
}

// Whoever asks from outside the launcher is not drawing a tile: the settings list of
// home tiles and the sheet that adds one both want the mark at the size a row was
// built around, so the tile glyph is turned back here.
const lv_image_dsc_t *main_menu_icon(home_item_t item) { return sx_glyph_normal(home_tile_glyph(item)); }

static void music_description(char *text, size_t size) {
	if (!gui_card_available())
		snprintf(text, size, "%s", tr("home_card_unavailable"));
	else {
		shufflecard_tracks_description(text, size);
		char place[256] = "";
		if (!switcher_browse_description("music", place, sizeof(place)))
			playbackplace_description("music", place, sizeof(place));
		// This names the tile's destination, not the currently playing source.
		if (place[0])
			snprintf(text, size, tr("home_return_to_place"), place);
	}
}

static void open_music_place(void) {
	if (switcher_browse_open("music"))
		return;
	// Keep the ordinary Music section one visible Back away from its source.
	switch_screen(music_screen);
	if (!browser_open_playback_place())
		medialist_open_playback_place();
}
static void books_description(char *text, size_t size) {
	if (!gui_card_available())
		snprintf(text, size, "%s", tr("home_card_unavailable"));
	else
		snprintf(text, size, tr("home_books_n"), LV_MAX(audiobookdb_count(), 0));
}
static void files_description(char *text, size_t size) { snprintf(text, size, "%s", tr(gui_card_available() ? "tile_files_sub" : "home_card_unavailable")); }
static void settings_description(char *text, size_t size) { snprintf(text, size, "%s", tr("tile_settings_sub")); }
static int drawn_network_state = -1;
static unsigned drawn_place_revision;
static int network_state(void) {
	wifi_status_t wifi;
	wifi_get_status(&wifi);
	return (wifi.state == WIFI_STATE_CONNECTED ? 1 : 0) | (bluetooth_connected_device(NULL) ? 2 : 0);
}
static void network_description(char *text, size_t size) {
	static const char *const tags[] = {"home_no_connections", "home_wifi_connected", "home_bt_connected"};
	drawn_network_state = network_state();
	// Both at once are told by their names alone, which need no translation.
	snprintf(text, size, "%s", drawn_network_state == 3 ? "Wi-Fi + Bluetooth" : tr(tags[drawn_network_state]));
}
// Called by the existing standby-paused radio poll; no work for hidden grids.
void main_menu_poll_network(void) {
	lv_obj_t *screen = lv_screen_active();
	if (!screen || screen != main_menu_screen)
		return;
	int current = network_state();
	unsigned place_revision = playbackplace_revision();
	if (current == drawn_network_state && place_revision == drawn_place_revision)
		return;
	// Update even if this particular grid does not contain the network tile.
	drawn_network_state = current;
	drawn_place_revision = place_revision;
	lv_obj_send_event(screen, LV_EVENT_REFRESH, NULL);
}
static void yandex_description(char *text, size_t size) { snprintf(text, size, "%s", tr("yandex")); }
#ifdef SONIX_ZVUK
static void zvuk_description(char *text, size_t size) { snprintf(text, size, "%s", tr("zvuk")); }
#endif
bool main_menu_get_entry(home_item_t item, grid_entry_t *out) {
	if (!valid(item) || !out)
		return false;
	if (item >= HOME_MUSIC_ALL && item <= HOME_MUSIC_BROWSE)
		return music_home_entry((music_tile_t)(item - HOME_MUSIC_ALL), out);
	if (item == HOME_SEARCH) {
		*out = (grid_entry_t){"home_search", &icon_search_tile, NULL, main_menu_open_search};
		return true;
	}
	if (item == HOME_FILES) {
		*out = (grid_entry_t){"tile_files", &icon_menu_file_explorer_tile, NULL, filespage_open, files_description};
		return true;
	}
	if (item == HOME_YANDEX_WAVE || item == HOME_YANDEX_LIKED) {
		*out = (grid_entry_t){tags[item], home_tile_glyph(item), NULL, item == HOME_YANDEX_WAVE ? yandexpage_wave_open : yandexpage_liked_open, yandex_description};
		return true;
	}
#ifdef SONIX_ZVUK
	if (item == HOME_ZVUK_WAVE) {
		*out = (grid_entry_t){tags[item], home_tile_glyph(item), NULL, zvukpage_wave_open, zvuk_description};
		return true;
	}
#endif
	if (item == HOME_PLUGINS) {
		*out = (grid_entry_t){"plugins", &icon_menu_plugins_tile, NULL, storepage_open, storepage_description};
		return true;
	}
	if (is_plugin(item))
		return plugintile_entry(plugintile_at(item), out);
	if (item >= HOME_DAC)
		return morepage_tool_entry(item, out);
	if (item > HOME_CONTINUE_BOOK)
		return streaming_home_entry(ids[item], out);
	*out = (grid_entry_t){tags[item], icons[item], NULL, NULL, NULL};
	switch (item) {
	case HOME_MUSIC:
		out->action = open_music_place;
		out->subtitle = music_description;
		break;
	case HOME_STREAMING:
		out->target = &streaming_screen;
		out->subtitle = streaming_description;
		break;
	case HOME_NETWORKS:
		out->target = &wireless_screen;
		out->subtitle = network_description;
		break;
	case HOME_AUDIOBOOKS:
		out->target = &audiobooks_screen;
		out->subtitle = books_description;
		break;
	case HOME_SETTINGS:
		out->target = &settings_screen;
		out->subtitle = settings_description;
		break;
	case HOME_CONTINUE_BOOK:
		out->action = bookresume_play;
		out->subtitle = bookresume_description;
		break;
	default:
		return false;
	}
	return true;
}
// One page of tiles, the tiles numbered `page` * 6 and on from the whole row
// of them. An empty page is put away, so the last page of the list is the last
// page of the swipe.
static void page_fill(int page, const grid_entry_t *entries, const home_item_t *items, int n) {
	(void)items;
	if (!page_box[page] || !page_grid[page])
		return;
	int from = page * HOME_CUSTOM_SLOTS;
	int count = from >= n ? 0 : (n - from < HOME_CUSTOM_SLOTS ? n - from : HOME_CUSTOM_SLOTS);
	lv_obj_set_hidden(page_box[page], count == 0);
	if (!count)
		return;
	gridpage_set_entries(page_grid[page], page_cfg, entries + from, count, 2, 3, false);
	// The tiles are filled whenever the launcher is built, which is the
	// first moment an input device certainly exists.
	tileedit_timing();
	// A hold is the beginning of a carry as much as of a list, and a press in the
	// mode is a hand: which of them it became is known only when the finger comes
	// off, so every tile is given to the mode and told which entry of the row it is.
	for (int i = 0; i < count; i++)
		tileedit_tile(lv_obj_get_child(page_grid[page], i), drawn_at[from + i]);
}

static void empty_place(bool empty);

static void rebuild(void) {
	load();
	grid_entry_t entries[HOME_ITEM_COUNT];
	home_item_t items[HOME_ITEM_COUNT];
	int n = 0;
	for (int i = 0; i < (int)(sizeof(drawn_at) / sizeof(drawn_at[0])); i++)
		drawn_at[i] = -1;
	for (int i = 0; i < order_n; i++) {
		// The search is not in the run of tiles: it stands to their left.
		if (order[i] == HOME_SEARCH || !main_menu_get_entry(order[i], &entries[n]))
			continue;
		drawn_at[n] = i;
		items[n++] = order[i];
	}
	// Refilling the pages takes their tiles away and puts them back, which lets
	// the row slip back to its beginning: the page you were looking at is noted
	// first and asked for again afterwards, so a refresh in the background -- a
	// library scan ending, a network coming up -- leaves you where you were.
	int stay = settled_page;
	pages_n = (n + HOME_CUSTOM_SLOTS - 1) / HOME_CUSTOM_SLOTS;
	if (pages_n > HOME_PAGES_MAX)
		pages_n = HOME_PAGES_MAX;
	for (int p = 0; p < HOME_PAGES_MAX; p++)
		page_fill(p, entries, items, n);
	// A row made over during the mode, or while the row is on its way back to
	// full size, has to be told what it should look like.
	if (tileedit_active() || tileedit_scale() != 256)
		tileedit_dress();
	dots_n = pages_n;
	if (stay >= dots_n)
		stay = dots_n - 1;
	if (stay < 0)
		stay = 0; // no tiles at all: there is no page before the first one
	if (pager && lv_obj_get_width(pager) > 0 && stay != page_current())
		lv_obj_scroll_to_x(pager, stay * lv_obj_get_width(pager), LV_ANIM_OFF);
	settled_page = stay;
	page_dots_place();
	empty_place(n == 0);
}

// As many names as one setting holds, never cutting a name in two; the place in
// the list the next setting carries on from.
static int save_names(const char *key, const home_item_t *list, int from, int n) {
	char value[CONFIG_VALUE_SIZE] = "";
	size_t used = 0;
	for (; from < n; from++) {
		int wrote = snprintf(value + used, sizeof(value) - used, "%s%s", used ? "," : "", ids[list[from]]);
		if (wrote < 0 || (size_t)wrote >= sizeof(value) - used) {
			value[used] = '\0'; // this one goes to the next setting whole
			break;
		}
		used += (size_t)wrote;
	}
	config_set("home", key, value);
	return from;
}
static void save(void) {
	int at = 0;
	for (int k = 0; k < ROW_KEYS_N; k++)
		at = save_names(row_keys[k], order, at, order_n);
	home_item_t off[sizeof(canonical) / sizeof(canonical[0])];
	int off_n = 0;
	for (unsigned i = 0; i < sizeof(canonical) / sizeof(canonical[0]); i++)
		if (taken_off[canonical[i]])
			off[off_n++] = canonical[i];
	save_names("tiles_hidden", off, 0, off_n);
	config_save();
	rebuild();
}
bool main_menu_move(home_item_t item, int pos) {
	load();
	if (item == HOME_SEARCH || !main_menu_available(item))
		return false;
	int old = position_of(item);
	if (old < 0 && order_n >= HOME_TILE_LIMIT)
		return false;
	if (old >= 0) {
		memmove(order + old, order + old + 1, (size_t)(order_n - old - 1) * sizeof(*order));
		order_n--;
	}
	if (pos < 0)
		pos = 0;
	if (pos > order_n)
		pos = order_n;
	memmove(order + pos + 1, order + pos, (size_t)(order_n - pos) * sizeof(*order));
	order[pos] = item;
	order_n++;
	taken_off[item] = false;
	save();
	return true;
}
void main_menu_hide(home_item_t item) {
	load();
	int at = position_of(item);
	if (at < 0)
		return;
	memmove(order + at, order + at + 1, (size_t)(order_n - at - 1) * sizeof(*order));
	order_n--;
	taken_off[item] = is_canonical(item);
	save();
}
// Taking a tile off the launcher. It is not thrown away: the page of tiles it
// came from offers it again under "add to home" (hometiles.c), and the toast
// puts it back where it stood for as long as it is up -- which matters most for
// the tile that is the only door to that page.
static struct {
	home_item_t item;
	int position;
	bool valid;
} put_away;

void main_menu_reset(void) {
	loaded = true;
	// Every tile taken off is back with this: a line still offering to undo
	// one of them has nothing left to undo.
	put_away.valid = false;
	if (!sx_toast_busy_showing())
		sx_toast_dismiss();
	defaults();
	save();
	row_put_back();
}
void main_menu_reload(void) {
	loaded = false;
	rebuild();
}
void main_menu_refresh(void) {
	lv_obj_send_event(main_menu_screen, LV_EVENT_REFRESH, NULL);
}
void main_menu_open_settings(void) {
	gui_init_rest();
	hometiles_open(page_cfg);
}
// The plus of the rearranging mode: not the settings page but the sheet that
// page's own "add to home" row raises -- a category, then the tile.
static void main_menu_open_add(void) {
	gui_init_rest();
	hometiles_add_sheet();
}
static void settings_action(void *unused) {
	(void)unused;
	main_menu_open_settings();
}
static void put_back(void *unused) {
	(void)unused;
	if (!put_away.valid)
		return;
	put_away.valid = false;
	if (main_menu_contains(put_away.item))
		return; // it came back some other way, and stands where it was put
	if (!main_menu_move(put_away.item, put_away.position)) {
		toast_error("home_full");
		return;
	}
	// The page may have gone with its only tile: it is back, and so is the eye.
	main_menu_turn_to(put_away.item);
	hometiles_refresh(); // the settings' list, where that is what is on the glass
}

void main_menu_take_off(home_item_t item) {
	load();
	if (position_of(item) < 0)
		return;
	put_away.item = item;
	put_away.position = position_of(item);
	put_away.valid = true;
	main_menu_hide(item);
	char text[256];
	snprintf(text, sizeof(text), tr("hometiles_removed"), tr(main_menu_tag(item)));
	sx_toast_undo(text, put_back, NULL);
}

static void remove_action(void *user) { main_menu_take_off((home_item_t)(intptr_t)user); }
static void yandex_wave_action(void *unused) {
	(void)unused;
	yandexpage_wave_open();
}
#ifdef SONIX_ZVUK
static void zvuk_wave_action(void *unused) {
	(void)unused;
	zvukpage_wave_open();
}
#endif
static void yandex_liked_action(void *unused) {
	(void)unused;
	yandexpage_liked_open();
}
static void rearrange_action(void *user) {
	(void)user;
	main_menu_rearrange();
}
void main_menu_rearrange(void) { tileedit_open(); }

// The page a tile stands on, brought in front of the reader: where a tile just
// added is to be found, which past the sixth is not the page they were on.
void main_menu_turn_to(home_item_t item) {
	int place = position_of(item);
	if (place < 0 || !pager)
		return;
	for (int slot = 0; slot < HOME_ITEM_COUNT; slot++)
		if (drawn_at[slot] == place) {
			lv_obj_update_layout(pager);
			page_show(slot / HOME_CUSTOM_SLOTS);
			return;
		}
}

static void hold_sheet(home_item_t item) {
	if (item == HOME_CONTINUE_BOOK) {
		bookresume_menu();
		return;
	}
	// Six, not four: the Yandex tile brings two of its own lines, and a held
	// tile now also offers the way into rearranging.
	sx_sheet_item_t items[6];
	int n = 0;
	if (item == HOME_YANDEX) {
		items[n++] = (sx_sheet_item_t){.label = tr("yandex_my_wave"), .icon = &icon_menu_tidal, .action = yandex_wave_action};
		items[n++] = (sx_sheet_item_t){.label = tr("yandex_liked"), .icon = &icon_menu_favourites, .action = yandex_liked_action};
	}
#ifdef SONIX_ZVUK
	if (item == HOME_ZVUK)
		items[n++] = (sx_sheet_item_t){.label = tr("zvuk_wave"), .icon = &icon_menu_tidal, .action = zvuk_wave_action};
#endif
	if (valid(item))
		items[n++] = (sx_sheet_item_t){.label = tr("home_rearrange"), .icon = &icon_tiles_rearrange,
			.action = rearrange_action, .user = (void *)(intptr_t)item};
	items[n++] = (sx_sheet_item_t){.label = tr("hometiles_remove"), .icon = &icon_tiles_remove, .action = remove_action, .user = (void *)(intptr_t)item};
	items[n++] = (sx_sheet_item_t){.label = tr("home_settings"), .icon = &icon_menu_settings, .action = settings_action};
	sx_sheet_menu(tr(main_menu_tag(item)), NULL, items, n);
}
// ---------------------------------------------------------------------------
// Turning the pages
// ---------------------------------------------------------------------------

static int position_of(home_item_t item) {
	for (int i = 0; i < order_n; i++)
		if (order[i] == item)
			return i;
	return -1;
}

// ---------------------------------------------------------------------------
// Rearranging the row
//
// The row answers a held finger with a sheet, and a sheet cannot also be a
// hand: on the phones this listener already knows, one of the two is asked to
// wait.  iOS keeps the menu where it is and opens a mode of its own for moving
// things -- the icons lift, a badge appears, and only then does a finger carry
// one.  That is what this is: a long press on the glass behind the tiles (or the
// sheet's own way out) lifts the row into rearranging, where a press and a
// hundredth of an inch is a carry at once, a tap opens nothing, and the only way
// out is the button where the page dots usually are.
//
// The carry itself is the one written above; the mode only decides when a press
// becomes a hand and what a release owes.
// ---------------------------------------------------------------------------


// ---------------------------------------------------------------------------
// Answering the mode for this page
//
// The gestures themselves live in tileedit.c.  What is here is the launcher's
// side of the bargain: which grids hold the tiles, which entry of the row's list
// is drawn at a cell, and what a move or a taking-away means for the list and
// for the config.
// ---------------------------------------------------------------------------

static lv_obj_t *home_grid(int page) {
	return (page >= 0 && page < HOME_PAGES_MAX) ? page_grid[page] : NULL;
}

static int home_pages(void) { return pages_n; }

static int home_slot_place(int slot) {
	return (slot >= 0 && slot < (int)(sizeof(drawn_at) / sizeof(drawn_at[0]))) ? drawn_at[slot] : -1;
}

static int home_shown_page(void) { return page_current(); }

// Turning the row under a carrying hand: the turn a dot asks for, with the dots
// told afterwards which page the row came to rest on.
static void home_turn_page(int page) {
	page_show(page);
	page_dots_update();
}

// The dots and the way out are never wanted together: while the button is out
// the row cannot be turned anyway, and a dot under it could not be tapped.
static void home_mode_shown(bool on) {
	for (int i = 0; i < dots_n + 1; i++)
		if (page_dot[i])
			lv_obj_set_hidden(page_dot[i], on);
	if (!on)
		page_dots_place();
}

static bool home_busy(void) {
	return player_sheet_drag_active() || switcher_back_drag_active() || coverflow_drag_active();
}

static void home_told_hold(int index) {
	if (index >= 0 && index < order_n)
		hold_sheet(order[index]);
}

// The minus takes a tile off the way the hold's own list does: said, and with
// the same way back for as long as the line is up.
static void home_take_away(int index) {
	if (index < 0 || index >= order_n)
		return;
	main_menu_take_off(order[index]);   /* saves and lays the row out again */
	if (!pages_n)
		tileedit_leave(main_menu_screen);   // the last one: nothing is left to move
}

static void home_named(int index, char *out, size_t size) {
	if (index < 0 || index >= order_n) {
		out[0] = '\0';
		return;
	}
	snprintf(out, size, "%s", main_menu_tag(order[index]));
}

// The row of names after a carry.  In the mode a hand puts a tile down rather
// than trades two, so the entry is lifted out and set down again and the places
// between close over the gap.
static void home_move_entry(int from, int to, bool make_room) {
	if (from < 0 || to < 0 || from >= order_n || to >= order_n || from == to)
		return;
	home_item_t moved = order[from];
	home_item_t displaced = order[to];
	if (make_room) {
		memmove(order + from, order + from + 1, (size_t)(order_n - from - 1) * sizeof(*order));
		order_n--;
		// The hand offers the cell the tile is drawn in, hole included: the
		// move puts the tile at that place once the hole is closed, the way
		// the Music page's own move and main_menu_move do.
		if (to > order_n)
			to = order_n;
		memmove(order + to + 1, order + to, (size_t)(order_n - to) * sizeof(*order));
		order[to] = moved;
		order_n++;
	} else {
		order[to] = moved;
		order[from] = displaced;
	}
}

static void home_told_move(int from, int to) {
	(void)from;
	(void)to;
	save();
}

// Walking away from the desk ends the mode: a row left shrunk and shunted would
// be a picture disagreeing with the cells it is pressed in, and the way out has
// no meaning on a screen that is not under the eyes.
static void home_left(lv_event_t *e) {
	(void)e;
	tileedit_leave(main_menu_screen);
}

// Which cell of the row a hand carrying `item` would be offered at (x, y), -1 for
// none.  Public because the harness has to ask it without a finger on the glass.
int main_menu_carry_offer(home_item_t item, int x, int y) {
	int index = position_of(item);
	return index < 0 ? -1 : tileedit_offer(index, x, y);
}

static tileedit_page_t home_edit = {
	.name = "home",
	.grid = home_grid,
	.pages = home_pages,
	.anchor_grid = edit_anchor,
	.slot_place = home_slot_place,
	.shown_page = home_shown_page,
	.turn_page = home_turn_page,
	.move_entry = home_move_entry,
	.take_away = home_take_away,
	.told_move = home_told_move,
	.told_hold = home_told_hold,
	.rebuilt = rebuild,
	.mode_shown = home_mode_shown,
	.settings = main_menu_open_add,        // the plus beside the way out: the
					      // sheet that adds to the launcher's tiles
	.can_add = hometiles_can_add,
	.busy = home_busy,
	.named = home_named,
};

bool main_menu_edit_active(void) { return tileedit_active(); }

// The page of the row that is in front of the listener now.  The row itself is
// as wide as all its pages, so anything aligned to it lands a page or two away
// from the screen; this is the one object whose edges are the visible ones.
static lv_obj_t *edit_anchor(void) {
	int page = page_current();
	if (page >= pages_n)
		page = pages_n - 1;
	return page_grid[page > 0 ? page : 0];
}

// The page most of the glass is showing: while the row slides it is the one the
// eye already calls current, half a screen before the row comes to rest on it.
static int page_current(void) {
	int width = pager ? lv_obj_get_width(pager) : 0;
	if (width <= 0)
		return 0;
	int page = (lv_obj_get_scroll_x(pager) + width / 2) / width;
	return page > 0 ? page : 0;
}

// A dot may be tapped two pages away, which is not a swipe and is not held to
// one page: the row goes straight to the page it was asked for.
static bool page_jump;

static void page_show(int page) {
	if (!pager)
		return;
	if (page >= dots_n)
		page = dots_n - 1;
	if (page < 0)
		page = 0;
	page_jump = true;
	lv_obj_scroll_to_x(pager, page * lv_obj_get_width(pager), LV_ANIM_ON);
	page_jump = false;
	settled_page = page;
}

// The row moved at once, at the end of the row where there is nowhere further
// to go: the page it was left heading for is out of reach, so it is set down on
// the page next to the one it rested on before the swipe.
static void page_correct(void *user) {
	int page = (int)(intptr_t)user;
	if (pager && lv_obj_get_width(pager) > 0 && page != page_current())
		lv_obj_scroll_to_x(pager, page * lv_obj_get_width(pager), LV_ANIM_OFF);
	settled_page = page;
	page_dots_update();
}

// One page to a swipe. A flick thrown hard enough carries the row two or three
// pages along, and on a launcher that reads as having lost your place; how far
// the row may go is measured from the page it last came to rest on, one step in
// either direction.
//
// A flick is usually an animation whose far end can be pulled back. At the ends
// of the row, where the row cannot go past the edge, it is moved at once
// instead of animated and the move cannot be stopped from here -- so the page
// it meant is asked for once the move is over.
static void page_throw_cb(lv_event_t *e) {
	if (page_jump || lv_event_get_target(e) != pager)
		return;
	int width = pager ? lv_obj_get_width(pager) : 0;
	if (width <= 0)
		return;
	int low = settled_page > 0 ? settled_page - 1 : settled_page;
	int high = settled_page + 1 < dots_n ? settled_page + 1 : settled_page;
	lv_anim_t *a = lv_event_get_param(e);
	if (!a) {
		int to = (lv_obj_get_scroll_x(pager) + width / 2) / width;
		if (to < low || to > high)
			lv_async_call(page_correct, (void *)(intptr_t)(to < low ? low : high));
		else
			settled_page = to;
		return;
	}
	int to = (-a->end_value + width / 2) / width;
	if (to < low || to > high)
		lv_anim_set_values(a, a->start_value, -(to < low ? low : high) * width);
}

static int dots_page = -1; // the page the dots say is open

static void page_dots_update(void) {
	dots_page = -1;
	if (tileedit_active()) {
		// The strip below the row belongs to the way out while tiles are moved.
		for (int i = 0; i < (int)(sizeof(page_dot) / sizeof(page_dot[0])); i++)
			if (page_dot[i])
				lv_obj_set_hidden(page_dot[i], true);
		return;
	}
	int now = page_current();
	if (now >= dots_n)
		now = dots_n - 1;
	dots_page = now;
	for (int i = 0; i < (int)(sizeof(page_dot) / sizeof(page_dot[0])); i++) {
		if (!page_dot[i])
			continue;
		lv_obj_set_hidden(page_dot[i], i >= dots_n);
		if (i >= dots_n)
			continue;
		// The page you are on is the accent, the others a hairline: the two
		// tones the rest of the interface already has for that.
		lv_obj_remove_style(page_dot[i], i == now ? &sx_style_hairline : &sx_style_accent, 0);
		lv_obj_add_style(page_dot[i], i == now ? &sx_style_accent : &sx_style_hairline, 0);
	}
}

static void page_scrolled_cb(lv_event_t *e) {
	(void)e;
	settled_page = page_current();
	page_dots_update();
}

// The dots turn with the row and not after it: told at the halfway mark, and
// only there, so a slide costs two dots of repainting and no more.
static void page_sliding_cb(lv_event_t *e) {
	(void)e;
	int now = page_current();
	if (now >= dots_n)
		now = dots_n - 1;
	if (!tileedit_active() && now != dots_page)
		page_dots_update();
}

// The ground between the tiles. Painted from edge to edge, as LVGL does it, most of it
// went under the tiles at once: of everything a turn of the desktops puts on the glass,
// a quarter. So the middle of every opaque tile is left out, all its width between the
// rounded corners; whatever else the ground may be one day is left to LVGL.
#define GROUND_PIECES 64

static struct {
	lv_area_t clip;
	bool ours;
} ground;

static bool tile_covers(lv_obj_t *tile, lv_area_t *middle) {
	if (lv_obj_get_style_bg_opa(tile, LV_PART_MAIN) < LV_OPA_MAX || lv_obj_get_style_opa(tile, LV_PART_MAIN) < LV_OPA_MAX || lv_obj_get_style_opa_layered(tile, LV_PART_MAIN) < LV_OPA_MAX || lv_obj_get_style_transform_scale_x(tile, LV_PART_MAIN) != LV_SCALE_NONE || lv_obj_get_style_transform_scale_y(tile, LV_PART_MAIN) != LV_SCALE_NONE || lv_obj_get_style_transform_width(tile, LV_PART_MAIN) < 0 || lv_obj_get_style_transform_height(tile, LV_PART_MAIN) < 0)
		return false;
	lv_obj_get_coords(tile, middle);
	int32_t radius = lv_obj_get_style_radius(tile, LV_PART_MAIN);
	middle->y1 += radius;
	middle->y2 -= radius;
	return middle->y1 <= middle->y2 && lv_obj_area_is_visible(tile, middle);
}

static void ground_cb(lv_event_t *e) {
	lv_layer_t *layer = lv_event_get_layer(e);
	if (lv_event_get_code(e) == LV_EVENT_DRAW_MAIN_END) {
		if (ground.ours)
			layer->_clip_area = ground.clip;
		ground.ours = false;
		return;
	}
	ground.ours = false;
	lv_draw_rect_dsc_t dsc;
	lv_draw_rect_dsc_init(&dsc);
	dsc.base.layer = layer;
	lv_obj_init_draw_rect_dsc(main_menu_screen, LV_PART_MAIN, &dsc);
	if (dsc.bg_opa < LV_OPA_MAX || dsc.bg_grad.dir != LV_GRAD_DIR_NONE || dsc.bg_image_src || dsc.radius || (dsc.border_width && dsc.border_opa > LV_OPA_MIN) || (dsc.shadow_width && dsc.shadow_opa > LV_OPA_MIN) || (dsc.outline_width && dsc.outline_opa > LV_OPA_MIN))
		return;

	lv_area_t piece[GROUND_PIECES + 4], whole;
	lv_obj_get_coords(main_menu_screen, &whole);
	if (!lv_area_intersect(&piece[0], &whole, &layer->_clip_area))
		return;
	int n = 1;
	for (int p = 0; p < HOME_PAGES_MAX; p++) {
		for (uint32_t i = 0; page_grid[p] && !lv_obj_is_hidden(page_box[p]) && i < lv_obj_get_child_count(page_grid[p]); i++) {
			lv_area_t tile, left[4];
			if (!tile_covers(lv_obj_get_child(page_grid[p], (int32_t)i), &tile))
				continue;
			for (int k = n - 1; k >= 0 && n <= GROUND_PIECES; k--) {
				int8_t pieces = lv_area_diff(left, &piece[k], &tile);
				if (pieces < 0)
					continue; // the two have nothing in common
				piece[k] = piece[--n];
				for (int j = 0; j < pieces; j++)
					piece[n++] = left[j];
			}
		}
	}
	dsc.border_width = dsc.shadow_width = dsc.outline_width = 0;
	for (int i = 0; i < n; i++)
		lv_draw_rect(layer, &dsc, &piece[i]);
	// What LVGL is about to paint itself comes down to one point of it.
	ground.clip = layer->_clip_area;
	ground.ours = true;
	layer->_clip_area = (lv_area_t){piece[0].x1, piece[0].y1, piece[0].x1, piece[0].y1};
	if (n == 0) // nothing of it is seen: not even that
		layer->_clip_area = ground.clip;
}

static void page_dot_cb(lv_event_t *e) {
	page_show((int)(intptr_t)lv_event_get_user_data(e));
}

// The dots measure from the top of the screen and from the height of the
// bottom slot, because the bottom of this screen takes a padding when the mini
// player goes up and loses it again when it does not: hung from that edge the
// dots would jump by the height of the player.
static void page_dots_place(void) {
	int slot = sx_frame_slot_height();
	if (slot < SX_MINI_SLOT_H)
		slot = SX_MINI_SLOT_H;
	int top = page_cfg->screen_height - slot - PAGE_DOT_BOTTOM - PAGE_DOT_D - lv_obj_get_style_pad_top(main_menu_screen, LV_PART_MAIN);
	for (int i = 0; i < (int)(sizeof(page_dot) / sizeof(page_dot[0])); i++) {
		if (!page_dot[i])
			continue;
		lv_obj_align(page_dot[i], LV_ALIGN_TOP_MID, i * (PAGE_DOT_D + PAGE_DOT_GAP) - (dots_n - 1) * (PAGE_DOT_D + PAGE_DOT_GAP) / 2, top);
	}
	page_dots_update();
}

static void page_dots_build(void) {
	for (int i = 0; i < (int)(sizeof(page_dot) / sizeof(page_dot[0])); i++) {
		lv_obj_t *dot = lv_obj_create(main_menu_screen);
		lv_obj_remove_style_all(dot);
		lv_obj_set_size(dot, PAGE_DOT_D, PAGE_DOT_D);
		lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
		lv_obj_set_clickable(dot, true);
		sx_frame_exempt(dot);
		lv_obj_add_event_cb(dot, page_dot_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
		page_dot[i] = dot;
	}
	sx_frame_on_body_change(page_dots_place);
	page_dots_place();
}

// The grids sit inside the pages, so the screen's own load and refresh events
// never reach them and the subtitles would go stale; the owner refreshes them.
static void pages_refresh_cb(lv_event_t *e) {
	(void)e;
	for (int p = 0; p < HOME_PAGES_MAX; p++)
		if (page_grid[p])
			gridpage_refresh(page_grid[p]);
}

// The row on its first page of tiles: where asking for the launcher itself puts
// you, as opposed to a step back onto it. The width is taken after a layout
// pass, a screen only being loaded has none yet.
static void row_put_back(void) {
	if (!pager)
		return;
	lv_obj_update_layout(pager);
	lv_obj_scroll_to_x(pager, 0, LV_ANIM_OFF);
	settled_page = 0;
	page_dots_update();
}

// "Home" -- the held chevron, the pull up from the player -- means the first
// page. A step back from a section means the page its tile stands on, which the
// row simply keeps: it is off the screen in between and nothing moves it.
void main_menu_first_page(void) {
	if (lv_screen_active() != main_menu_screen)
		row_put_back();
}

static bool row_placed; // the first arrival finds a row that has no width yet

static void pages_loaded_cb(lv_event_t *e) {
	if (!row_placed) {
		row_placed = true;
		row_put_back();
	}
	pages_refresh_cb(e);
}

// ---------------------------------------------------------------------------
// The launcher with no tile on it
//
// Every tile can be taken off, the settings' own among them, and what is left is
// a blank page with no door in it. So the page says what happened and holds the
// two ways out: a tile to add, or the tiles the player came with.
// ---------------------------------------------------------------------------

static void empty_add_cb(lv_event_t *e) {
	(void)e;
	main_menu_open_add();
}

static void reset_confirmed(void *unused) {
	(void)unused;
	main_menu_reset();
	hometiles_refresh();
}

void main_menu_ask_reset(void) { confirm_show("hometiles_reset", "hometiles_reset_note", "hometiles_reset_ok", reset_confirmed, NULL); }

static void empty_reset_cb(lv_event_t *e) {
	(void)e;
	main_menu_reset();
}

static lv_obj_t *empty_button(const lv_style_t *look, lv_event_cb_t answer) {
	lv_obj_t *button = lv_obj_create(empty_box);
	lv_obj_remove_style_all(button);
	lv_obj_set_size(button, lv_pct(100), 68);
	lv_obj_add_style(button, look, 0);
	lv_obj_set_style_radius(button, SX_CARD_R, 0);
	lv_obj_set_scrollable(button, false);
	lv_obj_set_clickable(button, true);
	lv_obj_add_event_cb(button, answer, LV_EVENT_CLICKED, NULL);
	lv_obj_t *word = lv_label_create(button);
	lv_obj_set_style_text_font(word, &font_ui_24, 0);
	lv_obj_center(word);
	return button;
}

static void empty_place(bool empty) {
	if (!empty_box) {
		if (!empty || !page_cfg)
			return;
		empty_box = sx_box(main_menu_screen);
		lv_obj_set_width(empty_box, page_cfg->screen_width - 4 * page_cfg->padding);
		lv_obj_set_height(empty_box, LV_SIZE_CONTENT);
		lv_obj_set_flex_flow(empty_box, LV_FLEX_FLOW_COLUMN);
		lv_obj_set_flex_align(empty_box, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
		lv_obj_set_style_pad_row(empty_box, 16, 0);
		lv_obj_align(empty_box, LV_ALIGN_CENTER, 0, -60);
		lv_obj_t *line = lv_label_create(empty_box);
		lv_label_set_long_mode(line, LV_LABEL_LONG_WRAP);
		lv_obj_set_width(line, lv_pct(100));
		lv_obj_set_style_text_align(line, LV_TEXT_ALIGN_CENTER, 0);
		lv_obj_add_style(line, &sx_style_panel_text2, 0);
		lv_obj_set_style_text_font(line, &font_ui_24, 0);
		empty_button(&sx_style_accent, empty_add_cb);
		empty_button(&theme_style_card, empty_reset_cb);
	}
	lv_obj_set_hidden(empty_box, !empty);
	if (!empty)
		return;
	// Said anew on every showing: the language may have changed in between.
	lv_label_set_text(lv_obj_get_child(empty_box, 0), tr("home_empty"));
	lv_label_set_text(lv_obj_get_child(lv_obj_get_child(empty_box, 1), 0), tr("hometiles_add"));
	lv_label_set_text(lv_obj_get_child(lv_obj_get_child(empty_box, 2), 0), tr("hometiles_reset"));
	lv_obj_t *second = lv_obj_get_child(lv_obj_get_child(empty_box, 2), 0);
	lv_obj_remove_style(second, &theme_style_text, 0);
	lv_obj_add_style(second, &theme_style_text, 0);
}

// A finger rested on the glass between the tiles lifts the row into the
// rearranging mode, as a phone's launcher answers it. A tile passes its presses
// up to the grid, so the grid is asked whether the hold was its own.
static void glass_hold_cb(lv_event_t *e) {
	if (lv_event_get_target_obj(e) != lv_event_get_current_target_obj(e) || tileedit_active() || home_busy())
		return;
	lv_indev_t *indev = lv_indev_active();
	if (indev)
		lv_indev_wait_release(indev);
	main_menu_rearrange();
}

// ---------------------------------------------------------------------------
// The pull past the left edge
//
// A row of pages answers a pull to the right with the page before it; at its
// first page there is none, and that is where the search lives -- as the page
// to the left of the tiles, which the launcher agrees to show. So the gesture
// is looked for on the pointer rather than in the row: the row is asked to
// scroll, finds nothing that way, and the pull is the launcher's to answer.
// ---------------------------------------------------------------------------

#define PULL_ASIDE_MAX_MS 700 // a pull, not a rest of the finger on the glass

static lv_point_t pull_start;
static uint32_t pull_ms;
// Whether this contact began on the band the mini player owns. The band is not
// part of the row of pages -- it stands over every page in the top layer -- but
// this gesture is watched on the pointer rather than on the row, so it hears a
// pull that began on the mini player just as well as one that began on the
// tiles. And the mini player answers a sideways pull its own way: it walks the
// queue, the previous track to the right. Answering it here too opened the search
// under a finger that had asked for a track, and took the row away with it.
static bool pull_on_mini;

// Whether this contact belongs to the rearranging mode.  The mode owns the hand
// for as long as it is on: a tile carried towards the left edge of the row is a
// pull to the right as far as this listener can see, and the search opened under
// a finger that was only moving a tile about.
static bool pull_in_edit;

// Whether the press landed on the row at all. The player opened from here, the
// power menu and the panels cover the launcher without leaving it: a cover
// swiped to the previous track, or the slide to power off, opened the search
// underneath.
static bool pull_on_page;

static bool pull_begins_on_mini(const lv_point_t *p) {
	lv_obj_t *mini = sx_mini_obj();
	// Whether the card is up is asked of the object rather than of the mini
	// player's own notion of it, because that notion is made of several things at
	// once: a track, a page that hides the slot, an input field standing over it.
	if (!mini || !lv_obj_is_visible(mini)) {
		return false; // nothing down there to keep the pull to itself
	}
	lv_area_t a;
	lv_obj_get_coords(mini, &a);
	return p->x >= a.x1 && p->x <= a.x2 && p->y >= a.y1 && p->y <= a.y2;
}

static void pull_indev_cb(lv_event_t *e) {
	lv_event_code_t code = lv_event_get_code(e);
	lv_indev_t *indev = lv_event_get_target(e);
	if (code == LV_EVENT_PRESSED) {
		pull_on_page = press_landed_on_page(e);
		pull_in_edit = tileedit_active();
		lv_indev_get_point(indev, &pull_start);
		pull_on_mini = pull_begins_on_mini(&pull_start);
		pull_ms = lv_tick_get();
		return;
	}
	if (code != LV_EVENT_RELEASED || !pull_on_page || lv_screen_active() != main_menu_screen)
		return;
	// The mode was on when the finger came down, or it came on under this finger:
	// either way the pull was a tile's, not the row's.
	if (pull_in_edit || tileedit_active())
		return;
	if (pull_on_mini)
		return; // the mini player has this one, and it means the previous track
	lv_point_t now;
	lv_indev_get_point(indev, &now);
	int dx = now.x - pull_start.x;
	int dy = now.y - pull_start.y;
	if (dx < SX_PULL_ASIDE_PX || dx < 2 * (dy < 0 ? -dy : dy))
		return; // a sideways pull, not a scroll that happened to wander
	if (lv_tick_get() - pull_ms > PULL_ASIDE_MAX_MS)
		return;
	if (pager && lv_obj_get_scroll_x(pager) > 0)
		return; // a page of tiles that way still has asking for it
	main_menu_open_search();
}

void main_menu_pointer(lv_indev_t *indev) {
	if (indev && lv_indev_get_type(indev) == LV_INDEV_TYPE_POINTER)
		lv_indev_add_event_cb(indev, pull_indev_cb, LV_EVENT_ALL, NULL);
}

void main_menu_init(gui_config_t *cfg) {
	page_cfg = cfg;

	// The screen's own colour, laid down here as every other page does: the row
	// gives a little at its left edge (below), and what shows through that give
	// is the page underneath the row, which without it is the plain display.
	lv_obj_add_style(main_menu_screen, &theme_style_screen, 0);
	lv_obj_add_event_cb(main_menu_screen, ground_cb, LV_EVENT_DRAW_MAIN_BEGIN, NULL);
	lv_obj_add_event_cb(main_menu_screen, ground_cb, LV_EVENT_DRAW_MAIN_END, NULL);

	// The pages slide sideways, and each one scrolls its own tiles up and down.
	pager = lv_obj_create(main_menu_screen);
	lv_obj_remove_style_all(pager);
	lv_obj_set_size(pager, lv_pct(100), lv_pct(100));
	lv_obj_set_flex_flow(pager, LV_FLEX_FLOW_ROW);
	lv_obj_set_scrollable(pager, true);
	lv_obj_set_scroll_dir(pager, LV_DIR_HOR);
	lv_obj_set_scroll_snap_x(pager, LV_SCROLL_SNAP_CENTER);
	lv_obj_set_scrollbar_mode(pager, LV_SCROLLBAR_MODE_OFF);
	// A give past the first page only, and only toward the search: the pull
	// that reaches for it is a pull the row cannot answer, and without the give
	// it would be a hand moving over a screen that does not move.
	lv_obj_set_scroll_elastic(pager, LV_DIR_LEFT);
	lv_obj_add_event_cb(pager, page_scrolled_cb, LV_EVENT_SCROLL_END, NULL);
	lv_obj_add_event_cb(pager, page_sliding_cb, LV_EVENT_SCROLL, NULL);
	lv_obj_add_event_cb(pager, page_throw_cb, LV_EVENT_SCROLL_BEGIN, NULL);

	// The search is not one of these pages: it is the page to their left, and
	// it takes a pull past this row's edge to reach it (main_menu.h).
	// The pages a list of tiles can ever fill, standing empty until the list
	// says how many of them it needs.
	for (int p = 0; p < HOME_PAGES_MAX; p++) {
		page_box[p] = sx_box(pager);
		lv_obj_set_size(page_box[p], lv_pct(100), lv_pct(100));
		page_grid[p] = gridpage_build(page_box[p], cfg, NULL, 0, 2, 3, false);
		// The page under them all is painted already, and in the same colour.
		lv_obj_set_style_bg_opa(page_box[p], LV_OPA_TRANSP, 0);
		gridpage_reserve_bottom(page_grid[p], PAGE_DOT_ROOM);
		lv_obj_add_event_cb(page_grid[p], glass_hold_cb, LV_EVENT_LONG_PRESSED, NULL);
		// A desktop is not a list cut at a header's foot. Its tiles are the
		// launcher's surface, with the player's card and the page's dots standing
		// under them, and a dissolve laid over that reads as a page left behind by
		// wherever a band was seen last. So the desktops are the ones that refuse
		// the band, and they refuse it here, where they are made, rather than in
		// every page of tiles there is (sx_frame.h). The box is marked along with
		// its grid: the band's walk stops at a marked box and never reaches the
		// grid inside it, which is how the desktops stayed quiet when a hidden
		// panel's picture was the tallest thing on the page.
		sx_fade_exempt(page_box[p]);
		sx_fade_exempt(page_grid[p]);
	}

	lv_obj_add_event_cb(main_menu_screen, pages_refresh_cb, LV_EVENT_REFRESH, NULL);
	lv_obj_add_event_cb(main_menu_screen, pages_loaded_cb, LV_EVENT_SCREEN_LOAD_START, NULL);
	// Walking away from the desk ends the mode: a row left shrunk and shunted
	// would be a picture disagreeing with the cells it is pressed in, and the
	// way out has no meaning on a screen that is not under the eyes.
	lv_obj_add_event_cb(main_menu_screen, home_left, LV_EVENT_SCREEN_UNLOADED, NULL);

	page_dots_build();
	settled_page = 0;
	rebuild();
	shufflecard_attach(main_menu_screen, cfg);

	// The desk answers the rearranging mode.  The screen is what the way out is
	// laid upon and the row of pages is what a carrying hand must not scroll, so
	// both are written down here, where they come to exist.
	home_edit.screen = main_menu_screen;
	home_edit.scrolls = pager;
	tileedit_bind(&home_edit);
	// The harness has no finger to hold down for the length of a hold, so the mode
	// can be asked for by name: SONIX_EDIT_MODE=1 opens it over a desk that is
	// whole, which is how the mode comes to be measured in pixels.
	if (getenv("SONIX_EDIT_MODE")) {
		lv_obj_update_layout(main_menu_screen);
		tileedit_open();
	}
}

static void search_scope_register(lv_obj_t *screen, home_item_t source) {
	for (int i = 0; i < search_input_count; i++) {
		if (search_inputs[i].source == source) {
			search_inputs[i].screen = screen;
			return;
		}
	}
	if (search_input_count < (int)(sizeof(search_inputs) / sizeof(search_inputs[0]))) {
		search_inputs[search_input_count].source = source;
		search_inputs[search_input_count++].screen = screen;
	}
}

static lv_obj_t *search_scope_screen(home_item_t source) {
	for (int i = 0; i < search_input_count; i++)
		if (search_inputs[i].source == source)
			return search_inputs[i].screen;
	return NULL;
}

static bool search_scope_is_input(lv_obj_t *screen) {
	for (int i = 0; i < search_input_count; i++)
		if (search_inputs[i].screen == screen)
			return true;
	return false;
}

// The row's own page to the left wants the search to arrive the way the row
// slides; the sheet of scopes, which is a menu like any other, wants the plain
// forward slide. main_menu_open_search is reached only from that page, so it
// says so here and the word is spent on the first step.
static bool search_from_left;

// The arrival the search page on the screen now stands for. The page says it as
// it is opened; it is asked for again when the reader only moves on to another
// ground, which is the same page and keeps the way out it was brought by.
static bool search_arrived_from_left;

// The heading of the search stands over the field rather than over a list, so
// beside the tiles, where the page has no arrow, it starts where the field
// starts writing: the edge of the body plus the room kept inside the field. A
// search stepped onto keeps its arrow, and the heading its place beside it, as
// any other does. It is shifted, not placed: the code that lays out headings
// puts them back at the usual edge each time their words or size change.
#define SEARCH_TITLE_LEFT (SX_BODY_PAD_L + SX_CARD_PAD_H)

void main_menu_search_arrival(lv_obj_t *screen, bool from_launcher) {
	search_arrived_from_left = from_launcher;
	for (int i = 0; i < search_input_count; i++) {
		if (search_inputs[i].screen == screen && search_inputs[i].title) {
			lv_obj_set_style_translate_x(search_inputs[i].title, from_launcher ? SEARCH_TITLE_LEFT - SX_HEADER_BTN : 0, 0);
		}
	}
}

static void search_scope_action(void *user) {
	home_item_t source = (home_item_t)(intptr_t)user;
	const search_source_t *delegate = search_source_home(source);
	if (source != HOME_SEARCH && source != HOME_MUSIC && (!delegate || !delegate->ready()))
		return;
	bool replace = search_scope_is_input(lv_screen_active());
	// The launcher's word is spent on the step it was said for. Choosing a scope
	// from a search page is no such step: it takes that page's arrival, so the
	// arrow and the swipe stay as the way in left them.
	bool from_left = replace ? search_arrived_from_left : search_from_left;
	search_from_left = false;
	last_search_scope = source;
	if (source == HOME_MUSIC) {
		lv_obj_t *target = search_scope_screen(source);
		if (target && replace) {
			search_note_arrival(from_left); // another ground, the same way out
			switch_screen_no_history(target);
		} else
			search_open_from(from_left);
	} else
		searchall_open_source(page_cfg, source, replace, from_left);
}
static void search_scope_choose(void) {
	gui_init_rest();
	sx_sheet_item_t items[SEARCH_SOURCE_MAX + 2] = {{.label = tr("search_everywhere"), .icon = &icon_search, .action = search_scope_action, .user = (void *)(intptr_t)HOME_SEARCH}, {.label = tr("home_search_card"), .icon = &icon_menu_music, .action = search_scope_action, .user = (void *)(intptr_t)HOME_MUSIC}};
	int n = 2;
	for (int i = 0; i < search_source_count(); i++) {
		const search_source_t *source = search_source_at(i);
		if (source->ready())
			items[n++] = (sx_sheet_item_t){.label = tr(source->name), .icon = main_menu_icon(source->home), .action = search_scope_action, .user = (void *)(intptr_t)source->home};
	}
	sx_sheet_menu(tr("home_search"), NULL, items, n);
}

void main_menu_open_search(void) {
	gui_init_rest();
	// Coming from the launcher it is a step sideways, into the page standing to
	// its left; a search asked for from anywhere else is a page like any other.
	search_from_left = lv_screen_active() == main_menu_screen;
	if (last_search_scope == HOME_SEARCH || last_search_scope == HOME_MUSIC || (search_source_home((home_item_t)last_search_scope) && search_source_home((home_item_t)last_search_scope)->ready())) {
		search_scope_action((void *)(intptr_t)last_search_scope);
		return;
	}
	search_scope_action((void *)(intptr_t)HOME_SEARCH);
}

static const char *search_scope_tag(home_item_t source) {
	const search_source_t *delegate = search_source_home(source);
	return source == HOME_SEARCH ? "search_everywhere" : delegate ? delegate->name : "home_search_card";
}

// The heading over the field names the page, not only the ground it searches: a
// lone "Everywhere" over a text box left it open what was meant. Written out
// whole rather than bolted onto the scope word, which stands alone -- and
// therefore capitalised -- wherever it is a choice of its own: in the sheet that
// changes scope, on the launcher's card. A scope the page wears is a phrase, and
// phrases are translated as phrases.
static const char *search_scope_heading(home_item_t source) {
	static char heading[128];
	const char *whole = source == HOME_SEARCH ? "search_heading_all"
	                  : source == HOME_MUSIC ? "search_heading_music"
	                  : source == HOME_PODCASTS ? "search_heading_podcasts" : NULL;
	if (whole) {
		return tr(whole);
	}
	// A service's own name is a name, and stays as it is written.
	snprintf(heading, sizeof(heading), tr("search_header_title"), tr(search_scope_tag(source)));
	return heading;
}

// All the headings there are, signed in or not, so that their size is one and
// does not change with the accounts.
static const char *search_heading_at(int index) {
	if (index < 2) {
		return search_scope_heading(index ? HOME_MUSIC : HOME_SEARCH);
	}
	return index - 2 < search_source_count() ? search_scope_heading(search_source_at(index - 2)->home) : NULL;
}

void main_menu_search_scope_set(lv_obj_t *screen, home_item_t source) {
	for (int i = 0; i < search_input_count; i++)
		if (search_inputs[i].screen == screen) {
			search_inputs[i].source = source;
			lv_obj_t *title = search_inputs[i].title;
			if (title) {
				lv_obj_set_user_data(title, (void *)(intptr_t)source);
				settingsrow_title_text(title, search_scope_heading(source));
				lv_obj_send_event(title, LV_EVENT_SIZE_CHANGED, NULL);
			}
			last_search_scope = source;
		}
}

static void search_scope_header_click(lv_event_t *e) {
	(void)e;
	if (!switcher_back_drag_active())
		search_scope_choose();
}

// The mark after the words, as far as its drawing goes: the rest of the icon's
// 36 px is empty, and may hang over the heading's edge.
#define SEARCH_MARK_ROOM 29

static void search_scope_chevron_place(lv_event_t *e) {
	lv_obj_t *title = lv_event_get_target(e);
	lv_obj_t *arrow = lv_event_get_user_data(e);
	lv_point_t text_size;
	lv_text_get_size(&text_size, lv_label_get_text(title), lv_obj_get_style_text_font(title, 0), lv_obj_get_style_text_letter_space(title, 0), 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
	int max_x = lv_obj_get_width(title) - SEARCH_MARK_ROOM;
	int x = text_size.x + 8;
	if (x > max_x)
		x = max_x;
	lv_obj_set_pos(arrow, x > 0 ? x : 0, (lv_obj_get_height(title) - (int)icon_chevron_down.header.h) / 2);
}

static void search_scope_loaded(lv_event_t *e) {
	lv_obj_t *title = lv_event_get_user_data(e);
	home_item_t source = (home_item_t)(intptr_t)lv_obj_get_user_data(title);
	last_search_scope = source;
	// A service's own search is only ever stepped onto. The two that may stand
	// beside the tiles hear of the same showing after this, and say it of
	// themselves; without this word the sheet of scopes opened over a service
	// handed on whatever the search before it had been.
	search_arrived_from_left = false;
	for (int i = 0; i < search_input_count; i++) {
		if (search_inputs[i].source == source && search_inputs[i].field && strcmp(lv_textarea_get_text(search_inputs[i].field), shared_search_query))
			lv_textarea_set_text(search_inputs[i].field, shared_search_query);
	}
	settingsrow_title_text(title, search_scope_heading(source));
	lv_obj_send_event(title, LV_EVENT_SIZE_CHANGED, NULL);
}

void main_menu_search_header(lv_obj_t *screen, gui_config_t *cfg, home_item_t source) {
	search_scope_register(screen, source);
	lv_obj_t *title = settingsrow_title(screen, cfg, search_scope_heading(source));
	for (int i = 0; i < search_input_count; i++)
		if (search_inputs[i].screen == screen)
			search_inputs[i].title = title;
	lv_obj_set_user_data(title, (void *)(intptr_t)source);
	lv_obj_set_style_pad_right(title, SEARCH_MARK_ROOM, 0); // the mark's room is not the words'
	settingsrow_title_one_size(title, search_heading_at);
	lv_obj_set_clickable(title, true);
	// The full heading is a normal fingertip-sized control, not a hold action.
	touch_pad(title, 0, 0, 20, 20);
	lv_obj_add_event_cb(title, search_scope_header_click, LV_EVENT_SHORT_CLICKED, NULL);
	lv_obj_t *arrow = lv_image_create(title);
	lv_image_set_src(arrow, &icon_chevron_down);
	lv_obj_add_style(arrow, &sx_style_icon2, 0);
	lv_obj_add_event_cb(title, search_scope_chevron_place, LV_EVENT_SIZE_CHANGED, arrow);
	lv_obj_add_event_cb(title, search_scope_chevron_place, LV_EVENT_STYLE_CHANGED, arrow);
	lv_obj_add_event_cb(screen, search_scope_loaded, LV_EVENT_SCREEN_LOADED, title);
}

static void shared_query_changed(lv_event_t *e) {
	lv_obj_t *field = lv_event_get_target(e);
	const char *text = lv_textarea_get_text(field);
	size_t n = strlen(text);
	if (n >= sizeof(shared_search_query)) {
		n = sizeof(shared_search_query) - 1;
		while (n && ((unsigned char)text[n] & 0xc0) == 0x80)
			n--;
	}
	memcpy(shared_search_query, text, n);
	shared_search_query[n] = 0;
}

void main_menu_search_bind(lv_obj_t *screen, lv_obj_t *field) {
	for (int i = 0; i < search_input_count; i++) {
		if (search_inputs[i].screen == screen) {
			search_inputs[i].field = field;
			lv_obj_add_event_cb(field, shared_query_changed, LV_EVENT_VALUE_CHANGED, NULL);
			return;
		}
	}
}

const char *main_menu_search_query(void) { return shared_search_query; }
