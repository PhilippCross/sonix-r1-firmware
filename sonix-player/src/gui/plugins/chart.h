#ifndef GUI_PLUGINS_CHART_H
#define GUI_PLUGINS_CHART_H

#include "lvgl/lvgl.h"

// The two pictures of numbers a plugin's page may have. One colour each, the accent,
// so there is nothing to look up; the numbers themselves are said in words by the line
// above the bars, for the bar that is tapped.

#define CHART_BARS 31
#define CHART_ROWS 7
#define CHART_COLUMNS 24

typedef struct {
	int count;
	long value[CHART_BARS];
	char label[CHART_BARS][12]; // under it; "" for none
	char say[CHART_BARS][72];	// what the line above says of it
	int chosen;					// -1: none
} chart_bars_t;

// `line` is a label of the page's own, NULL for none. The numbers are copied.
lv_obj_t *chart_bars(lv_obj_t *parent, const chart_bars_t *of, lv_obj_t *line);

typedef struct {
	int rows, columns;
	uint8_t level[CHART_ROWS][CHART_COLUMNS]; // 0 to 9
	char row[CHART_ROWS][12];
	int marks;
	char mark[CHART_COLUMNS][12]; // under the columns, evenly
} chart_grid_t;

lv_obj_t *chart_grid(lv_obj_t *parent, const chart_grid_t *of);

#endif
