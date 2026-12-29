#include "powermenu.h"
#include "src/system/device/recoveryprep.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lvgl/lvgl.h"

#include "src/gui/shell/gui.h"
#include "src/gui/fonts/fonts.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/sx_motion.h"
#include "src/gui/shell/sx_styles.h"
#include "src/gui/shell/sx_tokens.h"
#include "src/gui/shell/theme.h"
#include "src/system/core/lang.h"
#include "src/system/device/power.h"

// ---------------------------------------------------------------------------
// The power menu: two slide-to-confirm pills and a round cancel button at the
// bottom that turns red under the finger. Sliding is the point: powering off a
// music player in a pocket must take a deliberate gesture, not a stray tap.
//
// 2.0: on the page's own colours, opaque -- the page background, the pills
// and the cancel button on the surface, the hints in the secondary colour --
// rather than a translucent black veil over whatever was on screen, which
// the platform would have to blend over the whole panel. The knobs keep their
// fixed colours: red to power off, blue to restart.
//
// The menu owns the finger while it is up. The gestures read off the pointer
// itself -- the swipe back from the left edge, whose strip runs under a quarter
// of each knob, and the pull to the search on the home screen -- ask
// powermenu_is_open() or where the press landed, and stand aside.
// ---------------------------------------------------------------------------

#define SLIDE_WIDTH 380
#define SLIDE_HEIGHT 76
#define SLIDE_KNOB 64
// The knob's centre runs this far, see slide_track_knob().
#define SLIDE_TRAVEL (SLIDE_WIDTH - SLIDE_HEIGHT)

// How far along (as a fraction of the track) the knob has to be on release.
#define SLIDE_COMMIT_PCT 70
// Or less, when it is thrown: this far along, by a finger that has itself come
// this many pixels and leaves at this speed. Well over what a flick is
// elsewhere (SX_FLICK_PX, SX_FLICK_SPEED): what follows cannot be undone.
#define SLIDE_THROW_PCT 35
#define SLIDE_THROW_PX 80
#define SLIDE_THROW_SPEED 800

// Horizontal inset of the knob's travel: LVGL runs the knob's CENTRE from
// edge to edge, which hangs half of it outside the pill at both ends. Padding
// the track by half a knob (plus a hair of margin) keeps it inside.
#define SLIDE_INSET (SLIDE_KNOB / 2 + 6)

// The arrows that say which way: three chevrons at the far end of the pill,
// each fainter than the next.
#define HINT_ARROWS 3
#define HINT_ARROW_STEP 14
#define HINT_ARROWS_W 72 // what they take off the label's room

#define CANCEL_SIZE 76

// Left alone this long, the menu goes away: opened by a key held down in a
// pocket, it would keep the screen lit until the battery ran out.
#define IDLE_CLOSE_MS 20000
#define IDLE_LOOK_MS 1000

// "Powering off" is on screen this long before the way down begins, which
// starts by taking the screen dark.
#define GOING_SHOWN_MS 700

static lv_obj_t *panel;
static lv_obj_t *cancel_button;
static lv_obj_t *cancel_label;
static lv_timer_t *idle_timer;
static bool opened_dark; // the screen was off, and goes off again if nobody comes

typedef struct {
	lv_obj_t *pill; // the visible track
	lv_obj_t *slider;
	lv_obj_t *knob_icon;
	int knob_icon_w; // real bitmap width: the two action icons are 56 px
	lv_obj_t *hint;	 // the label and the arrows, which fade together
	lv_obj_t *going; // what the pill says once the knob is home
	sx_track_t track;
	int32_t press_x;
	void (*action)(void);
} slide_t;

static slide_t slide_off;
static slide_t slide_reboot;
static slide_t *going; // slid all the way: its action is about to run

bool powermenu_is_open(void) { return panel && !lv_obj_is_hidden(panel); }

// ---------------------------------------------------------------------------
// opening and closing
// ---------------------------------------------------------------------------

static void slide_reset(slide_t *s);

static void hide(void) {
	if (panel) {
		lv_obj_set_hidden(panel, true);
	}
	if (idle_timer) {
		lv_timer_delete(idle_timer);
		idle_timer = NULL;
	}
	power_hold_screen_on(false);
	power_notify_activity();
}

