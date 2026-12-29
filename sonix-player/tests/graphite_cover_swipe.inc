// SONIX_UI_TEST_COVER_SWIPE: the row of sleeves on the player under a finger.
//
// Three records with a picture each (graphite_fixtures.py, card/Swipe), played
// from the middle one. Every release is followed frame by frame: a sampler
// timer reads where each picture stands every time the timers run -- pictures,
// not widgets: at a turn the row's offset moves by a whole sleeve in one step,
// and what must not move is what is seen.
//
//   - A slow drag to the next record: its picture leaves at about the finger's
//     speed and moves only towards the middle, and the screen is covered from
//     edge to edge by pictures all the way.
//   - The record that went by stands beside it at once, in the same pixels:
//     nothing is decoded a second time.
//   - The ground blurred under the controls is the new record's, not the last
//     one's, though the picture in the middle was right already.
//   - A short fast flick back counts as a swipe.
//   - A short slow drag does nothing and the row goes home.
//   - Two flicks, the second while the row still moves: the record two away
//     arrives, with no gap and no jump.
//   - The next key turns the row the same way.
//   - In a queue of one track the drag meets resistance, and nothing
//     changes. (A longer queue comes round at both ends, so it has no end
//     for a swipe to meet.)
//
// And the mini player, from the middle of three: left plays the next record,
// right the previous one, as the cover does.

#define CS_SAMPLES 2048
#define CS_PICTURES 5
static struct {
	uint32_t at;
	int32_t x; // the row
	struct {
		const void *pixels;
		int32_t x;
	} pic[CS_PICTURES]; // what is seen, and where; the middle first
} cs_samples[CS_SAMPLES];
static int cs_count;
static lv_timer_t *cs_sampler;
static lv_obj_t *cs_art;
static char cs_path[3][512];
static const void *cs_before;	// the middle's pixels when the finger landed
static uint32_t cs_ground;		// and the ground's generation

static int cs_side(void) { return lv_obj_get_width(cs_art); }

// A sleeve that leaves a margin either side has its neighbours that much
// further off, and the page between them.
static int cs_margin(void) { return (lv_obj_get_width(player_screen) - cs_side()) / 2; }
static int cs_pitch(void) { return cs_side() + cs_margin(); }

static const void *cs_pixels(lv_obj_t *image) {
	const lv_image_dsc_t *d = lv_image_get_src(image);
	return d && !lv_obj_is_hidden(image) ? d->data : NULL;
}

static bool cs_is_sleeve(lv_obj_t *o) {
	return lv_obj_check_type(o, &lv_image_class) && !lv_obj_is_hidden(o) && lv_obj_get_width(o) == cs_side() &&
		   lv_obj_get_height(o) == cs_side() && lv_image_get_src(o);
}

// The middle sleeve's picture: the last one of its children, over the note and
// the thumbnail that stand in for it.
static const void *cs_middle(void) {
	const void *pixels = NULL;
	for (uint32_t i = 0; i < lv_obj_get_child_count(cs_art); i++) {
		lv_obj_t *c = lv_obj_get_child(cs_art, (int)i);
		if (cs_is_sleeve(c))
			pixels = cs_pixels(c);
	}
	return pixels;
}

static void cs_sample_cb(lv_timer_t *timer) {
	(void)timer;
	if (cs_count >= CS_SAMPLES)
		return;
	__typeof__(&cs_samples[0]) s = &cs_samples[cs_count++];
	memset(s, 0, sizeof(*s));
	s->at = lv_tick_get();
	s->x = lv_obj_get_style_translate_x(cs_art, 0);
	int n = 0;
	s->pic[n].pixels = cs_middle();
	s->pic[n++].x = s->x;
	for (uint32_t i = 0; i < lv_obj_get_child_count(player_screen); i++) {
		lv_obj_t *c = lv_obj_get_child(player_screen, (int)i);
		if (cs_is_sleeve(c) && n < CS_PICTURES) {
			s->pic[n].pixels = cs_pixels(c);
			s->pic[n++].x = lv_obj_get_style_x(c, 0) - cs_margin();
		}
	}
}

static void cs_sampling(bool on) {
	if (cs_sampler) {
		lv_timer_delete(cs_sampler);
		cs_sampler = NULL;
	}
	if (on) {
		cs_count = 0;
		cs_sample_cb(NULL);
		cs_sampler = lv_timer_create(cs_sample_cb, 1, NULL);
	}
}

// The neighbour sleeves showing a picture: images of the sleeve's size placed
// on the page itself, outside the middle sleeve.
static int cs_sides_shown(void) {
	int n = 0;
	for (uint32_t i = 0; i < lv_obj_get_child_count(player_screen); i++)
		n += cs_is_sleeve(lv_obj_get_child(player_screen, (int)i));
	return n;
}

