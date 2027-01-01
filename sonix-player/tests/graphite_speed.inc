#include "src/gui/shell/corners.h"
#include "src/gui/shell/theme.h"
// SONIX_UI_TEST_SPEED=1, with SONIX_PERF=3600: what a frame costs on every screen a
// day goes through, over a card of 600 tracks in 40 albums with pictures. Prints the
// names; the numbers are perfstat's (one "perf:" block a phase), and the "bench:"
// lines tell how long the call that opened a page took. tests/ui_speed.sh makes a
// table of them. Nothing here passes or fails: it is for laying two builds side by
// side (host ms x 14 is about what the player takes).
#define _GNU_SOURCE
#include "src/gui/nowplaying/coverflow.h"

#include <dlfcn.h>

// A sampling profiler may be loaded beside the program; it is told the phase.
static void speed_phase(const char *name) {
	void (*tell)(const char *) = (void (*)(const char *))dlsym(RTLD_DEFAULT, "prof_phase");
	if (tell)
		tell(name);
}

static void speed_call(void (*what)(void), const char *name) {
	double at = bench_now();
	what();
	fprintf(stderr, "bench: call %s %.2f ms\n", name, bench_now() - at);
}

// A finger from one place to another over `n` ticks, and up.
static void speed_drag(int t, int n, int x0, int y0, int x1, int y1) {
	if (t < n)
		input(x0 + (x1 - x0) * t / (n - 1), y0 + (y1 - y0) * t / (n - 1), true);
	else if (t == n)
		input(x1, y1, false);
}

static void speed_list_drag(int t) { // up twice, down once, slowly
	speed_drag(t % 50, 40, 240, t < 100 ? 600 : 200, 240, t < 100 ? 200 : 600);
}
static void speed_list_fling(int t) { speed_drag(t % 75, 6, 240, 600, 240, 330); }

static void open_music(void) { switch_screen(music_screen); }
static void open_all(void) { medialist_open(tr("music_all_tracks"), LIBRARY_LIST_TRACKS, LIBRARY_FILTER_NONE, NULL); }
static void open_albums(void) { medialist_open(tr("albums"), LIBRARY_LIST_ALBUMS, LIBRARY_FILTER_NONE, NULL); }
static void open_album(void) {
	char path[512];
	snprintf(path, sizeof(path), "%s/Speed/Album 07/03.flac", getenv("SONIX_SD_ROOT"));
	open_fixture_album(path, "Album 07");
}
static void open_settings(void) { switch_screen(settings_screen); }
static void open_player(void) { player_sheet_open(true); }
static void close_player(void) { player_sheet_close(true); }
static void open_queue(void) { switch_screen(queue_screen); }
static void open_search(void) { switch_screen(search_screen); }
static void go_home(void) { switch_screen(main_menu_screen); }

