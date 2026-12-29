// SONIX_UI_TEST_YANDEX_COVERS: the cover of a streamed track is its own, or it
// is none; it is never the one of the track beside it.
//
// Six tracks from tools/yandex_mock.py, each with a cover of one plain colour,
// played through the real queue, cache and worker. The scenario says how the
// covers go out: at once, late, or not at all.
//
//   - A track reached before it is downloaded: from the first moment its title
//     is up, the picture above it is no other track's -- while playback waits,
//     and once it has started (which is where the old picture used to stay for
//     the whole song).
//   - A cover the service refused is asked for again while the track plays.
//   - A swipe onto a track that is not here yet, and back.
//   - Next, next, previous faster than any picture can be read.
//
// Checked in the player's sleeve and in the mini player's.

#include "src/system/streaming/yandexplay.h"

#define SC_TRACKS 6
static const uint8_t sc_colours[SC_TRACKS][3] = {{220, 30, 30}, {30, 190, 40}, {30, 60, 230}, {230, 220, 30}, {220, 40, 220}, {30, 220, 220}};
static int sc_wrong; // a neighbour's picture was seen, whose is in here
static int sc_watched = -1; // the track whose title is up, -1 nobody watches
static char sc_wrong_where[16];

static void sc_covers(const char *how) {
	FILE *f = fopen(getenv("SONIX_UI_TEST_COVERS_CONTROL"), "w");
	assert(f && fprintf(f, "%s\n", how) > 0 && !fclose(f));
}

// The track (0..5) whose colour the picture has, -1 for any other picture (the
// plate a record without one gets), -2 for no picture at all.
static int sc_whose(const lv_image_dsc_t *d) {
	if (!d || !d->data || !d->header.w)
		return -2;
	int bytes = lv_color_format_get_size(d->header.cf);
	uint32_t stride = d->header.stride ? d->header.stride : d->header.w * (uint32_t)bytes;
	const uint8_t *px = d->data + stride * (d->header.h / 8) + (uint32_t)bytes * (d->header.w / 8);
	int r, g, b;
	if (d->header.cf == LV_COLOR_FORMAT_RGB565) {
		int v = px[0] | px[1] << 8;
		r = (v >> 11) * 255 / 31;
		g = (v >> 5 & 63) * 255 / 63;
		b = (v & 31) * 255 / 31;
	} else {
		b = px[0];
		g = px[1];
		r = px[2];
	}
	for (int i = 0; i < SC_TRACKS; i++)
		if (LV_ABS(r - sc_colours[i][0]) < 20 && LV_ABS(g - sc_colours[i][1]) < 20 && LV_ABS(b - sc_colours[i][2]) < 20)
			return i;
	return -1;
}

static const lv_image_dsc_t *sc_first_image(lv_obj_t *o) {
	if (!o || lv_obj_is_hidden(o))
		return NULL;
	if (lv_obj_check_type(o, &lv_image_class)) {
		const lv_image_dsc_t *d = lv_image_get_src(o);
		if (d && lv_image_src_get_type(d) == LV_IMAGE_SRC_VARIABLE && d->header.w >= 40 && d->header.cf != LV_COLOR_FORMAT_A8)
			return d;
	}
	const lv_image_dsc_t *bg = lv_obj_get_style_bg_image_src(o, 0);
	if (bg && lv_image_src_get_type(bg) == LV_IMAGE_SRC_VARIABLE && bg->header.w >= 40 && bg->header.cf != LV_COLOR_FORMAT_A8)
		return bg;
	for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) {
		const lv_image_dsc_t *d = sc_first_image(lv_obj_get_child(o, (int)i));
		if (d)
			return d;
	}
	return NULL;
}

// The track (0..5) the interface says is loaded, by the title on the page.
static int sc_titled(void) {
	device_state_t s;
	device_state_get(&s);
	int id = 0;
	return sscanf(s.metadata.title, "Track %d", &id) == 1 ? id - 5000 : -1;
}

static int sc_file(void) {
	device_state_t s;
	device_state_get(&s);
	const char *base = strrchr(s.current_file, '/');
	return base ? atoi(base + 1) - 5000 : -1;
}

// Every few milliseconds: whose picture is under the title. A change is
// allowed the moment it takes to find out what the new picture is.
static void sc_watch_cb(lv_timer_t *timer) {
	(void)timer;
	static uint32_t since;
	static int last = -1;
	int now = sc_titled();
	if (now != last) {
		last = now;
		since = lv_tick_get();
	}
	if (sc_watched < 0 || now < 0 || lv_tick_elaps(since) < 600 || sc_wrong)
		return;
	int sleeve = sc_whose(player_cover_image()), mini = sc_whose(sc_first_image(sx_mini_obj()));
	if ((sleeve >= 0 && sleeve != now) || (mini >= 0 && mini != now)) {
		sc_wrong = 1 + (sleeve >= 0 && sleeve != now ? sleeve : mini);
		snprintf(sc_wrong_where, sizeof(sc_wrong_where), "%s", sleeve >= 0 && sleeve != now ? "sleeve" : "mini");
		printf("UI_TEST_FAIL covers: track %d has the picture of track %d in the %s, %u ms after its title\n", 5000 + now,
			   4999 + sc_wrong, sc_wrong_where, lv_tick_elaps(since));
		fflush(stdout);
	}
}

