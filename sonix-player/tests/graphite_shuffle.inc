// Shuffle and repeat where they are heard and seen: the walk through records at
// random, "previous" out of a list of records, the round after this one named
// at its last track, and the key that steps through the orders.
static const char *shuffle_playing(void) {
	static device_state_t state;
	device_state_get(&state);
	return state.current_file;
}

static bool shuffle_label_shown(lv_obj_t *root, const char *text) {
	if (lv_obj_check_type(root, &lv_label_class) && !strcmp(lv_label_get_text(root), text) && visible(root))
		return true;
	for (uint32_t i = 0; i < lv_obj_get_child_count(root); i++)
		if (shuffle_label_shown(lv_obj_get_child(root, (int)i), text))
			return true;
	return false;
}

static const char *shuffle_title(const char *path) {
	return strstr(path, "/A.flac") ? "Swipe A" : strstr(path, "/B.flac") ? "Swipe B" : strstr(path, "/C.flac") ? "Swipe C" : "?";
}

static void shuffle_hold(const lv_image_dsc_t *glyph) {
	lv_obj_t *button = find_image(lv_screen_active(), glyph);
	assert(button && visible(button));
	lv_area_t box;
	lv_obj_get_coords(button, &box);
	input((box.x1 + box.x2) / 2, (box.y1 + box.y2) / 2, true);
}

// The queue the second start has to bring back (SONIX_UI_TEST_SHUFFLE=restarted
// in run_graphite_ui.sh): a record some way into a deal, with a track put next by
// hand and shuffle switched off and on again since the last track started, which
// is the change nothing but the way out writes down. The order goes into a file
// beside the pictures, for the next process to compare with.
static void shuffle_order_file(char *out, size_t size) { snprintf(out, size, "%s/shuffle-order.txt", getenv("SONIX_UI_TEST_DIR")); }

static void shuffle_leave_queue(void) {
	char path[512];
	playlist_set_mode(PLAYBACK_MODE_SHUFFLE_REPEAT);
	library_index_t *record = library_index_open(LIBRARY_LIST_TRACKS, LIBRARY_FILTER_ALBUM, "Artwork audit", LIBRARY_ORDER_DEFAULT, false);
	assert(library_index_count(record) == 12 && device_state_play_index(record, 4));
	playlist_set_album("");
	for (int i = 0; i < 5; i++)
		assert(device_state_next(path, sizeof(path)));
	const char *asked = getenv("SONIX_UI_TEST_TRACK");
	assert(playlist_queue_paths(&asked, 1, PLAYLIST_QUEUE_NEXT) == 1);
	playlist_set_shuffle(false);
	playlist_set_shuffle(true);
	assert(playlist_current_index() == 5 && playlist_count() == 13 && playlist_is_queued_next(6));

	char name[600];
	shuffle_order_file(name, sizeof(name));
	FILE *file = fopen(name, "w");
	assert(file);
	for (int i = 0; i < playlist_count(); i++) {
		assert(playlist_path_at(i, path, sizeof(path)));
		fprintf(file, "%s\n", path);
	}
	fclose(file);
	assert(playlist_current_path(path, sizeof(path)) && !strcmp(path, shuffle_playing()));
	device_state_remember_flush();
	assert(library_checkpoint_flush());
}

static void shuffle_restarted_states(lv_timer_t *timer) {
	static int waited;
	if (!waited++)
		lv_timer_set_period(timer, 250);
	if (!playlist_count()) {
		assert(waited < 60);
		return;
	}
	char name[600], line[600], path[512];
	shuffle_order_file(name, sizeof(name));
	FILE *file = fopen(name, "r");
	assert(file);
	int count = 0;
	for (; fgets(line, sizeof(line), file); count++) {
		line[strcspn(line, "\n")] = '\0';
		assert(playlist_path_at(count, path, sizeof(path)) && !strcmp(path, line));
	}
	fclose(file);
	assert(count == 13 && playlist_count() == count && playlist_is_library_backed());
	assert(playlist_get_mode() == PLAYBACK_MODE_SHUFFLE_REPEAT && playlist_current_index() == 5 && playlist_is_queued_next(6));
	assert(playlist_current_path(path, sizeof(path)) && !strcmp(path, shuffle_playing()));
	assert(playlist_path_at(6, path, sizeof(path)) && !strcmp(path, getenv("SONIX_UI_TEST_TRACK")));

	// And a walk through records at random, left for the start after this one.
	playlist_begin_list(false);
	assert(device_state_play_random_album(LIBRARY_FILTER_ARTIST, "Swipe test"));
	device_state_remember_flush();
	assert(library_checkpoint_flush());
	puts("UI_TEST_PASS the shuffled queue, its place and the track put next came back after a restart");
	fflush(stdout);
	exit(0);
}

