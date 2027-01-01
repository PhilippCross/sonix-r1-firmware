// The game: a frame of the machine, its picture, its sound. How fast it goes is the
// sound card's to say: every frame makes some seven hundred samples, and the next one is
// not begun before the player has taken them.

#include "settings.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define SOUND_MS 46		// between a finger and what is heard; less would crackle
#define SOUND_AHEAD 256 // frames of it that may wait when the next picture is begun
#define BEHIND 1000		// of all that is on its way to be heard, some 2300 when all is well
#define LEFT_OUT 4		// pictures one after another
#define SAVE_EVERY 3600 // pictures: the cartridge's own memory, in case the power goes

#define PAD_NEAR 24	 // round the cross, still taken for it
#define PAD_STILL 9	 // the part of its half that is no way at all: one over this, twice
#define PILL_GAP 40
#define CORNER_W 110 // without Select and Start: the picture's lower corners
#define CORNER_H 60
#define MENU_W 240 // the middle of the picture, where no hand rests
#define MENU_H 200
#define MENU_KEY -1
#define THROUGH 130 // of 255: how much of a button there is over the picture

typeof(console_now) console_now = {.width = 480, .height = 432, .color = SONIX_RGB(150, 32, 74)};

static const sonix_look_t *look;
static const console_t *machine;
static const console_setting_t *setting;
static int settings;
static bool redraw; // all of the picture, the buttons as well
static bool bare;	// it is played with a gamepad: nothing to be pressed is shown

// Where things are. Standing, the cross and the buttons are where a hand holding the
// player finds them, below the picture, and what a taller panel has below them is for
// Select and Start. Lying, they are at both sides of it, and over it where there is no
// room for them beside.
typedef struct {
	int key;
	const char *label; // as it is printed on the machine; NULL: not to be seen
	sonix_area_t at;
	int near; // how far beside it a finger still is on it
	uint16_t color;
	sonix_words_t words;
} button_t;

static struct {
	int width, height;
	sonix_area_t picture;
	int pad_x, pad_y, pad; // the middle of the cross, its size
	button_t button[12];
	int buttons;
	bool over; // something is on the picture
} at;

static const uint16_t BODY = SONIX_RGB(58, 58, 62), DARK = SONIX_RGB(74, 74, 82);

static void button(int key, const char *label, int x, int y, int w, int h, int near, uint16_t color) {
	button_t *one = &at.button[at.buttons++];
	if (!one->label || !label || strcmp(one->label, label)) {
		sonix_words_free(&one->words);
		if (label && label[0])
			sonix_words(&one->words, label, w == h ? w * 36 / 110 : 18, 140, 1, w == h ? SONIX_BOLD : 0);
	}
	one->key = key;
	one->label = label;
	one->at = (sonix_area_t){x, y, w, h};
	one->near = near;
	one->color = color;
}
static void ball(int key, const char *label, int x, int y, int size, int near, uint16_t color) { button(key, label, x - size / 2, y - size / 2, size, size, near, color); }
static void pill(int key, const char *label, int x, int y, int w) { button(key, label, x, y, w, 44, 6, BODY); }

static bool meet(sonix_area_t a, sonix_area_t b) { return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h; }

// Four round ones: X above, Y to the left, A to the right, B below, in the colours they had.
static void four(int x, int y, int away, int size) {
	ball(KEY_X, "X", x, y - away, size, 8, SONIX_RGB(48, 84, 176));
	ball(KEY_Y, "Y", x - away, y, size, 8, SONIX_RGB(30, 128, 72));
	ball(KEY_A, "A", x + away, y, size, 8, SONIX_RGB(180, 40, 48));
	ball(KEY_B, "B", x, y + away, size, 8, SONIX_RGB(176, 136, 24));
}

static void six(int x, int y, int size, int across, int up, int second) { // C's middle
	static const char *const LABEL[] = {"A", "B", "C", "X", "Y", "Z"};
	static const int KEY[] = {KEY_A, KEY_B, KEY_C, KEY_X, KEY_Y, KEY_Z};
	for (int i = 0; i < 6; i++)
		ball(KEY[i], LABEL[i], x - (2 - i % 3) * across, y + (2 - i % 3) * up - (i > 2 ? second : 0), size, 6, i > 2 ? DARK : console_now.color);
}

