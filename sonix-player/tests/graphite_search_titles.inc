// SONIX_UI_TEST_SEARCH_TITLES: the heading of the search on every ground it can
// stand on -- everywhere, the card, each service -- come at from the tiles and
// from a page, and on the services' own searches, at each size of the text. It
// is one heading whose words change, so it starts at one place and is written in
// one size; each is measured and printed, and what differs is counted.
#include "src/gui/streaming/podcastpage.h"

typedef struct {
	int left, middle, line, height;
} titles_look_t;

static int titles_faults;
static titles_look_t titles_first[2]; // without the arrow, and beside it
static int titles_line;				  // the size of all of them, at this size of the text

static titles_look_t titles_measure(lv_obj_t *page) {
	lv_obj_t *title = settingsrow_page_title(page);
	assert(title && visible(title));
	lv_obj_update_layout(page);
	lv_area_t page_area, a;
	lv_obj_get_coords(page, &page_area); // the page may be sliding in
	lv_obj_get_coords(title, &a);
	return (titles_look_t){a.x1 - page_area.x1, (a.y1 + a.y2 + 1) / 2 - page_area.y1, lv_font_get_line_height(lv_obj_get_style_text_font(title, 0)), lv_obj_get_height(title)};
}

static void titles_check(const char *where, const char *ground, bool moving) {
	lv_obj_t *page = lv_screen_active();
	lv_obj_t *title = settingsrow_page_title(page);
	titles_look_t now = titles_measure(page);
	lv_obj_t *mark = find_visible_image(title, &icon_chevron_down);
	assert(mark);
	const char *text = lv_label_get_text(title);
	lv_point_t words;
	lv_text_get_size(&words, text, lv_obj_get_style_text_font(title, 0), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
	lv_area_t m;
	lv_obj_get_coords(mark, &m);
	const bool arrow = exit_arrow();
	char fault[160] = "";
	if (moving) { // the arrow is not settled yet; the heading is where it was the last time
		snprintf(fault, sizeof(fault), "%s", titles_first[0].line && now.left != titles_first[0].left ? "moves while the page slides in" : "");
	} else {
		titles_look_t *first = &titles_first[arrow];
		if (!first->line)
			*first = now;
		if (!titles_line)
			titles_line = now.line;
		if (now.left != first->left)
			snprintf(fault, sizeof(fault), "starts at %d, not %d", now.left, first->left);
		else if (now.line != titles_line)
			snprintf(fault, sizeof(fault), "written in %d, not %d", now.line, titles_line);
		else if (LV_ABS(now.middle - first->middle) > 1)
			snprintf(fault, sizeof(fault), "its middle at %d, not %d", now.middle, first->middle);
		else if (strstr(text, "...") || strstr(text, "…"))
			snprintf(fault, sizeof(fault), "cut short");
		else if (m.x2 >= 480 - 8)
			snprintf(fault, sizeof(fault), "its mark ends at %d", (int)m.x2);
	}
	titles_faults += fault[0] != 0;
	printf("SEARCH_TITLE %-5s size %d %-9s %-18s left %3d line %2d height %3d words %3d  %s%s%s\n", fault[0] ? "FAULT" : "ok", fonts_text_size(), where, ground, now.left, now.line, now.height, (int)words.x, text, fault[0] ? "  <- " : "", fault);
	fflush(stdout);
}

static void search_titles_states(lv_timer_t *timer) {
	static int step, size = -1, from, ground, service;
	static lv_obj_t **const HOMES[] = {&yandex_screen, &zvuk_screen, &tidal_screen, &qobuz_screen, &subsonic_screen, &podcast_screen};
	const int services = (int)(sizeof(HOMES) / sizeof(HOMES[0]));
	const int grounds = search_source_count() + 2;
	const char *tag = ground == 0 ? "search_everywhere" : ground == 1 ? "home_search_card" : ground < grounds ? search_source_at(ground - 2)->name : "";
	char shot[80];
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
		for (int i = 0; i < search_source_count(); i++)
			assert(search_source_at(i)->ready());
		lv_timer_set_period(timer, 350);
		step++;
		return;
	case 2: // a new size of the text
		if (++size > 2) {
			printf("UI_TEST_%s search headings: every ground, three sizes of the text, %d faults\n", titles_faults ? "FAIL" : "PASS", titles_faults);
			fflush(stdout);
			exit(titles_faults ? 1 : 0);
		}
		fonts_set_text_size(size);
		memset(titles_first, 0, sizeof(titles_first));
		titles_line = 0;
		from = 0;
		step++;
		return;
	case 3: // from the tiles, then from a page
		switch_screen(main_menu_screen);
		if (from)
			switch_screen(music_screen);
		step++;
		return;
	case 4:
		main_menu_open_search();
		if (!from)
			titles_check("sliding", "", true);
		ground = 0;
		step++;
		return;
	case 5:
		titles_check(from ? "from-page" : "from-home", "as opened", false);
		qe_click(settingsrow_page_title(lv_screen_active()));
		step++;
		return;
	case 6: {
		lv_obj_t *label = find_label(lv_layer_top(), tr(tag));
		assert(sx_sheet_is_open() && label);
		lv_obj_scroll_to_view(lv_obj_get_parent(label), LV_ANIM_OFF);
		lv_refr_now(NULL);
		qe_click(label);
		step++;
		return;
	}
	case 7:
		assert(!sx_sheet_is_open());
		titles_check(from ? "from-page" : "from-home", tag, false);
		snprintf(shot, sizeof(shot), "title-%d-%s-%d-%s", size, from ? "page" : "home", ground, tag);
		capture(shot);
		if (++ground < grounds) {
			qe_click(settingsrow_page_title(lv_screen_active()));
			step = 6;
			return;
		}
		if (++from < 2) {
			step = 3;
			return;
		}
		service = 0;
		step++;
		return;
	case 8: // a service's own search
		switch_screen(main_menu_screen);
		switch_screen(*HOMES[service]);
		step++;
		return;
	case 9: {
		lv_obj_t *magnifier = find_visible_image(lv_screen_active(), &icon_search);
		if (!magnifier)
			return;
		qe_click(magnifier);
		step++;
		return;
	}
	case 10:
		assert(lv_screen_active() != *HOMES[service] && find_field(lv_screen_active()));
		titles_check("service", "its own", false);
		snprintf(shot, sizeof(shot), "title-%d-service-%d", size, service);
		capture(shot);
		step = ++service < services ? 8 : 2;
		return;
	}
}
