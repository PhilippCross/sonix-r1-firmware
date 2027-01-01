// "Saving tracks" in the settings, and the ring in the status bar: SONIX_UI_TEST_SAVE_LAYOUT=1
//
//   - the page has a row of its own in the settings;
//   - the folder is chosen from those of the card, a new one can be made there, and the
//     ones of the audiobooks and the podcasts will not do;
//   - by artist: a track of two goes to the first of them;
//   - a playlist without a folder of its own keeps its order in the Playlist folder and
//     as a playlist of the player's, which a second save leaves alone once it was changed;
//   - by album: the track is where its album would have it;
//   - the ring only fills, closes at the end and goes away; called off, it goes at once.
#include "src/gui/settings/savesettings.h"
#include "src/system/library/playlists.h"
#include "src/system/streaming/saveplan.h"
#include "src/system/streaming/saveprogress.h"

#define SY_ROOT "Из сети"
static const char *const SY_FILES[] = {
	"Другой Артист/Другой Артист - Track 5002.mp3",
	"Mock Artist/Mock Artist, Third Voice - Вместе.mp3",
	"Mock Artist/Mock Artist - Encrypted Sine.flac",
	"Mock Artist/Mock Artist - Track 5001.mp3",
};
#define SY_COUNT 4

static lv_obj_t *sy_ring(lv_obj_t *root) { // in the status bar, also while it is hidden
	if (lv_obj_check_type(root, &lv_arc_class) && lv_obj_get_width(root) == 20)
		return root;
	for (uint32_t i = 0; i < lv_obj_get_child_count(root); i++) {
		lv_obj_t *found = sy_ring(lv_obj_get_child(root, (int)i));
		if (found)
			return found;
	}
	return NULL;
}

static void sy_click(const char *text) { // a row of the page in front, or a pill
	lv_obj_t *label = dt_label(lv_screen_active(), text);
	if (!label)
		printf("save layout: no \"%s\" on the page\n", text);
	assert(label);
	lv_obj_send_event(settings_row_of(label), LV_EVENT_CLICKED, NULL);
}

static void sy_playlist(int expected) { // the player's own, in the order of the service
	char path[900], **paths = NULL;
	int count = playlists_load("По местам", &paths, NULL, NULL);
	printf("save layout: the playlist has %d of %d\n", count, expected);
	assert(count == expected);
	for (int i = 0; i < SY_COUNT; i++) {
		snprintf(path, sizeof(path), "%s/" SY_ROOT "/yandex/%s", getenv("SONIX_SD_ROOT"), SY_FILES[i]);
		assert(!strcmp(paths[i], path));
	}
	playlists_free_list(paths, count);
}

