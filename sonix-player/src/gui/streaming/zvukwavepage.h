#ifndef ZVUKWAVEPAGE_H
#define ZVUKWAVEPAGE_H

#include <stddef.h>

#include "lvgl/lvgl.h"

#include "src/gui/shell/gui.h"

// "Wave settings": what the listener asks of Zvuk's "My wave", as zvuk.com asks
// it -- the mood on a square pad, how known the tracks are, genres, language --
// with "Reset" and "Apply" under them. What is touched here changes nothing
// until "Apply": leaving the page any other way forgets it.
//
// GUI thread. The page is built the first time it is opened.

extern lv_obj_t *zvukwave_screen;

// `applied`: the settings have just been saved; where to go is the caller's.
void zvukwavepage_init(gui_config_t *cfg, void (*applied)(void));
void zvukwavepage_open(void);

// The saved settings in a line, the mood first and no more than three genres by
// name; "Any music" when nothing has been asked for.
#define ZVUKWAVE_SUMMARY_MAX 320
void zvukwavepage_summary(char *out, size_t size);

#endif /* ZVUKWAVEPAGE_H */
