// The check of headphones: six things to listen for, one at a time. In the middle the
// headphones themselves, with what sounds in them lit.

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "texts.h"
#include "tone.h"

#define FRAME_US 33000

#define PAD 24
#define BACK_R 28
#define ROUND_R 34
#define PLAY_R 44
#define PILL_H 60
#define PILL_GAP 12
#define KNOB_R 14
#define DOT_R 4
#define DIGITS 56

static const sonix_look_t *look;
static uint16_t c_button, c_pressed, c_track, c_band, c_cup;

static test_t test;
static int choice[TESTS];

static const struct {
	int count, name[3];
} CHOICES[TESTS] = {[TEST_SIDES] = {3, {T_LEFT, T_RIGHT, T_BOTH}}, [TEST_PHASE] = {2, {T_TOGETHER, T_AGAINST}}, [TEST_NOISE] = {2, {T_WHITE, T_PINK}}};

// ---------------------------------------------------------------------------
// where everything is, from the bottom up: the headphones have what is left
// ---------------------------------------------------------------------------

static struct {
	int bottom, control, text, name, dots; // the middles of the rows; the text by its top
	int slider_x, slider_w, back_x, next_x;
	int cx, cy, r, band; // the arc over the head
	int cup_w, cup_h, cup_y, cup_x[2];
} is;

static sonix_words_t w_title[TESTS], w_about[TESTS][2], w_pill[TESTS][3], w_name[TESTS][3], w_hz, w_side[2];
static sonix_letters_t digits;

// On one line and whole: in smaller letters if it has to be.
static void fitted(sonix_words_t *out, const char *text, int size, int width, int flags) {
	while (sonix_words(out, text, size, 800, 1, flags) && out->width > width && size > 16) {
		sonix_words_free(out);
		size -= 2;
	}
}

// What is right, and then what else there is to know: no more than four lines are
// drawn at once.
static int about(test_t of, int width) {
	const char *text = T(T_ABOUT_SIDES + of), *end = strstr(text, ". "), *stop = strstr(text, "\xE3\x80\x82");
	const size_t first = end ? (size_t)(end - text) + 1 : stop ? (size_t)(stop - text) + 3 : strlen(text);
	char part[400];
	snprintf(part, sizeof(part), "%.*s", (int)first, text);
	sonix_words(&w_about[of][0], part, 20, width, 4, SONIX_CENTRE);
	text += first + (text[first] == ' ');
	if (*text)
		sonix_words(&w_about[of][1], text, 20, width, 4, SONIX_CENTRE);
	return w_about[of][0].height + w_about[of][1].height;
}

static void layout(void) {
	const int w = look->width, h = look->height;
	c_button = sonix_mix(look->background, look->text, 26);
	c_pressed = sonix_mix(look->background, look->text, 64);
	c_track = sonix_mix(look->background, look->text, 48);
	c_band = sonix_mix(look->background, look->text, 110);
	c_cup = sonix_mix(look->background, look->text, 70);

	int tallest = 0;
	for (int i = 0; i < TESTS; i++) {
		fitted(&w_title[i], T(T_SIDES + i), 28, w - 2 * PAD - 2 * BACK_R - 20, SONIX_BOLD);
		const int tall = about((test_t)i, w - 2 * PAD);
		tallest = tall > tallest ? tall : tallest;
	}
	sonix_letters(&digits, "0123456789", DIGITS, SONIX_BOLD);
	sonix_words(&w_hz, T(T_HZ), 26, 80, 1, 0);
	sonix_words(&w_side[0], "L", 24, 40, 1, SONIX_BOLD); // as on every pair there is
	sonix_words(&w_side[1], "R", 24, 40, 1, SONIX_BOLD);

	is.bottom = h - PAD - PLAY_R;
	is.back_x = w / 2 - 120;
	is.next_x = w / 2 + 120;
	is.control = is.bottom - PLAY_R - 22 - PILL_H / 2;
	is.text = is.control - PILL_H / 2 - 16 - tallest;
	is.name = is.text - 12 - DIGITS / 2;
	is.dots = 2 * (PAD + BACK_R - 6) + 8;
	is.slider_x = PAD + KNOB_R;
	is.slider_w = w - 2 * is.slider_x;

	const int from = is.dots + 20, to = is.name - DIGITS / 2 - 12;
	int tall = to - from > 300 ? 300 : to - from;
	is.r = tall * 42 / 100;
	is.band = tall * 7 / 100;
	is.cx = w / 2;
	is.cy = from + (to - from - tall) / 2 + is.r + is.band / 2;
	is.cup_w = tall * 27 / 100 > 34 ? tall * 27 / 100 : 34; // its letter has to fit
	is.cup_h = tall * 46 / 100 > 44 ? tall * 46 / 100 : 44;
	is.cup_y = from + (to - from - tall) / 2 + tall - is.cup_h;
	is.cup_x[0] = is.cx - is.r - is.cup_w / 2;
	is.cup_x[1] = is.cx + is.r - is.cup_w / 2;
}

