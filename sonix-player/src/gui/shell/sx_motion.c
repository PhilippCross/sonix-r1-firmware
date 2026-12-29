#include "sx_motion.h"

#include <string.h>

// The clock of an animation (last_timer_run) has no public setter.
#include "lvgl/src/misc/lv_anim_private.h"

#include "src/gui/shell/sx_tokens.h"

// ---------------------------------------------------------------------------
// The finger
// ---------------------------------------------------------------------------

// How far back the speed is read: the last few moves, and none from before the
// finger stopped (held still, then lifted, it has none).
#define SPEED_WINDOW_MS 80
// A finger on the panel is looked at every 16 ms, still or not. A longer gap is
// not the finger resting but the interface busy, drawing the first frame of the
// very drag being measured: the finger went on meanwhile, and nobody looked.
#define GAP_MS 50
// After such a gap, moves over this long speak for themselves.
#define TELLING_MS 30
// And after this long a gap nothing is known about the finger any more.
#define GAP_MAX_MS 400

#define MOVES_MAX ((int)(sizeof(((sx_track_t *)0)->moves) / sizeof(((sx_track_t *)0)->moves[0])))

void sx_track_start(sx_track_t *t, int32_t pos) {
	t->count = 0;
	sx_track_add(t, pos);
}

void sx_track_add(sx_track_t *t, int32_t pos) {
	if (t->count == MOVES_MAX) {
		memmove(t->moves, t->moves + 1, sizeof(t->moves) - sizeof(t->moves[0]));
		t->count--;
	}
	t->moves[t->count].at = lv_tick_get();
	t->moves[t->count].pos = pos;
	t->count++;
}

// The speed over the moves that end with `last`, back to a gap or as far as the
// window goes; `begin` is the first of them.
static int32_t run_speed(const sx_track_t *t, int last, int *begin) {
	int first = last;
	while (first > 0 && t->moves[first].at - t->moves[first - 1].at <= GAP_MS &&
	       t->moves[last].at - t->moves[first - 1].at <= SPEED_WINDOW_MS) {
		first--;
	}
	*begin = first;
	// A finger that turned round is going the way it goes now: what it did
	// before the turn is left out, or a pull thrown back would still read as a
	// pull. A pixel or two the other way is a finger lifting, not a turn.
	int top = first, bottom = first;
	for (int i = first; i <= last; i++) {
		if (t->moves[i].pos >= t->moves[top].pos) {
			top = i;
		}
		if (t->moves[i].pos <= t->moves[bottom].pos) {
			bottom = i;
		}
	}
	// The later of the two is the turn, unless it is the end itself: thrown back
	// past where it came from, the finger is at an extreme again.
	int later = LV_MAX(top, bottom), earlier = LV_MIN(top, bottom);
	if (LV_ABS(t->moves[last].pos - t->moves[later].pos) >= SX_SWIPE_LOCK_PX) {
		first = later;
	} else if (LV_ABS(t->moves[last].pos - t->moves[earlier].pos) >= SX_SWIPE_LOCK_PX) {
		first = earlier;
	}
	uint32_t dt = t->moves[last].at - t->moves[first].at;
	return dt ? (int32_t)((int64_t)(t->moves[last].pos - t->moves[first].pos) * 1000 / (int64_t)dt) : 0;
}

int32_t sx_track_speed(const sx_track_t *t) {
	int last = t->count - 1;
	if (last < 1 || lv_tick_get() - t->moves[last].at > GAP_MAX_MS) {
		return 0;
	}
	int begin;
	int32_t speed = run_speed(t, last, &begin);
	uint32_t gap = begin > 0 ? t->moves[begin].at - t->moves[begin - 1].at : 0;
	if (gap <= GAP_MS || gap > GAP_MAX_MS || t->moves[last].at - t->moves[begin].at >= TELLING_MS ||
	    LV_ABS(t->moves[last].pos - t->moves[begin].pos) >= SX_SWIPE_LOCK_PX) {
		return speed;
	}
	// Let go right after a gap: when in it the finger got here is not known, so
	// its speed is the one it went in with -- unless it came out the other way,
	// or had not been moving, and all there is to go by is the gap itself.
	int32_t went = t->moves[begin].pos - t->moves[begin - 1].pos;
	int32_t before = run_speed(t, begin - 1, &begin);
	if (before == 0 || (LV_ABS(went) >= SX_SWIPE_LOCK_PX && (went > 0) != (before > 0))) {
		return (int32_t)((int64_t)went * 1000 / (int64_t)gap);
	}
	return before;
}

bool sx_swipe_goes(int32_t moved, int32_t far, int32_t speed) {
	if (speed <= -SX_FLICK_SPEED) {
		return false;
	}
	return moved >= far || (moved >= SX_FLICK_PX && speed >= SX_FLICK_SPEED);
}

