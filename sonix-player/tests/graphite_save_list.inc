// The button that saves a whole list of a streaming service to the card, and "Save to
// the card" of one track: SONIX_UI_TEST_SAVE_LIST=yandex or =zvuk
//
//   - it is on the lists made of tracks, and not on the lists of playlists;
//   - it asks, saying how many tracks go where; "Cancel" fetches nothing;
//   - the tracks are in Music/<service>/<Playlist>, each with its tags and its cover
//     inside, the two of one name both, the one that is gone passed over;
//   - the folder stands in the order of the playlist, not of the names;
//   - saved again, nothing is fetched or written again;
//   - a track by itself is in Music/<service>, no folder of its own;
//   - its album, saved after it, has it too;
//   - while a list is being saved the button stops it.
#include <sys/time.h>

#include "src/system/library/folderorder.h"
#include "src/system/library/metadata.h"
#include "src/system/streaming/streamsave.h"
#include "src/system/streaming/yandexdl.h"

static struct {
	bool yandex;
	lv_obj_t *home;
	const char *playlists, *playlist, *files[8];
	char folder[600], service[300];
} sl;

static bool sl_busy(void) { return sl.yandex ? yandexdl_busy() : zvukdl_busy(); }

static lv_obj_t *sl_button(void) {
	lv_obj_t *glyph = find_visible_image(lv_screen_active(), &icon_download);
	return glyph ? lv_obj_get_parent(glyph) : NULL;
}

// What is written on the page under `sl_below`, also where the row has cut it short.
static int sl_below = -1;
static lv_obj_t *sl_label(lv_obj_t *root, const char *text) {
	if (lv_obj_is_hidden(root))
		return NULL;
	if (lv_obj_check_type(root, &lv_label_class)) {
		const char *is = lv_label_get_text(root);
		size_t len = strlen(is);
		lv_area_t area;
		lv_obj_get_coords(root, &area);
		if (area.y1 <= sl_below)
			return NULL;
		if (!strcmp(is, text) || (len > 6 && !strcmp(is + len - 3, "...") && !strncmp(is, text, len - 3)))
			return root;
	}
	for (uint32_t i = 0; i < lv_obj_get_child_count(root); i++) {
		lv_obj_t *found = sl_label(lv_obj_get_child(root, (int)i), text);
		if (found)
			return found;
	}
	return NULL;
}

// A row of the list in front by its name; the finger on it for a tap or a hold.
static bool sl_row(const char *text, bool down) {
	lv_obj_t *label = sl_label(lv_screen_active(), text);
	if (!label)
		return false;
	lv_area_t area;
	lv_obj_update_layout(label);
	lv_obj_get_coords(label, &area);
	input((area.x1 + area.x2) / 2, (area.y1 + area.y2) / 2, down);
	return true;
}

static int sl_count(const char *folder, const char *ending) {
	char line[1000];
	snprintf(line, sizeof(line), "find '%s' -maxdepth 1 -type f -name '*%s' | wc -l", folder, ending);
	FILE *f = popen(line, "r");
	int n = -1;
	assert(f && fscanf(f, "%d", &n) == 1);
	pclose(f);
	return n;
}

static int sl_leftovers(void) { // the unfinished: none, whatever happened
	char line[1000];
	snprintf(line, sizeof(line), "find '%s' -name '*.part' | wc -l", sl.service);
	FILE *f = popen(line, "r");
	int n = -1;
	assert(f && fscanf(f, "%d", &n) == 1);
	pclose(f);
	return n;
}

static bool sl_picture(const char *path) { // a JPEG inside, before the audio
	static uint8_t head[256 * 1024];
	FILE *f = fopen(path, "rb");
	assert(f);
	size_t n = fread(head, 1, sizeof(head), f);
	fclose(f);
	return memmem(head, n, "image/jpeg", 10) != NULL && memmem(head, n, "\xff\xd8\xff", 3) != NULL;
}

static void sl_check_playlist(void) {
	char path[700];
	folder_place_t places[8];
	int count = 0;
	while (sl.files[count])
		count++;
	for (int i = 0; i < count; i++) {
		snprintf(path, sizeof(path), "%s/%s", sl.folder, sl.files[i]);
		printf("save list: %s\n", path);
		assert(access(path, F_OK) == 0);
		assert(sl_picture(path));
		song_metadata_t *tags = calloc(1, sizeof(*tags));
		metadata_read(path, tags);
		assert(tags->title[0] && tags->artist[0] && tags->album[0]);
		free(tags);
	}
	assert(sl_count(sl.folder, "") == count + 1); // and the list itself
	assert(sl_count(sl.folder, ".m3u8") == 1);
	folderorder_places(sl.folder, sl.files, (size_t)count, true, places);
	for (int i = 1; i < count; i++)
		assert(folderorder_cmp(&places[i - 1], &places[i]) < 0);
}

