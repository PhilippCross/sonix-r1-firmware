#include "searchfield.h"

#include <stdlib.h>

#include "src/gui/fonts/fonts.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/settingsrow.h"
#include "src/gui/shell/sx_glyph.h"
#include "src/gui/shell/sx_styles.h"
#include "src/gui/shell/sx_tokens.h"
#include "src/system/core/lang.h"

// See searchfield.h.

#define ICON_ROOM 56  // the magnifier at the field's left
#define GLYPH_SIZE 26 // ...and its size
#define CLEAR_ROOM 60 // the cross at its right
#define KEYS_HEIGHT 316

typedef struct {
	lv_obj_t *clear, *glyph;
	keyboard_t *keyboard;
	void (*on_clear)(void);
} searchfield_t;

// Every field there is, so that a change of the text's size can fit the hints
// again: the pages stay built for good.
#define SEARCHFIELD_MAX 16
static lv_obj_t *fields[SEARCHFIELD_MAX];
static int field_count;

static void refit(void) {
	for (int i = 0; i < field_count; i++) {
		settingsrow_fit_placeholder(fields[i]);
	}
}

static searchfield_t *part_of(lv_obj_t *field) { return field ? lv_obj_get_user_data(field) : NULL; }

static void deleted_cb(lv_event_t *e) {
	lv_obj_t *field = lv_event_get_target(e);
	for (int i = 0; i < field_count; i++) {
		if (fields[i] == field) {
			fields[i] = fields[--field_count];
			break;
		}
	}
	free(lv_event_get_user_data(e));
}

// The cross is there only when there is something to clear.
static void changed_cb(lv_event_t *e) {
	lv_obj_t *field = lv_event_get_target(e);
	lv_obj_set_hidden(part_of(field)->clear, !lv_textarea_get_text(field)[0]);
}

static void clear_cb(lv_event_t *e) {
	lv_obj_t *field = lv_event_get_user_data(e);
	searchfield_t *part = part_of(field);
	if (part->on_clear) {
		part->on_clear();
		return;
	}
	lv_textarea_set_text(field, "");
	searchfield_begin(field);
}

lv_obj_t *searchfield_create(lv_obj_t *screen, gui_config_t *cfg, const char *hint) {
	searchfield_t *part = calloc(1, sizeof(*part));
	if (!part) {
		return NULL;
	}
	int top = settingsrow_content_top(cfg);
	lv_obj_t *field = lv_textarea_create(screen);
	lv_obj_set_user_data(field, part);
	lv_obj_add_event_cb(field, deleted_cb, LV_EVENT_DELETE, part);
	lv_textarea_set_one_line(field, true);
	// No limit to its length: with one, LVGL does not tell of a field that was
	// emptied, and the cross and the query the searches share would stay.
	lv_obj_set_size(field, cfg->screen_width - SX_BODY_PAD_L - SX_BODY_PAD_R, SEARCHFIELD_HEIGHT);
	lv_obj_set_scrollbar_mode(field, LV_SCROLLBAR_MODE_OFF);
	lv_obj_align(field, LV_ALIGN_TOP_LEFT, SX_BODY_PAD_L, top);
	lv_obj_add_style(field, &sx_style_surface, 0);
	lv_obj_add_style(field, &sx_style_text, 0);
	lv_obj_add_style(field, &sx_style_text2, LV_PART_TEXTAREA_PLACEHOLDER);
	lv_obj_set_style_radius(field, SEARCHFIELD_HEIGHT / 2, 0);
	lv_obj_set_style_border_width(field, 0, 0);
	lv_obj_set_style_shadow_width(field, 0, 0);
	lv_obj_set_style_pad_ver(field, (SEARCHFIELD_HEIGHT - lv_font_get_line_height(&font_ui_24)) / 2, 0);
	lv_obj_set_style_pad_left(field, ICON_ROOM, 0);
	lv_obj_set_style_pad_right(field, CLEAR_ROOM, 0);
	lv_obj_set_style_text_font(field, &font_ui_24, 0);
	lv_obj_add_event_cb(field, changed_cb, LV_EVENT_VALUE_CHANGED, NULL);
	keyboard_style_caret(field);

	lv_obj_t *glyph = part->glyph = lv_image_create(screen);
	lv_image_set_src(glyph, sx_glyph_sized(&icon_search, GLYPH_SIZE));
	lv_obj_add_style(glyph, &sx_style_icon2, 0);
	lv_obj_align(glyph, LV_ALIGN_TOP_LEFT, SX_BODY_PAD_L + 18, top + (SEARCHFIELD_HEIGHT - GLYPH_SIZE) / 2);
	lv_obj_set_clickable(glyph, false);

	part->clear = lv_btn_create(screen);
	lv_obj_remove_style_all(part->clear);
	lv_obj_set_size(part->clear, CLEAR_ROOM, SEARCHFIELD_HEIGHT);
	lv_obj_align(part->clear, LV_ALIGN_TOP_RIGHT, -SX_BODY_PAD_R, top);
	lv_obj_set_hidden(part->clear, true);
	lv_obj_add_event_cb(part->clear, clear_cb, LV_EVENT_CLICKED, field);
	lv_obj_t *cross = lv_image_create(part->clear);
	lv_image_set_src(cross, &icon_clear);
	lv_obj_add_style(cross, &sx_style_icon2, 0);
	lv_obj_center(cross);

	if (field_count == 0) {
		fonts_register_change(refit);
	}
	if (field_count < SEARCHFIELD_MAX) {
		fields[field_count++] = field;
	}
	searchfield_set_hint(field, hint);
	return field;
}

