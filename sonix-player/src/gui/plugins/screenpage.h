#ifndef GUI_SCREENPAGE_H
#define GUI_SCREENPAGE_H

#include "src/gui/shell/gui.h"

// The screen of a plugin that draws all of it itself (pluginscreen.h): its pictures as
// they come, with whatever the player itself puts above every page over them -- the
// volume, a message, the power menu. The fingers and the side buttons are the
// program's while it is seen. Leaving is the program's as well; the player ends it when
// it breaks, stops answering, or its card goes.

// `argument` is what the plugin put into the line that was tapped.
void screenpage_open(const char *id, const char *name, const char *argument);

bool screenpage_is_open(void);

// A side button; true when it went to the program.
bool screenpage_key(gui_key_t key);

#endif