// ---------------------------------------------------------------------------
// the picture
// ---------------------------------------------------------------------------

enum { ON_NOTHING, ON_BACK, ON_PREVIOUS, ON_PLAY, ON_NEXT, ON_SLIDER, ON_CUP, ON_PILL = ON_CUP + 2 };
static int pressed;
static tone_heard_t heard; // what is drawn
static float hand = -1;	   // where the finger has the slider

static void disc(const sonix_surface_t *on, int x, int y, int r, uint16_t color) { sonix_round(on, x - r, y - r, 2 * r, 2 * r, r, color, 255); }

static void words_in(const sonix_surface_t *on, const sonix_words_t *words, int x, int y, uint16_t color) { sonix_words_draw(on, words, x - words->width / 2, y - words->height / 2, color); }

// An arrow head with its point to the left (-1) or to the right.
static void head_of(const sonix_surface_t *on, float x, float y, float a, float t, int side, uint16_t color) {
	const float s = (float)-side;
	const float arrow[][2] = {{x - s * t, y}, {x + s * (a - t), y - a}, {x + s * (a + t), y - a + 2 * t}, {x + s * 2 * t, y}, {x + s * (a + t), y + a - 2 * t}, {x + s * (a - t), y + a}};
	sonix_shape(on, arrow, 6, color);
}

static void draw_head(const sonix_surface_t *on) {
	const int x = PAD + BACK_R - 6, y = PAD + BACK_R - 6, gap = 20;
	disc(on, x, y, BACK_R, pressed == ON_BACK ? c_pressed : c_button);
	head_of(on, (float)x - 3, (float)y, 9, 2.1f, -1, look->text);
	sonix_words_draw(on, &w_title[test], x + BACK_R + 18, y - w_title[test].height / 2, look->text);
	for (int i = 0; i < TESTS; i++)
		disc(on, on->width / 2 + (2 * i - TESTS + 1) * gap / 2, is.dots, DOT_R, i == (int)test ? look->accent : c_track);
}

// The arc, and straight down from its ends to the cups.
static void draw_band(const sonix_surface_t *on) {
	const float half = (float)is.band / 2;
	for (int y = is.cy - is.r - is.band; y < is.cup_y; y++)
		for (int x = is.cx - is.r - is.band; x < is.cx + is.r + is.band; x++) {
			float dx = fabsf((float)x + 0.5f - (float)is.cx), dy = (float)is.cy - (float)y - 0.5f;
			float off = half - fabsf((dy > 0 ? sqrtf(dx * dx + dy * dy) : dx) - (float)is.r);
			if (off <= -0.5f || y < 0 || x < 0 || x >= on->width)
				continue;
			uint16_t *at = on->at + x * on->step_x + y * on->step_y;
			*at = off >= 0.5f ? c_band : sonix_mix(*at, c_band, (int)((off + 0.5f) * 255));
		}
}

static void draw_cups(const sonix_surface_t *on) {
	for (int side = 0; side < 2; side++) {
		const bool lit = side ? heard.right : heard.left;
		const int x = is.cup_x[side], middle = x + is.cup_w / 2, y = is.cup_y + is.cup_h / 2;
		const uint16_t ink = lit ? look->on_accent : look->text;
		sonix_fill(on, x, is.cup_y, is.cup_w, is.cup_h, look->background);
		sonix_round(on, x, is.cup_y, is.cup_w, is.cup_h, is.cup_w * 2 / 5, lit ? look->accent : pressed == ON_CUP + side ? c_pressed : c_cup, 255);
		if (test == TEST_PHASE) { // which way either of them goes at one moment
			sonix_round(on, middle - 11, y - 2, 22, 4, 2, ink, 255);
			if (!side || !choice[test])
				sonix_round(on, middle - 2, y - 11, 4, 22, 2, ink, 255);
		} else
			words_in(on, &w_side[side], middle, y, ink);
	}
}