static void do_music(int t) { if (!t) speed_call(open_music, "music"); }
static void do_all(int t) { if (!t) speed_call(open_all, "all tracks"); }
static void do_albums(int t) { if (!t) speed_call(open_albums, "albums"); }
static void do_album(int t) { if (!t) speed_call(open_album, "album"); }
static void do_settings(int t) { if (!t) speed_call(open_settings, "settings"); }
static void do_player(int t) { if (!t) speed_call(open_player, "player"); }
static void do_player_close(int t) { if (!t) speed_call(close_player, "player close"); }
static void do_queue(int t) { if (!t) speed_call(open_queue, "queue"); }
static void do_search(int t) { if (!t) speed_call(open_search, "search"); }
static void do_coverflow(int t) { if (!t) speed_call(coverflow_open, "cover flow"); }
static void do_home(int t) { if (!t) speed_call(go_home, "home"); }
static void do_home_pages(int t) { speed_drag(t % 60, 14, t < 60 ? 400 : 80, 300, t < 60 ? 80 : 400, 300); }
// The desktops of somebody who uses them: fifteen tiles, music on, the mini player under
// them. SONIX_UI_TEST_SPEED=home is these alone.
static void do_home_filled(int t) {
	static const home_item_t MORE[] = {HOME_MUSIC_ALL, HOME_MUSIC_ALBUMS, HOME_MUSIC_ARTISTS, HOME_MUSIC_FAVOURITES, HOME_MUSIC_PLAYLISTS, HOME_MUSIC_GENRES, HOME_MUSIC_YEARS, HOME_FILES, HOME_EBOOKS, HOME_DAC, HOME_BT_DAC, HOME_RADIO, HOME_PODCASTS};
	if (t)
		return;
	for (size_t i = 0; i < sizeof(MORE) / sizeof(MORE[0]) && main_menu_count() < 15; i++)
		if (!main_menu_contains(MORE[i]))
			main_menu_move(MORE[i], main_menu_count());
	player_sheet_close(false);
	speed_call(go_home, "home");
	printf("speed: %d tiles\n", main_menu_count());
}
static void do_home_framed(int t) { // the dearest of the themes: a frame round every tile
	if (t)
		return;
	corners_set_enabled(true);
	theme_set_palette(4);
	theme_set_dark(true);
}
// Two swipes there and two back.
static void do_home_all_pages(int t) { speed_drag(t % 60, 12, t < 120 ? 400 : 80, 300, t < 120 ? 80 : 400, 300); }
static void do_letters(int t) { speed_drag(t, 80, 466, 180, 466, 640); }
static void do_edge_back(int t) { speed_drag(t, 24, 3, 400, 380, 400); }
static void do_cover_flow_swipe(int t) { speed_drag(t % 50, 12, 240, 600, 240, 300); }
static void do_cover_drag(int t) { speed_drag(t, 60, 420, 260, 250, 260); if (t == 60) input(250, 260, false); }
static void do_cover_swipe(int t) { speed_drag(t % 90, 9, 380, 260, 120, 260); }
static void do_shade(int t) { speed_drag(t, 30, 240, 1, 240, 620); }
static void do_shade_close(int t) { if (!t) speed_call(quickpanel_close, "shade close"); }
static void do_nothing(int t) { (void)t; }
static void do_play(int t) {
	if (t)
		return;
	static char paths[15][512];
	const char *list[15];
	for (int i = 0; i < 15; i++) {
		snprintf(paths[i], sizeof(paths[i]), "%s/Speed/Album %02d/%02d.flac", getenv("SONIX_SD_ROOT"), i, i + 1);
		list[i] = paths[i];
	}
	playlist_set_mode(PLAYBACK_MODE_NORMAL);
	device_state_play_list(list, 15, 4);
	player_refresh_now_playing();
}
static void open_menu(void) {
	static const sx_sheet_item_t ITEMS[] = {
		{.icon = &icon_ellipsis_vertical, .label = "Play next"},
		{.icon = &icon_ellipsis_vertical, .label = "Add to the queue"},
		{.icon = &icon_ellipsis_vertical, .label = "Add to a playlist"},
		{.icon = &icon_ellipsis_vertical, .label = "Go to the artist"},
		{.icon = &icon_ellipsis_vertical, .label = "Details"},
	};
	sx_sheet_menu("Album 07", "Artist number 3", ITEMS, 5);
}
static void do_sheet(int t) { // a menu, and put away
	if (t == 0)
		speed_call(open_menu, "menu");
	else if (t == 60)
		sx_sheet_close();
}
static void do_type(int t) {
	static const char *const TEXT = "track 1";
	lv_obj_t *field = find_field(lv_screen_active());
	if (field && t % 25 == 0 && t / 25 < (int)strlen(TEXT))
		lv_textarea_add_char(field, (uint32_t)TEXT[t / 25]);
}

