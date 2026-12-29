// SONIX_UI_TEST_SERVICES: every page of every streaming service, signed in to the
// stand-ins of tools/, read by the rules the settings are read by (settings_audit)
// and held to what the rest of the player looks like. =all takes pictures.
//
// Each service's first page, whatever each card on it opens, the menu of the
// first row there and what that row opens in its turn. SONIX_UI_TEST_SERVICE=tidal
// walks that one alone.
#include "src/system/streaming/qobuz.h"
#include "src/system/streaming/subsonic.h"
#include "src/system/streaming/tidal.h"

static lv_obj_t *services_cards[64];
static int services_card_count;

// The cards of a column that open something: what has a chevron, on top to bottom.
static void services_find_cards(lv_obj_t *screen) {
	settings_row_count = 0;
	settings_rows_of(screen);
	services_card_count = 0;
	for (int i = 0; i < settings_row_count && services_card_count < 64; i++)
		if (settings_rows[i])
			services_cards[services_card_count++] = settings_rows[i];
}

// The first row of the list in front, by the part of it that takes the finger.
static lv_obj_t *services_first_row(lv_obj_t *obj) {
	if (lv_obj_is_hidden(obj))
		return NULL;
	lv_area_t area;
	lv_obj_get_coords(obj, &area);
	int height = lv_area_get_height(&area);
	lv_obj_t *row = lv_obj_get_parent(obj);
	// The sliding part of an sx_row: as large as the row it lies in, over the
	// strip that a swipe uncovers.
	if (lv_obj_is_clickable(obj) && row && lv_obj_get_child_count(row) == 2 && lv_obj_get_child(row, 1) == obj &&
		lv_area_get_width(&area) > 300 && height >= 60 && height <= 120 && lv_obj_get_width(row) == lv_area_get_width(&area) && area.y1 >= SX_BODY_TOP - 4)
		return obj;
	for (uint32_t i = 0; i < lv_obj_get_child_count(obj); i++) {
		lv_obj_t *found = services_first_row(lv_obj_get_child(obj, (int)i));
		if (found)
			return found;
	}
	return NULL;
}

// What the frame draws over the page's top while a list is scrolled (the band
// its rows dissolve in) hides nothing that takes a finger: the filters and the
// buttons between the header and the rows stay where they are.
static void services_covered(lv_obj_t *obj, const lv_area_t *band, const lv_obj_t *list) {
	if (obj == list || lv_obj_is_hidden(obj))
		return;
	lv_area_t area;
	lv_obj_get_coords(obj, &area);
	if (lv_obj_check_type(obj, &lv_button_class) && area.y1 <= band->y2 && area.y2 >= band->y1)
		settings_fault("a button under the band of the scrolled list", "", "");
	for (uint32_t i = 0; i < lv_obj_get_child_count(obj); i++)
		services_covered(lv_obj_get_child(obj, (int)i), band, list);
}

// The bar that says where the list stands is in the margin beside the rows, as
// in the library, and not over what is written at their ends.
static void services_check_bar(lv_obj_t *list) {
	if (lv_obj_get_scrollbar_mode(list) == LV_SCROLLBAR_MODE_OFF)
		return;
	lv_obj_t *row = services_first_row(list);
	int width = lv_obj_get_style_width(list, LV_PART_SCROLLBAR);
	if (!row || width <= 0)
		return;
	lv_area_t rows, view;
	lv_obj_get_coords(row, &rows);
	lv_obj_get_coords(list, &view);
	int bar = view.x2 - lv_obj_get_style_pad_right(list, LV_PART_SCROLLBAR) - width + 1;
	printf("services: rows end at %d, the bar is at %d..%d\n", (int)rows.x2, bar, bar + width - 1);
	if (bar <= rows.x2)
		settings_fault("the scrollbar lies on the rows", "", "");
}