// As exact as it is of use, so that the last figures do not flicker.
static int shown_hz(float at) {
	const int hz = (int)lroundf(tone_hz(test, at)), step = hz < 200 ? 1 : hz < 1000 ? 5 : hz < 5000 ? 50 : 100;
	return (hz + step / 2) / step * step;
}

static void draw_name(const sonix_surface_t *on) {
	const int w = on->width;
	sonix_fill(on, 0, is.name - DIGITS / 2 - 8, w, DIGITS + 16, look->background);
	if (!test_has_tone(test)) {
		words_in(on, &w_name[test][choice[test]], w / 2, is.name, look->text);
		return;
	}
	char number[12];
	snprintf(number, sizeof(number), "%d", shown_hz(hand >= 0 ? hand : heard.at));
	const int wide = sonix_letters_width(&digits, number), x = (w - wide - 10 - w_hz.width) / 2;
	sonix_letters_draw(on, &digits, number, x, is.name - digits.height / 2, look->text);
	sonix_words_draw(on, &w_hz, x + wide + 10, is.name + DIGITS * 3 / 8 - w_hz.height * 3 / 4, look->dim);
}

static sonix_area_t pill_at(int i) {
	const int count = CHOICES[test].count, wide = (look->width - 2 * PAD - (count - 1) * PILL_GAP) / count;
	return (sonix_area_t){PAD + i * (wide + PILL_GAP), is.control - PILL_H / 2, wide, PILL_H};
}

static void draw_control(const sonix_surface_t *on) {
	sonix_fill(on, 0, is.control - PILL_H / 2, on->width, PILL_H, look->background);
	if (test_has_tone(test)) {
		const int done = (int)((float)is.slider_w * (hand >= 0 ? hand : heard.at));
		sonix_round(on, is.slider_x, is.control - 4, is.slider_w, 8, 4, c_track, 255);
		sonix_round(on, is.slider_x, is.control - 4, done > 8 ? done : 8, 8, 4, look->accent, 255);
		disc(on, is.slider_x + done, is.control, KNOB_R, look->accent);
		return;
	}
	for (int i = 0; i < CHOICES[test].count; i++) {
		const sonix_area_t at = pill_at(i);
		const bool chosen = i == choice[test];
		sonix_round(on, at.x, at.y, at.w, at.h, PILL_H / 2, chosen ? look->accent : pressed == ON_PILL + i ? c_pressed : c_button, 255);
		words_in(on, &w_pill[test][i], at.x + at.w / 2, is.control, chosen ? look->on_accent : look->text);
	}
}

static void draw_buttons(const sonix_surface_t *on) {
	const int x = on->width / 2, y = is.bottom;
	sonix_fill(on, 0, y - PLAY_R, on->width, 2 * PLAY_R, look->background);
	disc(on, is.back_x, y, ROUND_R, pressed == ON_PREVIOUS ? c_pressed : c_button);
	head_of(on, (float)is.back_x - 4, (float)y, 11, 2.3f, -1, look->text);
	disc(on, is.next_x, y, ROUND_R, pressed == ON_NEXT ? c_pressed : c_button);
	head_of(on, (float)is.next_x + 4, (float)y, 11, 2.3f, 1, look->text);
	disc(on, x, y, PLAY_R, pressed == ON_PLAY ? sonix_mix(look->accent, look->text, 50) : look->accent);
	if (tone_running()) {
		sonix_round(on, x - 14, y - 16, 9, 32, 3, look->on_accent, 255);
		sonix_round(on, x + 5, y - 16, 9, 32, 3, look->on_accent, 255);
	} else {
		const float left = (float)x, v = (float)y, play[][2] = {{left - 12, v - 18}, {left + 19, v}, {left - 12, v + 18}};
		sonix_shape(on, play, 3, look->on_accent);
	}
}

enum { D_CUPS = 1, D_NAME = 2, D_CONTROL = 4, D_BUTTONS = 8, D_ALL = 16 };
static unsigned dirty = D_ALL;

