#include "sx_mini.h"
#include "artview.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "src/gui/fonts/fonts.h"
#include "src/gui/nowplaying/player.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/keyboard.h"
#include "src/gui/shell/main_menu.h"
#include "src/gui/shell/switcher.h"
#include "src/gui/shell/sx_frame.h"
#include "src/gui/shell/sx_motion.h"
#include "src/gui/shell/sx_palette.h"
#include "src/gui/shell/sx_styles.h"
#include "src/gui/shell/sx_tokens.h"
#include "src/gui/shell/theme.h"
#include "src/system/core/config.h"
#include "src/system/core/lang.h"
#include "src/system/core/utils.h"

static lv_obj_t *slot;		// the 128 px band; takes the gestures
static lv_obj_t *card;		// the 112 px accent card in it
static lv_obj_t *cover;		// the tone plaque...
static lv_obj_t *cover_img; // ...and the thumbnail over it
static lv_obj_t *title;
static lv_obj_t *artist;
static lv_obj_t *text_box;
static lv_obj_t *compact_line;
static char title_text[512], artist_text[256];
static int mini_mode;
static bool layout_compact;
static int frame_width, frame_height;
static lv_indev_t *mini_press_indev;
static void apply_layout(void);
static void cancel_press(void);
static void fly_return(void);
static void fly_home(int32_t speed);
static void fly_set(int x);
// Which stage of the flight the card is in -- the fly, sx_mini.c. The words and
// the thumbnail are written above the fly's own section, so they need to see this
// much of it: the flight is halfway through when they change, and that is the
// word that sends the card home again.
enum { FLY_IDLE, FLY_OUT, FLY_WAIT, FLY_BACK };
static int fly_leg;
static void refresh_theme(void);
static void seek_hide(void);
static lv_obj_t *cover_glyph;
static lv_obj_t *play_disc;
static lv_obj_t *progress_track;
static lv_obj_t *play_area;
static lv_obj_t *play_icon;
static lv_obj_t *progress_fill;
static int progress_w; // the track's width, the fill's 100 %
static double progress_fraction;
static lv_obj_t *seek_panel, *seek_bar, *seek_fill, *seek_knob;
static lv_obj_t *seek_title, *seek_total, *seek_hint, *seek_bubble, *seek_time, *seek_delta;
static player_mini_seek_t seek_range;
static double seek_target;
static bool seek_active, press_moved;
static bool pull_active;

static bool has_track;
static bool live;
static bool playing;
static bool player_open;
static bool shown;

#define HIDDEN_SCREENS_MAX 16
static lv_obj_t *hidden_screens[HIDDEN_SCREENS_MAX];
static int hidden_screen_count;

lv_obj_t *sx_mini_obj(void) { return slot; }

bool sx_mini_visible(void) { return shown; }

bool sx_mini_has_track(void) { return has_track; }

int sx_mini_mode(void) { return mini_mode; }

static bool compact_mode(void) { return mini_mode == SX_MINI_COMPACT && lv_screen_active() != main_menu_screen; }

int sx_mini_slot_height(void) { return compact_mode() ? SX_MINI_COMPACT_SLOT_H : SX_MINI_SLOT_H; }

bool sx_mini_wants_cover(void) { return shown && !compact_mode(); }

bool sx_mini_set_mode(int mode) {
	mode = mode == SX_MINI_COMPACT ? SX_MINI_COMPACT : SX_MINI_NORMAL;
	if (mode == mini_mode)
		return false;
	cancel_press();
	mini_mode = mode;
	if (slot) {
		apply_layout();
		player_mini_mode_changed();
		sx_frame_slot_changed();
	}
	config_set_int("ui", "mini_player", mode);
	config_save();
	return true;
}

static bool screen_hides_mini(lv_obj_t *screen) {
	for (int i = 0; i < hidden_screen_count; i++) {
		if (hidden_screens[i] == screen) {
			return true;
		}
	}
	return false;
}

void sx_mini_hide_on_screen(lv_obj_t *screen) {
	if (!screen || screen_hides_mini(screen) || hidden_screen_count >= HIDDEN_SCREENS_MAX) {
		return;
	}
	hidden_screens[hidden_screen_count++] = screen;
	sx_mini_update_visibility();
}

static lv_obj_t *input_overlay_screen;

void sx_mini_input_overlay(lv_obj_t *screen, bool active) {
	if (active) {
		input_overlay_screen = screen;
	} else if (input_overlay_screen == screen) {
		input_overlay_screen = NULL;
	}
	sx_mini_update_visibility();
}

void sx_mini_update_visibility(void) {
	if (!slot) {
		return;
	}
	lv_obj_t *screen = lv_screen_active();
	bool want = has_track && !player_open && !screen_hides_mini(screen) && !keyboard_shown_on(screen) && screen != input_overlay_screen;
	bool changed = layout_compact != compact_mode();
	if (want == shown && !changed) {
		return;
	}
	if ((!want || changed) && !pull_active)
		cancel_press();
	if (changed) {
		apply_layout();
	}
	shown = want;
	lv_obj_set_hidden(slot, !want);
	if (changed) {
		player_mini_mode_changed();
	} else {
		player_mini_shown_changed();
	}
	sx_frame_slot_changed();
}

