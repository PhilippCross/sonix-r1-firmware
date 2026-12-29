#ifdef SONIX_ZVUK

#include "zvukwavepage.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "lvgl/src/misc/lv_area_private.h"

#include "src/gui/fonts/fonts.h"
#include "src/gui/shell/settingsrow.h"
#include "src/gui/shell/switcher.h"
#include "src/gui/shell/sx_card.h"
#include "src/gui/shell/sx_styles.h"
#include "src/gui/shell/sx_tokens.h"
#include "src/gui/shell/theme.h"
#include "src/system/core/lang.h"
#include "src/system/streaming/zvukwaveset.h"

// See zvukwavepage.h.

lv_obj_t *zvukwave_screen;

static void (*applied_cb)(void);
static zvukwave_settings_t draft;

static lv_obj_t *page_column, *mood_card, *pad, *pad_corners[4], *knob;
static lv_obj_t *fame_value, *fame_slider;
static lv_obj_t *genres_card, *genre_pills[ZVUKWAVE_GENRES], *language_pills[ZVUKWAVE_LANGUAGES];
static lv_obj_t *buttons, *reset_button, *apply_button;

// ---------------------------------------------------------------------------
// the mood pad
// ---------------------------------------------------------------------------

#define PAD_TRAVEL 156 // up and down; across it is what the card's width leaves
#define PAD_INSET 34	// of the knob's middle from the pad's sides, at its farthest
#define PAD_WORD 10		// a corner's word from the top or the bottom
#define KNOB 48
#define KNOB_CORE 24
#define DOT_STEP 24
#define DOT 3
#define DOT_NEAR 8		// the size of a dot right by the knob
#define DOT_REACH 84	// how far from the knob the dots notice it
#define CENTRE_SNAP 5	// of ZVUKWAVE_PAD: let go this near the middle, it is the middle

// The same from the top and the bottom: past the words, which it never covers.
static int pad_inset_y(void) { return PAD_WORD + lv_obj_get_height(pad_corners[0]) + 2 + KNOB / 2; }

static lv_point_t knob_middle(void) {
	return (lv_point_t){PAD_INSET + (lv_obj_get_width(pad) - 2 * PAD_INSET) * draft.x / ZVUKWAVE_PAD, pad_inset_y() + PAD_TRAVEL * draft.y / ZVUKWAVE_PAD};
}

// The dots around the knob are drawn larger and in the accent colour: they move
// with it, so what is around it is painted again from where it was and where it is.
static void pad_invalidate(void) {
	lv_area_t c;
	lv_obj_get_coords(pad, &c);
	lv_point_t m = knob_middle();
	lv_area_t around = {c.x1 + m.x - DOT_REACH, c.y1 + m.y - DOT_REACH, c.x1 + m.x + DOT_REACH, c.y1 + m.y + DOT_REACH};
	lv_obj_invalidate_area(pad, &around);
}

static void pad_draw_cb(lv_event_t *e) {
	lv_layer_t *layer = lv_event_get_layer(e);
	lv_area_t c;
	lv_obj_get_coords(pad, &c);
	lv_point_t m = knob_middle();
	int w = lv_area_get_width(&c), h = lv_area_get_height(&c);
	lv_draw_rect_dsc_t dsc;
	lv_draw_rect_dsc_init(&dsc);
	dsc.radius = LV_RADIUS_CIRCLE;
	const theme_palette_t *t = theme();
	// The grid stands in the middle of the pad, whatever is left at its edges.
	int left = (w % DOT_STEP + DOT_STEP) / 2, top = (h % DOT_STEP + DOT_STEP) / 2;
	for (int y = top; y < h - DOT_STEP / 3; y += DOT_STEP) {
		for (int x = left; x < w - DOT_STEP / 3; x += DOT_STEP) {
			int dx = x - m.x, dy = y - m.y, away = dx * dx + dy * dy;
			int near = away < DOT_REACH * DOT_REACH ? 255 - 255 * away / (DOT_REACH * DOT_REACH) : 0;
			int size = DOT + (DOT_NEAR - DOT) * near / 255;
			lv_area_t dot = {c.x1 + x - size / 2, c.y1 + y - size / 2, 0, 0};
			dot.x2 = dot.x1 + size - 1;
			dot.y2 = dot.y1 + size - 1;
			lv_area_t seen;
			bool hidden = !lv_area_intersect(&seen, &dot, &layer->_clip_area);
			for (int i = 0; !hidden && i < 4; i++) { // nor through a word
				lv_area_t word;
				lv_obj_get_coords(pad_corners[i], &word);
				lv_area_increase(&word, 6, 0);
				hidden = lv_area_intersect(&seen, &dot, &word);
			}
			if (hidden) {
				continue;
			}
			dsc.bg_color = lv_color_mix(t->accent_text, t->text_secondary, (uint8_t)near);
			dsc.bg_opa = (lv_opa_t)(LV_OPA_40 + (LV_OPA_COVER - LV_OPA_40) * near / 255);
			lv_draw_rect(layer, &dsc, &dot);
		}
	}
}

