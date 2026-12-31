#include "screenpage.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "src/gui/fonts/fonts.h"
#include "src/gui/shell/powermenu.h"
#include "src/gui/shell/switcher.h"
#include "src/gui/shell/sx_mini.h"
#include "src/gui/shell/sx_palette.h"
#include "src/gui/shell/sx_toast.h"
#include "src/gui/shell/theme.h"
#include "src/gui/shell/toast.h"
#include "src/gui/shell/topbar.h"
#include "src/system/core/lang.h"
#include "src/system/device/power.h"
#include "src/system/input/gamepad.h"
#include "src/system/plugins/glass.h"
#include "src/system/plugins/plugins.h"
#include "src/system/plugins/pluginscreen.h"

#define LOOK_MS 100			// for something of the player's above it, and whether the screen may go dark
#define LOOK_DARK_MS 250	// the same while the screen is off
#define FRAME_MS 14			// less than a refresh of the panel
#define DEAF_MS 300			// a finger that closed a menu is not a tap on what was under it

static lv_obj_t *screen, *canvas, *wait_label;
static lv_timer_t *look_timer;
static lv_image_dsc_t picture;
static char plugin_id[PLUGIN_ID_SIZE], plugin_name[64], argument[512];
static unsigned run; // 0: nothing of ours runs
static bool waiting, held;
static volatile bool seen; // the gamepads' threads ask too
static uint32_t covered_until, drawn_at;

// ---------------------------------------------------------------------------
// its pictures
// ---------------------------------------------------------------------------

static void picture_async(void *unused) {
	(void)unused;
	if (!run || lv_screen_active() != screen)
		return;
	screenlink_area_t changed;
	const uint16_t *points = pluginscreen_picture(&changed);
	if (!points)
		return;
	picture.data = (const uint8_t *)points;
	if (!lv_obj_is_hidden(wait_label)) {
		lv_obj_set_hidden(wait_label, true);
		lv_obj_invalidate(canvas);
	}
	if (!changed.w || !changed.h)
		return;
	lv_area_t area = {changed.x, changed.y, changed.x + changed.w - 1, changed.y + changed.h - 1};
	lv_obj_invalidate_area(canvas, &area);
	// Shown now rather than when the refresh timer comes round: a film's picture has
	// its moment. Not twice within one refresh of the panel, which is still reading
	// the other half of the framebuffer.
	lv_timer_t *refresh = lv_display_get_refr_timer(lv_obj_get_display(screen));
	if (refresh && lv_tick_elaps(drawn_at) >= FRAME_MS)
		lv_timer_ready(refresh);
}

static void draw_cb(lv_event_t *e) {
	if (lv_event_get_code(e) == LV_EVENT_COVER_CHECK) {
		// So that nothing is drawn underneath only to be drawn over.
		if (picture.data)
			lv_event_set_cover_res(e, LV_COVER_RES_COVER);
		return;
	}
	if (!picture.data)
		return;
	drawn_at = lv_tick_get();
	lv_draw_image_dsc_t dsc;
	lv_draw_image_dsc_init(&dsc);
	dsc.src = &picture;
	lv_area_t area;
	lv_obj_get_coords(canvas, &area);
	lv_draw_image(lv_event_get_layer(e), &dsc, &area);
}

// ---------------------------------------------------------------------------
// texts for it: in the player's letters, every language of them
// ---------------------------------------------------------------------------

static const lv_font_t *font_for(int size, bool bold) {
	static const struct {
		int size;
		bool bold;
		const lv_font_t *font;
	} FONT[] = {{16, false, &font_ui_16}, {18, false, &font_ui_18}, {20, false, &font_ui_20}, {22, false, &font_ui_22}, {24, false, &font_ui_24}, {26, false, &font_ui_26}, {28, false, &font_ui_28}, {32, false, &font_ui_32}, {20, true, &font_ui_20_bold}, {22, true, &font_ui_22_bold}, {24, true, &font_ui_24_bold}, {26, true, &font_ui_26_bold}, {28, true, &font_ui_28_bold}, {32, true, &font_ui_32_bold}, {36, true, &font_ui_36_bold}, {64, true, &font_ui_64_bold}};
	const lv_font_t *best = &font_ui_22;
	int off = 1000;
	for (size_t i = 0; i < sizeof(FONT) / sizeof(FONT[0]); i++) {
		int d = LV_ABS(FONT[i].size - size);
		if (FONT[i].bold == bold && d < off) {
			off = d;
			best = FONT[i].font;
		}
	}
	return best;
}