static void idle_cb(lv_timer_t *timer) {
	(void)timer;
	if (going) {
		return;
	}
	if (!power_screen_is_on()) {
		hide(); // the power key put the screen out: as good as Cancel
		return;
	}
	if (lv_display_get_inactive_time(lv_display_get_default()) < IDLE_CLOSE_MS) {
		return;
	}
	printf("power: nobody at the power menu, closing it\n");
	hide();
	if (opened_dark) {
		power_screen_off();
	}
}

void powermenu_show(void) {
	if (recovery_prep_active())
		return;
	if (!panel || going) {
		return;
	}

	slide_reset(&slide_off);
	slide_reset(&slide_reboot);

	bool was_open = powermenu_is_open();
	lv_obj_set_hidden(panel, false);
	lv_obj_move_foreground(panel);
	power_hold_screen_on(true);
	lv_display_trigger_activity(lv_display_get_default());
	if (!idle_timer) {
		idle_timer = lv_timer_create(idle_cb, IDLE_LOOK_MS, NULL);
	}

	// The key held with the screen dark: the menu is up already, so it is what
	// the first frame shows.
	bool dark = !power_screen_is_on();
	if (dark || !was_open) {
		opened_dark = dark;
	}
	if (dark) {
		power_screen_on();
		lv_obj_move_foreground(panel); // the screensaver may have come up with it
	}
}

static void async_show_cb(void *unused) {
	(void)unused;
	powermenu_show();
}

void powermenu_request_show(void) { gui_post(async_show_cb, NULL); }

static void cancel_cb(lv_event_t *e) {
	(void)e;
	hide();
}

// ---------------------------------------------------------------------------
// the slide-to-confirm pills
// ---------------------------------------------------------------------------

// Keeps the knob icon riding on the knob: the slider's knob is drawn by LVGL
// at a position derived from the value, so the icon just mirrors that maths.
static void slide_track_knob(slide_t *s) {
	int value = lv_slider_get_value(s->slider);

	// The slider is SLIDE_HEIGHT narrower than the pill and centred in it, so
	// the knob's centre -- which LVGL runs from slider edge to slider edge --
	// travels [SLIDE_HEIGHT/2, SLIDE_WIDTH - SLIDE_HEIGHT/2] in pill
	// coordinates: always fully inside. The icon mirrors that in the pill.
	int knob_center = SLIDE_HEIGHT / 2 + (SLIDE_TRAVEL * value) / 100;
	lv_obj_align(s->knob_icon, LV_ALIGN_LEFT_MID, knob_center - s->knob_icon_w / 2, 0);

	// The hint fades as the knob approaches, exactly like the real thing: gone
	// by the point from which letting go is enough.
	int left = SLIDE_COMMIT_PCT - value;
	lv_obj_set_style_opa(s->hint, (lv_opa_t)(left > 0 ? LV_OPA_COVER * left / SLIDE_COMMIT_PCT : 0), 0);
}

static void slide_anim_cb(void *var, int32_t value) {
	slide_t *s = var;
	lv_slider_set_value(s->slider, value, LV_ANIM_OFF);
	slide_track_knob(s);
}

// The knob let go of: on to the end of the track, or home.
static void slide_run_to(slide_t *s, int32_t value, int32_t speed) {
	lv_anim_t a;
	lv_anim_init(&a);
	lv_anim_set_var(&a, s);
	lv_anim_set_exec_cb(&a, slide_anim_cb);
	sx_anim_throw(&a, lv_slider_get_value(s->slider), value, speed * 100 / SLIDE_TRAVEL, 100, SX_ANIM_THROW_MS);
	sx_anim_start(&a);
}

static void slide_reset(slide_t *s) {
	lv_anim_delete(s, slide_anim_cb);
	lv_obj_set_style_opa(s->pill, LV_OPA_COVER, 0);
	lv_obj_set_clickable(s->slider, true);
	lv_obj_set_hidden(s->going, true);
	lv_obj_set_hidden(cancel_button, false);
	lv_obj_set_hidden(cancel_label, false);
	slide_anim_cb(s, 0);
}

