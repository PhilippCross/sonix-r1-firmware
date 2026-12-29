// SONIX_UI_TEST_POWER_MENU: the slides to power off and to restart.
//
// A finger of its own, moved by the clock and read like the panel's, with the
// same gestures listening to it: the swipe back from the left edge and the two
// pulls to and from the search. From five places -- the launcher, two pages
// with a way back, the player on the first and on the second track -- since
// what used to take the finger away from the slide depended on where the menu
// had been opened.
//
//   - A slide from anywhere on the knob goes through, slow, quick or slanted,
//     from 70 % of the way, or thrown from less; short, slow or thrown back it
//     goes home. Beside the knob nothing happens. (The host says what it would
//     have done: power_host_asked.)
//   - The page under the menu is still the same one, and the player still up.
//   - Once let go, the pill says what is being done, before it is done.
//   - Opened with the screen dark the menu lights it, and stands over the
//     screensaver; left alone it closes, and takes the screen with it if it was
//     the one to light it.
//   - A cover swiped on the player opened from the launcher does not open the
//     search underneath; a pull on the launcher itself still does, and the pull
//     on the search still leaves it.
#include "lvgl/src/display/lv_display_private.h"
#include "src/gui/shell/searchpull.h"
#include "src/gui/settings/screensaver.h"
#include "src/gui/settings/systempage.h"
#include "src/gui/shell/powermenu.h"
#include "src/system/device/power.h"

enum { PM_HOME, PM_MUSIC, PM_SYSTEM, PM_PLAYER_FIRST, PM_PLAYER_SECOND, PM_PLACES };
static const char *const pm_place_name[PM_PLACES] = {"launcher", "music", "system page", "player, first track", "player, second track"};

typedef struct {
	const char *what;
	int from, to, back_to; // x; back_to: where it is thrown back to, or 0
	int dy, ms;
	bool restart, goes, everywhere;
} pm_slide_t;
static const pm_slide_t pm_slides[] = {
	{"from the left of the knob", 60, 420, 0, 0, 500, false, true, true},
	{"from the strip's last column", 71, 420, 0, 0, 500, true, true, true},
	{"quick, from the middle", 88, 420, 0, 0, 150, false, true, true},
	{"slow and short", 88, 250, 0, 0, 700, false, false, true},
	{"from the right of the knob", 118, 420, 0, 0, 500, true, true, false},
	{"slanted", 88, 420, 0, 70, 500, false, true, false},
	{"three quarters of the way", 88, 318, 0, 0, 700, false, true, false},
	{"thrown, half of the way", 88, 245, 0, 0, 120, false, true, false},
	{"thrown, a quarter of the way", 88, 165, 0, 0, 60, false, false, false},
	{"all the way and thrown back", 88, 400, 330, 0, 500, false, false, false},
	{"from beside the knob", 200, 430, 0, 0, 400, false, false, false},
	{"from the very edge", 6, 420, 0, 0, 500, false, false, false},
};
#define PM_SLIDES ((int)(sizeof(pm_slides) / sizeof(pm_slides[0])))
#define PM_BACK_MS 70

// The finger.
static struct {
	int x[3], y[2];
	uint32_t at, ms, back_ms;
	bool down;
} pm_f;

static void pm_read(lv_indev_t *indev, lv_indev_data_t *data) {
	(void)indev;
	uint32_t t = lv_tick_elaps(pm_f.at);
	bool over = !pm_f.down || t >= pm_f.ms + pm_f.back_ms;
	uint32_t there = LV_MIN(t, pm_f.ms), back = t > pm_f.ms ? LV_MIN(t - pm_f.ms, pm_f.back_ms) : 0;
	if (over) {
		there = pm_f.ms;
		back = pm_f.back_ms;
		pm_f.down = false;
	}
	data->point.x = pm_f.x[0] + (pm_f.x[1] - pm_f.x[0]) * (int)there / (int)LV_MAX(pm_f.ms, 1u);
	data->point.y = pm_f.y[0] + (pm_f.y[1] - pm_f.y[0]) * (int)there / (int)LV_MAX(pm_f.ms, 1u);
	if (back)
		data->point.x += (pm_f.x[2] - pm_f.x[1]) * (int)back / (int)pm_f.back_ms;
	data->state = over ? LV_INDEV_STATE_RELEASED : LV_INDEV_STATE_PRESSED;
}