void sx_mini_player_shown(bool open) {
	player_open = open;
	sx_mini_update_visibility();
}

// ---------------------------------------------------------------------------
// What it shows
// ---------------------------------------------------------------------------

static bool remember_text(char *stored, size_t size, const char *value) {
	const char *source = value ? value : "";
	size_t count = strlen(source);
	if (count >= size) {
		count = size - 1;
		while (count && ((unsigned char)source[count] & 0xc0) == 0x80)
			count--;
	}
	if (strlen(stored) == count && memcmp(stored, source, count) == 0)
		return false;
	memcpy(stored, source, count);
	stored[count] = 0;
	return true;
}

static void compact_text(void) {
	if (!compact_line || !compact_mode())
		return;
	const char *name = title_text;
	const char *by = artist_text;
	// The source cache is canonical: LVGL DOT mode may alter display buffers.
	char line[sizeof(title_text) + sizeof(artist_text) + 5];
	snprintf(line, sizeof(line), "%s%s%s", name, name[0] && by[0] ? " \xC2\xB7 " : "", by);
	sx_set_text(compact_line, line);
}

void sx_mini_set_text(const char *track_title, const char *track_artist) {
	if (!slot) {
		return;
	}
	bool title_changed = remember_text(title_text, sizeof(title_text), track_title);
	bool artist_changed = remember_text(artist_text, sizeof(artist_text), track_artist);
	if (title_changed)
		lv_label_set_text(title, title_text);
	if (artist_changed)
		lv_label_set_text(artist, artist_text);
	lv_obj_set_hidden(artist, compact_mode() || !artist_text[0]);
	if (title_changed || artist_changed) {
		compact_text();
		if (fly_leg == FLY_WAIT)
			fly_return(); // the new words are here: the card may come back now
	}
}

void sx_mini_set_track(const char *track_title, const char *track_path, const char *track_artist, bool is_live) {
	if (!slot) {
		return;
	}
	if (seek_active)
		cancel_press();
	has_track = (track_path && track_path[0]) || is_live || (track_title && track_title[0]);
	live = is_live;
	sx_mini_set_text(track_title, track_artist);
	// A stream and a file can have the same playing state but different controls.
	lv_image_set_src(play_icon, playing ? (live ? &icon_stop : &icon_pause_small) : &icon_play_small);
	sx_mini_set_progress(0, 0);
	sx_mini_update_visibility();
	sx_frame_slot_changed(); // the idle cards follow whether anything is loaded
}

void sx_mini_set_playing(bool now_playing) {
	if (!play_icon || now_playing == playing) {
		return;
	}
	playing = now_playing;
	// A stream has no pause to come back from; the player shows stop there,
	// and so does this.
	lv_image_set_src(play_icon, playing ? (live ? &icon_stop : &icon_pause_small) : &icon_play_small);
}

void sx_mini_set_progress(double position, double total) {
	if (!progress_fill) {
		return;
	}
	if (seek_active && !player_mini_seek_valid(&seek_range))
		cancel_press();
	int w;
	if (live) {
		progress_fraction = 1;
		w = progress_w;
	} else if (!(total > 0) || !(position >= 0)) {
		progress_fraction = 0;
		w = 0;
	} else {
		double f = position / total;
		f = f < 0 ? 0 : (f > 1 ? 1 : f);
		progress_fraction = f;
		w = (int)(f * progress_w + 0.5);
	}
	// lv_obj_set_width() is a no-op for the same width: the line is redrawn
	// only when it grows by a pixel.
	lv_obj_set_width(progress_fill, w);
	lv_obj_set_hidden(progress_fill, w == 0);
}

void sx_mini_set_cover(const lv_image_dsc_t *thumbnail, uint32_t generation) {
	if (!cover_img || (thumbnail && !sx_mini_wants_cover())) {
		return;
	}
	if (thumbnail) {
		sx_artview_bind(cover_img, thumbnail, generation);
		if (thumbnail->header.w > 0) {
			lv_image_set_scale(cover_img, SX_MINI_COVER * LV_SCALE_NONE / thumbnail->header.w);
		}
		lv_obj_set_hidden(cover_img, false);
	} else {
		lv_obj_set_hidden(cover_img, true);
		sx_artview_detach(cover_img);
		lv_image_set_src(cover_img, NULL);
	}
	lv_obj_set_hidden(cover_glyph, thumbnail != NULL);
	sx_artview_refresh();
	if (thumbnail && fly_leg == FLY_WAIT)
		fly_return(); // ... or its cover, whichever of the two arrives first
}

// ---------------------------------------------------------------------------
// Gestures
// ---------------------------------------------------------------------------

static lv_point_t press_at;
static bool press_tracking;
static sx_track_t press_track; // the same finger, sideways, for its speed
static bool fly_drag;		   // the finger has the sleeve and the words under it