// A finger on the middle of the sleeve, `dx` across in `moves` moves
// `every_ms` apart, then lifted (or not) where it is.
static void cs_drag(int dx, int moves, int every_ms, bool lift) {
	lv_area_t a;
	lv_obj_get_coords(cs_art, &a);
	cs_before = cs_middle();
	cs_ground = player_backdrop_generation();
	int x0 = cs_side() / 2 + (dx < 0 ? 60 : 0); // the row may be on its way somewhere
	int y = (a.y1 + a.y2) / 2;
	input(x0, y, true);
	for (int i = 1; i <= moves; i++) {
		usleep((useconds_t)every_ms * 1000);
		input(x0 + dx * i / moves, y, true);
	}
	if (lift)
		input(x0 + dx, y, false);
}

// The same finger on the mini player at the foot of the page.
static void cs_mini_swipe(int dx) {
	int y = lv_display_get_vertical_resolution(lv_display_get_default()) - 40;
	int x0 = 200 - dx / 2;
	input(x0, y, true);
	for (int i = 1; i <= 6; i++) {
		usleep(12000);
		input(x0 + dx * i / 6, y, true);
	}
	input(x0 + dx, y, false);
}

static const char *cs_current(void) {
	static device_state_t s;
	device_state_get(&s);
	return s.current_file;
}

// Where a picture stands in a sample, nearest the middle of the screen.
static bool cs_find(int sample, const void *pixels, int *x) {
	bool found = false;
	for (int i = 0; i < CS_PICTURES; i++)
		if (cs_samples[sample].pic[i].pixels == pixels && (!found || LV_ABS(cs_samples[sample].pic[i].x) < LV_ABS(*x))) {
			*x = cs_samples[sample].pic[i].x;
			found = true;
		}
	return found;
}

// Whether pictures cover the screen from edge to edge, but for the page's own
// margin between two of them.
static bool cs_covered(int sample) {
	int from = 0;
	for (int round = 0; round < CS_PICTURES && from < cs_side(); round++)
		for (int i = 0; i < CS_PICTURES; i++) {
			int x = cs_samples[sample].pic[i].x;
			if (cs_samples[sample].pic[i].pixels && x <= from + cs_margin() && x + cs_side() > from)
				from = x + cs_side();
		}
	return from >= cs_side();
}

// The row after a swipe that turned the record, `dir` 1 for the next one. The
// picture that ends in the middle was beside it when the finger let go, comes in
// from that side only, in steps no larger than a quarter sleeve, leaving at no
// more than `max_speed` px/s, and no gap opens on the way.
static void cs_check_turn(int dir, int max_speed, const char *what) {
	assert(cs_count > 2);
	const void *arrived = cs_samples[cs_count - 1].pic[0].pixels;
	assert(arrived && arrived != cs_before && cs_samples[cs_count - 1].x == 0);
	int from = 0, last = 0, first = -1, second = -1, home = -1;
	for (int i = 0; i < cs_count; i++) // what is seen, for a failure to be read by
		if (i == 0 || i == cs_count - 1 || cs_samples[i].pic[0].pixels != cs_samples[i - 1].pic[0].pixels || !cs_covered(i)) {
			printf("COVER_SWIPE %s: sample %d, %u ms:", what, i, cs_samples[i].at - cs_samples[0].at);
			for (int n = 0; n < CS_PICTURES; n++)
				if (cs_samples[i].pic[n].pixels)
					printf(" %p at %d", cs_samples[i].pic[n].pixels, cs_samples[i].pic[n].x);
			printf("%s\n", cs_covered(i) ? "" : " GAP");
		}
	fflush(stdout);
	assert(cs_find(0, arrived, &from) && (dir > 0 ? from > 0 : from < 0));
	last = from;
	int first_x = 0;
	for (int i = 1; i < cs_count; i++) {
		int x = 0;
		assert(cs_covered(i));
		assert(cs_find(i, arrived, &x));
		int d = x - last;
		assert(dir > 0 ? d <= 0 && x >= 0 : d >= 0 && x <= 0);
		// No jump: what a slide or a finger covers in the time gone by. (The
		// second of two flicks holds the timers up for its 30 ms.)
		assert(LV_ABS(d) <= cs_side() / 4 + 2 * (int)(cs_samples[i].at - cs_samples[i - 1].at));
		if (d && first < 0) {
			first = i;
			first_x = x;
		} else if (d && second < 0) {
			second = i;
			uint32_t dt = cs_samples[second].at - cs_samples[first].at;
			int speed = dt ? (int)(LV_ABS(x - first_x) * 1000 / (int)dt) : 0;
			printf("COVER_SWIPE %s: leaves at %d px/s (at most %d)\n", what, speed, max_speed);
			assert(speed <= max_speed);
		}
		if (x == 0 && home < 0)
			home = i;
		last = x;
	}
	assert(second > first && home > second);
	printf("COVER_SWIPE %s: %d samples, from %d home in %u ms\n", what, cs_count, from, cs_samples[home].at - cs_samples[0].at);
}

