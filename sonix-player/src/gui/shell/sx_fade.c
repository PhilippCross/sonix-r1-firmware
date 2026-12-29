#include "sx_fade.h"

#include "src/gui/shell/settingsrow.h"
#include "src/gui/shell/theme.h"

// See sx_fade.h.
//
// Two objects over the page, made the first time it is shown and kept with it:
//
//   the band   FADE_H lines from where the rows are cut: the page's colour, at full
//              strength at the top and gone at the bottom (a picture, "the strip")
//   the cap    the lines between the list's own top edge and that place, its padding:
//              the page's colour, all of one strength
//
// One list is followed at a time, that of the page shown last (`now`). Its strength
// comes from how far it is scrolled, its place from where the list lies. Both are
// looked at when the list scrolls and whenever the list or the page is drawn, for a
// list can move without a word: rows put back where they were left, a bar shown
// above them, the list hidden behind a message. A look is a few reads; what it finds
// changed is set right a moment later, since nothing may be changed while drawing.

#define FADE_H 26
// FADE_H is short on purpose, and the reason is the panel colour. The band
// dissolves a row into the page's colour, and where a list sits on a panel of
// its own -- a settings group -- those two colours differ by eight units of
// red, sixteen of green, sixteen of blue: between them the panel can show five
// shades in all. Spread that over 60 lines and each shade is twelve lines
// thick, which reads as steps with a line at each one; over these lines the
// same five shades are two or three lines apart and read as one wash.

// Lines of scrolling it takes for the cover to reach full strength: about when a
// row starts to disappear. At the head of a list nothing is hidden.
#define FADE_TRIGGER 20
// How far below the heading's foot a list may start and still be the page's own
// list. A sheet or a panel rising over the page starts lower and is its own
// business; a scroller shorter than FADE_MIN_H is a detail inside a card. Nothing
// is said about starting higher: pages without a line under the heading begin
// their rows above it, and those are the ones cut hardest.
#define FADE_MAX_DROP 200
#define FADE_MIN_H (2 * FADE_H)

// The object's own four marks (lv_obj_set_user_flag()): these here, 2 and 3 in
// sx_card.c for its own objects. A page fills an object's user data with whatever it
// needs, so nothing is kept there.
#define BAND_MARK 0u
#define CAP_MARK 1u
#define EXEMPT_MARK 2u

static gui_config_t *fade_cfg;

void sx_fade_exempt(lv_obj_t *scroller) {
	if (scroller) {
		lv_obj_set_user_flag(scroller, EXEMPT_MARK, true);
	}
}

// ---------------------------------------------------------------------------
// The strip: the band's picture, dithered
//
// A two-stop gradient is blended in the display's own sixty-five thousand
// colours, and across the twenty-six lines of this band the values it can land
// on are coarser than the values it is asked to take: several rows come out
// identical, then the number jumps, which reads as three or four stripes with
// hard edges where a dissolve was meant. So the band is a small picture, its alpha
// jittered by an ordered dither: where a row cannot hold the exact strength, part of
// its pixels take the step and part do not, and the eye puts the missing shade back.
//
// Two of them, for two pages are seen while one slides over the other, each with a
// colour and a strength of its own (an album's page is tinted). A band keeps its
// strip until two other pages have needed one.
// ---------------------------------------------------------------------------

#define STRIP_W 480

typedef struct {
	const lv_obj_t *band; // whose it is; compared, never followed
	bool painted;
	lv_color_t color;
	lv_opa_t top;
	lv_image_dsc_t image;
	lv_color32_t pixels[STRIP_W * FADE_H];
} strip_t;

static strip_t strips[2];
static int strip_last;

// The thresholds of a 4x4 tile, spread over the range. The amplitude is a few
// units of alpha: enough to break a boundary between two shades, too little to
// be seen as a pattern at this size.
static const uint8_t bayer[4][4] = {
	{0, 128, 32, 160},
	{192, 64, 224, 96},
	{48, 176, 16, 144},
	{240, 112, 208, 80},
};

