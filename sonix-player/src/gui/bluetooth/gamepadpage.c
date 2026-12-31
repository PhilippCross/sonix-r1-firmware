#include "gamepadpage.h"

#include <string.h>

#include "src/gui/fonts/fonts.h"
#include "src/gui/shell/settingsrow.h"
#include "src/gui/shell/switcher.h"
#include "src/gui/shell/sx_card.h"
#include "src/gui/shell/sx_styles.h"
#include "src/gui/shell/sx_tokens.h"
#include "src/gui/shell/toast.h"
#include "src/system/core/lang.h"
#include "src/system/input/gamepad.h"

lv_obj_t *gamepadpage_screen;

#define POLL_MS 30
#define DRAWING_W 400
#define DRAWING_H 232

static lv_obj_t *name_label, *say_label, *drawing, *shape[GAMEPAD_BUTTONS];
static lv_obj_t *teach_card, *reset_card, *skip_card, *cancel_card;
static lv_timer_t *poll_timer;

// The drawing, by the bits' numbers. The labels are what those four are called on every pad.
static const struct {
	int16_t x, y, w, h;
	const char *label;
} SHAPE[GAMEPAD_BUTTONS] = {
	{68, 78, 40, 40, NULL}, {68, 158, 40, 40, NULL}, {28, 118, 40, 40, NULL}, {108, 118, 40, 40, NULL}, // the cross
	{290, 160, 44, 44, NULL}, {332, 118, 44, 44, NULL}, {248, 118, 44, 44, NULL}, {290, 76, 44, 44, NULL}, // the four
	{16, 34, 112, 30, "L"}, {272, 34, 112, 30, "R"}, {28, 0, 88, 28, "L2"}, {284, 0, 88, 28, "R2"},
	{150, 84, 42, 20, NULL}, {208, 84, 42, 20, NULL}, {182, 116, 36, 36, NULL}, // Select, Start, Home
	{132, 188, 40, 40, NULL}, {228, 188, 40, 40, NULL}, // the sticks
};

// What is asked for, in this order. The other four are not needed for playing.
static const uint32_t ASKED[] = {SCREENLINK_PAD_UP, SCREENLINK_PAD_DOWN, SCREENLINK_PAD_LEFT, SCREENLINK_PAD_RIGHT, SCREENLINK_PAD_SOUTH, SCREENLINK_PAD_EAST, SCREENLINK_PAD_WEST, SCREENLINK_PAD_NORTH, SCREENLINK_PAD_L, SCREENLINK_PAD_R, SCREENLINK_PAD_SELECT, SCREENLINK_PAD_START, SCREENLINK_PAD_HOME};
#define ASKED_COUNT ((int)(sizeof(ASKED) / sizeof(ASKED[0])))
static int asking = -1; // which of them; -1: nothing is being shown by hand
static int shown[GAMEPAD_BUTTONS];

static void lit(uint32_t which) {
	static uint32_t now;
	for (int i = 0; i < GAMEPAD_BUTTONS; i++)
		if ((which ^ now) >> i & 1)
			lv_obj_set_state(shape[i], LV_STATE_CHECKED, which >> i & 1);
	now = which;
}

static void refresh(void) {
	static char drawn[64];
	char name[64];
	bool here = gamepad_name(name, sizeof(name)), asked = asking >= 0;
	if (!here)
		lv_label_set_text(name_label, tr("state_not_connected"));
	else if (strcmp(drawn, name) != 0 || strcmp(lv_label_get_text(name_label), name) != 0)
		lv_label_set_text(name_label, name[0] ? name : tr("gamepad"));
	lv_strlcpy(drawn, name, sizeof(drawn));
	const char *say = tr(asked ? "gamepad_press" : "gamepad_about");
	if (strcmp(lv_label_get_text(say_label), say) != 0)
		lv_label_set_text(say_label, say);
	sx_card_set_dim(drawing, !here);
	lv_obj_set_hidden(teach_card, asked || !here);
	lv_obj_set_hidden(reset_card, asked || !here || !gamepad_kept());
	lv_obj_set_hidden(skip_card, !asked);
	lv_obj_set_hidden(cancel_card, !asked);
}

static void ask(int which) {
	asking = which < ASKED_COUNT ? which : -1;
	if (which == 0)
		memset(shown, 0, sizeof(shown));
	if (which >= ASKED_COUNT) {
		gamepad_keep(shown);
		toast_success("gamepad_saved");
	}
	gamepad_learn(asking >= 0);
	lit(asking >= 0 ? ASKED[asking] : 0);
	refresh();
}

static void put(int what) {
	int bit = 0;
	while (ASKED[asking] >> bit != 1)
		bit++;
	for (int i = 0; what && i < GAMEPAD_BUTTONS; i++)
		if (shown[i] == what) // the same one again: a second press of the one before
			return;
	shown[bit] = what;
	ask(asking + 1);
}

