// SONIX_UI_TEST_FADE: the fade under the header (sx_fade.c). =pictures only takes
// pictures of real pages at several places of their scroll, for one build to be laid
// over another pixel by pixel.
static lv_obj_t *fade_part_of(lv_obj_t *screen, bool band) {
	for (uint32_t i = 0; i < lv_obj_get_child_count(screen); i++) {
		lv_obj_t *part = lv_obj_get_child(screen, (int32_t)i);
		if (lv_obj_is_floating(part) && !lv_obj_is_clickable(part) && lv_obj_get_user_flag(part, band ? 0 : 1))
			return part;
	}
	return NULL;
}

static int fade_faults;

// Said and counted, so one run names everything that is wrong.
static void fade_want(bool right, const char *what) {
	if (!right) {
		printf("fade: %s\n", what);
		fade_faults++;
	}
}

// A part not made yet is one that does not show.
static bool fade_stands(lv_obj_t *screen, lv_opa_t cover) {
	lv_obj_t *band = fade_part_of(screen, true), *cap = fade_part_of(screen, false);
	bool shows = band && !lv_obj_is_hidden(band);
	return cover ? shows && cap && lv_obj_get_style_bg_opa(cap, 0) == cover : !shows;
}

static lv_obj_t *fade_list_make(lv_obj_t *screen, int top) {
	lv_obj_t *list = lv_obj_create(screen);
	lv_obj_set_size(list, 480, 800 - top);
	lv_obj_set_pos(list, 0, top);
	lv_obj_set_scroll_dir(list, LV_DIR_VER);
	for (int i = 0; i < 30; i++) {
		lv_obj_t *row = lv_label_create(list);
		lv_label_set_text_fmt(row, "Row %d", i);
		lv_obj_set_y(row, i * 60);
	}
	return list;
}

static void fade_states(lv_timer_t *timer) {
	static int step, page, at;
	static lv_obj_t *screen, *first, *second;
	static gui_config_t cfg = {.screen_width = 480, .screen_height = 800, .padding = 16, .top_bar_height = 44};
	static const int PLACES[] = {0, 3, 10, 19, 20, 57, 240};
	bool pictures = strcmp(getenv("SONIX_UI_TEST_FADE"), "pictures") == 0;
	switch (step) {
	case 0:
		hc_setup(timer);
		step++;
		return;
	case 1:
		if (library_scan_running())
			return;
		lv_timer_set_period(timer, 400);
		step = pictures ? 2 : 10;
		return;
	case 2: { // the pictures
		lv_obj_t *const PAGES[] = {settings_screen, music_screen, musicsettings_screen};
		if (page == 6) {
			puts("UI_TEST_PASS fade pictures");
			fflush(stdout);
			exit(0);
		}
		theme_set_dark(page < 3);
		switch_screen_no_history(PAGES[page % 3]);
		step++;
		return;
	}
	case 3: {
		lv_obj_t *list = settings_scroller(lv_screen_active());
		assert(list);
		if (at) {
			char name[64];
			snprintf(name, sizeof(name), "fade-%d-%03d", page, PLACES[at - 1]);
			capture(name);
		}
		if (at == (int)(sizeof(PLACES) / sizeof(PLACES[0]))) {
			at = 0;
			page++;
			step = 2;
			return;
		}
		lv_obj_scroll_to_y(list, PLACES[at++], LV_ANIM_OFF);
		return;
	}
	case 10: // a page of its own, with a second list that waits its turn
		screen = lv_obj_create(NULL);
		settingsrow_title(screen, &cfg, "settings");
		first = fade_list_make(screen, 140);
		second = fade_list_make(screen, 200);
		lv_obj_set_hidden(second, true);
		switch_screen_no_history(screen);
		break;
	case 11: // the strength follows the scroll at once
		fade_want(fade_stands(screen, 0), "a list at its head has a band");
		lv_obj_scroll_to_y(first, 10, LV_ANIM_OFF);
		fade_want(fade_stands(screen, LV_OPA_COVER * 10 / 20), "half way in: another strength");
		lv_obj_scroll_to_y(first, 300, LV_ANIM_OFF);
		fade_want(fade_stands(screen, LV_OPA_COVER), "scrolled: not at full strength");
		break;
	case 12: // a bar over the list moves it, and says nothing
		lv_obj_update_layout(screen);
		at = lv_obj_get_y(fade_part_of(screen, true));
		lv_obj_set_y(first, 170);
		break;
	case 13:
		fade_want(lv_obj_get_y(fade_part_of(screen, true)) == at + 30, "the list moved and the band did not");
		lv_obj_set_hidden(first, true); // a message in its place
		break;
	case 14:
		fade_want(fade_stands(screen, 0), "the list is hidden and the band stands");
		lv_obj_set_hidden(first, false);
		break;
	case 15:
		fade_want(fade_stands(screen, LV_OPA_COVER), "the list is back and the band is not");
		lv_obj_scroll_to_y(second, 15, LV_ANIM_OFF);
		lv_obj_set_hidden(second, false); // the other list instead of it
		lv_obj_set_hidden(first, true);
		break;
	case 16:
		fade_want(fade_stands(screen, LV_OPA_COVER * 15 / 20), "another list came and has no band");
		lv_obj_scroll_to_y(second, 5, LV_ANIM_OFF);
		fade_want(fade_stands(screen, LV_OPA_COVER * 5 / 20), "the other list is not followed");
		lv_obj_set_hidden(first, false);
		lv_obj_delete(second); // the list goes while its page is up
		break;
	case 17:
		fade_want(fade_stands(screen, LV_OPA_COVER), "the list went and the one left has no band");
		lv_obj_delete(first);
		break;
	case 18:
		fade_want(fade_stands(screen, 0), "no list is left and the band stands");
		first = fade_list_make(screen, 140);
		switch_screen_no_history(settings_screen);
		break;
	case 19: // two pages, two strengths: neither takes the other's picture
		lv_obj_scroll_to_y(settings_scroller(settings_screen), 10, LV_ANIM_OFF);
		lv_obj_scroll_to_y(first, 100, LV_ANIM_OFF);
		switch_screen_no_history(screen);
		fade_want(fade_stands(screen, LV_OPA_COVER) && fade_stands(settings_screen, LV_OPA_COVER * 10 / 20), "two pages, one strength");
		fade_want(lv_obj_get_style_bg_image_src(fade_part_of(screen, true), 0) != lv_obj_get_style_bg_image_src(fade_part_of(settings_screen, true), 0), "two pages, one picture");
		break;
	case 20:
		switch_screen_no_history(settings_screen);
		break;
	case 21:
		lv_obj_delete(screen); // and a page that goes for good
		break;
	case 22:
		fflush(stdout);
		assert(fade_faults == 0);
		puts("UI_TEST_PASS fade: scroll, moved, hidden, changed, deleted, two pages");
		fflush(stdout);
		exit(0);
	}
	step++;
}