static void write_async(void *unused) {
	(void)unused;
	screenlink_message_t what;
	uint8_t *to;
	if (!pluginscreen_writing(&what, &to))
		return;
	int width = LV_CLAMP(8, what.b, 800), lines = LV_CLAMP(1, what.c / SCREENLINK_LINES, 4);
	const lv_font_t *font = font_for(what.a, what.c & SCREENLINK_BOLD);
	// White on black, on a screen nobody sees: how white a point is, is how much of the
	// letter covers it.
	lv_obj_t *page = lv_obj_create(NULL), *label = lv_label_create(page);
	lv_obj_remove_style_all(label);
	lv_obj_set_style_bg_opa(label, LV_OPA_COVER, 0);
	lv_obj_set_style_bg_color(label, lv_color_black(), 0);
	lv_obj_set_style_text_color(label, lv_color_white(), 0);
	lv_obj_set_style_text_font(label, font, 0);
	lv_obj_set_style_text_align(label, what.c & SCREENLINK_CENTRE ? LV_TEXT_ALIGN_CENTER : LV_TEXT_ALIGN_LEFT, 0);
	lv_label_set_text(label, what.text);
	lv_obj_update_layout(label);
	int high = lv_font_get_line_height(font);
	if (lv_obj_get_width(label) > width) {
		lv_label_set_long_mode(label, lines > 1 ? LV_LABEL_LONG_WRAP : LV_LABEL_LONG_DOT);
		lv_obj_set_width(label, width);
		lv_obj_update_layout(label);
		if (lines == 1 || lv_obj_get_height(label) > high * lines) {
			lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
			lv_obj_set_height(label, high * lines);
		}
	}
	lv_draw_buf_t *drawn = lv_snapshot_take(label, LV_COLOR_FORMAT_RGB565);
	int w = 0, h = 0;
	if (drawn) {
		w = (int)drawn->header.w;
		h = (int)drawn->header.h;
		if ((uint32_t)(w * h) > SCREENLINK_TEXT_BYTES)
			h = (int)SCREENLINK_TEXT_BYTES / w;
		for (int y = 0; y < h; y++) {
			const uint16_t *from = (const uint16_t *)(drawn->data + (size_t)y * drawn->header.stride);
			for (int x = 0; x < w; x++) {
				uint8_t green = (from[x] >> 5) & 63;
				to[y * w + x] = (uint8_t)(green << 2 | green >> 4);
			}
		}
		lv_draw_buf_destroy(drawn);
	}
	lv_obj_delete(page);
	pluginscreen_written(w, h);
}

// ---------------------------------------------------------------------------
// fingers, and who has them
// ---------------------------------------------------------------------------

static volatile bool touched;

static void fingers(const screenlink_contact_t *at, int count) { // the glass's own thread
	touched = true;
	pluginscreen_touch(at, count);
}

static void pressed_on_pad(uint32_t held, int pads) { // a gamepad's own thread
	if (!seen)
		return;
	touched = true;
	pluginscreen_pad(held, pads);
}

// One finger, through LVGL: on the simulator, and when the panel's node does not open.
static void finger_cb(lv_event_t *e) {
	if (!run || !seen || glass_taken())
		return;
	lv_event_code_t code = lv_event_get_code(e);
	lv_point_t at;
	lv_indev_get_point(lv_indev_active(), &at);
	screenlink_contact_t one = {(int16_t)at.x, (int16_t)at.y, 0};
	bool down = code == LV_EVENT_PRESSED || code == LV_EVENT_PRESSING;
	static screenlink_contact_t last;
	if (code == LV_EVENT_PRESSING && !memcmp(&last, &one, sizeof(one)))
		return;
	last = one;
	pluginscreen_touch(&one, down ? 1 : 0);
}

