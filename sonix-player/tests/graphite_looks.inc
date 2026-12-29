// SONIX_UI_TEST_LOOKS: the two looks of the tiles and the two of the player,
// switched while the pages stand.
//
//   - Tiles: in the extended look every one has its glyph on a plate, its name on
//     one line and the line under it filled in; in the minimal one the glyph is
//     the big one in the middle, and nothing stands outside the tile in either.
//   - Networks keeps the extended tile in both, with the state under each name.
//   - Player: the pieces of the extended look stand clear of each other and of the
//     edges, the sleeve is a square of its own size, the picture is asked for again
//     at the size of the look, and going back leaves the page as it was.
//   - Shuffle and repeat answer a tap there, and a hold brings the sheet.
//   - A notification is one low line, and stands over no control.
#include "src/gui/shell/toast.h"
#include "src/gui/fonts/fonts.h"
#include "src/gui/settings/appearance.h"
#include "src/gui/settings/musicsettings.h"
#include "src/system/remote/airplay.h"
#include "src/system/streaming/radio.h"

static void looks_undone(void *user) { (void)user; }

static lv_area_t looks_area(lv_obj_t *obj) {
	lv_area_t a;
	lv_obj_update_layout(obj);
	lv_obj_get_coords(obj, &a);
	return a;
}

static bool looks_apart(lv_obj_t *a, lv_obj_t *b) {
	lv_area_t x = looks_area(a), y = looks_area(b);
	return x.x2 < y.x1 || y.x2 < x.x1 || x.y2 < y.y1 || y.y2 < x.y1;
}

static lv_obj_t *looks_image(lv_obj_t *root, const lv_image_dsc_t *glyph) {
	lv_obj_t *image = find_visible_image(root, glyph);
	assert(image);
	return image;
}

// Every tile of a grid page, in the look it should have.
static void looks_tiles(lv_obj_t *page, bool plated, bool captions) {
	int tiles = 0;
	lv_obj_t *stack[256];
	int n = 0;
	stack[n++] = page;
	while (n) {
		lv_obj_t *obj = stack[--n];
		if (lv_obj_is_hidden(obj))
			continue;
		if (lv_obj_get_width(obj) == 218 && lv_obj_get_child_count(obj) == 3 && lv_obj_check_type(lv_obj_get_child(obj, 0), &lv_image_class)) {
			lv_obj_t *icon = lv_obj_get_child(obj, 0), *name = lv_obj_get_child(obj, 1), *sub = lv_obj_get_child(obj, 2);
			lv_area_t tile = looks_area(obj), i = looks_area(icon), l = looks_area(name), s = looks_area(sub);
			tiles++;
			assert(i.x1 >= tile.x1 && i.y1 >= tile.y1 && l.x1 >= tile.x1 && l.x2 <= tile.x2 && l.y2 <= tile.y2 && l.y1 > i.y2 - 1);
			const lv_image_dsc_t *glyph = lv_image_get_src(icon);
			if (plated) {
				assert(lv_obj_get_width(icon) == (lv_obj_get_height(obj) >= 188 ? 64 : 52) && glyph->header.w <= 40);
				assert(lv_obj_get_style_bg_opa(icon, 0) == LV_OPA_COVER && !lv_obj_is_hidden(sub));
				assert(s.y1 >= l.y1 && s.y2 < tile.y2);
				if (captions && !lv_label_get_text(sub)[0]) {
					printf("LOOKS: no caption under \"%s\"\n", lv_label_get_text(name));
					assert(!"a tile without its caption");
				}
			} else {
				assert(lv_obj_is_hidden(sub) && glyph->header.w >= 58);
				assert(LV_ABS((i.x1 + i.x2) - (tile.x1 + tile.x2)) <= 2 && LV_ABS((l.x1 + l.x2) - (tile.x1 + tile.x2)) <= 2);
			}
			continue;
		}
		for (uint32_t c = 0; c < lv_obj_get_child_count(obj) && n < 255; c++)
			stack[n++] = lv_obj_get_child(obj, (int)c);
	}
	printf("LOOKS: %d tiles\n", tiles);
	assert(tiles >= 2);
}

