#ifndef GUI_SX_FADE_H
#define GUI_SX_FADE_H

#include "src/gui/shell/gui.h"

#include "lvgl/lvgl.h"

// The fade under the header: the rows of a list that scrolls dissolve into the
// page's colour over the last lines before they are cut, instead of ending in a
// hard line through the middle of their glyphs.
//
// The frame (sx_frame.c) asks for it on every page shown; a page has nothing to do
// but say which of its scrollers must not have one. How it works is told at the
// head of sx_fade.c.
//
// UI thread only. No timers: nothing runs while the page stands still.

void sx_fade_init(gui_config_t *cfg);

// `screen` is about to be shown and is laid out: finds its list and puts the band
// over it.
void sx_fade_page_shown(lv_obj_t *screen);

// A scroller of tiles rather than of rows gets no band. Take the box that scrolls
// AND the box it hangs from: the search looks at the page from the top down and
// stops at the first box it can scroll, so the outer one has to stand aside too.
// The band is there to hide where a list is cut off at the header's foot; a grid of
// cards that turns sideways is not cut there.
void sx_fade_exempt(lv_obj_t *scroller);

// The strength a dissolve asks for at one point, spread over the pixels of its
// line. The screen holds a colour in about sixty-four steps, so a line of a fade
// can only move in whole steps, and the job here is to spread the step over its
// neighbours -- half a step of jitter, which is half of 255 over the strength
// this line is set to. Where a band is nearly clear the content shows through
// unblended and nearly opaque it is the band that shows, and in both places the
// jitter would only be grain: it fades out with the ends.
//
// Anything dissolving content away comes by its strength the same way and lands
// in the same sixty-five thousand colours, so it dithers the same way: the page's
// band, and the mask the lyrics' column is drawn through. The pattern repeats every
// four pixels, across and down.
lv_opa_t sx_fade_dither(int strength, int32_t x, int32_t y);

#endif /* GUI_SX_FADE_H */
