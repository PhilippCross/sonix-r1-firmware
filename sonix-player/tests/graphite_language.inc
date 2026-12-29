// The language changed while every page stands: to another and back again. Each page
// has to read then as it read at first, and in between hold no word of the first
// language. SONIX_UI_TEST_LANGUAGE_CHANGE=<the other language>; the first one is
// the runner's (Russian).
#include "src/gui/flappybird/flappybird.h"
#include "src/gui/gearboy/gearboyplay.h"

#include "lvgl/src/display/lv_display_private.h"

#define LANGUAGE_PAGES 400
#define LANGUAGE_WALKS 3

typedef struct {
	char **lines; // "where in the tree|what it says", with a ~ in front of what is hidden
	int count, room;
} language_page_t;

static language_page_t language_seen[LANGUAGE_WALKS][LANGUAGE_PAGES];

static void language_line(language_page_t *page, const char *where, const char *text) {
	if (page->count == page->room) {
		page->room = page->room ? page->room * 2 : 32;
		page->lines = realloc(page->lines, (size_t)page->room * sizeof(*page->lines));
		assert(page->lines);
	}
	size_t size = strlen(where) + strlen(text) + 2;
	char *line = malloc(size);
	assert(line);
	snprintf(line, size, "%s|%s", where, text);
	page->lines[page->count++] = line;
}

static void language_read(language_page_t *page, lv_obj_t *obj, const char *where) {
	char unseen[200];
	if (lv_obj_is_hidden(obj) && where[0] != '~') {
		snprintf(unseen, sizeof(unseen), "~%.190s", where);
		where = unseen;
	}
	if (lv_obj_check_type(obj, &lv_textarea_class)) {
		language_line(page, where, lv_textarea_get_placeholder_text(obj));
		return;
	}
	if (lv_obj_check_type(obj, &lv_roller_class)) {
		language_line(page, where, lv_roller_get_options(obj));
		return;
	}
	if (lv_obj_check_type(obj, &lv_label_class) && lv_label_get_text(obj)[0]) {
		if (lv_label_get_long_mode(obj) == LV_LABEL_LONG_DOT)
			lv_label_set_text(obj, NULL); // the letters under the dots
		language_line(page, where, lv_label_get_text(obj));
	}
	for (uint32_t i = 0; i < lv_obj_get_child_count(obj); i++) {
		char below[256];
		snprintf(below, sizeof(below), "%.200s.%u", where, (unsigned)i);
		language_read(page, lv_obj_get_child(obj, (int)i), below);
	}
}

// Every translation of one language, to tell the words of the interface from the
// names of songs, the clock and the rest that changes by itself.
typedef struct {
	char *text[2048];
	int count;
} language_words_t;

static void language_load(language_words_t *words, const char *name) {
	char path[512], line[1024];
	snprintf(path, sizeof(path), "%s/%s.ini", LANG_DIR, name);
	FILE *f = fopen(path, "r");
	assert(f);
	while (fgets(line, sizeof(line), f) && words->count < 2048) {
		char *value = strstr(line, " = ");
		if (!value || line[0] == '#' || line[0] == '[')
			continue;
		value += 3;
		value[strcspn(value, "\r\n")] = '\0';
		words->text[words->count++] = strdup(value);
	}
	fclose(f);
	assert(words->count > 1000);
}

static bool language_says(const language_words_t *words, const char *text) {
	for (int i = 0; i < words->count; i++)
		if (!strcmp(words->text[i], text))
			return true;
	return false;
}

// Russian where another language is to be: letters of its own, but for what is
// written in it whatever the language.
static bool language_cyrillic(const char *text) {
	static const char *const ALLOWED[] = {"Язык/Language", "Русский", "Книги - Long library folder", "Добро пожаловать"};
	bool letters = false;
	for (const char *p = text; *p; p++)
		letters = letters || (unsigned char)*p == 0xD0 || (unsigned char)*p == 0xD1;
	for (unsigned i = 0; i < sizeof(ALLOWED) / sizeof(ALLOWED[0]); i++)
		letters = letters && !strstr(text, ALLOWED[i]);
	return letters && strlen(text) > 2; // a key of the keyboard
}

static void language_name(int page, int listed, char *out, size_t size) {
	if (page < listed)
		snprintf(out, size, "%s", text_pages[page].name);
	else
		snprintf(out, size, "screen %d", page - listed);
}

static void language_dump(int walk, int listed, int pages) { // for a comparison by hand
	char path[512], name[64];
	snprintf(path, sizeof(path), "%s/walk-%d.txt", getenv("SONIX_TEST_OUTPUT"), walk);
	FILE *f = fopen(path, "w");
	assert(f);
	for (int i = 0; i < pages; i++) {
		language_name(i, listed, name, sizeof(name));
		for (int k = 0; k < language_seen[walk][i].count; k++)
			fprintf(f, "%s: %s\n", name, language_seen[walk][i].lines[k]);
	}
	fclose(f);
}

