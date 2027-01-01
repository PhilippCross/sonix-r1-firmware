#ifndef BROWSER_H
#define BROWSER_H

#include "src/gui/shell/gui.h"

#include "lvgl/lvgl.h"

#include <stdbool.h>

extern lv_obj_t *browser_screen;

void browser_init(gui_config_t *cfg);

// Re-reads what is playing and moves the accent mark onto its row. Called
// from the player at every track change.
void browser_notify_now_playing(void);

// Re-reads the directory currently shown. The player may well have started
// before the OS finished mounting the card -- in which case the first listing
// saw whatever happened to be sitting in the empty mount point -- so the
// browser refreshes itself every time the page is opened.
void browser_refresh(void);

// `path` has just been deleted from somewhere else (the player's menu): the folder
// it was in is read again when it is the page under the player, and stays where it
// was scrolled to.
void browser_file_deleted(const char *path);

// Files have been given another cover: the rows load theirs again.
void browser_covers_changed(void);

// Goes up one directory. Returns false when already at the SD card root, which
// is the caller's cue to leave the browser entirely (see back_btn_cb): the
// floating chevron is the only way back, there is no ".." row in the list.
bool browser_go_up(void);
bool browser_can_go_up(void); // true when the chevron/swipe walks up a folder instead of leaving

// Opens a directory directly. Only the soak test uses this; the player itself
// navigates through the rows and the back button.
void browser_open_dir_public(const char *path);

// Stand the browser in the folder the audiobooks live in and show it: joining
// that folder onto the card's root belongs here, because it is this page's root
// which says where the card begins. False when there is no folder named at all.
bool browser_open_audiobook_folder(void);

bool browser_open_playback_place(void);

#endif /* BROWSER_H */
