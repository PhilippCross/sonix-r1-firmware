// What some of the settings pages do -- the power page's warning, the
// equaliser's sliders, the days of the month -- and then every page the settings
// lead to, in every language: no title cut short, no word broken in two, no text
// over another or over a switch, or past its card. SONIX_UI_TEST_SETTINGS=all
// takes a picture of each, SONIX_UI_TEST_TEXT_SIZE sets the size of the text.
#include "src/system/audio/eq.h"
#include "src/gui/settings/settings.h"
#include "lvgl/src/misc/lv_text_private.h"
#include "lvgl/src/widgets/label/lv_label_private.h"

#define SETTINGS_LABELS 600
#define SETTINGS_PAGES 96

typedef struct {
	lv_obj_t *label;
	lv_area_t area; // of the letters, not of the box
} settings_text_t;

static settings_text_t settings_texts[SETTINGS_LABELS];
static settings_text_t settings_controls[SETTINGS_LABELS]; // switches, sliders, glyphs: what no text may stand on
static int settings_text_count, settings_control_count, settings_faults;
static const char *settings_where = ""; // the page, for the report

static void settings_fault(const char *what, const char *text, const char *other) {
	printf("settings: %s%s%s, %s: \"%s\" \"%s\"\n", settings_where, settings_where[0] ? ", " : "", lang_current(), what, text, other);
	settings_faults++;
}

// What the listener's own card, network or service is called may end in dots.
static bool settings_users_own(const char *text) {
	static const char *const NAMES[] = {"Echoes - Live", "The Dark Side", "Pink Floyd", "На карте · Pink", "Книги - Long", "MTS_Router", "Long library", "TP-LINK",
										  "Закрой за мной", "Fixture Complete", "Симона де Бовуар", "Юлия Тархова", "Другой Артист", "Auf der Karte ", "Sulla scheda ", "Op de kaart "};
	for (unsigned i = 0; i < sizeof(NAMES) / sizeof(NAMES[0]); i++) {
		size_t same = 0;
		while (text[same] && text[same] == NAMES[i][same])
			same++;
		if (same >= 6 || (same >= 2 && strcmp(text + same, "...") == 0))
			return true;
	}
	return strstr(text, " \xC2\xB7 ") != NULL; // where from, then whose: "On the card - Pink Fl..."
}

// Within a row that slides sideways, where what does not fit is a swipe away.
static bool settings_slides(lv_obj_t *obj) {
	for (; obj; obj = lv_obj_get_parent(obj))
		if (lv_obj_is_scrollable(obj) && (lv_obj_get_scroll_dir(obj) & LV_DIR_HOR) && (lv_obj_get_scroll_left(obj) > 0 || lv_obj_get_scroll_right(obj) > 0))
			return true;
	return false;
}

