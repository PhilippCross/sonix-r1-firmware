#ifndef CORNERS_H
#define CORNERS_H

#include <stdbool.h>
#include <stdint.h>

#include "lvgl/lvgl.h"

#include "src/gui/shell/gui.h"

// Rounded screen corners: four black quarter-circle masks, one in each corner
// of the display, on the system layer so they sit above every page, sheet,
// dialog and the screensaver alike. They take no touches.
//
// A setting on the Appearance page ("ui"/"rounded_corners", off by default).

void corners_init(gui_config_t *cfg);

bool corners_enabled(void);
void corners_set_enabled(bool enabled);

// The four masks of a corner of `radius`, for whoever rounds a picture by
// painting what is behind it over its corners: alpha (A8), the share of each
// pixel outside the arc; top left, top right, bottom left, bottom right.
// `pixels` holds 4 * radius * radius bytes and lives as long as the images.
void corners_build_masks(int radius, uint8_t *pixels, lv_image_dsc_t image[4]);

#endif