// The record that was playing stands beside the one that came, in the pixels it
// was shown with: nothing was made again for it.
static void cs_check_kept(int dir, const char *what) {
	int x = 0;
	assert(cs_find(cs_count - 1, cs_before, &x) && x == -dir * cs_pitch());
	printf("COVER_SWIPE %s: the record that went by is kept beside it\n", what);
}

// The row after a release that changed nothing: home, only towards it.
static void cs_check_home(const char *what) {
	assert(cs_count > 1 && cs_samples[cs_count - 1].x == 0);
	int from = cs_samples[0].x;
	for (int i = 1; i < cs_count; i++) {
		int d = cs_samples[i].x - cs_samples[i - 1].x;
		assert(from < 0 ? d >= 0 : d <= 0);
		assert(LV_ABS(d) <= cs_side() / 4);
	}
	printf("COVER_SWIPE %s: home from %d in %d samples\n", what, from, cs_count);
}

// The second of two flicks, with the row still on its way from the first.
static int cs_second_at_x;
static void cs_second_flick_cb(lv_timer_t *timer) {
	(void)timer;
	cs_second_at_x = lv_obj_get_style_translate_x(cs_art, 0);
	const void *before = cs_before; // the check is about both together
	cs_drag(-60, 3, 10, true);
	cs_before = before;
}

