// cc -std=gnu11 -Wall -Wextra -I. -Ilvgl -DLV_CONF_INCLUDE_SIMPLE=1 tests/sx_motion_test.c -o /tmp/sx_motion_test
//
// The speed a finger is let go at and the curve that leaves at it
// (src/gui/shell/sx_motion.c), on a clock of the test's own: what the UI
// scenario (graphite_throws.inc) can only meet by chance -- the interface busy
// drawing while the finger moves on -- is laid out here to the millisecond.
#include <assert.h>
#include <stdio.h>

#include "src/gui/shell/sx_motion.c"

static uint32_t now_ms = 1000;
uint32_t lv_tick_get(void) { return now_ms; }

// The setters sx_anim_throw() uses, as LVGL has them.
void lv_anim_set_values(lv_anim_t *a, int32_t start, int32_t end) { a->start_value = start; a->end_value = end; }
void lv_anim_set_duration(lv_anim_t *a, uint32_t ms) { a->duration = (int32_t)ms; }
void lv_anim_set_path_cb(lv_anim_t *a, lv_anim_path_cb_t cb) { a->path_cb = cb; }
void lv_anim_set_user_data(lv_anim_t *a, void *data) { a->user_data = data; }

// One animation and one display stand in for LVGL in sx_anim_start().
static lv_anim_t running;
static bool deleted;
static lv_event_cb_t on_ready;
static int refresh_wakes;
static int a_display, a_timer;
lv_anim_t *lv_anim_start(const lv_anim_t *a) { running = *a; running.last_timer_run = now_ms; deleted = false; return &running; }
lv_anim_t *lv_anim_get(void *var, lv_anim_exec_xcb_t exec) { return !deleted && running.var == var && running.exec_cb == exec ? &running : NULL; }
void lv_anim_pause_for(lv_anim_t *a, uint32_t ms) { a->is_paused = true; a->pause_duration = ms; }
void lv_anim_resume(lv_anim_t *a) { a->is_paused = false; }
lv_display_t *lv_display_get_default(void) { return (lv_display_t *)&a_display; }
lv_event_dsc_t *lv_display_add_event_cb(lv_display_t *d, lv_event_cb_t cb, lv_event_code_t code, void *user) {
	(void)d;
	(void)user;
	assert(code == LV_EVENT_REFR_READY);
	on_ready = cb;
	return NULL;
}
lv_timer_t *lv_display_get_refr_timer(lv_display_t *d) { (void)d; return (lv_timer_t *)&a_timer; }
void lv_timer_resume(lv_timer_t *t) { (void)t; refresh_wakes++; }

static sx_track_t track;
static int32_t at;
static void down(int32_t pos) { at = pos; sx_track_start(&track, pos); }
static void wait(uint32_t ms) { now_ms += ms; }
// `n` moves of `px` each, `ms` apart.
static void moves(int n, int32_t px, uint32_t ms) {
	while (n--) {
		wait(ms);
		at += px;
		sx_track_add(&track, at);
	}
}

static int failed;
static void speed_is(const char *what, int32_t low, int32_t high) {
	int32_t v = sx_track_speed(&track);
	bool ok = v >= low && v <= high;
	printf("%s %-62s %6d px/s (%d to %d)\n", ok ? "ok  " : "FAIL", what, (int)v, (int)low, (int)high);
	failed += !ok;
}

