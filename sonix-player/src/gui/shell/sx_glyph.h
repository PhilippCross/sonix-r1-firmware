#ifndef GUI_SX_GLYPH_H
#define GUI_SX_GLYPH_H

#include "lvgl/lvgl.h"

// `glyph` at `side` pixels, square, made once and kept for good: the picture
// lv_image_set_scale() would draw, without its being worked out again on every frame
// that touches it. For glyphs that stand on every page (the status bar) or on what
// slides (the shade). Only alpha glyphs (icons.c); anything else, a glyph of that
// size already, and one there is no memory for come back as they are, so whoever
// lays it out still has to say its size.
//
// UI thread only.
const lv_image_dsc_t *sx_glyph_sized(const lv_image_dsc_t *glyph, int side);

// The same for a square picture in the screen's colours: `out` gets a smaller copy
// whose pixels (out->data, malloc'd) are the caller's to free. False, and nothing in
// `out`, when it is not larger than `side` or there is no memory for it.
bool sx_picture_shrunk(const lv_image_dsc_t *picture, int side, lv_image_dsc_t *out);

#endif /* GUI_SX_GLYPH_H */