static void pm_drag(int from, int to, int back_to, int y, int dy, int ms) {
	pm_f.x[0] = from;
	pm_f.x[1] = to;
	pm_f.x[2] = back_to;
	pm_f.y[0] = y;
	pm_f.y[1] = y + dy;
	pm_f.ms = (uint32_t)ms;
	pm_f.back_ms = back_to ? PM_BACK_MS : 0;
	pm_f.at = lv_tick_get();
	pm_f.down = true;
}

static void pm_go_to(int place) {
	if (player_sheet_is_open())
		player_sheet_close(false);
	switch_screen_no_history(main_menu_screen);
	if (place == PM_MUSIC)
		switch_screen(music_screen);
	if (place == PM_SYSTEM)
		switch_screen(systempage_screen);
	if (place >= PM_PLAYER_FIRST) {
		const char *paths[] = {getenv("SONIX_UI_TEST_TRACK"), getenv("SONIX_UI_TEST_NEXT")};
		playlist_load_paths_ordered(paths, 2, place == PM_PLAYER_SECOND);
		player_sheet_open(false);
	}
}

static int pm_row(const char *key) {
	lv_obj_t *label = find_label(lv_layer_top(), tr(key));
	assert(label);
	lv_area_t a;
	lv_obj_get_coords(label, &a);
	return (a.y1 + a.y2) / 2;
}

static bool pm_on_top(void) {
	lv_obj_t *panel = find_label(lv_layer_top(), tr("powermenu_slide_to_power_off"));
	while (panel && lv_obj_get_parent(panel) != lv_layer_top())
		panel = lv_obj_get_parent(panel);
	return panel && panel == lv_obj_get_child(lv_layer_top(), -1);
}

static void pm_idle(uint32_t ms) { lv_display_get_default()->last_activity_time = lv_tick_get() - ms; }

static int pm_place, pm_slide, pm_step, pm_done;
static uint32_t pm_wait_from, pm_wait;
static lv_obj_t *pm_page;

static void pm_next(int step, uint32_t wait) {
	pm_step = step;
	pm_wait_from = lv_tick_get();
	pm_wait = wait;
}