static void paint_mood(void) {
	lv_point_t m = knob_middle();
	lv_obj_set_pos(knob, m.x - KNOB / 2, m.y - KNOB / 2);
	sx_card_subtitle(mood_card, tr(zvukwave_mood_key(&draft)), false);
}

static void move_knob(int x, int y) {
	x = LV_CLAMP(0, x, ZVUKWAVE_PAD);
	y = LV_CLAMP(0, y, ZVUKWAVE_PAD);
	if (x == draft.x && y == draft.y) {
		return;
	}
	pad_invalidate();
	draft.x = x;
	draft.y = y;
	paint_mood();
	pad_invalidate();
}

static void pad_cb(lv_event_t *e) {
	lv_event_code_t code = lv_event_get_code(e);
	lv_indev_t *indev = lv_indev_active();
	if ((code == LV_EVENT_PRESSED || code == LV_EVENT_PRESSING) && indev) {
		// The pad reaches into the strip the swipe back starts from.
		if (code == LV_EVENT_PRESSED) {
			back_gesture_blocked(true);
		}
		lv_point_t p;
		lv_area_t c;
		lv_indev_get_point(indev, &p);
		lv_obj_get_coords(pad, &c);
		int w = lv_area_get_width(&c) - 2 * PAD_INSET;
		move_knob(((p.x - c.x1 - PAD_INSET) * ZVUKWAVE_PAD + w / 2) / w, ((p.y - c.y1 - pad_inset_y()) * ZVUKWAVE_PAD + PAD_TRAVEL / 2) / PAD_TRAVEL);
		return;
	}
	if (code != LV_EVENT_RELEASED && code != LV_EVENT_PRESS_LOST && code != LV_EVENT_INDEV_RESET) {
		return;
	}
	back_gesture_blocked(false);
	if (LV_ABS(draft.x - ZVUKWAVE_CENTRE) <= CENTRE_SNAP && LV_ABS(draft.y - ZVUKWAVE_CENTRE) <= CENTRE_SNAP) {
		move_knob(ZVUKWAVE_CENTRE, ZVUKWAVE_CENTRE);
	}
}

static void pad_sized_cb(lv_event_t *e) {
	(void)e;
	paint_mood();
}

