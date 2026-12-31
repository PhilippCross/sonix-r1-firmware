#ifndef GUI_PLUGINPAGE_H
#define GUI_PLUGINPAGE_H

#include "src/gui/shell/gui.h"

// The pages of a plugin that has no page in the firmware: the plugin says what is on
// them (pluginrun.h, docs/guides/PLUGINS.md), the player draws them the way it draws
// its own.

void pluginpage_init(gui_config_t *cfg);
void pluginpage_open(const char *id, const char *name);

#endif
