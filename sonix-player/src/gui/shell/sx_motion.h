#ifndef GUI_SX_MOTION_H
#define GUI_SX_MOTION_H

#include <stdbool.h>
#include <stdint.h>

#include "lvgl/lvgl.h"

// ---------------------------------------------------------------------------
// How things move once a finger lets go of them, and how a slide begins
//
// Two things every moving panel, page and card here needs the same way:
//
//   - A thing let go of carries on at the speed the finger had and slows to a
//     stop where it is going (sx_track_*, sx_anim_throw). A fixed time with an
//     ease-out starts at a speed of its own instead, whatever the finger was
//     doing: a lurch at the very moment the finger stops steering.
//   - A slide's clock starts with the frame that shows it (sx_anim_start).
//     LVGL counts from the call, so the time a new page takes to be laid out
//     and drawn for the first time came out of the slide, which then jumped
//     over everything it should have shown meanwhile.
//
// UI thread only.
// ---------------------------------------------------------------------------

// The last few positions of a finger along one axis, for its speed when it
// lets go.
typedef struct {
	struct {
		uint32_t at;
		int32_t pos;
	} moves[8];
	int count;
} sx_track_t;

void sx_track_start(sx_track_t *t, int32_t pos); // the press
void sx_track_add(sx_track_t *t, int32_t pos);	 // every move after it

// px/s along the axis, as of now; 0 for a finger that had stopped.
int32_t sx_track_speed(const sx_track_t *t);

// Whether a drag goes through: `moved` pixels of the way, `far` being enough
// of them, `speed` that of the finger as it left; both count towards where the
// drag leads. A flick (SX_FLICK_PX, SX_FLICK_SPEED) goes however short it is,
// and a drag thrown back the way it came does not however long.
bool sx_swipe_goes(int32_t moved, int32_t far, int32_t speed);

// Values, duration and path for a slide from `from` to `to` that leaves at
// `speed` px/s towards `to` (0 or less: from rest) and never overshoots.
// `full_ms` is how long it takes from rest over `full_px`; a shorter way takes
// less, a fast finger less still. Takes the animation's user data for itself.
void sx_anim_throw(lv_anim_t *a, int32_t from, int32_t to, int32_t speed, int32_t full_px, int32_t full_ms);

// lv_anim_start() for a slide: its first frame already shows the first step,
// and its clock stands until that frame has been drawn. For an animation with
// a variable, an exec callback and no delay.
void sx_anim_start(lv_anim_t *a);

#endif
