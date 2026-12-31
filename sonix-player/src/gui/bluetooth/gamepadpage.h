#ifndef GAMEPADPAGE_H
#define GAMEPADPAGE_H

#include "src/gui/shell/gui.h"

#include "lvgl/lvgl.h"

// "Gamepad", from the Bluetooth page while one is connected: a drawing of a pad where
// what is pressed lights up, and the way to show the player which button is which when
// the wrong one does (src/system/input/gamepad.h).

extern lv_obj_t *gamepadpage_screen;

void gamepadpage_init(gui_config_t *cfg);

#endif
