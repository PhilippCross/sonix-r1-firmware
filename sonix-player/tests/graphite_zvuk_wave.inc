// Zvuk's "My wave" against tools/zvuk_mock.py: the ways to it, the settings page
// with a finger on its pad, what "Apply" and leaving do, and a queue that grows.
// SONIX_UI_TEST_ZVUK_WAVE=look only takes the settings page's pictures (any
// language, any text size).

static void zw_click(lv_obj_t *obj) {
	assert(obj);
	while (obj && !lv_obj_is_clickable(obj)) {
		obj = lv_obj_get_parent(obj);
	}
	assert(obj);
	lv_obj_send_event(obj, LV_EVENT_CLICKED, NULL);
}

static void zw_mode(const char *mode) {
	FILE *file = fopen(getenv("SONIX_UI_TEST_MOCK_MODE"), "w");
	assert(file);
	fprintf(file, "%s\n", mode);
	assert(fclose(file) == 0);
}

// The pad: the only thing on the page this high that takes no part in scrolling.
static lv_obj_t *zw_pad(lv_obj_t *root) {
	if (lv_obj_is_clickable(root) && !lv_obj_is_scroll_chain_ver(root) && !lv_obj_is_scrollable(root) && lv_obj_get_height(root) > 200) {
		return root;
	}
	for (uint32_t i = 0; i < lv_obj_get_child_count(root); i++) {
		lv_obj_t *found = zw_pad(lv_obj_get_child(root, (int)i));
		if (found) {
			return found;
		}
	}
	return NULL;
}

static lv_obj_t *zw_slider(lv_obj_t *root) {
	if (lv_obj_check_type(root, &lv_slider_class)) {
		return root;
	}
	for (uint32_t i = 0; i < lv_obj_get_child_count(root); i++) {
		lv_obj_t *found = zw_slider(lv_obj_get_child(root, (int)i));
		if (found) {
			return found;
		}
	}
	return NULL;
}

// A finger down at one point of the pad, in hundredths of it, and up at another.
static void zw_drag(int x0, int y0, int x1, int y1, bool lift) {
	lv_area_t c;
	lv_obj_get_coords(zw_pad(zvukwave_screen), &c);
	int w = lv_area_get_width(&c) - 1, h = lv_area_get_height(&c) - 1;
	for (int i = 0; i <= 8; i++) {
		input(c.x1 + w * (x0 + (x1 - x0) * i / 8) / 100, c.y1 + h * (y0 + (y1 - y0) * i / 8) / 100, true);
	}
	if (lift) {
		input(c.x1 + w * x1 / 100, c.y1 + h * y1 / 100, false);
	}
}

// The mood's name over the pad: the pad's own words, and "Any" of the settings
// below, are the same words in some languages.
static bool zw_says(lv_obj_t *root, const lv_obj_t *but, const char *text) {
	if (root == but) {
		return false;
	}
	if (lv_obj_check_type(root, &lv_label_class) && !strcmp(lv_label_get_text(root), text)) {
		return true;
	}
	for (uint32_t i = 0; i < lv_obj_get_child_count(root); i++) {
		if (zw_says(lv_obj_get_child(root, (int)i), but, text)) {
			return true;
		}
	}
	return false;
}

static bool zw_mood(const char *key) {
	lv_obj_t *the_pad = zw_pad(zvukwave_screen);
	return zw_says(lv_obj_get_parent(the_pad), the_pad, tr(key));
}

static lv_obj_t *zw_column(void) { return lv_obj_get_parent(lv_obj_get_parent(zw_pad(zvukwave_screen))); }

static void zw_to_the_end(void) { lv_obj_scroll_by(zw_column(), 0, -lv_obj_get_scroll_bottom(zw_column()), LV_ANIM_OFF); }