static void lay_standing(void) {
	const int under = console_now.height, room = at.height - under;
	const uint16_t color = console_now.color;
	int menu_x = 270, menu_y = under + (at.height < 800 ? 12 : 24);
	int y = at.height - 24 - 52, w = 150, x = (at.width - 2 * w - PILL_GAP) / 2;
	bool pills = true;
	switch (console_now.pad) {
	case PAD_TWO: {
		int below = under - 432;
		if (at.height < 800 && below > 8) // there is not more
			below = 8;
		at.pad = 220;
		at.pad_x = 20 + at.pad / 2;
		at.pad_y = 466 + below + at.pad / 2;
		button(KEY_A, "A", 352, 450 + below, 110, 110, 25, color);
		button(KEY_B, "B", 300, 592 + below, 110, 110, 25, color);
		if (below > 0 && at.height >= 800)
			y += 8;
		pills = y >= 592 + below + 110 + 8;
		if (!pills && (console_now.gun || under > 432)) { // smaller, and nothing at the corners of the picture
			pills = true;
			y = at.height - 6 - 52;
			at.pad = 170;
			at.pad_x = 20 + at.pad / 2;
			at.pad_y = under + 20 + at.pad / 2;
			at.buttons = 0;
			button(KEY_A, "A", 370, under + 14, 90, 90, 20, color);
			button(KEY_B, "B", 300, under + 114, 90, 90, 20, color);
			menu_x = 230;
		}
		break;
	}
	case PAD_FOUR: {
		y = at.height - 12 - 44;
		pills = room > 340;
		int from = under + 62, middle = (from + (pills ? y - 4 : at.height - 4)) / 2;
		at.pad = 196;
		at.pad_x = 14 + at.pad / 2;
		at.pad_y = middle;
		four(360, middle, pills ? 72 : 66, pills ? 78 : 72);
		button(KEY_L, "L", 10, under + 8, 150, 46, 6, BODY);
		button(KEY_R, "R", 320, under + 8, 150, 46, 6, BODY);
		menu_x = 217;
		menu_y = under + 8;
		break;
	}
	default: {
		y = at.height - (at.height < 800 ? 12 : 24) - 52;
		int middle = under + (y - under) / 2 + 16;
		at.pad = 212;
		at.pad_x = 18 + at.pad / 2;
		at.pad_y = middle;
		if (console_now.pad == PAD_SIX)
			six(438, middle + 32, 72, 74, 16, 90);
		else {
			ball(KEY_A, "A", 292, middle + 64, 90, 10, color);
			ball(KEY_B, "B", 360, middle, 90, 10, color);
			ball(KEY_C, "C", 428, middle - 64, 90, 10, color);
		}
		menu_x = 217;
		menu_y = under + 12;
	}
	}
	if (pills && console_now.pad == PAD_THREE)
		button(KEY_START, "START", (at.width - w) / 2, y, w, 52, 6, BODY);
	else if (pills) {
		button(KEY_SELECT, console_now.pad == PAD_SIX ? "MODE" : "SELECT", x, y, w, console_now.pad == PAD_FOUR ? 44 : 52, 6, BODY);
		button(KEY_START, "START", x + w + PILL_GAP, y, w, console_now.pad == PAD_FOUR ? 44 : 52, 6, BODY);
	} else {
		button(KEY_SELECT, NULL, 0, under - CORNER_H, CORNER_W, CORNER_H, 0, 0);
		button(KEY_START, NULL, at.width - CORNER_W, under - CORNER_H, CORNER_W, CORNER_H, 0, 0);
	}
	button(MENU_KEY, "", menu_x, menu_y, 46, 46, 8, BODY);
}