static void cover_swipe_states(lv_timer_t *timer) {
	static int step, waiting;
	switch (step++) {
	case 0:
		hc_setup(timer);
		break;
	case 1: {
		if (library_scan_running()) {
			step--;
			break;
		}
		char card[400];
		snprintf(card, sizeof(card), "%s", getenv("SONIX_UI_TEST_TRACK"));
		*strrchr(card, '/') = '\0';
		*strrchr(card, '/') = '\0'; // .../card
		const char *paths[3];
		for (int i = 0; i < 3; i++) {
			snprintf(cs_path[i], sizeof(cs_path[i]), "%s/Swipe/%c.flac", card, 'A' + i);
			assert(access(cs_path[i], R_OK) == 0);
			paths[i] = cs_path[i];
		}
		playlist_set_mode(PLAYBACK_MODE_NORMAL);
		device_state_play_list(paths, 3, 1);
		player_refresh_now_playing();
		switch_screen_no_history(music_screen);
		waiting = 0;
		break;
	}
	case 2: { // B playing, the player open, both neighbours' pictures made
		device_state_t s;
		device_state_get(&s);
		if (strcmp(s.current_file, cs_path[1]) || s.status != AUDIO_STATUS_PLAYING) {
			assert(waiting++ < 80);
			step--;
			break;
		}
		if (!cs_art) {
			if (!player_sheet_is_open())
				player_sheet_open(false);
			lv_obj_update_layout(player_screen);
			cs_art = motion_art(player_screen); // graphite_motion.inc
			if (!cs_art) {
				assert(waiting++ < 80);
				step--;
				break;
			}
		}
		if (cs_sides_shown() < 2) {
			assert(waiting++ < 80);
			step--;
			break;
		}
		capture("cover-swipe-ready");
		// Slow: 120 px in 10 moves 16 ms apart, some 750 px/s.
		cs_drag(-120, 10, 16, true);
		cs_sampling(true);
		break;
	}
	case 3:
	case 4:
	case 5:
		break; // the slide, the change, the row home
	case 6:
		cs_sampling(false);
		assert(!strcmp(cs_current(), cs_path[2]));
		assert(lv_obj_get_style_translate_x(cs_art, 0) == 0);
		// The finger moved at some 750 px/s. The old slide left at 1.7 times
		// its mean speed, 360 px over 180 ms: some 3400 px/s.
		cs_check_turn(1, 2200, "slow drag to next");
		cs_check_kept(1, "slow drag to next");
		assert(player_backdrop_generation() && player_backdrop_generation() != cs_ground);
		printf("COVER_SWIPE slow drag to next: the ground is the new record's\n");
		// A flick back: 30 px in 16 ms.
		cs_drag(30, 2, 8, true);
		cs_sampling(true);
		break;
	case 7:
	case 8:
	case 9:
		break;
	case 10:
		cs_sampling(false);
		assert(!strcmp(cs_current(), cs_path[1])); // the flick counted
		cs_check_turn(-1, 4000, "flick to previous");
		cs_check_kept(-1, "flick to previous");
		// Short and slow: 40 px in 5 moves 30 ms apart.
		cs_drag(-40, 5, 30, true);
		cs_sampling(true);
		break;
	case 11:
	case 12:
		break;
	case 13:
		cs_sampling(false);
		assert(!strcmp(cs_current(), cs_path[1]));
		cs_check_home("short slow drag");
		// Two flicks from the first of three, the second on a moving row.
		{
			const char *paths[3] = {cs_path[0], cs_path[1], cs_path[2]};
			device_state_play_list(paths, 3, 0);
			player_refresh_now_playing();
		}
		waiting = 0;
		break;
	case 14:
		if (strcmp(cs_current(), cs_path[0]) || cs_sides_shown() < 2 || lv_obj_get_style_translate_x(cs_art, 0) != 0 || waiting < 4) {
			assert(waiting++ < 80);
			step--;
			break;
		}
		cs_drag(-60, 3, 10, true);
		cs_sampling(true);
		usleep(60000);
		{
			lv_timer_t *second = lv_timer_create(cs_second_flick_cb, 90, NULL);
			lv_timer_set_repeat_count(second, 1);
		}
		break;
	case 15:
	case 16:
	case 17:
		break;
	case 18:
		cs_sampling(false);
		assert(!strcmp(cs_current(), cs_path[2]));
		assert(cs_second_at_x != 0); // the finger did land on a moving row
		cs_check_turn(1, 6000, "two flicks");
		// And a key, from the last one back.
		cs_before = cs_middle();
		cs_sampling(true);
		player_key_prev();
		break;
	case 19:
	case 20:
	case 21:
		break;
	case 22:
		cs_sampling(false);
		assert(!strcmp(cs_current(), cs_path[1]));
		cs_check_turn(-1, 4000, "previous key");
		cs_check_kept(-1, "previous key");
		// A queue of one: a swipe has nowhere to go.
		{
			const char *paths[1] = {cs_path[0]};
			device_state_play_list(paths, 1, 0);
			player_refresh_now_playing();
		}
		waiting = 0;
		break;
	case 23:
		if (strcmp(cs_current(), cs_path[0]) || playlist_count() != 1 ||
		    lv_obj_get_style_translate_x(cs_art, 0) != 0) {
			assert(waiting++ < 80);
			step--;
			break;
		}
		cs_drag(120, 6, 16, false);
		{
			int held = lv_obj_get_style_translate_x(cs_art, 0);
			printf("COVER_SWIPE queue of one: finger 120, row %d\n", held);
			assert(held > 0 && held <= cs_side() / 4); // resistance, not the empty side
			capture("cover-swipe-queue-of-one-held");
			lv_area_t a;
			lv_obj_get_coords(cs_art, &a);
			input((a.x1 + a.x2) / 2 + 120, (a.y1 + a.y2) / 2, false);
		}
		cs_sampling(true);
		break;
	case 24:
	case 25:
	case 26:
		break;
	case 27:
		cs_sampling(false);
		assert(!strcmp(cs_current(), cs_path[0]));
		assert(lv_obj_get_style_translate_x(cs_art, 0) == 0);
		// The mini player tells the same story with the same finger: left is
		// the next record, right the previous. From the middle one of three,
		// so that the two cannot be taken for each other.
		{
			const char *paths[3] = {cs_path[0], cs_path[1], cs_path[2]};
			device_state_play_list(paths, 3, 1);
			player_refresh_now_playing();
			player_sheet_close(false);
		}
		waiting = 0;
		break;
	case 28:
		if (strcmp(cs_current(), cs_path[1]) || !sx_mini_visible()) {
			assert(waiting++ < 40);
			step--;
			break;
		}
		cs_mini_swipe(-120);
		waiting = 0;
		break;
	case 29:
		if (strcmp(cs_current(), cs_path[2])) {
			assert(!strcmp(cs_current(), cs_path[1])); // never the previous one
			assert(waiting++ < 20);
			step--;
			break;
		}
		printf("COVER_SWIPE mini player: left is the next track\n");
		break;
	case 30:
	case 31:
		break; // the card back in its place
	case 32:
		cs_mini_swipe(120);
		waiting = 0;
		break;
	case 33:
		if (strcmp(cs_current(), cs_path[1])) {
			assert(!strcmp(cs_current(), cs_path[2]));
			assert(waiting++ < 20);
			step--;
			break;
		}
		printf("COVER_SWIPE mini player: right is the previous track\n");
		puts("UI_TEST_PASS cover swipe: thrown at the finger's speed, no gap and no jump, the record that went by kept, its "
		     "ground replaced, flick, two flicks, key, short drag home, resistance in a queue of one, mini player left/right");
		fflush(stdout);
		exit(0);
	}
}