static void speeds(void) {
	down(100);
	speed_is("a press alone", 0, 0);
	moves(10, 16, 16);
	speed_is("steady, 16 px each 16 ms", 990, 1010);
	moves(8, 0, 16);
	speed_is("the same, then held still 128 ms", 0, 0);

	down(300);
	moves(10, -8, 16);
	speed_is("the other way", -510, -490);
	moves(1, 1, 8);
	speed_is("a pixel back as the finger lifts is no turn", -510, -350);

	down(100);
	moves(20, 13, 8);
	moves(2, -25, 8);
	speed_is("a long pull, thrown back", -3200, -2000);
	moves(1, 0, 10);
	speed_is("the same, looked at once more after it stopped", -2700, -1500);

	// Back past where the window begins, so that the end is the lowest of all
	// and not only the turn is an extreme.
	down(100);
	moves(20, 3, 8);
	moves(2, -25, 8);
	speed_is("a slower pull, thrown back past where it was", -3200, -2000);
	down(424); // as the UI scenario saw it, every point twice
	moves(1, 0, 1);
	moves(1, 27, 16);
	moves(1, 0, 0);
	moves(1, 9, 16);
	moves(1, 0, 0);
	moves(1, -50, 16);
	moves(1, 0, 0);
	wait(16);
	speed_is("the same in five looks", -3200, -2000);
	down(400);
	moves(20, -3, 8);
	moves(2, 25, 8);
	speed_is("and the other way round", 2000, 3200);

	// The interface busy: the page under an edge swipe drawn for the first
	// time, the first frame of a drag.
	down(20);
	moves(1, 16, 10);
	moves(1, 44, 100);
	speed_is("a flick whose end fell into a busy 100 ms", 1200, 2000);
	moves(1, 0, 10);
	speed_is("and is looked at once more", 1200, 2000);

	down(20);
	moves(3, 12, 8);
	wait(100);
	speed_is("a flick lifted during a busy 100 ms", 1400, 1600);

	down(20);
	moves(8, 3, 10);
	moves(1, 25, 100);
	speed_is("a slow drag through a busy 100 ms stays slow", 200, 400);

	down(20);
	moves(8, 12, 10);
	moves(5, 0, 16);
	speed_is("stopped and held 80 ms", 0, 700);
	moves(3, 0, 16);
	speed_is("held a little longer", 0, 0);

	down(20);
	moves(8, 16, 10);
	moves(1, -60, 100);
	speed_is("thrown back during a busy 100 ms", -700, -500);

	down(20);
	moves(8, 12, 10);
	wait(1000);
	speed_is("nothing known for a whole second", 0, 0);
}

static void swipes(void) {
	assert(sx_swipe_goes(80, 70, 0));
	assert(!sx_swipe_goes(60, 70, 0));
	assert(sx_swipe_goes(SX_FLICK_PX, 70, SX_FLICK_SPEED));
	assert(!sx_swipe_goes(SX_FLICK_PX - 1, 70, 5000));
	assert(!sx_swipe_goes(300, 70, -SX_FLICK_SPEED));
	assert(!sx_swipe_goes(-80, 70, 5000));
}

// Every throw goes one way, ends where it should and leaves no faster than the
// finger, whatever the distance and the speed.
static void throws(void) {
	for (int32_t distance = 1; distance <= 800; distance += 7) {
		for (int32_t speed = -2000; speed <= 12000; speed += 250) {
			for (int sign = -1; sign <= 1; sign += 2) {
				lv_anim_t a = {0};
				sx_anim_throw(&a, 40, 40 + sign * distance, speed, 480, 210);
				assert(a.duration >= 60 && a.duration <= 210);
				int32_t last = 0;
				for (a.act_time = 0; a.act_time <= a.duration; a.act_time++) {
					int32_t gone = sign * (a.path_cb(&a) - 40);
					assert(gone >= last && gone <= distance);
					last = gone;
				}
				assert(last == distance);
				a.act_time = 10;
				int32_t first = sign * (a.path_cb(&a) - 40);
				assert(first <= LV_MAX(speed, 0) * 10 / 1000 + distance * 3 * 100 / (a.duration * a.duration) + 2);
			}
		}
	}
	lv_anim_t none = {0};
	sx_anim_throw(&none, 5, 5, 1000, 0, 210);
	assert(none.path_cb(&none) == 5);
}

static int moved_var;
static void moved_exec(void *var, int32_t v) { (void)var; (void)v; }

static void first_frame(void) {
	lv_anim_t a = {.var = &moved_var, .exec_cb = moved_exec, .duration = 180};
	sx_anim_start(&a);
	assert(running.act_time == LV_DEF_REFR_PERIOD && running.is_paused && refresh_wakes == 1);
	wait(150);
	on_ready(NULL);
	assert(!running.is_paused && running.last_timer_run == now_ms);
	// Deleted before its frame, and one LVGL paused by itself: left alone.
	sx_anim_start(&a);
	deleted = true;
	on_ready(NULL);
	assert(running.is_paused);
	deleted = false;
	on_ready(NULL);
	assert(running.is_paused);
}

int main(void) {
	setvbuf(stdout, NULL, _IONBF, 0);
	speeds();
	swipes();
	throws();
	first_frame();
	assert(!failed);
	puts("sx_motion_test: PASS");
	return 0;
}