lv_opa_t sx_fade_dither(int strength, int32_t x, int32_t y) {
	int reach = strength * (255 - strength) * 255 / 16256;
	int a = strength + (((int)bayer[y & 3][x & 3] - 128) * 64 * reach) / (255 * 255);
	return (lv_opa_t)LV_CLAMP(0, a, 255);
}

static strip_t *strip_of(const lv_obj_t *band) {
	int i = strips[0].band == band ? 0 : strips[1].band == band ? 1 : !strip_last;
	strip_last = i;
	strips[i].band = band;
	return &strips[i];
}

// True when the picture had to be painted: its colour or strength was another.
static bool strip_paint(strip_t *strip, lv_color_t color, lv_opa_t top) {
	if (strip->painted && strip->top == top && lv_color_eq(strip->color, color)) {
		return false;
	}
	strip->painted = true;
	strip->color = color;
	strip->top = top;
	strip->image = (lv_image_dsc_t){
		.header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_ARGB8888, .w = STRIP_W, .h = FADE_H, .stride = STRIP_W * sizeof(lv_color32_t)},
		.data_size = sizeof(strip->pixels),
		.data = (const uint8_t *)strip->pixels,
	};
	lv_color32_t *to = strip->pixels;
	for (int32_t y = 0; y < FADE_H; y++) {
		// A straight line: the strength at the top, nothing at the bottom.
		int base = (int32_t)top * (FADE_H - 1 - y) / (FADE_H - 1);
		lv_color32_t four[4];
		for (int32_t x = 0; x < 4; x++) {
			four[x] = lv_color_to_32(color, sx_fade_dither(base, x, y));
		}
		for (int32_t x = 0; x < STRIP_W; x++) {
			*to++ = four[x & 3];
		}
	}
	return true;
}

// ---------------------------------------------------------------------------
// Where the band stands and how strong it is
// ---------------------------------------------------------------------------

typedef struct {
	lv_opa_t cover; // none: nothing is drawn, and the rest does not matter
	int32_t cap_top, top;
	int32_t wide;
	lv_color_t color;
} place_t;

static struct {
	lv_obj_t *screen, *list; // both NULL, or the page shown last and its list
	place_t place;           // as it was last set
	bool hidden;             // the list was out of sight then
	bool waiting;            // a look is on its way (look_soon())
} now;

// The colour the page has behind the band. A page that paints its background
// from a dithered strip (an album's own colours) is asked for the strip's row
// at that height: the band dissolves content into what is actually behind it,
// not into a colour near it.
static lv_color_t page_color_at(lv_obj_t *screen, int32_t y) {
	const lv_draw_buf_t *back = lv_obj_get_style_bg_image_src(screen, LV_PART_MAIN);
	if (back && back->header.cf == LV_COLOR_FORMAT_RGB565 && back->header.w > 0 &&
		back->header.w <= 8 && back->header.h > y) {
		const uint16_t *row = (const uint16_t *)((const uint8_t *)back->data + (size_t)y * back->header.stride);
		uint16_t v = row[0];
		return lv_color_make((uint8_t)(((v >> 11) & 0x1f) << 3), (uint8_t)(((v >> 5) & 0x3f) << 2),
							 (uint8_t)((v & 0x1f) << 3));
	}
	if (lv_obj_get_style_bg_opa(screen, LV_PART_MAIN) == LV_OPA_TRANSP) {
		return theme()->screen_bg;
	}
	return lv_obj_get_style_bg_color(screen, LV_PART_MAIN);
}

// The band comes last on the page and would dim the scrollbar exactly where it says
// the most, so it stops short of the bar's column. The width is the list's own
// style, not a guess: a page can set another one.
static int32_t band_width(lv_obj_t *list) {
	int32_t screen = (int32_t)fade_cfg->screen_width;
	if (lv_obj_get_scrollbar_mode(list) == LV_SCROLLBAR_MODE_OFF) {
		return screen;
	}
	int32_t bar = lv_obj_get_style_width(list, LV_PART_SCROLLBAR) + lv_obj_get_style_pad_right(list, LV_PART_SCROLLBAR);
	return bar <= 0 || bar >= screen ? screen : screen - bar;
}