// Something of the player's that is to be touched lies over it: the power menu, a
// question, the pull-down panel.
static bool covered(void) {
	if (powermenu_is_open())
		return true;
	lv_obj_t *const layers[] = {lv_layer_top(), lv_layer_sys()};
	int width = (int)picture.header.w, height = (int)picture.header.h;
	for (size_t l = 0; l < 2; l++)
		for (uint32_t i = 0; i < lv_obj_get_child_count(layers[l]); i++) {
			lv_obj_t *one = lv_obj_get_child(layers[l], (int32_t)i);
			lv_area_t area;
			lv_obj_get_coords(one, &area);
			int w = LV_MIN(area.x2, width - 1) - LV_MAX(area.x1, 0) + 1, h = LV_MIN(area.y2, height - 1) - LV_MAX(area.y1, 0) + 1;
			if (!lv_obj_is_hidden(one) && lv_obj_is_clickable(one) && w > 0 && h > 0 && w * h > width * height / 3)
				return true;
		}
	return false;
}

static void hold(bool on) {
	if (held != on)
		power_hold_screen_for_view(on);
	held = on;
}

static void look_cb(lv_timer_t *timer) {
	(void)timer;
	if (touched) {
		touched = false;
		lv_display_trigger_activity(lv_obj_get_display(screen));
	}
	// It is on its way out, and the panel comes back once the page is gone
	// (unloaded_cb): a second tap on the film's arrow is not one on the list.
	if (!run && lv_screen_active() != screen)
		return;
	if (covered() || !power_screen_is_on())
		covered_until = lv_tick_get() + DEAF_MS;
	bool now = run && (int32_t)(lv_tick_get() - covered_until) >= 0;
	if (now != seen) {
		seen = now;
		if (seen)
			glass_take((int)picture.header.w, (int)picture.header.h, fingers);
		else {
			glass_give_back();
			pluginscreen_touch(NULL, 0);
			pluginscreen_pad(0, gamepad_count());
		}
		pluginscreen_seen(seen);
		if (seen) // the message about it may have gone by while it was not
			pluginscreen_pad(gamepad_held(), gamepad_count());
	}
	hold(run && seen && pluginscreen_awake());
}

bool screenpage_is_open(void) { return run != 0; }

bool screenpage_key(gui_key_t key) {
	if (!run || !seen)
		return false;
	touched = true;
	if (key == GUI_KEY_PLAY_PAUSE)
		pluginscreen_key(SCREENLINK_KEY_PLAY);
	else if (key == GUI_KEY_NEXT)
		pluginscreen_key(SCREENLINK_KEY_NEXT);
	else if (key == GUI_KEY_PREV)
		pluginscreen_key(SCREENLINK_KEY_PREV);
	return true;
}

// ---------------------------------------------------------------------------
// coming and going
// ---------------------------------------------------------------------------

typedef struct {
	pluginscreen_end_t how;
	unsigned run;
} ended_t;

static void ended_async(void *user) {
	ended_t *ended = user;
	if (run && ended->run == run) {
		run = 0;
		if (ended->how == PLUGINSCREEN_NOT_HERE)
			toast_error("plugins_not_here");
		else if (ended->how != PLUGINSCREEN_LEFT)
			toast_error(ended->how == PLUGINSCREEN_DAMAGED ? "plugins_damaged" : "plugins_screen_failed");
		if (lv_screen_active() == screen)
			back_btn_cb(NULL);
	}
	free(ended);
}

static void ended_cb(pluginscreen_end_t how, unsigned which) {
	ended_t *ended = malloc(sizeof(*ended));
	if (ended) {
		*ended = (ended_t){how, which};
		gui_post_or_free(ended_async, ended);
	}
}

static void picture_cb(void) { gui_post_latest(picture_async, NULL); }
static void write_cb(void) { gui_post(write_async, NULL); }

static void say_async(void *user) {
	if (run)
		sx_toast(user);
	free(user);
}

static void say_cb(const char *text) {
	char *copy = strdup(text);
	if (copy)
		gui_post_or_free(say_async, copy);
}

static uint32_t rgb(lv_color_t color) { return lv_color_to_u32(color) & 0xffffffu; }

