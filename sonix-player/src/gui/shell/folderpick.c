#include "folderpick.h"

#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "src/gui/fonts/fonts.h"
#include "src/gui/nowplaying/player.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/keyboard.h"
#include "src/gui/shell/settingsrow.h"
#include "src/gui/shell/switcher.h"
#include "src/gui/shell/sx_card.h"
#include "src/gui/shell/sx_mini.h"
#include "src/gui/shell/sx_styles.h"
#include "src/gui/shell/sx_tokens.h"
#include "src/gui/shell/theme.h"
#include "src/gui/shell/toast.h"
#include "src/system/core/lang.h"
#include "src/system/device/system.h"
#include "src/system/library/audiobookdb.h"
#include "src/system/playback/playlist.h"
#include "src/system/streaming/podcastdl.h"

// The rows are made here rather than with settingsrow_add(), whose rows keep a small
// record for the life of the program: right for a settings page built once, a leak for a
// list built again at every folder entered.

// Folders listed in one level at most. A card's root holds a few dozen, an
// author's folder a few hundred books at the very most; past this the rest
// are left off rather than built into rows the device has no memory for.
#define FOLDER_ROWS_MAX 200
#define ROW_ICON_W 34

static const char *card_root;
static const folderpick_t *pick;
static lv_obj_t *folder_screen;
static lv_obj_t *folder_list;

static lv_obj_t *name_layer; // over the page: the name of a new folder
static lv_obj_t *name_field;
static keyboard_t *name_keyboard;

// Where the browser is, and the folders in it, sorted.
static char folder_at[AUDIOBOOKDB_FOLDER_MAX];
static char **folder_names;
static int folder_count;
static bool folder_shown; // the rows on the page are those of folder_at

static void folder_absolute(const char *rel, char *out, size_t size) {
	snprintf(out, size, "%s%s%s", card_root ? card_root : "", rel[0] ? "/" : "", rel);
}