static void lay_lying(void) {
	const int side = at.picture.x, right = at.width - side, middle = at.height / 2;
	const uint16_t color = console_now.color;
	int w = side - 8 < 120 ? side - 8 : 120;
	switch (console_now.pad) {
	case PAD_TWO: {
		bool wide = side >= 130;
		int size = wide ? 88 : side - 12, x = at.width - size - 4;
		at.pad = side - 8;
		at.pad_x = side / 2;
		at.pad_y = middle + 20;
		button(KEY_A, "A", x, middle - size - 8, size, size, 25, color);
		button(KEY_B, "B", wide ? right + 4 : x, middle + 12, size, size, 25, color);
		pill(KEY_SELECT, "SELECT", (side - w) / 2, at.height - 56, w);
		pill(KEY_START, "START", right + (side - w) / 2, at.height - 56, w);
		button(MENU_KEY, "", (side - 46) / 2, 20, 46, 46, 8, BODY);
		return;
	}
	case PAD_FOUR:
		at.pad = 188;
		at.pad_x = at.pad / 2 + 4;
		at.pad_y = middle + 34;
		four(at.width - 106, middle + 34, 64, 76);
		button(KEY_L, "L", 6, 10, w, 58, 8, BODY);
		button(KEY_R, "R", right + side - w - 6, 10, w, 58, 8, BODY);
		button(MENU_KEY, "", (side - 46) / 2, 84, 46, 46, 8, BODY);
		pill(KEY_SELECT, "SELECT", 6, at.height - 52, w);
		pill(KEY_START, "START", at.width - w - 6, at.height - 52, w);
		return;
	default:
		at.pad = 192;
		at.pad_x = at.pad / 2 + 6;
		at.pad_y = middle + 70;
		if (console_now.pad == PAD_SIX) {
			six(at.width - 46, middle + 108, 76, 82, 26, 92);
			pill(KEY_SELECT, "MODE", at.width - 82, 66, 76);
		} else {
			ball(KEY_A, "A", at.width - 200, middle + 176, 94, 10, color);
			ball(KEY_B, "B", at.width - 128, middle + 104, 94, 10, color);
			ball(KEY_C, "C", at.width - 56, middle + 32, 94, 10, color);
		}
		pill(KEY_START, "START", at.width - 82, 14, 76);
		button(MENU_KEY, "", side >= 60 ? (side - 46) / 2 : 6, 14, 46, 46, 8, BODY);
	}
}

static void lay_out(void) {
	bool lying = console_now.side != 0;
	at.width = lying ? look->height : look->width;
	at.height = lying ? look->width : look->height;
	at.picture = (sonix_area_t){(at.width - console_now.width) / 2, lying || bare ? (at.height - console_now.height) / 2 : 0, console_now.width, console_now.height};
	at.buttons = 0;
	at.over = false;
	if (bare)
		return;
	lying ? lay_lying() : lay_standing();
	at.over = meet(at.picture, (sonix_area_t){at.pad_x - at.pad / 2, at.pad_y - at.pad / 2, at.pad, at.pad});
	for (int i = 0; i < at.buttons; i++)
		at.over = at.over || (at.button[i].label && meet(at.picture, at.button[i].at));
}

// ---------------------------------------------------------------------------
// the picture
// ---------------------------------------------------------------------------

// All that is to be pressed, as far as it is in `in`.
static void controls(const sonix_surface_t *all, sonix_area_t in, int opa) {
	const sonix_surface_t on = {all->at + in.x * all->step_x + in.y * all->step_y, in.w, in.h, all->step_x, all->step_y};
	const uint16_t pale = opa < 255 ? SONIX_RGB(200, 200, 205) : 0xffff;
	int half = at.pad / 2, arm = at.pad / 3, middle = at.pad / 6 + 1, x = at.pad_x - in.x, y = at.pad_y - in.y;
	if (bare || in.w <= 0 || in.h <= 0)
		return;
	if (opa < 255) { // the arms do not go over one another
		sonix_round(&on, x - arm / 2, y - half, arm, half - arm / 2, arm / 4, BODY, opa);
		sonix_round(&on, x - arm / 2, y + arm / 2, arm, half - arm / 2, arm / 4, BODY, opa);
	} else
		sonix_round(&on, x - arm / 2, y - half, arm, at.pad, arm / 4, BODY, opa);
	sonix_round(&on, x - half, y - arm / 2, at.pad, arm, arm / 4, BODY, opa);
	sonix_round(&on, x - middle / 2, y - middle / 2, middle, middle, middle / 2, SONIX_RGB(38, 38, 42), opa);
	for (int i = 0; i < at.buttons; i++) {
		const button_t *one = &at.button[i];
		const sonix_area_t b = {one->at.x - in.x, one->at.y - in.y, one->at.w, one->at.h};
		if (!one->label || !meet(one->at, in))
			continue;
		sonix_round(&on, b.x, b.y, b.w, b.h, b.h / 2, one->color, opa);
		sonix_words_draw(&on, &one->words, b.x + (b.w - one->words.width) / 2, b.y + (b.h - one->words.height) / 2, b.w == b.h ? pale : SONIX_RGB(190, 190, 195));
		for (int k = 0; k < 3 && one->key == MENU_KEY; k++)
			sonix_round(&on, b.x + 13, b.y + 14 + k * 8, b.w - 26, 3, 1, SONIX_RGB(190, 190, 195), 255);
	}
}

