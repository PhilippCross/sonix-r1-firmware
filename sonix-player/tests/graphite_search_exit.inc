// Every way out of the search, by every way in, and what the Music tile opens
// once the search is left. Real pointer dispatch; each check is printed, so one
// run names every door that is stuck.
static int exit_failed;

static const char *exit_page(void) {
	lv_obj_t *now = lv_screen_active();
	return now == main_menu_screen ? "home" : now == music_screen ? "music" : now == search_screen ? "search on the card" : now == medialist_tracks_screen ? "an album" : "another page";
}

static void exit_expect(const char *what, bool ok) {
	printf("SEARCH_EXIT %-5s %-66s now on %s\n", ok ? "ok" : "STUCK", what, exit_page());
	fflush(stdout);
	exit_failed += !ok;
}

static void exit_drag(int x, int y, int dx) {
	input(x, y, true);
	for (int i = 1; i <= 6; i++) {
		input(x + dx * i / 6, y, true);
	}
}

static void exit_pull(int x, int y, int dx) {
	exit_drag(x, y, dx);
	input(x + dx, y, false);
}

// The strip at the left edge follows the finger on a timer of its own, so the
// drag is held for a step and let go in the next.
#define EXIT_EDGE_X 30
#define EXIT_EDGE_DX 200
static void exit_edge_hold(void) { exit_drag(EXIT_EDGE_X, 300, EXIT_EDGE_DX); }
static void exit_edge_go(void) { input(EXIT_EDGE_X + EXIT_EDGE_DX, 300, false); }

static bool exit_arrow(void) {
	lv_obj_t *arrow = find_visible_image(lv_layer_top(), &icon_chevron_left);
	return arrow != NULL;
}

static void exit_scope(const char *key) {
	lv_obj_t *label = find_label(lv_layer_top(), tr(key));
	assert(sx_sheet_is_open() && visible(label));
	qe_click(label);
}

static void exit_home(void) {
	if (lv_screen_active() != main_menu_screen) {
		switch_screen(main_menu_screen);
	}
}

static void exit_music_tile(void) {
	grid_entry_t entry;
	assert(main_menu_get_entry(HOME_MUSIC, &entry) && entry.action);
	entry.action();
}

static int exit_row_y(lv_obj_t *page, const char *title) {
	lv_obj_t *label = ux_result(page, title);
	assert(label);
	lv_area_t a;
	lv_obj_get_coords(label, &a);
	return (a.y1 + a.y2) / 2;
}