static void looks_tap(lv_obj_t *obj) {
	lv_area_t a = looks_area(obj);
	input((a.x1 + a.x2) / 2, (a.y1 + a.y2) / 2, true);
	input((a.x1 + a.x2) / 2, (a.y1 + a.y2) / 2, false);
}

static void looks_player_extended(void) {
	const int w = lv_display_get_horizontal_resolution(lv_display_get_default()), h = lv_display_get_vertical_resolution(lv_display_get_default());
	lv_obj_t *art = motion_art(player_screen);
	assert(art);
	lv_area_t a = looks_area(art);
	assert(lv_area_get_width(&a) == lv_area_get_height(&a) && lv_area_get_width(&a) == (h >= 800 ? 424 : 344));
	assert(a.y1 >= 44 && LV_ABS(a.x1 + a.x2 - (w - 1)) <= 1);
	lv_obj_t *const parts[] = {
		lv_obj_get_parent(looks_image(player_screen, &icon_shuffle)),
		lv_obj_get_parent(looks_image(player_screen, playlist_repeat() == PLAYBACK_REPEAT_TRACK ? &icon_repeat_one : &icon_repeat_all)),
		lv_obj_get_parent(looks_image(player_screen, &icon_skip_back)),
		lv_obj_get_parent(looks_image(player_screen, &icon_skip_forward)),
		lv_obj_get_parent(looks_image(player_screen, &icon_ellipsis_vertical)),
		lv_obj_get_parent(looks_image(player_screen, &npicon_chevron_right_sm)),
		art,
	};
	for (size_t i = 0; i < sizeof(parts) / sizeof(parts[0]); i++) {
		lv_area_t p = looks_area(parts[i]);
		assert(p.x1 >= 0 && p.x2 < w && p.y1 >= 0 && p.y2 < h);
		for (size_t j = 0; j < i; j++)
			assert(looks_apart(parts[i], parts[j]));
	}
	assert(looks_image(lv_layer_top(), &icon_chevron_down));
}

// ---------------------------------------------------------------------------
// SONIX_UI_TEST_LOOKS=text: the same pages at the three sizes of text.
//
// What is written stays whole: no line is cut at the top or the bottom by its own
// box or by the box around it, and no two stand on each other. A name that ends
// in dots is reported, not failed: a tile is as wide as it is.
// ---------------------------------------------------------------------------
// A message of a few words: one line of SX_TOAST_H, clear of the mini player.
static void looks_toast(const char *text) {
	lv_obj_t *line = find_label(lv_layer_top(), text);
	assert(line && visible(line));
	lv_area_t t = looks_area(lv_obj_get_parent(line)), l = looks_area(line);
	printf("LOOKS: a notification of one line is %d high, %d over the strip\n", (int)lv_area_get_height(&t),
		   (int)(lv_display_get_vertical_resolution(NULL) - sx_frame_slot_height() - 1 - t.y2));
	assert(lv_area_get_height(&t) == SX_TOAST_H && l.y1 >= t.y1 && l.y2 <= t.y2);
	assert(t.y2 < lv_display_get_vertical_resolution(NULL) - sx_frame_slot_height());
}

static bool looks_meet(lv_area_t *both, const lv_area_t *a, const lv_area_t *b) {
	*both = (lv_area_t){LV_MAX(a->x1, b->x1), LV_MAX(a->y1, b->y1), LV_MIN(a->x2, b->x2), LV_MIN(a->y2, b->y2)};
	return both->x1 <= both->x2 && both->y1 <= both->y2;
}

typedef struct {
	lv_obj_t *obj;
	lv_area_t ink;
} looks_line_t;
static looks_line_t looks_lines[200];
static int looks_line_count, looks_text_faults;

