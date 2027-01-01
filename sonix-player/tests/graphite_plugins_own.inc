// The project's own plugins, as built for this computer and through the player's own
// installation: SONIX_UI_TEST_PLUGINS_OWN=1 after "make plugins".
//
//   gameboy   the tile the emulator had before it was a plugin; the list, its two sides
//             and the settings; a game with its cross, buttons and menu; a state saved,
//             left for and come back to; the player's power menu over it; a file that is
//             not a game; a program that dies and one that hangs.
//   nes, megadrive, snes  a cartridge of the tests' own in each (tests/console_roms.py),
//             one of them in a .zip: standing, lying, more buttons, the whole picture.
//   gamepad   the NES again, played with one: the buttons leave the screen and come back
//             under a finger, the menu, a pad that goes out; then its own page, where the
//             buttons are shown by hand. How pads are read is tests/gamepad_test.c.
//   listening what the player remembered before there was a log; a track listened to and
//             the line it leaves; two years of listening (tests/listens.py) on its pages.
//   tags      an album without a cover (tests/untagged.py): "Find cover" in the player's menu
//             while the plugin is not there, and with it; the player, the album and the
//             folder show the new cover; one track's tags, an album's from the catalogues
//             (tools/covers_mock.py), and all albums without covers.
//   metronome the tile it had; a track that goes on until the metronome sounds; the tempo
//             tapped, held, pulled and by the keys; heard behind the power menu, silent
//             when a track is resumed.
//   video     films in folders, one a PSP named, one too large (tests/film_make.c); the
//             buttons that go away, a pause, the menu, the player held each way, the
//             place looked for in every way; left, gone on with, watched to its end. A
//             series: a folder, and files of one name; what comes next, and back to it.
//
// What is heard goes by a sound card that takes its time (tests/paced_alsa.c), and is in
// the file "sound" of the run's folder.
#include "src/gui/bluetooth/btsettings.h"
#include "src/gui/bluetooth/gamepadpage.h"
#include "src/gui/plugins/pluginpage.h"
#include "src/gui/plugins/screenpage.h"
#include "src/system/plugins/listenlog.h"
#include "src/system/plugins/pluginscreen.h"
#include "src/system/input/gamepad.h"

static uint32_t po_picture(void) { // what is on the panel, as one number
	int w, h;
	lv_refr_now(NULL);
	const uint8_t *at = (const uint8_t *)display_capture_frame(&w, &h);
	uint32_t sum = 2166136261u;
	for (int i = 0; i < w * h * 2; i++)
		sum = (sum ^ at[i]) * 16777619u;
	return sum;
}

static bool po_file(const char *name) {
	char path[700];
	snprintf(path, sizeof(path), "%s/%s", getenv("SONIX_SD_ROOT"), name);
	return access(path, F_OK) == 0;
}

static void po_tap(int x, int y) {
	input(x, y, true);
	input(x, y, false);
}

// The menus of the toolkit (plugins/sdk/draw.c), without a title and with one.
static void po_line(int line, int of) { po_tap(240, lv_display_get_vertical_resolution(NULL) / 2 - (32 + of * 76 + (of - 1) * 10) / 2 + 16 + 38 + line * 86); }

static void po_signal(const char *program, const char *name) {
	char command[200]; // by its own name, or behind qemu
	snprintf(command, sizeof(command), "pkill -%s -x %.15s || pkill -%s -f '[r]eal/%s'", name, program, name, program);
	assert(system(command) == 0);
}

static void po_power_cancel(void) {
	lv_obj_t *cancel = dt_label(lv_layer_top(), tr("cancel"));
	assert(cancel);
	lv_area_t of;
	lv_obj_get_coords(cancel, &of);
	po_tap((of.x1 + of.x2) / 2, of.y1 - 40);
}