static void show(void) {
	static int width, height; // a machine may go over to another picture in the middle of a game
	redraw = redraw || width != console_now.width || height != console_now.height;
	width = console_now.width;
	height = console_now.height;
	if (redraw)
		lay_out();
	const sonix_area_t p = at.picture, game = sonix_turned_area(p, console_now.side);
	sonix_surface_t standing = sonix_begin(&game), on = sonix_turned(standing, console_now.side);
	const int opa = at.over ? THROUGH : 255;
	machine->draw(&on, p.x, p.y);
	if (at.over)
		controls(&on, p, opa);
	if (redraw) {
		const sonix_area_t round[] = {{0, 0, p.x, at.height}, {p.x + p.w, 0, at.width - p.x - p.w, at.height}, {p.x, 0, p.w, p.y}, {p.x, p.y + p.h, p.w, at.height - p.y - p.h}};
		for (int i = 0; i < 4; i++) {
			sonix_fill(&on, round[i].x, round[i].y, round[i].w, round[i].h, look->background);
			controls(&on, round[i], opa);
		}
	}
	sonix_show(redraw ? (sonix_area_t){0, 0, standing.width, standing.height} : game);
	redraw = false;
}

// ---------------------------------------------------------------------------
// the fingers
// ---------------------------------------------------------------------------

static bool within(const sonix_finger_t *finger, sonix_area_t in, int near) { return finger->x >= in.x - near && finger->x < in.x + in.w + near && finger->y >= in.y - near && finger->y < in.y + in.h + near; }

static bool on_button(const sonix_finger_t *finger, const button_t *one) {
	if (one->at.w != one->at.h)
		return within(finger, one->at, one->near);
	int dx = finger->x - one->at.x - one->at.w / 2, dy = finger->y - one->at.y - one->at.h / 2, near = one->at.w / 2 + one->near;
	return dx * dx + dy * dy < near * near;
}

// Which buttons are held. A finger that came down on the cross steers until it leaves
// the glass, wherever it slides.
static int held(const sonix_event_t *touch, bool *menu) {
	static int steering = -1;
	const sonix_area_t pad = {at.pad_x - at.pad / 2, at.pad_y - at.pad / 2, at.pad, at.pad};
	const sonix_area_t middle = {at.picture.x + (at.picture.w - MENU_W) / 2, at.picture.y + (at.picture.h - MENU_H) / 2, MENU_W, MENU_H};
	int keys = 0;
	bool still = false, aimed = false;
	for (int i = 0; i < touch->count; i++) {
		sonix_finger_t finger = touch->at[i];
		sonix_turned_finger(&finger, console_now.side);
		int pressed = 0;
		for (int k = 0; k < at.buttons && finger.id != steering; k++)
			if (on_button(&finger, &at.button[k])) {
				if (at.button[k].key == MENU_KEY)
					*menu = true;
				else if (!console_now.gun || at.button[k].label)
					pressed |= at.button[k].key;
			}
		if (*menu)
			continue;
		if (steering < 0 && !pressed && within(&finger, pad, PAD_NEAR) && !(console_now.gun && within(&finger, at.picture, 0)))
			steering = finger.id;
		if (finger.id == steering) {
			int dx = finger.x - at.pad_x, dy = finger.y - at.pad_y, ax = abs(dx), ay = abs(dy), dead = at.pad / PAD_STILL;
			still = true;
			if (dx * dx + dy * dy < dead * dead)
				continue;
			// Eight ways, each an eighth of the circle.
			if (ax * 1000 > ay * 414)
				keys |= dx > 0 ? KEY_RIGHT : KEY_LEFT;
			if (ay * 1000 > ax * 414)
				keys |= dy > 0 ? KEY_DOWN : KEY_UP;
			continue;
		}
		keys |= pressed;
		if (pressed || !within(&finger, at.picture, 0))
			continue;
		if (console_now.gun) {
			machine->aim(finger.x - at.picture.x, finger.y - at.picture.y, true);
			aimed = true;
		} else if (within(&finger, middle, 0))
			*menu = true;
	}
	if (!still)
		steering = -1;
	if (console_now.gun && !aimed)
		machine->aim(-1, -1, false);
	return keys;
}

// ---------------------------------------------------------------------------
// the gamepad
// ---------------------------------------------------------------------------

