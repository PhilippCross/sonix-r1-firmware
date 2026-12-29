// Rearranging a page of tiles by hand -- see tileedit.h for what a page brings
// and what it answers with.  The gestures were written for the launcher's row of
// pages and are told here in terms of a page and its lists, so the Music page
// answers the same hand with a grid that runs down instead of sideways.
//
// Words used in the comments below, and what they mean in code:
//
//   the mode, edit mode    edit_mode == true: tiles shrunk, badges on, buttons out
//   the step back, zoom    edit_scale < 256: every tile laid out at edit_scale/256
//   the way out, the check edit_done, the round ✓ button that calls tileedit_close()
//   the plus               edit_plus, the round ＋ button that opens page->settings
//   the strip, the pair    the row the two buttons stand in, under the tiles
//   the badge, the minus   the round "−" child of a tile, deletes it (take_away)
//   the hand, a carry      a tile being dragged: carry_tile, carry_travelling
//   the stand-in, ghost    carry_ghost, an empty child keeping the dragged tile's cell
//   a slot, a cell         a child of a grid, counted across all grids in order --
//                          tiles, the ghost and any button alike (see
//                          carry_target_at(); tileedit_offer() counts the same way)
//   the glass              the physical display, not any object's box
//   a page                 a tileedit_page_t: the launcher, or the Music page
//   lingering              edit_lingering: the page the exit animation still runs on

#include "tileedit.h"
#include "gridpage.h"
#include "icons.h"
#include "sx_frame.h"
#include "sx_palette.h"
#include "sx_toast.h"

#include <stdio.h>
#include <string.h>

// ---------------------------------------------------------------------------
// The pages and which of them the mode is running on
// ---------------------------------------------------------------------------

#define TILEEDIT_PAGES 4

static const tileedit_page_t *bound[TILEEDIT_PAGES];
static int bound_n;
static const tileedit_page_t *cur;   // the page the mode answers now, none when it is shut

// The hand's state is kept further down, with the gestures that use it; the mode
// above has to be able to put it down when a page is walked away from, and the way
// out has to be able to answer its own click.
static void carry_ghost_gone(lv_event_t *e);
static void carry_cancel(lv_event_t *e);
static void edit_done_cb(lv_event_t *e);
static void edit_settings_cb(lv_event_t *e);

// The page a step back is still on its way across.  The mode answers a page and
// is given back with it, but an animation outlives that moment by a few steps:
// it goes on reaching the tiles of the page it started from until it settles.
static const tileedit_page_t *edit_lingering;

// The page the steps reach: the one the mode answers, or the one it was given
// back to while a step back is still on its way.
static const tileedit_page_t *edit_page(void) {
	return cur ? cur : edit_lingering;
}

// A tile belongs to the page it is drawn on, which is the question LVGL can
// answer for us: the handlers are shared by every page there is.
static const tileedit_page_t *page_of(const lv_obj_t *obj) {
	const lv_obj_t *screen = obj ? lv_obj_get_screen(obj) : NULL;
	for (int i = 0; i < bound_n; i++)
		if (screen && bound[i]->screen == screen)
			return bound[i];
	return NULL;
}

void tileedit_bind(const tileedit_page_t *page) {
	if (!page || !page->screen || !page->grid || !page->pages || !page->rebuilt)
		return;
	for (int i = 0; i < bound_n; i++)
		if (bound[i] == page)
			return;
	if (bound_n < TILEEDIT_PAGES)
		bound[bound_n++] = page;
	else
		fprintf(stderr, "tileedit: %s not bound, all %d places are taken (raise TILEEDIT_PAGES)\n",
			page->name ? page->name : "a page", TILEEDIT_PAGES);
}

// The page under the eyes: the mode is opened on it and answers to it until the
// way out is taken.
static const tileedit_page_t *front_page(void) {
	lv_obj_t *active = lv_screen_active();
	for (int i = 0; i < bound_n; i++)
		if (bound[i]->screen == active)
			return bound[i];
	return NULL;
}

// ---------------------------------------------------------------------------
// The step back: the tiles made smaller, and the strip that opens under them
//
// The tiles really are smaller while the mode is on: the grid lays them out at nine
// tenths of their size (gridpage_set_scale()), and they are drawn, pressed and
// measured like any other tile. They used to keep their size and be scaled while
// they were drawn, which had every frame of the mode draw each tile into a layer of
// its own and turn it pixel by pixel into the smaller one: ten times the cost of
// the page at rest, on every frame a tile was carried or the row was turned.
//
// For the same reason nothing here casts a shadow.
// ---------------------------------------------------------------------------

// The most tiles of one grid the strip under them is measured by.
#define EDIT_TILES_MAX 64

static bool edit_mode;
static int edit_scale = 256;
static int edit_words = 256;     // the size the names are fitted to: where the step is going
static lv_obj_t *edit_done;
static lv_obj_t *edit_plus;   // the way into the settings' own page of tiles, none
			      // where the page has nothing to offer there
static lv_obj_t *edit_pad_obj;   // a list whose foot was made roomy for the pair
static int edit_pad_saved;       // the padding that foot had before
static lv_obj_t *carry_ghost;    // the stand-in keeping a carried tile's cell open

// Three children of a grid are not tiles: the way out of the mode, which on a page
// that runs down stands at the end of the list itself, the plus beside it, and the
// stand-in left in the cell a carried tile was lifted out of.  All three are known
// by their pointers and stepped over here, so every walk of a grid counts tiles
// and finds a tile at its own place among them.
static bool edit_not_tile(lv_obj_t *child) {
	return child == edit_done || child == edit_plus || (carry_ghost && child == carry_ghost);
}

// The tiles of one grid in a single walk: up to `max` of them into `out`, and how
// many there are in all.  The walks below used to ask for the n-th tile n times
// over, on every frame of the animation and for every page.
static int edit_tiles(lv_obj_t *grid, lv_obj_t **out, int max) {
	int n = 0;
	if (!grid)
		return 0;
	int children = (int)lv_obj_get_child_count(grid);
	for (int i = 0; i < children; i++) {
		lv_obj_t *child = lv_obj_get_child(grid, i);
		if (edit_not_tile(child))
			continue;
		if (out && n < max)
			out[n] = child;
		n++;
	}
	return n;
}

// Whether any of a grid is on the glass: a step on its way has only that to show.
static bool edit_in_view(lv_obj_t *grid) {
	lv_area_t a;
	lv_obj_get_coords(grid, &a);
	return a.x2 >= 0 && a.x1 < lv_display_get_horizontal_resolution(lv_obj_get_display(grid));
}

// Every grid of the page takes part in this, not only the one in front: a hand
// carrying a tile to the page next door arrives on tiles that are already small.
// Those out of sight are spared the steps between and take the size at the end.
static void edit_apply(void) {
	const tileedit_page_t *who = edit_page();
	if (!who)
		return;
	bool settled = edit_scale == edit_words;
	int pages = who->pages ? who->pages() : 1;
	for (int p = 0; p < pages; p++) {
		lv_obj_t *grid = who->grid ? who->grid(p) : NULL;
		if (grid && (settled || edit_in_view(grid)))
			gridpage_set_scale(grid, edit_scale, edit_words);
	}
}

