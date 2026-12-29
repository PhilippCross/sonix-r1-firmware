// Where a book was left, by every road back to it: other music, another book,
// another recording and a stopped engine in between. Real playback; each check
// is printed, so one run names every road that loses the place.
static int places_failed;

static bool places_playing(const char *path, double from) {
	device_state_t state;
	device_state_get(&state);
	return !strcmp(state.current_file, path) && state.status == AUDIO_STATUS_PLAYING && audio_get_listening_progress(NULL, NULL, &(unsigned){0}) && state.progress_current_secs >= from && state.progress_total_secs > 0;
}

static void places_expect(const char *what, const char *path, double from) {
	device_state_t state;
	device_state_get(&state);
	bool ok = !strcmp(state.current_file, path) && state.progress_current_secs >= from - .5 && state.progress_current_secs < from + 45;
	const char *name = strrchr(state.current_file, '/');
	printf("PLACE %-4s %-46s wanted %6.1f, stands at %6.1f in %s\n", ok ? "ok" : "LOST", what, from, state.progress_current_secs, name ? name + 1 : state.current_file);
	places_failed += !ok;
}

static void book_places_states(lv_timer_t *timer) {
	static int step, waiting;
	static char root[512], parts[600], second[700], one[600], two[600];
	const char *book = getenv("SONIX_UI_TEST_BOOK"), *music = getenv("SONIX_UI_TEST_TRACK");
#define PLACES_WAIT(done)                \
	if (!(done)) {                       \
		assert(waiting++ < 80);          \
		step--;                          \
		break;                           \
	}                                    \
	waiting = 0
	switch (step++) {
	case 0:
		hc_setup(timer);
		snprintf(root, sizeof(root), "%s/Audiobooks", getenv("SONIX_SD_ROOT"));
		snprintf(parts, sizeof(parts), "%s/Parts", root);
		snprintf(second, sizeof(second), "%s/2.flac", parts);
		snprintf(one, sizeof(one), "%s/Stories/One.flac", getenv("SONIX_SD_ROOT"));
		snprintf(two, sizeof(two), "%s/Stories/Two.flac", getenv("SONIX_SD_ROOT"));
		break;
	case 1:
		PLACES_WAIT(!library_scan_running());
		assert(audiobookdb_scan_start(root));
		break;
	case 2:
		PLACES_WAIT(!audiobookdb_scan_running());
		assert(audiobookdb_count() == 2);
		audiobooks_play_at(book, book, 40);
		break;
	case 3:
		PLACES_WAIT(places_playing(book, 40));
		audiobooks_play_at(parts, second, 50);
		break;
	case 4:
		PLACES_WAIT(places_playing(second, 50));
		player_play_file(music);
		break;
	case 5:
		PLACES_WAIT(places_playing(music, .2));
		audiobooks_resume_book(book);
		break;
	case 6:
		PLACES_WAIT(places_playing(book, 0));
		places_expect("a book after another book and music", book, 40);
		audiobooks_resume_book(parts);
		break;
	case 7:
		PLACES_WAIT(places_playing(second, 0));
		places_expect("a book in parts after music and a book", second, 50);
		// A station, the receiver, the USB DAC and the games all stop the engine.
		audiobooks_play_at(book, book, 40);
		break;
	case 8:
		PLACES_WAIT(places_playing(book, 40));
		device_state_stop();
		break;
	case 9:
		if (waiting++ < 4) {
			step--;
			break;
		}
		waiting = 0;
		device_state_toggle_play_pause();
		break;
	case 10:
		PLACES_WAIT(places_playing(book, 0));
		places_expect("play after a station stopped the book", book, 40);
		audiobookdb_save_position(book, book, 40);
		player_play_file(music);
		break;
	case 11: {
		PLACES_WAIT(places_playing(music, .2));
		const char *mixed[] = {music, book};
		playlist_set_mode(PLAYBACK_MODE_NORMAL);
		device_state_play_list(mixed, 2, 0);
		assert(device_state_next(NULL, 0));
		break;
	}
	case 12:
		PLACES_WAIT(places_playing(book, 0));
		places_expect("a book reached through a queue of music", book, 40);
		audiobookdb_save_position(book, book, 40);
		player_play_file(music);
		break;
	case 13:
		PLACES_WAIT(places_playing(music, .2));
		// What a flat battery leaves: the remembered track is older than the book.
		device_state_restore_file(book, 12);
		break;
	case 14:
		if (waiting++ < 4) {
			step--;
			break;
		}
		waiting = 0;
		places_expect("the start after a flat battery", book, 40);
		player_play_file(one);
		break;
	case 15:
		PLACES_WAIT(places_playing(one, .2));
		device_state_seek(700);
		break;
	case 16:
		PLACES_WAIT(places_playing(one, 700));
		player_play_file(two);
		break;
	case 17:
		PLACES_WAIT(places_playing(two, .2));
		device_state_seek(900);
		break;
	case 18:
		PLACES_WAIT(places_playing(two, 900));
		player_play_file(music);
		break;
	case 19:
		PLACES_WAIT(places_playing(music, .2));
		player_play_file(one);
		break;
	case 20:
		PLACES_WAIT(places_playing(one, 0));
		places_expect("a long recording outside the book folder", one, 700);
		capture("places-long-recording");
		player_play_file(two);
		break;
	case 21:
		PLACES_WAIT(places_playing(two, 0));
		places_expect("the second long recording", two, 900);
		// A queue that comes to it by itself: from the beginning, the place kept.
		player_play_file(music);
		break;
	case 22: {
		PLACES_WAIT(places_playing(music, .2));
		const char *mixed[] = {music, one};
		device_state_play_list(mixed, 2, 0);
		assert(device_state_advance_auto(NULL, 0));
		break;
	}
	case 23:
		PLACES_WAIT(places_playing(one, 1));
		places_expect("shuffled music comes to it: the beginning", one, 0);
		player_play_file(music);
		break;
	case 24:
		PLACES_WAIT(places_playing(music, .2));
		player_play_file(one);
		break;
	case 25:
		PLACES_WAIT(places_playing(one, 0));
		places_expect("and the place it had is still there", one, 700);
		// Asked for from the beginning: a chapter, and a mark at its first second.
		audiobooks_play_at(parts, second, 50);
		break;
	case 26:
		PLACES_WAIT(places_playing(second, 50));
		assert(chapters_step(-1));
		break;
	case 27: {
		char first[700];
		snprintf(first, sizeof(first), "%s/1.flac", parts);
		PLACES_WAIT(places_playing(first, .2));
		places_expect("the chapter before, from its beginning", first, 0);
		assert(chapters_step(1));
		break;
	}
	case 28:
		PLACES_WAIT(places_playing(second, .2));
		places_expect("the chapter after, from its beginning", second, 0);
		audiobookdb_save_position(book, book, 40);
		audiobooks_play_at(book, book, 0);
		break;
	case 29:
		PLACES_WAIT(places_playing(book, .2));
		places_expect("a mark at the first second", book, 0);
		player_play_file(one);
		break;
	case 30:
		PLACES_WAIT(places_playing(one, 700));
		device_state_seek(1495); // the last seconds: it is over, and starts over
		break;
	case 31:
		PLACES_WAIT(places_playing(one, 1495));
		player_play_file(music);
		break;
	case 32:
		PLACES_WAIT(places_playing(music, .2));
		player_play_file(one);
		break;
	case 33:
		PLACES_WAIT(places_playing(one, .2));
		places_expect("a recording heard to its end starts over", one, 0);
		device_state_seek(3 * 60 + 5);
		break;
	case 34:
		PLACES_WAIT(places_playing(one, 185));
		player_play_file(music);
		snprintf(root, sizeof(root), "%s/Stories", getenv("SONIX_SD_ROOT"));
		browser_open_dir_public(root);
		switch_screen(browser_screen);
		break;
	case 35:
		PLACES_WAIT(waiting > 4);
		capture("places-files");
		assert(find_label(browser_screen, "Остановка на 15:00") || find_label(browser_screen, "Остановка на 15:01"));
		assert(find_label(browser_screen, "Остановка на 3:05") || find_label(browser_screen, "Остановка на 3:06"));
		switch_screen(audiobooksettings_screen);
		break;
	case 36:
		PLACES_WAIT(waiting > 2);
		lv_obj_scroll_to_view_recursive(find_label(audiobooksettings_screen, tr("audiobook_long_places_note")), LV_ANIM_OFF);
		break;
	case 37:
		PLACES_WAIT(waiting > 1);
		capture("places-settings");
		longplace_set_enabled(false);
		switch_screen(browser_screen);
		player_play_file(two);
		break;
	case 38:
		PLACES_WAIT(places_playing(two, .2));
		places_expect("switched off: from the beginning", two, 0);
		assert(!find_label(browser_screen, "Остановка на 3:05") && !find_label(browser_screen, "Остановка на 3:06"));
		longplace_set_enabled(true);
		// On repeat it comes round to its beginning, not to where it was. (A
		// book's queue is a sequence, and does not repeat.)
		player_play_file(one);
		playlist_set_repeat(PLAYBACK_REPEAT_TRACK);
		break;
	case 39:
		PLACES_WAIT(places_playing(one, .2));
		device_state_seek(800);
		break;
	case 40:
		PLACES_WAIT(places_playing(one, 800));
		assert(device_state_advance_auto(NULL, 0));
		break;
	case 41:
		PLACES_WAIT(waiting > 2 && places_playing(one, .2));
		places_expect("a recording on repeat, from its beginning", one, 0);
		playlist_set_repeat(PLAYBACK_REPEAT_OFF);
		printf("PLACES failed=%d\n", places_failed);
		assert(!places_failed);
		puts("UI_TEST_PASS every book and long recording kept a place of its own");
		fflush(stdout);
		exit(0);
	}
#undef PLACES_WAIT
}
