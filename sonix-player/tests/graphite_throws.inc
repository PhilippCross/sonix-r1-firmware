// SONIX_UI_TEST_THROWS: what moves after a finger lets go, and how a slide begins.
//
// Every gesture is played by a timer, so that LVGL's own timers (the edge
// strip's among them) run between the points as they do under a real finger.
// The clock is one that leaves out the time the machine had no turn for this
// process: how fast the finger goes must not hang on what else is running.
// (What the player makes of its own busy moments is in sx_motion_test.c.)
// Every frame drawn meanwhile notes where the thing moved is.
//
//   - The mini player's words follow the finger pixel for pixel, go home after
//     a drag that was no swipe, and on a swipe leave from where the finger left
//     them. (They followed a third of the way, stayed where a short drag had
//     put them, and set off from the middle again.)
//   - A flick puts the player away, closes a sheet and goes back from the edge;
//     a long pull thrown back the way it came does none of it.
//   - A page whose first frame takes long still slides in from its edge.

static bool th_clock_plain; // count everything, for a frame that is slow on purpose
static uint32_t th_clock(void) {
	static uint32_t ms;
	static uint64_t left_us, last_us;
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	uint64_t now_us = (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u;
	if (!last_us) {
		ms = lv_tick_get(); // LVGL's own, still the one it had
	} else {
		uint64_t gone = now_us - last_us;
		left_us += gone > 10000 && !th_clock_plain ? 10000 : gone;
		ms += (uint32_t)(left_us / 1000);
		left_us %= 1000;
	}
	last_us = now_us;
	return ms;
}

static int th_failed;
#define TH_CHECK(what, ok) \
	do { \
		bool passed = (ok); \
		printf("THROWS %s %s\n", passed ? "ok  " : "FAIL", what); \
		th_failed += !passed; \
	} while (0)

// ---- the finger
typedef struct {
	int x, y, dx, dy; // from here, this far
	int ms;			  // in this long
	int back;		  // then this much of it back in 16 ms
} th_drag_t;
static th_drag_t th_now;
static int th_phase; // 0 not down yet, 1 on its way, 2 on its way back, 3 there
static uint32_t th_since;
static bool th_lift;
static lv_timer_t *th_timer;

// ---- the frames
enum { TH_NOTHING, TH_MINI, TH_PLAYER_Y, TH_PAGE_X };
static int th_watch, th_count, th_released_at;
static int32_t th_frames[512];
static lv_obj_t *th_words;

static int32_t th_where(void) {
	switch (th_watch) {
	case TH_MINI:
		return lv_obj_get_style_translate_x(th_words, 0);
	case TH_PLAYER_Y:
		return lv_obj_get_style_y(player_screen, 0);
	default:
		return lv_obj_get_style_x(lv_screen_active(), 0);
	}
}

static void th_frame_cb(lv_event_t *e) {
	(void)e;
	if (th_watch && th_count < 512)
		th_frames[th_count++] = th_where();
}

static void th_play_cb(lv_timer_t *t) {
	th_drag_t *d = &th_now;
	int32_t gone = (int32_t)lv_tick_elaps(th_since);
	int len = d->dx + d->dy, sign = len < 0 ? -1 : 1, at = 0;
	switch (th_phase) {
	case 0:
		th_since = lv_tick_get();
		th_phase = 1;
		break;
	case 1: // the far end is always a point of its own: a turn has to be seen
		at = len * LV_MIN(gone, d->ms) / d->ms;
		if (gone >= d->ms) {
			th_since = lv_tick_get();
			th_phase = d->back ? 2 : 3;
		}
		break;
	case 2:
		at = len - sign * d->back * LV_MIN(gone, 16) / 16;
		if (gone >= 16)
			th_phase = 3;
		break;
	default:
		goto lift;
	}
	input(d->x + (d->dx ? at : 0), d->y + (d->dy ? at : 0), true);
	return;
lift:
	if (th_lift) {
		th_released_at = th_count;
		input(point.x, point.y, false);
	}
	lv_timer_delete(t);
	th_timer = NULL;
}

static void th_play(th_drag_t drag, bool lift, int watch) {
	assert(!th_timer);
	th_now = drag;
	th_phase = 0;
	th_lift = lift;
	th_watch = watch;
	th_count = th_released_at = 0;
	th_timer = lv_timer_create(th_play_cb, 8, NULL);
}

// From the release on, the frames go one way only, towards `to`.
static bool th_one_way(int to) {
	for (int i = th_released_at + 1; i < th_count; i++) {
		int32_t before = LV_ABS(th_frames[i - 1] - to), after = LV_ABS(th_frames[i] - to);
		if (after > before)
			return false;
	}
	return th_count > th_released_at;
}

// The mini player's words: the box around the title, outside the player page.
static lv_obj_t *th_find_words(lv_obj_t *root) {
	if (root == player_screen || lv_obj_is_hidden(root))
		return NULL;
	if (lv_obj_check_type(root, &lv_label_class) && !strncmp(lv_label_get_text(root), "Swipe ", 6))
		return lv_obj_get_parent(root);
	for (uint32_t i = 0; i < lv_obj_get_child_count(root); i++) {
		lv_obj_t *found = th_find_words(lv_obj_get_child(root, (int)i));
		if (found)
			return found;
	}
	return NULL;
}

static void th_sheet(void) {
	static const sx_sheet_item_t items[] = {{.label = "One"}, {.label = "Two"}, {.label = "Three"}, {.label = "Four"}};
	sx_sheet_menu("Throw sheet", NULL, items, 4);
}

static void th_sheet_drag(int dy, int ms, int back) {
	lv_area_t a;
	lv_obj_get_coords(find_label(lv_layer_top(), "Throw sheet"), &a);
	th_play((th_drag_t){.x = 200, .y = (a.y1 + a.y2) / 2, .dy = dy, .ms = ms, .back = back}, true, TH_NOTHING);
}

static void throws_states(lv_timer_t *timer) {
	static int step, waiting, height, mini_y;
	if (th_timer)
		return; // the finger is still at it
	switch (step++) {
	case 0:
		hc_setup(timer);
		th_clock(); // takes over where LVGL's stands
		lv_tick_set_cb(th_clock);
		lv_display_add_event_cb(lv_display_get_default(), th_frame_cb, LV_EVENT_REFR_READY, NULL);
		height = lv_display_get_vertical_resolution(lv_display_get_default());
		mini_y = height - 40;
		break;
	case 1: {
		if (library_scan_running()) {
			step--;
			break;
		}
		char card[400];
		snprintf(card, sizeof(card), "%s", getenv("SONIX_UI_TEST_TRACK"));
		*strrchr(card, '/') = '\0';
		*strrchr(card, '/') = '\0';
		const char *paths[3];
		for (int i = 0; i < 3; i++) {
			snprintf(cs_path[i], sizeof(cs_path[i]), "%s/Swipe/%c.flac", card, 'A' + i);
			paths[i] = cs_path[i];
		}
		playlist_set_mode(PLAYBACK_MODE_NORMAL);
		device_state_play_list(paths, 3, 0);
		player_refresh_now_playing();
		switch_screen_no_history(music_screen);
		player_sheet_close(false);
		break;
	}
	case 2:
		if (!th_words) {
			lv_obj_t *layers[] = {lv_layer_bottom(), lv_screen_active(), lv_layer_top(), lv_layer_sys()};
			for (int i = 0; i < 4 && !th_words; i++)
				th_words = th_find_words(layers[i]);
		}
		if (strcmp(cs_current(), cs_path[0]) || !sx_mini_visible() || !th_words) {
			assert(waiting++ < 80);
			step--;
			break;
		}
		break;
	case 3:
		break;
	// ---- the mini player
	case 4:
		th_play((th_drag_t){.x = 300, .y = mini_y, .dx = -100, .ms = 96}, false, TH_MINI);
		break;
	case 5:
		printf("THROWS mini player: finger -100, words %d\n", (int)th_where());
		TH_CHECK("the mini player's words are under the finger", th_where() == -100);
		capture("throws-mini-held");
		input(270, mini_y, true); // back to 30 px: no swipe any more
		break;
	case 6:
		input(270, mini_y, false);
		break;
	case 7:
	case 8:
		break;
	case 9:
		printf("THROWS mini player after a short drag: words at %d, opacity %d\n", (int)th_where(), lv_obj_get_style_opa(th_words, 0));
		TH_CHECK("a short drag leaves the words where they belong", th_where() == 0 && lv_obj_get_style_opa(th_words, 0) == LV_OPA_COVER);
		TH_CHECK("a short drag changes nothing", !strcmp(cs_current(), cs_path[0]));
		th_play((th_drag_t){.x = 300, .y = mini_y, .dx = -40, .ms = 32}, true, TH_MINI);
		break;
	case 10:
	case 11:
	case 12:
		break;
	case 13: {
		TH_CHECK("a flick on the mini player is a swipe", !strcmp(cs_current(), cs_path[1]));
		int32_t first = 0;
		for (int i = th_released_at; i < th_count && !first; i++)
			first = th_frames[i];
		printf("THROWS mini player: first frame after the finger left at -40: %d\n", (int)first);
		TH_CHECK("the words leave from where the finger left them", first <= -40);
		TH_CHECK("and are back", th_where() == 0);
		// ---- the player
		player_sheet_open(false);
		break;
	}
	case 14:
		th_play((th_drag_t){.x = 240, .y = 200, .dy = 60, .ms = 32}, true, TH_PLAYER_Y);
		break;
	case 15:
	case 16:
		break;
	case 17:
		TH_CHECK("a flick down puts the player away", !player_sheet_is_open());
		TH_CHECK("and it only goes down", th_one_way(height));
		player_sheet_open(false);
		break;
	case 18:
		th_play((th_drag_t){.x = 240, .y = 200, .dy = 260, .ms = 160, .back = 50}, true, TH_PLAYER_Y);
		break;
	case 19:
	case 20:
		break;
	case 21:
		TH_CHECK("pulled down and thrown back up, it stays", player_sheet_is_open() && lv_obj_get_y(player_screen) == 0);
		player_sheet_close(false);
		th_watch = TH_NOTHING;
		th_sheet();
		break;
	// ---- a sheet
	case 22:
		break;
	case 23:
		assert(sx_sheet_is_open());
		th_sheet_drag(160, 112, 50);
		break;
	case 24:
		break;
	case 25:
		TH_CHECK("a sheet thrown back up stays", sx_sheet_is_open());
		if (!sx_sheet_is_open())
			th_sheet();
		break;
	case 26:
		th_sheet_drag(50, 32, 0);
		break;
	case 27:
		break;
	case 28:
		TH_CHECK("a flick closes a sheet", !sx_sheet_is_open());
		sx_sheet_close();
		break;
	// ---- the edge
	case 29:
		screen_history_reset();
		switch_screen_no_history(main_menu_screen);
		switch_screen(music_screen);
		break;
	case 30:
	case 31:
		break;
	case 32:
		th_play((th_drag_t){.x = 20, .y = 300, .dx = 60, .ms = 32}, true, TH_NOTHING);
		break;
	case 33:
	case 34:
		break;
	case 35:
		TH_CHECK("a flick from the edge goes back", lv_screen_active() == main_menu_screen);
		screen_history_reset();
		switch_screen_no_history(main_menu_screen);
		switch_screen(music_screen);
		break;
	case 36:
	case 37:
		break;
	case 38:
		th_play((th_drag_t){.x = 20, .y = 300, .dx = 160, .ms = 112, .back = 50}, true, TH_NOTHING);
		break;
	case 39:
	case 40:
		break;
	case 41:
		TH_CHECK("pulled from the edge and thrown back, the page stays", lv_screen_active() == music_screen && lv_obj_get_x(music_screen) == 0);
		// ---- the first frame
		screen_history_reset();
		switch_screen_no_history(main_menu_screen);
		break;
	case 42:
	case 43:
		break;
	case 44:
		th_clock_plain = true;
		th_watch = TH_PAGE_X;
		th_count = 0;
		switch_screen(music_screen);
		usleep(150000); // a page that takes this long to be laid out
		break;
	case 45:
	case 46:
		break;
	case 47: {
		int between = 0;
		for (int i = 0; i < th_count; i++)
			between += th_frames[i] > 0;
		int width = lv_display_get_horizontal_resolution(lv_display_get_default());
		printf("THROWS slow page: first frame at %d of %d, %d frames before it is home\n", th_count ? (int)th_frames[0] : -1, width, between);
		TH_CHECK("a slow page still slides in from its edge", th_count && th_frames[0] > width * 6 / 10 && between >= 4);
		TH_CHECK("and arrives", lv_obj_get_x(music_screen) == 0 && !switcher_nav_anim_running());
		fflush(stdout);
		assert(!th_failed);
		puts("UI_TEST_PASS throws: mini player under the finger, home after a short drag, flicks, drags thrown back, slow first frame");
		fflush(stdout);
		exit(0);
	}
	}
	fflush(stdout);
}
