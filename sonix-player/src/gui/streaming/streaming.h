#ifndef STREAMING_H
#define STREAMING_H

#include "src/gui/shell/gui.h"

#include "lvgl/lvgl.h"
#include "src/gui/shell/gridpage.h"

// The Streaming section: the same tiled page as Music and Wireless, with a
// tile for each service the user has added -- Tidal, Qobuz, internet radio,
// podcasts, a Subsonic server, Yandex Music. The "+" in the corner adds one,
// a long press on a tile takes it off; the list is [streaming] tiles.
extern lv_obj_t *streaming_screen;

void streaming_init(gui_config_t *cfg);

bool streaming_home_entry(const char *id, grid_entry_t *entry);

void streaming_description(char *text, size_t size);

// A plugin came or went: a service may have become usable, or stopped being so.
void streaming_plugins_changed(void);
// Puts the service on the page if it is not there; for one that was just installed.
void streaming_service_add(const char *id);

#endif /* STREAMING_H */