static void pm_tick(lv_timer_t *timer) {
	if (pm_f.down || lv_tick_elaps(pm_wait_from) < pm_wait)
		return;
	const pm_slide_t *s = &pm_slides[LV_MIN(pm_slide, PM_SLIDES - 1)];
	const char *doing = tr(s->restart ? "powermenu_restarting" : "powermenu_powering_off");
	switch (pm_step) {
	case 0: // the next slide, or the next place
		while (pm_slide < PM_SLIDES && !pm_slides[pm_slide].everywhere && pm_place != PM_SYSTEM)
			pm_slide++;
		if (pm_slide == PM_SLIDES) {
			pm_slide = 0;
			if (++pm_place == PM_PLACES) {
				pm_next(10, 0);
				return;
			}
		}
		pm_go_to(pm_place);
		pm_next(1, 350);
		return;
	case 1:
		pm_page = lv_screen_active();
		power_host_asked = POWER_HOST_ASKED_NOTHING;
		powermenu_show();
		assert(powermenu_is_open());
		pm_next(2, 60);
		return;
	case 2:
		if (!pm_done)
			capture("power-menu");
		pm_drag(s->from, s->to, s->back_to, pm_row(s->restart ? "powermenu_slide_to_restart" : "powermenu_slide_to_power_off"), s->dy, s->ms);
		pm_next(3, 0);
		return;
	case 3: // just let go: it is said, and not done yet
		pm_next(4, 200);
		return;
	case 4: {
		lv_obj_t *said = find_label(lv_layer_top(), doing);
		assert(said && powermenu_is_open());
		printf("POWER_MENU %s, %s, %s: %s\n", pm_place_name[pm_place], s->restart ? "restart" : "off", s->what, visible(said) ? "goes" : "stays");
		assert(visible(said) == s->goes);
		assert(power_host_asked == POWER_HOST_ASKED_NOTHING);
		if (s->goes && pm_done < 2)
			capture(s->restart ? "power-menu-restarting" : "power-menu-powering-off");
		pm_next(5, 800);
		return;
	}
	case 5: {
		power_host_asked_t want = !s->goes ? POWER_HOST_ASKED_NOTHING : s->restart ? POWER_HOST_ASKED_RESTART : POWER_HOST_ASKED_OFF;
		assert(power_host_asked == want);
		assert(powermenu_is_open() == !s->goes);
		assert(lv_screen_active() == pm_page);
		assert(player_sheet_is_open() == (pm_place >= PM_PLAYER_FIRST));
		if (!s->goes) { // home again, and Cancel puts the menu away
			int middle = lv_display_get_horizontal_resolution(NULL) / 2;
			pm_drag(middle, middle, 0, lv_display_get_vertical_resolution(NULL) - 84 - 38, 0, 60);
		}
		pm_next(6, 60);
		return;
	}
	case 6:
		assert(!powermenu_is_open() && lv_screen_active() == pm_page);
		pm_done++;
		pm_slide++;
		pm_next(0, 0);
		return;

	case 10: // left alone, on a lit screen
		pm_go_to(PM_SYSTEM);
		powermenu_show();
		pm_idle(15000);
		pm_next(11, 1500);
		return;
	case 11:
		assert(powermenu_is_open());
		pm_idle(20000);
		pm_next(12, 1500);
		return;
	case 12:
		assert(!powermenu_is_open() && power_screen_is_on());
		puts("POWER_MENU left alone it closes, the screen stays");
		screensaver_set_enabled(true); // which comes up with the screen, and stays under
		power_screen_off();
		pm_next(13, 300);
		return;
	case 13: // the key held in the dark
		assert(!power_screen_is_on());
		gui_notify_power_menu();
		pm_next(14, 600);
		return;
	case 14:
		assert(power_screen_is_on() && powermenu_is_open() && screensaver_is_visible());
		assert(pm_on_top());
		capture("power-menu-from-dark");
		pm_idle(20000);
		pm_next(15, 1500);
		return;
	case 15:
		assert(!powermenu_is_open() && !power_screen_is_on());
		puts("POWER_MENU opened in the dark it lights the screen, over the screensaver, and left alone puts it out");
		screensaver_set_enabled(false);
		screensaver_hide();
		power_screen_on();
		powermenu_show();
		power_screen_off(); // the power key, with the menu up
		pm_next(16, 1500);
		return;
	case 16:
		assert(!powermenu_is_open());
		power_screen_on();
		pm_go_to(PM_PLAYER_SECOND);
		pm_next(17, 500);
		return;

	case 17: // the pulls to the search and back
		assert(lv_screen_active() == main_menu_screen && player_sheet_is_open());
		pm_drag(150, 400, 0, 300, 0, 300);
		pm_next(18, 900);
		return;
	case 18:
		assert(lv_screen_active() == main_menu_screen && player_sheet_is_open());
		pm_go_to(PM_HOME);
		pm_next(19, 500);
		return;
	case 19:
		pm_drag(150, 400, 0, 300, 0, 300);
		pm_next(20, 900);
		return;
	case 20:
		assert(lv_screen_active() != main_menu_screen);
		pm_drag(400, 150, 0, 330, 0, 300);
		pm_next(21, 900);
		return;
	default:
		assert(lv_screen_active() == main_menu_screen);
		printf("UI_TEST_PASS power menu: %d slides from %d places, said before done, the page under it kept, closes by itself, opens in the dark; "
			   "a cover swipe leaves the launcher alone, its own pull opens the search and the search's leaves it\n", pm_done, PM_PLACES);
		fflush(stdout);
		exit(0);
	}
	(void)timer;
}

static void power_menu_states(lv_timer_t *timer) {
	gui_init_rest();
	lv_indev_t *finger = lv_indev_create();
	lv_indev_set_type(finger, LV_INDEV_TYPE_POINTER);
	lv_indev_set_read_cb(finger, pm_read);
	main_menu_pointer(finger);
	searchpull_pointer(finger);
	switcher_edge_back_attach(finger);
	player_play_file(getenv("SONIX_UI_TEST_TRACK"));
	pm_wait_from = lv_tick_get();
	lv_timer_create(pm_tick, 10, NULL);
	lv_timer_pause(timer);
}