static void save_layout_states(lv_timer_t *timer) {
	static int step, waiting, percent, seen;
	static char card[300], path[900];
	static lv_obj_t *ring;
	switch (step) {
	case 0:
		hc_setup(timer);
		snprintf(card, sizeof(card), "%s", getenv("SONIX_SD_ROOT"));
		snprintf(path, sizeof(path), "%s/Podcast", card);
		assert(mkdir(path, 0755) == 0 || errno == EEXIST);
		ring = sy_ring(lv_layer_top());
		assert(ring && lv_obj_is_hidden(ring) && !lv_obj_is_clickable(ring));
		assert(saveprogress_percent() == SAVEPROGRESS_NONE);
		break;
	case 1:
		if (library_scan_running())
			return;
		switch_screen_no_history(settings_screen);
		break;
	case 2:
		capture("save-settings-row");
		sy_click(tr("save_settings"));
		assert(lv_screen_active() == savesettings_screen);
		break;
	case 3:
		capture("save-settings");
		assert(dt_label(savesettings_screen, "Music"));
		assert(dt_label(savesettings_screen, "Music/yandex/Исполнитель - Трек.flac"));
		assert(!dt_label(savesettings_screen, tr("save_folder_unseen_note")));
		library_scan_folders_set((const char *const[]){"Graphite"}, 1);
		sy_click(tr("save_folder"));
		break;
	case 4:
		capture("save-folder");
		assert(dt_label(lv_screen_active(), tr("audiobook_folder_use"))); // the card itself will do
		assert(!dt_label(lv_screen_active(), "Playlist"));
		sy_click("Podcast");
		break;
	case 5:
		sy_click(tr("audiobook_folder_use"));
		assert(dt_label(lv_layer_top(), tr("save_folder_taken")) || dt_label(lv_layer_sys(), tr("save_folder_taken")));
		capture("save-folder-taken");
		assert(lv_screen_active() != savesettings_screen);
		sx_toast_dismiss();
		back_btn_cb(NULL);
		assert(dt_label(lv_screen_active(), "Podcast")); // out of the folder, not of the page
		break;
	case 6:
		sy_click(tr("files_new_folder"));
		break;
	case 7:
		lv_textarea_set_text(find_field(lv_screen_active()), " " SY_ROOT "? ");
		capture("save-folder-name");
		assert(keyboard_shown_on(lv_screen_active()) && !sx_mini_visible());
		lv_obj_send_event(lv_obj_get_parent(dt_label(lv_screen_active(), tr("ok"))), LV_EVENT_CLICKED, NULL);
		break;
	case 8:
		snprintf(path, sizeof(path), "%s/" SY_ROOT, card);
		assert(access(path, F_OK) == 0 && !keyboard_shown_on(lv_screen_active()));
		assert(dt_label(lv_screen_active(), SY_ROOT)); // in it already
		capture("save-folder-made");
		sy_click(tr("audiobook_folder_use"));
		assert(lv_screen_active() == savesettings_screen);
		break;
	case 9:
		assert(dt_label(savesettings_screen, SY_ROOT));
		assert(dt_label(savesettings_screen, tr("save_folder_unseen_note")));
		capture("save-settings-unseen");
		library_scan_folders_set(NULL, 0);
		sy_click(tr("save_tracks_by_album"));
		assert(dt_label(savesettings_screen, SY_ROOT "/yandex/Исполнитель/Альбом (2026)/01 - Трек.flac"));
		sy_click(tr("save_tracks_by_artist"));
		assert(dt_label(savesettings_screen, SY_ROOT "/yandex/Исполнитель/Исполнитель - Трек.flac"));
		assert(!dt_label(savesettings_screen, tr("save_folder_unseen_note")));
		sy_click(tr("save_list_folder"));
		break;
	case 10: {
		capture("save-settings-artist");
		saveplan_t plan;
		saveplan_get(&plan);
		assert(!strcmp(plan.root, SY_ROOT) && plan.tracks == SAVEPLAN_BY_ARTIST && !plan.list_folder);
		sc_covers("0.6"); // time for the ring
		switch_screen_no_history(yandex_screen);
		break;
	}
	case 11: {
		lv_obj_t *label = dt_label(lv_screen_active(), tr("yandex_playlists"));
		if (!label) {
			assert(waiting++ < 40);
			return;
		}
		lv_obj_send_event(settings_row_of(label), LV_EVENT_CLICKED, NULL);
		waiting = 0;
		break;
	}
	case 12:
		if (!sl_row("По местам", true)) {
			assert(waiting++ < 60);
			return;
		}
		break;
	case 13:
		input(point.x, point.y, false);
		break;
	case 14:
		if (!sl_button()) {
			assert(waiting++ < 60);
			return;
		}
		lv_obj_send_event(sl_button(), LV_EVENT_CLICKED, NULL);
		break;
	case 15:
		capture("save-layout-question");
		dt_press(tr("svc_save_list"));
		waiting = 0;
		percent = -1;
		break;
	case 16: { // the ring, all the way round
		int now = saveprogress_percent();
		if (!yandexdl_busy() && now == SAVEPROGRESS_DONE && lv_arc_get_value(ring) == 100)
			break;
		if (!lv_obj_is_hidden(ring)) {
			int shown = lv_arc_get_value(ring);
			if (shown != percent)
				printf("save layout: the ring at %d\n", shown);
			assert(shown >= percent && shown < 100);
			seen += shown != percent;
			percent = shown;
			if (shown > 40 && seen > 0) {
				capture("save-ring");
				seen = -100;
			}
		}
		assert(waiting++ < 200);
		return;
	}
	case 17:
		assert(!lv_obj_is_hidden(ring) && percent > 40);
		capture("save-ring-closed");
		waiting = 0;
		break;
	case 18: // and it does not stay
		if (!lv_obj_is_hidden(ring)) {
			assert(waiting++ < 60);
			return;
		}
		for (int i = 0; i < SY_COUNT; i++) {
			snprintf(path, sizeof(path), "%s/" SY_ROOT "/yandex/%s", card, SY_FILES[i]);
			printf("save layout: %s\n", path);
			assert(access(path, F_OK) == 0 && sl_picture(path));
		}
		snprintf(path, sizeof(path), "%s/Playlist/По местам.m3u8", card);
		assert(access(path, F_OK) == 0);
		sy_playlist(SY_COUNT);
		snprintf(path, sizeof(path), "%s/Graphite/Audit-01.flac", card); // one of the listener's own
		assert(playlists_add_track("По местам", path));
		sc_covers("0");
		lv_obj_send_event(sl_button(), LV_EVENT_CLICKED, NULL);
		dt_press(tr("svc_save_list"));
		waiting = 0;
		break;
	case 19:
		if (sl_busy() || yandexdl_busy() || waiting < 4) {
			assert(waiting++ < 200);
			return;
		}
		sy_playlist(SY_COUNT + 1);
		assert(playlists_remove_positions("По местам", (const int[]){SY_COUNT}, 1) == 1);
		assert(playlists_remove_positions("По местам", (const int[]){1}, 1) == 1);
		sx_toast_dismiss();
		lv_obj_send_event(sl_button(), LV_EVENT_CLICKED, NULL);
		dt_press(tr("svc_save_list"));
		waiting = 0;
		break;
	case 20:
		if (yandexdl_busy() || waiting < 4) {
			assert(waiting++ < 200);
			return;
		}
		sy_playlist(SY_COUNT);
		sx_toast_dismiss();
		playlistpage_open();
		waiting = 0;
		break;
	case 21:
		if (!sl_label(lv_screen_active(), "По местам")) {
			assert(waiting++ < 40);
			return;
		}
		capture("save-layout-playlist");
		saveplan_set_tracks(SAVEPLAN_BY_ALBUM);
		assert(saveplan_set_root(""));
		{
			static yandex_track_t t = {.id = "5004", .album_id = "906", .title = "Track 5004", .artist = "Mock Artist", .album = "Album 906", .track_number = 1, .available = true};
			assert(yandexdl_track(&t));
		}
		waiting = 0;
		break;
	case 22:
		if (yandexdl_busy() || waiting < 4) {
			assert(waiting++ < 200);
			return;
		}
		{
			char line[1200];
			snprintf(line, sizeof(line), "find '%s/yandex' -type f; test \"$(find '%s/yandex' -mindepth 3 -maxdepth 3 -name '?? - Track 5004.mp3' | wc -l)\" = 1", card, card);
			assert(system(line) == 0);
		}
		sc_covers("1");
		assert(yandexdl_album("903", "Album 903")); // and called off half-way
		waiting = 0;
		break;
	case 23:
		if (lv_obj_is_hidden(ring) || waiting < 8) {
			assert(waiting++ < 60);
			return;
		}
		yandexdl_cancel_all();
		assert(saveprogress_percent() == SAVEPROGRESS_NONE);
		waiting = 0;
		break;
	case 24:
		if (++waiting < 4)
			return;
		assert(lv_obj_is_hidden(ring));
		printf("UI_TEST_PASS save layout: the row, the folder, the taken one, the new one, by artist, the playlist in its order, left alone once changed, by album, the ring\n");
		fflush(stdout);
		exit(0);
	}
	step++;
}