// The first line of the list its rows can show on, from the top of the glass.
static int32_t rows_top(lv_obj_t *list) {
	lv_area_t box;
	lv_obj_get_coords(list, &box);
	return box.y1 + lv_obj_get_style_border_width(list, LV_PART_MAIN) + lv_obj_get_style_pad_top(list, LV_PART_MAIN);
}

static bool out_of_sight(const lv_obj_t *obj, const lv_obj_t *screen) {
	for (; obj && obj != screen; obj = lv_obj_get_parent(obj)) {
		if (lv_obj_is_hidden(obj)) {
			return true;
		}
	}
	return false;
}

static place_t place_of(lv_obj_t *screen, lv_obj_t *list) {
	place_t p = {0};
	int32_t scrolled = !list || out_of_sight(list, screen) ? 0 : lv_obj_get_scroll_y(list);
	p.cover = scrolled <= 0 ? LV_OPA_TRANSP : scrolled >= FADE_TRIGGER ? LV_OPA_COVER : (lv_opa_t)(LV_OPA_COVER * scrolled / FADE_TRIGGER);
	if (p.cover == LV_OPA_TRANSP) {
		return p;
	}
	// Told from the page's own top: a page on its way in from below is not at the
	// top of the glass yet.
	lv_area_t page, box;
	lv_obj_get_coords(screen, &page);
	lv_obj_get_coords(list, &box);
	int32_t heading = settingsrow_heading_bottom(screen);
	p.top = LV_MAX(rows_top(list) - page.y1, heading);
	// Not from the heading's foot: between it and the list a page has its filters
	// and its buttons, and a list that scrolled used to paint them over.
	p.cap_top = LV_CLAMP(heading, box.y1 - page.y1, p.top);
	p.wide = band_width(list);
	p.color = page_color_at(screen, heading);
	return p;
}

static bool place_same(const place_t *a, const place_t *b) {
	return a->cover == b->cover && (a->cover == LV_OPA_TRANSP || (a->top == b->top && a->cap_top == b->cap_top &&
																	 a->wide == b->wide && lv_color_eq(a->color, b->color)));
}

// The page's child with this mark, or NULL.
static lv_obj_t *part_find(lv_obj_t *screen, unsigned mark) {
	uint32_t count = lv_obj_get_child_count(screen);
	for (uint32_t i = 0; i < count; i++) {
		lv_obj_t *child = lv_obj_get_child(screen, (int32_t)i);
		if (lv_obj_get_user_flag(child, mark) && lv_obj_is_floating(child)) {
			return child;
		}
	}
	return NULL;
}

// The same, made if it is not there: a plain box outside the layout that takes no
// touches. Content a page has added since stands under it again.
static lv_obj_t *part_raise(lv_obj_t *screen, unsigned mark) {
	lv_obj_t *part = part_find(screen, mark);
	if (part) {
		lv_obj_move_foreground(part);
		return part;
	}
	part = lv_obj_create(screen);
	lv_obj_remove_style_all(part);
	lv_obj_set_user_flag(part, mark, true);
	lv_obj_set_floating(part, true);
	lv_obj_set_clickable(part, false);
	lv_obj_set_hidden(part, true);
	return part;
}

static void place_set(lv_obj_t *screen, const place_t *p) {
	lv_obj_t *band = part_find(screen, BAND_MARK), *cap = part_find(screen, CAP_MARK);
	if (!band || !cap) {
		return;
	}
	bool show = p->cover != LV_OPA_TRANSP;
	if (show) {
		lv_obj_set_pos(band, 0, p->top);
		lv_obj_set_size(band, p->wide, FADE_H);
		lv_obj_set_pos(cap, 0, p->cap_top);
		lv_obj_set_size(cap, p->wide, p->top - p->cap_top);
		lv_obj_set_style_bg_color(cap, p->color, 0);
		lv_obj_set_style_bg_opa(cap, p->cover, 0);
		strip_t *strip = strip_of(band);
		bool painted = strip_paint(strip, p->color, p->cover);
		if (lv_obj_get_style_bg_image_src(band, LV_PART_MAIN) != &strip->image) {
			lv_obj_set_style_bg_image_src(band, &strip->image, 0);
		} else if (painted) {
			lv_obj_invalidate(band);
		}
	}
	lv_obj_set_hidden(band, !show);
	lv_obj_set_hidden(cap, !show);
}