static void cancel_press(void) {
	if (pull_active) {
		pull_active = false;
		player_sheet_pull_end(false);
	}
	lv_indev_t *input = mini_press_indev;
	press_tracking = false;
	mini_press_indev = NULL;
	seek_hide();
	fly_drag = false;
	fly_home(0);
	if (input && lv_indev_get_state(input) == LV_INDEV_STATE_PRESSED)
		lv_indev_wait_release(input);
}

static void seek_hide(void) {
	if (!seek_active)
		return;
	seek_active = false;
	lv_obj_set_hidden(seek_panel, true);
	lv_obj_set_hidden(seek_bubble, true);
	lv_obj_set_hidden(card, false);
	lv_obj_set_hidden(play_area, false);
}

static void seek_paint(int finger_x) {
	double fraction = (seek_target - seek_range.start) / seek_range.length;
	int width = frame_width - 36;
	int pixels = (int)(fraction * width + 0.5);
	lv_obj_set_width(seek_fill, pixels);
	lv_obj_set_x(seek_knob, 18 + pixels - 9);
	char text[40], stamp[24];
	formatDoubleSeconds(seek_target - seek_range.start, stamp, sizeof(stamp));
	sx_set_text(seek_time, stamp);
	double before = seek_range.position - seek_range.start;
	if (before < 0)
		before = 0;
	// Match the two displayed whole-second positions, including chapter time.
	double delta = (double)(uint32_t)(seek_target - seek_range.start) - (double)(uint32_t)before;
	formatDoubleSeconds(delta < 0 ? -delta : delta, stamp, sizeof(stamp));
	snprintf(text, sizeof(text), "%c%s", delta < 0 ? '-' : '+', stamp);
	sx_set_text(seek_delta, text);
	int x = finger_x - 68;
	if (x < SX_MINI_MARGIN_SIDE)
		x = SX_MINI_MARGIN_SIDE;
	if (x > frame_width - SX_MINI_MARGIN_SIDE - 136)
		x = frame_width - SX_MINI_MARGIN_SIDE - 136;
	lv_obj_set_x(seek_bubble, x);
}