static void looks_collect(lv_obj_t *obj, lv_area_t clip, const char *where) {
	if (lv_obj_is_hidden(obj) || lv_obj_get_style_opa(obj, 0) < LV_OPA_10)
		return;
	lv_area_t a;
	lv_obj_get_coords(obj, &a);
	if (lv_obj_check_type(obj, &lv_label_class)) {
		const char *text = lv_label_get_text(obj);
		if (!text[0] || !looks_meet(&(lv_area_t){0}, &a, &clip))
			return;
		const lv_font_t *font = lv_obj_get_style_text_font(obj, 0);
		lv_point_t need;
		lv_area_t in;
		lv_obj_get_content_coords(obj, &in);
		lv_label_long_mode_t mode = lv_label_get_long_mode(obj);
		bool one_line = mode == LV_LABEL_LONG_SCROLL || mode == LV_LABEL_LONG_SCROLL_CIRCULAR || mode == LV_LABEL_LONG_CLIP;
		lv_text_get_size(&need, text, font, lv_obj_get_style_text_letter_space(obj, 0), lv_obj_get_style_text_line_space(obj, 0),
						 one_line ? LV_COORD_MAX : lv_area_get_width(&in), LV_TEXT_FLAG_NONE);
		lv_area_t ink = in;
		ink.y2 = ink.y1 + need.y - 1;
		if (lv_obj_get_style_text_align(obj, 0) == LV_TEXT_ALIGN_LEFT || lv_obj_get_style_text_align(obj, 0) == LV_TEXT_ALIGN_AUTO)
			ink.x2 = LV_MIN(ink.x2, ink.x1 + need.x - 1);
		// A line's box has air of its own above the letters and under them.
		const int air = lv_font_get_line_height(font) / 7;
		if (ink.y2 - air > a.y2 || ink.y1 + air < clip.y1 || ink.y2 - air > clip.y2) {
			printf("LOOKS TEXT %s: \"%s\" is cut: written %d..%d, box %d..%d, seen %d..%d\n", where, text, (int)ink.y1, (int)ink.y2, (int)a.y1, (int)a.y2, (int)clip.y1, (int)clip.y2);
			looks_text_faults++;
		}
		if (strstr(text, "\xE2\x80\xA6") || (strlen(text) > 3 && !strcmp(text + strlen(text) - 3, "...")))
			printf("LOOKS TEXT %s: \"%s\" ends in dots\n", where, text);
		ink.y1 += air;
		ink.y2 -= air;
		for (int i = 0; i < looks_line_count; i++)
			if (looks_meet(&(lv_area_t){0}, &looks_lines[i].ink, &ink)) {
				printf("LOOKS TEXT %s: \"%s\" stands on \"%s\"\n", where, text, lv_label_get_text(looks_lines[i].obj));
				looks_text_faults++;
			}
		if (looks_line_count < 200)
			looks_lines[looks_line_count++] = (looks_line_t){obj, ink};
		return;
	}
	lv_area_t inner = clip;
	if (!looks_meet(&inner, &a, &clip))
		return;
	bool scrolls = lv_obj_get_scroll_top(obj) > 0 || lv_obj_get_scroll_bottom(obj) > 0;
	if (scrolls) { // what goes on past the edge is there to be scrolled to
		inner.y1 = a.y1 - 4000;
		inner.y2 = a.y2 + 4000;
	}
	for (uint32_t i = 0; i < lv_obj_get_child_count(obj); i++)
		looks_collect(lv_obj_get_child(obj, (int)i), inner, where);
}

static void looks_text(lv_obj_t *root, const char *where) {
	lv_obj_update_layout(root);
	lv_area_t a;
	lv_obj_get_coords(root, &a);
	looks_line_count = 0;
	looks_collect(root, a, where);
	capture(where);
}