static void save_list_states(lv_timer_t *timer) {
	static int step, waiting, saved;
	static time_t written;
	static char path[700];
	struct stat st;
	switch (step) {
	case 0: {
		hc_setup(timer);
		sl.yandex = strcmp(getenv("SONIX_UI_TEST_SAVE_LIST"), "zvuk") != 0;
		if (sl.yandex) {
			sl.home = yandex_screen;
			sl.playlists = "yandex_playlists";
			sl.playlist = "Дорога: лето / 2026?";
			static const char *const FILES[] = {"Mock Artist - Track 5001.mp3", "Mock Artist - Encrypted Sine.flac", "Third Voice - Track 5000.mp3", "Mock Artist - Encrypted Sine (201).mp3", "Другой Артист - Track 5002.mp3"};
			memcpy(sl.files, FILES, sizeof(FILES));
		} else {
			char message[256];
			assert(zvuk_sign_in("a1b2c3d4e5f60718293a4b5c6d7e8f90", message, sizeof(message)) == CARDIMPORT_OK);
			sl.home = zvuk_screen;
			sl.playlists = "zvuk_playlists";
			sl.playlist = "Mock mix";
			static const char *const FILES[] = {"Pink Floyd - Breathe.flac", "Кино - Группа крови.flac", "Pink Floyd - Time.flac", "Кино - Закрой за мной дверь.flac", "Кино - Война.flac"};
			memcpy(sl.files, FILES, sizeof(FILES));
		}
		char name[200];
		streamsave_list_name(sl.playlist, name, sizeof(name));
		snprintf(sl.service, sizeof(sl.service), "%s/Music/%s", getenv("SONIX_SD_ROOT"), sl.yandex ? "yandex" : "zvuk");
		snprintf(sl.folder, sizeof(sl.folder), "%s/%s", sl.service, name);
		break;
	}
	case 1:
		if (library_scan_running())
			return;
		switch_screen_no_history(sl.home);
		break;
	case 2:
	case 16:
	case 22: {
		lv_obj_t *label = dt_label(lv_screen_active(), tr(sl.playlists));
		if (!label) {
			assert(waiting++ < 40);
			return;
		}
		lv_obj_send_event(settings_row_of(label), LV_EVENT_CLICKED, NULL);
		break;
	}
	case 3:
		if (!sl_label(lv_screen_active(), sl.playlist)) {
			assert(waiting++ < 60);
			return;
		}
		assert(!sl_button()); // playlists are not tracks
		assert(sl_row(sl.playlist, true));
		break;
	case 4:
	case 18:
	case 24:
		input(point.x, point.y, false);
		break;
	case 5:
		if (!sl_button()) {
			assert(waiting++ < 60);
			return;
		}
		break;
	case 6: {
		capture("save-list-button");
		lv_area_t mine, queue;
		lv_obj_get_coords(sl_button(), &mine);
		lv_obj_get_coords(lv_obj_get_parent(find_visible_image(lv_screen_active(), &npicon_queue)), &queue);
		assert(mine.y1 == queue.y1 && mine.x2 < queue.x1 + 8 && mine.x1 > 0);
		lv_obj_send_event(sl_button(), LV_EVENT_CLICKED, NULL);
		break;
	}
	case 7:
		assert(dt_label(lv_layer_top(), tr("svc_save_list_question")));
		capture("save-list-question");
		dt_press(tr("cancel"));
		break;
	case 8:
		assert(!sl_busy() && access(sl.service, F_OK) != 0);
		lv_obj_send_event(sl_button(), LV_EVENT_CLICKED, NULL);
		dt_press(tr("svc_save_list"));
		waiting = 0;
		break;
	case 9: // the yes comes as the sheet closes
		if (waiting == 2) {
			assert(sl_busy() || access(sl.folder, F_OK) == 0);
			capture("save-list-saving");
		}
		if (sl_busy() || waiting < 4) {
			assert(waiting++ < 200);
			return;
		}
		break;
	case 10:
		capture("save-list-saved");
		sl_check_playlist();
		snprintf(path, sizeof(path), "%s/%s", sl.folder, sl.files[0]);
		assert(stat(path, &st) == 0);
		written = st.st_mtime;
		assert(utimes(path, (struct timeval[2]){{1000000000, 0}, {1000000000, 0}}) == 0);
		lv_obj_send_event(sl_button(), LV_EVENT_CLICKED, NULL); // once more: all there
		dt_press(tr("svc_save_list"));
		waiting = 0;
		break;
	case 11:
		if (sl_busy() || waiting < 4) {
			assert(waiting++ < 200);
			return;
		}
		sl_check_playlist();
		assert(stat(path, &st) == 0 && st.st_mtime == 1000000000 && written != st.st_mtime);
		assert(!library_scan_running() || waiting++ < 200);
		break;
	case 12: // the folder, as the player shows it
		if (library_scan_running()) {
			assert(waiting++ < 400);
			return;
		}
		sx_toast_dismiss();
		browser_open_dir_public(sl.folder);
		switch_screen_no_history(browser_screen);
		waiting = 0;
		break;
	case 13: {
		for (int i = 0; sl.files[i]; i++) { // each under the one before it
			lv_obj_t *label = sl_label(browser_screen, sl.files[i]);
			if (!label) {
				sl_below = -1;
				assert(waiting++ < 60);
				return;
			}
			lv_area_t area;
			lv_obj_get_coords(label, &area);
			sl_below = area.y1;
		}
		sl_below = -1;
		capture("save-list-folder");
		if (!sl.yandex) {
			step = 14;
			return;
		}
		switch_screen_no_history(sl.home);
		step = 16;
		waiting = 0;
		return;
	}
	case 14: { // Zvuk: a track by itself, then its album
		zvuk_track_t t = {.id = "1008", .album_id = "703", .title = "Dogs", .artist = "Pink Floyd", .album = "Animals", .track_number = 1, .available = true};
		assert(zvukdl_track(&t));
		waiting = 0;
		break;
	}
	case 15:
		if (sl_busy()) {
			assert(waiting++ < 200);
			return;
		}
		snprintf(path, sizeof(path), "%s/Pink Floyd - Dogs.flac", sl.service);
		assert(access(path, F_OK) == 0 && sl_picture(path));
		assert(zvukdl_album("701", "Группа крови"));
		step = 28;
		waiting = 0;
		return;
	case 17:
		if (!sl_row("Two of them", true)) {
			assert(waiting++ < 60);
			return;
		}
		break;
	case 19: // one track, by its menu
		if (!sl_row("Track 5003", true)) {
			assert(waiting++ < 60);
			return;
		}
		waiting = 0;
		break;
	case 20:
		if (++waiting < 6)
			return;
		input(point.x, point.y, false);
		capture("save-track-menu");
		dt_press(tr("yandex_save"));
		waiting = 0;
		break;
	case 21: {
		static bool looking;
		if (looking) { // beside the folders of the lists
			if (!sl_label(browser_screen, "Third Voice - Track 5003.mp3") || waiting < 4) {
				assert(waiting++ < 60);
				return;
			}
			capture("save-track-folder");
			assert(yandexdl_album("905", "Album 905")); // its album has it as well
			switch_screen_no_history(sl.home);
			waiting = 0;
			break;
		}
		if (sl_busy() || waiting < 4) {
			assert(waiting++ < 200);
			return;
		}
		snprintf(path, sizeof(path), "%s/Third Voice - Track 5003.mp3", sl.service);
		printf("save list: %s\n", path);
		assert(access(path, F_OK) == 0 && sl_picture(path));
		assert(sl_count(sl.service, ".mp3") == 1 && sl_count(sl.service, "") == 1);
		sx_toast_dismiss();
		browser_open_dir_public(sl.service);
		switch_screen_no_history(browser_screen);
		looking = true;
		waiting = 0;
		return;
	}
	case 23:
		if (sl_busy() || !sl_row("Sixty", true)) {
			assert(waiting++ < 200);
			return;
		}
		{
			char line[1000];
			snprintf(line, sizeof(line), "test \"$(find '%s' -path '*Album 905*' -name '*.mp3' | wc -l)\" = 10 && find '%s' -path '*Album 905*' -name '*5003*' | grep -q .", sl.service, sl.service);
			assert(system(line) == 0);
		}
		sc_covers("0.3"); // time to press
		break;
	case 25:
		if (!sl_button()) {
			assert(waiting++ < 60);
			return;
		}
		lv_obj_send_event(sl_button(), LV_EVENT_CLICKED, NULL);
		dt_press(tr("svc_save_list"));
		waiting = 0;
		break;
	case 26:
		snprintf(path, sizeof(path), "%s/Sixty", sl.service);
		if (access(path, F_OK) != 0 || sl_count(path, ".mp3") < 3) {
			assert(waiting++ < 200);
			return;
		}
		lv_obj_send_event(sl_button(), LV_EVENT_CLICKED, NULL);
		waiting = 0;
		break;
	case 27:
		if (!waiting) {
			assert(dt_label(lv_layer_top(), tr("downloads_stop_saving_question")));
			capture("save-list-stop");
			dt_press(tr("downloads_stop"));
		}
		if (sl_busy() || waiting < 4) {
			assert(waiting++ < 60);
			return;
		}
		saved = sl_count(path, ".mp3");
		printf("save list: stopped after %d of 60\n", saved);
		assert(saved >= 3 && saved < 60 && sl_count(path, ".m3u8") == 1);
		waiting = 0;
		break;
	case 28:
		if (sl_busy()) {
			assert(waiting++ < 200);
			return;
		}
		if (!sl.yandex) { // three of four are to be had
			snprintf(path, sizeof(path), "%s/Кино/Группа крови (1988)", sl.service);
			assert(sl_count(path, ".flac") == 3);
		}
		assert(sl_leftovers() == 0);
		printf("UI_TEST_PASS save list (%s): the button, the question, the files, their order, once more, one track, its album, the stop\n", getenv("SONIX_UI_TEST_SAVE_LIST"));
		fflush(stdout);
		exit(0);
	}
	step++;
}
