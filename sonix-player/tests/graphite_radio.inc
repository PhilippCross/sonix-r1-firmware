// The radio directory when its servers are not well: a silent one is not waited
// for, a list seen once is there at once the next time, and when nobody answers
// the page says so. tools/radio_mock.py; SONIX_UI_TEST_RADIO=1

static uint32_t radio_since;

static void radio_open(const char *tag) { // one of the hub's ways into the directory
	lv_obj_t *label = dt_label(radiopage_screen, tr(tag));
	assert(label);
	lv_obj_send_event(settings_row_of(label), LV_EVENT_CLICKED, NULL);
	radio_since = lv_tick_get();
}

static void radio_press(const char *text) {
	lv_obj_t *label = dt_label(radiolist_screen, text);
	assert(label);
	lv_area_t at;
	lv_obj_get_coords(label, &at);
	input((at.x1 + at.x2) / 2, (at.y1 + at.y2) / 2, true);
	input((at.x1 + at.x2) / 2, (at.y1 + at.y2) / 2, false);
	radio_since = lv_tick_get();
}

static bool radio_shows(const char *text) { return dt_label(radiolist_screen, text) != NULL; }

static void radio_servers(bool lists) {
	int port = atoi(getenv("SONIX_UI_TEST_RADIO_PORT"));
	char servers[64];
	snprintf(servers, sizeof(servers), lists ? "127.0.0.1:%d,127.0.0.1:%d" : "127.0.0.1:%d", port, port + 1);
	setenv("SONIX_RADIO_DIRECTORY", servers, 1);
}

// Waits for `text`: false while it is not there, and no longer than `most`.
static bool radio_wait(const char *text, uint32_t least, uint32_t most) {
	uint32_t took = lv_tick_elaps(radio_since);
	if (!radio_shows(text)) {
		if (took > most) {
			capture("radio-late");
			fprintf(stderr, "radio: \"%s\" is not there after %u ms\n", text, (unsigned)took);
			abort();
		}
		return false;
	}
	printf("radio: \"%s\" after %u ms\n", text, (unsigned)took);
	assert(took >= least);
	return true;
}

static void radio_states(lv_timer_t *timer) {
	static int step;
	switch (step) {
	case 0:
		hc_setup(timer);
		break;
	case 1:
		if (library_scan_running())
			return;
		lv_timer_set_period(timer, 50);
		radio_servers(true);
		switch_screen_no_history(radiopage_screen);
		break;
	case 2: // the first server is silent; the second is asked long before the first gives up
		radio_open("genre");
		break;
	case 3:
		if (!radio_wait("Jazz", 2000, 4500))
			return;
		capture("radio-genres");
		radio_press("Jazz");
		break;
	case 4:
		if (!radio_wait("Jazz 1", 2000, 4500))
			return;
		capture("radio-stations");
		back_btn_cb(NULL); // to the genres, which the card has by now
		radio_since = lv_tick_get();
		break;
	case 5:
		if (!radio_wait("Jazz", 0, 600))
			return;
		radio_press("Jazz");
		break;
	case 6: // and so are the stations
		if (!radio_wait("Jazz 1", 0, 600))
			return;
		back_btn_cb(NULL);
		radio_since = lv_tick_get();
		break;
	case 7:
		if (!radio_wait("Rock", 0, 600))
			return;
		// Nobody answers: something kept is shown all the same, anything else is
		// waited for, said to be slow, and given up with a way to ask again.
		radio_servers(false);
		radio_press("Rock");
		break;
	case 8:
		if (!radio_wait(tr("radio_directory_slow"), 4800, 6500))
			return;
		capture("radio-slow");
		// Leaving does not wait for it either.
		back_btn_cb(NULL);
		radio_since = lv_tick_get();
		break;
	case 9:
		if (!radio_wait("Pop", 0, 600))
			return;
		assert(!radio_shows(tr("radio_directory_slow")));
		radio_press("Pop");
		break;
	case 10:
		if (!radio_wait(tr("stream_retry"), 11000, 15000))
			return;
		assert(!radio_shows(tr("radio_directory_slow")));
		capture("radio-nobody");
		radio_servers(true);
		lv_obj_send_event(settings_row_of(dt_label(radiolist_screen, tr("stream_retry"))), LV_EVENT_CLICKED, NULL);
		radio_since = lv_tick_get();
		break;
	case 11:
		if (!radio_wait("Pop 1", 2000, 4500))
			return;
		printf("UI_TEST_PASS radio\n");
		fflush(stdout);
		exit(0);
	}
	step++;
}