// ---------------------------------------------------------------------------
// Which list of the page
// ---------------------------------------------------------------------------

// The box whose rows are cut closest to the header, because that is where the hard
// line shows; and, when nothing is cut yet, the one that would be.
typedef struct {
	lv_obj_t *cut, *maybe;
	int32_t cut_top, maybe_top;
	bool maybe_built;
} search_t;

static void weigh(search_t *s, lv_obj_t *list) {
	if (lv_obj_get_user_flag(list, BAND_MARK) || lv_obj_get_user_flag(list, CAP_MARK) || lv_obj_get_user_flag(list, EXEMPT_MARK)) {
		return;
	}
	int32_t top = rows_top(list);
	if (lv_obj_get_height(list) < FADE_MIN_H || top > settingsrow_heading_bottom(lv_obj_get_screen(list)) + FADE_MAX_DROP) {
		return;
	}
	// Rows running past the box at one end or the other are what the band is for,
	// and a box whose content fits has nothing to cut -- but that is a word about
	// this moment, not about the page: a folder is read while the page is already
	// up. So such a box is stood aside instead of turned away, and comes first only
	// if nothing cut turned up. A band put up too early is a band nobody sees: while
	// the list is not scrolled there is no cover.
	if (lv_obj_get_scroll_top(list) <= 0 && lv_obj_get_scroll_bottom(list) <= 0) {
		// Of these, a box that already has rows in it first, and of two alike the one
		// whose rows begin higher. A search page's input field is a scroll area too,
		// sixty pixels of placeholder, right where a list would sit.
		bool built = lv_obj_get_child_count(list) > 0;
		if (!s->maybe || (built && !s->maybe_built) || (built == s->maybe_built && s->maybe_top > top)) {
			s->maybe = list;
			s->maybe_top = top;
			s->maybe_built = built;
		}
		return;
	}
	if (!s->cut || s->cut_top > top) {
		s->cut = list;
		s->cut_top = top;
	}
}

// Sideways is not scrolling in the sense the band cares about: a pager, a row of
// covers. Asked only of a box that has children: one whose rows are still on their
// way has nothing to move and answers "nowhere".
static bool scrolls_down(lv_obj_t *obj) {
	return lv_obj_is_scrollable(obj) && (lv_obj_get_child_count(obj) == 0 || (lv_obj_get_scroll_dir(obj) & LV_DIR_VER));
}

// Every scroller of the page, however deep it sits in the page's own boxes. What is
// hidden cannot be cut off: the "nothing to show" panel of a page lies under its
// tiles the whole time, and its picture is a box as tall as a list.
static void walk(search_t *s, lv_obj_t *parent, int depth) {
	uint32_t count = lv_obj_get_child_count(parent);
	for (uint32_t i = 0; i < count; i++) {
		lv_obj_t *child = lv_obj_get_child(parent, (int32_t)i);
		if (lv_obj_is_hidden(child)) {
			continue;
		}
		if (scrolls_down(child)) {
			weigh(s, child);
		} else if (depth < 6) {
			walk(s, child, depth + 1);
		}
	}
}

// ---------------------------------------------------------------------------
// Following it
// ---------------------------------------------------------------------------

static void set_now(void) {
	now.place = place_of(now.screen, now.list);
	now.hidden = now.list && out_of_sight(now.list, now.screen);
	place_set(now.screen, &now.place);
}

static void scrolled_cb(lv_event_t *e) {
	(void)e;
	set_now();
}

