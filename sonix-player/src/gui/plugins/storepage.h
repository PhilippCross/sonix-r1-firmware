#ifndef GUI_STOREPAGE_H
#define GUI_STOREPAGE_H

#include <stddef.h>

#include "src/gui/shell/gui.h"

// The plugins: what is on the card, what the project's page has, and a page for each
// of them, where it is put on the card, renewed, given a tile and taken off.

void storepage_init(gui_config_t *cfg);
void storepage_open(void);
void storepage_open_plugin(const char *id);
void storepage_description(char *text, size_t size); // under the name of the tile

// One came, went, or was renewed (plugintile.c).
void storepage_plugins_changed(void);

#endif