static sonix_area_t both(sonix_area_t a, sonix_area_t b) {
	if (!a.w || !b.w)
		return a.w ? a : b;
	int x1 = a.x < b.x ? a.x : b.x, y1 = a.y < b.y ? a.y : b.y;
	int x2 = a.x + a.w > b.x + b.w ? a.x + a.w : b.x + b.w, y2 = a.y + a.h > b.y + b.h ? a.y + a.h : b.y + b.h;
	return (sonix_area_t){x1, y1, x2 - x1, y2 - y1};
}

static void draw(void) {
	const int w = look->width, h = look->height;
	for (int i = 0; i < CHOICES[test].count; i++) // asked for before the picture is begun
		if (!w_pill[test][i].at) {
			fitted(&w_pill[test][i], T(CHOICES[test].name[i]), 22, pill_at(i).w - 16, 0);
			fitted(&w_name[test][i], T(CHOICES[test].name[i]), 40, w - 2 * PAD, SONIX_BOLD);
		}
	const bool all = dirty & D_ALL;
	const sonix_area_t whole = {0, 0, w, h};
	sonix_surface_t on = sonix_begin(all ? &whole : NULL);
	sonix_area_t area = {0, 0, 0, 0};
	if (all) {
		sonix_fill(&on, 0, 0, w, h, look->background);
		draw_head(&on);
		draw_band(&on);
		const sonix_words_t *about = w_about[test];
		sonix_words_draw(&on, &about[0], (w - about[0].width) / 2, is.text, look->text);
		if (about[1].at)
			sonix_words_draw(&on, &about[1], (w - about[1].width) / 2, is.text + about[0].height, look->dim);
		area = whole;
	}
	if (all || dirty & D_CUPS) {
		draw_cups(&on);
		area = both(area, (sonix_area_t){is.cup_x[0], is.cup_y, is.cup_x[1] + is.cup_w - is.cup_x[0], is.cup_h});
	}
	if (all || dirty & D_NAME) {
		draw_name(&on);
		area = both(area, (sonix_area_t){0, is.name - DIGITS / 2 - 8, w, DIGITS + 16});
	}
	if (all || dirty & D_CONTROL) {
		draw_control(&on);
		area = both(area, (sonix_area_t){0, is.control - PILL_H / 2, w, PILL_H});
	}
	if (all || dirty & D_BUTTONS) {
		draw_buttons(&on);
		area = both(area, (sonix_area_t){0, is.bottom - PLAY_R, w, 2 * PLAY_R});
	}
	sonix_show(area);
	dirty = 0;
}

// ---------------------------------------------------------------------------
// what is done with it
// ---------------------------------------------------------------------------

static void run(bool on) {
	tone_run(on);
	dirty |= D_BUTTONS;
}

static void choose_test(int to) {
	run(false);
	test = (test_t)((to + TESTS) % TESTS);
	tone_choose(test, choice[test]);
	heard = (tone_heard_t){0, false, false};
	dirty |= D_ALL;
}

static void choose(int to) { // what is pressed is heard
	choice[test] = to;
	tone_choose(test, to);
	run(true);
	dirty |= D_NAME | D_CONTROL | D_CUPS;
}

