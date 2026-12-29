#ifndef SEARCHPULL_H
#define SEARCHPULL_H

#include <stdbool.h>

#include "lvgl/lvgl.h"

// The pull that leaves a search page.
//
// Two arrivals, two directions, one gesture each. Pulled out from behind the
// launcher's tiles, the search is the page standing to their left, so the way
// back is that arrival run backwards: a pull to the left, and the tiles come in
// again from the right. Asked for by an icon it was stepped onto from another
// page, so it leaves the way its arrow does, and the undo of a step is a pull to
// the right.
//
// The search on the card and the search over everything are two screens that are
// one page to whoever uses them, and the sheet of scopes changes one for the
// other in place. So there is one watcher for both, put on the pointer once
// (main.c), and it asks only which of them is on the screen.

// Whose the page is: `keys` and `filters` take a sideways drag for themselves
// while they are up, and *beside_home says which arrival the page stands for.
void searchpull_page(lv_obj_t *screen, lv_obj_t *keys, lv_obj_t *filters, const bool *beside_home);

void searchpull_pointer(lv_indev_t *indev);

#endif