static void seek_build(void) {
	if (seek_panel)
		return;
	int w = frame_width, h = frame_height;
	// Temporary seek surfaces do not change the page's reserved bottom space.
	seek_panel = sx_box(lv_layer_top());
	lv_obj_add_style(seek_panel, &sx_style_mini, 0);
	lv_obj_set_size(seek_panel, w, SX_MINI_H);
	lv_obj_set_pos(seek_panel, 0, h - SX_MINI_SLOT_H);
	lv_obj_set_style_radius(seek_panel, SX_MINI_R, 0);
	sx_chrome_edge(seek_panel, SX_CHROME_MINI);
	seek_title = sx_label(seek_panel, &font_ui_24_bold, NULL);
	lv_obj_set_pos(seek_title, 18, 14);
	lv_obj_set_width(seek_title, w - 18 - 176);
	seek_total = sx_label(seek_panel, &font_ui_22, NULL);
	lv_obj_set_width(seek_total, 120);
	lv_obj_set_style_text_align(seek_total, LV_TEXT_ALIGN_RIGHT, 0);
	lv_obj_set_pos(seek_total, w - 18 - 120, 16);
	seek_hint = sx_label(seek_panel, &font_ui_18, NULL);
	lv_obj_set_pos(seek_hint, 18, 50);
	lv_obj_set_width(seek_hint, w - 36);
	seek_bar = sx_box(seek_panel);
	lv_obj_set_size(seek_bar, w - 36, 6);
	lv_obj_set_pos(seek_bar, 18, SX_MINI_H - 23);
	lv_obj_set_style_bg_opa(seek_bar, LV_OPA_20, 0);
	lv_obj_set_style_radius(seek_bar, 3, 0);
	seek_fill = sx_box(seek_bar);
	lv_obj_set_size(seek_fill, 0, 6);
	lv_obj_set_style_bg_opa(seek_fill, LV_OPA_COVER, 0);
	lv_obj_set_style_radius(seek_fill, 3, 0);
	seek_knob = sx_box(seek_panel);
	lv_obj_set_size(seek_knob, 18, 18);
	lv_obj_set_style_bg_opa(seek_knob, LV_OPA_COVER, 0);
	lv_obj_set_y(seek_knob, SX_MINI_H - 29);
	lv_obj_set_style_radius(seek_knob, LV_RADIUS_CIRCLE, 0);
	seek_bubble = sx_box(lv_layer_top());
	lv_obj_add_style(seek_bubble, &sx_style_mini, 0);
	lv_obj_set_size(seek_bubble, 136, 72);
	lv_obj_set_y(seek_bubble, h - SX_MINI_SLOT_H - 76);
	lv_obj_set_style_radius(seek_bubble, 12, 0);
	sx_chrome_edge(seek_bubble, SX_CHROME_FLOATING);
	seek_time = sx_label(seek_bubble, &font_ui_24_bold, NULL);
	lv_obj_set_width(seek_time, 124);
	lv_obj_set_style_text_align(seek_time, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_pos(seek_time, 6, 8);
	seek_delta = sx_label(seek_bubble, &font_ui_18, NULL);
	lv_obj_set_width(seek_delta, 124);
	lv_obj_set_style_text_align(seek_delta, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_pos(seek_delta, 6, 41);
	lv_obj_set_hidden(seek_panel, true);
	lv_obj_set_hidden(seek_bubble, true);
}

static void seek_show(void) {
	if (!player_mini_seek_begin(&seek_range))
		return;
	seek_build();
	refresh_theme();
	seek_active = true;
	fly_set(0); // a card caught on its way back is not the one to come back to
	seek_target = seek_range.position;
	if (seek_target < seek_range.start)
		seek_target = seek_range.start;
	if (seek_target >= seek_range.start + seek_range.length)
		seek_target = seek_range.start + seek_range.length - 0.001;
	char total[24];
	formatDoubleSeconds(seek_range.length, total, sizeof(total));
	sx_set_text(seek_total, total);
	sx_set_text(seek_title, tr("mini_seek_title"));
	sx_set_text(seek_hint, tr("mini_seek_release"));
	lv_obj_set_hidden(card, true);
	lv_obj_set_hidden(play_area, true);
	lv_obj_set_hidden(seek_panel, false);
	lv_obj_set_hidden(seek_bubble, false);
	lv_obj_move_foreground(seek_panel);
	lv_obj_move_foreground(seek_bubble);
	seek_paint(press_at.x);
}

// ---------------------------------------------------------------------------
// A track leaving the card sideways
//
// The mini player has changed the track on a sideways swipe for as long as it
// has had the swipe, and none of it could be seen: the words under the finger
// were simply other words a moment later, and a change nobody watched happen is
// a change nobody believes. So the sleeve and the words now leave in the
// direction the finger went and come back from the other side already carrying
// the new record -- the same story the player page tells with its row of three,
// told here out of two objects and without neighbours, because the mini is a
// card and not a shelf.
//
// The disc in its target at the right takes no part in it. It belongs to the
// player rather than to the track, and it is the one thing on the card a finger
// may already be resting over. The progress line along the top edge stays too:
// it is the new track's own, and it says so by starting again from nothing.
//
// Under the finger the parts go where it goes, and let go of they carry on at
// its speed (sx_motion.h). They used to follow a third of the way, so that a
// long drag left the flight some way to go; what does that now is that they are
// held short of the end of their travel, which itself is longer.
#define MINI_FLY_OUT_MS 220 // the whole travel, from rest; less for less of it, and for a fast finger
#define MINI_FLY_IN_MS 200	// the way back, which is the half that is read
#define MINI_FLY_HOME_MS 220
// Where the parts have thinned out to nothing (fly_set): the sleeve is off the
// card by then in any case, and the words are most of the way.
#define MINI_FLY_TRAVEL (frame_width * 2 / 3)
#define MINI_FLY_DRAG_MAX (MINI_FLY_TRAVEL * 3 / 4)

static int fly_x;	// how far the two parts stand from where they belong
static int fly_from; // where they stood when the finger came down
static int fly_dir; // -1: out to the left, which is the next track; +1: the previous
static int fly_pend;    // the change the fly is on its way to make; 0 once made
// The wait itself. The change is asked for and the mini player is told about it
// on the player's own schedule, which is a tick later rather than inside the
// call -- and a card arriving with the words of the track it just left would say
// the opposite of what happened. So the way back starts when the words or the
// thumbnail actually move (`fly_return`), with a timer behind it so that a card
// is never left standing off the screen because nothing looked different.
static lv_timer_t *fly_wait_timer;
#define MINI_FLY_WAIT_MS 350

// The two parts that belong to a track: the sleeve and the words. The card lays
// them out in a flex row, so they are moved by their translate, which the layout
// leaves alone, and not by their position, which it would take back on its next
// pass. They also thin out as they go, because a hard-edged object crossing the
// card reads as a wiper, and one dissolving reads as something leaving.
static void fly_set(int x)
{
	fly_x = x;
	int travel = MINI_FLY_TRAVEL;
	int away = x < 0 ? -x : x;
	if (away > travel) {
		away = travel;
	}
	lv_opa_t opa = (lv_opa_t)(LV_OPA_COVER * (travel - away) / travel);
	if (cover) {
		lv_obj_set_style_translate_x(cover, x, 0);
		lv_obj_set_style_opa(cover, opa, 0);
	}
	if (text_box) {
		lv_obj_set_style_translate_x(text_box, x, 0);
		lv_obj_set_style_opa(text_box, opa, 0);
	}
}

static void fly_exec(void *obj, int32_t v)
{
	(void)obj;
	fly_set((int)v);
}

// From where the parts stand to `to`, leaving at `speed` px/s to the right.
static void fly_throw(int to, int32_t speed, int full_ms, lv_anim_completed_cb_t done)
{
	lv_anim_delete(card, fly_exec);
	if (fly_x == to) {
		if (done) {
			done(NULL);
		}
		return;
	}
	lv_anim_t a;
	lv_anim_init(&a);
	lv_anim_set_var(&a, card);
	lv_anim_set_exec_cb(&a, fly_exec);
	sx_anim_throw(&a, fly_x, to, to > fly_x ? speed : -speed, MINI_FLY_TRAVEL, full_ms);
	lv_anim_set_completed_cb(&a, done);
	sx_anim_start(&a);
}

static void fly_cancel_wait(void)
{
	if (fly_wait_timer) {
		lv_timer_delete(fly_wait_timer);
		fly_wait_timer = NULL;
	}
}

// The flight is over. Said by the way back rather than by the finger, because a
// card left standing at FLY_BACK would never be asked to go anywhere again.
static void fly_in_done(lv_anim_t *a)
{
	(void)a;
	fly_leg = FLY_IDLE;
}

static void fly_wait_cb(lv_timer_t *timer)
{
	// One shot, so it is on its way out already; only the handle is ours to drop.
	fly_wait_timer = NULL;
	(void)timer;
	fly_return();
}

// The way back, from the side the record came from. Only the wait answers to it:
// two things say that the new record has arrived -- the words and the thumbnail --
// and whichever of them is second would otherwise throw the card out again from
// the far end, which is a flight away seen twice and an arrival never seen at all.
static void fly_return(void)
{
	if (fly_leg != FLY_WAIT) {
		return;
	}
	fly_leg = FLY_BACK;
	fly_cancel_wait();
	fly_set(-fly_dir * MINI_FLY_TRAVEL);
	lv_anim_t a;
	lv_anim_init(&a);
	lv_anim_set_var(&a, card);
	lv_anim_set_exec_cb(&a, fly_exec);
	lv_anim_set_values(&a, fly_x, 0);
	lv_anim_set_duration(&a, MINI_FLY_IN_MS);
	lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
	lv_anim_set_completed_cb(&a, fly_in_done);
	sx_anim_start(&a); // the new words and thumbnail are drawn in its first frame
}

// The parts back where they belong, unless a flight has them: at the end of
// every contact that changed nothing, whatever else it turned out to be.
static void fly_home(int32_t speed)
{
	if (fly_leg == FLY_IDLE && fly_x != 0) {
		fly_throw(0, speed, MINI_FLY_HOME_MS, NULL);
	}
}

// Which way a finger `dx` across and moving at `speed` px/s to the right turns
// the track: -1 the next one, +1 the previous one, 0 neither.
static int fly_dir_of(int dx, int32_t speed)
{
	int dir = dx < 0 ? -1 : 1;
	return sx_swipe_goes(dir * dx, SX_MINI_SWIPE_PX, dir * speed) ? dir : 0;
}

// `dir` is the way the finger went (fly_dir): left, -1, is the next track and
// right, +1, the previous one, as on the player's own row of sleeves.
static void fly_make_change(int dir)
{
	if (dir < 0) {
		player_screen_next();
	} else if (dir > 0) {
		player_screen_prev();
	}
}

// Out of the card, then the change, then back in. The change is made while the
// two parts stand off the card, so the new title and the new thumbnail are
// written where nobody can see them being written, and what arrives is the record
// itself rather than a blank waiting for it. A change with nothing behind it --
// the end of a list, nothing queued -- comes back wearing the same record, which
// reads as a shrug and not as a lie.
static void fly_out_done(lv_anim_t *a)
{
	(void)a;
	if (fly_leg != FLY_OUT) {
		return; // the finger took the flight over, and made the change with it
	}
	fly_leg = FLY_WAIT;
	int dir = fly_pend;
	fly_pend = 0;
	fly_make_change(dir);
	fly_wait_timer = lv_timer_create(fly_wait_cb, MINI_FLY_WAIT_MS, NULL);
	lv_timer_set_repeat_count(fly_wait_timer, 1);
}

// The decision, taken as the finger lets go.
static void fly_release(int dx, int32_t speed)
{
	fly_drag = false;
	int dir = fly_dir_of(dx, speed);
	if (!dir) {
		fly_home(speed); // not a throw: the card returns what it was shown
		return;
	}
	fly_dir = dir;
	fly_pend = dir;
	fly_leg = FLY_OUT;
	fly_throw(dir * MINI_FLY_TRAVEL, speed, MINI_FLY_OUT_MS, fly_out_done);
}

// A second swipe arriving while the first is still on its way does not unmake the
// change that swipe was going to make: the change is made then and there, and the
// two parts are put back under the new finger. Parts already on their way home
// are caught where they are.
static void fly_take_over(void)
{
	int pending = fly_pend;
	bool away = fly_leg == FLY_OUT || fly_leg == FLY_WAIT;
	fly_pend = 0;
	fly_drag = false;
	fly_leg = FLY_IDLE;
	fly_cancel_wait();
	lv_anim_delete(card, fly_exec);
	fly_make_change(pending);
	if (away) {
		fly_set(0);
	}
	fly_from = fly_x;
}

static void open_player(void) {
	if (!player_sheet_is_open()) {
		switch_screen(player_screen);
	}
}

static void slot_event_cb(lv_event_t *e) {
	lv_event_code_t code = lv_event_get_code(e);
	lv_indev_t *indev = lv_indev_active();
	if (!indev) {
		return;
	}
	lv_point_t p;
	lv_indev_get_point(indev, &p);

	if (code == LV_EVENT_PRESSED) {
		fly_take_over();
		press_at = p;
		sx_track_start(&press_track, p.x);
		press_tracking = true;
		mini_press_indev = indev;
		press_moved = false;
		return;
	}
	int dx = p.x - press_at.x;
	int dy = p.y - press_at.y;
	if (code == LV_EVENT_PRESSING && press_tracking) {
		sx_track_add(&press_track, p.x);
		if (seek_active) {
			if (!player_mini_seek_valid(&seek_range) || p.y < frame_height - SX_MINI_SLOT_H - 24) {
				cancel_press();
				return;
			}
			int width = frame_width - 36;
			seek_target = seek_range.position + (double)dx * seek_range.length / width;
			if (seek_target < seek_range.start)
				seek_target = seek_range.start;
			if (seek_target >= seek_range.start + seek_range.length)
				seek_target = seek_range.start + seek_range.length - 0.001;
			seek_paint(p.x);
		} else if (LV_ABS(dx) >= SX_SWIPE_LOCK_PX || LV_ABS(dy) >= SX_SWIPE_LOCK_PX) {
			press_moved = true;
			if (!pull_active && dy < -SX_DRAG_LOCK_PX && -dy > LV_ABS(dx)) {
				pull_active = true; // Preserve this contact when the mini gives way.
				if (!player_sheet_pull_begin(sx_mini_slot_height()))
					pull_active = false;
			}
			// The card's answer to the same finger. Once the sideways move is the
			// bigger one, and the sheet is not being pulled up out of this
			// contact, the sleeve and the words come under it: the throw at the end
			// then finishes a move that has already started, instead of starting a
			// move of its own after the fact. A stream has no queue to walk, so it
			// keeps its card where it is.
			if (!pull_active && !live &&
			    (fly_drag || (LV_ABS(dx) >= SX_SWIPE_LOCK_PX && LV_ABS(dx) > LV_ABS(dy)))) {
				fly_drag = true;
				fly_set(LV_CLAMP(-MINI_FLY_DRAG_MAX, fly_from + dx, MINI_FLY_DRAG_MAX));
			}
		}
		if (pull_active)
			player_sheet_pull_update(-dy);
		return;
	}
	if (code == LV_EVENT_LONG_PRESSED && press_tracking && !press_moved && !live) {
		seek_show();
		return;
	}
	if (code == LV_EVENT_PRESS_LOST) {
		fly_drag = false;
		fly_home(0); // a contact that went away is not a throw
		if (pull_active) {
			pull_active = false;
			player_sheet_pull_end(false);
		}
		if (seek_active) {
			cancel_press();
			return;
		}
		mini_press_indev = NULL;
		press_tracking = false;
		return;
	}
	if (code != LV_EVENT_RELEASED || !press_tracking) {
		return;
	}
	press_tracking = false;
	mini_press_indev = NULL;
	int32_t speed = sx_track_speed(&press_track);
	if (pull_active) {
		pull_active = false;
		fly_drag = false;
		fly_home(0);
		player_sheet_pull_end(dy < -SX_MINI_SWIPE_UP_PX && -dy > LV_ABS(dx));
		return;
	}
	if (seek_active) {
		double target = seek_target;
		seek_hide();
		if (player_mini_seek_commit(&seek_range, target))
			sx_mini_set_progress(target, seek_range.total);
		return;
	}
	bool tap = LV_ABS(dx) < SX_SWIPE_LOCK_PX && LV_ABS(dy) < SX_SWIPE_LOCK_PX;
	if (dy < -SX_MINI_SWIPE_UP_PX && -dy > LV_ABS(dx)) {
		fly_drag = false;
		fly_home(0);
		open_player();
	} else if (live) {
		// Nothing flies, but the finger is read the same way.
		int dir = fly_dir_of(dx, LV_ABS(dx) > LV_ABS(dy) ? speed : 0);
		if (dir) {
			fly_make_change(dir);
		} else if (tap) {
			open_player();
		}
	} else if (fly_drag || LV_ABS(dx) >= SX_MINI_SWIPE_PX) {
		// Let go short of a throw it goes home. Opening the player here would
		// punish the one gesture the finger plainly meant.
		fly_release(dx, speed);
	} else {
		fly_home(0);
		if (tap) {
			open_player();
		}
	}
}

static void play_clicked_cb(lv_event_t *e) {
	(void)e;
	if (shown && has_track)
		player_key_play_pause();
}

static void play_press_cb(lv_event_t *e) {
	lv_event_code_t code = lv_event_get_code(e);
	if (code == LV_EVENT_PRESSED)
		mini_press_indev = lv_indev_active();
	else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST)
		mini_press_indev = NULL;
}

// ---------------------------------------------------------------------------
// Building it
// ---------------------------------------------------------------------------

static void refresh_theme(void) {
	const sx_palette_t *p = sx_pal();
	sx_set_recolor(cover_glyph, sx_placeholder_ink(p->mini_cover_tone));
	lv_obj_set_style_text_color(title, p->mini_ink, 0);
	lv_obj_set_style_text_color(artist, p->mini_text2, 0);
	lv_obj_set_style_text_color(compact_line, p->mini_ink, 0);
	lv_obj_set_style_bg_color(play_disc, p->mini_action, 0);
	lv_obj_set_style_image_recolor(play_icon, p->mini_on_action, 0);
	lv_obj_set_style_border_color(cover, sx_mix(p->mini_ink, p->mini_bg, 65), 0);
	lv_obj_set_style_bg_color(progress_track, p->mini_ink, 0);
	lv_obj_set_style_bg_color(progress_fill, p->mini_action, 0);
	if (seek_panel) {
		lv_obj_t *labels[] = {seek_title, seek_total, seek_hint, seek_time, seek_delta};
		for (unsigned i = 0; i < sizeof(labels) / sizeof(labels[0]); i++)
			lv_obj_set_style_text_color(labels[i], p->mini_ink, 0);
		lv_obj_set_style_bg_color(seek_bar, p->mini_ink, 0);
		lv_obj_set_style_bg_color(seek_fill, p->mini_action, 0);
		lv_obj_set_style_bg_color(seek_knob, p->mini_action, 0);
	}
}

static void apply_layout(void) {
	bool compact = compact_mode();
	layout_compact = compact;
	int slot_h = sx_mini_slot_height();
	int card_h = compact ? SX_MINI_COMPACT_H : SX_MINI_H;
	lv_obj_set_size(slot, frame_width, slot_h);
	lv_obj_set_y(slot, frame_height - slot_h);
	lv_obj_set_height(card, card_h);
	progress_w = frame_width; // the whole panel, along the card's top edge
	lv_obj_set_width(progress_track, progress_w);
	lv_obj_align(progress_track, LV_ALIGN_TOP_LEFT, -SX_MINI_CARD_PAD, 0);
	lv_obj_set_width(progress_fill, (int)(progress_fraction * progress_w + 0.5));
	lv_obj_set_hidden(progress_fill, progress_fraction == 0);
	lv_obj_set_height(text_box, card_h);
	lv_obj_set_flex_grow(text_box, compact ? 0 : 1);
	lv_obj_set_width(text_box, compact ? frame_width - 2 * SX_MINI_CARD_PAD - SX_MINI_COMPACT_TARGET : 0);
	lv_obj_set_hidden(cover, compact);
	lv_obj_set_hidden(title, compact);
	lv_obj_set_hidden(artist, compact || !artist_text[0]);
	lv_obj_set_hidden(compact_line, !compact);
	if (compact) {
		// The full 64 px pause target stays inside the reserved 72 px band.
		lv_obj_set_parent(play_area, slot);
		lv_obj_set_ignore_layout(play_area, true);
		lv_obj_set_size(play_area, SX_MINI_COMPACT_TARGET, SX_MINI_COMPACT_TARGET);
		lv_obj_set_pos(play_area, frame_width - SX_MINI_CARD_PAD - SX_MINI_COMPACT_TARGET, (SX_MINI_COMPACT_SLOT_H - SX_MINI_COMPACT_TARGET) / 2);
	} else {
		// DOT mode may alter a label's display buffer; restore canonical text.
		lv_label_set_text(title, title_text);
		lv_label_set_text(artist, artist_text);
		lv_obj_set_parent(play_area, card);
		lv_obj_set_ignore_layout(play_area, false);
		lv_obj_set_pos(play_area, 0, 0);
		lv_obj_set_size(play_area, SX_MINI_PLAY_TARGET, SX_MINI_H);
		lv_obj_move_to_index(progress_track, -1);
	}
	int disc_h = compact ? SX_MINI_COMPACT_PLAY : SX_MINI_PLAY;
	lv_obj_set_size(play_disc, disc_h, disc_h);
	lv_obj_center(play_disc);
	lv_obj_center(play_icon);
	compact_text();
}

void sx_mini_init(gui_config_t *cfg) {
	if (slot) {
		return;
	}
	int w = (int)cfg->screen_width;
	int h = (int)cfg->screen_height;
	frame_width = w;
	frame_height = h;
	mini_mode = config_get_int("ui", "mini_player", SX_MINI_NORMAL) == SX_MINI_COMPACT ? SX_MINI_COMPACT : SX_MINI_NORMAL;

	slot = sx_box(lv_layer_top());
	lv_obj_set_size(slot, w, SX_MINI_SLOT_H);
	lv_obj_set_pos(slot, 0, h - SX_MINI_SLOT_H);
	// The margins around the card are the page's colour: a list scrolled
	// under the slot does not show through beside the card.
	lv_obj_add_style(slot, &sx_style_page, 0);
	// No margins: the card spans the panel edge to edge and touches the bottom.
	lv_obj_set_style_pad_top(slot, 0, 0);
	lv_obj_set_style_pad_hor(slot, 0, 0);
	lv_obj_set_style_pad_bottom(slot, 0, 0);
	// The slot takes the presses: the margins around the card are part of the
	// target, and nothing under the slot is reachable while it is up anyway.
	lv_obj_set_clickable(slot, true);
	lv_obj_set_press_lock(slot, true);
	lv_obj_set_event_bubble(slot, false);
	lv_obj_add_event_cb(slot, slot_event_cb, LV_EVENT_PRESSED, NULL);
	lv_obj_add_event_cb(slot, slot_event_cb, LV_EVENT_PRESSING, NULL);
	lv_obj_add_event_cb(slot, slot_event_cb, LV_EVENT_LONG_PRESSED, NULL);
	lv_obj_add_event_cb(slot, slot_event_cb, LV_EVENT_RELEASED, NULL);
	lv_obj_add_event_cb(slot, slot_event_cb, LV_EVENT_PRESS_LOST, NULL);
	lv_obj_set_hidden(slot, true);

	card = sx_box(slot);
	lv_obj_set_size(card, lv_pct(100), SX_MINI_H);
	lv_obj_add_style(card, &sx_style_mini, 0);
	lv_obj_set_style_radius(card, SX_MINI_R, 0);
	lv_obj_set_style_clip_corner(card, false, 0);
	lv_obj_set_flex_flow(card, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(card, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_hor(card, SX_MINI_CARD_PAD, 0);	// same inset as the home tiles

	sx_chrome_edge(card, SX_CHROME_MINI);

	cover = sx_box(card);
	lv_obj_set_size(cover, SX_MINI_COVER, SX_MINI_COVER);
	lv_obj_add_style(cover, &sx_style_mini_tone, 0);
	lv_obj_set_style_radius(cover, SX_MINI_COVER_R, 0);
	lv_obj_set_style_clip_corner(cover, true, 0);
	lv_obj_set_style_border_width(cover, 1, 0);
	cover_glyph = lv_image_create(cover);
	lv_image_set_src(cover_glyph, &icon_music2);
	sx_set_recolor(cover_glyph, lv_color_white());
	lv_obj_center(cover_glyph);
	cover_img = lv_image_create(cover);
	lv_obj_center(cover_img);
	lv_obj_set_hidden(cover_img, true);

	lv_obj_t *text = sx_box(card);
	text_box = text;
	lv_obj_set_height(text, SX_MINI_H);
	lv_obj_set_flex_grow(text, 1);
	lv_obj_set_style_pad_hor(text, 12, 0);
	lv_obj_set_flex_flow(text, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(text, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
	lv_obj_set_style_pad_row(text, 6, 0);

	title = sx_label(text, &font_ui_24_bold, NULL);
	lv_obj_set_width(title, lv_pct(100));
	lv_obj_set_style_text_color(title, lv_color_white(), 0);

	artist = sx_label(text, &font_ui_22, NULL);
	lv_obj_set_width(artist, lv_pct(100));

	compact_line = sx_label(text, &font_ui_22, NULL);
	lv_obj_set_width(compact_line, lv_pct(100));
	lv_obj_set_hidden(compact_line, true);

	// The disc sits in its own target; the standard geometry stays unchanged.
	play_area = lv_obj_create(card);
	lv_obj_remove_style_all(play_area);
	lv_obj_set_size(play_area, SX_MINI_PLAY_TARGET, SX_MINI_H);
	lv_obj_set_scrollable(play_area, false);
	lv_obj_set_event_bubble(play_area, false);
	lv_obj_add_event_cb(play_area, play_clicked_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_add_event_cb(play_area, play_press_cb, LV_EVENT_PRESSED, NULL);
	lv_obj_add_event_cb(play_area, play_press_cb, LV_EVENT_RELEASED, NULL);
	lv_obj_add_event_cb(play_area, play_press_cb, LV_EVENT_PRESS_LOST, NULL);

	lv_obj_t *disc = sx_box(play_area);
	play_disc = disc;
	lv_obj_set_size(disc, SX_MINI_PLAY, SX_MINI_PLAY);
	lv_obj_center(disc);
	lv_obj_set_style_radius(disc, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(disc, lv_color_white(), 0);
	lv_obj_set_style_bg_opa(disc, LV_OPA_COVER, 0);
	lv_obj_set_event_bubble(disc, false);

	play_icon = lv_image_create(disc);
	lv_image_set_src(play_icon, &icon_play_small);
	lv_obj_set_style_image_recolor_opa(play_icon, LV_OPA_COVER, 0);
	lv_obj_center(play_icon);

	// The progress line: 3 px across the whole panel, along the card's top edge.
	progress_w = w;
	lv_obj_t *track = sx_box(card);
	progress_track = track;
	lv_obj_set_ignore_layout(track, true);
	lv_obj_set_size(track, progress_w, SX_MINI_PROGRESS_H);
	lv_obj_align(track, LV_ALIGN_TOP_LEFT, -SX_MINI_CARD_PAD, 0);	// the line spans the panel, past the card's own padding
	lv_obj_set_style_radius(track, 0, 0);
	lv_obj_set_style_bg_color(track, lv_color_white(), 0);
	lv_obj_set_style_bg_opa(track, LV_OPA_20, 0);

	progress_fill = sx_box(track);
	lv_obj_set_size(progress_fill, 0, SX_MINI_PROGRESS_H);
	lv_obj_add_style(progress_fill, &sx_style_np_accent, 0);
	lv_obj_set_style_radius(progress_fill, 0, 0);
	lv_obj_set_hidden(progress_fill, true);

	apply_layout();
	refresh_theme();
	theme_register_refresh(refresh_theme);
}