void searchfield_set_hint(lv_obj_t *field, const char *hint) {
	lv_textarea_set_placeholder_text(field, tr(hint));
	settingsrow_fit_placeholder(field);
}

void searchfield_on_clear(lv_obj_t *field, void (*clear)(void)) { part_of(field)->on_clear = clear; }

static keyboard_t *keys(lv_obj_t *field, const lv_image_dsc_t *accept, lv_event_cb_t on_accept) {
	return part_of(field)->keyboard = keyboard_create(lv_obj_get_parent(field), lv_display_get_horizontal_resolution(lv_display_get_default()), KEYS_HEIGHT, field, accept, NULL, on_accept, NULL);
}

keyboard_t *searchfield_keyboard(lv_obj_t *field, lv_event_cb_t on_accept) { return keys(field, &icon_search, on_accept); }

keyboard_t *searchfield_value(lv_obj_t *field, lv_event_cb_t on_accept) {
	lv_obj_set_hidden(part_of(field)->glyph, true);
	lv_obj_set_style_pad_left(field, 24, 0);
	return keys(field, &icon_check, on_accept);
}

void searchfield_begin(lv_obj_t *field) {
	searchfield_t *part = part_of(field);
	if (part->keyboard) {
		keyboard_reset(part->keyboard);
		keyboard_set_visible(part->keyboard, true);
	}
	lv_obj_add_state(field, LV_STATE_FOCUSED);
	lv_obj_send_event(field, LV_EVENT_FOCUSED, NULL);
}

lv_obj_t *searchfield_filters(lv_obj_t *screen) {
	lv_obj_t *bar = sx_box(screen);
	lv_obj_set_size(bar, lv_pct(100), SX_PILL_H);
	lv_obj_set_pos(bar, 0, SX_BODY_TOP + SEARCHFIELD_BELOW);
	lv_obj_set_style_pad_hor(bar, SX_BODY_PAD_L, 0);
	lv_obj_set_style_pad_column(bar, SX_PILL_GAP, 0);
	lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
	lv_obj_set_scrollable(bar, true);
	lv_obj_set_scroll_dir(bar, LV_DIR_HOR);
	lv_obj_set_scrollbar_mode(bar, LV_SCROLLBAR_MODE_OFF);
	lv_obj_set_scroll_chain_hor(bar, false);
	return bar;
}
