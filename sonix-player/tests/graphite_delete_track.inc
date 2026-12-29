// "Delete track", the last item of the player's menu: the question before it, the
// file, the queue, the library and the list under the player after it.
// SONIX_UI_TEST_DELETE_TRACK=1

static char dt_path[3][512]; // Doomed 1..3, copies of the track

static bool dt_there(int i) { return access(dt_path[i], F_OK) == 0; }

static int dt_in_queue(int i) {
	int found = 0;
	char path[512];
	for (int k = 0; k < playlist_count(); k++)
		found += playlist_path_at(k, path, sizeof(path)) && !strcmp(path, dt_path[i]);
	return found;
}

static bool dt_in_library(int i) {
	library_index_t *ix = library_index_open(LIBRARY_LIST_TRACKS, LIBRARY_FILTER_NONE, NULL, LIBRARY_ORDER_DEFAULT, false);
	bool in = ix && library_index_find_path(ix, dt_path[i]) >= 0;
	library_index_close(ix);
	return in;
}

static lv_obj_t *dt_label(lv_obj_t *root, const char *text) { // on what is shown
	if (lv_obj_is_hidden(root))
		return NULL;
	if (lv_obj_check_type(root, &lv_label_class) && !strcmp(lv_label_get_text(root), text))
		return root;
	for (uint32_t i = 0; i < lv_obj_get_child_count(root); i++) {
		lv_obj_t *found = dt_label(lv_obj_get_child(root, (int)i), text);
		if (found)
			return found;
	}
	return NULL;
}

static void dt_press(const char *text) { // on the sheet in front
	lv_obj_t *label = dt_label(lv_layer_top(), text);
	assert(label);
	lv_obj_send_event(settings_row_of(label), LV_EVENT_CLICKED, NULL);
}

static void dt_menu(void) { // the menu, its last item pressed
	trackmenu_open(NULL);
	lv_obj_update_layout(lv_layer_top());
	lv_obj_t *item = dt_label(lv_layer_top(), tr("trackmenu_delete"));
	lv_obj_t *settings = dt_label(lv_layer_top(), tr("settings"));
	assert(item && settings);
	lv_area_t is, above;
	lv_obj_get_coords(item, &is);
	lv_obj_get_coords(settings, &above);
	assert(is.y1 > above.y2);
	lv_obj_t *row = settings_row_of(item);
	assert(lv_obj_get_index(row) == (int32_t)lv_obj_get_child_count(lv_obj_get_parent(row)) - 1);
}

static void dt_playing(const char *path, audio_status_t status) {
	device_state_t state;
	device_state_get(&state);
	assert(!strcmp(state.current_file, path));
	assert(state.status == status);
}

