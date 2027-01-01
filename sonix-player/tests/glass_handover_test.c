// The panel given to a plugin's screen and taken back: real LVGL, the production evdev
// reader, the hand-over of main.c and the reader of glass.c. The page that comes back must
// not be pressed by what was meant for the film or the game before it.
// Built and run by tests/glass_handover_test.py.
#define _GNU_SOURCE
#include "lv_conf.h"
#undef LV_USE_EVDEV
#define LV_USE_EVDEV 1
#include EVDEV_IMPLEMENTATION
#include <assert.h>
#include <poll.h>
#include <stdatomic.h>
#include <stdio.h>
#include <sys/stat.h>
#include <sys/time.h>

lv_font_t font_ui_14 = {.line_height = 14}; // no text is created in this scene

static lv_indev_t *fb_touch;
bool power_screen_is_on(void);
#include HANDOVER_IMPLEMENTATION // out of main.c

static char node[64];
const char *panel_touch_device(void) { return node; }
bool display_get_rotated(void) { return false; }
bool power_screen_is_on(void) { return true; }

#undef HOST_BUILD
#include "src/system/plugins/glass.c"

// The kernel keeps a queue for everybody who has the node open, and puts each event into
// all of them.
static int to_lvgl, to_glass;
static void packet(unsigned short type, unsigned short code, int value) {
	struct input_event e = {.type = type, .code = code, .value = value};
	assert(write(to_lvgl, &e, sizeof(e)) == sizeof(e));
	assert(write(to_glass, &e, sizeof(e)) == sizeof(e));
}
static void frame(bool down, int x, int y) {
	if (down) {
		packet(EV_ABS, ABS_MT_TRACKING_ID, 0);
		packet(EV_ABS, ABS_MT_POSITION_X, x);
		packet(EV_ABS, ABS_MT_POSITION_Y, y);
		packet(EV_KEY, BTN_TOUCH, 1);
	} else
		packet(EV_KEY, BTN_TOUCH, 0);
	packet(EV_SYN, SYN_MT_REPORT, 0);
	packet(EV_SYN, SYN_REPORT, 0);
}
static bool take(void (*film)(const screenlink_contact_t *at, int count)) { // whoever opens the node begins with an empty queue
	char old[4096];
	while (read(to_glass, old, sizeof(old)) > 0)
		;
	return glass_take(480, 800, film);
}
static void run_for(int ms) {
	for (int i = 0; i < ms; i++) {
		usleep(1000);
		lv_tick_inc(1);
		lv_timer_handler();
	}
}

static int opened, mini_presses;
static void mini_cb(lv_event_t *e) {
	mini_presses += lv_event_get_code(e) == LV_EVENT_PRESSED;
	opened += lv_event_get_code(e) == LV_EVENT_CLICKED;
}
static atomic_int fingers_seen, lifts_seen;
static void film(const screenlink_contact_t *at, int count) {
	(void)at;
	count ? fingers_seen++ : lifts_seen++;
}

static void flush(lv_display_t *display, const lv_area_t *area, uint8_t *pixels) {
	(void)area, (void)pixels;
	lv_display_flush_ready(display);
}

int main(int argc, char **argv) {
	assert(argc > 1);
	alarm(20);
	lv_init();
	lv_display_t *display = lv_display_create(480, 800);
	static uint8_t pixels[480 * 40 * 4];
	lv_display_set_buffers(display, pixels, NULL, sizeof(pixels), LV_DISPLAY_RENDER_MODE_PARTIAL);
	lv_display_set_flush_cb(display, flush);
	lv_obj_set_scrollable(lv_screen_active(), false);
	lv_obj_t *mini = lv_obj_create(lv_screen_active()); // at the bottom, as in the player
	lv_obj_set_size(mini, 480, 112);
	lv_obj_set_pos(mini, 0, 688);
	lv_obj_set_scrollable(mini, false);
	lv_obj_add_event_cb(mini, mini_cb, LV_EVENT_ALL, NULL);
	lv_obj_update_layout(lv_screen_active());

	int fds[2];
	assert(pipe2(fds, O_NONBLOCK | O_CLOEXEC) == 0);
	to_lvgl = fds[1];
	snprintf(node, sizeof(node), "%s", argv[1]);
	assert(mkfifo(node, 0600) == 0);
	to_glass = open(node, O_RDWR | O_NONBLOCK | O_CLOEXEC);
	assert(to_glass >= 0);
	lv_evdev_t driver = {.fd = fds[0], .type = LV_EVDEV_TYPE_ABS, .max_x = 479, .max_y = 799};
	fb_touch = lv_indev_create();
	lv_indev_set_type(fb_touch, LV_INDEV_TYPE_POINTER);
	lv_indev_set_driver_data(fb_touch, &driver);
	lv_indev_set_read_cb(fb_touch, _evdev_read);
	run_for(40);

	frame(true, 200, 740), frame(false, 0, 0); // the mini player itself works
	run_for(60);
	assert(opened == 1 && mini_presses == 1);

	// A film: a few taps, and the last one on its way out, which lies over the mini player
	// when the panel is held sideways.
	assert(take(film) && glass_taken());
	static const int TAP[][2] = {{240, 400}, {239, 700}, {440, 750}, {40, 754}};
	for (int i = 0; i < 4; i++) {
		frame(true, TAP[i][0], TAP[i][1]), frame(true, TAP[i][0] + 1, TAP[i][1]);
		run_for(30);
		frame(false, 0, 0);
		run_for(30);
	}
	assert(lifts_seen == 4 && fingers_seen >= 4);
	assert(opened == 1); // it is the film's
	glass_give_back();
	run_for(200);
	fprintf(stderr, "after the film: %d presses, %d opened\n", mini_presses - 1, opened - 1);
	assert(opened == 1 && mini_presses == 1);

	frame(true, 200, 740), frame(false, 0, 0); // and the next tap is the page's again
	run_for(60);
	assert(opened == 2 && mini_presses == 2);

	// A finger still there when the panel comes back is no tap either; the next one is.
	assert(take(film));
	frame(true, 40, 754);
	run_for(20);
	glass_give_back();
	run_for(60);
	frame(true, 41, 754);
	run_for(60);
	frame(false, 0, 0);
	run_for(60);
	assert(opened == 2 && mini_presses == 2);
	frame(true, 200, 740), frame(false, 0, 0);
	run_for(60);
	assert(opened == 3 && mini_presses == 3);

	// Down when the film began, let go during it: not a tap on the way back.
	frame(true, 200, 740);
	run_for(40);
	assert(mini_presses == 4);
	assert(take(film));
	frame(false, 0, 0);
	run_for(40);
	glass_give_back();
	run_for(60);
	assert(opened == 3);
	frame(true, 200, 740), frame(false, 0, 0);
	run_for(60);
	assert(opened == 4);
	puts("PASS the page that comes back is not pressed by the film's touches");
	return 0;
}