static void looks_text_states(lv_timer_t *timer) {
	enum { HOME, HOME_2, MUSIC, STREAMING, NETWORKS, TOAST, PLAYER, SETTINGS, PAGES };
	static const char *const names[PAGES] = {"home", "home-2", "music", "streaming", "networks", "toast", "player", "settings"};
	static int step = -3, page;
	lv_timer_set_period(timer, 350);
	if (step == -3) {
		hc_setup(timer);
		step++;
		return;
	}
	if (step == -2) {
		if (library_scan_running())
			return;
		main_menu_reset();
		const char *paths[2] = {getenv("SONIX_UI_TEST_NEXT"), getenv("SONIX_UI_TEST_TRACK")};
		playlist_set_mode(PLAYBACK_MODE_NORMAL);
		device_state_play_list(paths, 2, 0);
		player_refresh_now_playing();
		step++;
		return;
	}
	const int size = step < 0 ? 0 : step / 2, look = step < 0 ? 0 : step % 2;
	char where[64];
	snprintf(where, sizeof(where), "text-%d-%s-%s", size, look ? "extended" : "minimal", names[page]);
	if (step >= 0) {
		switch (page) {
		case HOME:
		case HOME_2:
			looks_text(main_menu_screen, where);
			break;
		case MUSIC:
			looks_text(music_screen, where);
			break;
		case STREAMING:
			looks_text(streaming_screen, where);
			break;
		case NETWORKS:
			looks_text(wireless_screen, where);
			break;
		case TOAST:
			looks_text(lv_obj_get_parent(find_label(lv_layer_top(), "Убрано: Метроном")), where);
			sx_toast_dismiss();
			break;
		case PLAYER:
			looks_text(player_screen, where);
			player_sheet_close(false);
			break;
		case SETTINGS:
			looks_text(appearance_screen, where);
			break;
		}
		page++;
	} else {
		page = PAGES;
	}
	if (page == PAGES) { // the next look, or the next size
		page = HOME;
		step++;
		if (step == 6) {
			fonts_set_text_size(FONTS_TEXT_NORMAL);
			if (looks_text_faults)
				printf("LOOKS TEXT: %d faults\n", looks_text_faults);
			fflush(stdout);
			assert(!looks_text_faults);
			printf("UI_TEST_PASS looks text\n");
			exit(0);
		}
		assert(fonts_set_text_size(step / 2)); // while the pages stand, as from the settings
		gridpage_set_look(step % 2 ? GRID_LOOK_EXTENDED : GRID_LOOK_MINIMAL);
		player_set_look(step % 2 ? PLAYER_LOOK_EXTENDED : PLAYER_LOOK_MINIMAL);
	}
	switch (page) {
	case HOME:
		switch_screen_no_history(main_menu_screen);
		home_go(0);
		break;
	case HOME_2:
		home_go(1);
		break;
	case MUSIC:
		switch_screen_no_history(music_screen);
		break;
	case STREAMING:
		switch_screen_no_history(streaming_screen);
		break;
	case NETWORKS:
		switch_screen_no_history(wireless_screen);
		break;
	case TOAST:
		sx_toast_undo("Убрано: Метроном", looks_undone, NULL);
		break;
	case PLAYER:
		player_sheet_open(false);
		lv_timer_set_period(timer, 900); // the sleeve, for the picture
		break;
	case SETTINGS:
		switch_screen_no_history(appearance_screen);
		break;
	}
}

// SONIX_UI_TEST_LOOKS=player: what else the page of the extended look shows -- a
// row of sleeves under the finger, words, a book, a station -- and the look
// changed with each of them up.
static void looks_nowplaying_settings(void) {
	switch_screen_no_history(musicsettings_screen);
	lv_obj_t *row = find_label(musicsettings_screen, tr("musicsettings_now_playing"));
	while (row && !lv_obj_is_clickable(row))
		row = lv_obj_get_parent(row);
	assert(row);
	lv_obj_send_event(row, LV_EVENT_CLICKED, NULL);
	assert(find_label(lv_screen_active(), tr("musicsettings_np_hide_track_count")));
}