static const struct {
	const char *name;
	int ticks;
	void (*tick)(int t);
} SPEED[] = {
	{"home, at rest", 120, do_nothing},
	{"home, pages turned", 120, do_home_pages},
	{"to Music", 40, do_music},
	{"Music, dragged", 150, speed_list_drag},
	{"to All tracks", 40, do_all},
	{"tracks, dragged", 150, speed_list_drag},
	{"tracks, thrown", 225, speed_list_fling},
	{"tracks, letters", 100, do_letters},
	{"back by the edge", 60, do_edge_back},
	{"to Albums", 40, do_albums},
	{"albums, dragged", 150, speed_list_drag},
	{"albums, thrown", 225, speed_list_fling},
	{"to an album", 60, do_album},
	{"album, dragged", 150, speed_list_drag},
	{"menu, up and down", 110, do_sheet},
	{"start of playing", 60, do_play},
	{"album, playing", 180, do_nothing},
	{"album, dragged, pl.", 150, speed_list_drag},
	{"player opens", 60, do_player},
	{"player, playing", 180, do_nothing},
	{"cover, dragged", 90, do_cover_drag},
	{"cover, swiped", 270, do_cover_swipe},
	{"player closes", 60, do_player_close},
	{"shade comes down", 60, do_shade},
	{"shade goes up", 40, do_shade_close},
	{"to the queue", 50, do_queue},
	{"queue, dragged", 150, speed_list_drag},
	{"to Settings", 40, do_settings},
	{"settings, dragged", 150, speed_list_drag},
	{"to the search", 60, do_search},
	{"search, typed", 200, do_type},
	{"cover flow opens", 70, do_coverflow},
	{"cover flow, swiped", 200, do_cover_flow_swipe},
	{"to home", 60, do_home},
	{"home, filled", 60, do_home_filled},
	{"home, with music", 240, do_home_all_pages},
	{"home, in frames", 60, do_home_framed},
	{"home, framed", 240, do_home_all_pages},
};

// Pictures on the glass that are scaled anew on every frame: ten times the price of
// one drawn as it is.
static void speed_scaled(lv_obj_t *obj, const char *where) {
	if (lv_obj_is_hidden(obj))
		return;
	lv_area_t a;
	lv_obj_get_coords(obj, &a);
	if (lv_obj_check_type(obj, &lv_image_class) && lv_image_get_src(obj) && (lv_image_get_scale_x(obj) != LV_SCALE_NONE || lv_image_get_scale_y(obj) != LV_SCALE_NONE) &&
		a.x2 >= 0 && a.x1 < 480 && a.y2 >= 0 && a.y1 < lv_display_get_vertical_resolution(NULL)) {
		const lv_image_dsc_t *src = lv_image_get_src(obj);
		printf("speed: %s: a picture %dx%d is scaled to %d/256 at %d,%d\n", where, src->header.w, src->header.h, (int)lv_image_get_scale_x(obj), (int)a.x1, (int)a.y1);
	}
	for (uint32_t i = 0; i < lv_obj_get_child_count(obj); i++)
		speed_scaled(lv_obj_get_child(obj, (int)i), where);
}

static void speed_states(lv_timer_t *timer) {
	static int phase = -2, t;
	if (phase == (int)(sizeof(SPEED) / sizeof(SPEED[0]))) {
		puts("UI_TEST_PASS speed");
		fflush(stdout);
		exit(0);
	}
	if (phase == -2) {
		hc_setup(timer);
		phase++;
		return;
	}
	if (phase == -1) {
		if (library_scan_running())
			return;
		if (!strcmp(getenv("SONIX_UI_TEST_SPEED"), "home")) {
			do_play(0);
			while (strcmp(SPEED[phase + 1].name, "home, filled"))
				phase++;
		}
		lv_timer_set_period(timer, 16);
		phase++;
		t = -60;
		return;
	}
	if (t < 0) { // the page settles outside of the count
		if (++t == 0) {
			bench_report("(settling)");
			speed_phase(SPEED[phase].name);
		}
		return;
	}
	if (t < SPEED[phase].ticks) {
		SPEED[phase].tick(t++);
		return;
	}
	speed_phase(NULL);
	if (getenv("SONIX_UI_TEST_SPEED_LOOK")) {
		capture(SPEED[phase].name);
		speed_scaled(lv_screen_active(), SPEED[phase].name);
		speed_scaled(lv_layer_top(), SPEED[phase].name);
		speed_scaled(lv_layer_sys(), SPEED[phase].name);
	}
	bench_report(SPEED[phase].name);
	t = -40;
	phase++; // past the last one the run ends with the next pass, its report written
}