// The machine's buttons where the hand looks for them: A to the right of B, the three of
// the Mega Drive from left to right and its other three above, on the shoulders' side.
static int by_pad(int pad) {
	static const struct {
		int pad, key[4]; // by console_pad_t
	} ALL[] = {
		{SONIX_PAD_UP, {KEY_UP, KEY_UP, KEY_UP, KEY_UP}},
		{SONIX_PAD_DOWN, {KEY_DOWN, KEY_DOWN, KEY_DOWN, KEY_DOWN}},
		{SONIX_PAD_LEFT, {KEY_LEFT, KEY_LEFT, KEY_LEFT, KEY_LEFT}},
		{SONIX_PAD_RIGHT, {KEY_RIGHT, KEY_RIGHT, KEY_RIGHT, KEY_RIGHT}},
		{SONIX_PAD_SOUTH, {KEY_B, KEY_B, KEY_B, KEY_B}},
		{SONIX_PAD_EAST, {KEY_A, KEY_C, KEY_C, KEY_A}},
		{SONIX_PAD_WEST, {KEY_B, KEY_A, KEY_A, KEY_Y}},
		{SONIX_PAD_NORTH, {KEY_A, KEY_A, KEY_Y, KEY_X}},
		{SONIX_PAD_L, {0, 0, KEY_X, KEY_L}},
		{SONIX_PAD_R, {0, 0, KEY_Z, KEY_R}},
		{SONIX_PAD_L2, {0, 0, KEY_X, KEY_L}},
		{SONIX_PAD_R2, {0, 0, KEY_Z, KEY_R}},
		{SONIX_PAD_SELECT, {KEY_SELECT, 0, KEY_SELECT, KEY_SELECT}},
		{SONIX_PAD_START, {KEY_START, KEY_START, KEY_START, KEY_START}},
	};
	int keys = 0;
	for (size_t i = 0; i < sizeof(ALL) / sizeof(ALL[0]); i++)
		keys |= pad & ALL[i].pad ? ALL[i].key[console_now.pad] : 0;
	return keys;
}

static void bare_put(bool on) {
	on = on && !console_now.gun; // that one needs a finger
	redraw = redraw || bare != on;
	bare = on;
}

// ---------------------------------------------------------------------------
// the menu
// ---------------------------------------------------------------------------

static void settings_menu(void) {
	const console_setting_t *line[SONIX_MENU_LINES];
	sonix_menu_t menu = {.side = console_now.side, .title = CR(C_SETTINGS), .shown = true};
	for (int i = 0; i < settings && menu.count < SONIX_MENU_LINES; i++)
		if (setting[i].in_game) {
			menu.text[menu.count] = setting[i].title;
			line[menu.count++] = &setting[i];
		}
	for (int at;;) {
		for (int i = 0; i < menu.count; i++)
			menu.value[i] = line[i]->many ? line[i]->value((int)console_chosen(line[i])) : CR(console_chosen(line[i]) ? C_ON : C_OFF);
		if ((at = sonix_menu(&menu)) < 0)
			break;
		console_chosen_put(line[at], (console_chosen(line[at]) + 1) % (line[at]->many ? line[at]->many : 2));
	}
	machine->apply();
}

// False: it is over.
static bool game_menu(void) {
	sonix_menu_t menu = {.side = console_now.side, .count = 5, .text = {CR(C_CONTINUE), CR(C_SAVE), CR(C_LOAD), CR(C_SETTINGS), CR(C_QUIT)}};
	int unheard;
	static int16_t sound[2 * CONSOLE_SOUND];
	machine->keep();
	sonix_awake(false);
	redraw = true;
	switch (sonix_menu(&menu)) {
	case 1:
		sonix_say(CR(machine->save() ? C_SAVED : C_SAVE_FAILED));
		break;
	case 2: {
		bool well = machine->restore();
		if (well) // so that what is seen is the place that was loaded
			machine->frame(0, sound, &unheard);
		sonix_say(CR(well ? C_LOADED : C_NO_STATE));
		break;
	}
	case 3:
		settings_menu();
		break;
	case 4:
		return false;
	default:
		break;
	}
	return true;
}

// ---------------------------------------------------------------------------

// The last ones played, for the page: this one first.
static void remember(const char *game) {
	char path[800], all[8 * 420];
	snprintf(path, sizeof(path), "%s/recent", sonix_data());
	char *was = sonix_read(path, NULL);
	int length = snprintf(all, sizeof(all), "%.410s\n", game), kept = 1;
	for (char *line = was; line && *line && kept < 8;) {
		char *end = strchr(line, '\n');
		if (end)
			*end = '\0';
		if (strcmp(line, game) && strlen(line) < 410) {
			length += snprintf(all + length, sizeof(all) - (size_t)length, "%s\n", line);
			kept++;
		}
		line = end ? end + 1 : NULL;
	}
	free(was);
	sonix_write(path, all, (size_t)length);
}