static void shuffle_walk_states(lv_timer_t *timer) {
	static int waited;
	if (!waited++)
		lv_timer_set_period(timer, 250);
	if (!playlist_count()) {
		assert(waited < 60);
		return;
	}
	// Still one of the three records of that artist after another, none twice
	// running, and with the option that plays records by name off.
	char before[512], path[512];
	assert(!device_state_album_chaining() && playlist_count() == 1);
	for (int i = 0; i < 6; i++) {
		snprintf(before, sizeof(before), "%s", shuffle_playing());
		assert(strstr(before, "/Swipe/") && !device_state_peek_auto(path, sizeof(path)));
		assert(device_state_advance_auto(path, sizeof(path)) && strcmp(before, shuffle_playing()));
	}
	puts("UI_TEST_PASS records at random went on after a restart");
	fflush(stdout);
	exit(0);
}

static void shuffle_states(lv_timer_t *timer) {
	if (!strcmp(getenv("SONIX_UI_TEST_SHUFFLE"), "restarted")) {
		shuffle_restarted_states(timer);
		return;
	}
	if (!strcmp(getenv("SONIX_UI_TEST_SHUFFLE"), "walk")) {
		shuffle_walk_states(timer);
		return;
	}
	static int step;
	static uint32_t since;
	static char before[512], path[512];
	switch (step++) {
	case 0:
		replaygain_set_mode(REPLAYGAIN_TRACK_WHEN_SHUFFLED); // its pills and its note on the settings page
		gui_init_rest();
		lv_timer_set_period(timer, 250);
		pointer = lv_indev_create();
		lv_indev_set_type(pointer, LV_INDEV_TYPE_POINTER);
		lv_indev_set_read_cb(pointer, read_pointer);
		assert(library_scan_start(getenv("SONIX_SD_ROOT")));
		break;
	case 1:
		if (library_scan_running()) {
			step--;
			break;
		}
		device_state_set_album_chaining(false);
		device_state_set_folder_chaining(false);
		playlist_set_mode(PLAYBACK_MODE_REPEAT_ONE);
		medialist_open(tr("albums"), LIBRARY_LIST_ALBUMS, LIBRARY_FILTER_NONE, NULL);
		break;
	case 2:
	case 6:
		shuffle_hold(&icon_shuffle);
		since = lv_tick_get();
		break;
	case 3:
		if (lv_tick_elaps(since) < 700) {
			step--;
			break;
		}
		input(point.x, point.y, false);
		// Offered without "play albums back to back", and does not need it.
		assert(sx_sheet_is_open() && !device_state_album_chaining());
		capture("shuffle-album-list-sheet");
		order_click(find_label(lv_layer_top(), tr("medialist_play_albums_in_random_order")));
		break;
	case 4: {
		if (!shuffle_playing()[0]) {
			step--;
			break;
		}
		assert(playlist_get_mode() == PLAYBACK_MODE_NORMAL); // a repeated track does not carry over
		char back[512] = "";
		for (int i = 0; i < 8; i++) {
			while (playlist_current_index() + 1 < playlist_count()) // to the end of the record
				assert(device_state_advance_auto(path, sizeof(path)));
			snprintf(before, sizeof(before), "%s", shuffle_playing());
			if (i == 7)
				snprintf(back, sizeof(back), "%s", before);
			assert(!device_state_peek_auto(path, sizeof(path))); // drawn when it is time
			assert(device_state_advance_auto(path, sizeof(path)) && strcmp(before, shuffle_playing()));
		}
		assert(device_state_prev(path, sizeof(path)) && !strcmp(back, shuffle_playing()));
		medialist_open("Swipe test", LIBRARY_LIST_ALBUMS, LIBRARY_FILTER_ARTIST, "Swipe test");
		break;
	}
	case 5: // the page slides in
		break;
	case 7:
		if (lv_tick_elaps(since) < 700) {
			step--;
			break;
		}
		input(point.x, point.y, false);
		assert(sx_sheet_is_open());
		device_state_set_album_chaining(true);
		playlist_set_mode(PLAYBACK_MODE_SHUFFLE_REPEAT);
		order_click(find_label(lv_layer_top(), tr("medialist_play_in_sequence")));
		break;
	case 8: {
		if (!strstr(shuffle_playing(), "/A.flac")) {
			step--;
			break;
		}
		// "Play" switches shuffle off and leaves the repeat.
		assert(playlist_get_mode() == PLAYBACK_MODE_REPEAT_ALL && playlist_count() == 3);
		// Before the first of three records comes the one before it by name, not
		// the one before the last of the three.
		assert(device_state_prev(path, sizeof(path)));
		assert(strstr(shuffle_playing(), "Echoes.flac"));
		device_state_set_album_chaining(false);

		library_index_t *all = library_index_open(LIBRARY_LIST_TRACKS, LIBRARY_FILTER_ARTIST, "Swipe test", LIBRARY_ORDER_DEFAULT, false);
		assert(library_index_count(all) == 3);
		playlist_begin_list(true);
		assert(playlist_get_mode() == PLAYBACK_MODE_SHUFFLE_REPEAT);
		assert(device_state_play_index(all, 1));
		playlist_set_album("");
		player_refresh_now_playing();
		player_sheet_open(false);
		// Nothing before the first track of a deal: it starts over.
		snprintf(before, sizeof(before), "%s", shuffle_playing());
		assert(!device_state_peek(-1, path, sizeof(path)));
		player_screen_prev();
		assert(!strcmp(before, shuffle_playing()) && playlist_current_index() == 0);
		break;
	}
	case 9: {
		// At the last track of the round the player knows the first of the next.
		while (playlist_current_index() + 1 < playlist_count())
			assert(device_state_next(path, sizeof(path)));
		device_state_t state;
		device_state_get(&state);
		if (state.status == AUDIO_STATUS_PLAYING)
			device_state_toggle_play_pause();
		player_refresh_now_playing();
		snprintf(before, sizeof(before), "%s", shuffle_playing());
		assert(device_state_peek(1, path, sizeof(path)) && strcmp(before, path));
		since = lv_tick_get();
		break;
	}
	case 10:
		if (lv_tick_elaps(since) < 1500) { // the sleeves beside it are made in the background
			step--;
			break;
		}
		player_upnext_hidden_set(false); // the minimal page keeps the chip out of sight unless asked
		assert(shuffle_label_shown(player_screen, shuffle_title(path)));
		capture("shuffle-last-track-names-the-next");
		input(400, 300, true);
		input(320, 300, true);
		input(200, 300, true);
		break;
	case 11:
		capture("shuffle-last-track-next-cover");
		input(320, 300, true);
		input(400, 300, true);
		input(400, 300, false);
		break;
	case 12:
		assert(!strcmp(before, shuffle_playing()));
		trackmenu_open_queue();
		break;
	case 13: {
		char note[600];
		snprintf(note, sizeof(note), "%s · %s", tr("player_mode_repeat_all"), shuffle_title(path));
		assert(shuffle_label_shown(queue_screen, note));
		capture("shuffle-last-track-queue");
		char next[512];
		assert(device_state_advance_auto(next, sizeof(next)) && !strcmp(next, path) && !strcmp(shuffle_playing(), path) && playlist_current_index() == 0);
		device_state_toggle_play_pause();
		player_refresh_now_playing();
		player_sheet_open(false);
		break;
	}
	case 14:
		// The key steps through the queue's own orders and says which; the walk
		// through the folders does not stay on under them.
		playlist_set_mode(PLAYBACK_MODE_NORMAL);
		device_state_set_folder_chaining(true);
		player_key_cycle_mode();
		assert(playlist_get_mode() == PLAYBACK_MODE_REPEAT_ALL && !device_state_folder_chaining());
		player_key_cycle_mode();
		player_key_cycle_mode();
		player_key_cycle_mode();
		assert(playlist_get_mode() == PLAYBACK_MODE_SHUFFLE_REPEAT);
		break;
	case 15:
		break; // the toast comes up
	case 16:
		capture("shuffle-key-says-both");
		player_key_cycle_mode();
		assert(playlist_get_mode() == PLAYBACK_MODE_NORMAL && !device_state_folder_chaining());
		playlist_set_mode(PLAYBACK_MODE_SHUFFLE_REPEAT_ONE);
		player_refresh_now_playing();
		if (player_look() == PLAYER_LOOK_EXTENDED) // a button for each of the two
			assert(find_visible_image(player_screen, &icon_shuffle) && find_visible_image(player_screen, &icon_repeat_one));
		else
			assert(find_image(player_screen, &icon_shuffle_repeat_one));
		sx_toast_dismiss();
		player_playback_mode_menu();
		since = lv_tick_get();
		break;
	case 17:
		if (lv_tick_elaps(since) < 700) {
			step--;
			break;
		}
		capture("shuffle-and-repeat-one");
		sx_sheet_close();
		player_sheet_close(false);
		switch_screen(musicsettings_playback_screen());
		break;
	case 18:
		capture("shuffle-playback-settings");
		shuffle_leave_queue();
		puts("UI_TEST_PASS records at random without the option, previous out of a list of records, the next round named and shown at the last track, the key's five orders");
		fflush(stdout);
		exit(0);
	}
}