// A word wider than its line goes on in the next one, broken anywhere.
static bool settings_breaks_word(const char *text, const lv_font_t *font, int space, int width) {
	for (const char *c = text; *c; c++)
		if ((unsigned char)*c >= 0xE3) // Chinese and Japanese break between any two letters
			return false;
	while (*text) {
		size_t word = strcspn(text, " \n-_/"); // LV_TXT_BREAK_CHARS
		char one[128];
		lv_point_t size;
		snprintf(one, sizeof(one), "%.*s", (int)word, text);
		lv_text_get_size(&size, one, font, space, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
		if (word && size.x > width)
			return true;
		text += word + (text[word] != '\0');
	}
	return false;
}

static void settings_collect(lv_obj_t *obj, lv_area_t clip) {
	// A roller shows a window of its own text, a text field scrolls it.
	if (lv_obj_is_hidden(obj) || lv_obj_get_style_opa(obj, 0) < LV_OPA_10 || lv_obj_check_type(obj, &lv_roller_class) || lv_obj_check_type(obj, &lv_textarea_class))
		return;
	lv_area_t own;
	lv_obj_get_coords(obj, &own);
	if ((lv_obj_check_type(obj, &lv_switch_class) || (lv_obj_check_type(obj, &lv_slider_class) && lv_obj_get_style_bg_opa(obj, LV_PART_INDICATOR) > LV_OPA_20) ||
		 (lv_obj_check_type(obj, &lv_image_class) && lv_area_get_width(&own) <= 72 && lv_obj_get_style_image_opa(obj, 0) > LV_OPA_20 &&
		  lv_image_get_src(obj) != &icon_loader_big)) && // a wait stands over the rows, on its own plate
		settings_control_count < SETTINGS_LABELS)
		settings_controls[settings_control_count++] = (settings_text_t){obj, own};
	const char *text = lv_obj_check_type(obj, &lv_label_class) ? lv_label_get_text(obj) : "";
	if (text[0] && settings_text_count < SETTINGS_LABELS) {
		lv_area_t box;
		lv_point_t size;
		lv_obj_get_content_coords(obj, &box);
		int width = lv_area_get_width(&box);
		lv_text_get_size(&size, text, lv_obj_get_style_text_font(obj, 0), lv_obj_get_style_text_letter_space(obj, 0),
						 lv_obj_get_style_text_line_space(obj, 0), width, LV_TEXT_FLAG_NONE);
		lv_label_long_mode_t mode = lv_label_get_long_mode(obj);
		lv_area_t screen, card;
		lv_obj_get_coords(lv_screen_active(), &screen);
		if (box.x1 > screen.x2 || box.x2 < screen.x1)
			return; // on the page beside this one
		if (mode == LV_LABEL_LONG_DOT && ((lv_label_t *)obj)->dot_begin != 0xFFFFFFFFu && !settings_users_own(text))
			settings_fault("cut short", text, "");
		else if (mode != LV_LABEL_LONG_SCROLL && mode != LV_LABEL_LONG_SCROLL_CIRCULAR && size.y > lv_area_get_height(&box) + 3)
			settings_fault("taller than its place", text, "");
		if ((mode == LV_LABEL_LONG_WRAP || mode == LV_LABEL_LONG_DOT) && lv_obj_get_style_width(obj, 0) != LV_SIZE_CONTENT &&
			settings_breaks_word(text, lv_obj_get_style_text_font(obj, 0), lv_obj_get_style_text_letter_space(obj, 0), width))
			settings_fault("a word broken in two", text, "");
		if (size.x < width) {
			lv_text_align_t align = lv_obj_get_style_text_align(obj, 0);
			box.x1 += align == LV_TEXT_ALIGN_CENTER ? (width - size.x) / 2 : align == LV_TEXT_ALIGN_RIGHT ? width - size.x : 0;
			box.x2 = box.x1 + size.x - 1;
		}
		bool slides = settings_slides(obj);
		if (!slides && (box.x1 < screen.x1 || box.x2 > screen.x2))
			settings_fault("past the screen", text, "");
		lv_obj_t *parent = lv_obj_get_parent(obj);
		lv_obj_get_coords(parent, &card);
		if (parent != lv_screen_active() && lv_obj_get_style_bg_opa(parent, 0) > LV_OPA_20 &&
			!slides && (box.x2 > card.x2 - (lv_text_get_encoded_length(text) > 1 ? 8 : 0) || box.y1 < card.y1 + 2 || box.y2 > card.y2 - 2))
			settings_fault("past its card", text, "");
		// The letters have a seventh of the line as air over and under them.
		int air = lv_font_get_line_height(lv_obj_get_style_text_font(obj, 0)) / 7;
		if (box.y1 <= clip.y2 && box.y2 >= clip.y1 && (box.y1 + air < clip.y1 || box.y2 - air > clip.y2))
			settings_fault("cut by the box around it", text, "");
		settings_texts[settings_text_count++] = (settings_text_t){obj, box};
	}
	if (lv_obj_get_scroll_top(obj) > 0 || lv_obj_get_scroll_bottom(obj) > 0) // the rest is there to be scrolled to
		clip = (lv_area_t){-10000, -10000, 10000, 10000};
	else
		clip = (lv_area_t){LV_MAX(clip.x1, own.x1), LV_MAX(clip.y1, own.y1), LV_MIN(clip.x2, own.x2), LV_MIN(clip.y2, own.y2)};
	for (uint32_t i = 0; i < lv_obj_get_child_count(obj); i++)
		settings_collect(lv_obj_get_child(obj, (int)i), clip);
}

static bool settings_within(const lv_obj_t *obj, const lv_obj_t *box) {
	while (obj && obj != box)
		obj = lv_obj_get_parent(obj);
	return obj != NULL;
}

// What is left of a text beside another one: cut by every box that holds it and
// not the other, so a card scrolled under a button is not over that button.
static lv_area_t settings_beside(const settings_text_t *text, const settings_text_t *other) {
	lv_area_t area = text->area;
	for (lv_obj_t *box = lv_obj_get_parent(text->label); box && !settings_within(other->label, box); box = lv_obj_get_parent(box)) {
		lv_area_t edge;
		lv_obj_get_coords(box, &edge);
		area = (lv_area_t){LV_MAX(area.x1, edge.x1), LV_MAX(area.y1, edge.y1), LV_MIN(area.x2, edge.x2), LV_MIN(area.y2, edge.y2)};
	}
	return area;
}

static void settings_audit(lv_obj_t *page) {
	settings_text_count = settings_control_count = 0;
	lv_obj_update_layout(page);
	settings_collect(page, (lv_area_t){-10000, -10000, 10000, 10000});
	for (int i = 0; i < settings_text_count; i++)
		for (int j = 0; j < settings_control_count; j++) {
			lv_area_t a = settings_beside(&settings_texts[i], &settings_controls[j]);
			lv_area_t b = settings_beside(&settings_controls[j], &settings_texts[i]);
			bool heading = lv_obj_get_parent(settings_texts[i].label) == page;
			lv_obj_t *top = settings_controls[j].label;
			while (lv_obj_get_parent(top) && lv_obj_get_parent(top) != page)
				top = lv_obj_get_parent(top);
			bool scrolled = lv_obj_get_scroll_bottom(top) > 0 || lv_obj_get_scroll_top(top) > 0;
			if (!(heading && scrolled) && LV_MIN(a.x2, b.x2) - LV_MAX(a.x1, b.x1) > 1 && LV_MIN(a.y2, b.y2) - LV_MAX(a.y1, b.y1) > 5)
				settings_fault("over a control", lv_label_get_text(settings_texts[i].label), lv_obj_check_type(settings_controls[j].label, &lv_switch_class) ? "switch" : "glyph");
		}
	for (int i = 0; i < settings_text_count; i++)
		for (int j = i + 1; j < settings_text_count; j++) {
			lv_area_t a = settings_beside(&settings_texts[i], &settings_texts[j]);
			lv_area_t b = settings_beside(&settings_texts[j], &settings_texts[i]);
			int width = LV_MIN(a.x2, b.x2) - LV_MAX(a.x1, b.x1) + 1, height = LV_MIN(a.y2, b.y2) - LV_MAX(a.y1, b.y1) + 1;
			// The heading stays where it is while the page scrolls under it.
			bool heading_i = lv_obj_get_parent(settings_texts[i].label) == page;
			bool heading_j = lv_obj_get_parent(settings_texts[j].label) == page;
			if (heading_i == heading_j && width > 1 && height > 6)
				settings_fault("over one another", lv_label_get_text(settings_texts[i].label), lv_label_get_text(settings_texts[j].label));
		}
}

// What stands over the page: a sheet, a card with a question, a panel.
static bool settings_audit_over(void) {
	bool any = false;
	for (uint32_t i = 0; i < lv_obj_get_child_count(lv_layer_top()); i++) {
		lv_obj_t *over = lv_obj_get_child(lv_layer_top(), (int)i);
		if (lv_obj_is_hidden(over) || lv_obj_get_height(over) < 120)
			continue;
		settings_audit(over);
		any = any || settings_text_count > 0;
	}
	return any;
}

static lv_obj_t *settings_scroller(lv_obj_t *obj) {
	if (lv_obj_is_hidden(obj))
		return NULL;
	if (lv_obj_get_width(obj) > 300 && lv_obj_get_scroll_bottom(obj) > 0 && !lv_obj_check_type(obj, &lv_textarea_class))
		return obj;
	for (uint32_t i = 0; i < lv_obj_get_child_count(obj); i++) {
		lv_obj_t *found = settings_scroller(lv_obj_get_child(obj, (int)i));
		if (found)
			return found;
	}
	return NULL;
}

// The whole of a page, screen by screen.
static void settings_pictures(lv_obj_t *root, const char *name) {
	lv_obj_t *page = settings_scroller(root);
	char part[64];
	for (int i = 0; i < 8; i++) {
		snprintf(part, sizeof(part), "%s-%d", name, i);
		capture(part);
		if (!page || lv_obj_get_scroll_bottom(page) <= 0)
			break;
		lv_obj_scroll_by(page, 0, -LV_MIN(lv_obj_get_scroll_bottom(page), lv_obj_get_height(page) - 180), LV_ANIM_OFF);
	}
	if (page)
		lv_obj_scroll_to_y(page, 0, LV_ANIM_OFF);
}

extern lv_obj_t *wireless_screen, *wifisettings_screen, *btsettings_screen, *airplay_screen, *dlna_screen;
extern lv_obj_t *sonixlink_screen, *wifitransfer_screen, *dacpage_screen, *metronomepage_screen;

// A message is shown to its last word, however long the language makes it.
static void settings_toasts(void) {
	static const char *const LONG[] = {"bt_disconnect_headphones_first", "sonixlink_needs_wifi_or_bluetooth", "playlist_queue_save_failed", "spotify_no_import",
									   "trackmenu_queue_nothing_to_save", "radio_https_unsupported", "spotify_unavailable"};
	for (unsigned i = 0; i < sizeof(LONG) / sizeof(LONG[0]); i++) {
		sx_toast(tr(LONG[i]));
		lv_obj_t *label = find_label(lv_layer_top(), tr(LONG[i]));
		assert(label);
		settings_audit(lv_obj_get_parent(label));
	}
	if (strcmp(lang_current(), "Russian") == 0)
		capture("long-message");
	sx_toast_dismiss();
}

// The rows that open a page are the ones with a chevron, the buttons the ones
// with a gear.
static lv_obj_t *settings_rows[SETTINGS_PAGES * 4];
static int settings_row_count;

static lv_obj_t *settings_row_of(lv_obj_t *part) {
	while (part && !lv_obj_is_clickable(part))
		part = lv_obj_get_parent(part);
	return part;
}

static void settings_rows_of(lv_obj_t *obj) {
	if (lv_obj_is_hidden(obj))
		return;
	for (uint32_t i = 0; i < lv_obj_get_child_count(obj); i++) {
		lv_obj_t *child = lv_obj_get_child(obj, (int)i);
		if (lv_obj_check_type(child, &lv_image_class) && !lv_obj_is_hidden(child) &&
			(lv_image_get_src(child) == &icon_chevron_right || shows_glyph(child, &icon_music_settings))) {
			assert(settings_row_count < (int)(sizeof(settings_rows) / sizeof(settings_rows[0])));
			settings_rows[settings_row_count++] = settings_row_of(obj);
		}
		settings_rows_of(child);
	}
}

static lv_obj_t *settings_find(lv_obj_t *root, const lv_obj_class_t *class, int *skip) {
	if (lv_obj_check_type(root, class) && (*skip)-- == 0)
		return root;
	for (uint32_t i = 0; i < lv_obj_get_child_count(root); i++) {
		lv_obj_t *found = settings_find(lv_obj_get_child(root, (int)i), class, skip);
		if (found)
			return found;
	}
	return NULL;
}

// The nth of its kind on the page in front, or on a panel over it.
static lv_obj_t *settings_nth(const lv_obj_class_t *class, int nth) {
	lv_obj_t *found = settings_find(lv_screen_active(), class, &nth);
	return found ? found : settings_find(lv_layer_top(), class, &nth);
}

static bool settings_open(const char *key) { // the row of that name, on the page in front
	lv_obj_t *label = find_label(lv_screen_active(), tr(key));
	if (!label)
		return false;
	lv_obj_send_event(settings_row_of(label), LV_EVENT_CLICKED, NULL);
	return true;
}

static void settings_states(lv_timer_t *timer) {
	static const char *const LANGUAGES[] = {"Russian", "Deutsch", "English", "Español", "Français", "Italiano", "Nederlands",
											"Polski", "Português BR", "Čeština", "Chinese", "Japanese"};
	static lv_obj_t *seen[SETTINGS_PAGES];
	static lv_obj_t *date_panel; // stands over the pages
	static lv_obj_t *over_front; // the page the last row was pressed on
	static int step, page_count, next_row, language, next_page, x, y;
	lv_timer_set_period(timer, 320);
	switch (step) {
	case 0:
		config_set_int("system", "devoptions_unlocked", 1);
		config_set_int("audio", "replaygain", 1);
		config_set_bool("power", "auto_off", true);
		config_set_bool("power", "standby_mem", true);
		eq_set_enabled(true);
		mseb_set_enabled(true);
		crossfeed_set_enabled(true);
		balance_set_enabled(true);
		soundfield_set_enabled(true);
		gui_init_rest();
		pointer = lv_indev_create();
		lv_indev_set_type(pointer, LV_INDEV_TYPE_POINTER);
		lv_indev_set_read_cb(pointer, read_pointer);
		lv_indev_set_mode(pointer, LV_INDEV_MODE_EVENT);
		switch_screen_no_history(settings_screen);
		step++;
		return;
	case 1: // a screen that never goes off: the power page says what that means
		assert(settings_open("power"));
		step++;
		return;
	case 2: {
		lv_obj_t *note = find_label(lv_screen_active(), tr("power_screen_never_note"));
		assert(note && lv_obj_is_visible(note) == (settings_screen_never_off() != false));
		switch_screen_no_history(settings_screen);
		step++;
		return;
	}
	case 3:
		assert(settings_open("music"));
		step++;
		return;
	case 4:
		assert(settings_open("equaliser"));
		lv_timer_set_period(timer, 900); // the page has slid in
		step++;
		return;
	case 5: { // a finger on the trough moves nothing; on the knob it does
		lv_obj_t *slider = settings_nth(&lv_slider_class, 0);
		assert(slider);
		eq_reset();
		lv_slider_set_value(slider, 0, LV_ANIM_OFF);
		lv_refr_now(NULL); // where the knob is to be hit is where it was last drawn
		lv_area_t area;
		lv_obj_get_coords(slider, &area);
		x = (area.x1 + area.x2) / 2;
		y = (area.y1 + area.y2) / 2;
		input(x, area.y1 + 12, true);
		input(x, area.y1 + 12, false);
		assert(eq_get_band(0) == 0);
		input(x, y, true);
		input(x, y - 20, true);
		input(x, y - 40, true);
		input(x, y - 40, false);
		int gain = eq_get_band(0);
		assert(gain > 0);
		char text[16];
		snprintf(text, sizeof(text), "+%d", gain);
		assert(find_label(lv_screen_active(), text));
		capture("equaliser");
		switch_screen_no_history(settings_screen);
		step++;
		return;
	}
	case 6:
		assert(settings_open("date_and_time"));
		step++;
		return;
	case 7: { // February has no 31st
		lv_obj_t *day = settings_nth(&lv_roller_class, 0);
		lv_obj_t *month = settings_nth(&lv_roller_class, 1);
		lv_obj_t *year = settings_nth(&lv_roller_class, 2);
		assert(day && month && year);
		static const int CASES[][3] = {{2028, 1, 31}, {2028, 2, 29}, {2027, 2, 28}, {2027, 4, 30}, {2027, 12, 31}};
		for (unsigned i = 0; i < sizeof(CASES) / sizeof(CASES[0]); i++) {
			lv_roller_set_selected(day, lv_roller_get_option_count(day) - 1, LV_ANIM_OFF);
			lv_roller_set_selected(year, (uint32_t)(CASES[i][0] - 2025), LV_ANIM_OFF);
			lv_roller_set_selected(month, (uint32_t)(CASES[i][1] - 1), LV_ANIM_OFF);
			lv_obj_send_event(month, LV_EVENT_VALUE_CHANGED, NULL);
			assert((int)lv_roller_get_option_count(day) == CASES[i][2]);
			assert((int)lv_roller_get_selected(day) < CASES[i][2]);
		}
		assert(lv_roller_get_option_count(year) == 13); // 2025 to 2037
		capture("date");
		for (date_panel = day; lv_obj_get_parent(date_panel) != lv_layer_top();)
			date_panel = lv_obj_get_parent(date_panel);
		settings_audit(date_panel);
		lv_obj_set_hidden(date_panel, true);
		settings_toasts();
		switch_screen_no_history(settings_screen);
		step++;
		return;
	}
	case 8: { // from page to page along the chevrons, then the pages with tiles for a way in
		lv_obj_t *const others[] = {wireless_screen, wifisettings_screen, btsettings_screen, airplay_screen, dlna_screen,
									sonixlink_screen, wifitransfer_screen, dacpage_screen, metronomepage_screen};
		static unsigned next_other;
		lv_obj_t *front = lv_screen_active();
		// Some rows ask a question or say something instead: read, and out of the way.
		static int over_count;
		if (next_row && settings_audit_over() && strcmp(getenv("SONIX_UI_TEST_SETTINGS"), "all") == 0 && lv_screen_active() == over_front && over_count < 60) {
			char name[24];
			snprintf(name, sizeof(name), "over-%02d", ++over_count);
			capture(name);
		}
		lv_obj_set_hidden(date_panel, true);
		sx_sheet_close();
		sx_toast_dismiss();
		bool new_page = true;
		for (int i = 0; i < page_count; i++)
			new_page = new_page && seen[i] != front;
		if (new_page) {
			assert(page_count < SETTINGS_PAGES);
			seen[page_count++] = front;
			settings_audit(front);
			if (strcmp(getenv("SONIX_UI_TEST_SETTINGS"), "all") == 0) { // a picture of every page
				char name[24];
				snprintf(name, sizeof(name), "page-%02d", page_count);
				settings_pictures(front, name);
			}
			settings_rows_of(front);
		}
		over_front = front;
		if (next_row < settings_row_count) {
			lv_obj_send_event(settings_rows[next_row++], LV_EVENT_CLICKED, NULL);
			return;
		}
		if (next_other < sizeof(others) / sizeof(others[0])) {
			switch_screen_no_history(others[next_other++]);
			return;
		}
		printf("settings: %d pages from %d rows\n", page_count, settings_row_count);
		assert(page_count >= 45);
		step++;
		return;
	}
	case 9: // and again in every other language, changed while the pages stand
		if (next_page == 0) {
			if (++language == (int)(sizeof(LANGUAGES) / sizeof(LANGUAGES[0]))) {
				assert(!settings_faults);
				printf("UI_TEST_PASS settings: %d pages, %d languages, %s\n", page_count, language, theme_is_dark() ? "dark" : "light");
				exit(0);
			}
			fonts_set_language(LANGUAGES[language]);
			lang_set(LANGUAGES[language]);
			fonts_refit(); // as the page of languages does
		}
		lv_timer_set_period(timer, 20);
		if (lv_screen_active() != seen[next_page]) {
			switch_screen_no_history(seen[next_page]);
			return;
		}
		settings_where = settingsrow_page_title(seen[next_page]) ? lv_label_get_text(settingsrow_page_title(seen[next_page])) : "";
		settings_audit(seen[next_page]);
		if (next_page == 0) {
			settings_where = "a message";
			settings_toasts();
			lv_obj_set_hidden(date_panel, false);
			settings_audit(date_panel);
			lv_obj_set_hidden(date_panel, true);
		}
		next_page = (next_page + 1) % page_count;
		return;
	}
}