const char *console_save_path(const char *game, const char *ending) {
	static char path[900];
	const char *name = strrchr(game, '/');
	name = name ? name + 1 : game;
	const char *dot = strrchr(name, '.');
	snprintf(path, sizeof(path), "%s/Games/Saves", sonix_card());
	mkdir(path, 0777);
	snprintf(path, sizeof(path), "%s/Games/Saves/%.*s%s", sonix_card(), dot ? (int)(dot - name) : (int)strlen(name), name, ending);
	return path;
}

static int not_started(void) {
	sonix_words_t words = {0};
	sonix_words(&words, CR(C_FAILED), 22, look->width - 80, 4, SONIX_CENTRE);
	sonix_surface_t on = sonix_begin(NULL);
	sonix_fill(&on, 0, 0, on.width, on.height, look->background);
	sonix_words_draw(&on, &words, (on.width - words.width) / 2, (on.height - words.height) / 2, look->text);
	sonix_show((sonix_area_t){0, 0, on.width, on.height});
	sonix_event_t event;
	for (bool down = false;;) {
		sonix_event_kind_t kind = sonix_next(&event, 1000);
		if (kind == SONIX_QUIT || kind == SONIX_KEY || (kind == SONIX_PAD && event.down) || (kind == SONIX_TOUCH && !event.count && down))
			return 0;
		down = down || (kind == SONIX_TOUCH && event.count);
	}
}

int console_run(const console_t *is, const char *game, const console_setting_t *list, int many) {
	static int16_t sound[2 * CONSOLE_SOUND];
	machine = is;
	setting = list;
	settings = many;
	look = sonix_open(CONSOLE_RATE, SOUND_MS);
	if (!look || !game)
		return 1;
	if (look->width != 480 || !game[0] || strstr(game, "..") || !is->load(game))
		return not_started();
	remember(game);
	redraw = true;

	bool seen = true, on = true, changed = false;
	bool showing = false; // the finger on the glass is the one that brought the buttons back
	int keys = 0, pad = 0, left_out = 0, count = 0;
	while (on) {
		sonix_event_t event;
		bool menu = false;
		while (on && sonix_next(&event, seen ? 0 : 1000) != SONIX_NOTHING) {
			switch (event.kind) {
			case SONIX_TOUCH:
				if (bare) {
					showing = event.count > 0;
					bare_put(!showing);
				}
				if (!showing)
					keys = held(&event, &menu);
				showing = showing && event.count;
				break;
			case SONIX_PAD:
				if (event.down)
					bare_put(true);
				// One that has gone out leaves the game waiting.
				menu = menu || event.down & SONIX_PAD_HOME || (bare && !event.count);
				if (!event.count)
					bare_put(false);
				pad = by_pad(event.key);
				break;
			case SONIX_KEY:
				menu = menu || event.key == SONIX_KEY_PLAY;
				break;
			case SONIX_HIDE:
				seen = false;
				sonix_awake(false);
				is->keep();
				break;
			case SONIX_SHOW: // whoever comes back is not ready to jump
				menu = !seen;
				seen = true;
				break;
			case SONIX_MUTE:
				menu = menu || !event.key; // played in silence when there is none to be had
				break;
			case SONIX_QUIT:
				on = false;
				break;
			default:
				break;
			}
			if (menu)
				break;
		}
		if (!on || !seen)
			continue;
		if (menu) {
			on = game_menu();
			keys = pad = 0;
			if (console_now.gun)
				is->aim(-1, -1, false);
			continue;
		}
		sonix_awake(true);

		int sounds = 0, now = keys | pad;
		if (console_now.rapid && count & 2) // fifteen times a second
			now &= ~(KEY_A | KEY_B | KEY_C | KEY_X | KEY_Y | KEY_Z);
		// The game goes first: when there is no time for both, a picture is left out.
		console_now.skip = !redraw && left_out < LEFT_OUT && count > 30 && sonix_sound_given() - sonix_sound_heard() < BEHIND;
		changed |= is->frame(now, sound, &sounds);
		if (redraw || (changed && !console_now.skip)) {
			show();
			changed = false;
		}
		left_out = console_now.skip ? left_out + 1 : 0;
		sonix_sound_wait(SOUND_AHEAD, 200);
		sonix_sound(sound, sounds);
		if (++count % SAVE_EVERY == 0)
			is->keep();
	}
	is->keep();
	return 0;
}