static void look_soon(void);

static void drawn_cb(lv_event_t *e) {
	(void)e;
	if (now.waiting || !now.list) {
		return;
	}
	place_t p = place_of(now.screen, now.list);
	if (!place_same(&p, &now.place) || now.hidden != out_of_sight(now.list, now.screen)) {
		look_soon();
	}
}

// The list alone went, the page is still up: there may be another in its place.
static void list_gone_cb(lv_event_t *e) {
	if (now.list == lv_event_get_target_obj(e)) {
		now.list = NULL;
		look_soon();
	}
}

// Comes before the word of any child.
static void page_gone_cb(lv_event_t *e) {
	if (now.screen == lv_event_get_target_obj(e)) {
		now.screen = now.list = NULL;
	}
}

static void follow(lv_obj_t *screen, lv_obj_t *list) {
	if (now.list) {
		lv_obj_remove_event_cb(now.list, scrolled_cb);
		lv_obj_remove_event_cb(now.list, drawn_cb);
		lv_obj_remove_event_cb(now.list, list_gone_cb);
	}
	if (now.screen) {
		lv_obj_remove_event_cb(now.screen, drawn_cb);
		lv_obj_remove_event_cb(now.screen, page_gone_cb);
	}
	now.screen = screen;
	now.list = list;
	lv_obj_add_event_cb(screen, page_gone_cb, LV_EVENT_DELETE, NULL);
	if (list) {
		lv_obj_add_event_cb(screen, drawn_cb, LV_EVENT_DRAW_MAIN_BEGIN, NULL);
		lv_obj_add_event_cb(list, scrolled_cb, LV_EVENT_SCROLL, NULL);
		lv_obj_add_event_cb(list, drawn_cb, LV_EVENT_DRAW_MAIN_BEGIN, NULL);
		lv_obj_add_event_cb(list, list_gone_cb, LV_EVENT_DELETE, NULL);
		part_raise(screen, BAND_MARK);
		part_raise(screen, CAP_MARK);
	}
	set_now(); // a page left without a list keeps no band up
}

static void look_cb(void *unused) {
	(void)unused;
	now.waiting = false;
	if (!now.screen) {
		return;
	}
	if (!now.list || out_of_sight(now.list, now.screen)) {
		search_t s = {0};
		walk(&s, now.screen, 0);
		if (s.cut || (!now.list && s.maybe)) {
			follow(now.screen, s.cut ? s.cut : s.maybe);
			return;
		}
	}
	set_now();
}

static void look_soon(void) {
	if (!now.waiting) {
		now.waiting = lv_async_call(look_cb, NULL) == LV_RESULT_OK;
	}
}

// A page built while it is loaded -- lists of a library, of a playlist -- has no
// rows on the way in, so it is looked at again once it is up.
static void loaded_cb(lv_event_t *e) {
	lv_obj_t *screen = lv_event_get_target_obj(e);
	lv_obj_remove_event_cb(screen, loaded_cb);
	if (now.screen != screen) {
		return;
	}
	lv_obj_update_layout(screen);
	search_t s = {0};
	walk(&s, screen, 0);
	if (s.cut || s.maybe) {
		follow(screen, s.cut ? s.cut : s.maybe);
	}
}

void sx_fade_page_shown(lv_obj_t *screen) {
	if (!screen || !fade_cfg) {
		return;
	}
	search_t s = {0};
	walk(&s, screen, 0);
	follow(screen, s.cut ? s.cut : s.maybe);
	lv_obj_remove_event_cb(screen, loaded_cb);
	if (!s.cut) {
		lv_obj_add_event_cb(screen, loaded_cb, LV_EVENT_SCREEN_LOADED, NULL);
	}
}

// The band is cut from the page's colour, and a theme, an accent or a tint moves it.
// Asked a step later: the pages are told about the palette in the order they
// registered, and the frame registered first of them.
void sx_fade_init(gui_config_t *cfg) {
	fade_cfg = cfg;
	theme_register_refresh(look_soon);
}