static int po_waiting, po_ticks;
#define PO_WAIT(what) \
	do { \
		if (!(what)) { \
			if (++po_waiting == 60) { \
				printf("plugins: step %d waits for %s\n", step, #what); \
				capture("own-stuck"); \
			} \
			assert(po_waiting < 62); \
			return false; \
		} \
		po_waiting = 0; \
	} while (0)
#define PO_TICKS(n) \
	do { \
		if (++po_ticks < (n)) \
			return false; \
		po_ticks = 0; \
	} while (0)
#define PO_GAME_ON (screenpage_is_open() && !pg_shown("Game Boy"))

// One step of it; true when the next one may come.
static bool po_gameboy(int step) {
	static uint32_t was, now;
	static lv_obj_t *page, *game;
	switch (step) {
	case 0:
		assert(!main_menu_available(HOME_GEARBOY) && !main_menu_contains(HOME_GEARBOY));
		pg_click("Game Boy");
		return true;
	case 1:
		capture("own-gameboy-about");
		pg_click(tr("plugins_install"));
		return true;
	case 2:
		PO_WAIT(pluginstore_state() == PLUGINSTORE_IDLE);
		assert(plugins_known("gameboy") && plugintile_home(plugins_slot("gameboy")) == HOME_GEARBOY);
		assert(main_menu_available(HOME_GEARBOY) && !main_menu_available((home_item_t)(HOME_PLUGIN_1 + plugins_slot("gameboy"))));
		assert(!strcmp(main_menu_tag(HOME_GEARBOY), "Game Boy") && main_menu_move(HOME_GEARBOY, 1));
		sx_toast_dismiss();
		switch_screen_return_to(main_menu_screen);
		return true;
	case 3:
		PO_TICKS(3);
		capture("own-gameboy-tile");
		plugintile_open(plugins_slot("gameboy"));
		page = lv_screen_active();
		return true;
	case 4:
		PO_WAIT(pg_shown("sonix ball"));
		assert(pg_shown("World") && pg_shown("Noise") && !pg_shown("broken") && !pg_shown("Sonix Color"));
		capture("own-gameboy-list");
		pg_click("Color");
		return true;
	case 5:
		PO_WAIT(pg_shown("Sonix Color"));
		assert(!pg_shown("Noise"));
		capture("own-gameboy-color");
		lv_obj_send_event(lv_obj_get_parent(find_image(lv_screen_active(), &icon_music_settings)), LV_EVENT_CLICKED, NULL);
		return true;
	case 6:
		PO_WAIT(pg_shown("Палитра"));
		capture("own-gameboy-settings");
		pg_click("Чёрно-белая");
		return true;
	case 7:
		PO_TICKS(4);
		capture("own-gameboy-settings-changed");
		assert(po_file(".local/plugin-data/gameboy/settings"));
		back_btn_cb(NULL);
		return true;
	case 8:
		PO_WAIT(pg_shown("Sonix Color"));
		pg_click("Sonix Color");
		return true;
	case 9:
		PO_WAIT(PO_GAME_ON);
		game = lv_screen_active();
		assert(game != page && pluginscreen_running());
		return true;
	case 10: // the ball goes right, then up and to the right
		PO_TICKS(3);
		was = po_picture();
		capture("own-gameboy-game");
		input(200, 576, true);
		return true;
	case 11:
		PO_TICKS(3);
		assert((now = po_picture()) != was);
		was = now;
		input(190, 510, true);
		return true;
	case 12:
		PO_TICKS(3);
		input(190, 510, false);
		assert(po_picture() != was);
		input(407, 505, true); // A: a beep
		return true;
	case 13:
		PO_TICKS(2);
		input(407, 505, false);
		capture("own-gameboy-moved");
		assert(pluginscreen_awake());
		po_tap(240, 216);
		return true;
	case 14:
		PO_TICKS(3);
		was = po_picture();
		capture("own-gameboy-menu");
		return true;
	case 15: // nothing moves meanwhile
		PO_TICKS(3);
		assert(po_picture() == was && !pluginscreen_awake());
		po_line(1, 5);
		return true;
	case 16:
		PO_WAIT(pg_toast("Состояние сохранено"));
		assert(po_file("Games/Saves"));
		capture("own-gameboy-saved");
		sx_toast_dismiss();
		input(40, 576, true);
		return true;
	case 17:
		PO_TICKS(4);
		input(40, 576, false);
		capture("own-gameboy-left");
		gui_notify_key(GUI_KEY_PLAY_PAUSE);
		return true;
	case 18: // the button's menu takes the first tap
		PO_TICKS(3);
		assert(po_picture() != was);
		po_line(2, 5);
		return true;
	case 19:
		PO_WAIT(pg_toast("Состояние загружено"));
		sx_toast_dismiss();
		return true;
	case 20:
		PO_TICKS(2);
		capture("own-gameboy-loaded");
		po_tap(240, 216);
		return true;
	case 21:
		PO_TICKS(3);
		po_line(3, 5);
		return true;
	case 22:
		PO_TICKS(3);
		capture("own-gameboy-menu-settings");
		po_tap(240, lv_display_get_vertical_resolution(NULL) / 2 + 24); // the middle one of three
		return true;
	case 23:
		PO_TICKS(3);
		capture("own-gameboy-menu-shader");
		po_tap(240, 40); // beside it
		return true;
	case 24:
		PO_TICKS(3);
		capture("own-gameboy-shader");
		powermenu_show();
		return true;
	case 25:
		PO_TICKS(4);
		capture("own-gameboy-power");
		assert(powermenu_is_open());
		was = pluginscreen_awake();
		assert(!was);
		po_power_cancel();
		return true;
	case 26: // whoever comes back finds the menu, and goes on
		PO_TICKS(6);
		assert(!powermenu_is_open());
		capture("own-gameboy-back");
		po_line(0, 5);
		return true;
	case 27:
		PO_TICKS(3);
		assert(pluginscreen_awake());
		po_signal("gameboy_play", "KILL");
		return true;
	case 28:
		PO_WAIT(pg_toast(tr("plugins_screen_failed")));
		assert(lv_screen_active() == page && !pluginscreen_running());
		return true;
	case 29:
		PO_WAIT(pg_shown("Недавние"));
		capture("own-gameboy-died");
		sx_toast_dismiss();
		pg_click("Sonix Color");
		return true;
	case 30:
		PO_WAIT(PO_GAME_ON);
		po_signal("gameboy_play", "STOP");
		return true;
	case 31:
		PO_WAIT(pg_toast(tr("plugins_screen_failed")));
		assert(lv_screen_active() == page);
		sx_toast_dismiss();
		return true;
	case 32:
		PO_WAIT(pg_shown("Недавние"));
		// The page is called the same as its first side.
		lv_obj_send_event(lv_obj_get_child(lv_obj_get_parent(pg_pressable("Color")), 0), LV_EVENT_CLICKED, NULL);
		return true;
	case 33:
		PO_WAIT(pg_shown("sonix ball"));
		pg_click("sonix ball");
		return true;
	case 34:
		PO_WAIT(PO_GAME_ON);
		return true;
	case 35:
		PO_TICKS(3);
		capture("own-gameboy-first");
		po_tap(240, 216);
		return true;
	case 36:
		PO_TICKS(3);
		po_line(4, 5);
		return true;
	case 37:
		PO_WAIT(lv_screen_active() == page && !pluginscreen_running());
		PO_WAIT(pg_shown("Noise"));
		assert(!pg_toast(tr("plugins_screen_failed")));
		pg_click("Noise");
		return true;
	case 38:
		PO_WAIT(PO_GAME_ON);
		return true;
	case 39:
		PO_TICKS(3);
		capture("own-gameboy-noise");
		switch_screen_return_to(main_menu_screen); // as a long press on the button goes home
		return true;
	case 40:
		PO_WAIT(!pluginscreen_running());
		assert(!pg_toast(tr("plugins_screen_failed")));
		return true;
	default:
		return false;
	}
}

// The other consoles. `right`: where the cross says so, standing.
typedef struct {
	const char *id, *name, *about;
	int height, right_x, right_y[2]; // of the picture; at 800 and at 720
	int lines, also;				 // in the settings over the game; one that is a switch
} po_console_t;

// A line of a menu while the player lies.
static void po_line_lying(int line, int of, bool titled) {
	int y = 240 - (32 + of * 76 + (of - 1) * 10 + (titled ? 48 : 0)) / 2 + 16 + (titled ? 48 : 0) + 38 + line * 86;
	po_tap(479 - y, lv_display_get_vertical_resolution(NULL) / 2);
}

// Both lines of a plugin's tile are written at their own size, whatever size that is.
// Asked again until it says so; the plugin's page in the store is in front at first.
static bool po_tile_fits(const char *id, const char *name, const char *about) {
	static int size = -1;
	const home_item_t tile = plugintile_home(plugins_slot(id));
	if (size < 0) {
		if (!main_menu_contains(tile))
			pg_click(tr("plugins_home_tile"));
		switch_screen_return_to(main_menu_screen);
	} else {
		lv_obj_t *box = lv_obj_get_child(home_pager(), pg_home_place(tile) / HOME_CUSTOM_SLOTS), *first = dt_label(box, name);
		assert(first && lv_obj_get_style_text_font(first, 0) == &font_ui_24_bold);
		lv_obj_t *second = dt_label(lv_obj_get_parent(first), about);
		assert(second && lv_obj_get_style_text_font(second, 0) == &font_ui_20 && strcmp(lv_label_get_text(second), about) == 0);
		char file[48];
		snprintf(file, sizeof(file), "own-%s-tile-%d", id, size);
		capture(file);
	}
	if (++size <= FONTS_TEXT_HUGE) {
		fonts_set_text_size(size);
		main_menu_turn_to(tile);
		return false;
	}
	size = -1;
	const char *wanted = getenv("SONIX_UI_TEST_TEXT_SIZE"); // the one the whole run is for
	fonts_set_text_size(wanted ? atoi(wanted) : FONTS_TEXT_NORMAL);
	return true;
}

static bool po_console(const po_console_t *is, int step) {
	static uint32_t was;
	static lv_obj_t *page;
	const int panel = lv_display_get_vertical_resolution(NULL);
	char name[80];
#define PO_SHOT(what) (snprintf(name, sizeof(name), "own-%s-%s", is->id, what), capture(name))
	switch (step) {
	case 0:
		pg_click(is->name);
		return true;
	case 1:
		PO_SHOT("about");
		pg_click(tr("plugins_install"));
		return true;
	case 2:
		PO_WAIT(pluginstore_state() == PLUGINSTORE_IDLE && plugins_known(is->id));
		sx_toast_dismiss();
		if (!po_tile_fits(is->id, is->name, is->about))
			return false;
		switch_screen_return_to(main_menu_screen);
		plugintile_open(plugins_slot(is->id));
		page = lv_screen_active();
		return true;
	case 3:
		PO_WAIT(pg_shown("Sonix Ball"));
		PO_SHOT("list");
		lv_obj_send_event(lv_obj_get_parent(find_image(lv_screen_active(), &icon_music_settings)), LV_EVENT_CLICKED, NULL);
		return true;
	case 4:
		PO_WAIT(pg_shown("Вертикально"));
		PO_SHOT("settings");
		back_btn_cb(NULL);
		return true;
	case 5:
		PO_WAIT(pg_shown("Sonix Ball"));
		pg_click("Sonix Ball");
		return true;
	case 6:
		PO_WAIT(screenpage_is_open() && !pg_shown(is->name));
		return true;
	case 7:
		PO_TICKS(4);
		PO_SHOT("game");
		was = po_picture();
		input(is->right_x, is->right_y[panel < 800], true);
		return true;
	case 8:
		PO_TICKS(3);
		input(is->right_x, is->right_y[panel < 800], false);
		PO_SHOT("moved");
		assert(po_picture() != was);
		po_tap(240, is->height / 2);
		return true;
	case 9:
		PO_TICKS(3);
		PO_SHOT("menu");
		po_line(1, 5);
		return true;
	case 10:
		PO_WAIT(pg_toast("Состояние сохранено"));
		sx_toast_dismiss();
		po_tap(240, is->height / 2);
		return true;
	case 11:
		PO_TICKS(3);
		po_line(3, 5);
		return true;
	case 12:
		PO_TICKS(3);
		PO_SHOT("menu-settings");
		po_tap(240, panel / 2 - (32 + is->lines * 86 - 10 + 48) / 2 + 16 + 48 + 38); // the first: lying
		return true;
	case 13:
		PO_TICKS(2);
		po_tap(240, panel / 2 - (32 + is->lines * 86 - 10 + 48) / 2 + 16 + 48 + 38 + is->also * 86);
		return true;
	case 14:
		PO_TICKS(2);
		PO_SHOT("menu-settings-changed");
		po_tap(240, 12);
		return true;
	case 15:
		PO_TICKS(3);
		PO_SHOT("lying");
		po_tap(239, panel / 2);
		return true;
	case 16:
		PO_TICKS(3);
		PO_SHOT("lying-menu");
		po_line_lying(2, 5, false);
		return true;
	case 17:
		PO_WAIT(pg_toast("Состояние загружено"));
		PO_TICKS(3);
		PO_SHOT("lying-loaded");
		sx_toast_dismiss();
		po_tap(239, panel / 2);
		return true;
	case 18:
		PO_TICKS(3);
		po_line_lying(3, 5, false);
		return true;
	case 19:
		PO_TICKS(3);
		PO_SHOT("lying-settings");
		po_line_lying(0, is->lines, true); // the other way
		return true;
	case 20:
		PO_TICKS(2);
		po_line_lying(0, is->lines, true); // and standing, with what else was chosen
		return true;
	case 21:
		PO_TICKS(2);
		po_tap(470, panel / 2);
		return true;
	case 22:
		PO_TICKS(3);
		PO_SHOT("standing-changed");
		gui_notify_key(GUI_KEY_PLAY_PAUSE);
		return true;
	case 23:
		PO_TICKS(3);
		po_line(4, 5);
		return true;
	case 24:
		PO_WAIT(lv_screen_active() == page && !pluginscreen_running());
		PO_WAIT(pg_shown("Недавние"));
		assert(!pg_toast(tr("plugins_screen_failed")) && po_file("Games/Saves"));
		PO_SHOT("over");
		return true;
	default:
		return false;
	}
#undef PO_SHOT
}
static bool po_nes(int step) { return po_console(&(po_console_t){"nes", "NES", "Nintendo", 448, 170, {592, 553}, 5, 1}, step); }
static bool po_megadrive(int step) { return po_console(&(po_console_t){"megadrive", "Mega Drive", "Sega", 336, 200, {546, 512}, 4, 1}, step); }
static bool po_snes(int step) { return po_console(&(po_console_t){"snes", "SNES", "Nintendo", 448, 190, {625, 613}, 4, 1}, step); }

static void po_pad(uint32_t held) { // pressed and let go
	gamepad_test(held, 1);
	gamepad_test(0, 1);
}

static bool po_gamepad(int step) {
	static uint32_t was;
	static lv_obj_t *page;
	static int shown;
	const int panel = lv_display_get_vertical_resolution(NULL);
	switch (step) {
	case 0:
		if (!plugins_known("nes"))
			pg_click("NES");
		return true;
	case 1:
		if (!plugins_known("nes"))
			pg_click(tr("plugins_install"));
		return true;
	case 2:
		PO_WAIT(pluginstore_state() == PLUGINSTORE_IDLE && plugins_known("nes"));
		sx_toast_dismiss();
		switch_screen_return_to(main_menu_screen);
		plugintile_open(plugins_slot("nes"));
		page = lv_screen_active();
		return true;
	case 3:
		PO_WAIT(pg_shown("Sonix Ball"));
		pg_click("Sonix Ball");
		return true;
	case 4:
		PO_WAIT(screenpage_is_open() && !pg_shown("NES"));
		PO_TICKS(4);
		gamepad_test(0, 1); // it has come, and is not used yet
		return true;
	case 5:
		PO_TICKS(3);
		capture("own-pad-came");
		was = po_picture();
		gamepad_test(SCREENLINK_PAD_RIGHT, 1);
		return true;
	case 6:
		PO_TICKS(3);
		gamepad_test(0, 1);
		capture("own-pad-right"); // alone on the panel, in the middle of it
		assert(po_picture() != was && pluginscreen_awake());
		was = po_picture();
		gamepad_test(SCREENLINK_PAD_UP | SCREENLINK_PAD_EAST, 1);
		return true;
	case 7:
		PO_TICKS(3);
		gamepad_test(0, 1);
		capture("own-pad-up");
		assert(po_picture() != was);
		po_pad(SCREENLINK_PAD_HOME);
		return true;
	case 8:
		PO_TICKS(3);
		was = po_picture();
		capture("own-pad-menu");
		assert(!pluginscreen_awake());
		po_pad(SCREENLINK_PAD_DOWN);
		return true;
	case 9:
		PO_TICKS(3);
		assert(po_picture() != was);
		capture("own-pad-menu-second");
		powermenu_show(); // the player's own over it takes nothing along
		return true;
	case 10:
		PO_TICKS(4);
		po_pad(SCREENLINK_PAD_YES | SCREENLINK_PAD_SOUTH);
		po_power_cancel();
		return true;
	case 11:
		PO_TICKS(6);
		assert(!powermenu_is_open() && !pg_toast("Состояние сохранено") && !pluginscreen_awake());
		po_pad(SCREENLINK_PAD_YES | SCREENLINK_PAD_SOUTH);
		return true;
	case 12:
		PO_WAIT(pg_toast("Состояние сохранено"));
		sx_toast_dismiss();
		return true;
	case 13:
		PO_TICKS(3);
		assert(pluginscreen_awake());
		was = po_picture();
		input(170, panel < 800 ? 553 : 592, true); // the finger that brings the buttons back presses none
		return true;
	case 14:
		PO_TICKS(3);
		capture("own-pad-touched");
		assert(po_picture() != was);
		was = po_picture();
		return true;
	case 15:
		PO_TICKS(3);
		assert(po_picture() == was);
		input(170, panel < 800 ? 553 : 592, false);
		input(170, panel < 800 ? 553 : 592, true);
		return true;
	case 16:
		PO_TICKS(3);
		input(170, panel < 800 ? 553 : 592, false);
		assert(po_picture() != was);
		po_pad(SCREENLINK_PAD_START);
		return true;
	case 17:
		PO_TICKS(3);
		gamepad_test(0, 0); // its battery is empty: the game waits
		return true;
	case 18:
		PO_TICKS(3);
		capture("own-pad-gone");
		assert(!pluginscreen_awake());
		gamepad_test(0, 1);
		po_pad(SCREENLINK_PAD_UP); // says where one is
		po_pad(SCREENLINK_PAD_UP); // round to the last one
		po_pad(SCREENLINK_PAD_YES | SCREENLINK_PAD_SOUTH);
		return true;
	case 19:
		PO_WAIT(lv_screen_active() == page && !pluginscreen_running());
		assert(!pg_toast(tr("plugins_screen_failed")));
		switch_screen(btsettings_screen);
		return true;
	case 20:
		PO_WAIT(pg_shown(tr("gamepad_buttons")));
		PO_TICKS(3);
		capture("own-pad-bluetooth");
		pg_click(tr("gamepad_buttons"));
		return true;
	case 21:
		PO_WAIT(lv_screen_active() == gamepadpage_screen);
		gamepad_test(SCREENLINK_PAD_LEFT | SCREENLINK_PAD_SOUTH | SCREENLINK_PAD_L | SCREENLINK_PAD_R2 | SCREENLINK_PAD_HOME | SCREENLINK_PAD_R3, 1);
		return true;
	case 22:
		PO_TICKS(4);
		capture("own-pad-page");
		assert(!pg_shown(tr("gamepad_reset")) && !gamepad_kept());
		gamepad_test(0, 1);
		pg_click(tr("gamepad_teach"));
		shown = 0;
		return true;
	case 23: // twelve of them, each held for two looks: the second is not another one
		PO_TICKS(2);
		if (shown < 24) {
			if (shown == 9)
				capture("own-pad-teach");
			gamepad_test_learned(0x130 + shown / 2);
			shown++;
			return false;
		}
		assert(pg_shown(tr("gamepad_press")) && !gamepad_kept());
		pg_click(tr("gamepad_skip"));
		return true;
	case 24:
		PO_WAIT(gamepad_kept());
		PO_TICKS(3);
		capture("own-pad-taught");
		assert(!pg_shown(tr("gamepad_press")));
		sx_toast_dismiss();
		pg_click(tr("gamepad_reset"));
		assert(!gamepad_kept());
		pg_click(tr("gamepad_teach"));
		return true;
	case 25: // left in the middle: nothing is kept, and it plays again
		PO_TICKS(3);
		gamepad_test_learned(0x133);
		switch_screen_return_to(main_menu_screen);
		return true;
	case 26:
		PO_TICKS(3);
		gamepad_test(SCREENLINK_PAD_LEFT, 1);
		assert(!gamepad_kept() && gamepad_held() == SCREENLINK_PAD_LEFT);
		gamepad_test(0, 0);
		return true;
	default:
		return false;
	}
}

static lv_obj_t *po_scroller(lv_obj_t *root) { // the tall one that moves up and down
	if (lv_obj_is_scrollable(root) && lv_obj_get_height(root) > 400 && lv_obj_get_scroll_bottom(root) + lv_obj_get_scroll_top(root) > 0)
		return root;
	for (uint32_t i = 0; i < lv_obj_get_child_count(root); i++) {
		lv_obj_t *found = po_scroller(lv_obj_get_child(root, (int32_t)i));
		if (found)
			return found;
	}
	return NULL;
}

static void po_scroll(int by) {
	lv_obj_t *list = po_scroller(lv_screen_active());
	assert(list);
	lv_obj_scroll_by_bounded(list, 0, -by, LV_ANIM_OFF);
}

static void po_scroll_to(const char *text) { // the store's list has more than fits
	for (int i = 0; i < 6 && !pg_shown(text); i++)
		po_scroll(300);
}

static bool po_listening(int step) {
	static bool last_year;
	static char log[600];
	const char *root = getenv("SONIX_SD_ROOT");
	char path[1300], line[2000];
	switch (step) {
	case 0: {
		static const char *const HEARD[] = {"Pink Floyd/The Dark Side of the Moon/01 Time.flac", "Pink Floyd/The Dark Side of the Moon/02 Money.flac", "Кино/Группа крови/01 Группа крови.flac", "Кино/Группа крови/01 Группа крови.flac"};
		static const char *const TITLE[] = {"Time", "Money", "Группа крови", "Группа крови"};
		time_t now = time(NULL);
		for (int i = 0; i < 4; i++) {
			snprintf(path, sizeof(path), "%s/Music/%s", root, HEARD[i]);
			assert(library_history_record_at(library_database_epoch(), path, TITLE[i], i < 2 ? "Pink Floyd" : "Кино", now - 86400 + i * 60) > 0);
		}
		snprintf(log, sizeof(log), "%s/.local/listens", root);
		assert(access(log, F_OK)); // nobody asked
		pg_click("Статистика");
		return true;
	}
	case 1:
		capture("own-listening-about");
		pg_click(tr("plugins_install"));
		return true;
	case 2:
		PO_WAIT(pluginstore_state() == PLUGINSTORE_IDLE && plugins_known("listening") && plugins_listen());
		sx_toast_dismiss();
		if (!po_tile_fits("listening", "Статистика", "Ваша музыка"))
			return false;
		plugintile_open(plugins_slot("listening"));
		return true;
	case 3: // the history is taken in by itself
		PO_WAIT(pg_shown("Time"));
		assert(pg_shown("Группа крови"));
		snprintf(path, sizeof(path), "%s/history.tsv", log);
		assert(access(path, R_OK) == 0);
		capture("own-listening-first");
		pg_click("Time");
		return true;
	case 4:
		PO_TICKS(30);
		pg_click("Money");
		return true;
	case 5: {
		PO_TICKS(8);
		time_t now = time(NULL);
		struct tm at;
		localtime_r(&now, &at);
		strftime(line, sizeof(line), "%Y-%m", &at);
		snprintf(path, sizeof(path), "%s/%.20s.tsv", log, line);
		FILE *file = fopen(path, "r");
		PO_WAIT(file);
		assert(fgets(line, sizeof(line), file));
		fclose(file);
		printf("listening: %s", line);
		long long when;
		long heard, length;
		assert(sscanf(line, "%lld\t%ld\t%ld\t\tcard\tFLAC", &when, &heard, &length) == 3 && heard >= 5 && heard <= 12 && length == 60);
		assert(strstr(line, "\tTime\tPink Floyd\tThe Dark Side of the Moon\tProgressive Rock\t1973\tMusic/Pink Floyd/The Dark Side of the Moon/01 Time.flac\n"));
		audio_stop();
		listenlog_flush(); // as when the card goes
		snprintf(line, sizeof(line), "rm -r '%s' && mv '%s-made' '%s'", log, log, log);
		assert(system(line) == 0);
		if (player_sheet_is_open())
			back_btn_cb(NULL);
		return true;
	}
	case 6:
		PO_WAIT(!player_sheet_is_open());
		switch_screen_return_to(main_menu_screen);
		PO_TICKS(4);
		plugintile_open(plugins_slot("listening"));
		return true;
	case 7:
		PO_WAIT(pg_shown("Последние 7 дней") && pg_shown("Все исполнители"));
		return true;
	case 8:
		PO_TICKS(6);
		capture("own-listening-week");
		po_scroll(620);
		return true;
	case 9:
		PO_TICKS(6);
		capture("own-listening-week-2");
		po_scroll(620);
		return true;
	case 10:
		PO_TICKS(4);
		capture("own-listening-week-3");
		po_scroll(4000);
		return true;
	case 11:
		PO_TICKS(4);
		capture("own-listening-week-4");
		pg_click("Год");
		return true;
	case 12:
		PO_WAIT(pg_shown("Что ещё интересного"));
		if (!pg_shown("Ваш портрет")) { // the first days of a year: there is little in it yet
			assert(!last_year);
			last_year = true;
			pg_click("Годом раньше");
			return false;
		}
		assert(pg_shown("По месяцам"));
		PO_TICKS(4);
		capture("own-listening-year");
		pg_click("Ваш портрет");
		return true;
	case 13:
		PO_WAIT(pg_shown("В цифрах"));
		PO_TICKS(3);
		capture("own-listening-portrait");
		po_scroll(650);
		return true;
	case 14:
		PO_TICKS(3);
		capture("own-listening-portrait-2");
		back_btn_cb(NULL);
		return true;
	case 15:
		if (last_year) {
			PO_WAIT(pg_shown("Ваш портрет"));
			last_year = false;
			back_btn_cb(NULL);
			return false;
		}
		PO_WAIT(pg_shown("Достижения"));
		pg_click("Достижения");
		return true;
	case 16:
		PO_WAIT(pg_shown("Ещё впереди"));
		PO_TICKS(3);
		capture("own-listening-awards");
		back_btn_cb(NULL);
		return true;
	case 17:
		PO_WAIT(pg_shown("Рекорды"));
		pg_click("Рекорды");
		return true;
	case 18:
		PO_WAIT(pg_shown("Самое-самое"));
		PO_TICKS(3);
		capture("own-listening-records");
		back_btn_cb(NULL);
		return true;
	case 19: {
		PO_WAIT(pg_shown("Рекорды"));
		time_t now = time(NULL);
		struct tm at;
		localtime_r(&now, &at);
		snprintf(line, sizeof(line), "Итоги %d года", at.tm_year + 1900);
		if (!pg_shown(line)) // not a note of music in it so far
			snprintf(line, sizeof(line), "Итоги %d года", at.tm_year + 1899);
		pg_click(line);
		return true;
	}
	case 20:
		PO_WAIT(pg_shown("Исполнитель года"));
		PO_TICKS(5);
		capture("own-listening-review");
		po_scroll(640);
		return true;
	case 21:
		PO_TICKS(5);
		capture("own-listening-review-2");
		po_scroll(640);
		return true;
	case 22:
		PO_TICKS(5);
		capture("own-listening-review-3");
		back_btn_cb(NULL);
		return true;
	case 23:
		PO_WAIT(pg_shown("Что ещё интересного"));
		if (!pg_shown("Все исполнители")) { // nor to name anybody in it
			pg_click("Неделя");
			return false;
		}
		pg_click("Pink Floyd");
		return true;
	case 24:
		PO_WAIT(pg_shown("За последние двенадцать месяцев"));
		PO_TICKS(5);
		capture("own-listening-artist");
		back_btn_cb(NULL);
		return true;
	case 25:
		PO_WAIT(pg_shown("Все исполнители"));
		pg_click("Все исполнители");
		return true;
	case 26:
		// Who was heard in a week depends on the day and the hour it is looked at.
		PO_WAIT(pg_shown("Исполнители") && !pg_shown("Все исполнители") && pg_shown("Последние 7 дней"));
		PO_TICKS(5);
		capture("own-listening-artists");
		back_btn_cb(NULL);
		return true;
	case 27:
		PO_WAIT(pg_shown("В этот день"));
		pg_click("В этот день");
		return true;
	case 28:
		PO_WAIT(pg_shown("Повторить тот день"));
		PO_TICKS(5);
		capture("own-listening-today");
		back_btn_cb(NULL);
		return true;
	case 29:
		PO_WAIT(pg_shown("Давно не звучало"));
		pg_click("Давно не звучало");
		return true;
	case 30:
		PO_WAIT(pg_shown("Включить все"));
		PO_TICKS(5);
		capture("own-listening-forgotten");
		pg_click("Включить все");
		return true;
	case 31: {
		PO_TICKS(8);
		device_state_t state;
		device_state_get(&state);
		assert(state.status == AUDIO_STATUS_PLAYING && strstr(state.current_file, "/Queen/"));
		capture("own-listening-forgotten-on");
		audio_stop();
		if (player_sheet_is_open())
			back_btn_cb(NULL);
		// Removed, it takes the log along.
		assert(pluginstore_remove("listening"));
		return true;
	}
	case 32:
		PO_WAIT(pluginstore_state() == PLUGINSTORE_FINISHED && !plugins_known("listening"));
		pluginstore_acknowledge();
		assert(access(log, F_OK) && !plugins_listen());
		return true;
	default:
		return false;
	}
}

// Where the metronome has its things, from the bottom up (plugins/metronome/main.c).
#define PM_BOTTOM (panel - 68)
#define PM_SLIDER (panel - 150)
#define PM_NUMBER (panel - 254)

static bool po_metronome(int step) {
	static uint32_t was;
	const int panel = lv_display_get_vertical_resolution(NULL);
	switch (step) {
	case 0:
		assert(!main_menu_available(HOME_METRONOME) && !main_menu_contains(HOME_METRONOME));
		po_scroll_to("Метроном");
		pg_click("Метроном");
		return true;
	case 1:
		capture("own-metronome-about");
		pg_click(tr("plugins_install"));
		return true;
	case 2:
		PO_WAIT(pluginstore_state() == PLUGINSTORE_IDLE);
		assert(plugins_known("metronome") && plugintile_home(plugins_slot("metronome")) == HOME_METRONOME && main_menu_available(HOME_METRONOME));
		assert(!strcmp(main_menu_tag(HOME_METRONOME), "Метроном") && main_menu_move(HOME_METRONOME, 1));
		sx_toast_dismiss();
		audio_play(getenv("SONIX_UI_TEST_TRACK"));
		switch_screen_return_to(main_menu_screen);
		return true;
	case 3: // it has no pages: its tile opens the screen
		PO_TICKS(3);
		capture("own-metronome-tile");
		plugintile_open(plugins_slot("metronome"));
		return true;
	case 4: // and the music goes on, to be tapped along with
		PO_WAIT(screenpage_is_open() && pluginscreen_running());
		PO_TICKS(4);
		assert(audio_get_status() == AUDIO_STATUS_PLAYING && !pluginscreen_sounds() && !pluginscreen_awake());
		capture("own-metronome");
		was = po_picture();
		return true;
	case 5:
	case 6:
	case 7:
		PO_TICKS(3);
		po_tap(80, PM_BOTTOM);
		return true;
	case 8:
		PO_TICKS(3);
		assert(po_picture() != was);
		capture("own-metronome-tapped");
		po_tap(240, PM_BOTTOM);
		return true;
	case 9:
		PO_WAIT(pluginscreen_sounds());
		assert(audio_get_status() == AUDIO_STATUS_PAUSED && pluginscreen_awake());
		PO_TICKS(6);
		capture("own-metronome-runs");
		was = po_picture();
		return true;
	case 10:
		PO_TICKS(2);
		assert(po_picture() != was);
		po_tap(400, PM_BOTTOM);
		return true;
	case 11:
		PO_TICKS(3);
		capture("own-metronome-bars");
		po_line(2, 7);
		return true;
	case 12:
		PO_TICKS(8);
		capture("own-metronome-three");
		input(380, PM_NUMBER, true); // held, it goes on
		return true;
	case 13:
		PO_TICKS(12);
		input(380, PM_NUMBER, false);
		capture("own-metronome-faster");
		gui_notify_key(GUI_KEY_NEXT);
		return true;
	case 14:
		PO_TICKS(4);
		capture("own-metronome-key");
		input(100, PM_SLIDER, true);
		return true;
	case 15:
		PO_TICKS(2);
		input(479, PM_SLIDER, true);
		return true;
	case 16:
		PO_TICKS(4);
		input(479, PM_SLIDER, false);
		capture("own-metronome-fastest");
		powermenu_show();
		return true;
	case 17: // out of sight it goes on
		PO_TICKS(8);
		assert(powermenu_is_open() && pluginscreen_sounds() && !pluginscreen_awake());
		po_power_cancel();
		return true;
	case 18:
		PO_TICKS(6);
		assert(!powermenu_is_open() && pluginscreen_sounds() && pluginscreen_awake());
		audio_resume(); // whoever plays something else has the sound
		return true;
	case 19:
		PO_WAIT(!pluginscreen_sounds() && !pluginscreen_awake());
		PO_TICKS(8);
		assert(audio_get_status() == AUDIO_STATUS_PLAYING);
		capture("own-metronome-gave-way");
		gui_notify_key(GUI_KEY_PLAY_PAUSE);
		return true;
	case 20:
		PO_WAIT(pluginscreen_sounds());
		assert(audio_get_status() == AUDIO_STATUS_PAUSED);
		po_tap(46, 46);
		return true;
	case 21:
		PO_WAIT(!pluginscreen_running() && lv_screen_active() == main_menu_screen);
		assert(!pluginscreen_sounds() && po_file(".local/plugin-data/metronome/settings"));
		plugintile_open(plugins_slot("metronome"));
		return true;
	case 22: // as it was left
		PO_WAIT(screenpage_is_open() && pluginscreen_running());
		PO_TICKS(4);
		capture("own-metronome-again");
		input(100, 200, true);
		return true;
	case 23:
		input(330, 210, true);
		input(330, 210, false);
		return true;
	case 24:
		PO_WAIT(!pluginscreen_running() && lv_screen_active() == main_menu_screen);
		assert(!pg_toast(tr("plugins_screen_failed")));
		return true;
	default:
		return false;
	}
}

static bool pv_says_in(lv_obj_t *root, const char *part) {
	if (lv_obj_is_hidden(root))
		return false;
	if (lv_obj_check_type(root, &lv_label_class) && strstr(lv_label_get_text(root), part))
		return true;
	for (uint32_t i = 0; i < lv_obj_get_child_count(root); i++)
		if (pv_says_in(lv_obj_get_child(root, (int)i), part))
			return true;
	return false;
}
static bool pv_says(const char *part) { return pv_says_in(lv_screen_active(), part); }

// On the film's own axes: it lies with its top to the right.
static void pv_input(int x, int y, bool on) { input(479 - y, x, on); }
static void pv_tap(int x, int y) {
	pv_input(x, y, true);
	pv_input(x, y, false);
}
static bool pv_list(void) { return !screenpage_is_open() && !pluginscreen_running() && pg_shown("Сериал") && !pv_says("Готовлю"); }
#define PV_FILM (screenpage_is_open() && pluginscreen_running())

static bool po_video(int step) {
	static uint32_t was;
	const int panel = lv_display_get_vertical_resolution(NULL);
	switch (step) {
	case 0:
		po_scroll_to("Видео");
		pg_click("Видео");
		return true;
	case 1:
		capture("own-video-about");
		pg_click(tr("plugins_install"));
		return true;
	case 2:
		PO_WAIT(pluginstore_state() == PLUGINSTORE_IDLE && plugins_known("video"));
		sx_toast_dismiss();
		audio_play(getenv("SONIX_UI_TEST_TRACK"));
		switch_screen_return_to(main_menu_screen);
		plugintile_open(plugins_slot("video"));
		return true;
	case 3: // the PSP's file has a name inside; what is in no folder for films is not looked at
		PO_WAIT(pv_list());
		PO_TICKS(4);
		capture("own-video-list");
		assert(pg_shown("Короткий фильм") && pg_shown("Дорога на край света") && !pg_shown("M4V00001") && pv_says("1600 × 900") && pv_says("Файл повреждён"));
		assert(!pv_says("Серия") && !pv_says("Продолжить") && po_file(".local/plugin-data/video/films"));
		pg_click("Сериал");
		return true;
	case 4:
		PO_WAIT(pg_shown("Серия 10") && !pv_says("Готовлю"));
		PO_TICKS(3);
		capture("own-video-folder");
		back_btn_cb(NULL);
		return true;
	case 5:
		PO_WAIT(pv_list());
		lv_obj_send_event(lv_obj_get_parent(find_image(lv_screen_active(), &icon_music_settings)), LV_EVENT_CLICKED, NULL);
		return true;
	case 6:
		PO_WAIT(pg_shown("Во весь экран"));
		capture("own-video-settings");
		back_btn_cb(NULL);
		return true;
	case 7:
		PO_WAIT(pv_list());
		pg_click("Короткий фильм");
		return true;
	case 8: // the music gives way to it, and the screen stays lit
		PO_WAIT(PV_FILM && pluginscreen_sounds());
		PO_TICKS(3);
		assert(audio_get_status() == AUDIO_STATUS_PAUSED && pluginscreen_awake());
		capture("own-video-begins");
		return true;
	case 9:
		PO_TICKS(36);
		capture("own-video-plain"); // the buttons went, there is something to read
		pv_tap(panel / 2, 200);
		return true;
	case 10:
		PO_TICKS(6);
		capture("own-video-buttons");
		pv_tap(panel / 2, 240); // a pause
		return true;
	case 11:
		PO_TICKS(3);
		assert(!pluginscreen_awake() && !pluginscreen_sounds());
		was = po_picture();
		capture("own-video-pause");
		return true;
	case 12:
		PO_TICKS(8);
		assert(po_picture() == was);
		pv_input(150, 440, true); // the slider
		return true;
	case 13:
		PO_TICKS(1);
		pv_input(panel / 2, 440, true);
		return true;
	case 14:
		PO_TICKS(3);
		capture("own-video-slider");
		pv_input(panel / 2, 440, false);
		return true;
	case 15:
		PO_TICKS(6);
		assert(po_picture() != was);
		capture("own-video-there"); // the picture of that place, still paused
		assert(!pluginscreen_sounds());
		gui_notify_key(GUI_KEY_PLAY_PAUSE);
		return true;
	case 16:
		PO_WAIT(pluginscreen_sounds());
		pv_tap(panel - 46, 40);
		return true;
	case 17:
		PO_TICKS(4);
		capture("own-video-menu");
		assert(!pluginscreen_sounds());
		po_line_lying(1, 4, false); // all of the screen
		return true;
	case 18:
		PO_TICKS(4);
		po_line_lying(2, 4, false); // the other way
		return true;
	case 19:
		PO_TICKS(4);
		capture("own-video-menu-other");
		input(240, 40, true); // beside it
		input(240, 40, false);
		return true;
	case 20:
		PO_WAIT(pluginscreen_sounds());
		PO_TICKS(3);
		capture("own-video-other");
		po_tap(40, 46); // the menu again: its top is on the left now
		return true;
	case 21:
		PO_TICKS(4);
		po_tap(240 - (32 + 4 * 76 + 3 * 10) / 2 + 16 + 38 + 2 * 86, panel / 2);
		return true;
	case 22:
		PO_TICKS(5);
		capture("own-video-menu-standing");
		po_tap(240, 60);
		return true;
	case 23:
		PO_WAIT(pluginscreen_sounds());
		PO_TICKS(4);
		capture("own-video-standing");
		po_tap(370, panel - 90); // ten seconds on
		return true;
	case 24:
		PO_TICKS(4);
		capture("own-video-standing-on");
		po_tap(240, 300); // the picture: lying again
		return true;
	case 25:
		PO_TICKS(8);
		pv_tap(80, 240); // twice at the left: back
		pv_tap(80, 240);
		return true;
	case 26:
		PO_TICKS(3);
		capture("own-video-twice");
		pv_input(300, 200, true); // and along the picture
		return true;
	case 27:
		PO_TICKS(1);
		pv_input(340, 204, true);
		pv_input(400, 206, true);
		return true;
	case 28:
		PO_TICKS(3);
		capture("own-video-drawn");
		pv_input(400, 206, false);
		return true;
	case 29:
		PO_WAIT(pluginscreen_sounds());
		PO_TICKS(3);
		powermenu_show(); // it waits while something is over it
		return true;
	case 30:
		PO_TICKS(6);
		assert(powermenu_is_open() && !pluginscreen_sounds() && !pluginscreen_awake());
		po_power_cancel();
		return true;
	case 31:
		PO_TICKS(6);
		assert(!pluginscreen_sounds());
		capture("own-video-after-power");
		pv_tap(46, 40);
		return true;
	case 32: // the list knows where it was left
		PO_WAIT(pv_list() && pg_shown("Продолжить просмотр"));
		PO_TICKS(4);
		assert(pv_says("осталось"));
		capture("own-video-left");
		pg_click("Короткий фильм");
		return true;
	case 33:
		PO_WAIT(PV_FILM && pluginscreen_sounds());
		PO_TICKS(3);
		capture("own-video-goes-on");
		pv_input(150, 440, true);
		return true;
	case 34:
		PO_TICKS(1);
		pv_input(panel - 132, 440, true);
		pv_input(panel - 132, 440, false);
		return true;
	case 35: // to the end, and out by itself
		PO_WAIT(pv_list() && pv_says("Просмотрено"));
		PO_TICKS(4);
		assert(!pv_says("осталось"));
		capture("own-video-seen");
		pg_click("Сериал");
		return true;
	case 36:
		PO_WAIT(pg_shown("Серия 10"));
		pg_click("Серия 2");
		return true;
	case 37:
		PO_WAIT(PV_FILM && pluginscreen_sounds());
		PO_TICKS(3);
		pv_tap(panel - 46, 40);
		return true;
	case 38: // two sounds, and words in the film itself
		PO_TICKS(3);
		capture("own-video-tracks");
		po_line_lying(0, 5, false);
		return true;
	case 39:
		PO_TICKS(3);
		po_line_lying(1, 5, false);
		return true;
	case 40:
		PO_TICKS(3);
		capture("own-video-tracks-other");
		input(240, 40, true);
		input(240, 40, false);
		return true;
	case 41:
		PO_WAIT(pluginscreen_sounds());
		PO_TICKS(8);
		capture("own-video-own-words");
		po_signal("video_play", "KILL"); // the player lives on
		return true;
	case 42:
		PO_WAIT(!screenpage_is_open() && !pluginscreen_running() && pg_shown("Серия 10"));
		capture("own-video-died");
		back_btn_cb(NULL);
		return true;
	case 43: // three files of one name are one line
		PO_WAIT(pv_list());
		PO_TICKS(3);
		assert(pg_shown("Сериалы") && pg_shown("Фильмы") && pg_shown("Космос") && pg_shown("Серий: 3") && !pv_says("Космос - "));
		capture("own-video-series");
		pg_click("Космос");
		return true;
	case 44:
		PO_WAIT(pg_shown("Серия 3") && !pv_says("Готовлю"));
		PO_TICKS(3);
		assert(pg_shown("Серия 2 · Встреча") && !pg_shown("Все серии"));
		capture("own-video-series-in");
		pg_click("Серия 1");
		return true;
	case 45:
		PO_WAIT(PV_FILM && pluginscreen_sounds());
		return true;
	case 46: // to its end: the next one is offered, and nothing begins by itself
		PO_WAIT(PV_FILM && !pluginscreen_sounds() && !pluginscreen_awake());
		PO_TICKS(8);
		assert(PV_FILM && !pluginscreen_sounds());
		capture("own-video-next");
		po_line_lying(0, 2, true);
		return true;
	case 47:
		PO_WAIT(pluginscreen_sounds());
		PO_TICKS(3);
		assert(PV_FILM && pluginscreen_awake());
		capture("own-video-next-plays");
		return true;
	case 48:
		PO_WAIT(PV_FILM && !pluginscreen_sounds() && !pluginscreen_awake());
		PO_TICKS(3);
		po_line_lying(1, 2, true); // to the list
		return true;
	case 49:
		PO_WAIT(!screenpage_is_open() && !pluginscreen_running() && pg_shown("Все серии"));
		PO_TICKS(3);
		assert(pg_shown("Продолжить просмотр"));
		capture("own-video-series-on");
		back_btn_cb(NULL);
		return true;
	case 50:
		PO_WAIT(pv_list() && pg_shown("Просмотрено 2 из 3"));
		PO_TICKS(3);
		assert(pv_says("Дальше: Серия 3"));
		pg_top();
		capture("own-video-series-begun");
		lv_obj_send_event(lv_obj_get_parent(find_image(lv_screen_active(), &icon_music_settings)), LV_EVENT_CLICKED, NULL);
		return true;
	case 51:
		PO_WAIT(pg_shown("Собирать сериалы по названию"));
		capture("own-video-settings-series");
		pg_click("Собирать сериалы по названию");
		return true;
	case 52:
		PO_TICKS(8);
		back_btn_cb(NULL);
		return true;
	case 53: // each by itself again; the folder is a series still
		PO_WAIT(pv_list() && pg_shown("Космос - 03"));
		PO_TICKS(3);
		assert(!pg_shown("Космос") && pg_shown("Сериалы"));
		capture("own-video-not-gathered");
		return true;
	default:
		return false;
	}
}

#define TG_FOLDER "New music/Северный мост - Ночной экспресс"

static void tg_menu(const char *text) { // the player's, with this in it
	trackmenu_open(NULL);
	lv_obj_update_layout(lv_layer_top());
	if (!dt_label(lv_layer_top(), text))
		printf("plugins: no \"%s\" in the menu\n", text);
	assert(dt_label(lv_layer_top(), text));
}

static lv_obj_t *tg_find(lv_obj_t *root, const char *text, int *skip) { // what a text is pressed by
	if (lv_obj_is_hidden(root))
		return NULL;
	if (lv_obj_check_type(root, &lv_label_class) && !strcmp(lv_label_get_text(root), text) && (*skip)-- == 0) {
		lv_obj_t *at = root;
		while (at && !lv_obj_is_clickable(at))
			at = lv_obj_get_parent(at);
		return at;
	}
	for (uint32_t i = 0; i < lv_obj_get_child_count(root); i++) {
		lv_obj_t *found = tg_find(lv_obj_get_child(root, (int)i), text, skip);
		if (found)
			return found;
	}
	return NULL;
}

static void tg_press(const char *text, int skip) {
	lv_obj_t *at = tg_find(lv_screen_active(), text, &skip);
	if (!at || at == lv_screen_active())
		printf("plugins: nothing to press with \"%s\"\n", text);
	assert(at && at != lv_screen_active());
	lv_obj_send_event(at, LV_EVENT_CLICKED, NULL);
}

static lv_obj_t *tg_begins(lv_obj_t *root, const char *text) { // the label that begins so
	if (!lv_obj_is_hidden(root) && lv_obj_check_type(root, &lv_label_class) && !strncmp(lv_label_get_text(root), text, strlen(text)))
		return root;
	for (uint32_t i = 0; !lv_obj_is_hidden(root) && i < lv_obj_get_child_count(root); i++) {
		lv_obj_t *found = tg_begins(lv_obj_get_child(root, (int)i), text);
		if (found)
			return found;
	}
	return NULL;
}
static bool tg_shown(const char *text) { return tg_begins(lv_screen_active(), text) != NULL; }
static void tg_press_it(const char *text) { // in place: what it begins with is enough
	lv_obj_t *at = tg_begins(lv_screen_active(), text);
	assert(at);
	char all[200];
	snprintf(all, sizeof(all), "%s", lv_label_get_text(at));
	tg_press(all, 0);
}

static void tg_first(void) { // back to the plugin's first page
	for (int i = 0; i < 6 && !pg_shown("Папки и треки"); i++)
		back_btn_cb(NULL);
}

static bool po_tags(int step) {
	static uint32_t cover;
	static bool tg_caught;
	char path[900];
	device_state_t state;
	device_state_get(&state);
	snprintf(path, sizeof(path), "%s/" TG_FOLDER "/02 Ночной экспресс.flac", getenv("SONIX_SD_ROOT"));
	switch (step) {
	case 0:
		player_play_file(path);
		player_sheet_open(false);
		return true;
	case 1:
		PO_WAIT(player_cover_missing());
		PO_TICKS(4);
		capture("own-tags-player-before");
		tg_menu(tr("np_find_cover"));
		return true;
	case 2:
		PO_TICKS(3);
		capture("own-tags-menu-without");
		dt_press(tr("np_find_cover"));
		return true;
	case 3: // what finds one is offered
		PO_WAIT(pg_shown(tr("plugins_install")));
		capture("own-tags-about");
		pg_click(tr("plugins_install"));
		return true;
	case 4:
		PO_WAIT(pluginstore_state() == PLUGINSTORE_IDLE && plugins_known("tags"));
		sx_toast_dismiss();
		if (!po_tile_fits("tags", "Теги", "и обложки"))
			return false;
		player_sheet_open(false);
		return true;
	case 5:
		PO_TICKS(3);
		tg_menu("Изменить теги");
		return true;
	case 6:
		PO_TICKS(3);
		capture("own-tags-menu");
		cover = player_cover_generation();
		dt_press("Найти обложку");
		return true;
	case 7:
		PO_WAIT(tg_shown("Ночной экспресс (")); // cut short when the text is large
		PO_TICKS(6); // and their pictures
		capture("own-tags-found");
		tg_press("Ночной экспресс", 1);
		return true;
	case 8:
		PO_WAIT(pg_shown("Всему альбому"));
		PO_TICKS(4);
		capture("own-tags-cover");
		tg_press("Всему альбому", 0);
		return true;
	case 9: // the player again, with the cover
		PO_WAIT(player_sheet_is_open() && !player_cover_missing() && player_cover_image() && player_cover_generation() != cover);
		assert(po_file(TG_FOLDER "/cover.jpg") && !strcmp(state.current_file, path));
		capture("own-tags-set");
		return true;
	case 10:
		PO_TICKS(8);
		capture("own-tags-player-after");
		tg_menu("Изменить теги");
		dt_press("Изменить теги");
		return true;
	case 11:
		PO_WAIT(pg_shown("02 Ночной экспресс.flac"));
		PO_TICKS(3);
		capture("own-tags-file");
		tg_press("Жанр", 0);
		return true;
	case 12:
		PO_WAIT(find_field(lv_screen_active()) && keyboard_shown_on(lv_screen_active()));
		lv_textarea_set_text(find_field(lv_screen_active()), "Рок");
		PO_TICKS(3);
		capture("own-tags-edit");
		lv_obj_send_event(lv_obj_get_parent(find_visible_image(lv_screen_active(), &icon_check)), LV_EVENT_CLICKED, NULL);
		return true;
	case 13:
		PO_WAIT(pg_shown("Сохранить") && pg_shown("Рок"));
		PO_TICKS(2);
		capture("own-tags-changed");
		tg_press("Сохранить", 0);
		return true;
	case 14: // written, and the loaded track knows
		PO_WAIT(!pg_shown("Сохранить") && !strcmp(state.metadata.genre, "Рок"));
		assert(!strcmp(state.metadata.title, "Ночной экспресс") && !strcmp(state.current_file, path));
		PO_TICKS(3);
		capture("own-tags-saved");
		assert(player_sheet_is_open()); // where the page was asked for
		player_sheet_close(false);
		switch_screen_return_to(main_menu_screen);
		return true;
	case 15:
		PO_WAIT(!player_sheet_is_open());
		PO_TICKS(3);
		plugintile_open(plugins_slot("tags"));
		return true;
	case 16:
		PO_WAIT(pg_shown("Альбомы без обложек"));
		PO_TICKS(3);
		capture("own-tags-first");
		tg_press("Альбомы без обложек", 0);
		return true;
	case 17: // all of the card, and what can be found by itself
		PO_WAIT(pg_shown("Найти все сразу") && pg_shown("Lanterns"));
		assert(!pg_shown("Ночной экспресс"));
		PO_TICKS(3);
		capture("own-tags-bare");
		assert(!po_file("New music/Old Wave/Lanterns (1994)/cover.jpg"));
		tg_press("Найти все сразу", 0);
		return true;
	case 18:
		PO_WAIT(pg_shown("Сами не нашлись"));
		assert(po_file("New music/Old Wave/Lanterns (1994)/cover.jpg") && !pg_shown("Lanterns") && !pg_shown("Найти все сразу"));
		PO_TICKS(3);
		capture("own-tags-all-found");
		back_btn_cb(NULL);
		return true;
	case 19:
		PO_WAIT(pg_shown("Папки и треки"));
		tg_press("Папки и треки", 0);
		return true;
	case 20:
		PO_WAIT(pg_shown("New music"));
		tg_press("New music", 0);
		return true;
	case 21:
		PO_WAIT(pg_shown("Разное"));
		tg_press("Разное", 0);
		return true;
	case 22: // the letters that were taken for others are right again
		PO_WAIT(pg_shown("Для всех треков папки"));
		PO_TICKS(3);
		capture("own-tags-folder");
		po_scroll(640);
		return true;
	case 23:
		PO_TICKS(3);
		capture("own-tags-folder-2");
		tg_press("Исправить буквы", 0);
		return true;
	case 24:
		PO_WAIT(!pg_shown("Исправить буквы") && pg_shown("Паруса"));
		PO_TICKS(3);
		po_scroll(2000);
		capture("own-tags-letters");
		tg_press("Тихая река - Берег", 0);
		return true;
	case 25:
		PO_WAIT(pg_shown("Тихая река - Берег.mp3"));
		tg_press("Из интернета", 0);
		return true;
	case 26:
		PO_WAIT(pg_shown("Который из них?"));
		PO_TICKS(3);
		capture("own-tags-song");
		tg_press("Берег", 0);
		return true;
	case 27:
		PO_WAIT(pg_shown("Сохранить") && pg_shown("2004"));
		PO_TICKS(3);
		capture("own-tags-song-taken");
		tg_press("Сохранить", 0);
		return true;
	case 28: { // and the library knows it by what it is
		snprintf(path, sizeof(path), "%s/New music/Разное/Тихая река - Берег.mp3", getenv("SONIX_SD_ROOT"));
		char album[600] = "";
		PO_WAIT(!pg_shown("Сохранить") && library_track_album(path, album, sizeof(album)) && !strcmp(album, "Берег"));
		snprintf(path, sizeof(path), "%s/" TG_FOLDER "/02 Ночной экспресс.flac", getenv("SONIX_SD_ROOT"));
		player_play_file(path); // from its beginning: it must not end on the way
		player_sheet_open(false);
		return true;
	}
	case 29: // the words of the track that is playing
		PO_TICKS(3);
		assert(!po_file(TG_FOLDER "/02 Ночной экспресс.lrc"));
		tg_menu("Найти текст");
		return true;
	case 30:
		PO_TICKS(3);
		capture("own-tags-words-menu");
		dt_press("Найти текст");
		return true;
	case 31:
		PO_WAIT(pg_shown("С подсветкой строк"));
		PO_TICKS(3);
		assert(pg_shown("Только слова") && pg_shown("Для записи другой длины") && pg_shown("0:58"));
		capture("own-tags-words");
		tg_press("0:58", 0);
		return true;
	case 32: // of a concert: its times are of no use here
		PO_WAIT(pg_shown("Сохранить только слова"));
		PO_TICKS(3);
		capture("own-tags-words-other");
		back_btn_cb(NULL);
		return true;
	case 33:
		PO_WAIT(pg_shown("С подсветкой строк"));
		tg_press("Ночной экспресс", 1);
		return true;
	case 34:
		PO_WAIT(pg_shown("Сохранить"));
		PO_TICKS(3);
		capture("own-tags-words-one");
		tg_press("Сохранить", 0);
		return true;
	case 35: // saved beside it, and the player has read it
		PO_WAIT(player_sheet_is_open() && lv_screen_active() != NULL && po_file(TG_FOLDER "/02 Ночной экспресс.lrc"));
		PO_TICKS(6);
		capture("own-tags-words-saved");
		player_lyrics_toggle();
		return true;
	case 36:
		PO_WAIT(player_lyrics_shown());
		PO_TICKS(8);
		capture("own-tags-words-player");
		player_lyrics_toggle();
		player_sheet_close(false);
		switch_screen_return_to(main_menu_screen);
		return true;
	case 37:
		PO_WAIT(!player_sheet_is_open());
		PO_TICKS(3);
		player_play_file(path); // half a minute long: it is to last until the end of this
		plugintile_open(plugins_slot("tags"));
		return true;
	case 38:
		PO_WAIT(pg_shown("Треки без текстов"));
		PO_TICKS(3);
		capture("own-tags-words-first");
		tg_press("Папки и треки", 0);
		return true;
	case 39:
		PO_WAIT(pg_shown("New music"));
		tg_press("New music", 0);
		return true;
	case 40:
		PO_WAIT(pg_shown("Найти тексты"));
		tg_press("Найти тексты", 0);
		return true;
	case 41: // a folder and those in it
		PO_WAIT(tg_shown("Найти все сразу (") && pg_shown("Проводница"));
		assert(!pg_shown("Ночной экспресс"));
		PO_TICKS(3);
		capture("own-tags-words-folder");
		tg_press_it("Найти все сразу (");
		return true;
	case 42:
		if (tg_shown("Найдено текстов: 2") && !tg_caught) {
			tg_caught = true;
			capture("own-tags-words-search");
		}
		PO_WAIT(tg_shown("Искать ненайденные ещё раз ("));
		// Of a concert without its times, one that has nothing to sing, and two nobody knows.
		assert(po_file(TG_FOLDER "/01 Последний трамвай.lrc") && po_file(TG_FOLDER "/04 Проводница.lrc") && po_file("New music/Разное/Тихая река - Берег.lrc"));
		assert(!po_file(TG_FOLDER "/03 Станция Дальняя.lrc") && !pg_shown("Станция Дальняя") && pg_shown("Огни большого депо") && !tg_shown("Найти все сразу ("));
		PO_TICKS(3);
		capture("own-tags-words-found");
		tg_press("Огни большого депо", 0);
		return true;
	case 43:
		PO_WAIT(pg_shown("Ничего не нашлось"));
		PO_TICKS(3);
		capture("own-tags-words-nothing");
		back_btn_cb(NULL);
		return true;
	case 44:
		PO_WAIT(tg_shown("Искать ненайденные ещё раз ("));
		tg_first();
		return true;
	case 45:
		PO_WAIT(pg_shown("Папки и треки"));
		tg_press("Треки без текстов", 0);
		return true;
	case 46: // all of the card
		PO_WAIT(pg_shown("Просмотреть карту заново") || tg_shown("Найти все сразу ("));
		PO_TICKS(3);
		capture("own-tags-words-card");
		tg_first();
		return true;
	case 47: // what a track has is looked at, and thrown away
		PO_WAIT(pg_shown("Сейчас играет"));
		tg_press("Найти текст", 0);
		return true;
	case 48:
		PO_WAIT(pg_shown("Текст уже есть"));
		PO_TICKS(3);
		capture("own-tags-words-have");
		tg_press("Текст уже есть", 0);
		return true;
	case 49:
		PO_WAIT(pg_shown("Удалить"));
		PO_TICKS(3);
		capture("own-tags-words-own");
		tg_press("Удалить", 0);
		return true;
	case 50:
		PO_WAIT(pg_shown("Да, удалить файл"));
		PO_TICKS(3);
		capture("own-tags-words-delete");
		assert(po_file(TG_FOLDER "/02 Ночной экспресс.lrc"));
		tg_press("Да, удалить файл", 0);
		return true;
	case 51:
		PO_WAIT(pg_shown("С подсветкой строк") && !pg_shown("Текст уже есть"));
		assert(!po_file(TG_FOLDER "/02 Ночной экспресс.lrc"));
		return true;
	default:
		return false;
	}
}

static int po_again = -1; // a step is to come once more
static bool po_back_to(int step) { return po_again = step, true; }

// The check of headphones: each of the six, by the arrows, the buttons and the slider.
#define PH_BOTTOM (panel - 68)
#define PH_CONTROL (panel - 164)
static bool po_phones(int step) {
	static uint32_t was;
	static int of, language = -1;
	static const char *const LANGUAGES[] = {"Russian", "Deutsch", "English", "Español", "Français", "Italiano", "Nederlands", "Polski", "Português BR", "Čeština", "Chinese", "Japanese"};
	char name[40];
	const int panel = lv_display_get_vertical_resolution(NULL);
	switch (step) {
	case 0:
		po_scroll_to("Наушники");
		pg_click("Наушники");
		return true;
	case 1:
		capture("own-phones-about");
		pg_click(tr("plugins_install"));
		return true;
	case 2:
		PO_WAIT(pluginstore_state() == PLUGINSTORE_IDLE);
		assert(plugins_known("phones"));
		sx_toast_dismiss();
		audio_play(getenv("SONIX_UI_TEST_TRACK"));
		switch_screen_return_to(main_menu_screen);
		return true;
	case 3:
		PO_TICKS(3);
		plugintile_open(plugins_slot("phones"));
		return true;
	case 4: // silent until it is asked for a sound
		PO_WAIT(screenpage_is_open() && pluginscreen_running());
		PO_TICKS(4);
		assert(audio_get_status() == AUDIO_STATUS_PLAYING && !pluginscreen_sounds() && !pluginscreen_awake());
		of = 0;
		return true;
	case 5:
		PO_TICKS(3);
		snprintf(name, sizeof(name), "own-phones-%d", of + 1);
		capture(name);
		was = po_picture();
		po_tap(240, PH_BOTTOM);
		return true;
	case 6:
		PO_WAIT(pluginscreen_sounds() && pluginscreen_awake());
		assert(audio_get_status() == AUDIO_STATUS_PAUSED);
		PO_TICKS(8);
		assert(po_picture() != was);
		snprintf(name, sizeof(name), "own-phones-%d-on", of + 1);
		capture(name);
		if (of == 0 || of == 1)
			po_tap(of ? 350 : 240, PH_CONTROL); // the right one; against each other
		else if (of < 5) {
			input(300, PH_CONTROL, true);
			input(340, PH_CONTROL, true);
		}
		return true;
	case 7:
		PO_TICKS(6);
		snprintf(name, sizeof(name), "own-phones-%d-chosen", of + 1);
		capture(name);
		assert(pluginscreen_sounds());
		if (of > 1 && of < 5)
			input(340, PH_CONTROL, false);
		return true;
	case 8: // the next one is silent again
		PO_TICKS(3);
		po_tap(360, PH_BOTTOM);
		return true;
	case 9:
		PO_WAIT(!pluginscreen_awake());
		PO_TICKS(2);
		if (++of < 6)
			return po_back_to(5);
		gui_notify_key(GUI_KEY_NEXT); // and round: the first is there
		gui_notify_key(GUI_KEY_PLAY_PAUSE);
		return true;
	case 10:
		PO_WAIT(pluginscreen_sounds());
		audio_resume(); // whoever plays something else has the sound
		return true;
	case 11:
		PO_WAIT(!pluginscreen_sounds() && !pluginscreen_awake());
		PO_TICKS(6);
		assert(audio_get_status() == AUDIO_STATUS_PLAYING);
		capture("own-phones-gave-way");
		po_tap(46, 46);
		return true;
	case 12:
		PO_WAIT(!pluginscreen_running() && lv_screen_active() == main_menu_screen);
		assert(!pluginscreen_sounds() && po_file(".local/plugin-data/phones/settings") && !pg_toast(tr("plugins_screen_failed")));
		if (!getenv("SONIX_UI_TEST_WORDS"))
			return po_back_to(17);
		return true;
	case 13: // in every language, with the largest letters
		if (++language == (int)(sizeof(LANGUAGES) / sizeof(LANGUAGES[0])))
			return po_back_to(17);
		fonts_set_text_size(FONTS_TEXT_COUNT - 1);
		fonts_set_language(LANGUAGES[language]);
		lang_set(LANGUAGES[language]);
		fonts_refit();
		plugintile_open(plugins_slot("phones"));
		of = 0;
		return true;
	case 14:
		PO_WAIT(screenpage_is_open() && pluginscreen_running());
		PO_TICKS(of ? 3 : 8);
		snprintf(name, sizeof(name), "own-phones-words-%02d-%d", language, of);
		capture(name);
		po_tap(360, PH_BOTTOM);
		if (++of < 6)
			return po_back_to(14);
		return true;
	case 15:
		PO_TICKS(3);
		po_tap(46, 46);
		return true;
	case 16:
		PO_WAIT(!pluginscreen_running() && lv_screen_active() == main_menu_screen);
		return po_back_to(13);
	case 17:
		return true;
	default:
		return false;
	}
}

static void plugins_own_states(lv_timer_t *timer) {
	static const struct {
		const char *id;
		bool (*run)(int step);
		int steps;
	} PLUGIN[] = {{"gameboy", po_gameboy, 41}, {"nes", po_nes, 25}, {"megadrive", po_megadrive, 25}, {"snes", po_snes, 25}, {"gamepad", po_gamepad, 27}, {"listening", po_listening, 33}, {"tags", po_tags, 52}, {"metronome", po_metronome, 25}, {"phones", po_phones, 18}, {"video", po_video, 54}};
	static int start, step;
	static size_t at;
	const char *only = getenv("SONIX_UI_TEST_PLUGINS_OWN");
	if (start == 0) {
		hc_setup(timer);
		start++;
		return;
	}
	if (start < 6 || library_scan_running()) {
		start++;
		return;
	}
	if (strcmp(only, "1") && !at && !step) {
		while (at < sizeof(PLUGIN) / sizeof(PLUGIN[0]) && strcmp(only, PLUGIN[at].id))
			at++;
		assert(at < sizeof(PLUGIN) / sizeof(PLUGIN[0])); // there is one of that name
	}
	if (at >= sizeof(PLUGIN) / sizeof(PLUGIN[0])) {
		printf("UI_TEST_PASS the project's own plugins\n");
		fflush(stdout);
		exit(0);
	}
	if (!step) {
		storepage_open();
		if (pluginstore_state() != PLUGINSTORE_IDLE || !pluginstore_count())
			return;
		capture("own-store");
	}
	if (PLUGIN[at].run(step))
		step = po_again >= 0 ? po_again : step + 1;
	po_again = -1;
	if (step == PLUGIN[at].steps) {
		at = strcmp(only, "1") ? sizeof(PLUGIN) / sizeof(PLUGIN[0]) : at + 1;
		step = 0;
	}
}