static void poll_cb(lv_timer_t *timer) {
	(void)timer;
	static int count = -1;
	static uint32_t held;
	if (count != gamepad_count()) {
		count = gamepad_count();
		if (!count && asking >= 0) {
			asking = -1;
			gamepad_learn(false);
		}
		lit(0);
		refresh();
	}
	if (asking >= 0) {
		int what = gamepad_learned();
		if (what) {
			lv_display_trigger_activity(lv_obj_get_display(gamepadpage_screen));
			put(what);
		}
		return;
	}
	uint32_t now = gamepad_held();
	if (now & ~held)
		lv_display_trigger_activity(lv_obj_get_display(gamepadpage_screen));
	held = now;
	lit(now & ((1u << GAMEPAD_BUTTONS) - 1));
}

static void teach_cb(lv_event_t *e) {
	(void)e;
	ask(0);
}

static void skip_cb(lv_event_t *e) {
	(void)e;
	if (asking >= 0)
		put(0);
}

static void cancel_cb(lv_event_t *e) {
	(void)e;
	asking = -1;
	gamepad_learn(false);
	lit(0);
	refresh();
}

static void reset_cb(lv_event_t *e) {
	(void)e;
	gamepad_forget();
	refresh();
}

static void loaded_cb(lv_event_t *e) {
	(void)e;
	refresh();
	lv_timer_resume(poll_timer);
}

static void unloaded_cb(lv_event_t *e) {
	(void)e;
	lv_timer_pause(poll_timer);
	if (asking >= 0)
		cancel_cb(NULL);
}

static lv_obj_t *words(lv_obj_t *parent, const lv_font_t *font, lv_style_t *style) {
	lv_obj_t *label = lv_label_create(parent);
	lv_obj_set_width(label, lv_pct(100));
	lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
	lv_obj_add_style(label, style, 0);
	lv_obj_set_style_text_font(label, font, 0);
	lv_obj_set_style_pad_hor(label, 6, 0);
	return label;
}

static lv_obj_t *card(lv_obj_t *parent, const char *title, const char *note, lv_event_cb_t cb) {
	lv_obj_t *one = sx_card_create(parent);
	sx_card_title(one, tr(title));
	if (note)
		sx_card_subtitle(one, tr(note), false);
	sx_card_on_click(one, cb, NULL);
	return one;
}

void gamepadpage_init(gui_config_t *cfg) {
	lv_obj_t *page = settingsrow_page(gamepadpage_screen, cfg, "gamepad");
	name_label = words(page, &font_ui_24, &sx_style_text);
	say_label = words(page, &font_ui_20, &sx_style_text2);

	drawing = sx_card_create(page);
	lv_obj_t *pad = lv_obj_create(drawing);
	lv_obj_remove_style_all(pad);
	lv_obj_set_size(pad, DRAWING_W, DRAWING_H);
	lv_obj_set_scrollable(pad, false);
	lv_obj_set_clickable(pad, false);
	lv_obj_set_style_align(pad, LV_ALIGN_CENTER, 0);
	for (int i = 0; i < GAMEPAD_BUTTONS; i++) {
		shape[i] = lv_obj_create(pad);
		lv_obj_remove_style_all(shape[i]);
		lv_obj_set_pos(shape[i], SHAPE[i].x, SHAPE[i].y);
		lv_obj_set_size(shape[i], SHAPE[i].w, SHAPE[i].h);
		lv_obj_set_style_radius(shape[i], i < 4 ? 8 : LV_RADIUS_CIRCLE, 0);
		lv_obj_set_style_bg_opa(shape[i], LV_OPA_COVER, 0);
		lv_obj_add_style(shape[i], &sx_style_page, 0);
		lv_obj_add_style(shape[i], &sx_style_accent, LV_STATE_CHECKED);
		lv_obj_set_clickable(shape[i], false);
		lv_obj_set_scrollable(shape[i], false);
		if (SHAPE[i].label) {
			lv_obj_t *label = lv_label_create(shape[i]);
			lv_label_set_text(label, SHAPE[i].label);
			lv_obj_set_style_text_font(label, &font_ui_18, 0);
			lv_obj_add_style(label, &sx_style_text2, 0);
			lv_obj_center(label);
		}
	}

	teach_card = card(page, "gamepad_teach", "gamepad_teach_note", teach_cb);
	reset_card = card(page, "gamepad_reset", NULL, reset_cb);
	skip_card = card(page, "gamepad_skip", NULL, skip_cb);
	cancel_card = card(page, "cancel", NULL, cancel_cb);

	poll_timer = lv_timer_create(poll_cb, POLL_MS, NULL);
	lv_timer_pause(poll_timer);
	lv_obj_add_event_cb(gamepadpage_screen, loaded_cb, LV_EVENT_SCREEN_LOADED, NULL);
	lv_obj_add_event_cb(gamepadpage_screen, unloaded_cb, LV_EVENT_SCREEN_UNLOADED, NULL);
	refresh();
}