static void build_pad(lv_obj_t *card) {
	pad = lv_obj_create(card);
	lv_obj_remove_style_all(pad);
	lv_obj_add_style(pad, &sx_style_panel_press, 0);
	lv_obj_set_style_bg_opa(pad, LV_OPA_COVER, 0);
	lv_obj_set_style_radius(pad, SX_CARD_R, 0);
	lv_obj_set_width(pad, lv_pct(100));
	lv_obj_set_clickable(pad, true);
	lv_obj_set_scrollable(pad, false);
	lv_obj_set_scroll_chain(pad, false); // a finger on it moves the knob, never the page
	lv_obj_set_press_lock(pad, true);
	lv_obj_set_event_bubble(pad, false);
	lv_obj_add_event_cb(pad, pad_draw_cb, LV_EVENT_DRAW_MAIN, NULL);
	lv_obj_add_event_cb(pad, pad_cb, LV_EVENT_ALL, NULL);
	lv_obj_add_event_cb(pad, pad_sized_cb, LV_EVENT_SIZE_CHANGED, NULL);

	static const struct {
		const char *key;
		lv_align_t align;
		int dx, dy;
	} CORNERS[] = {
		{"zvuk_wave_energetic", LV_ALIGN_TOP_LEFT, 16, PAD_WORD},
		{"zvuk_wave_cheerful", LV_ALIGN_TOP_RIGHT, -16, PAD_WORD},
		{"zvuk_wave_sad", LV_ALIGN_BOTTOM_LEFT, 16, -PAD_WORD},
		{"zvuk_wave_calm", LV_ALIGN_BOTTOM_RIGHT, -16, -PAD_WORD},
	};
	for (size_t i = 0; i < sizeof(CORNERS) / sizeof(CORNERS[0]); i++) {
		lv_obj_t *label = lv_label_create(pad);
		lv_label_set_text(label, tr(CORNERS[i].key));
		lv_obj_set_style_text_font(label, &font_ui_20, 0);
		lv_obj_add_style(label, &sx_style_panel_text, 0);
		lv_obj_align(label, CORNERS[i].align, CORNERS[i].dx, CORNERS[i].dy);
		pad_corners[i] = label;
	}

	knob = sx_box(pad);
	lv_obj_set_size(knob, KNOB, KNOB);
	lv_obj_set_style_radius(knob, LV_RADIUS_CIRCLE, 0);
	lv_obj_add_style(knob, &sx_style_panel_accent, 0);
	lv_obj_set_style_bg_opa(knob, LV_OPA_COVER, 0);
	lv_obj_t *core = sx_box(knob);
	lv_obj_set_size(core, KNOB_CORE, KNOB_CORE);
	lv_obj_set_style_radius(core, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(core, lv_color_white(), 0);
	lv_obj_set_style_bg_opa(core, LV_OPA_COVER, 0);
	lv_obj_center(core);
}

// ---------------------------------------------------------------------------
// the rest of the settings
// ---------------------------------------------------------------------------

static void paint_fame(void) { lv_label_set_text(fame_value, tr(zvukwave_fame_key(draft.fame))); }

static void paint_genres(void) {
	for (int i = 0; i < ZVUKWAVE_GENRES; i++) {
		sx_pill_set_active(genre_pills[i], draft.genres & (1u << i));
	}
	sx_card_value(genres_card, draft.genres ? "" : tr("zvuk_wave_any_genre"));
}

static void paint_languages(void) {
	for (int i = 0; i < ZVUKWAVE_LANGUAGES; i++) {
		sx_pill_set_active(language_pills[i], i == (int)draft.language);
	}
}

static void paint(void) {
	lv_obj_update_layout(zvukwave_screen); // the words' size makes the pad's, and that places the knob
	lv_obj_set_height(pad, 2 * pad_inset_y() + PAD_TRAVEL);
	lv_obj_update_layout(zvukwave_screen);
	paint_mood();
	lv_obj_invalidate(pad);
	lv_slider_set_value(fame_slider, draft.fame + 1, LV_ANIM_OFF);
	paint_fame();
	paint_genres();
	paint_languages();
}

static void fame_cb(lv_event_t *e) {
	draft.fame = (zvukwave_fame_t)(lv_slider_get_value(lv_event_get_target_obj(e)) - 1);
	paint_fame();
}

static void genre_cb(lv_event_t *e) {
	if (switcher_back_drag_active()) {
		return;
	}
	draft.genres ^= 1u << (int)(intptr_t)lv_event_get_user_data(e);
	paint_genres();
}

static void language_cb(lv_event_t *e) {
	if (switcher_back_drag_active()) {
		return;
	}
	draft.language = (zvukwave_language_t)(intptr_t)lv_event_get_user_data(e);
	paint_languages();
}

static void reset_cb(lv_event_t *e) {
	(void)e;
	if (switcher_back_drag_active()) {
		return;
	}
	zvukwave_settings_default(&draft);
	paint();
}

static void apply_cb(lv_event_t *e) {
	(void)e;
	if (switcher_back_drag_active()) {
		return;
	}
	zvukwave_settings_save(&draft);
	applied_cb();
}

// ---------------------------------------------------------------------------
// the page
// ---------------------------------------------------------------------------

static lv_obj_t *button(const char *key, lv_event_cb_t cb, bool accent) {
	lv_obj_t *btn = lv_btn_create(buttons);
	sx_pill_style(btn);
	lv_obj_set_height(btn, SX_SHEET_BTN_H);
	lv_obj_set_style_radius(btn, SX_CARD_R, 0);
	lv_obj_set_style_pad_hor(btn, 16, 0);
	lv_obj_set_ext_click_area(btn, 0);
	lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, NULL);
	lv_obj_t *label = lv_label_create(btn);
	lv_obj_set_style_text_font(label, &font_ui_22, 0);
	lv_label_set_text(label, tr(key));
	lv_obj_center(label);
	if (accent) {
		sx_pill_set_active(btn, true);
	}
	return btn;
}

// Side by side, or one under the other where a word is wider than half the row.
static void fit_buttons(void) {
	int half = (lv_obj_get_content_width(buttons) - SX_CARD_GAP) / 2 - 2 * 16;
	bool narrow = fonts_word_width(lv_label_get_text(lv_obj_get_child(reset_button, 0)), &font_ui_22) > half || fonts_word_width(lv_label_get_text(lv_obj_get_child(apply_button, 0)), &font_ui_22) > half;
	lv_obj_set_flex_flow(buttons, narrow ? LV_FLEX_FLOW_COLUMN_REVERSE : LV_FLEX_FLOW_ROW);
	lv_obj_t *const both[] = {reset_button, apply_button};
	for (int i = 0; i < 2; i++) {
		lv_obj_set_flex_grow(both[i], narrow ? 0 : 1);
		lv_obj_set_width(both[i], narrow ? lv_pct(100) : 0);
	}
}

