#ifndef SAVESETTINGS_H
#define SAVESETTINGS_H

#include "src/gui/shell/gui.h"

// Settings > Saving tracks: where the music saved from the streaming services goes on
// the card, and how it is laid out there (saveplan.h).
extern lv_obj_t *savesettings_screen;

void savesettings_init(gui_config_t *cfg); // after folderpick_init

#endif /* SAVESETTINGS_H */