static void loaded_cb(lv_event_t *e) {
	(void)e;
	topbar_set_hidden(true);
	back_btn_force_hidden(true);
	if (!waiting)
		return;
	waiting = false;
	const theme_palette_t *now = theme();
	pluginscreen_look_t look = {
		.width = picture.header.w,
		.height = picture.header.h,
		.dark = theme_is_dark(),
		.text_size = fonts_text_size(),
		.background = rgb(now->screen_bg),
		.surface = rgb(now->surface),
		.text = rgb(now->text_primary),
		.dim = rgb(now->text_secondary),
		.accent = rgb(now->accent),
		.on_accent = rgb(now->on_accent),
	};
	static const pluginscreen_ops_t ops = {picture_cb, write_cb, say_cb, ended_cb};
	seen = false;
	covered_until = lv_tick_get();
	run = pluginscreen_start(plugin_id, argument, &look, &ops);
	if (!run) {
		toast_error("plugins_screen_failed");
		back_btn_cb(NULL);
		return;
	}
	lv_timer_resume(look_timer);
	gamepad_listen(pressed_on_pad);
}

static void unloaded_cb(lv_event_t *e) {
	(void)e;
	lv_timer_pause(look_timer);
	glass_give_back();
	run = 0;
	seen = false;
	gamepad_listen(NULL);
	hold(false);
	pluginscreen_leave();
	picture.data = NULL; // before the memory under it goes
	pluginscreen_forget();
	lv_obj_set_hidden(wait_label, false);
	back_btn_force_hidden(false);
	topbar_set_hidden(false);
}

static void build(void) {
	if (screen)
		return;
	screen = lv_obj_create(NULL);
	lv_obj_set_style_bg_color(screen, lv_color_black(), 0);
	lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
	lv_obj_set_scrollable(screen, false);
	wait_label = lv_label_create(screen);
	lv_obj_set_width(wait_label, lv_pct(80));
	lv_label_set_long_mode(wait_label, LV_LABEL_LONG_WRAP);
	lv_obj_set_style_text_align(wait_label, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_text_font(wait_label, &font_ui_24, 0);
	lv_obj_set_style_text_color(wait_label, lv_color_make(150, 150, 155), 0);
	lv_obj_center(wait_label);

	lv_display_t *display = lv_display_get_default();
	int width = lv_display_get_horizontal_resolution(display), height = lv_display_get_vertical_resolution(display);
	picture.header = (lv_image_header_t){.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565, .w = (uint32_t)width, .h = (uint32_t)height, .stride = (uint32_t)width * 2};
	picture.data_size = (uint32_t)(width * height * 2);
	canvas = lv_obj_create(screen);
	lv_obj_remove_style_all(canvas);
	lv_obj_set_size(canvas, width, height);
	lv_obj_set_pos(canvas, 0, 0);
	lv_obj_set_clickable(canvas, true);
	lv_obj_set_scrollable(canvas, false);
	lv_obj_add_event_cb(canvas, draw_cb, LV_EVENT_COVER_CHECK, NULL);
	lv_obj_add_event_cb(canvas, draw_cb, LV_EVENT_DRAW_MAIN, NULL);
	lv_obj_add_event_cb(canvas, finger_cb, LV_EVENT_PRESSED, NULL);
	lv_obj_add_event_cb(canvas, finger_cb, LV_EVENT_PRESSING, NULL);
	lv_obj_add_event_cb(canvas, finger_cb, LV_EVENT_RELEASED, NULL);
	lv_obj_add_event_cb(canvas, finger_cb, LV_EVENT_PRESS_LOST, NULL);

	sx_mini_hide_on_screen(screen);
	look_timer = lv_timer_create(look_cb, LOOK_MS, NULL);
	lv_timer_pause(look_timer);
	power_slow_in_standby(look_timer, LOOK_DARK_MS);
	lv_obj_add_event_cb(screen, loaded_cb, LV_EVENT_SCREEN_LOADED, NULL);
	lv_obj_add_event_cb(screen, unloaded_cb, LV_EVENT_SCREEN_UNLOADED, NULL);
}

void screenpage_open(const char *id, const char *name, const char *with) {
	build();
	snprintf(plugin_id, sizeof(plugin_id), "%s", id);
	snprintf(plugin_name, sizeof(plugin_name), "%s", name);
	snprintf(argument, sizeof(argument), "%s", with);
	lv_label_set_text(wait_label, plugin_name);
	waiting = true;
	switch_screen(screen);
}