static void go_cb(lv_timer_t *timer) {
	(void)timer;
	slide_t *s = going;
	s->action();
	// Only a refusal comes back: see power_shutdown().
	going = NULL;
	hide();
}

// Slid all the way. The answer is on screen before anything else happens: the
// knob at the end, the other pill gone, and in this one what is being done.
static void slide_commit(slide_t *s, int32_t speed) {
	going = s;
	slide_run_to(s, 100, speed);
	lv_obj_set_clickable(slide_off.slider, false);
	lv_obj_set_clickable(slide_reboot.slider, false);
	// Transparent, not hidden: hidden, it would let this one move up its place.
	lv_obj_set_style_opa((s == &slide_off ? &slide_reboot : &slide_off)->pill, LV_OPA_TRANSP, 0);
	lv_obj_set_hidden(cancel_button, true);
	lv_obj_set_hidden(cancel_label, true);
	lv_obj_set_hidden(s->going, false);
	lv_timer_set_repeat_count(lv_timer_create(go_cb, GOING_SHOWN_MS, NULL), 1);
}

static void slide_event_cb(lv_event_t *e) {
	slide_t *s = lv_event_get_user_data(e);
	lv_event_code_t code = lv_event_get_code(e);
	if (going) {
		return;
	}

	if (code == LV_EVENT_VALUE_CHANGED) {
		slide_track_knob(s);
		return;
	}

	lv_point_t p = {0, 0};
	lv_indev_t *indev = lv_event_get_indev(e);
	if (indev) {
		lv_indev_get_point(indev, &p);
	}
	if (code == LV_EVENT_PRESSED) {
		lv_anim_delete(s, slide_anim_cb); // caught on its way home
		sx_track_start(&s->track, p.x);
		s->press_x = p.x;
	} else if (code == LV_EVENT_PRESSING) {
		sx_track_add(&s->track, p.x);
	} else if (code == LV_EVENT_PRESS_LOST) {
		slide_run_to(s, 0, 0); // taken by something else, not let go
	} else if (code == LV_EVENT_RELEASED) {
		sx_track_add(&s->track, p.x);
		int32_t speed = sx_track_speed(&s->track);
		int32_t value = lv_slider_get_value(s->slider);
		bool thrown = value >= SLIDE_THROW_PCT && p.x - s->press_x >= SLIDE_THROW_PX && speed >= SLIDE_THROW_SPEED;
		// Thrown back at the last moment, a change of mind counts wherever the
		// knob had got to.
		if (speed > -SX_FLICK_SPEED && (value >= SLIDE_COMMIT_PCT || thrown)) {
			slide_commit(s, speed);
		} else {
			slide_run_to(s, 0, -speed);
		}
	}
}

