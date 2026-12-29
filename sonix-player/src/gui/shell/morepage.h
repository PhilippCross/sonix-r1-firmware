#ifndef MOREPAGE_H
#define MOREPAGE_H

#include <stdbool.h>

#include "main_menu.h"

#include "gridpage.h"

// The tools that came to the launcher from the old "More" screen: the DAC
// meter, the tuner, the emulator, the reader and the game. They are home tiles
// like any other now -- they sit in the same pages, they can be moved about
// and set aside -- so what is kept here is only what each one looks like and
// where it goes.
bool morepage_tool_entry(home_item_t item, grid_entry_t *out);

// Whether this build and this player have the tool at all.
bool morepage_tool_available(home_item_t item);

#endif
