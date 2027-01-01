#include "chart.h"

#include <stdlib.h>

#include "src/gui/fonts/fonts.h"
#include "src/gui/shell/sx_palette.h"
#include "src/gui/shell/sx_styles.h"

#define BARS_H 150	// of the tallest one
#define BAR_MOST 26 // wide
#define END 4		// the rounding of a bar's end

typedef struct {
	chart_bars_t of;
	lv_obj_t *line;
} bars_t;

static void text_at(lv_layer_t *layer, const char *text, int x, int y, int width, lv_text_align_t align) {
	lv_draw_label_dsc_t dsc;
	lv_draw_label_dsc_init(&dsc);
	dsc.font = &font_ui_18;
	dsc.color = sx_pal()->text2;
	dsc.text = text;
	dsc.text_local = 1;
	dsc.align = align;
	lv_area_t area = {x, y, x + width - 1, y + lv_font_get_line_height(&font_ui_18) - 1};
	lv_draw_label(layer, &dsc, &area);
}

static void block(lv_layer_t *layer, lv_color_t color, int radius, int x1, int y1, int x2, int y2) {
	lv_draw_rect_dsc_t dsc;
	lv_draw_rect_dsc_init(&dsc);
	dsc.bg_color = color;
	dsc.radius = radius;
	lv_area_t area = {x1, y1, x2, y2};
	lv_draw_rect(layer, &dsc, &area);
}

static void bars_cb(lv_event_t *e) {
	bars_t *bars = lv_event_get_user_data(e);
	lv_obj_t *obj = lv_event_get_current_target_obj(e);
	lv_event_code_t code = lv_event_get_code(e);
	if (code == LV_EVENT_DELETE) {
		free(bars);
		return;
	}
	lv_area_t at;
	lv_obj_get_coords(obj, &at);
	int count = bars->of.count, width = lv_area_get_width(&at);
	if (code == LV_EVENT_CLICKED) {
		lv_point_t point;
		lv_indev_get_point(lv_indev_active(), &point);
		bars->of.chosen = LV_CLAMP(0, (point.x - at.x1) * count / LV_MAX(width, 1), count - 1);
		if (bars->line)
			lv_label_set_text(bars->line, bars->of.say[bars->of.chosen]);
		lv_obj_invalidate(obj);
		return;
	}
	lv_layer_t *layer = lv_event_get_layer(e);
	long most = 1;
	for (int i = 0; i < count; i++)
		most = LV_MAX(most, bars->of.value[i]);
	lv_color_t quiet = sx_mix(sx_pal()->accent, sx_pal()->surface, 50);
	for (int i = 0; i < count; i++) {
		int left = at.x1 + width * i / count, right = at.x1 + width * (i + 1) / count, step = right - left;
		int wide = LV_MIN(step - 2, BAR_MOST), x = left + (step - wide) / 2, bottom = at.y1 + BARS_H - 1;
		int high = (int)((long long)bars->of.value[i] * BARS_H / most);
		bool chosen = i == bars->of.chosen;
		lv_color_t color = chosen ? sx_pal()->accent : quiet;
		if (bars->of.value[i] <= 0)
			block(layer, sx_pal()->press, 0, x, bottom - 1, x + wide - 1, bottom);
		else {
			high = LV_MAX(high, 3);
			block(layer, color, LV_MIN(END, wide / 2), x, bottom - high + 1, x + wide - 1, bottom);
			if (high > 2 * END) // the foot stands on the line, square
				block(layer, color, 0, x, bottom - END, x + wide - 1, bottom);
		}
		if (bars->of.label[i][0])
			text_at(layer, bars->of.label[i], left - 20, at.y1 + BARS_H + 6, step + 40, LV_TEXT_ALIGN_CENTER);
	}
}

lv_obj_t *chart_bars(lv_obj_t *parent, const chart_bars_t *of, lv_obj_t *line) {
	bars_t *bars = malloc(sizeof(*bars));
	if (!bars)
		return NULL;
	bars->of = *of;
	bars->line = line;
	lv_obj_t *obj = lv_obj_create(parent);
	lv_obj_remove_style_all(obj);
	lv_obj_set_size(obj, lv_pct(100), BARS_H + 6 + lv_font_get_line_height(&font_ui_18));
	lv_obj_set_scrollable(obj, false);
	lv_obj_set_clickable(obj, true);
	lv_obj_set_event_bubble(obj, true);
	lv_obj_add_event_cb(obj, bars_cb, LV_EVENT_DRAW_MAIN, bars);
	lv_obj_add_event_cb(obj, bars_cb, LV_EVENT_CLICKED, bars);
	lv_obj_add_event_cb(obj, bars_cb, LV_EVENT_DELETE, bars);
	if (line && of->chosen >= 0 && of->chosen < of->count)
		lv_label_set_text(line, of->say[of->chosen]);
	return obj;
}

#define CELL_H 20

static int grid_side(const chart_grid_t *grid) {
	int side = 0;
	for (int i = 0; i < grid->rows; i++) {
		lv_point_t size;
		lv_text_get_size(&size, grid->row[i], &font_ui_18, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
		side = LV_MAX(side, size.x);
	}
	return side ? side + 8 : 0;
}

static void grid_cb(lv_event_t *e) {
	chart_grid_t *grid = lv_event_get_user_data(e);
	if (lv_event_get_code(e) == LV_EVENT_DELETE) {
		free(grid);
		return;
	}
	lv_layer_t *layer = lv_event_get_layer(e);
	lv_area_t at;
	lv_obj_get_coords(lv_event_get_current_target_obj(e), &at);
	int side = grid_side(grid), left = at.x1 + side, width = lv_area_get_width(&at) - side, step = CELL_H + 2;
	for (int row = 0; row < grid->rows; row++) {
		int y = at.y1 + row * step;
		if (grid->row[row][0])
			text_at(layer, grid->row[row], at.x1, y + (CELL_H - lv_font_get_line_height(&font_ui_18)) / 2, side, LV_TEXT_ALIGN_LEFT);
		for (int i = 0; i < grid->columns; i++) {
			int level = grid->level[row][i];
			lv_color_t color = level ? sx_mix(sx_pal()->accent, sx_pal()->surface, (uint8_t)(20 + level * 80 / 9)) : sx_pal()->press;
			block(layer, color, 3, left + width * i / grid->columns, y, left + width * (i + 1) / grid->columns - 3, y + CELL_H - 1);
		}
	}
	for (int i = 0; i < grid->marks; i++)
		text_at(layer, grid->mark[i], left + width * i / grid->marks, at.y1 + grid->rows * step + 4, width / grid->marks, LV_TEXT_ALIGN_LEFT);
}

lv_obj_t *chart_grid(lv_obj_t *parent, const chart_grid_t *of) {
	chart_grid_t *grid = malloc(sizeof(*grid));
	if (!grid)
		return NULL;
	*grid = *of;
	lv_obj_t *obj = lv_obj_create(parent);
	lv_obj_remove_style_all(obj);
	lv_obj_set_size(obj, lv_pct(100), grid->rows * (CELL_H + 2) + 4 + (grid->marks ? lv_font_get_line_height(&font_ui_18) : 0));
	lv_obj_set_scrollable(obj, false);
	lv_obj_set_clickable(obj, false);
	lv_obj_add_event_cb(obj, grid_cb, LV_EVENT_DRAW_MAIN, grid);
	lv_obj_add_event_cb(obj, grid_cb, LV_EVENT_DELETE, grid);
	return obj;
}