// One pill: a rounded container carrying the hint text, with a transparent
// slider inside it that is half a knob narrower on each side -- LVGL runs the
// knob's centre from slider edge to slider edge, so insetting the slider is
// what keeps the white disc inside the pill at both extremes.
static void make_slide(lv_obj_t *parent, slide_t *s, const lv_image_dsc_t *icon, lv_color_t knob_colour,
					   const char *text, const char *going_text, void (*action)(void)) {
	s->action = action;

	// The visible pill: the surface, round.
	s->pill = lv_obj_create(parent);
	lv_obj_remove_style_all(s->pill);
	lv_obj_set_size(s->pill, SLIDE_WIDTH, SLIDE_HEIGHT);
	lv_obj_set_style_radius(s->pill, LV_RADIUS_CIRCLE, 0);
	lv_obj_add_style(s->pill, &sx_style_surface, 0);
	lv_obj_set_scrollable(s->pill, false);

	// The instruction and the arrows, in what the knob leaves of the pill; they
	// fade as the knob advances.
	s->hint = lv_obj_create(s->pill);
	lv_obj_remove_style_all(s->hint);
	lv_obj_set_size(s->hint, SLIDE_TRAVEL, SLIDE_HEIGHT);
	lv_obj_align(s->hint, LV_ALIGN_RIGHT_MID, 0, 0);
	lv_obj_set_scrollable(s->hint, false);
	lv_obj_set_clickable(s->hint, false);

	// On two lines where the language needs them.
	lv_obj_t *label = lv_label_create(s->hint);
	lv_label_set_text(label, tr(text));
	lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_WRAP);
	lv_obj_set_width(label, SLIDE_TRAVEL - HINT_ARROWS_W);
	lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_font(label, &font_ui_22, 0);
	lv_obj_add_style(label, &sx_style_text2, 0);
	lv_obj_align(label, LV_ALIGN_LEFT_MID, 0, 0);

	for (int i = 0; i < HINT_ARROWS; i++) {
		lv_obj_t *arrow = lv_image_create(s->hint);
		lv_image_set_src(arrow, &icon_chevron_right);
		lv_obj_add_style(arrow, &sx_style_icon2, 0);
		lv_obj_set_style_image_opa(arrow, (lv_opa_t)(LV_OPA_COVER * (i + 1) / HINT_ARROWS), 0);
		lv_obj_align(arrow, LV_ALIGN_RIGHT_MID, -10 - (HINT_ARROWS - 1 - i) * HINT_ARROW_STEP, 0);
	}

	s->going = lv_label_create(s->pill);
	lv_label_set_text(s->going, tr(going_text));
	lv_obj_set_style_text_font(s->going, &font_ui_22, 0);
	lv_obj_add_style(s->going, &sx_style_text, 0);
	lv_obj_align(s->going, LV_ALIGN_CENTER, -SLIDE_HEIGHT / 2, 0);
	lv_obj_set_hidden(s->going, true);

	// The working part: invisible track, a coloured disc for a knob.
	s->slider = lv_slider_create(s->pill);
	lv_obj_set_size(s->slider, SLIDE_TRAVEL, SLIDE_HEIGHT);
	lv_obj_center(s->slider);
	lv_slider_set_range(s->slider, 0, 100);
	lv_slider_set_value(s->slider, 0, LV_ANIM_OFF);
	// Zero padding, or the theme's default insets shift the knob's travel and
	// the icon riding it ends up off the disc's centre.
	lv_obj_set_style_pad_all(s->slider, 0, LV_PART_MAIN);
	lv_obj_set_style_bg_opa(s->slider, LV_OPA_TRANSP, LV_PART_MAIN);
	lv_obj_set_style_bg_opa(s->slider, LV_OPA_TRANSP, LV_PART_INDICATOR);

	lv_obj_set_style_radius(s->slider, LV_RADIUS_CIRCLE, LV_PART_KNOB);
	lv_obj_set_style_bg_color(s->slider, knob_colour, LV_PART_KNOB);
	lv_obj_set_style_bg_opa(s->slider, LV_OPA_COVER, LV_PART_KNOB);
	lv_obj_set_style_pad_all(s->slider, (SLIDE_KNOB - SLIDE_HEIGHT) / 2, LV_PART_KNOB);
	lv_obj_set_style_shadow_width(s->slider, 0, LV_PART_KNOB);
	lv_obj_set_style_outline_width(s->slider, 0, LV_PART_KNOB);
	lv_obj_set_style_border_width(s->slider, 0, LV_PART_KNOB);

	// Drag only, never tap. A plain LVGL slider jumps its value to wherever the
	// finger presses, so one tap near the far end of the track would pass the
	// commit threshold -- exactly the careless gesture the pill exists to
	// prevent. With ADV_HITTEST the slider only answers a press that begins on
	// the knob, so the value can only be dragged to the end. A tap on the rest
	// of the pill does nothing.
	lv_obj_set_adv_hittest(s->slider, true);
	// The knob stays easy to grab: the extended area applies to its hit-test,
	// not to the track.
	lv_obj_set_ext_click_area(s->slider, SLIDE_HEIGHT / 2);

	lv_obj_add_event_cb(s->slider, slide_event_cb, LV_EVENT_VALUE_CHANGED, s);
	lv_obj_add_event_cb(s->slider, slide_event_cb, LV_EVENT_PRESSED, s);
	lv_obj_add_event_cb(s->slider, slide_event_cb, LV_EVENT_PRESSING, s);
	lv_obj_add_event_cb(s->slider, slide_event_cb, LV_EVENT_RELEASED, s);
	lv_obj_add_event_cb(s->slider, slide_event_cb, LV_EVENT_PRESS_LOST, s);

	// The icon rides the knob, drawn in the pill's coordinate space (the knob
	// itself cannot hold children): white on the coloured disc.
	s->knob_icon = lv_image_create(s->pill);
	lv_image_set_src(s->knob_icon, icon);
	// A touch smaller than the raw 56 px bitmap, so the disc keeps a clear
	// rim around the glyph. Scaling happens about the centre, so the
	// centring maths below is unaffected.
	lv_image_set_scale(s->knob_icon, 180);
	s->knob_icon_w = (int)icon->header.w;
	lv_obj_set_style_image_recolor(s->knob_icon, lv_color_white(), 0);
	lv_obj_set_style_image_recolor_opa(s->knob_icon, LV_OPA_COVER, 0);
	lv_obj_set_ignore_layout(s->knob_icon, true);

	slide_track_knob(s);
}