static void delete_track_states(lv_timer_t *timer) {
	static int step, waiting, songs;
	static char next[512];
	device_state_t state;
	switch (step) {
	case 0: {
		const char *track = getenv("SONIX_UI_TEST_TRACK");
		for (int i = 0; i < 3; i++) {
			char line[1800];
			// A folder of their own: the page shows the whole of it without scrolling.
			snprintf(dt_path[i], sizeof(dt_path[i]), "%s/Doomed/Doomed %d.flac", getenv("SONIX_SD_ROOT"), i + 1);
			snprintf(line, sizeof(line), "mkdir -p '%s/Doomed' && cp '%s' '%s'", getenv("SONIX_SD_ROOT"), track, dt_path[i]);
			assert(system(line) == 0);
		}
		hc_setup(timer);
		break;
	}
	case 1: { // a list of the library, playing
		if (library_scan_running())
			return;
		playlist_set_mode(PLAYBACK_MODE_NORMAL);
		library_index_t *ix = library_index_open(LIBRARY_LIST_TRACKS, LIBRARY_FILTER_NONE, NULL, LIBRARY_ORDER_DEFAULT, false);
		songs = library_index_count(ix);
		int at = library_index_find_path(ix, dt_path[0]);
		assert(songs >= 5 && at >= 0);
		text_list("music_all_tracks", LIBRARY_LIST_TRACKS);
		assert(device_state_play_index(ix, at));
		player_refresh_now_playing();
		player_sheet_open(false);
		break;
	}
	case 2:
		device_state_get(&state);
		if (state.status != AUDIO_STATUS_PLAYING || state.progress_current_secs <= 0) {
			assert(waiting++ < 40);
			return;
		}
		dt_menu();
		break;
	case 3:
		lv_obj_scroll_to_view_recursive(dt_label(lv_layer_top(), tr("trackmenu_delete")), LV_ANIM_OFF);
		capture("delete-menu");
		dt_press(tr("trackmenu_delete"));
		break;
	case 4: // asked first; "Cancel" leaves everything as it was
		assert(dt_label(lv_layer_top(), tr("trackmenu_delete_question")));
		capture("delete-question");
		dt_press(tr("cancel"));
		break;
	case 5:
		assert(dt_there(0));
		dt_playing(dt_path[0], AUDIO_STATUS_PLAYING);
		assert(device_state_peek(1, next, sizeof(next)));
		dt_menu();
		dt_press(tr("trackmenu_delete"));
		break;
	case 6:
		dt_press(tr("delete"));
		break;
	case 7:
		assert(!dt_there(0) && !dt_in_library(0) && !dt_in_queue(0));
		assert(playlist_count() == songs - 1 && playlist_is_library_backed());
		dt_playing(next, AUDIO_STATUS_PLAYING);
		assert(player_sheet_is_open());
		capture("delete-done");
		// Tracks put together by hand, one of them twice, over the folder they are
		// in, and paused.
		player_sheet_close(false);
		{
			char folder[512];
			snprintf(folder, sizeof(folder), "%s", dt_path[1]);
			browser_open_dir_public(dirname(folder));
		}
		switch_screen_no_history(browser_screen);
		break;
	case 8:
		if (!dt_label(browser_screen, "Doomed 2.flac")) {
			assert(waiting++ < 80);
			return;
		}
		{
			const char *paths[] = {dt_path[1], dt_path[2], dt_path[1]};
			device_state_play_list_ordered(paths, 3, 0);
			player_refresh_now_playing();
			player_sheet_open(false);
		}
		break;
	case 9:
		device_state_get(&state);
		if (state.status != AUDIO_STATUS_PLAYING || state.progress_current_secs <= 0) {
			assert(waiting++ < 120);
			return;
		}
		device_state_toggle_play_pause();
		dt_menu();
		dt_press(tr("trackmenu_delete"));
		break;
	case 10:
		dt_press(tr("delete"));
		break;
	case 11: // the next one stands where it begins, and waits
		assert(!dt_there(1) && !dt_in_library(1) && !dt_in_queue(1));
		assert(playlist_count() == 1);
		dt_playing(dt_path[2], AUDIO_STATUS_PAUSED);
		player_sheet_close(false);
		break;
	case 12:
		if (dt_label(browser_screen, "Doomed 2.flac")) {
			assert(waiting++ < 160);
			return;
		}
		player_sheet_open(false);
		dt_menu();
		dt_press(tr("trackmenu_delete"));
		break;
	case 13:
		dt_press(tr("delete"));
		break;
	case 14: // the last of the queue: nothing is loaded, and there is no player
		assert(!dt_there(2) && !dt_in_library(2));
		device_state_get(&state);
		assert(!state.current_file[0] && state.status == AUDIO_STATUS_STOPPED && playlist_count() == 0);
		lv_timer_set_period(timer, 700);
		break;
	case 15:
		assert(!player_sheet_is_open());
		capture("delete-nothing-left");
		lv_timer_set_period(timer, 250);
		// What is not a file of the card's has no such item.
		device_state_play_file(getenv("SONIX_UI_TEST_STREAM_TRACK"));
		player_refresh_now_playing();
		player_sheet_open(false);
		trackmenu_open(NULL);
		assert(dt_label(lv_layer_top(), tr("settings")) && !dt_label(lv_layer_top(), tr("trackmenu_delete")));
		break;
	case 16:
		printf("UI_TEST_PASS delete-track\n");
		fflush(stdout);
		exit(0);
	}
	step++;
}
