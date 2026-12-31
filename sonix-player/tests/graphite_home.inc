// The launcher's tiles: what a restart brings back, what can be put back once it
// is taken off, and the rearranging mode from its opening to its end.
static lv_obj_t *home_tile(home_item_t item) {
	grid_entry_t entry;
	if (!main_menu_get_entry(item, &entry))
		return NULL;
	lv_obj_t *label = find_label(main_menu_screen, tr(entry.label));
	return label ? lv_obj_get_parent(label) : NULL;
}

// Where an object is drawn, which for a tile stepped back is not where it is laid.
static lv_area_t home_drawn(lv_obj_t *obj) {
	lv_area_t area;
	lv_obj_get_coords(obj, &area);
	lv_obj_get_transformed_area(obj, &area, LV_OBJ_POINT_TRANSFORM_FLAG_RECURSIVE);
	return area;
}

static void home_middle(lv_obj_t *obj, int *x, int *y) {
	assert(obj);
	lv_area_t area = home_drawn(obj);
	*x = (area.x1 + area.x2) / 2;
	*y = (area.y1 + area.y2) / 2;
}

static void home_click(lv_obj_t *obj) {
	int x, y;
	home_middle(obj, &x, &y);
	input(x, y, true);
	input(x, y, false);
}

static lv_obj_t *home_layer_label(const char *key) {
	lv_obj_t *label = find_label(lv_layer_top(), tr(key));
	return visible(label) ? label : NULL;
}

static lv_obj_t *home_pager(void) { return lv_obj_get_child(main_menu_screen, 0); }
static int home_page(void) { return lv_obj_get_scroll_x(home_pager()) / lv_obj_get_width(home_pager()); }
static void home_go(int page) { lv_obj_scroll_to_x(home_pager(), page * lv_obj_get_width(home_pager()), LV_ANIM_OFF); }

// The dots that can be seen, and which of them says it is the open page.
static int home_dots(int *open) {
	int n = 0;
	*open = -1;
	for (uint32_t i = 1; i < lv_obj_get_child_count(main_menu_screen); i++) {
		lv_obj_t *dot = lv_obj_get_child(main_menu_screen, (int)i);
		if (lv_obj_get_width(dot) != 8 || lv_obj_get_height(dot) != 8 || lv_obj_is_hidden(dot))
			continue;
		if (lv_color_eq(lv_obj_get_style_bg_color(dot, 0), sx_pal()->accent))
			*open = n;
		n++;
	}
	return n;
}

// Neither button of the mode may lie on a tile of the page in front.
static void home_buttons_clear(void) {
	const lv_image_dsc_t *glyphs[] = {&icon_check, &icon_plus};
	for (int b = 0; b < 2; b++) {
		lv_obj_t *mark = find_visible_image(main_menu_screen, glyphs[b]);
		assert(mark);
		lv_area_t button = home_drawn(lv_obj_get_parent(mark));
		for (int p = 0; p < (main_menu_count() + 5) / 6; p++) {
			lv_obj_t *grid = lv_obj_get_child(lv_obj_get_child(home_pager(), p), 0);
			for (uint32_t i = 0; i < lv_obj_get_child_count(grid); i++) {
				lv_area_t tile = home_drawn(lv_obj_get_child(grid, (int)i));
				assert(button.y1 > tile.y2 || button.y2 < tile.y1);
			}
		}
		lv_area_t glass;
		lv_obj_get_coords(main_menu_screen, &glass);
		assert(button.y2 < glass.y2 - sx_frame_slot_height());
	}
}

static void home_restart(void) { main_menu_reload(); }

// Said and counted rather than stopped at, so one run names every one of them.
static int home_failed;
#define HOME_CHECK(ok, what) ((ok) ? (void)0 : (void)(home_failed++, printf("Check failed: %s:%d %s: %s\n", __FILE__, __LINE__, #ok, what)))