static bool sc_settled(int track) {
	device_state_t s;
	device_state_get(&s);
	return s.status == AUDIO_STATUS_PLAYING && sc_titled() == track && sc_file() == track && sc_whose(player_cover_image()) == track;
}

// Waits for `track` to play under its own picture; says what is there instead.
static bool sc_wait(int track, int *waiting, int limit, const char *what) {
	assert(!sc_wrong);
	if (sc_settled(track)) {
		int mini = sc_whose(sc_first_image(sx_mini_obj()));
		if (!sx_mini_visible() || mini == track) {
			printf("COVERS %s: track %d under its own picture after %d waits\n", what, 5000 + track, *waiting);
			fflush(stdout);
			*waiting = 0;
			return true;
		}
	}
	if (++*waiting > limit) {
		device_state_t s;
		device_state_get(&s);
		printf("UI_TEST_FAIL covers %s: wanted track %d; title '%s', file '%s', status %d, sleeve of %d, mini of %d\n", what, 5000 + track,
			   s.metadata.title, s.current_file, (int)s.status, sc_whose(player_cover_image()), sc_whose(sc_first_image(sx_mini_obj())));
		fflush(stdout);
		capture("covers-failed");
		abort();
	}
	return false;
}

static void stream_covers_states(lv_timer_t *timer) {
	static int step, waiting;
	switch (step++) {
	case 0:
		assert(yandex_configured() && yandex_logged_in());
		hc_setup(timer);
		break;
	case 1: {
		if (library_scan_running()) {
			step--;
			break;
		}
		yandexlist_t *list = yandexlist_new();
		for (int i = 0; i < SC_TRACKS; i++) {
			char id[16];
			snprintf(id, sizeof(id), "%d", 5000 + i);
			assert(yandexlist_add_id(list, id, NULL));
		}
		playlist_set_mode(PLAYBACK_MODE_NORMAL);
		assert(yandexplay_list(list, 0, false));
		yandexlist_free(list);
		switch_screen_no_history(music_screen);
		lv_timer_create(sc_watch_cb, 5, NULL);
		sc_watched = 0;
		break;
	}
	case 2: // the first one, with the mini player up
		if (!sc_wait(0, &waiting, 60, "first"))
			step--;
		else
			capture("covers-first");
		break;
	case 3: // a tap in the queue on one far ahead: nothing of it is on the card
		sc_covers("2");
		assert(device_state_play_queue_index(3));
		player_refresh_now_playing();
		break;
	case 4:
		if (!sc_wait(3, &waiting, 60, "late cover, tapped in the queue"))
			step--;
		else
			capture("covers-late");
		break;
	case 5: // the service has no cover for now
		sc_covers("refuse");
		assert(device_state_play_queue_index(2)); // 1 and 4 came ahead of time
		player_refresh_now_playing();
		break;
	case 6: { // it plays without
		device_state_t s;
		device_state_get(&s);
		if (s.status != AUDIO_STATUS_PLAYING || sc_titled() != 2 || sc_file() != 2 || ++waiting < 8) {
			assert(waiting < 60);
			step--;
			break;
		}
		assert(!sc_wrong && sc_whose(player_cover_image()) < 0 && sc_whose(sc_first_image(sx_mini_obj())) < 0);
		capture("covers-refused");
		waiting = 0;
		sc_covers("0");
		break;
	}
	case 7:
		if (!sc_wait(2, &waiting, 120, "refused, then sent"))
			step--;
		break;
	case 8: // the player open; the track after this one is on the card
		player_sheet_open(false);
		lv_obj_update_layout(player_screen);
		sc_covers("1");
		player_screen_next();
		break;
	case 9:
		if (!sc_wait(3, &waiting, 60, "next key"))
			step--;
		break;
	case 10: {
		if (!cs_art)
			cs_art = motion_art(player_screen);
		assert(cs_art);
		cs_drag(-240, 6, 12, true);
		break;
	}
	case 11:
		if (!sc_wait(4, &waiting, 60, "swipe on"))
			step--;
		break;
	case 12: // at once, before anybody has asked for the last one
		cs_drag(-240, 6, 12, true);
		break;
	case 13:
		if (!sc_wait(5, &waiting, 60, "swipe onto one not here yet"))
			step--;
		else
			capture("covers-swiped");
		break;
	case 14:
		cs_drag(240, 6, 12, true);
		break;
	case 15:
		if (!sc_wait(4, &waiting, 60, "swipe back"))
			step--;
		break;
	case 16: // faster than a picture is read
		player_screen_prev();
		player_screen_next();
		player_screen_next();
		break;
	case 17:
		if (!sc_wait(5, &waiting, 60, "back, on and on at once"))
			step--;
		break;
	case 18:
		player_screen_prev();
		player_screen_prev();
		player_screen_next();
		break;
	case 19:
		if (!sc_wait(4, &waiting, 60, "back, back and on at once"))
			step--;
		break;
	default:
		assert(!sc_wrong);
		puts("UI_TEST_PASS stream covers: every track under its own picture or none, late, refused, swiped and skipped");
		fflush(stdout);
		exit(0);
	}
}