// Every page back to full size at once.
static void edit_clear(void) {
	edit_scale = edit_words = 256;
	edit_apply();
}

// The bottom of the lowest row of tiles there is, on the page under the eyes or on
// any other: the row can be turned while the mode is on, and a pair of buttons
// measured to a short last page would stand on the tiles of a full one.  (A page
// that runs down does not ask: its way out stands at the end of the list, past
// whatever the sight happens to hold.)
static void edit_tail(lv_area_t *out) {
	const tileedit_page_t *who = edit_page();
	lv_area_t view = {0, 0, 0, 0}, last = {0, 0, 0, 0};
	*out = last;
	if (!who)
		return;
	lv_obj_t *frame = who->scrolls ? who->scrolls : (who->anchor_grid ? who->anchor_grid() : NULL);
	if (frame)
		lv_obj_get_coords(frame, &view);
	int bottom = -0x7fffffff;
	int pages = who->pages ? who->pages() : 1;
	for (int p = 0; p < pages; p++) {
		lv_obj_t *tiles[EDIT_TILES_MAX];
		int count = edit_tiles(who->grid(p), tiles, EDIT_TILES_MAX);
		if (count > EDIT_TILES_MAX)
			count = EDIT_TILES_MAX;
		for (int i = 0; i < count; i++) {
			lv_area_t a;
			lv_obj_get_coords(tiles[i], &a);
			if (frame && (a.y1 >= view.y2 || a.y2 <= view.y1))
				continue;   // out of the sight, above or below
			if (a.y2 > bottom) {
				bottom = a.y2;
				last = a;
			}
		}
	}
	*out = last;   // an empty block answers with an empty area, which is what `last` is
}

// The two tiles that will change places are drawn round in the theme's colour: the
// one in the hand and the one under it. An outline laid inside the edge, for a
// border would push aside what is written on the tile.
static void edit_mark(lv_obj_t *tile, bool on) {
	if (on) {
		lv_obj_set_style_outline_color(tile, sx_pal()->accent, 0);
		lv_obj_set_style_outline_opa(tile, LV_OPA_COVER, 0);
		lv_obj_set_style_outline_pad(tile, -2, 0);
	}
	lv_obj_set_style_outline_width(tile, on ? 2 : 0, 0);
}

// How far under the last row the way out sits when it stands at the end of a
// list that scrolls.
#define EDIT_GAP 10

// How far the two buttons stand apart: wide enough that a thumb aiming at one
// does not land on the other, close enough that they read as one pair.
#define EDIT_PAIR_GAP 24

// The pair on one line, centred as the way out used to be centred on its own.
// The plus goes to the left of the check, because the check is where a thumb
// already knows to look for the way out.  A page with no settings page of its
// own has no plus, and the check keeps the place it always had.
static void edit_pair(int center, int y) {
	int size = lv_obj_get_width(edit_done);
	int left = center - (edit_plus ? size * 2 + EDIT_PAIR_GAP : size) / 2;
	if (edit_plus)
		lv_obj_align(edit_plus, LV_ALIGN_TOP_LEFT, left, y);
	lv_obj_align(edit_done, LV_ALIGN_TOP_LEFT, left + (edit_plus ? size + EDIT_PAIR_GAP : 0), y);
}

// The middle of the glass, told in the units the buttons hang in.  They are
// placed against the object that carries them -- the list where the list keeps
// them, the page's surface elsewhere -- and that object's content may begin a
// good many pixels from the left of the glass and run past its right.  Trusting
// any of their widths alone leans the pair off the centre the eye means; so the
// glass's middle is fetched from the display and carried back to where the
// carrying object's own inside left edge lies.
static int edit_mid(lv_obj_t *host) {
	lv_area_t hb;
	lv_obj_get_coords(host, &hb);
	int inset = hb.x1 + (int)lv_obj_get_style_border_width(host, 0)
	            + (int)lv_obj_get_style_pad_left(host, 0);
	int glass = (int)lv_display_get_horizontal_resolution(lv_obj_get_display(host));
	return glass / 2 - inset;
}

// Where the way out belongs.  A page that runs down is filled with tiles, and
// nothing of that is cut away for the way out: the list stays the list the finger
// knows, only smaller, and the way out is its last line -- under the last row,
// reached by scrolling to it the way the rows themselves are reached.  A page that
// turns sideways keeps the tiles it has and gains a strip under them, with the way
// out standing in it at the middle of the screen.
static void edit_place(void) {
	const tileedit_page_t *who = edit_page();
	if (!who || !edit_done)
		return;
	lv_obj_update_layout(who->screen);   // coordinates before reading them
	int size = lv_obj_get_width(edit_done);
	// The same question the button was asked when it was made: only a page that
	// runs down and scrolls its tiles keeps the way out inside the list.
	if (who->vertical && who->scrolls) {
		lv_obj_t *grid = who->anchor_grid ? who->anchor_grid() : who->scrolls;
		lv_obj_t *last_tile = NULL;
		int children = (int)lv_obj_get_child_count(grid);
		for (int i = children - 1; i >= 0 && !last_tile; i--) {
			lv_obj_t *child = lv_obj_get_child(grid, i);
			if (!edit_not_tile(child))
				last_tile = child;
		}
		if (!last_tile)
			return;
		lv_area_t last, box;
		lv_obj_get_coords(last_tile, &last);
		lv_obj_get_coords(who->scrolls, &box);
		// The list is scrolled by some amount already, and the place asked for is
		// a place inside the list, not on the screen: what the eye sees at the
		// moment is turned back into where it lies among the rows.
		int under = last.y2 - box.y1 + lv_obj_get_scroll_y(who->scrolls) + EDIT_GAP;
		// The pair stands under the last row, where the launcher stands it, and
		// the way to it is the same scroll that reaches that row.
		// The frame's bottom slot -- the mini player, the shuffle card -- lies
		// over the foot of the list and takes a press there before the list ever
		// sees it.  The list's foot is kept at least as deep as that slot, plus
		// room to spare, so that scrolled to its end the pair rests clear above
		// the card rather than behind it.  The deeper of this and the padding the
		// page chose stands while the mode is on; the page's own comes back on
		// the way out.
		int want = sx_frame_body_bottom();
		want = want > 0 ? want + EDIT_GAP + 12 : 0;
		if (edit_pad_obj != who->scrolls) {
			// A list that is no longer the page's gets its own padding back --
			// if it still exists: a page may have made its list anew, and the
			// old pointer is then nothing to write to.
			if (edit_pad_obj && lv_obj_is_valid(edit_pad_obj))
				lv_obj_set_style_pad_bottom(edit_pad_obj, edit_pad_saved, 0);
			edit_pad_saved = lv_obj_get_style_pad_bottom(who->scrolls, 0);
			edit_pad_obj = who->scrolls;
		}
		int pad = edit_pad_saved > want ? edit_pad_saved : want;
		if (lv_obj_get_style_pad_bottom(who->scrolls, 0) != pad) {
			lv_obj_set_style_pad_bottom(who->scrolls, pad, 0);
			lv_obj_update_layout(who->scrolls);
		}
		// The way out is being set down at the foot of the list: the view rides
		// with it, so that the pair stands above the frame's slot wherever the
		// list just grew, shrank or moved.  Measured off the buttons' own drawn
		// edge, which never lies the way an extent cached for the next frame
		// does.  Nothing calls this while the finger scrolls on its own.
		lv_area_t pair_box;
		lv_obj_get_coords(edit_done, &pair_box);
		int slot_top = box.y2 - sx_frame_body_bottom();
		int need = pair_box.y2 - (slot_top - 6);
		if (need > 0)
			lv_obj_scroll_by(who->scrolls, 0, -need, LV_ANIM_OFF);
		// The centre the eye means is the glass's, and the buttons hang on the
		// grid, which runs past it on both sides.
		edit_pair(edit_mid(who->scrolls), under);
		return;
	}
	lv_area_t tail = {0, 0, 0, 0};
	edit_tail(&tail);
	if (tail.y2 <= 0)
		return;
	// The bottom of the strip is where the page's furniture begins, the player's
	// card where the page keeps one.  The block's own bottom edge is a drawn
	// edge, two pixels in.
	int foot = lv_obj_get_height(who->screen);
	for (int i = (int)lv_obj_get_child_count(who->screen) - 1; i >= 0; i--) {
		lv_obj_t *child = lv_obj_get_child(who->screen, i);
		lv_area_t at;
		lv_obj_get_coords(child, &at);
		if (child != edit_done && child != edit_plus && at.y1 > tail.y2 - 2 && at.y1 < foot)
			foot = at.y1;
	}
	int y = (tail.y2 - 2) + (foot - (tail.y2 - 2) - size) / 2;
	// Over the tiles the button would steal a press; over the player it only
	// crowds.  Whichever of the two is roomier, keep it there.
	if (y < tail.y2)
		y = (foot - size >= tail.y2) ? tail.y2 : foot - size - 2;
	// The strip runs past the glass, so the pair is centred on the glass
	// rather than on the row of pages, which is wider than the eye can see.
	edit_pair(edit_mid(who->screen), y);
}

