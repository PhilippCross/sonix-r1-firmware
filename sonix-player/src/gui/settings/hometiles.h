#ifndef HOMETILES_H
#define HOMETILES_H
#include "src/gui/shell/gui.h"
#include "lvgl/lvgl.h"
extern lv_obj_t *hometiles_screen;
void hometiles_open(gui_config_t *cfg);
// The "add to home" sheet on its own -- a category, then the tiles that category
// offers.  Raised from this page's own row and from the plus the rearranging
// mode carries, so it builds no page and keeps none.
void hometiles_add_sheet(void);

// Whether there is room and a tile to add; says why where there is not.
bool hometiles_can_add(void);
// Reads the launcher's list again, after somebody else changed it. Nothing
// before the page has been opened once.
void hometiles_refresh(void);
#endif