static void home_states(lv_timer_t *timer) {
	static int step, x, y, wait;
	static int full_height;
	static uint32_t since;
	static home_item_t carried;
	int open;
	lv_timer_set_period(timer, 600);
	switch (step++) {
	case 0:
		gui_init_rest();
		pointer = lv_indev_create();
		lv_indev_set_type(pointer, LV_INDEV_TYPE_POINTER);
		lv_indev_set_read_cb(pointer, read_pointer);
		lv_indev_set_mode(pointer, LV_INDEV_MODE_EVENT);
		main_menu_pointer(pointer);
		theme_set_dark(false);
		main_menu_reset();
		switch_screen_no_history(main_menu_screen);
		return;
	case 1: {
		// Taken off is off, restart or no restart; and it can be put back.
		int all = main_menu_count();
		assert(all >= 11 && all <= HOME_TILE_LIMIT);
		main_menu_hide(HOME_EBOOKS);
		main_menu_hide(HOME_STREAMING);
		home_restart();
		assert(main_menu_count() == all - 2 && !main_menu_contains(HOME_EBOOKS) && !main_menu_contains(HOME_STREAMING));
		assert(main_menu_move(HOME_STREAMING, 1));
		home_restart();
		assert(main_menu_count() == all - 1 && main_menu_at(1) == HOME_STREAMING && !main_menu_contains(HOME_EBOOKS));
		assert(!main_menu_move(HOME_SEARCH, 0)); // the page beside the tiles is not one of them

		// A row saved before the player had its tools: they join it, once.
		config_set("home", "tiles", "unknown,music,music,music_albums,search,files,continue_book,settings");
		config_set("home", "tiles_more", "");
		config_set("home", "tiles_rest", "");
		config_set("home", "tiles_hidden", "");
		home_restart();
		assert(main_menu_at(0) == HOME_MUSIC && main_menu_at(1) == HOME_MUSIC_ALBUMS && main_menu_at(2) == HOME_FILES);
		assert(!main_menu_contains(HOME_SEARCH) && main_menu_contains(HOME_EBOOKS));

		// The longest names there are, as many as fit and no more, and every one of them kept.
		static const home_item_t long_names[] = {HOME_MUSIC_ALBUM_ARTISTS, HOME_MUSIC_RECENT_PLAYED, HOME_MUSIC_MOST_PLAYED, HOME_MUSIC_RECENT_ADDED, HOME_MUSIC_FAVOURITES, HOME_MUSIC_PLAYLISTS, HOME_MUSIC_ARTISTS, HOME_MUSIC_ALBUMS, HOME_MUSIC_GENRES, HOME_MUSIC_BROWSE, HOME_MUSIC_YEARS, HOME_MUSIC_ALL, HOME_CONTINUE_BOOK, HOME_YANDEX_LIKED, HOME_YANDEX_WAVE, HOME_AUDIOBOOKS, HOME_STREAMING, HOME_ZVUK_WAVE, HOME_NETWORKS, HOME_SETTINGS, HOME_PODCASTS, HOME_SUBSONIC};
		main_menu_reset();
		while (main_menu_count())
			main_menu_hide(main_menu_at(0));
		for (unsigned i = 0; i < sizeof(long_names) / sizeof(long_names[0]); i++)
			assert(main_menu_move(long_names[i], 0) == main_menu_available(long_names[i]));
		int refused = 0;
		for (int i = 0; i < HOME_ITEM_COUNT; i++) {
			home_item_t item = (home_item_t)i;
			if (item == HOME_SEARCH || !main_menu_available(item) || main_menu_contains(item))
				continue;
			bool room = main_menu_count() < HOME_TILE_LIMIT;
			assert(main_menu_move(item, 0) == room);
			refused += !room;
		}
		assert(main_menu_count() == HOME_TILE_LIMIT && refused);
		home_item_t row[HOME_TILE_LIMIT];
		for (int i = 0; i < HOME_TILE_LIMIT; i++)
			row[i] = main_menu_at(i);
		for (int again = 0; again < 2; again++) {
			home_restart();
			assert(main_menu_count() == HOME_TILE_LIMIT);
			for (int i = 0; i < HOME_TILE_LIMIT; i++)
				assert(main_menu_at(i) == row[i]);
			assert(main_menu_move(row[0], 0)); // written down once more
		}
		// A place falling free is not taken by what waits in the "add" list.
		main_menu_hide(row[3]);
		home_restart();
		assert(main_menu_count() == HOME_TILE_LIMIT - 1);
		main_menu_reset();
		main_menu_hide(HOME_DAC);
		main_menu_hide(HOME_EBOOKS);
		hometiles_add_sheet();
		return;
	}
	case 2:
		// Two tools are off and nothing else of the player's own: that kind is
		// offered and the sections, which are all in place, are not.
		assert(home_layer_label("hometiles_tools") && !home_layer_label("hometiles_basic"));
		home_click(home_layer_label("hometiles_tools"));
		return;
	case 3:
		assert(home_layer_label("home_dac_tile") && home_layer_label("books"));
		capture("home-add-tools");
		home_click(home_layer_label("books"));
		return;
	case 4: {
		// It is there, the row has turned to it, and a line says so.
		assert(main_menu_contains(HOME_EBOOKS) && home_page() == (main_menu_count() - 1) / 6);
		char text[256];
		snprintf(text, sizeof(text), tr("hometiles_added"), tr("books"));
		assert(visible(find_label(lv_layer_top(), text)));
		capture("home-added");
		main_menu_reset();
		assert(home_page() == 0);
		since = lv_tick_get();
		lv_obj_update_layout(main_menu_screen);
		full_height = lv_obj_get_height(home_tile(HOME_MUSIC));
		assert(tileedit_open());
		lv_timer_set_period(timer, 5);
		return;
	}
	case 5:
		// The step back is seen from its first frames on.
		if (lv_obj_get_height(home_tile(HOME_MUSIC)) >= full_height) {
			assert(lv_tick_get() - since < 120);
			step--;
			lv_timer_set_period(timer, 5);
			return;
		}
		return;
	case 6:
		assert(tileedit_active() && tileedit_scale() == TILE_EDIT_SCALE && home_dots(&open) == 0);
		home_buttons_clear();
		capture("home-mode");
		// Onto the next page and down on the very cell the tile was lifted from.
		carried = main_menu_at(0);
		home_middle(home_tile(carried), &x, &y);
		input(x, y, true);
		input(x + 30, y, true);
		input(465, y, true);
		wait = 0;
		lv_timer_set_period(timer, 60);
		return;
	case 7:
		input(465, y, true);
		if (home_page() < 1) {
			assert(++wait < 50);
			step--;
			lv_timer_set_period(timer, 60);
		}
		return;
	case 8:
		input(300, y, true);
		input(x, y, true);
		capture("home-carry-next-page");
		input(x, y, false);
		assert(main_menu_at(6) == carried && main_menu_at(0) != carried);
		home_restart();
		assert(main_menu_at(6) == carried);
		return;
	case 9:
		// Put down where it was, on the page it was on, it stays there.
		home_go(0);
		carried = main_menu_at(1);
		home_middle(home_tile(carried), &x, &y);
		input(x, y, true);
		input(x + 40, y + 40, true);
		input(x + 3, y, true);
		input(x + 3, y, false);
		assert(main_menu_at(1) == carried);
		return;
	case 10: {
		// The minus: a fingertip's worth of it, said aloud, and undone.
		lv_obj_t *tile = home_tile(main_menu_at(1));
		lv_area_t face = home_drawn(tile), badge = home_drawn(lv_obj_get_child(tile, -1));
		assert(lv_area_get_width(&badge) >= 28 && badge.x2 <= face.x2 && badge.y1 >= face.y1);
		carried = main_menu_at(1);
		x = badge.x1 - 12;
		y = badge.y2 + 10;
		input(x, y, true);
		input(x, y, false);
		assert(!main_menu_contains(carried) && tileedit_active());
		return;
	}
	case 11: {
		assert(home_layer_label("sx_undo"));
		lv_area_t line, out;
		lv_obj_get_coords(lv_obj_get_parent(lv_obj_get_parent(home_layer_label("sx_undo"))), &line);
		lv_obj_get_coords(lv_obj_get_parent(find_visible_image(main_menu_screen, &icon_check)), &out);
		assert(line.y1 > out.y2);
		capture("home-mode-undo");
		home_click(home_layer_label("sx_undo"));
		return;
	}
	case 12: {
		assert(main_menu_at(1) == carried);
		// The plus is a way out too: the dots are back and nothing is lifted.
		lv_obj_t *plus = find_visible_image(main_menu_screen, &icon_plus);
		assert(plus);
		home_click(lv_obj_get_parent(plus));
		return;
	}
	case 13:
		assert(!tileedit_active() && sx_sheet_is_open());
		sx_sheet_close();
		assert(home_dots(&open) == (main_menu_count() + 5) / 6 && open == home_page());
		assert(lv_obj_get_style_shadow_width(home_tile(HOME_MUSIC), 0) == 0);
		// Opened over the short last page, the buttons already stand where the
		// tiles of a full one end.
		for (home_item_t more = HOME_MUSIC_ALBUMS; main_menu_count() <= 12; more++) // two pages would be all
			if (!main_menu_contains(more))
				assert(main_menu_move(more, main_menu_count()));
		home_go(2);
		return;
	case 14:
		assert(tileedit_open());
		return;
	case 15:
		home_buttons_clear();
		home_go(0);
		return;
	case 16:
		home_buttons_clear();
		capture("home-mode-from-last-page");
		tileedit_close();
		return;
	case 17:
		assert(home_dots(&open) == 3 && open == 0);
		// The dot turns with the row, at the halfway mark, not when it stops.
		input(400, 300, true);
		input(370, 300, true);
		input(330, 300, true);
		input(120, 300, true);
		assert(lv_obj_get_scroll_x(home_pager()) > lv_obj_get_width(home_pager()) / 2);
		home_dots(&open);
		assert(open == 1);
		input(120, 300, false);
		return;
	case 18:
		// A step back from a section finds the page its tile stands on...
		assert(home_page() == 1);
		switch_screen(settings_screen);
		return;
	case 19:
		back_btn_cb(NULL);
		return;
	case 20:
		assert(lv_screen_active() == main_menu_screen && home_page() == 1);
		home_dots(&open);
		assert(open == 1);
		switch_screen(settings_screen);
		return;
	case 21:
		// ... and asking for Home itself finds the first one.
		switch_screen(main_menu_screen);
		return;
	case 22:
		assert(home_page() == 0);
		home_dots(&open);
		assert(open == 0);
		// The empty glass of the last page, held.
		home_go(2);
		return;
	case 23:
		input(240, 560, true);
		lv_timer_set_period(timer, 700);
		return;
	case 24:
		input(240, 560, true);
		input(240, 560, false);
		assert(tileedit_active() && !sx_sheet_is_open());
		tileedit_close();
		return;
	case 25:
		// The book's tile ends its list as the others do.
		home_go(0);
		bookresume_menu();
		return;
	case 26:
		assert(home_layer_label("home_rearrange") && home_layer_label("hometiles_remove"));
		capture("home-book-menu");
		home_click(home_layer_label("hometiles_remove"));
		return;
	case 27:
		assert(!main_menu_contains(HOME_CONTINUE_BOOK) && home_layer_label("sx_undo"));
		home_click(home_layer_label("sx_undo"));
		return;
	case 28:
		assert(main_menu_contains(HOME_CONTINUE_BOOK));
		main_menu_open_settings();
		return;
	case 29:
		assert(lv_screen_active() == hometiles_screen && find_label(hometiles_screen, tr("hometiles_reset")));
		capture("home-settings");
		main_menu_hide(HOME_MUSIC);
		hometiles_refresh();
		main_menu_ask_reset();
		return;
	case 30:
		capture("home-reset-asked");
		home_click(spoken_exact_label(lv_layer_top(), tr("hometiles_reset_ok")));
		return;
	case 31:
		assert(main_menu_at(0) == HOME_MUSIC && !lv_obj_is_hidden(lv_obj_get_parent(find_label(hometiles_screen, tr("music")))));
		switch_screen(main_menu_screen);
		return;
	case 32:
		// The last tile goes in the mode: the mode goes with it, and the page
		// says how to get tiles back.
		while (main_menu_count() > 1)
			main_menu_hide(main_menu_at(0));
		assert(tileedit_open());
		return;
	case 33: {
		lv_obj_t *tile = home_tile(main_menu_at(0));
		assert(tile);
		home_click(lv_obj_get_child(tile, -1));
		return;
	}
	case 34:
		assert(main_menu_count() == 0 && !tileedit_active() && !tileedit_open());
		assert(visible(find_label(main_menu_screen, tr("home_empty"))));
		capture("home-empty");
		home_restart();
		assert(main_menu_count() == 0 && visible(find_label(main_menu_screen, tr("home_empty"))));
		home_click(lv_obj_get_parent(find_label(main_menu_screen, tr("hometiles_add"))));
		return;
	case 35:
		assert(home_layer_label("hometiles_basic"));
		sx_sheet_close();
		return;
	case 36:
		home_click(lv_obj_get_parent(find_label(main_menu_screen, tr("hometiles_reset"))));
		return;
	case 37:
		assert(main_menu_count() >= 11 && !visible(find_label(main_menu_screen, tr("home_empty"))));
		assert(home_page() == 0 && home_dots(&open) == (main_menu_count() + 5) / 6 && open == 0);
		capture("home-restored");
		// Whatever was taken off before the reset is back with it: there is
		// nothing left for the line's "Undo" to put back, and pressing it used
		// to pull a tile out of its place.
		HOME_CHECK(!home_layer_label("sx_undo"), "Undo is still offered after a reset");
		sx_toast_dismiss();
		// The held tile's own list, by finger.
		home_middle(home_tile(HOME_NETWORKS), &x, &y);
		input(x, y, true);
		lv_timer_set_period(timer, 900);
		return;
	case 38:
		input(x, y, false);
		assert(sx_sheet_is_open() && home_layer_label("home_rearrange") && home_layer_label("hometiles_remove"));
		return;
	case 39:
		capture("home-tile-menu");
		carried = main_menu_at(2);
		assert(carried == HOME_NETWORKS);
		home_click(home_layer_label("hometiles_remove"));
		return;
	case 40:
		assert(!main_menu_contains(HOME_NETWORKS) && home_layer_label("sx_undo"));
		home_click(home_layer_label("sx_undo"));
		assert(main_menu_at(2) == HOME_NETWORKS);
		return;
	case 41:
		// The only tile of the last page: the page goes with it, and comes back
		// into view with it.
		while (main_menu_count() > 13)
			main_menu_hide(main_menu_at(0));
		for (home_item_t more = HOME_MUSIC_ALBUMS; main_menu_count() <= 12; more++)
			if (!main_menu_contains(more))
				assert(main_menu_move(more, main_menu_count()));
		assert(main_menu_count() == 13);
		home_go(2);
		return;
	case 42:
		carried = main_menu_at(12);
		assert(home_page() == 2);
		main_menu_take_off(carried);
		return;
	case 43:
		assert(home_page() == 1 && home_dots(&open) == 2 && home_layer_label("sx_undo"));
		home_click(home_layer_label("sx_undo"));
		assert(main_menu_at(12) == carried);
		return;
	case 44:
		HOME_CHECK(home_page() == 2, "the tile put back is on a page nobody was turned to");
		// Taken off on the launcher, put back from the line while the settings'
		// own list is on the glass.
		main_menu_reset();
		main_menu_take_off(HOME_MUSIC);
		main_menu_open_settings();
		return;
	case 45:
		assert(lv_screen_active() == hometiles_screen && !visible(find_label(hometiles_screen, tr("music"))) && home_layer_label("sx_undo"));
		home_click(home_layer_label("sx_undo"));
		return;
	case 46:
		assert(main_menu_at(0) == HOME_MUSIC);
		HOME_CHECK(visible(find_label(hometiles_screen, tr("music"))), "the settings' list does not show the tile put back");
		// The row's menu and its last line, by finger.
		hometiles_refresh();
		home_click(find_label(hometiles_screen, tr("streaming")));
		return;
	case 47:
		assert(sx_sheet_is_open());
		capture("home-row-menu");
		home_click(home_layer_label("hometiles_remove"));
		return;
	case 48:
		assert(!main_menu_contains(HOME_STREAMING) && home_layer_label("sx_undo"));
		home_click(home_layer_label("sx_undo"));
		return;
	case 49:
		assert(main_menu_at(1) == HOME_STREAMING && visible(find_label(hometiles_screen, tr("streaming"))));
		switch_screen(main_menu_screen);
		return;
	case 50: {
		// Every tile there is wears on the launcher the name it was added under,
		// and a glyph of the launcher's size.
		for (int i = 0; i < HOME_ITEM_COUNT; i++) {
			grid_entry_t entry;
			if (i == HOME_SEARCH || !main_menu_available((home_item_t)i) || !main_menu_get_entry((home_item_t)i, &entry))
				continue;
			HOME_CHECK(!strcmp(tr(entry.label), tr(main_menu_tag((home_item_t)i))), tr(entry.label));
			HOME_CHECK(entry.icon->header.w == icon_menu_music_tile.header.w, tr(entry.label));
		}
		// A launcher that is full: the plus says so and leaves the hand in the
		// mode, where a tile can be taken off to make the room.
		for (int i = 0; i < HOME_ITEM_COUNT && main_menu_count() < HOME_TILE_LIMIT; i++)
			if (i != HOME_SEARCH && main_menu_available((home_item_t)i) && !main_menu_contains((home_item_t)i))
				assert(main_menu_move((home_item_t)i, main_menu_count()));
		assert(main_menu_count() == HOME_TILE_LIMIT && tileedit_open());
		return;
	}
	case 51:
		home_click(lv_obj_get_parent(find_visible_image(main_menu_screen, &icon_plus)));
		return;
	case 52:
		assert(!sx_sheet_is_open() && visible(find_label(lv_layer_top(), tr("hometiles_full"))));
		capture("home-full");
		HOME_CHECK(tileedit_active(), "the plus of a full launcher shuts the mode");
		tileedit_close();
		return;
	case 53: // the last page of a full launcher is there to be turned to
		assert(home_dots(&open) == 4);
		home_go(3);
		return;
	case 54:
		assert(home_page() == 3 && home_dots(&open) == 4 && open == 3);
		capture("home-fourth-page");
		return;
	case 55: {
		// Any number of tiles put on, taken off and moved, in no order: the glass
		// shows what the list says, the list has nothing twice, and a restart
		// changes none of it.
		uint32_t seed = 20261226;
		for (int round = 0; round < 300; round++) {
			seed = seed * 1103515245u + 12345u;
			home_item_t item = (home_item_t)((seed >> 16) % HOME_ITEM_COUNT);
			int at = (int)((seed >> 8) % (HOME_TILE_LIMIT + 1)), was = main_menu_count();
			bool on = main_menu_contains(item), can = item != HOME_SEARCH && main_menu_available(item);
			if (on && (seed >> 28) < 9) {
				main_menu_hide(item);
				assert(main_menu_count() == was - 1 && !main_menu_contains(item));
			} else {
				bool moved = main_menu_move(item, at);
				assert(moved == (can && (on || was < HOME_TILE_LIMIT)));
				assert(main_menu_count() == was + (moved && !on));
			}
			home_item_t row[HOME_TILE_LIMIT];
			int n = main_menu_count();
			assert(n <= HOME_TILE_LIMIT);
			for (int i = 0; i < n; i++) {
				row[i] = main_menu_at(i);
				for (int j = 0; j < i; j++)
					assert(row[j] != row[i]);
			}
			if (round % 5 == 0)
				home_restart();
			assert(main_menu_count() == n);
			int drawn = 0;
			for (int page = 0; page < HOME_TILE_LIMIT / HOME_CUSTOM_SLOTS; page++) {
				lv_obj_t *box = lv_obj_get_child(home_pager(), page), *grid = lv_obj_get_child(box, 0);
				if (lv_obj_is_hidden(box))
					continue;
				for (uint32_t i = 0; i < lv_obj_get_child_count(grid); i++, drawn++) {
					grid_entry_t entry;
					assert(drawn < n && main_menu_at(drawn) == row[drawn] && main_menu_get_entry(row[drawn], &entry));
					assert(lv_image_get_src(lv_obj_get_child(lv_obj_get_child(grid, (int)i), 0)) == (gridpage_look() == GRID_LOOK_EXTENDED ? sx_glyph_normal(entry.icon) : entry.icon));
				}
			}
			assert(drawn == n);
		}
		main_menu_reset();
		if (home_failed)
			abort();
		puts("UI_TEST_PASS home: restart, limit, kinds, carry across pages, undo, dots, way back, empty launcher");
		fflush(stdout);
		exit(0);
	}
	}
}