static void looks_player_states(lv_timer_t *timer) {
	static int step, waiting;
	lv_timer_set_period(timer, 500);
	switch (step++) {
	case 0:
		hc_setup(timer);
		return;
	case 1: {
		if (library_scan_running()) {
			step--;
			return;
		}
		char root[512];
		snprintf(root, sizeof(root), "%s/Audiobooks", getenv("SONIX_SD_ROOT"));
		assert(audiobookdb_scan_start(root));
		char words[512];
		snprintf(words, sizeof(words), "%s", getenv("SONIX_UI_TEST_TRACK"));
		strcpy(strrchr(words, '.'), ".lrc");
		FILE *f = fopen(words, "w");
		assert(f);
		fputs("[00:00.00]Ticking away the moments\n[00:02.00]that make up a dull day\n[00:30.00]Fritter and waste the hours\n", f);
		fclose(f);
		const char *paths[2] = {getenv("SONIX_UI_TEST_NEXT"), getenv("SONIX_UI_TEST_TRACK")};
		player_set_statusbar_always(false);
		player_set_look(PLAYER_LOOK_EXTENDED);
		playlist_set_mode(PLAYBACK_MODE_NORMAL);
		device_state_play_list(paths, 2, 0);
		player_refresh_now_playing();
		player_sheet_open(false);
		lv_timer_set_period(timer, 2500);
		return;
	}
	case 2: { // held half way, two sleeves and the page between them
		lv_area_t a = looks_area(motion_art(player_screen));
		int y = (a.y1 + a.y2) / 2;
		input(340, y, true);
		for (int i = 1; i <= 8; i++) {
			usleep(12000);
			input(340 - 25 * i, y, true);
		}
		capture("page-row-held");
		input(140, y, false);
		lv_timer_set_period(timer, 2000);
		return;
	}
	case 3: {
		device_state_t state;
		device_state_get(&state);
		assert(!strcmp(state.current_file, getenv("SONIX_UI_TEST_TRACK")));
		assert(lv_obj_get_style_translate_x(motion_art(player_screen), 0) == 0);
		looks_player_extended();
		capture("page-track");
		assert(player_lyrics_available());
		player_lyrics_toggle();
		return;
	}
	case 4:
		assert(player_lyrics_shown());
		capture("page-words");
		player_set_look(PLAYER_LOOK_MINIMAL);
		lv_timer_set_period(timer, 2000);
		return;
	case 5:
		assert(player_lyrics_shown());
		capture("page-words-minimal");
		player_set_look(PLAYER_LOOK_EXTENDED);
		lv_timer_set_period(timer, 2000);
		return;
	case 6:
		capture("page-words-back");
		player_lyrics_toggle();
		return;
	case 7:
		assert(!player_lyrics_shown());
		looks_player_extended();
		capture("page-words-off");
		audiobooks_play_at(getenv("SONIX_UI_TEST_BOOK"), getenv("SONIX_UI_TEST_BOOK"), 17);
		waiting = 0;
		lv_timer_set_period(timer, 2500);
		return;
	case 8:
		if (!audiobook_is_playing() && waiting++ < 10) {
			step--;
			return;
		}
		player_sheet_open(false);
		assert(!find_visible_image(player_screen, &icon_shuffle) && !find_visible_image(player_screen, &icon_repeat_all));
		capture("page-book");
		player_set_look(PLAYER_LOOK_MINIMAL);
		lv_timer_set_period(timer, 1500);
		return;
	case 9:
		capture("page-book-minimal");
		player_set_look(PLAYER_LOOK_EXTENDED);
		{ // nobody answers there: the page of a station that is being connected
			radio_station_t station = {.uuid = "fixture", .name = "Fixture FM", .url = "http://127.0.0.1:9/live.mp3", .codec = "MP3", .bitrate = 192};
			assert(radio_play(&station));
		}
		lv_timer_set_period(timer, 2500);
		return;
	case 10:
		capture("page-station");
		assert(!find_visible_image(player_screen, &icon_shuffle) && !find_visible_image(player_screen, &icon_repeat_all));
		player_sheet_close(false);
		looks_nowplaying_settings();
		return;
	case 11: // the settings ask only what the look has a choice in
	case 12: {
		const bool minimal = player_look() == PLAYER_LOOK_MINIMAL;
		const char *const rows[] = {"musicsettings_np_hide_collapse", "musicsettings_np_hide_upnext", "musicsettings_blurred_backdrop"};
		for (int i = 0; i < 3; i++) {
			lv_obj_t *row = find_label(lv_screen_active(), tr(rows[i]));
			bool shown = row != NULL;
			for (; row; row = lv_obj_get_parent(row))
				shown = shown && !lv_obj_is_hidden(row);
			assert(shown == minimal);
		}
		capture(minimal ? "page-settings-minimal" : "page-settings-extended");
		player_set_look(PLAYER_LOOK_MINIMAL);
		looks_nowplaying_settings();
		return;
	}
	case 13:
		printf("UI_TEST_PASS looks player\n");
		exit(0);
	}
}