static void services_check_scrolled(lv_obj_t *front, lv_obj_t *list) {
	int bands = 0;
	lv_area_t top, band;
	lv_obj_get_coords(list, &top);
	for (uint32_t i = 0; i < lv_obj_get_child_count(front); i++) {
		lv_obj_t *part = lv_obj_get_child(front, (int)i);
		if (!lv_obj_is_floating(part) || lv_obj_is_clickable(part) || lv_obj_is_hidden(part) || lv_obj_get_width(part) < 400)
			continue;
		lv_obj_get_coords(part, &band);
		if (band.y2 <= band.y1 || band.y1 > 400)
			continue;
		bands++;
		services_covered(front, &band, list);
		if (band.y1 != top.y1)
			settings_fault("the band is not where the rows are cut", "", "");
	}
	if (!bands)
		settings_fault("no band over the scrolled list", "", "");
}

static void services_look(const char *name) {
	lv_obj_t *front = player_sheet_is_open() ? player_screen : lv_screen_active();
	settings_where = name;
	settings_audit(front);
	settings_audit_over();
	if (strcmp(getenv("SONIX_UI_TEST_SERVICES"), "all") == 0)
		settings_pictures(front, name);
}

static void services_states(lv_timer_t *timer) {
	static const struct {
		const char *name;
		lv_obj_t **home;
	} SERVICES[] = {{"yandex", &yandex_screen}, {"zvuk", &zvuk_screen}, {"tidal", &tidal_screen}, {"qobuz", &qobuz_screen}, {"subsonic", &subsonic_screen}, {"podcasts", &podcast_screen}, {"radio", &radiopage_screen}};
	const int count = (int)(sizeof(SERVICES) / sizeof(SERVICES[0]));
	static int step, service, card, phase, waiting;
	static lv_obj_t *scrolled;
	static bool hold;
	static char name[64];
	switch (step) {
	case 0: {
		hc_setup(timer);
		char message[256];
		assert(zvuk_sign_in("a1b2c3d4e5f60718293a4b5c6d7e8f90", message, sizeof(message)) == CARDIMPORT_OK);
		step++;
		return;
	}
	case 1:
		if (library_scan_running())
			return;
		step++;
		return;
	case 2: // a service's first page
		while (service < count && getenv("SONIX_UI_TEST_SERVICE") && strcmp(getenv("SONIX_UI_TEST_SERVICE"), SERVICES[service].name) != 0)
			service++;
		if (service == count) {
			printf("UI_TEST_%s services: %d faults\n", settings_faults ? "FAIL" : "PASS", settings_faults);
			fflush(stdout);
			assert(!settings_faults);
			exit(0);
		}
		switch_screen_no_history(*SERVICES[service].home);
		card = -1;
		waiting = 0;
		step++;
		return;
	case 3: // read it, then go on to the next card of it
		if (++waiting < 5)
			return;
		waiting = 0;
		if (card < 0) {
			snprintf(name, sizeof(name), "svc-%s", SERVICES[service].name);
			printf("services: %s\n", name);
			services_look(name);
			card = 0;
		}
		services_find_cards(lv_screen_active());
		if (card >= services_card_count) {
			step = 6;
			return;
		}
		lv_obj_send_event(services_cards[card], LV_EVENT_CLICKED, NULL);
		phase = 0;
		step++;
		return;
	case 4: { // what it opened, the menu of the first row, what the first row opens
		if (++waiting < 8)
			return;
		waiting = 0;
		static const char *const PARTS[] = {"", "-menu", "-row", "-row-menu"};
		snprintf(name, sizeof(name), "svc-%s-%d%s", SERVICES[service].name, card, PARTS[phase]);
		printf("services: %s\n", name);
		fflush(stdout);
		services_look(name);
		sx_sheet_close();
		sx_toast_dismiss();
		scrolled = player_sheet_is_open() || lv_screen_active() == *SERVICES[service].home ? NULL : settings_scroller(lv_screen_active());
		if (scrolled && lv_obj_get_scroll_bottom(scrolled) >= 100)
			lv_obj_scroll_by(scrolled, 0, -100, LV_ANIM_OFF);
		else
			scrolled = NULL;
		step = 13;
		return;
	}
	case 13: { // the same list, scrolled; then the row
		if (scrolled) {
			if (++waiting < 4)
				return;
			waiting = 0;
			services_check_scrolled(lv_screen_active(), scrolled);
			services_check_bar(scrolled);
			if (strcmp(getenv("SONIX_UI_TEST_SERVICES"), "all") == 0 && phase == 0) {
				strncat(name, "-scrolled", sizeof(name) - strlen(name) - 1);
				capture(name);
			}
			lv_obj_scroll_to_y(scrolled, 0, LV_ANIM_OFF);
		}
		lv_obj_t *row = player_sheet_is_open() || lv_screen_active() == *SERVICES[service].home ? NULL : services_first_row(lv_screen_active());
		if (row && phase < 3) {
			step = 12;
			return;
		}
		if (player_sheet_is_open())
			player_sheet_close(false);
		audio_stop();
		card++;
		switch_screen_no_history(*SERVICES[service].home);
		step = 3;
		return;
	}
	case 12: { // the sheet that was over the list is gone by now
		if (++waiting < 6)
			return;
		waiting = 0;
		lv_obj_t *row = services_first_row(lv_screen_active());
		assert(row);
		lv_obj_update_layout(row);
		lv_area_t area;
		lv_obj_get_coords(row, &area);
		hold = phase != 1;
		input((area.x1 + area.x2) / 2, (area.y1 + area.y2) / 2, true);
		phase++;
		step = 5;
		return;
	}
	case 5: // the finger on the row, for a tap or for a hold
		if (++waiting < (hold ? 4 : 1))
			return;
		waiting = 0;
		input(point.x, point.y, false);
		step = 4;
		return;
	case 6: { // the service's own search, by the glyph on its first page or by the card
		if (++waiting < 4)
			return;
		waiting = 0;
		lv_obj_t *glyph = find_visible_image(lv_screen_active(), &icon_search);
		if (glyph)
			lv_obj_send_event(settings_row_of(glyph), LV_EVENT_CLICKED, NULL);
		else
			printf("services: %s has no search button in its header\n", SERVICES[service].name);
		step++;
		return;
	}
	case 7:
		if (++waiting < 4)
			return;
		waiting = 0;
		if (lv_screen_active() != *SERVICES[service].home) {
			snprintf(name, sizeof(name), "svc-%s-search", SERVICES[service].name);
			services_look(name);
			lv_obj_t *field = find_field(lv_screen_active());
			if (field) {
				lv_textarea_set_text(field, "Pink");
				lv_obj_t *cross = find_visible_image(lv_screen_active(), &icon_clear);
				const bool shared = service != count - 1; // the radio's query is its own
				assert(cross && (!shared || !strcmp(main_menu_search_query(), "Pink")));
				lv_obj_send_event(lv_obj_get_parent(cross), LV_EVENT_CLICKED, NULL);
				assert(!lv_textarea_get_text(field)[0] && !main_menu_search_query()[0]);
				assert(!find_visible_image(lv_screen_active(), &icon_clear));
				lv_textarea_set_text(field, "Pink");
				if (find_label(lv_screen_active(), tr("ok")))
					printf("services: %s: the keyboard says OK, not a magnifier\n", name);
				lv_obj_send_event(lv_screen_active(), LV_EVENT_READY, NULL);
			}
		}
		switch_screen_no_history(*SERVICES[service].home);
		step++;
		return;
	case 8: // signed out
		if (++waiting < 4)
			return;
		waiting = 0;
		if (service == 0)
			yandex_logout();
		else if (service == 1)
			zvuk_logout();
		else if (service == 2)
			tidal_logout();
		else if (service == 3)
			qobuz_logout();
		else if (service == 4)
			subsonic_logout();
		switch_screen_no_history(main_menu_screen);
		step++;
		return;
	case 9:
		if (++waiting < 2)
			return;
		waiting = 0;
		switch_screen_no_history(*SERVICES[service].home);
		step++;
		return;
	case 10:
		if (++waiting < 4)
			return;
		waiting = 0;
		if (service < 5) {
			snprintf(name, sizeof(name), "svc-%s-out", SERVICES[service].name);
			services_look(name);
			services_find_cards(lv_screen_active());
			if (services_card_count)
				lv_obj_send_event(services_cards[0], LV_EVENT_CLICKED, NULL);
		}
		step++;
		return;
	case 11:
		if (++waiting < 8)
			return;
		waiting = 0;
		if (service < 5) {
			snprintf(name, sizeof(name), "svc-%s-login", SERVICES[service].name);
			services_look(name);
		}
		service++;
		step = 2;
		return;
	}
}