// How much there is to scroll through on a page.
static int32_t zw_extent(lv_obj_t *root) {
	int32_t most = lv_obj_get_scroll_top(root) + lv_obj_get_scroll_bottom(root) + lv_obj_get_height(root);
	for (uint32_t i = 0; i < lv_obj_get_child_count(root); i++) {
		most = LV_MAX(most, zw_extent(lv_obj_get_child(root, (int)i)));
	}
	return most;
}

static bool zw_queue_has_repeats(void) {
	for (int i = 0; i < playlist_count(); i++) {
		char a[512], b[512];
		assert(playlist_path_at(i, a, sizeof(a)));
		for (int j = i + 1; j < playlist_count(); j++) {
			assert(playlist_path_at(j, b, sizeof(b)));
			if (!strcmp(a, b)) {
				return true;
			}
		}
	}
	return false;
}

static void zvuk_wave_states(void) {
	static int step, wait, grown;
	static bool look;
	static lv_obj_t *list_page;
	static int32_t extent;
	device_state_t state;
	device_state_get(&state);
	if (++wait > 40) {
		fprintf(stderr, "zvuk wave: step %d never came true (queue %d, at %d, status %d)\n", step, playlist_count(), playlist_current_index(), state.status);
		for (int i = 0; i < playlist_count(); i++) {
			char path[512];
			fprintf(stderr, "  %d %s\n", i, playlist_path_at(i, path, sizeof(path)) ? strrchr(path, 47) + 1 : "?");
		}
		abort();
	}
	int before = step;
	switch (step++) {
	case 0: {
		gui_init_rest();
		pointer = lv_indev_create();
		lv_indev_set_type(pointer, LV_INDEV_TYPE_POINTER);
		lv_indev_set_read_cb(pointer, read_pointer);
		theme_set_accent(THEME_ACCENT_GRAPHITE);
		theme_set_dynamic_tint(false);
		theme_set_dark(false);
		look = !strcmp(getenv("SONIX_UI_TEST_ZVUK_WAVE"), "look");
		assert(!zvuk_logged_in());
		zvukpage_wave_open(); // nobody's yet: the service's page, which says how to sign in
		assert(lv_screen_active() == zvuk_screen);
		switch_screen_no_history(main_menu_screen);
		char message[256];
		assert(zvuk_sign_in("a1b2c3d4e5f60718293a4b5c6d7e8f90", message, sizeof(message)) == CARDIMPORT_OK);
		assert(main_menu_available(HOME_ZVUK_WAVE));
		config_set("home", "tiles", "zvuk,zvuk_wave,files");
		main_menu_reload();
		assert(main_menu_at(1) == HOME_ZVUK_WAVE);
		break;
	}
	case 1:
		capture("home-zvuk-wave-light");
		if (look) {
			switch_screen(zvuk_screen);
			step = 4;
			break;
		}
		lv_obj_send_event(lv_obj_get_parent(find_label(main_menu_screen, tr("zvuk"))), LV_EVENT_LONG_PRESSED, NULL);
		break;
	case 2:
		assert(find_label(lv_layer_top(), tr("zvuk_wave")));
		capture("zvuk-hold-wave-light");
		sx_sheet_close();
		break;
	case 3:
		switch_screen(zvuk_screen);
		break;
	case 4:
		assert(find_label(zvuk_screen, tr("zvuk_wave_anything")));
		capture("zvuk-page-wave-light");
		zw_click(find_label(zvuk_screen, tr("zvuk_wave_settings")));
		break;
	case 5:
		assert(lv_screen_active() == zvukwave_screen && zw_mood("zvuk_wave_any_mood"));
		capture("wave-settings-top-light");
		zw_to_the_end();
		break;
	case 6:
		capture("wave-settings-bottom-light");
		lv_obj_scroll_to_y(zw_column(), 0, LV_ANIM_OFF);
		theme_set_dark(true);
		break;
	case 7: {
		// From the strip the swipe back starts in, to the right: the knob goes,
		// the page stays.
		lv_obj_t *column = zw_column();
		int y = lv_obj_get_scroll_y(column);
		zw_drag(3, 90, 60, 90, false);
		assert(lv_screen_active() == zvukwave_screen && !zw_mood("zvuk_wave_any_mood"));
		zw_drag(60, 90, 96, 4, true);
		assert(zw_mood("zvuk_wave_cheerful") && lv_obj_get_scroll_y(column) == y);
		assert(lv_screen_active() == zvukwave_screen);
		break;
	}
	case 8: {
		assert(lv_screen_active() == zvukwave_screen);
		capture("wave-settings-cheerful-dark");
		zw_drag(4, 4, 4, 4, true);
		zw_click(find_label(zvukwave_screen, tr("zvuk_wave_metal")));
		zw_click(find_label(zvukwave_screen, tr("zvuk_wave_rock")));
		zw_click(find_label(zvukwave_screen, tr("zvuk_wave_electronic")));
		zw_click(find_label(zvukwave_screen, tr("zvuk_wave_electronic")));
		zw_click(find_label(zvukwave_screen, tr("zvuk_wave_russian")));
		lv_obj_t *slider = zw_slider(zvukwave_screen);
		lv_slider_set_value(slider, 2, LV_ANIM_OFF);
		lv_obj_send_event(slider, LV_EVENT_VALUE_CHANGED, NULL);
		break;
	}
	case 9:
		capture("wave-settings-energetic-dark");
		zw_to_the_end();
		break;
	case 10:
		capture("wave-settings-chosen-dark");
		if (look) {
			for (int i = 0; i < ZVUKWAVE_GENRES; i++) { // the most there is to say in a line
				if (i != 7 && i != 9) {
					zw_click(find_label(zvukwave_screen, tr(zvukwave_genre_key(i))));
				}
			}
			zw_click(find_label(zvukwave_screen, tr("lyrics_apply")));
			assert(config_get_bool("zvuk", "wave_soundtrack", false));
			step = 14;
			break;
		}
		switch_screen_return_to(zvuk_screen); // left without "Apply"
		break;
	case 11:
		assert(config_get_int("zvuk", "wave_x", ZVUKWAVE_CENTRE) == ZVUKWAVE_CENTRE && !config_get_bool("zvuk", "wave_rock", false));
		assert(find_label(zvuk_screen, tr("zvuk_wave_anything")));
		zvukwavepage_open();
		assert(zw_mood("zvuk_wave_any_mood") && lv_obj_get_scroll_y(zw_column()) == 0); // from its top, the draft of before forgotten
		zw_click(find_label(zvukwave_screen, tr("zvuk_wave_rock")));
		zw_click(find_label(zvukwave_screen, tr("reset")));
		zw_click(find_label(zvukwave_screen, tr("lyrics_apply")));
		assert(!config_get_bool("zvuk", "wave_rock", false));
		assert(audio_get_status() != AUDIO_STATUS_PLAYING); // nothing starts by itself
		break;
	case 12:
		assert(lv_screen_active() == zvuk_screen);
		zvukwavepage_open();
		break;
	case 13:
		zw_drag(4, 4, 4, 4, true);
		zw_click(find_label(zvukwave_screen, tr("zvuk_wave_rock")));
		zw_click(find_label(zvukwave_screen, tr("zvuk_wave_russian")));
		zw_click(find_label(zvukwave_screen, tr("lyrics_apply")));
		assert(config_get_int("zvuk", "wave_x", ZVUKWAVE_CENTRE) == 0 && config_get_bool("zvuk", "wave_rock", false));
		break;
	case 14:
		assert(lv_screen_active() == zvuk_screen && find_label(zvuk_screen, tr("zvuk_wave_energetic")));
		capture("zvuk-page-wave-tuned-dark");
		if (look) {
			puts("UI_TEST_PASS zvuk wave: pictures only");
			fflush(stdout);
			exit(0);
		}
		player_play_file(getenv("SONIX_UI_TEST_TRACK"));
		break;
	case 15:
		zw_click(find_label(zvuk_screen, tr("zvuk_wave"))); // over other music: asked first
		break;
	case 16:
		assert(find_label(lv_layer_top(), tr("zvuk_wave_replace")));
		capture("wave-replace-dark");
		zw_click(find_label(lv_layer_top(), tr("medialist_play")));
		break;
	case 17:
		if (!zvukplay_is_wave() || state.status != AUDIO_STATUS_PLAYING) {
			step--;
			break;
		}
		assert(playlist_count() == 15 && playlist_current_index() == 0 && !zw_queue_has_repeats());
		break;
	case 18:
		player_sheet_close(false);
		list_page = lv_screen_active();
		break;
	case 19:
		assert(find_label(list_page, tr("zvuk_wave_tune")));
		extent = zw_extent(list_page);
		capture("wave-list-dark");
		zvukpage_wave_open(); // it plays: the player, not another wave
		assert(player_sheet_is_open() && playlist_count() == 15);
		player_sheet_close(false);
		device_state_play_queue_index(12); // two after it: more is asked for
		break;
	case 20:
		if (playlist_count() <= 15) {
			step--;
			break;
		}
		assert(playlist_count() == 27 && !zw_queue_has_repeats() && zvukplay_is_wave()); // three of the fifteen it had
		break;
	case 21:
		assert(lv_screen_active() == list_page);
		capture("wave-list-grown-dark");
		assert(zw_extent(list_page) > extent + 800); // twelve rows more
		zw_click(find_label(lv_screen_active(), tr("zvuk_wave_tune")));
		break;
	case 22:
		assert(lv_screen_active() == zvukwave_screen && zw_mood("zvuk_wave_energetic"));
		zw_click(find_label(zvukwave_screen, tr("zvuk_wave_foreign")));
		zw_click(find_label(zvukwave_screen, tr("lyrics_apply"))); // it plays: starts over
		assert(lv_screen_active() == list_page);
		break;
	case 23:
		if (playlist_count() != 15 || !zvukplay_is_wave() || state.status != AUDIO_STATUS_PLAYING) {
			step--;
			break;
		}
		zw_mode("wave-empty"); // the settings find nothing: said so, and the music goes on
		player_sheet_close(false);
		zvukwavepage_open();
		zw_click(find_label(zvukwave_screen, tr("lyrics_apply")));
		break;
	case 24:
		if (!find_label(lv_screen_active(), tr("zvuk_wave_empty"))) {
			step--;
			break;
		}
		capture("wave-list-empty-dark");
		assert(zvukplay_is_wave() && playlist_count() == 15);
		zw_mode("wave-narrow"); // the same twelve for ever
		zvukwavepage_open();
		zw_click(find_label(zvukwave_screen, tr("lyrics_apply")));
		break;
	case 25:
		if (playlist_count() != 12 || state.status != AUDIO_STATUS_PLAYING) {
			step--;
			break;
		}
		device_state_play_queue_index(11);
		break;
	case 26: // twice nothing new, then what was heard longest ago again
		if (playlist_count() <= 12) {
			step--;
			break;
		}
		grown = playlist_count();
		assert(grown > 12 && zw_queue_has_repeats() && zvukplay_is_wave());
		zw_mode("ok");
		player_play_file(getenv("SONIX_UI_TEST_TRACK")); // the card's music over it
		break;
	case 27:
		assert(!zvukplay_is_wave() && playlist_count() != grown);
		grown = playlist_count();
		break;
	case 28:
	case 29:
	case 30:
		assert(playlist_count() == grown && !zvukplay_is_wave()); // nobody adds to it
		break;
	case 31:
		puts("UI_TEST_PASS zvuk wave: tile, hold menu, pad against the swipe back, apply and leave, asked before replacing, queue grows, starts over, empty, narrow, other music");
		fflush(stdout);
		exit(0);
	}
	if (step != before) {
		wait = 0;
	}
}