static void looks_states(lv_timer_t *timer) {
	if (!strcmp(getenv("SONIX_UI_TEST_LOOKS"), "player")) {
		looks_player_states(timer);
		return;
	}
	if (!strcmp(getenv("SONIX_UI_TEST_LOOKS"), "text")) {
		looks_text_states(timer);
		return;
	}
	static int step, waiting, variant;
	static char path[3][512];
	lv_timer_set_period(timer, 400);
	switch (step++) {
	case 0:
		hc_setup(timer);
		return;
	case 1: {
		if (library_scan_running()) {
			step--;
			return;
		}
		assert(gridpage_look() == GRID_LOOK_EXTENDED && player_look() == PLAYER_LOOK_MINIMAL);
		assert(player_chevron_hidden() && player_upnext_hidden());
		player_set_statusbar_always(false);
		main_menu_reset();
		switch_screen_no_history(main_menu_screen);
		return;
	}
	case 2: // the tiles, two looks in two themes
		looks_tiles(main_menu_screen, true, true);
		capture(variant ? "tiles-extended-light" : "tiles-extended-dark");
		home_go(1);
		return;
	case 3:
		capture(variant ? "tiles-extended-light-2" : "tiles-extended-dark-2");
		home_go(2);
		return;
	case 4:
		if (!variant)
			capture("tiles-extended-dark-3");
		home_go(0);
		gridpage_set_look(GRID_LOOK_MINIMAL);
		return;
	case 5:
		looks_tiles(main_menu_screen, false, false);
		capture(variant ? "tiles-minimal-light" : "tiles-minimal-dark");
		home_go(1);
		return;
	case 6:
		capture(variant ? "tiles-minimal-light-2" : "tiles-minimal-dark-2");
		switch_screen_no_history(music_screen);
		return;
	case 7:
		looks_tiles(music_screen, false, false);
		capture(variant ? "music-minimal-light" : "music-minimal-dark");
		gridpage_set_look(GRID_LOOK_EXTENDED);
		return;
	case 8:
		looks_tiles(music_screen, true, false);
		capture(variant ? "music-extended-light" : "music-extended-dark");
		switch_screen_no_history(streaming_screen);
		return;
	case 9:
		looks_tiles(streaming_screen, true, true);
		capture(variant ? "streaming-light" : "streaming-dark");
		airplay_set_enabled(true);
		gridpage_set_look(GRID_LOOK_MINIMAL);
		switch_screen_no_history(wireless_screen);
		return;
	case 10: {
		looks_tiles(wireless_screen, true, true); // its own look whatever the others wear
		lv_obj_t *air = lv_obj_get_parent(find_label(wireless_screen, tr("airplay")));
		assert(lv_obj_has_state(lv_obj_get_child(air, 0), LV_STATE_CHECKED) && !strcmp(lv_label_get_text(lv_obj_get_child(air, 2)), tr("on")));
		capture(variant ? "networks-light" : "networks-dark");
		airplay_set_enabled(false);
		wireless_poll(); // the page is told while it stands
		assert(!lv_obj_has_state(lv_obj_get_child(air, 0), LV_STATE_CHECKED) && !strcmp(lv_label_get_text(lv_obj_get_child(air, 2)), tr("state_off")));
		gridpage_set_look(GRID_LOOK_EXTENDED);
		switch_screen_no_history(main_menu_screen);
		return;
	}
	case 11: // the notification: a line, over the home page
		sx_toast_undo("Убрано: Flappy Bird", looks_undone, NULL);
		looks_toast("Убрано: Flappy Bird");
		capture(variant ? "toast-undo-light" : "toast-undo-dark");
		return;
	case 12: {
		toast_success("preset_saved");
		looks_toast(tr("preset_saved"));
		capture(variant ? "toast-ok-light" : "toast-ok-dark");
		sx_toast_dismiss();
		if (!variant) {
			variant = 1;
			theme_set_dark(false);
			step = 2;
		}
		return;
	}
	case 13: {
		theme_set_dark(true);
		variant = 0;
		char card[400];
		snprintf(card, sizeof(card), "%s", getenv("SONIX_UI_TEST_TRACK"));
		*strrchr(card, '/') = '\0';
		*strrchr(card, '/') = '\0';
		const char *paths[3];
		for (int i = 0; i < 3; i++) {
			snprintf(path[i], sizeof(path[i]), "%s/Swipe/%c.flac", card, 'A' + i);
			paths[i] = path[i];
		}
		playlist_set_mode(PLAYBACK_MODE_NORMAL);
		device_state_play_list(paths, 3, 1);
		player_refresh_now_playing();
		waiting = 0;
		return;
	}
	case 14:
		if (!player_cover_image() && waiting++ < 60) {
			step--;
			return;
		}
		player_sheet_open(false);
		return;
	case 15:
		assert(player_cover_image() && player_cover_image()->header.w == 480);
		capture(variant ? "player-minimal-light" : "player-minimal-dark");
		player_set_look(PLAYER_LOOK_EXTENDED);
		waiting = 0;
		return;
	case 16: {
		const int side = lv_display_get_vertical_resolution(lv_display_get_default()) >= 800 ? 424 : 344;
		if ((!player_cover_image() || (int)player_cover_image()->header.w != side) && waiting++ < 60) {
			step--;
			return;
		}
		looks_player_extended();
		assert(player_cover_image() && (int)player_cover_image()->header.w == side);
		return;
	}
	case 17:
		capture(variant ? "player-extended-light" : "player-extended-dark");
		toast_success("preset_saved");
		capture(variant ? "player-extended-toast-light" : "player-extended-toast-dark");
		sx_toast_dismiss();
		if (variant) {
			player_set_look(PLAYER_LOOK_MINIMAL);
			step = 20;
			return;
		}
		assert(!playlist_shuffle() && playlist_repeat() == PLAYBACK_REPEAT_OFF);
		looks_tap(lv_obj_get_parent(looks_image(player_screen, &icon_shuffle)));
		assert(playlist_shuffle());
		looks_tap(lv_obj_get_parent(looks_image(player_screen, &icon_repeat_all)));
		assert(playlist_repeat() == PLAYBACK_REPEAT_LIST);
		return;
	case 18:
		capture("player-extended-modes");
		looks_tap(lv_obj_get_parent(looks_image(player_screen, &icon_repeat_all)));
		assert(playlist_repeat() == PLAYBACK_REPEAT_TRACK);
		looks_tap(lv_obj_get_parent(looks_image(player_screen, &icon_repeat_one)));
		assert(playlist_repeat() == PLAYBACK_REPEAT_OFF);
		looks_tap(lv_obj_get_parent(looks_image(player_screen, &icon_shuffle)));
		assert(!playlist_shuffle());
		{ // held: the sheet with all of it in words, and the tap that follows is not one
			lv_area_t a = looks_area(lv_obj_get_parent(looks_image(player_screen, &icon_shuffle)));
			input((a.x1 + a.x2) / 2, (a.y1 + a.y2) / 2, true);
		}
		lv_timer_set_period(timer, 900);
		return;
	case 19: {
		lv_area_t a = looks_area(lv_obj_get_parent(looks_image(player_screen, &icon_shuffle)));
		input((a.x1 + a.x2) / 2, (a.y1 + a.y2) / 2, false);
		assert(sx_sheet_is_open() && !playlist_shuffle());
		sx_sheet_close();
		variant = 1;
		theme_set_dark(false);
		step = 16;
		return;
	}
	case 20:
		if ((!player_cover_image() || player_cover_image()->header.w != 480) && waiting++ < 60) {
			step--;
			return;
		}
		assert(player_cover_image() && player_cover_image()->header.w == 480);
		assert(!find_visible_image(player_screen, &icon_shuffle));
		return;
	case 21:
		capture("player-minimal-light");
		printf("UI_TEST_PASS looks\n");
		exit(0);
	}
}