bool folderpick_exists(const char *rel) {
	char path[768];
	folder_absolute(rel, path, sizeof(path));
	struct stat st;
	return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static void folder_names_free(void) {
	for (int i = 0; i < folder_count; i++) {
		free(folder_names[i]);
	}
	free(folder_names);
	folder_names = NULL;
	folder_count = 0;
}

static int folder_name_cmp(const void *a, const void *b) {
	return strcasecmp(*(const char *const *)a, *(const char *const *)b);
}

// The subfolders of `folder_at`: not the hidden ones (the player's own .local
// among them) and not the ones a desktop leaves behind, as the scans skip
// them too.
static void folder_read(void) {
	folder_names_free();
	char path[768];
	folder_absolute(folder_at, path, sizeof(path));
	DIR *dir = opendir(path);
	if (!dir) {
		return;
	}
	int capacity = 0;
	struct dirent *de;
	while ((de = readdir(dir)) != NULL && folder_count < FOLDER_ROWS_MAX) {
		if (de->d_name[0] == '.' || playlist_is_junk_name(de->d_name)) {
			continue;
		}
		char child[1024];
		if (snprintf(child, sizeof(child), "%s/%s", path, de->d_name) >= (int)sizeof(child)) {
			continue;
		}
		struct stat st;
		if (stat(child, &st) != 0 || !S_ISDIR(st.st_mode)) {
			continue;
		}
		if (folder_count == capacity) {
			int grown = capacity ? capacity * 2 : 32;
			char **names = realloc(folder_names, (size_t)grown * sizeof(*names));
			if (!names) {
				break;
			}
			folder_names = names;
			capacity = grown;
		}
		folder_names[folder_count] = strdup(de->d_name);
		if (!folder_names[folder_count]) {
			break;
		}
		folder_count++;
	}
	closedir(dir);
	if (folder_count > 1) {
		qsort(folder_names, (size_t)folder_count, sizeof(folder_names[0]), folder_name_cmp);
	}
}

static void folder_show(void);

static void folder_go(const char *rel) {
	memmove(folder_at, rel, strlen(rel) + 1);
	folder_read();
	folder_show();
}

// The folder `name` in the one on screen. False when its path is too long to keep.
static bool folder_child(const char *name, char out[AUDIOBOOKDB_FOLDER_MAX]) {
	int wrote = snprintf(out, AUDIOBOOKDB_FOLDER_MAX, "%s%s%s", folder_at, folder_at[0] ? "/" : "", name);
	return wrote > 0 && wrote < AUDIOBOOKDB_FOLDER_MAX;
}

static void folder_enter_cb(lv_event_t *e) {
	if (player_sheet_drag_active() || switcher_back_drag_active()) {
		return; // a swipe across the row, not a tap on it
	}
	int i = (int)(intptr_t)lv_event_get_user_data(e);
	if (i < 0 || i >= folder_count) {
		return;
	}
	char deeper[AUDIOBOOKDB_FOLDER_MAX];
	if (!folder_child(folder_names[i], deeper)) {
		toast_error("audiobook_folder_too_deep");
		return;
	}
	folder_go(deeper);
}

// ---------------------------------------------------------------------------
// a new folder
// ---------------------------------------------------------------------------

static bool name_layer_open(void) { return name_layer && !lv_obj_is_hidden(name_layer); }

static void name_layer_hide(void) {
	if (name_layer_open()) {
		lv_obj_set_hidden(name_layer, true);
		sx_mini_update_visibility(); // its keyboard goes with it
	}
}

static void new_folder_cb(lv_event_t *e) {
	(void)e;
	if (player_sheet_drag_active() || switcher_back_drag_active()) {
		return;
	}
	if (!storage_sd_writable()) {
		toast_error("download_no_card");
		return;
	}
	lv_textarea_set_text(name_field, "");
	keyboard_reset(name_keyboard);
	keyboard_set_field(name_keyboard, name_field);
	lv_obj_set_hidden(name_layer, false);
	sx_mini_update_visibility(); // its keyboard comes with it
	lv_obj_move_foreground(name_layer);
}

static void name_cancel_cb(lv_event_t *e) {
	(void)e;
	name_layer_hide();
}

// Made, and gone into: "Use this folder" is then the next thing to tap.
static void name_accept_cb(lv_event_t *e) {
	(void)e;
	char name[NAME_MAX + 1], rel[AUDIOBOOKDB_FOLDER_MAX], path[768];
	podcastdl_safe_name(lv_textarea_get_text(name_field), "", name, sizeof(name));
	if (!name[0]) {
		toast_error("files_name_invalid");
		return;
	}
	if (!folder_child(name, rel)) {
		toast_error("audiobook_folder_too_deep");
		return;
	}
	folder_absolute(rel, path, sizeof(path));
	if (!storage_sd_writable() || (!folderpick_exists(rel) && mkdir(path, 0755) != 0)) {
		toast_error("folder_not_made");
		return;
	}
	name_layer_hide();
	folder_go(rel);
}

// ---------------------------------------------------------------------------
// the page
// ---------------------------------------------------------------------------

// Back out of a folder rather than out of the browser, while there is one to
// back out of; and out of the name being typed before either.
static bool folder_back_has_step(void) { return name_layer_open() || folder_at[0] != '\0'; }

static bool folder_back_guard(void) {
	if (name_layer_open()) {
		name_layer_hide();
		return true;
	}
	if (!folder_at[0]) {
		return false;
	}
	char *slash = strrchr(folder_at, '/');
	if (slash) {
		*slash = '\0';
	} else {
		folder_at[0] = '\0';
	}
	folder_read();
	folder_show();
	return true;
}

static void folder_use_cb(lv_event_t *e) {
	(void)e;
	if (player_sheet_drag_active() || switcher_back_drag_active()) {
		return;
	}
	char rel[AUDIOBOOKDB_FOLDER_MAX];
	snprintf(rel, sizeof(rel), "%s", folder_at);
	pick->use(rel);
}

// A 2.0 card with a glyph before its name: a folder (a chevron after it), or
// the accent "Use this folder" with what taking it does under the name.
static lv_obj_t *folder_row(const lv_image_dsc_t *glyph, const char *text, const char *note, bool accent, lv_event_cb_t cb, int index) {
	lv_obj_t *row = lv_btn_create(folder_list);
	lv_obj_remove_style_all(row);
	sx_card_style(row);
	// A fixed height for a plain folder: LVGL places a content-sized row's
	// single track at its top when a minimum height makes it taller.
	lv_obj_set_size(row, lv_pct(100), note ? LV_SIZE_CONTENT : SX_CARD_MIN_H + 2 * SX_CARD_PAD_V);
	lv_obj_set_style_pad_column(row, 16, 0);
	lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_scrollable(row, false);
	// Presses bubble up to the list, so the swipe-back can start on a row.
	lv_obj_set_event_bubble(row, true);
	lv_obj_add_event_cb(row, cb, LV_EVENT_CLICKED, (void *)(intptr_t)index);

	lv_obj_t *icon = lv_image_create(row);
	lv_image_set_src(icon, glyph);
	lv_obj_set_width(icon, ROW_ICON_W); // the names in one line, whatever is before them
	lv_image_set_inner_align(icon, LV_IMAGE_ALIGN_CENTER);
	lv_obj_add_style(icon, accent ? &sx_style_icon_accent : &sx_style_icon2, 0);

	lv_obj_t *column = lv_obj_create(row);
	lv_obj_remove_style_all(column);
	lv_obj_set_height(column, LV_SIZE_CONTENT);
	lv_obj_set_flex_grow(column, 1);
	lv_obj_set_flex_flow(column, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_row(column, 4, 0);
	lv_obj_set_event_bubble(column, true);
	lv_obj_set_clickable(column, false);

	lv_obj_t *label = lv_label_create(column);
	lv_obj_set_width(label, lv_pct(100));
	lv_label_set_text(label, text);
	lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
	lv_obj_add_style(label, accent ? &sx_style_text_accent : &sx_style_text, 0);
	lv_obj_set_style_text_font(label, &font_ui_24, 0);

	if (note) {
		lv_obj_t *sub = lv_label_create(column);
		lv_obj_set_width(sub, lv_pct(100));
		lv_label_set_long_mode(sub, LV_LABEL_LONG_WRAP);
		lv_label_set_text(sub, note);
		lv_obj_add_style(sub, &sx_style_text2, 0);
		lv_obj_set_style_text_font(sub, &font_ui_21, 0);
	}
	return row;
}

static void folder_show(void) {
	folder_shown = true;
	lv_obj_clean(folder_list);
	lv_label_set_text(settingsrow_page_title(folder_screen), folder_at[0] ? folder_at : tr("audiobook_folder_card"));

	char current[AUDIOBOOKDB_FOLDER_MAX];
	pick->current(current, sizeof(current));

	if (folder_at[0] || pick->root) {
		folder_row(&icon_check, tr("audiobook_folder_use"), pick->use_note ? tr(pick->use_note) : NULL, true, folder_use_cb, -1);
	}
	if (pick->create) {
		folder_row(&icon_plus, tr("files_new_folder"), NULL, false, new_folder_cb, -1);
	}
	for (int i = 0; i < folder_count; i++) {
		char rel[AUDIOBOOKDB_FOLDER_MAX + 256];
		snprintf(rel, sizeof(rel), "%s%s%s", folder_at, folder_at[0] ? "/" : "", folder_names[i]);
		// The folder in force stands out, so the way back to it is plain.
		lv_obj_t *row = folder_row(&icon_folder, folder_names[i], NULL, audiobookdb_folder_matches(current, rel), folder_enter_cb, i);
		lv_obj_t *chev = lv_image_create(row);
		lv_image_set_src(chev, &icon_chevron_right);
		lv_obj_add_style(chev, &sx_style_icon2, 0);
	}
	if (folder_count == 0) {
		lv_obj_t *note = lv_label_create(folder_list);
		lv_label_set_long_mode(note, LV_LABEL_LONG_WRAP);
		lv_obj_set_width(note, lv_pct(100));
		lv_obj_add_style(note, &sx_style_text2, 0);
		lv_obj_set_style_text_font(note, &font_ui_21, 0);
		lv_obj_set_style_pad_hor(note, 6, 0);
		lv_label_set_text(note, tr("audiobook_folder_none"));
	}
	lv_obj_scroll_to_y(folder_list, 0, LV_ANIM_OFF);
}

void folderpick_open(const folderpick_t *wanted) {
	pick = wanted;
	// Opened on the folder that holds the one in force, so a change is one
	// tap away from where the user already is; at the root when that folder
	// is gone.
	char current[AUDIOBOOKDB_FOLDER_MAX];
	pick->current(current, sizeof(current));
	char *slash = strrchr(current, '/');
	*(slash ? slash : current) = '\0';
	name_layer_hide();
	folder_go(folderpick_exists(current) ? current : "");
	switch_screen(folder_screen);
}

static void folder_screen_unloaded_cb(lv_event_t *e) {
	(void)e;
	// Nothing of the browser is kept while it is not on screen.
	name_layer_hide();
	lv_obj_clean(folder_list);
	folder_names_free();
	folder_shown = false;
}

// Back on the browser from a page opened over it (the player, say): the
// level it was on is read and drawn again.
static void folder_screen_loaded_cb(lv_event_t *e) {
	(void)e;
	if (!folder_shown && pick) {
		folder_read();
		folder_show();
	}
}

static void build_name_layer(gui_config_t *cfg) {
	name_layer = lv_obj_create(folder_screen);
	lv_obj_set_size(name_layer, cfg->screen_width, cfg->screen_height);
	lv_obj_align(name_layer, LV_ALIGN_TOP_LEFT, 0, 0);
	lv_obj_add_style(name_layer, &theme_style_screen, 0);
	lv_obj_set_style_bg_opa(name_layer, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(name_layer, 0, 0);
	lv_obj_set_style_radius(name_layer, 0, 0);
	lv_obj_set_style_pad_all(name_layer, 0, 0);
	lv_obj_set_scrollable(name_layer, false);
	lv_obj_set_hidden(name_layer, true);
	settingsrow_title(name_layer, cfg, "files_new_folder");

	lv_obj_t *cancel = lv_btn_create(name_layer);
	lv_obj_set_size(cancel, SX_HEADER_BTN, SX_HEADER_H);
	lv_obj_align(cancel, LV_ALIGN_TOP_RIGHT, 0, SX_STATUSBAR_H);
	lv_obj_set_style_bg_opa(cancel, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(cancel, 0, 0);
	lv_obj_set_style_shadow_width(cancel, 0, 0);
	lv_obj_set_style_pad_all(cancel, 0, 0);
	lv_obj_add_event_cb(cancel, name_cancel_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_t *icon = lv_image_create(cancel);
	lv_image_set_src(icon, &icon_close);
	lv_obj_add_style(icon, &theme_style_icon, 0);
	lv_obj_center(icon);

	name_field = settingsrow_name_field(name_layer, cfg, 80);
	keyboard_style_caret(name_field);
	name_keyboard = keyboard_create(name_layer, cfg->screen_width, 316, name_field, NULL, "ok", name_accept_cb, NULL);
}

void folderpick_init(gui_config_t *cfg) {
	card_root = cfg->sd_root_path;
	folder_screen = lv_obj_create(NULL);
	folder_list = settingsrow_page(folder_screen, cfg, "audiobook_folder_card");
	settingsrow_title_corner_slots(settingsrow_page_title(folder_screen), cfg, 0);
	lv_label_set_long_mode(settingsrow_page_title(folder_screen), LV_LABEL_LONG_DOT);
	switcher_attach_back_gesture(folder_screen);
	switcher_set_back_guard(folder_screen, folder_back_guard);
	switcher_set_back_guard_peek(folder_screen, folder_back_has_step);
	lv_obj_add_event_cb(folder_screen, folder_screen_unloaded_cb, LV_EVENT_SCREEN_UNLOADED, NULL);
	lv_obj_add_event_cb(folder_screen, folder_screen_loaded_cb, LV_EVENT_SCREEN_LOADED, NULL);
	build_name_layer(cfg);
}
