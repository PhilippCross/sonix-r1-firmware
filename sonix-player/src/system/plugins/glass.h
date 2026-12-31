#ifndef SONIX_GLASS_H
#define SONIX_GLASS_H

#include <stdbool.h>

#include "screenlink.h"

// The touch panel for a plugin that has the whole screen, all fingers of it.
//
// LVGL's evdev driver is a pointer: one finger, one place. A game is held with two
// thumbs. So while such a plugin is on, panel_touch_enable(false) parks LVGL's input
// and the same node is read here in the multitouch protocol the patched drivers speak
// (gt9xx_touch.ko on the R3 Pro II, cst8xx_touch.ko on the R1; PATCHES.md).

// `on` is told where every finger is, in points of the screen, each time that changes,
// on a thread of its own. False: the node did not open, LVGL still has the panel.
bool glass_take(int width, int height, void (*on)(const screenlink_contact_t *at, int count));

// Back to LVGL. `on` is not called any more when this returns.
void glass_give_back(void);

bool glass_taken(void);

#endif
