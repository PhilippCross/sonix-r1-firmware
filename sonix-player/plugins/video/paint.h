#ifndef VIDEO_PAINT_H
#define VIDEO_PAINT_H

#include <libavutil/frame.h>
#include <stdbool.h>

#include "../sdk/sonix.h"

// From a decoded picture straight to the panel: colours, size and turning in one go,
// a few columns or lines at a time, so that nothing on the way leaves the processor's
// first cache. It is a third of what playing a film costs, and most of the memory traffic.

typedef struct {
	int x, y, w, h; // on the screen as it is held: with the shape and the side taken in
} paint_place_t;

// `side` as for sonix_turned(), `shown_width` the film's width with the shape of its
// points; `fill`: no black edges, what does not fit is cut off. The picture goes into
// the box; where it ends up comes back. False: this kind of picture is not known.
bool paint_aim(const AVFrame *frame, int shown_width, int side, bool fill, paint_place_t box, paint_place_t *place);

void paint_picture(const sonix_surface_t *panel, const AVFrame *frame); // as it was aimed

// The middle square of it, `size` on a side, to a .jpg. `light`: how light it is, 0 to 255.
bool paint_poster(const AVFrame *frame, int size, const char *path, int *light);

#endif