void powermenu_init(gui_config_t *cfg) {
	panel = lv_obj_create(lv_layer_top());
	lv_obj_remove_style_all(panel);
	lv_obj_set_size(panel, cfg->screen_width, cfg->screen_height);
	lv_obj_align(panel, LV_ALIGN_TOP_LEFT, 0, 0);
	// The page's own background, opaque: the menu owns the screen.
	lv_obj_add_style(panel, &sx_style_page, 0);
	lv_obj_set_scrollable(panel, false);
	lv_obj_set_clickable(panel, true); // nothing under it answers while it is up
	lv_obj_set_hidden(panel, true);

	// The two pills, upper third of the screen.
	lv_obj_t *pills = lv_obj_create(panel);
	lv_obj_remove_style_all(pills);
	lv_obj_set_size(pills, lv_pct(100), LV_SIZE_CONTENT);
	lv_obj_align(pills, LV_ALIGN_TOP_MID, 0, cfg->top_bar_height + 70);
	lv_obj_set_style_pad_row(pills, 26, 0);
	lv_obj_set_scrollable(pills, false);
	lv_obj_set_flex_flow(pills, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(pills, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

	make_slide(pills, &slide_off, &icon_power_off, lv_color_hex(SX_DANGER_BG), "powermenu_slide_to_power_off", "powermenu_powering_off", power_shutdown);
	// A fixed blue, deliberately not the accent: the two slides are power off
	// (red) and reboot (blue), and an accent taken from a red or orange cover
	// would make them impossible to tell apart at a glance.
	make_slide(pills, &slide_reboot, &icon_reboot, lv_color_hex(SX_ACC_BLUE), "powermenu_slide_to_restart", "powermenu_restarting", power_restart);

	// Cancel: a round button at the bottom centre that goes red under the
	// finger, with its label underneath.
	lv_obj_t *cancel = cancel_button = lv_btn_create(panel);
	lv_obj_remove_style_all(cancel);
	lv_obj_set_size(cancel, CANCEL_SIZE, CANCEL_SIZE);
	lv_obj_align(cancel, LV_ALIGN_BOTTOM_MID, 0, -84);
	lv_obj_set_style_radius(cancel, LV_RADIUS_CIRCLE, 0);
	lv_obj_add_style(cancel, &sx_style_surface, 0);
	lv_obj_set_style_bg_color(cancel, lv_color_hex(SX_DANGER_BG), LV_STATE_PRESSED);
	lv_obj_add_event_cb(cancel, cancel_cb, LV_EVENT_CLICKED, NULL);

	lv_obj_t *cancel_icon = lv_image_create(cancel);
	lv_image_set_src(cancel_icon, &icon_close);
	lv_obj_add_style(cancel_icon, &sx_style_icon, 0);
	lv_obj_center(cancel_icon);

	cancel_label = lv_label_create(panel);
	lv_label_set_text(cancel_label, tr("cancel"));
	lv_obj_set_style_text_font(cancel_label, &font_ui_22, 0);
	lv_obj_add_style(cancel_label, &sx_style_text2, 0);
	lv_obj_align(cancel_label, LV_ALIGN_BOTTOM_MID, 0, -46);
}