static void search_exit_states(lv_timer_t *timer) {
	static int step;
	static lv_obj_t *all; // the search over everything, whose screen has no name outside
	static unsigned revision;
	int low = lv_display_get_vertical_resolution(lv_display_get_default()) - 150;
	switch (step++) {
	case 0:
		gui_init_rest();
		for (pointer = lv_indev_get_next(NULL); pointer; pointer = lv_indev_get_next(pointer))
			if (lv_indev_get_type(pointer) == LV_INDEV_TYPE_POINTER)
				break;
		assert(pointer);
		lv_indev_set_read_cb(pointer, read_pointer);
		lv_timer_set_period(timer, 500);
		assert(library_scan_start(getenv("SONIX_SD_ROOT")));
		break;
	case 1:
		if (library_scan_running()) {
			step--;
			break;
		}
		exit_home();
		break;

	// The reported road: pulled out from behind the tiles, the card chosen.
	case 2:
		exit_pull(150, 300, 200);
		break;
	case 3:
		all = lv_screen_active();
		assert(all != main_menu_screen && all != search_screen);
		exit_expect("everywhere: pulled out, no arrow", !exit_arrow());
		qe_click(settingsrow_page_title(all));
		break;
	case 4:
		exit_scope("home_search_card");
		break;
	case 5:
		exit_expect("on the card: chosen from the sheet, no arrow", lv_screen_active() == search_screen && !exit_arrow());
		capture("search-exit-card");
		exit_pull(330, 300, -200);
		break;
	case 6:
		exit_expect("on the card: the pull to the left gives the tiles back", lv_screen_active() == main_menu_screen);
		exit_home();
		break;
	case 7:
		exit_music_tile();
		break;
	case 8:
		exit_expect("the Music tile opens Music", lv_screen_active() == music_screen);
		exit_home();
		break;

	// The swipe back from the edge, on either ground.
	case 9:
		exit_pull(150, 300, 200);
		break;
	case 10:
		exit_expect("the last ground comes back: on the card", lv_screen_active() == search_screen);
		exit_edge_hold();
		break;
	case 11:
		if (lv_screen_active() == search_screen)
			capture("search-exit-edge-held");
		exit_edge_go();
		break;
	case 12:
		exit_expect("on the card: the swipe from the left edge", lv_screen_active() == main_menu_screen);
		exit_home();
		break;
	case 13:
		main_menu_open_search();
		break;
	case 14:
		qe_click(settingsrow_page_title(lv_screen_active()));
		break;
	case 15:
		exit_scope("search_everywhere");
		break;
	case 16:
		exit_expect("back to everywhere from the sheet, no arrow", lv_screen_active() == all && !exit_arrow());
		exit_edge_hold();
		break;
	case 17:
		exit_edge_go();
		break;
	case 18:
		exit_expect("everywhere: the swipe from the left edge", lv_screen_active() == main_menu_screen);
		exit_home();
		break;
	case 19:
		exit_pull(150, 300, 200);
		break;
	case 20:
		assert(lv_screen_active() == all);
		exit_pull(330, 300, -200);
		break;
	case 21:
		exit_expect("everywhere: the pull to the left", lv_screen_active() == main_menu_screen);
		exit_home();
		break;

	// With results the keyboard is away: a row keeps its own swipe, and the
	// ground the keys stood on answers like the rest of the page.
	case 22:
		main_menu_open_search();
		break;
	case 23:
		ux_search_submit(all, "Time");
		break;
	case 24:
		if (!ux_result(all, "Time")) {
			step--;
			break;
		}
		// Here a result is swiped to the right only: to the left it is the page's.
		revision = playlist_revision();
		exit_pull(100, exit_row_y(all, "Time"), 200);
		break;
	case 25:
		exit_expect("everywhere: a result swiped to the right is put next", lv_screen_active() == all && playlist_revision() != revision);
		if (lv_screen_active() != all)
			main_menu_open_search();
		break;
	case 26:
		exit_pull(360, low, -200);
		break;
	case 27:
		exit_expect("everywhere: the pull where the keyboard stood", lv_screen_active() == main_menu_screen);
		exit_home();
		break;
	case 28:
		main_menu_open_search();
		break;
	case 29:
		qe_click(settingsrow_page_title(all));
		break;
	case 30:
		exit_scope("home_search_card");
		break;
	case 31:
		assert(lv_screen_active() == search_screen);
		if (sx_toast_showing()) { // the note of the row put next lies on the Search key
			step--;
			break;
		}
		ux_search_submit(search_screen, "Time");
		break;
	case 32:
		assert(ux_result(search_screen, "Time"));
		capture("search-exit-card-results");
		exit_pull(360, exit_row_y(search_screen, "Time"), -200);
		break;
	case 33:
		exit_expect("on the card: a result swiped to the left stays on the page", lv_screen_active() == search_screen);
		if (lv_screen_active() != search_screen)
			main_menu_open_search();
		break;
	case 34:
		exit_pull(360, low, -200);
		break;
	case 35:
		exit_expect("on the card: the pull where the keyboard stood", lv_screen_active() == main_menu_screen);
		exit_home();
		break;

	// What stands over the page keeps its own pulls.
	case 36:
		player_play_file(getenv("SONIX_UI_TEST_TRACK"));
		main_menu_open_search();
		break;
	case 37:
		assert(lv_screen_active() == search_screen);
		player_sheet_open(false);
		break;
	case 38:
		exit_pull(330, 300, -200);
		break;
	case 39:
		player_sheet_close(false);
		exit_expect("a cover swiped on the player over the search", lv_screen_active() == search_screen);
		exit_home();
		break;

	// Stepped onto from Music it is a page like any other: an arrow, and one
	// step back at a time by either swipe.
	case 40:
		screen_history_reset();
		switch_screen(music_screen);
		break;
	case 41:
		search_open();
		break;
	case 42:
		exit_expect("from Music: the arrow is there", lv_screen_active() == search_screen && exit_arrow());
		exit_edge_hold();
		break;
	case 43:
		exit_edge_go();
		break;
	case 44:
		exit_expect("from Music: the swipe from the edge is one step back", lv_screen_active() == music_screen);
		if (lv_screen_active() != music_screen)
			switch_screen(music_screen);
		break;
	case 45:
		search_open();
		break;
	case 46:
		revision = playlist_revision();
		exit_pull(100, exit_row_y(search_screen, "Time"), 200);
		break;
	case 47:
		exit_expect("from Music: a result swiped to the right stays on the page", lv_screen_active() == search_screen);
		exit_expect("from Music: ... and is put next", playlist_revision() != revision);
		if (lv_screen_active() != search_screen)
			search_open();
		break;
	case 48:
		exit_pull(100, 300, 200);
		break;
	case 49:
		if (lv_screen_active() == search_screen) // a row stood there
			exit_pull(100, low, 200);
		break;
	case 50:
		exit_expect("from Music: the pull to the right", lv_screen_active() == music_screen);
		exit_home();
		break;
	case 51:
		exit_music_tile();
		break;
	case 52:
		exit_expect("the Music tile after a search asked for in Music", lv_screen_active() == music_screen);
		exit_home();
		break;

	// A page opened from the results is still Music's place to come back to, and
	// the step back from it there is Music, not a search left long ago.
	case 53:
		main_menu_open_search();
		break;
	case 54:
		assert(lv_screen_active() == search_screen);
		medialist_open_artist("Pink Floyd");
		break;
	case 55:
		exit_expect("a page opened from the results", lv_screen_active() != search_screen && lv_screen_active() != main_menu_screen);
		all = lv_screen_active();
		back_btn_cb(NULL);
		break;
	case 56:
		exit_expect("... goes back to the results, no arrow", lv_screen_active() == search_screen && !exit_arrow());
		medialist_open_artist("Pink Floyd");
		break;
	case 57:
		switch_screen(main_menu_screen);
		break;
	case 58:
		exit_music_tile();
		break;
	case 59:
		exit_expect("the Music tile comes back to that page", lv_screen_active() == all);
		back_btn_cb(NULL);
		break;
	case 60:
		exit_expect("... and the step back from it is Music", lv_screen_active() == music_screen);
		back_btn_cb(NULL);
		break;
	case 61:
		exit_expect("... and then the tiles", lv_screen_active() == main_menu_screen);
		exit_home();
		break;

	// Home from the search without a step back: Music is still Music.
	case 62:
		switch_screen(music_screen);
		break;
	case 63:
		search_open();
		break;
	case 64:
		assert(lv_screen_active() == search_screen);
		switch_screen(main_menu_screen);
		break;
	case 65:
		exit_music_tile();
		break;
	case 66:
		exit_expect("Home out of a search asked for in Music, then the Music tile", lv_screen_active() == music_screen);
		exit_home();
		break;

	// The mini player under the results walks the queue and nothing else.
	case 67:
		main_menu_open_search();
		break;
	case 68: {
		lv_obj_t *mini = sx_mini_obj();
		assert(lv_screen_active() == search_screen && mini && lv_obj_is_visible(mini));
		lv_area_t a;
		lv_obj_get_coords(mini, &a);
		exit_pull(330, (a.y1 + a.y2) / 2, -200);
		break;
	}
	case 69:
		exit_expect("the mini player swiped over the results", lv_screen_active() == search_screen);
		if (lv_screen_active() != search_screen)
			main_menu_open_search();
		break;

	// All the results on the card are a step forward; back from them the page
	// beside the tiles is still that, and so is the ground chosen on it.
	case 70:
		qe_click(settingsrow_page_title(search_screen));
		break;
	case 71:
		exit_scope("search_everywhere");
		break;
	case 72:
		all = lv_screen_active();
		assert(all != search_screen);
		search_open_query("Time");
		break;
	case 73:
		exit_expect("all the results on the card: an arrow", lv_screen_active() == search_screen && exit_arrow());
		back_btn_cb(NULL);
		break;
	case 74:
		exit_expect("... back to everywhere, no arrow", lv_screen_active() == all && !exit_arrow());
		qe_click(settingsrow_page_title(all));
		break;
	case 75:
		exit_scope("home_search_card");
		break;
	case 76:
		exit_expect("... and the card chosen there: no arrow", lv_screen_active() == search_screen && !exit_arrow());
		exit_pull(360, low, -200);
		break;
	case 77:
		exit_expect("... the pull to the left gives the tiles back", lv_screen_active() == main_menu_screen);
		exit_home();
		break;

	// A service's search is stepped onto, whatever the search before it was.
	case 78: {
		char message[256];
		assert(zvuk_sign_in("a1b2c3d4e5f60718293a4b5c6d7e8f90", message, sizeof(message)) == CARDIMPORT_OK);
		switch_screen(zvuk_screen);
		break;
	}
	case 79:
		if (!find_visible_image(zvuk_screen, &icon_search)) {
			step--;
			break;
		}
		qe_click(find_visible_image(zvuk_screen, &icon_search));
		break;
	case 80:
		exit_expect("a service's own search: an arrow", lv_screen_active() != zvuk_screen && find_field(lv_screen_active()) && exit_arrow());
		qe_click(settingsrow_page_title(lv_screen_active()));
		break;
	case 81:
		exit_scope("home_search_card");
		break;
	case 82:
		exit_expect("... the card chosen there: an arrow", lv_screen_active() == search_screen && exit_arrow());
		back_btn_cb(NULL);
		break;
	case 83:
		exit_expect("... and the arrow goes back to the service", lv_screen_active() == zvuk_screen);
		if (exit_failed) {
			printf("UI_TEST_FAIL search: %d doors stuck\n", exit_failed);
			fflush(stdout);
			exit(1);
		}
		puts("UI_TEST_PASS search left by every way in, and the Music tile after it");
		fflush(stdout);
		exit(0);
	}
}