static void edit_scale_step(void *var, int32_t v) {
	(void)var;
	edit_scale = (int)v;
	edit_apply();
	// The strip the button stands in grows and shrinks with the step, so it is
	// laid again on every one of them rather than once at the end.
	edit_place();
}

// The step back, quick at first and settling into its size.  It used to lean the
// other way before it began -- past the full size, which no tile is ever drawn
// at -- so for the first sixth of a second the mode was on and nothing showed it.
static void edit_animate_in(void) {
	edit_words = TILE_EDIT_SCALE;
	lv_anim_t a;
	lv_anim_init(&a);
	lv_anim_set_var(&a, NULL);
	lv_anim_set_values(&a, edit_scale, TILE_EDIT_SCALE);
	lv_anim_set_time(&a, TILE_EDIT_MS);
	lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
	lv_anim_set_exec_cb(&a, edit_scale_step);
	lv_anim_start(&a);
}

// The way out, in one movement to the full size.  The mode is given back before
// the steps of this one are done, so the page is held on for their length -- see
// edit_lingering -- and the last step, the one at full size, is what lets go.
static void edit_settled(lv_anim_t *a) {
	(void)a;
	edit_lingering = NULL;
}

static void edit_animate(int to) {
	edit_words = to;
	lv_anim_t a;
	lv_anim_init(&a);
	lv_anim_set_var(&a, NULL);
	lv_anim_set_values(&a, edit_scale, to);
	lv_anim_set_time(&a, TILE_EDIT_MS);
	lv_anim_set_exec_cb(&a, edit_scale_step);
	lv_anim_set_completed_cb(&a, edit_settled);
	lv_anim_start(&a);
}

// ---------------------------------------------------------------------------
// The badge and the way out
// ---------------------------------------------------------------------------

static void edit_remove_cb(lv_event_t *e) {
	const tileedit_page_t *page = page_of(lv_event_get_current_target_obj(e));
	int index = (int)(intptr_t)lv_event_get_user_data(e);
	if (!page || page != cur || !page->take_away)
		return;
	page->take_away(index);
	if (page->rebuilt)
		page->rebuilt();
}

// A badge is a child of the tile it marks, and a tile is only taken apart when
// the page changes how many tiles it has: leaving the mode lays the same tiles
// down again, and a tile laid down again keeps the child it was given.  So the
// mark carries a tag of its own and the way out takes it off, rather than
// trusting a rebuild that does not always come.  The tag is the address of this
// byte in the badge's user data: LVGL 9.6 deprecates lv_obj_add_flag() and has
// no dedicated setter for the USER_n flags this used to be.
static const char edit_badge_tag;

static bool edit_is_badge(lv_obj_t *child) { return lv_obj_get_user_data(child) == (void *)&edit_badge_tag; }

// The marks off one tile, which is also what dressing a tile in the mode asks
// for first: a tile filled anew in the mode must gain a second mark on top of
// the one it already wore.
static void edit_tile_badges_off(lv_obj_t *tile) {
	for (int c = (int)lv_obj_get_child_count(tile) - 1; c >= 0; c--) {
		lv_obj_t *child = lv_obj_get_child(tile, c);
		if (edit_is_badge(child))
			lv_obj_delete(child);
	}
}

// ... and off every tile of the page, wherever the page keeps them.  A mark left
// on a page that is not under the eyes is a mark that walks back onto the screen
// the next time that page is shown.
static void edit_badges_clear(void) {
	const tileedit_page_t *who = edit_page();
	if (!who)
		return;
	int pages = who->pages ? who->pages() : 0;
	for (int p = 0; p < pages; p++) {
		lv_obj_t *grid = who->grid(p);
		if (!grid)
			continue;
		int children = (int)lv_obj_get_child_count(grid);
		for (int i = 0; i < children; i++) {
			lv_obj_t *tile = lv_obj_get_child(grid, i);
			if (edit_not_tile(tile))
				continue;
			edit_tile_badges_off(tile);
		}
	}
}