// ---------------------------------------------------------------------------
// The throw
// ---------------------------------------------------------------------------

#define THROW_MIN_MS 90

// A cubic that leaves at the given speed and arrives at rest,
// h(u) = k*u*(1-u)^2 + 3u^2 - 2u^3, k being the start speed as a multiple of
// the mean speed (in 1024ths, in the animation's user data). k = 0 is
// ease-in-out; up to k = 3 it never overshoots, which sx_anim_throw keeps to.
static int32_t throw_path(const lv_anim_t *a) {
	int64_t d = a->duration > 0 ? a->duration : 1;
	int64_t u = (int64_t)LV_CLAMP(0, a->act_time, a->duration) * 1024 / d;
	int64_t k = (intptr_t)a->user_data;
	int64_t rest = 1024 - u;
	// In 1024ths cubed, and divided once: rounded at every step instead, it took
	// a pixel back here and there.
	int64_t h = k * u * rest * rest / 1024 + 3 * u * u * 1024 - 2 * u * u * u;
	return a->start_value + (int32_t)((int64_t)(a->end_value - a->start_value) * h / (1024LL * 1024 * 1024));
}

void sx_anim_throw(lv_anim_t *a, int32_t from, int32_t to, int32_t speed, int32_t full_px, int32_t full_ms) {
	int32_t distance = LV_ABS(to - from);
	if (full_px <= 0) {
		full_px = 1;
	}
	// Three sevenths of the time for the shortest way, the rest by distance.
	int32_t base = full_ms * 3 / 7;
	int32_t ms = base + (full_ms - base) * LV_MIN(distance, full_px) / full_px;
	int64_t k = 0;
	if (speed > 0 && distance > 0) {
		k = (int64_t)speed * ms * 1024 / 1000 / distance;
		if (k > 3 * 1024) {
			// Faster than this curve can leave at over that time: a shorter
			// slide, which can.
			ms = (int32_t)LV_MAX(THROW_MIN_MS, 3LL * distance * 1000 / speed);
			k = LV_MIN(3 * 1024, (int64_t)speed * ms * 1024 / 1000 / distance);
		}
	}
	lv_anim_set_values(a, from, to);
	lv_anim_set_duration(a, (uint32_t)ms);
	lv_anim_set_path_cb(a, throw_path);
	lv_anim_set_user_data(a, (void *)(intptr_t)k);
}

// ---------------------------------------------------------------------------
// The first frame
// ---------------------------------------------------------------------------

// The longest a slide waits for its frame. None comes while the panel is dark:
// the slide then runs unseen, and what hangs on its end still happens.
#define FIRST_FRAME_MAX_MS 1000

// The slides whose first frame is not drawn yet, by what lv_anim_get() finds
// them by: one deleted meanwhile is simply not found.
static struct {
	void *var;
	lv_anim_exec_xcb_t exec;
} held[8];
static int held_count;

static void frame_drawn_cb(lv_event_t *e) {
	(void)e;
	for (int i = 0; i < held_count; i++) {
		lv_anim_t *a = lv_anim_get(held[i].var, held[i].exec);
		if (a && a->is_paused) {
			lv_anim_resume(a);
			a->last_timer_run = lv_tick_get(); // the time it stood is not the slide's
		}
	}
	held_count = 0;
}

void sx_anim_start(lv_anim_t *a) {
	static lv_display_t *watched;
	lv_display_t *d = lv_display_get_default();
	if (d && watched != d) {
		lv_display_add_event_cb(d, frame_drawn_cb, LV_EVENT_REFR_READY, NULL);
		watched = d;
	}

	// The first frame shows the first step rather than the place the slide
	// starts from, which is on the screen already.
	if (a->duration > LV_DEF_REFR_PERIOD) {
		a->act_time = LV_DEF_REFR_PERIOD;
	}
	void *var = a->var;
	lv_anim_exec_xcb_t exec = a->exec_cb;
	lv_anim_t *running = lv_anim_start(a);
	if (!running || !d) {
		return;
	}
	int i = 0;
	while (i < held_count && (held[i].var != var || held[i].exec != exec)) {
		i++;
	}
	if (i == (int)(sizeof(held) / sizeof(held[0]))) {
		return; // that many at once: this one runs by LVGL's clock
	}
	held[i].var = var;
	held[i].exec = exec;
	if (i == held_count) {
		held_count++;
	}
	lv_anim_pause_for(running, FIRST_FRAME_MAX_MS);
	// A first step of no pixels asks for no frame by itself.
	lv_timer_t *refresh = lv_display_get_refr_timer(d);
	if (refresh) {
		lv_timer_resume(refresh);
	}
}
