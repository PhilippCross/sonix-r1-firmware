// SONIX_UI_TEST_TILE_EDIT=bench, with SONIX_PERF=3600: what the frames of the
// launcher's edit mode cost -- the step back, a tile carried round the page, the
// row turned to the next page and back, the way out. One "perf:" block a phase;
// the "without flush" numbers are the ones to compare (host ms x 14 is about what
// the player takes, docs/ai-handoff/PERF-1.3.0.md).
#include <math.h>
#include <signal.h>
#include <time.h>

static double bench_now(void) {
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

// The report closes the window before it, so the name is printed ahead of it.
static void bench_report(const char *what) {
	fprintf(stderr, "bench: %s\n", what);
	raise(SIGUSR2);
}

static lv_obj_t *bench_grid(void) {
	grid_entry_t entry;
	assert(main_menu_get_entry(main_menu_at(1), &entry) && entry.label);
	lv_obj_t *name = find_label(main_menu_screen, tr(entry.label));
	if (!name)
		name = find_label(main_menu_screen, entry.label);
	assert(name);
	return lv_obj_get_parent(lv_obj_get_parent(name));
}

static void bench_tick(lv_timer_t *timer) {
	static int tick;
	static lv_area_t from;
	(void)timer;
	tick++;
	if (tick == 1) {
		bench_report("(before)");
	} else if (tick == 5) {
		double at = bench_now();
		assert(tileedit_open());
		fprintf(stderr, "bench: opening call %.2f ms\n", bench_now() - at);
	} else if (tick == 30) {
		bench_report("step back");
	} else if (tick == 60) {
		bench_report("(at rest)");
		lv_obj_get_coords(lv_obj_get_child(bench_grid(), 0), &from);
		input((from.x1 + from.x2) / 2, (from.y1 + from.y2) / 2, true);
	} else if (tick > 60 && tick <= 180) {
		double a = (tick - 60) * 2 * M_PI / 120;
		input((from.x1 + from.x2) / 2 + (int)(105 * (1 - cos(a))), (from.y1 + from.y2) / 2 + (int)(200 * sin(a / 2)), true);
	} else if (tick == 185) {
		bench_report("carry");
		double at = bench_now();
		input((from.x1 + from.x2) / 2, (from.y1 + from.y2) / 2, false);
		fprintf(stderr, "bench: put down call %.2f ms\n", bench_now() - at);
	} else if (tick == 200) {
		bench_report("put down");
		lv_obj_t *pager = lv_obj_get_parent(lv_obj_get_parent(bench_grid()));
		lv_obj_scroll_to_x(pager, lv_obj_get_width(pager), LV_ANIM_ON);
	} else if (tick == 240) {
		lv_obj_t *pager = lv_obj_get_parent(lv_obj_get_parent(bench_grid()));
		lv_obj_scroll_to_x(pager, 0, LV_ANIM_ON);
	} else if (tick == 280) {
		bench_report("pages turned");
		double at = bench_now();
		tileedit_close();
		fprintf(stderr, "bench: closing call %.2f ms\n", bench_now() - at);
	} else if (tick == 310) {
		bench_report("way out");
	} else if (tick == 320) {
		puts("UI_TEST_PASS tile edit bench");
		fflush(stdout);
		exit(0);
	}
}

// SONIX_UI_TEST_TILE_EDIT=look: pictures of the mode on both pages that have it, in
// both looks, a tile in the hand among them; the language and the text size are the
// run's. What is measured: the tiles stay two to a row inside the glass, and come
// back to the size they had.
static void tile_look_check(lv_obj_t *grid, int width, int height) {
	lv_obj_update_layout(grid);
	for (uint32_t i = 0; i < lv_obj_get_child_count(grid); i++) {
		lv_obj_t *tile = lv_obj_get_child(grid, (int32_t)i);
		if (!lv_obj_check_type(tile, &lv_button_class))
			continue;
		lv_area_t a, first;
		lv_obj_get_coords(tile, &a);
		lv_obj_get_coords(lv_obj_get_child(grid, (int32_t)(i & ~1u)), &first);
		assert(lv_area_get_width(&a) == width && lv_area_get_height(&a) == height);
		assert(a.y1 == first.y1 && lv_obj_get_style_transform_scale_x(tile, 0) == 256 && !lv_obj_get_style_shadow_width(tile, 0));
		for (uint32_t c = 0; c < lv_obj_get_child_count(tile); c++) {
			lv_obj_t *child = lv_obj_get_child(tile, (int32_t)c);
			lv_area_t in;
			lv_obj_get_coords(child, &in);
			assert(lv_obj_is_hidden(child) || (in.x1 >= a.x1 && in.x2 <= a.x2 && in.y1 >= a.y1 && in.y2 <= a.y2));
		}
	}
}

static void tile_look_states(lv_timer_t *timer) {
	static int step, round, width, height;
	lv_obj_t *held;
	int held_at;
	static lv_area_t from;
	static const char *const ROUNDS[] = {"extended-dark", "extended-light", "minimal-dark"};
	char name[64];
	lv_obj_t *grid = NULL;
	if (step == 0) {
		hc_setup(timer);
		step++;
		return;
	}
	if (step == 1 && round == 0) {
		if (library_scan_running())
			return;
		lv_timer_set_period(timer, 1000);
		main_menu_reset();
		switch_screen_no_history(main_menu_screen);
	}
	bool music = step >= 8;
	if (step > 1)
		grid = music ? lv_obj_get_parent(lv_obj_get_parent(find_label(music_screen, tr("albums")))) : bench_grid();
	switch (step) {
	case 1:
		theme_set_dark(round != 1);
		gridpage_set_look(round == 2 ? GRID_LOOK_MINIMAL : GRID_LOOK_EXTENDED);
		break;
	case 2:
	case 8:
		width = lv_obj_get_width(lv_obj_get_child(grid, 0));
		height = lv_obj_get_height(lv_obj_get_child(grid, 0));
		snprintf(name, sizeof(name), "tiles-%s-%s-rest", music ? "music" : "home", ROUNDS[round]);
		capture(name);
		assert(tileedit_open());
		break;
	case 3:
	case 9:
		tile_look_check(grid, width * (256 + TILE_EDIT_SCALE) / 512, height * TILE_EDIT_SCALE / 256);
		snprintf(name, sizeof(name), "tiles-%s-%s-mode", music ? "music" : "home", ROUNDS[round]);
		capture(name);
		break;
	case 4:
		lv_obj_get_coords(lv_obj_get_child(grid, 0), &from);
		input((from.x1 + from.x2) / 2, (from.y1 + from.y2) / 2, true);
		input((from.x1 + from.x2) / 2 + 60, (from.y1 + from.y2) / 2 + 60, true);
		input((from.x1 + from.x2) / 2 + 150, (from.y1 + from.y2) / 2 + 130, true);
		break;
	case 5:
		snprintf(name, sizeof(name), "tiles-home-%s-carry", ROUNDS[round]);
		capture(name);
		input((from.x1 + from.x2) / 2, (from.y1 + from.y2) / 2, true);
		input((from.x1 + from.x2) / 2, (from.y1 + from.y2) / 2, false);
		break;
	case 6:
		tile_look_check(grid, width * (256 + TILE_EDIT_SCALE) / 512, height * TILE_EDIT_SCALE / 256);
		tileedit_close();
		break;
	case 7:
		tile_look_check(grid, width, height);
		switch_screen_no_history(music_screen);
		break;
	case 10: // the page left with a tile in the hand
		// The list has gone down to the way out: the first tile that is in sight.
		held_at = -1;
		do {
			held = lv_obj_get_child(grid, ++held_at);
			lv_obj_get_coords(held, &from);
		} while (from.y1 < SX_BODY_TOP);
		input((from.x1 + from.x2) / 2, (from.y1 + from.y2) / 2, true);
		input((from.x1 + from.x2) / 2 - 60, (from.y1 + from.y2) / 2 + 60, true);
		input((from.x1 + from.x2) / 2 - 100, (from.y1 + from.y2) / 2 + 160, true);
		assert(lv_obj_get_parent(held) == music_screen);
		tileedit_leave(music_screen);
		assert(lv_obj_get_child(grid, held_at) == held);
		input(0, 0, false);
		tile_look_check(grid, width, height);
		switch_screen_no_history(main_menu_screen);
		if (++round < 3) {
			step = 1;
			return;
		}
		puts("UI_TEST_PASS tile edit look");
		fflush(stdout);
		exit(0);
	}
	step++;
}

static void tile_bench_states(void) {
	static int step;
	if (step++ == 0) {
		gui_init_rest();
		pointer = lv_indev_create();
		lv_indev_set_type(pointer, LV_INDEV_TYPE_POINTER);
		lv_indev_set_read_cb(pointer, read_pointer);
		main_menu_reset();
		switch_screen_no_history(main_menu_screen);
	} else if (step == 4)
		perfstat_ignore_timer(lv_timer_create(bench_tick, 16, NULL));
}