// The page itself: the welcome, once opened, lies over all of them.
static void language_picture(const char *name) {
	lv_obj_t *layers[] = {lv_layer_top(), lv_layer_sys()}, *over[16];
	int count = 0;
	for (int l = 0; l < 2; l++)
		for (uint32_t i = 0; i < lv_obj_get_child_count(layers[l]); i++) {
			lv_obj_t *each = lv_obj_get_child(layers[l], (int)i);
			if (!lv_obj_is_hidden(each) && lv_obj_get_height(each) >= lv_display_get_vertical_resolution(NULL) && count < 16) {
				lv_obj_set_hidden(each, true);
				over[count++] = each;
			}
		}
	capture(name);
	while (count > 0)
		lv_obj_set_hidden(over[--count], false);
}

static void language_states(lv_timer_t *timer) {
	static int step, walk, page = -1, waiting, faults, screens;
	static lv_obj_t *screen[LANGUAGE_PAGES];
	static char first[64];
	const int listed = (int)(sizeof(text_pages) / sizeof(text_pages[0])) - 1; // the power menu stays up
	const char *other = getenv("SONIX_UI_TEST_LANGUAGE_CHANGE");
	switch (step) {
	case 0:
		hc_setup(timer);
		snprintf(first, sizeof(first), "%s", lang_current());
		step++;
		return;
	case 1:
		if (!text_prepare())
			return;
		for (uint32_t i = 0; i < lv_display_get_default()->screen_cnt; i++) {
			lv_obj_t *each = lv_display_get_default()->screens[i];
			if (each == player_screen || each == gearboyplay_screen || each == flappybird_screen)
				continue; // the games stop everything else
			if (screens < LANGUAGE_PAGES - listed)
				screen[screens++] = each;
		}
		step++;
		return;
	case 2: {
		if (audiobookdb_scan_running() && waiting++ < 40)
			return;
		lv_obj_t *front = player_sheet_is_open() ? player_screen : lv_screen_active();
		if (page >= 0) {
			language_page_t *seen = &language_seen[walk][page];
			language_read(seen, front, "page");
			language_read(seen, lv_layer_top(), "over");
			language_read(seen, lv_layer_sys(), "sys");
			if (page < listed && (!strcmp(text_pages[page].name, "music") || !strcmp(text_pages[page].name, "streaming") || !strcmp(text_pages[page].name, "home"))) {
				char name[80];
				snprintf(name, sizeof(name), "language-%d-%s", walk, text_pages[page].name);
				language_picture(name);
			}
			sx_sheet_close();
			sx_toast_dismiss();
			quickpanel_close();
			confirm_close();
			if (player_sheet_is_open())
				player_sheet_close(false);
		}
		if (++page < listed + screens) {
			if (page < listed)
				printf("language: walk %d, %s\n", walk, text_pages[page].name);
			else
				printf("language: walk %d, screen %d\n", walk, page - listed);
			fflush(stdout);
			if (page < listed)
				text_pages[page].open();
			else
				switch_screen_no_history(screen[page - listed]);
			lv_timer_set_period(timer, 160);
			return;
		}
		page = -1;
		if (++walk < LANGUAGE_WALKS) {
			const char *next = walk == 1 ? other : first;
			fonts_set_language(next);
			assert(lang_set(next));
			fonts_refit(); // as the page of languages does
			return;
		}
		step++;
		return;
	}
	case 3: {
		static language_words_t first_words, other_words;
		language_load(&first_words, first);
		language_load(&other_words, other);
		for (int i = 0; i < LANGUAGE_WALKS; i++)
			language_dump(i, listed, listed + screens);
		for (int i = 0; i < listed + screens; i++) {
			char name[64];
			language_name(i, listed, name, sizeof(name));
			language_page_t *was = &language_seen[0][i], *is = &language_seen[2][i], *between = &language_seen[1][i];
			for (int k = 0; !strcmp(first, "Russian") && k < between->count; k++)
				if (between->lines[k][0] != '~' && language_cyrillic(strchr(between->lines[k], '|') + 1)) {
					printf("language: %s: in %s: %s\n", name, other, between->lines[k]);
					faults++;
				}
			for (int k = 0; k < is->count; k++) {
				const char *now = strchr(is->lines[k], '|') + 1;
				size_t where = (size_t)(now - is->lines[k]);
				for (int j = 0; is->lines[k][0] != '~' && j < was->count; j++) {
					const char *then = was->lines[j] + where;
					if (strncmp(was->lines[j], is->lines[k], where) || !strcmp(then, now))
						continue;
					if (language_says(&first_words, then) && (language_says(&first_words, now) || language_says(&other_words, now))) {
						printf("language: %s: back in %s: %s -- was %s\n", name, first, is->lines[k], then);
						faults++;
					}
				}
			}
		}
		printf("UI_TEST_%s language: %d pages, %s and %s, %d faults\n", faults ? "FAIL" : "PASS", listed + screens, first, other, faults);
		fflush(stdout);
		assert(!faults);
		exit(0);
	}
	}
}