// The badge that takes a tile off the page, on the tile itself, the way the
// phones put a minus on everything that can be taken away.  A "minus" needs no
// word and no translator.
#define EDIT_BADGE_D 32   // the disc itself
#define EDIT_BADGE_IN 4   // and how far inside the tile's corner it stands
#define EDIT_BADGE_TOUCH 18   // what a finger may miss it by, towards the middle
static void edit_badge(lv_obj_t *tile, int index) {
	lv_obj_t *badge = lv_obj_create(tile);
	lv_obj_set_user_data(badge, (void *)&edit_badge_tag);
	lv_obj_set_size(badge, EDIT_BADGE_D, EDIT_BADGE_D);
	lv_obj_set_ext_click_area(badge, EDIT_BADGE_TOUCH);
	lv_obj_set_scrollable(badge, false);
	lv_obj_set_style_radius(badge, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(badge, sx_pal()->accent, 0);
	lv_obj_set_style_bg_opa(badge, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(badge, 0, 0);
	lv_obj_set_style_pad_all(badge, 0, 0);
	// The tile lays its own contents out in a column, and a corner mark is not
	// part of that column: without this the layout moves it back next to the
	// label and it stands on the left however it was asked to align.
	lv_obj_set_ignore_layout(badge, true);
	lv_obj_align(badge, LV_ALIGN_TOP_RIGHT, -EDIT_BADGE_IN, EDIT_BADGE_IN);
	// Drawn rather than written: a font's minus is a hair's breadth at this size.
	lv_obj_t *mark = lv_obj_create(badge);
	lv_obj_remove_style_all(mark);
	lv_obj_set_size(mark, 14, 3);
	lv_obj_set_style_radius(mark, 1, 0);
	lv_obj_set_style_bg_color(mark, sx_pal()->on_accent, 0);
	lv_obj_set_style_bg_opa(mark, LV_OPA_COVER, 0);
	lv_obj_set_clickable(mark, false);
	lv_obj_center(mark);
	lv_obj_add_event_cb(badge, edit_remove_cb, LV_EVENT_CLICKED, (void *)(intptr_t)index);
}

// Filling a list anew wipes it and lays the tiles down again, and the way out
// stands at the end of that list: it goes with it.  The mode is told, so that the
// next dressing puts it back under the last row.
static void edit_button_gone(lv_event_t *e) {
	lv_obj_t *gone = lv_event_get_target_obj(e);
	if (edit_done == gone)
		edit_done = NULL;
	if (edit_plus == gone)
		edit_plus = NULL;
}

// A round button of the strip: the accent disc, the glyph in it, and the two
// handlers every one of them needs -- its own answer, and the notice that it went
// away with the list it was standing in.
static lv_obj_t *edit_round(const lv_image_dsc_t *glyph, lv_event_cb_t answer) {
	lv_obj_t *button = lv_obj_create(cur->vertical && cur->scrolls ? cur->scrolls : cur->screen);
	lv_obj_set_size(button, 44, 44);
	lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(button, sx_pal()->accent, 0);
	lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
	lv_obj_set_style_border_width(button, 0, 0);
	lv_obj_set_style_pad_all(button, 0, 0);
	lv_obj_set_ignore_layout(button, true);
	lv_obj_t *mark = lv_image_create(button);
	lv_image_set_src(mark, glyph);
	lv_obj_set_style_image_recolor(mark, sx_pal()->on_accent, 0);
	lv_obj_set_style_image_recolor_opa(mark, LV_OPA_COVER, 0);
	lv_obj_center(mark);
	lv_obj_add_event_cb(button, answer, LV_EVENT_CLICKED, NULL);
	lv_obj_add_event_cb(button, edit_button_gone, LV_EVENT_DELETE, NULL);
	return button;
}

static void edit_button(void) {
	if (edit_done || !cur)
		return;
	// The page's own surface, or the list itself where the way out is to stand
	// at the end of the list and scroll with it.
	edit_done = edit_round(&icon_check, edit_done_cb);
	// Beside the way out, the way into the page's own place for adding a tile --
	// the sheet that adds to the launcher, or the settings page that moves, adds
	// and takes away: the mode is quick and carries only what a thumb can do
	// here.  A page with nothing to offer there has no plus.
	if (cur->settings)
		edit_plus = edit_round(&icon_plus, edit_settings_cb);
}

// The strip's buttons go with the mode: the screens are kept rather than thrown
// away, so nothing else takes them, and a button left behind would answer a press
// on a page that is not in the mode at all.
static void edit_buttons_away(void) {
	// The roomy foot belongs to the pair and goes with it; the list is left
	// exactly as the page made it.
	// Only if the list is still there: a page that made its list anew while the
	// mode was on has deleted the one this points at.
	if (edit_pad_obj && lv_obj_is_valid(edit_pad_obj))
		lv_obj_set_style_pad_bottom(edit_pad_obj, edit_pad_saved, 0);
	edit_pad_obj = NULL;
	if (edit_plus) {
		lv_obj_delete(edit_plus);
		edit_plus = NULL;
	}
	if (edit_done) {
		lv_obj_delete(edit_done);
		edit_done = NULL;
	}
}

static void edit_done_cb(lv_event_t *e) {
	(void)e;
	tileedit_close();
}

// The plus is a door rather than a toggle: the mode is put away the way a page
// being uncovered is put away anyway -- numbers straightened, no animation, which
// has nowhere to run when another page is going over it -- and the place this page
// adds tiles from, its sheet or its settings page, is opened on top.  Both sides
// read their lists when they are shown, so what is done there is here again
// without anything being carried over.
static void edit_settings_cb(lv_event_t *e) {
	(void)e;
	const tileedit_page_t *who = cur;
	if (!who || !who->settings || (who->can_add && !who->can_add()))
		return;
	tileedit_leave(who->screen);
	who->settings();
}

static void edit_set(bool on) {
	if (!cur || edit_mode == on)
		return;
	edit_mode = on;
	sx_toast_stand_low(on);
	if (on)
		lv_obj_update_layout(cur->screen);
	if (on) {
		// The way out may still be running if the mode is opened again within
		// its 200 ms: both would write edit_scale on every frame and the tiles
		// would shudder between them, and its last step would let go of
		// edit_lingering in the middle of this session.
		lv_anim_delete(NULL, edit_scale_step);
		edit_lingering = NULL;
		// The button is made before the step back begins so that it is on the
		// page while the strip it stands in opens under it.
		if (cur->mode_shown)
			cur->mode_shown(true);
		edit_button();
		edit_place();
		if (edit_plus)
			lv_obj_move_foreground(edit_plus);
		lv_obj_move_foreground(edit_done);
		edit_animate_in();
	} else {
		lv_anim_delete(NULL, edit_scale_step);   // a step still on its way would fight this
		// The steps of the way back ask the page where its tiles stand, and the
		// page is let go of before they are done: it is held here for their
		// length, on both pages, or the row of the launcher would keep the size
		// it had on the way out.
		edit_lingering = cur;
		// The marks go before the page grows back: a minus standing on a tile at
		// its full size is a minus the eye has nowhere to put.
		edit_badges_clear();
		edit_animate(256);
		edit_buttons_away();
		if (cur->mode_shown)
			cur->mode_shown(false);
	}
	if (cur->rebuilt)
		cur->rebuilt();
}

bool tileedit_open(void) {
	const tileedit_page_t *page = front_page();
	if (!page || page->pages() < 1)
		return false;
	if (cur && cur != page)   // another page left with its mode open, put it away
		tileedit_leave(cur->screen);
	edit_lingering = NULL;
	cur = page;
	edit_set(true);
	return true;
}

void tileedit_close(void) {
	if (!cur)
		return;
	edit_set(false);
	cur = NULL;
}

void tileedit_leave(lv_obj_t *screen) {
	if (!cur)
		return;
	// A page being put away says which one it is; a page that is not the one the
	// mode answers has nothing of ours lying on it.
	if (screen && cur->screen != screen)
		return;
	const tileedit_page_t *page = cur;
	// The page goes, so the buttons go with it, and the tiles are put back as
	// they stood: an animation has nowhere to run on a page that is already
	// away, so this one is settled here and now.
	edit_buttons_away();   /* screens are kept, so the buttons are deleted */
	carry_cancel(NULL);
	edit_lingering = NULL;   // nothing reaches a page that is being put away
	lv_anim_delete(NULL, edit_scale_step);
	// Said once the mode is over and not before: what steps back in -- the dots of
	// the launcher -- asks whether it is, and stayed away for as long as it was told
	// so.
	bool was_on = edit_mode;
	edit_mode = false;
	sx_toast_stand_low(false);
	edit_scale = edit_words = 256;
	if (was_on && page->mode_shown)
		page->mode_shown(false);
	edit_badges_clear();   // the page is kept, so the marks of the mode are kept with it
	edit_clear();
	cur = NULL;
}

bool tileedit_active(void) { return edit_mode; }
int tileedit_scale(void) { return edit_scale; }

// A page whose tiles were laid out again while the mode is on, or while the page
// is on its way back to full size, has to be told what it should look like: a
// fresh tile wears nothing.
void tileedit_dress(void) {
	if (!cur)
		return;
	lv_obj_update_layout(cur->screen);
	if (edit_mode) {
		// A list laid down anew took the way out with it: it goes back at the end
		// of the list, before the tiles are measured for the step back.
		if (!edit_done) {
			edit_button();
			lv_obj_move_foreground(edit_done);
		}
	}
	edit_apply();
	lv_obj_update_layout(cur->screen);
	edit_place();
}

// ---------------------------------------------------------------------------
// Carrying a tile to another place
//
// A hold is still a hold.  The grid already refuses the tap that follows a held
// tile, which is why nothing here has to defend a sheet from a click; what the
// finger does after the hold decides which of the two it was.  A hold that never
// moves says the list the page keeps for it, and only a held tile that travels is
// a carry.
//
// The page stops being scrollable while a tile is in the hand.  A page sliding
// away underneath a carried tile moves the places the tile can be put, which is
// the one thing a hand and a page must not disagree about; so the places offered
// are always the ones on the screen.
// ---------------------------------------------------------------------------

static lv_obj_t *carry_tile;      // the tile in the hand, none if there is no hold
static lv_obj_t *carry_slot;      // the tile whose place is offered
static int carry_index = -1;      // where the carried tile stands in the page's list
static int carry_into = -1;       // the drawn slot being offered, -1 for none
static lv_point_t carry_start;    // where the finger landed
static lv_area_t carry_own;       // where the tile stood on the glass when it was lifted
static lv_point_t carry_home;     // how far that lies from the stand-in's own corner
static bool carry_travelling;
static lv_obj_t *carry_grid;      // the grid the tile was lifted out of
// carry_ghost, the stand-in keeping its cell open, is declared at the top: the
// walks of a grid have to know it to step over it.

// A tile lifted out of a row leaves a hole the row closes at once: every tile
// after it moves up a cell and the page falls apart under the hand.  A stand-in of
// the same size is put in the cell instead, so the hole is what stays open, and
// the tiles do not stir until the carried one is put down.
static void carry_ghost_gone(lv_event_t *e) {
	if (carry_ghost == lv_event_get_target_obj(e))
		carry_ghost = NULL;
}
static int carry_child = -1;      // where in that grid it stood
static uint32_t carry_edge_since; // when the hand came into the turn-over zone
static uint32_t carry_edge_turned;// when the page last moved under it
static bool carry_edge_spent;     // the edge already gave its one step for this visit
static lv_timer_t *carry_edge_timer;

// The hand lets go of everything without judging anything: the tile went away
// with the page that held it, or the page was left, or the press was taken over.
// The tile is not touched here, which is also what makes it safe to say this when
// the tile itself is being deleted.
//
// The places a hand could take with it, written down at the press.  LVGL looks
// for what a drag scrolls by walking up from the object under the finger, so
// laying the page's own list aside is not enough: the grid the tile stands in is
// between the tile and that list, and it slides -- which is the desktop driving
// along behind a carried tile.  Every object from the tile to the top of the page
// keeps its scrollability in here for the length of the hand and takes it back
// after.  The page is one of them: a screen scrolls like anything else does, and
// the Music page holds more across than the glass shows, so a hand stopped at the
// grid would still find the whole page to shift sideways.
#define CARRY_LOCKS 16
static lv_obj_t *carry_lock[CARRY_LOCKS];
static bool carry_lock_had[CARRY_LOCKS];
static int carry_lock_n;

static void carry_unlock_scrolls(void) {
	for (int i = 0; i < carry_lock_n; i++) {
		if (carry_lock_had[i] && carry_lock[i] && lv_obj_is_valid(carry_lock[i]))
			lv_obj_set_scrollable(carry_lock[i], true);
	}
	carry_lock_n = 0;
}

static void carry_lock_scrolls(lv_obj_t *tile) {
	// Locks still held from an earlier press are given back first.  Recording
	// over them would note "not scrollable" for objects this very code made so,
	// and the page would never scroll again until it was rebuilt.
	carry_unlock_scrolls();
	lv_obj_t *o = tile;
	for (; o && carry_lock_n < CARRY_LOCKS; o = lv_obj_get_parent(o)) {
		carry_lock[carry_lock_n] = o;
		carry_lock_had[carry_lock_n] = lv_obj_is_scrollable(o);
		carry_lock_n++;
		lv_obj_set_scrollable(o, false);
	}
	if (o) {
		static bool warned;
		if (!warned) {
			warned = true;
			fprintf(stderr, "tileedit: a tile sits deeper than %d objects; the ones above still scroll"
				" under a carried tile (raise CARRY_LOCKS)\n", CARRY_LOCKS);
		}
	}
}

static void carry_cancel(lv_event_t *e) {
	bool home = false;
	if (carry_travelling && carry_grid && lv_obj_is_valid(carry_grid) && carry_tile && lv_obj_is_valid(carry_tile)
	    && lv_obj_get_parent(carry_tile) != carry_grid) {
		lv_obj_set_parent(carry_tile, carry_grid);
		home = !e; // said by a tile going away, the whole row is on its way out
	}
	if (carry_ghost && lv_obj_is_valid(carry_ghost))
		lv_obj_delete(carry_ghost);
	if (home) { // the page was left with the tile in the hand: back into its own cell
		lv_obj_set_ignore_layout(carry_tile, false);
		lv_obj_set_style_translate_x(carry_tile, 0, 0);
		lv_obj_set_style_translate_y(carry_tile, 0, 0);
		lv_obj_move_to_index(carry_tile, carry_child);
		edit_mark(carry_tile, false);
		if (carry_slot && lv_obj_is_valid(carry_slot))
			edit_mark(carry_slot, false);
	}
	carry_ghost = NULL;
	carry_tile = NULL;
	carry_slot = NULL;
	carry_index = -1;
	carry_into = -1;
	carry_travelling = false;
	carry_edge_since = 0;
	carry_edge_spent = false;
	if (carry_edge_timer) {
		lv_timer_delete(carry_edge_timer);
		carry_edge_timer = NULL;
	}
	carry_unlock_scrolls();
}

// Which place the hand at (mid_x, mid_y) is over: the nearest whole tile that is
// actually on the screen.  Back where it came from is not another tile's place:
// it is the tile's own, and coming back is not a move.
// The tile a slot is drawn in: the cells of the pages in order, a cell being a
// child of the grid.  The stand-in of a carried tile stands in a cell of its
// own, so the slot it stands in belongs to no tile and offers nothing.
static lv_obj_t *edit_tile_at_slot(int slot) {
	if (slot < 0)
		return NULL;
	int at = 0;
	int pages = cur->pages ? cur->pages() : 0;
	for (int p = 0; p < pages; p++) {
		lv_obj_t *grid = cur->grid(p);
		if (!grid)
			continue;
		int children = (int)lv_obj_get_child_count(grid);
		if (slot < at + children)
			return edit_not_tile(lv_obj_get_child(grid, slot - at)) ? NULL : lv_obj_get_child(grid, slot - at);
		at += children;
	}
	return NULL;
}

static int carry_target_at(int mid_x, int mid_y) {
	const tileedit_page_t *who = cur;
	if (!who)
		return -1;
	// The place it left goes with the page it is on: once the page has turned or
	// slid under the hand, that spot of the glass is some other tile's.  The
	// stand-in is what stays in the cell, so it is the one that is asked.
	lv_area_t own = carry_own;
	if (carry_ghost && lv_obj_is_valid(carry_ghost)) {
		lv_area_t cell;
		lv_obj_get_coords(carry_ghost, &cell);
		lv_area_move(&own, cell.x1 + carry_home.x - own.x1, cell.y1 + carry_home.y - own.y1);
	}
	if (mid_x >= own.x1 && mid_x <= own.x2 && mid_y >= own.y1 && mid_y <= own.y2)
		return -1;
	lv_obj_t *frame = who->scrolls ? who->scrolls : (who->anchor_grid ? who->anchor_grid() : NULL);
	if (!frame)
		return -1;
	lv_area_t view;
	lv_obj_get_coords(frame, &view);
	int best = -1;
	long nearest = 0;
	int slot = 0;
	int pages = cur->pages ? cur->pages() : 0;
	for (int p = 0; p < pages; p++) {
		lv_obj_t *grid = cur->grid(p);
		if (!grid)
			continue;
		// The cells of the grid, not its tiles: while a tile is in the hand the
		// stand-in stands in the hole's cell, and the places are known by the
		// cells the row is drawn in, hole included.
		int children = (int)lv_obj_get_child_count(grid);
		for (int i = 0; i < children; i++, slot++) {
			lv_obj_t *other = lv_obj_get_child(grid, i);
			if (edit_not_tile(other))
				continue;
			if (other == carry_tile)
				continue;
			if (cur->slot_place && cur->slot_place(slot) < 0)
				continue;
			lv_area_t a;
			lv_obj_get_coords(other, &a);
			// A tile of the page next to this one, or of the row above the
			// sight, is not a place a hand can aim at.
			if (cur->vertical) {
				if (a.y1 < view.y1 || a.y2 > view.y2)
					continue;
			} else if (a.x1 < view.x1 || a.x2 > view.x2)
				continue;
			long dx = (long)(a.x1 + a.x2) / 2 - mid_x;
			long dy = (long)(a.y1 + a.y2) / 2 - mid_y;
			long d = dx * dx + dy * dy;
			if (best < 0 || d < nearest) {
				nearest = d;
				best = slot;
			}
		}
	}
	return best;
}

// Where the carried tile is: a tile moved by style translate keeps the place the
// grid gave it, so the hand is that place plus what the tile was moved by.
static int carry_target(void) {
	if (!carry_tile)
		return -1;
	return carry_target_at((carry_own.x1 + carry_own.x2) / 2 + lv_obj_get_style_translate_x(carry_tile, 0),
			       (carry_own.y1 + carry_own.y2) / 2 + lv_obj_get_style_translate_y(carry_tile, 0));
}

// The hand came to the edge of what the page shows, so the page moves under it
// and the places beyond come into reach.  One move per visit: the edge answers
// once the hand has rested on it, and asks to be come back to before it answers
// again.  A hand that keeps leaning there is a hand looking for a place, not a
// wish to run on through every page there is -- that is the page driving along
// behind the tile, and the places the tile could be put down stop being the ones
// the eye was offered.  A timer rather than the finger's own events, because a
// hand holding still at an edge sends nothing to follow.
static void carry_edge_scan(void) {
	const tileedit_page_t *who = cur;
	if (!who || !carry_tile || !carry_travelling)
		return;
	lv_obj_t *frame = who->scrolls ? who->scrolls : (who->anchor_grid ? who->anchor_grid() : NULL);
	if (!frame)
		return;
	lv_area_t view;
	lv_obj_get_coords(frame, &view);
	int mid_x = (carry_own.x1 + carry_own.x2) / 2 + lv_obj_get_style_translate_x(carry_tile, 0);
	int mid_y = (carry_own.y1 + carry_own.y2) / 2 + lv_obj_get_style_translate_y(carry_tile, 0);

	// Which way the page has to move for the hand, how far the hand is from that
	// edge, and where a row of pages goes when it moves: a launcher turns to
	// another grid, so its answer is a page.
	int direction = 0;
	int wanted_page = -1;
	int dist;
	if (cur->vertical) {
		if (!cur->nudge)
			return;
		dist = (view.y2 - mid_y <= mid_y - view.y1) ? view.y2 - mid_y : mid_y - view.y1;
		direction = (view.y2 - mid_y <= mid_y - view.y1) ? 1 : -1;
	} else {
		if (!who->shown_page || !who->turn_page)
			return;
		dist = (view.x2 - mid_x <= mid_x - view.x1) ? view.x2 - mid_x : mid_x - view.x1;
		direction = (view.x2 - mid_x <= mid_x - view.x1) ? 1 : -1;
		int page = who->shown_page();
		int pages = who->pages ? who->pages() : 1;
		if ((direction > 0 && page + 1 >= pages) || (direction < 0 && page <= 0)) {
			carry_edge_since = 0;
			return;    // nothing that way: the edge has no answer, armed or not
		}
		wanted_page = page + direction;
	}
	if (dist > TILE_CARRY_EDGE) {
		carry_edge_since = 0;
		if (dist > TILE_CARRY_EDGE + TILE_CARRY_ARM)
			carry_edge_spent = false;   // the hand came back: the edge may serve again
		return;
	}
	if (carry_edge_spent)
		return;
	uint32_t now = lv_tick_get();
	if (!carry_edge_since) {
		carry_edge_since = now;
		return;
	}
	if (now - carry_edge_since < TILE_CARRY_DWELL || now - carry_edge_turned < TILE_CARRY_TURN_MS)
		return;
	carry_edge_turned = now;
	carry_edge_since = now;
	carry_edge_spent = true;
	if (wanted_page >= 0)
		who->turn_page(wanted_page);
	else
		who->nudge(direction);
}

static void carry_edge_timer_cb(lv_timer_t *timer) {
	(void)timer;
	carry_edge_scan();
}

static void carry_edge_watch(bool on) {
	if (on && !carry_edge_timer) {
		carry_edge_since = 0;
		carry_edge_turned = 0;
		carry_edge_spent = false;
		carry_edge_timer = lv_timer_create(carry_edge_timer_cb, 80, NULL);
	} else if (!on && carry_edge_timer) {
		lv_timer_delete(carry_edge_timer);
		carry_edge_timer = NULL;
	}
}

// The end of a carry.  The page is laid out again either way: a tile that found a
// new place because the list now runs in the other order, and a tile that came
// back because it is the only thing that puts it into the cell it was taken out
// of.  The tile goes back into the grid it came from first, so that the rebuild
// finds it there and takes it away with the ones it replaces -- a carried tile
// left lying on the page's surface would never be picked up.
static void carry_finished(bool moved) {
	const tileedit_page_t *page = cur;
	lv_obj_t *tile = carry_tile;
	lv_obj_t *grid = carry_grid;
	carry_cancel(NULL);
	if (!tile || !lv_obj_is_valid(tile) || !moved)
		return;
	if (!grid || !lv_obj_is_valid(grid))
		lv_obj_delete(tile);
	if (page && page->rebuilt)
		page->rebuilt();
}

static void carry_follow(void) {
	lv_indev_t *in = lv_indev_active();
	if (!in) {
		// No finger left to follow: the tile goes back where it came from.
		carry_finished(true);
		return;
	}
	lv_point_t now;
	lv_indev_get_point(in, &now);
	lv_obj_set_style_translate_x(carry_tile, now.x - carry_start.x, 0);
	lv_obj_set_style_translate_y(carry_tile, now.y - carry_start.y, 0);

	int slot = carry_target();
	if (slot == carry_into)
		return;
	if (carry_slot && lv_obj_is_valid(carry_slot))
		edit_mark(carry_slot, false);
	carry_slot = NULL;
	carry_into = -1;
	if (slot < 0)
		return;
	// The tile the slot is drawn in: the cells of the pages in order, the
	// stand-in's cell taking a slot of its own and offering nothing.
	lv_obj_t *offered = edit_tile_at_slot(slot);
	if (!offered)
		return;
	carry_slot = offered;
	carry_into = slot;
	edit_mark(offered, true);
}

// The launcher answers a hold at its own pace.  LVGL's 400 ms is a general
// number, and these pages are where a player lands the moment it wakes: 500 ms is
// what the phones this listener already knows answer at.  Asked for every pointer
// there is -- the panel, and in the simulator the mouse.
void tileedit_timing(void) {
	for (lv_indev_t *in = lv_indev_get_next(NULL); in; in = lv_indev_get_next(in))
		lv_indev_set_long_press_time(in, TILE_HOLD_MS);
}

// In the mode, the press itself is enough to know which tile a hand means: no
// hold has to be waited out, because the mode already said what the finger is
// for.  Outside it, a press stays a press.
static void carry_down(lv_event_t *e) {
	const tileedit_page_t *page = page_of(lv_event_get_current_target_obj(e));
	if (!edit_mode || !page || page != cur)
		return;
	lv_obj_t *tile = lv_event_get_current_target_obj(e);
	int index = (int)(intptr_t)lv_event_get_user_data(e);
	if (!tile || index < 0)
		return;
	if (carry_tile) {
		// A press while another is still held: a second finger, or a release
		// that never arrived.  A tile already travelling keeps its hand -- its
		// own release or press-lost ends it.  A hold that never moved is let go
		// of cleanly first (it has not left its grid, so nothing is rebuilt
		// under this event), and its locks are given back before new ones are
		// taken.
		if (carry_travelling)
			return;
		carry_cancel(NULL);
	}
	carry_tile = tile;
	carry_index = index;
	carry_into = -1;
	carry_slot = NULL;
	carry_travelling = false;
	lv_obj_get_coords(tile, &carry_own);
	lv_indev_t *in = lv_indev_active();
	if (in)
		lv_indev_get_point(in, &carry_start);
	else {
		carry_start.x = carry_own.x1;
		carry_start.y = carry_own.y1;
	}
	carry_lock_scrolls(tile);
}

static void carry_pressing(lv_event_t *e) {
	(void)e;
	if (!carry_tile)
		return;
	if (carry_travelling) {
		carry_follow();
		return;
	}
	lv_indev_t *in = lv_indev_active();
	if (!in) {
		carry_cancel(NULL);
		return;
	}
	lv_point_t now;
	lv_indev_get_point(in, &now);
	long dx = (long)now.x - carry_start.x;
	long dy = (long)now.y - carry_start.y;
	if (dx * dx + dy * dy < TILE_CARRY_SLOP * TILE_CARRY_SLOP) {
		return;
	}

	// The hold became a carry: the tile leaves its grid, comes forward above the
	// others and is dressed as something held in a hand.
	carry_travelling = true;
	// The tile leaves the page's layout, which keeps its cell empty -- an empty
	// cell is the place a hand can see the tile came from -- and it is laid on
	// the page's own surface, where the page can move under it without carrying
	// it off.  Its own place on the screen is kept exactly: the tile is lifted
	// where it lies, not moved to a corner of whatever it is laid over.
	lv_area_t where;
	lv_obj_get_coords(carry_tile, &where);
	carry_grid = lv_obj_get_parent(carry_tile);
	carry_child = (int)lv_obj_get_index(carry_tile);
	lv_obj_set_ignore_layout(carry_tile, true);
	lv_obj_set_parent(carry_tile, cur->screen);
	// The cell it came from keeps its size with a stand-in, put where the tile
	// stood: the row keeps its shape while the hand is on the way.
	carry_ghost = lv_obj_create(carry_grid);
	lv_obj_set_size(carry_ghost, lv_obj_get_width(carry_tile), lv_obj_get_height(carry_tile));
	lv_obj_set_style_bg_opa(carry_ghost, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(carry_ghost, 0, 0);
	lv_obj_set_style_shadow_width(carry_ghost, 0, 0);
	lv_obj_set_style_pad_all(carry_ghost, 0, 0);
	lv_obj_set_scrollable(carry_ghost, false);
	// No mark of its own: edit_not_tile() knows the stand-in by this pointer.
	lv_obj_add_event_cb(carry_ghost, carry_ghost_gone, LV_EVENT_DELETE, NULL);
	lv_obj_move_to_index(carry_ghost,
			     carry_child < (int)lv_obj_get_child_count(carry_grid) ? carry_child : -1);
	lv_obj_update_layout(carry_grid);
	lv_area_t cell;
	lv_obj_get_coords(carry_ghost, &cell);
	carry_home.x = where.x1 - cell.x1;
	carry_home.y = where.y1 - cell.y1;
	{
		lv_area_t sheet;
		lv_obj_get_coords(cur->screen, &sheet);
		lv_obj_set_pos(carry_tile, where.x1 - sheet.x1, where.y1 - sheet.y1);
	}
	edit_mark(carry_tile, true);
	carry_edge_watch(true);
	carry_follow();
}

// The hold answers now: either it is the list the page keeps for it, or the tile
// found a place and the two of them exchange theirs.  Everything is asked before
// the page is rebuilt, because the rebuild puts the tiles down anew and the tile
// in the hand is gone with the ones it replaces.
static void carry_released(lv_event_t *e) {
	const tileedit_page_t *page = page_of(lv_event_get_current_target_obj(e));
	(void)e;
	if (!carry_tile || !page || page != cur)
		return;
	int index = carry_index;
	int into = carry_into;
	if (!carry_travelling) {
		carry_finished(false);
		return;    // in the mode a tap is not a command: nothing opens
	}
	int to = (into >= 0 && cur->slot_place) ? cur->slot_place(into) : -1;
	if (to < 0 || index < 0 || to == index) {
		carry_finished(true);
		return;
	}
	if (cur->move_entry)
		cur->move_entry(index, to, edit_mode);
	char from_name[64] = "", to_name[64] = "";
	if (cur->named) {
		cur->named(index, from_name, sizeof(from_name));
		cur->named(to, to_name, sizeof(to_name));
	}
	carry_finished(true);
	if (cur->told_move)
		cur->told_move(index, to);
	if (cur->named && from_name[0] && to_name[0])
		fprintf(stderr, "%s: %s and %s changed places\n", cur->name, from_name, to_name);
}

// The same answer for a finger that leaves the tile instead of lifting it off:
// a carried tile that loses the press is put back where it came from, and a
// press-lost brings no click, so no page opens by accident either way.
static void carry_lost(lv_event_t *e) {
	(void)e;
	if (!carry_tile)
		return;
	carry_finished(carry_travelling);
}

// A hold that never became a carry is the page's own question about the tile; the
// mode keeps its list out until the page has been put back.
static void hold_cb(lv_event_t *e) {
	lv_obj_t *tile = lv_event_get_target_obj(e);
	const tileedit_page_t *page = page_of(tile);
	if (!page)
		return;
	// With the mode shut this is the first word about the hold, on the page the
	// tile is drawn on; the check that the page is the one the mode answers is
	// only meaningful while the mode runs, and asked before it, it is what kept
	// the launcher's list from ever opening.
	if (edit_mode && page != cur)
		return;
	if (page->busy && page->busy())
		return;
	lv_indev_t *in = (lv_indev_t *)lv_event_get_param(e);
	if (!in)
		in = lv_indev_active();
	// Waiting out the release is how the page keeps the tap that follows a hold
	// from opening something.  LVGL answers it by dropping the finger whole: no
	// PRESSING, no RELEASED, only a press-lost at the end -- and a tile in the
	// hand goes blind with it, standing where the finger left it a half second
	// ago.  While the mode answers this hand the tap opens nothing anyway: the
	// pages ask the same question of themselves before they open.
	if (in && !edit_mode)
		lv_indev_wait_release(in);
	// This LVGL sends the tap on the way out of a hold as well; the grid only
	// forgets it when it is told, and the page answering here is not the grid.
	gridpage_hold_answered();
	if (!edit_mode && page->told_hold)
		page->told_hold((int)(intptr_t)lv_event_get_user_data(e));
}

// ---------------------------------------------------------------------------
// Wiring a page's tiles
// ---------------------------------------------------------------------------

void tileedit_tile(lv_obj_t *tile, int index) {
	if (!tile || index < 0)
		return;
	// A hold is the beginning of a carry as much as of a list: which of the two it
	// became is only known when the finger comes off.
	lv_obj_add_event_cb(tile, hold_cb, LV_EVENT_LONG_PRESSED, (void *)(intptr_t)index);
	lv_obj_add_event_cb(tile, carry_pressing, LV_EVENT_PRESSING, NULL);
	// A press sliding off a held tile must not be re-searched for another object
	// on the way: that is how a page could take a finger out from under a carry.
	lv_obj_set_press_lock(tile, true);
	lv_obj_add_event_cb(tile, carry_down, LV_EVENT_PRESSED, (void *)(intptr_t)index);
	lv_obj_add_event_cb(tile, carry_released, LV_EVENT_RELEASED, NULL);
	lv_obj_add_event_cb(tile, carry_lost, LV_EVENT_PRESS_LOST, NULL);
	lv_obj_add_event_cb(tile, carry_cancel, LV_EVENT_DELETE, NULL);
	if (edit_mode && cur && page_of(tile) == cur) {
		// With the way to take it off the page on it.  One mark per tile: the
		// page is laid again whenever its list changes, and a tile that wore one
		// already would wear two.
		edit_tile_badges_off(tile);
		edit_badge(tile, index);
	} else if (!edit_mode) {
		// Out of the mode a tile is filled anew rather than made anew, so the
		// mark the mode left on it is nobody's business but ours.
		edit_tile_badges_off(tile);
	}
}

// The cell a hand carrying `index` would be offered at (x, y), -1 for none.  The
// state is stood in for the length of the question and put back after it, since
// the same walk answers both a hand and a harness with no finger on the glass.
int tileedit_offer(int index, int x, int y) {
	if (!cur)
		return -1;
	lv_obj_t *was_tile = carry_tile, *was_slot = carry_slot;
	lv_area_t was_own = carry_own;
	int was_into = carry_into, was_index = carry_index;
	bool was_travelling = carry_travelling;
	lv_obj_t *was_ghost = carry_ghost;

	carry_ghost = NULL;
	carry_tile = NULL;
	carry_slot = NULL;
	carry_into = -1;
	carry_index = index;
	carry_travelling = true;
	// The tile's own place is what the walk refuses; take it from the grid.  The
	// slots are counted exactly as carry_target_at() counts them -- every child
	// of every grid, in order, whether or not it is a tile -- so slot_place() is
	// asked the same numbers by a harness as by a finger.
	int at = 0, pages = cur->pages ? cur->pages() : 0;
	for (int p = 0; p < pages; p++) {
		lv_obj_t *grid = cur->grid(p);
		if (!grid)
			continue;
		int children = (int)lv_obj_get_child_count(grid);
		for (int i = 0; i < children; i++, at++) {
			lv_obj_t *child = lv_obj_get_child(grid, i);
			if (edit_not_tile(child))
				continue;
			if (!cur->slot_place || cur->slot_place(at) != index)
				continue;
			carry_tile = child;
			lv_obj_get_coords(carry_tile, &carry_own);
			int best = carry_target_at(x, y);
			carry_tile = was_tile;
			carry_slot = was_slot;
			carry_own = was_own;
			carry_into = was_into;
			carry_index = was_index;
			carry_travelling = was_travelling;
			carry_ghost = was_ghost;
			return best;
		}
	}
	carry_tile = was_tile;
	carry_slot = was_slot;
	carry_own = was_own;
	carry_into = was_into;
	carry_index = was_index;
	carry_travelling = was_travelling;
	carry_ghost = was_ghost;
	return -1;
}
