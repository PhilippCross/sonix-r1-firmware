#include "searchpull.h"

#include <stdio.h>

#include "src/gui/shell/main_menu.h"
#include "src/gui/shell/switcher.h"
#include "src/gui/shell/sx_row.h"
#include "src/gui/shell/sx_tokens.h"

// See searchpull.h.

typedef struct {
	lv_obj_t *screen;
	lv_obj_t *keys;
	lv_obj_t *filters;
	const bool *beside_home;
} search_page_t;

static search_page_t pages[2];
static int page_count;

// The page this contact may leave, settled as the finger comes down: NULL when
// it landed on something that keeps a sideways drag to itself.
static const search_page_t *pulled;
static lv_point_t pull_start;
static unsigned rows_swiped;

void searchpull_page(lv_obj_t *screen, lv_obj_t *keys, lv_obj_t *filters, const bool *beside_home) {
	if (page_count == (int)(sizeof(pages) / sizeof(pages[0]))) {
		fprintf(stderr, "searchpull: no room for another page\n");
		return;
	}
	pages[page_count++] = (search_page_t){screen, keys, filters, beside_home};
}

// Put away, the keyboard and the filters still have the place they stood in,
// and that place is then the page's own.
static bool begins_on(lv_obj_t *obj, const lv_point_t *p) {
	if (!obj || !lv_obj_is_visible(obj)) {
		return false;
	}
	lv_area_t a;
	lv_obj_get_coords(obj, &a);
	return p->x >= a.x1 && p->x <= a.x2 && p->y >= a.y1 && p->y <= a.y2;
}

static const search_page_t *page_under(const lv_point_t *p) {
	lv_obj_t *active = lv_screen_active();
	for (int i = 0; i < page_count; i++) {
		if (pages[i].screen == active) {
			return begins_on(pages[i].keys, p) || begins_on(pages[i].filters, p) ? NULL : &pages[i];
		}
	}
	return NULL;
}

static void pointer_cb(lv_event_t *e) {
	lv_event_code_t code = lv_event_get_code(e);
	lv_indev_t *indev = lv_event_get_target(e);
	if (code == LV_EVENT_PRESSED) {
		lv_indev_get_point(indev, &pull_start);
		pulled = press_landed_on_page(e) ? page_under(&pull_start) : NULL;
		rows_swiped = sx_row_swipe_count();
		return;
	}
	if (code != LV_EVENT_RELEASED) {
		return;
	}
	const search_page_t *page = pulled;
	pulled = NULL;
	if (!page || lv_screen_active() != page->screen || sx_row_swipe_count() != rows_swiped) {
		return; // a result swiped sideways went to the queue, or to the favourites
	}
	lv_point_t now;
	lv_indev_get_point(indev, &now);
	int dy = LV_ABS(now.y - pull_start.y);
	int across = *page->beside_home ? pull_start.x - now.x : now.x - pull_start.x;
	if (across < SX_PULL_ASIDE_PX || across < 2 * dy) {
		return;
	}
	if (*page->beside_home) {
		switch_screen_right(main_menu_screen);
	} else {
		back_btn_cb(NULL); // the same door the arrow on this page is
	}
}

void searchpull_pointer(lv_indev_t *indev) {
	if (indev && lv_indev_get_type(indev) == LV_INDEV_TYPE_POINTER) {
		lv_indev_add_event_cb(indev, pointer_cb, LV_EVENT_ALL, NULL);
	}
}