static void shown_cb(lv_event_t *e) {
	(void)e;
	paint();
	fit_buttons();
}

static void hidden_cb(lv_event_t *e) {
	(void)e;
	back_gesture_blocked(false); // the page can go from under a finger
}

static void build_page(gui_config_t *cfg) {
	lv_obj_t *column = page_column = settingsrow_page(zvukwave_screen, cfg, "zvuk_wave_settings");

	mood_card = sx_card_create(column);
	sx_card_title(mood_card, tr("zvuk_wave_mood"));
	sx_card_subtitle(mood_card, "", false);
	build_pad(mood_card);

	settingsrow_slider(column, "zvuk_wave_fame", 3, &fame_value, &fame_slider, fame_cb);

	genres_card = sx_card_create(column);
	sx_card_title(genres_card, tr("zvuk_wave_genres"));
	lv_obj_t *row = sx_card_pills(genres_card);
	// A width in pixels keeps the pills pills: several can be chosen, and what a
	// full-width row makes of them (sx_choice_reflow) is one choice of several.
	lv_obj_set_width(row, cfg->screen_width - 2 * cfg->padding - 2 * SX_CARD_PAD_H);
	for (int i = 0; i < ZVUKWAVE_GENRES; i++) {
		genre_pills[i] = sx_pill(row, tr(zvukwave_genre_key(i)), i, genre_cb);
	}

	lv_obj_t *card = sx_card_create(column);
	sx_card_title(card, tr("zvuk_wave_language"));
	row = sx_card_pills(card);
	for (int i = 0; i < ZVUKWAVE_LANGUAGES; i++) {
		language_pills[i] = sx_pill(row, tr(zvukwave_language_key((zvukwave_language_t)i)), i, language_cb);
	}

	buttons = sx_box(column);
	lv_obj_set_size(buttons, lv_pct(100), LV_SIZE_CONTENT);
	lv_obj_set_style_pad_gap(buttons, SX_CARD_GAP, 0);
	reset_button = button("reset", reset_cb, false);
	apply_button = button("lyrics_apply", apply_cb, true);

	lv_obj_add_event_cb(zvukwave_screen, shown_cb, LV_EVENT_SCREEN_LOAD_START, NULL);
	lv_obj_add_event_cb(zvukwave_screen, hidden_cb, LV_EVENT_SCREEN_UNLOADED, NULL);
	switcher_attach_back_gesture(zvukwave_screen);
	shown_cb(NULL);
}

void zvukwavepage_init(gui_config_t *cfg, void (*applied)(void)) {
	(void)cfg;
	applied_cb = applied;
	zvukwave_screen = lv_obj_create(NULL);
	gui_page_defer(zvukwave_screen, build_page);
}

void zvukwavepage_open(void) {
	zvukwave_settings_load(&draft);
	if (page_column) {
		lv_obj_scroll_to_y(page_column, 0, LV_ANIM_OFF);
	}
	switch_screen(zvukwave_screen);
}

#define SUMMARY_GENRES 3

void zvukwavepage_summary(char *out, size_t size) {
	zvukwave_settings_t s;
	zvukwave_settings_load(&s);
	if (zvukwave_settings_is_default(&s)) {
		snprintf(out, size, "%s", tr("zvuk_wave_anything"));
		return;
	}
	const char *parts[3 + SUMMARY_GENRES + 1];
	char rest[8];
	int n = 0, genres = 0;
	if (s.x != ZVUKWAVE_CENTRE || s.y != ZVUKWAVE_CENTRE) {
		parts[n++] = tr(zvukwave_mood_key(&s));
	}
	for (int i = 0; i < ZVUKWAVE_GENRES; i++) {
		if ((s.genres & (1u << i)) && ++genres <= SUMMARY_GENRES) {
			parts[n++] = tr(zvukwave_genre_key(i));
		}
	}
	if (genres > SUMMARY_GENRES) {
		snprintf(rest, sizeof(rest), "+%d", genres - SUMMARY_GENRES);
		parts[n++] = rest;
	}
	if (s.language != ZVUKWAVE_ANY_LANGUAGE) {
		parts[n++] = tr(zvukwave_language_key(s.language));
	}
	if (s.fame != ZVUKWAVE_ANY_FAME) {
		parts[n++] = tr(zvukwave_fame_key(s.fame));
	}
	size_t used = 0;
	out[0] = '\0';
	for (int i = 0; i < n && used < size; i++) {
		int wrote = snprintf(out + used, size - used, "%s%s", i ? " \xC2\xB7 " : "", parts[i]);
		used += wrote > 0 ? (size_t)wrote : 0;
	}
}

#endif /* SONIX_ZVUK */
