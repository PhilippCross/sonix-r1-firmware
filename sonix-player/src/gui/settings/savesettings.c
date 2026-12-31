#include "savesettings.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "src/gui/fonts/fonts.h"
#include "src/gui/shell/folderpick.h"
#include "src/gui/shell/settingsrow.h"
#include "src/gui/shell/switcher.h"
#include "src/gui/shell/sx_styles.h"
#include "src/gui/shell/theme.h"
#include "src/gui/shell/toast.h"
#include "src/system/core/lang.h"
#include "src/system/library/audiobookdb.h"
#include "src/system/library/library.h"
#include "src/system/streaming/podcastdl.h"
#include "src/system/streaming/saveplan.h"

lv_obj_t *savesettings_screen;

// The service the examples are written with; every other has a folder beside it.
#define EXAMPLE_SERVICE "yandex"

static lv_obj_t *folder_value;
static lv_obj_t *unseen_note; // the library does not read the folder
static lv_obj_t *tracks_pill[SAVEPLAN_TRACKS_COUNT];
static lv_obj_t *tracks_example;
static lv_obj_t *list_switch;

static lv_obj_t *note_line(lv_obj_t *parent, const char *text) {
	lv_obj_t *note = lv_label_create(parent);
	lv_label_set_long_mode(note, LV_LABEL_LONG_WRAP);
	lv_obj_set_width(note, lv_pct(100));
	lv_obj_add_style(note, &sx_style_text2, 0);
	lv_obj_set_style_text_font(note, &font_ui_21, 0);
	lv_obj_set_style_pad_hor(note, 6, 0);
	lv_label_set_text(note, text);
	return note;
}

// Whether `inside` is the folder `folder` or one somewhere in it.
static bool folder_within(const char *folder, const char *inside) {
	size_t len = strlen(folder);
	return strncasecmp(folder, inside, len) == 0 && (inside[len] == '\0' || inside[len] == '/');
}

// Whether the library's scan reads what lies in `rel`: all of the card, or the folders
// at its root it is limited to.
static bool library_reads(const char *rel) {
	int count = 0;
	char **names = library_scan_folders(&count);
	bool read = count == 0;
	for (int i = 0; i < count && !read; i++) {
		read = folder_within(names[i], rel);
	}
	library_scan_folders_free(names, count);
	return read;
}

static void refresh(void) {
	if (!folder_value) {
		return;
	}
	saveplan_t plan;
	saveplan_get(&plan);
	lv_label_set_text(folder_value, plan.root[0] ? plan.root : tr("audiobook_folder_card"));
	lv_obj_set_hidden(unseen_note, library_reads(plan.root[0] ? plan.root : EXAMPLE_SERVICE));
	for (int i = 0; i < SAVEPLAN_TRACKS_COUNT; i++) {
		settingsrow_pill_active(tracks_pill[i], (int)plan.tracks == i);
	}

	char folder[SAVEPLAN_ROOT_MAX + 16], path[600];
	saveplan_shown(&plan, EXAMPLE_SERVICE, NULL, folder, sizeof(folder));
	const char *artist = tr("save_example_artist"), *track = tr("track");
	switch (plan.tracks) {
	case SAVEPLAN_BY_ARTIST:
		snprintf(path, sizeof(path), "%s/%s/%s - %s.flac", folder, artist, artist, track);
		break;
	case SAVEPLAN_BY_ALBUM:
		snprintf(path, sizeof(path), "%s/%s/%s (2026)/01 - %s.flac", folder, artist, tr("save_example_album"), track);
		break;
	default:
		snprintf(path, sizeof(path), "%s/%s - %s.flac", folder, artist, track);
	}
	lv_label_set_text(tracks_example, path);

	if (plan.list_folder) {
		lv_obj_add_state(list_switch, LV_STATE_CHECKED);
	} else {
		lv_obj_remove_state(list_switch, LV_STATE_CHECKED);
	}
}

// ---------------------------------------------------------------------------
// the folder
// ---------------------------------------------------------------------------

static void folder_current(char *out, size_t size) {
	saveplan_t plan;
	saveplan_get(&plan);
	snprintf(out, size, "%s", plan.root);
}

static void folder_use(const char *rel) {
	// The music scan passes over these two: what is saved there would be lost to the
	// library, and the first would have it among the books.
	char books[AUDIOBOOKDB_FOLDER_MAX];
	audiobookdb_folder(books, sizeof(books));
	if (folder_within(books, rel) || folder_within(PODCASTDL_FOLDER, rel)) {
		toast_error("save_folder_taken");
		return;
	}
	if (!saveplan_set_root(rel)) {
		toast_error("audiobook_folder_too_deep");
		return;
	}
	switch_screen_return_to(savesettings_screen);
}

static void folder_open_cb(lv_event_t *e) {
	(void)e;
	static const folderpick_t pick = {.use_note = "save_folder_use_note", .root = true, .create = true, .current = folder_current, .use = folder_use};
	folderpick_open(&pick);
}

// ---------------------------------------------------------------------------
// the layout
// ---------------------------------------------------------------------------

static void tracks_pick_cb(lv_event_t *e) {
	if (switcher_back_drag_active()) {
		return;
	}
	saveplan_set_tracks((saveplan_tracks_t)(intptr_t)lv_event_get_user_data(e));
	refresh();
}

static void list_switch_cb(lv_event_t *e) {
	(void)e;
	saveplan_set_list_folder(lv_obj_has_state(list_switch, LV_STATE_CHECKED));
}

static void loaded_cb(lv_event_t *e) {
	(void)e;
	refresh();
}

void savesettings_init(gui_config_t *cfg) {
	savesettings_screen = lv_obj_create(NULL);
	lv_obj_t *container = settingsrow_page(savesettings_screen, cfg, "save_settings");
	settingsrow_title_corner_slots(settingsrow_page_title(savesettings_screen), cfg, 0);

	settingsrow_add(container, "save_folder", &folder_value, folder_open_cb, NULL);
	lv_label_set_long_mode(folder_value, LV_LABEL_LONG_DOT);
	lv_obj_set_style_max_width(folder_value, lv_pct(55), 0);
	unseen_note = note_line(container, tr("save_folder_unseen_note"));
	note_line(container, tr("save_folder_note"));

	static const char *const TRACKS[SAVEPLAN_TRACKS_COUNT] = {"save_tracks_together", "save_tracks_by_artist", "save_tracks_by_album"};
	lv_obj_t *pills;
	settingsrow_pills(container, "save_tracks", &pills);
	for (int i = 0; i < SAVEPLAN_TRACKS_COUNT; i++) {
		tracks_pill[i] = settingsrow_pill(pills, TRACKS[i], i, tracks_pick_cb);
	}
	tracks_example = note_line(container, "");

	settingsrow_switch_card(container, "save_list_folder", "save_list_folder_note", &list_switch, list_switch_cb);
	note_line(container, tr("save_album_note"));

	refresh();
	theme_register_refresh(refresh);
	switcher_attach_back_gesture(savesettings_screen);
	lv_obj_add_event_cb(savesettings_screen, loaded_cb, LV_EVENT_SCREEN_LOADED, NULL);
}