static bool in_disc(int x, int y, int cx, int cy, int r) { return (x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r; }

static int what_is_at(int x, int y) {
	if (x < PAD + 2 * BACK_R + 8 && y < PAD + 2 * BACK_R + 8)
		return ON_BACK;
	if (abs(y - is.control) <= PILL_H / 2 + 4) {
		if (test_has_tone(test))
			return ON_SLIDER;
		for (int i = 0; i < CHOICES[test].count; i++)
			if (x >= pill_at(i).x && x < pill_at(i).x + pill_at(i).w)
				return ON_PILL + i;
		return ON_NOTHING;
	}
	if (in_disc(x, y, look->width / 2, is.bottom, PLAY_R + 6))
		return ON_PLAY;
	if (in_disc(x, y, is.back_x, is.bottom, ROUND_R + 12))
		return ON_PREVIOUS;
	if (in_disc(x, y, is.next_x, is.bottom, ROUND_R + 12))
		return ON_NEXT;
	for (int side = 0; test == TEST_SIDES && side < 2; side++)
		if (x >= is.cup_x[side] - 12 && x < is.cup_x[side] + is.cup_w + 12 && y >= is.cup_y && y < is.cup_y + is.cup_h)
			return ON_CUP + side;
	return ON_NOTHING;
}

static void press(int what) {
	if (what == pressed)
		return;
	dirty |= what == ON_BACK || pressed == ON_BACK ? D_ALL : D_CUPS | D_CONTROL | D_BUTTONS;
	pressed = what;
}

// The fingers. False when the page is to be left.
static bool touched(const sonix_event_t *event) {
	static bool down, back;
	static int x0, y0;
	const int x = event->at[0].x, y = event->at[0].y;
	if (event->count) {
		if (!down) {
			down = true;
			back = false;
			x0 = x, y0 = y;
			press(what_is_at(x, y));
		}
		if (pressed == ON_SLIDER) {
			hand = (float)(x - is.slider_x) / (float)is.slider_w;
			hand = hand < 0 ? 0 : hand > 1 ? 1 : hand;
			tone_put(hand);
			dirty |= D_NAME | D_CONTROL | D_BUTTONS;
			return true;
		}
		if (pressed && what_is_at(x, y) != pressed)
			press(ON_NOTHING); // it slid off
		// Back the way every page of the player goes back.
		back = x - x0 > 130 && abs(y - y0) < 80;
		return true;
	}
	const int let = pressed;
	press(ON_NOTHING);
	hand = -1;
	down = false;
	if (let == ON_BACK || back)
		return false;
	if (let == ON_PLAY)
		run(!tone_running());
	else if (let == ON_PREVIOUS || let == ON_NEXT)
		choose_test((int)test + (let == ON_NEXT ? 1 : -1));
	else if (let >= ON_PILL)
		choose(let - ON_PILL);
	else if (let == ON_CUP || let == ON_CUP + 1)
		choose(let - ON_CUP);
	return true;
}

int main(void) {
	look = sonix_open(TONE_RATE, TONE_BUFFER_MS);
	if (!look || !tone_open())
		return 1;
	const long was = sonix_setting("test", 0);
	choice[TEST_NOISE] = 1; // pink
	layout();
	choose_test(was >= 0 && was < TESTS ? (int)was : 0);
	sonix_say(T(T_QUIET)); // now: later it would lie over the button that stops the sound

	bool on = true, seen = true, ran = false;
	int64_t drawn_at = 0;
	while (on) {
		const bool moves = tone_running() || heard.left || heard.right;
		const int64_t wait = seen && (moves || dirty) ? drawn_at + FRAME_US - sonix_now_us() : 1000000;
		sonix_event_t event;
		switch (sonix_next(&event, wait > 0 ? (int)((wait + 999) / 1000) : 0)) {
		case SONIX_TOUCH:
			on = touched(&event);
			break;
		case SONIX_KEY:
			if (event.key == SONIX_KEY_PLAY)
				run(!tone_running());
			else
				choose_test((int)test + (event.key == SONIX_KEY_NEXT ? 1 : -1));
			break;
		case SONIX_MUTE:
			run(false);
			if (event.key) // it was not to be had at all
				sonix_say(T(T_PLAYING));
			break;
		case SONIX_HIDE: // it goes on, heard only
			seen = false;
			press(ON_NOTHING);
			hand = -1;
			break;
		case SONIX_SHOW:
			seen = true;
			dirty |= D_ALL;
			break;
		case SONIX_QUIT:
			on = false;
			break;
		default:
			break;
		}
		if (tone_running() != ran) { // at the end of its way it stops by itself
			ran = !ran;
			sonix_awake(ran);
			dirty |= D_BUTTONS;
		}
		const int64_t now = sonix_now_us();
		if (!on || !seen || now - drawn_at < FRAME_US)
			continue;
		const tone_heard_t is_now = tone_heard();
		if (is_now.left != heard.left || is_now.right != heard.right)
			dirty |= D_CUPS;
		if (is_now.at != heard.at && test_has_tone(test))
			dirty |= D_NAME | D_CONTROL;
		heard = is_now;
		if (dirty) {
			drawn_at = now;
			draw();
		}
	}
	tone_close();
	sonix_setting_put("test", test);
	return 0;
}
