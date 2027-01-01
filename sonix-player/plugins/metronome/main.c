// The metronome's screen: the machine with its arm, the beats of the bar, the tempo.

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "click.h"
#include "texts.h"

#define FRAME_US 33000 // while the arm moves
#define SWING_DEG 26.0f // the widest either side of upright

// Taps further apart than this start a new tempo; the last few within it are averaged.
#define TAP_RESET_US 2000000
#define TAPS 5

#define HOLD_US 400000 // a button held for this long goes on
#define AGAIN_US 100000

#define PAD 24
#define BACK_R 28
#define ROUND_R 34
#define PLAY_R 44
#define PILL_H 60
#define KNOB_R 14
#define DOT_R 8

static const sonix_look_t *look;
static uint16_t c_button, c_pressed, c_quiet, c_body, c_track;

// The time signatures, by beats in a bar.
static const char *const BARS[BEATS_MAX + 1] = {"", "1/4", "2/4", "3/4", "4/4", "5/4", "6/8", "7/8"};

// The Italian marks, which every score uses whatever its language: from this many beats
// a minute up to the next one.
static const struct {
	int from;
	const char *name;
} TEMPO[] = {{0, "Grave"}, {40, "Largo"}, {60, "Larghetto"}, {66, "Adagio"}, {76, "Andante"}, {108, "Moderato"}, {120, "Allegro"}, {156, "Vivace"}, {176, "Presto"}, {200, "Prestissimo"}};
#define TEMPOS ((int)(sizeof(TEMPO) / sizeof(TEMPO[0])))

static int tempo_of(int bpm) {
	int i = 0;
	while (i + 1 < TEMPOS && bpm >= TEMPO[i + 1].from)
		i++;
	return i;
}

// ---------------------------------------------------------------------------
// where everything is, from the bottom up: the drawing has what is left
// ---------------------------------------------------------------------------

static struct {
	int bottom, slider, name, number, dots; // the middles of the rows
	int slider_x, slider_w;
	int tap_x, tap_w, bar_x, bar_w;
	int less_x, more_x;
	float x, top, h; // the machine: its middle, its top, how tall
	int box_x, box_w; // what of the panel it may cover, the arm included
} is;

static sonix_words_t w_title, w_tap, w_tempo[TEMPOS], w_bar[BEATS_MAX + 1];
static sonix_letters_t digits;

static void layout(void) {
	const int w = look->width, h = look->height;
	c_button = sonix_mix(look->background, look->text, 26);
	c_pressed = sonix_mix(look->background, look->text, 64);
	c_quiet = sonix_mix(look->background, look->dim, 104);
	c_track = sonix_mix(look->background, look->text, 48);
	c_body = sonix_mix(look->surface, look->accent, 96);

	sonix_words(&w_title, T(T_NAME), 28, w - 2 * PAD - 2 * BACK_R - 20, 1, SONIX_BOLD);
	sonix_words(&w_tap, T(T_TAP), 22, 150, 1, 0);
	sonix_letters(&digits, "0123456789", 64, SONIX_BOLD);

	is.bottom = h - PAD - PLAY_R;
	is.slider = is.bottom - PLAY_R - 38;
	is.name = is.slider - 46;
	is.number = is.name - 58;
	is.dots = is.number - 62;
	is.slider_x = PAD + KNOB_R;
	is.slider_w = w - 2 * is.slider_x;
	is.less_x = w / 2 - 140;
	is.more_x = w / 2 + 140;
	// The two pills as wide as the longer word, the same way from either edge.
	is.tap_w = w_tap.width + 48 > 116 ? w_tap.width + 48 : 116;
	is.bar_w = 116;
	int left = (w / 2 - PLAY_R - is.tap_w) / 2, right = (w / 2 - PLAY_R - is.bar_w) / 2;
	is.tap_x = left;
	is.bar_x = w - right - is.bar_w;

	const int from = PAD + 2 * BACK_R + 20, to = is.dots - 34;
	const float most = (float)w * 1.05f;
	is.h = (float)(to - from) < most ? (float)(to - from) : most;
	is.top = (float)from + ((float)(to - from) - is.h) / 2;
	is.x = (float)w / 2;
	const int half = (int)(is.h * 0.44f) + 4;
	is.box_x = w / 2 - half;
	is.box_w = 2 * half;
}

// ---------------------------------------------------------------------------
// the machine
//
// Flat shapes and round corners in the player's own colours: a body that narrows to the
// top, a darker slot in it with a scale, and the arm with its weight, which sits higher
// the slower the tempo, as on a real one. The body never changes and is kept as it is
// drawn; the arm is drawn over it, only where it is and where it was.
// ---------------------------------------------------------------------------

static uint16_t *body; // is.box_w wide, from is.top on, is.h high

static float far_from(float x, float y, float ax, float ay, float bx, float by) {
	float dx = bx - ax, dy = by - ay, length = dx * dx + dy * dy, t = length > 0 ? ((x - ax) * dx + (y - ay) * dy) / length : 0;
	t = t < 0 ? 0 : t > 1 ? 1 : t;
	dx = x - ax - t * dx;
	dy = y - ay - t * dy;
	return sqrtf(dx * dx + dy * dy);
}

static int cover(float inside) { return inside <= -0.5f ? 0 : inside >= 0.5f ? 255 : (int)((inside + 0.5f) * 255.0f); }

// Symmetric about the middle, half as wide as said at the top and at the bottom, with
// round corners.
static void trapezoid(float top, float bottom, float top_half, float bottom_half, float radius, uint16_t color) {
	const float slant = (bottom_half - top_half) / (bottom - top), in = radius * sqrtf(1 + slant * slant);
	const float t = top + radius, b = bottom - radius, th = top_half + slant * radius - in, bh = bottom_half - slant * radius - in;
	for (int y = (int)top; y <= (int)bottom && y < (int)is.h; y++)
		for (int x = 0; x < is.box_w; x++) {
			float px = fabsf((float)x + 0.5f - (float)is.box_w / 2), py = (float)y + 0.5f;
			if (px > bottom_half + 1)
				continue;
			int opa = 255;
			if (py < t || py > b || px > th + (bh - th) * (py - t) / (b - t)) {
				float off = far_from(px, py, th, t, bh, b), other = py < t ? far_from(px, py, 0, t, th, t) : py > b ? far_from(px, py, 0, b, bh, b) : off;
				opa = cover(radius - (other < off ? other : off));
			}
			if (opa) {
				uint16_t *at = &body[y * is.box_w + x];
				*at = sonix_mix(*at, color, opa);
			}
		}
}

static void body_make(void) {
	const float w = is.h * 0.8f, h = is.h;
	if (!(body = malloc((size_t)is.box_w * (size_t)h * 2)))
		return;
	sonix_surface_t on = {body, is.box_w, (int)h, 1, is.box_w};
	sonix_fill(&on, 0, 0, on.width, on.height, look->background);
	trapezoid(0, h - 1, w * 0.17f, w * 0.42f, h * 0.045f, c_body);
	const float top = h * 0.11f, bottom = h * 0.90f, line = h * 0.008f > 3 ? h * 0.008f : 3;
	trapezoid(top, bottom, w * 0.065f, w * 0.20f, h * 0.02f, look->background);
	for (int i = 1; i <= 6; i++) {
		float y = top + (bottom - top) * (float)i / 8, half = w * (0.065f + 0.135f * (y - top) / (bottom - top)) * 0.45f;
		sonix_round(&on, (int)((float)is.box_w / 2 - half), (int)(y - line / 2), (int)(2 * half), (int)line, 2, c_quiet, 255);
	}
}

// A line with round ends, not far from upright.
static void stick(const sonix_surface_t *on, float ax, float ay, float bx, float by, float width, uint16_t color) {
	const float r = width / 2, dx = bx - ax, dy = by - ay, reach = (r + 1) * sqrtf(dx * dx + dy * dy) / (fabsf(dy) > 1 ? fabsf(dy) : 1) + 1;
	const int from = (int)((ay < by ? ay : by) - r - 1), to = (int)((ay < by ? by : ay) + r + 1);
	for (int y = from < 0 ? 0 : from; y <= to && y < on->height; y++) {
		float t = dy != 0 ? ((float)y + 0.5f - ay) / dy : 0, middle = ax + (t < 0 ? 0 : t > 1 ? 1 : t) * dx;
		uint16_t *row = on->at + y * on->step_y;
		for (int x = (int)(middle - reach) < 0 ? 0 : (int)(middle - reach); x <= (int)(middle + reach) && x < on->width; x++) {
			int opa = cover(r - far_from((float)x + 0.5f, (float)y + 0.5f, ax, ay, bx, by));
			if (opa)
				row[x * on->step_x] = opa == 255 ? color : sonix_mix(row[x * on->step_x], color, opa);
		}
	}
}

static sonix_area_t both(sonix_area_t a, sonix_area_t b) {
	if (!a.w || !b.w)
		return a.w ? a : b;
	int x1 = a.x < b.x ? a.x : b.x, y1 = a.y < b.y ? a.y : b.y;
	int x2 = a.x + a.w > b.x + b.w ? a.x + a.w : b.x + b.w, y2 = a.y + a.h > b.y + b.h ? a.y + a.h : b.y + b.h;
	return (sonix_area_t){x1, y1, x2 - x1, y2 - y1};
}

static float angle; // of the arm, in degrees; to the right above zero

typedef struct {
	float px, py, tx, ty; // the pivot and the tip
	float wx, wy, dx, dy; // the weight and which way the arm points
	sonix_area_t area;
} arm_t;

static arm_t arm_at(void) {
	arm_t arm;
	const float h = is.h, slow = 1 - (float)(click_bpm() - BPM_MIN) / (BPM_MAX - BPM_MIN), turn = angle * (float)M_PI / 180;
	arm.px = is.x;
	arm.py = is.top + h * 0.855f;
	const float length = h * 0.835f, along = length * (0.40f + 0.46f * slow);
	arm.dx = sinf(turn);
	arm.dy = -cosf(turn);
	arm.tx = arm.px + arm.dx * length;
	arm.ty = arm.py + arm.dy * length;
	arm.wx = arm.px + arm.dx * along;
	arm.wy = arm.py + arm.dy * along;
	const float weight = h * 0.0775f + 2, foot = h * 0.032f + 2;
	float x1 = arm.px - foot, x2 = arm.px + foot;
	x1 = arm.wx - weight < x1 ? arm.wx - weight : x1, x2 = arm.wx + weight > x2 ? arm.wx + weight : x2;
	x1 = arm.tx - foot < x1 ? arm.tx - foot : x1, x2 = arm.tx + foot > x2 ? arm.tx + foot : x2;
	const float y1 = arm.ty - foot, y2 = arm.py + foot;
	arm.area = (sonix_area_t){(int)x1, (int)y1, (int)x2 - (int)x1 + 1, (int)y2 - (int)y1 + 1};
	return arm;
}

static void arm_draw(const sonix_surface_t *on, const arm_t *arm, sonix_area_t area) {
	if (body)
		for (int y = area.y; y < area.y + area.h; y++) {
			int in = y - (int)is.top;
			if (in >= 0 && in < (int)is.h)
				memcpy(on->at + y * on->step_y + area.x, body + in * is.box_w + area.x - is.box_x, (size_t)area.w * 2);
			else
				sonix_fill(on, area.x, y, area.w, 1, look->background);
		}
	const float h = is.h, half = h * 0.035f, foot = h * 0.032f, hole = h * 0.012f;
	stick(on, arm->px, arm->py, arm->tx, arm->ty, h * 0.028f > 4 ? h * 0.028f : 4, look->text);
	stick(on, arm->wx - arm->dx * half, arm->wy - arm->dy * half, arm->wx + arm->dx * half, arm->wy + arm->dy * half, h * 0.085f, look->accent);
	sonix_round(on, (int)(arm->px - foot), (int)(arm->py - foot), (int)(2 * foot), (int)(2 * foot), (int)foot, look->text, 255);
	sonix_round(on, (int)(arm->px - hole), (int)(arm->py - hole), (int)(2 * hole), (int)(2 * hole), (int)hole, look->background, 255);
}

// ---------------------------------------------------------------------------
// the rest of the screen
// ---------------------------------------------------------------------------

enum { ON_NOTHING, ON_BACK, ON_LESS, ON_MORE, ON_TAP, ON_PLAY, ON_BAR, ON_SLIDER };
static int pressed;
static int lit = -1; // the dot of the beat being heard

static void disc(const sonix_surface_t *on, int x, int y, int r, uint16_t color) { sonix_round(on, x - r, y - r, 2 * r, 2 * r, r, color, 255); }

static void words_in(const sonix_surface_t *on, const sonix_words_t *words, int x, int y, uint16_t color) { sonix_words_draw(on, words, x - words->width / 2, y - words->height / 2, color); }

static void draw_head(const sonix_surface_t *on) {
	const int x = PAD + BACK_R - 6, y = PAD + BACK_R - 6;
	disc(on, x, y, BACK_R, pressed == ON_BACK ? c_pressed : c_button);
	const float a = 9, t = 2.1f, cx = (float)x - 3;
	const float arrow[][2] = {{cx - t, (float)y}, {cx + a - t, (float)y - a}, {cx + a + t, (float)y - a + 2 * t}, {cx + 2 * t, (float)y}, {cx + a + t, (float)y + a - 2 * t}, {cx + a - t, (float)y + a}};
	sonix_shape(on, arrow, 6, look->text);
	sonix_words_draw(on, &w_title, x + BACK_R + 18, y - w_title.height / 2, look->text);
}

static void draw_dots(const sonix_surface_t *on) {
	const int beats = click_beats(), gap = 34;
	sonix_fill(on, 0, is.dots - 12, on->width, 24, look->background);
	for (int i = 0; i < beats; i++)
		disc(on, on->width / 2 + (2 * i - beats + 1) * gap / 2, is.dots, i ? DOT_R : DOT_R + 2, i == lit ? look->accent : c_quiet);
}

static void draw_tempo(const sonix_surface_t *on) {
	const int w = on->width, bpm = click_bpm(), mark = tempo_of(bpm);
	sonix_fill(on, 0, is.number - 50, w, is.slider + KNOB_R + 4 - is.number + 50, look->background);
	for (int side = 0; side < 2; side++) {
		const int x = side ? is.more_x : is.less_x, y = is.number;
		disc(on, x, y, ROUND_R, pressed == (side ? ON_MORE : ON_LESS) ? c_pressed : c_button);
		sonix_round(on, x - 12, y - 2, 24, 4, 2, look->text, 255);
		if (side)
			sonix_round(on, x - 2, y - 12, 4, 24, 2, look->text, 255);
	}
	char number[8];
	snprintf(number, sizeof(number), "%d", bpm);
	sonix_letters_draw(on, &digits, number, (w - sonix_letters_width(&digits, number)) / 2, is.number - digits.height / 2, look->text);
	words_in(on, &w_tempo[mark], w / 2, is.name, look->dim);

	const int done = is.slider_w * (bpm - BPM_MIN) / (BPM_MAX - BPM_MIN);
	sonix_round(on, is.slider_x, is.slider - 4, is.slider_w, 8, 4, c_track, 255);
	sonix_round(on, is.slider_x, is.slider - 4, done > 8 ? done : 8, 8, 4, look->accent, 255);
	disc(on, is.slider_x + done, is.slider, KNOB_R, look->accent);
}

static void draw_buttons(const sonix_surface_t *on) {
	const int w = on->width, y = is.bottom;
	sonix_fill(on, 0, y - PLAY_R, w, 2 * PLAY_R, look->background);
	sonix_round(on, is.tap_x, y - PILL_H / 2, is.tap_w, PILL_H, PILL_H / 2, pressed == ON_TAP ? c_pressed : c_button, 255);
	words_in(on, &w_tap, is.tap_x + is.tap_w / 2, y, look->text);
	sonix_round(on, is.bar_x, y - PILL_H / 2, is.bar_w, PILL_H, PILL_H / 2, pressed == ON_BAR ? c_pressed : c_button, 255);
	words_in(on, &w_bar[click_beats()], is.bar_x + is.bar_w / 2, y, look->text);
	disc(on, w / 2, y, PLAY_R, pressed == ON_PLAY ? sonix_mix(look->accent, look->text, 50) : look->accent);
	if (click_running()) {
		sonix_round(on, w / 2 - 14, y - 16, 9, 32, 3, look->on_accent, 255);
		sonix_round(on, w / 2 + 5, y - 16, 9, 32, 3, look->on_accent, 255);
	} else {
		const float x = (float)w / 2, v = (float)y, play[][2] = {{x - 12, v - 18}, {x + 19, v}, {x - 12, v + 18}};
		sonix_shape(on, play, 3, look->on_accent);
	}
}

// ---------------------------------------------------------------------------
// what has to be drawn anew
// ---------------------------------------------------------------------------

enum { D_ARM = 1, D_DOTS = 2, D_TEMPO = 4, D_BUTTONS = 8, D_ALL = 16 };
static unsigned dirty = D_ALL;
static sonix_area_t arm_was;

static void draw(void) {
	const int w = look->width, h = look->height;
	// What words these need: asked for before the picture is begun.
	const int mark = tempo_of(click_bpm()), beats = click_beats();
	if (!w_tempo[mark].at) {
		char text[96];
		snprintf(text, sizeof(text), "%s \xC2\xB7 %s", T(T_BPM), TEMPO[mark].name);
		sonix_words(&w_tempo[mark], text, 22, w - 2 * PAD, 1, 0);
	}
	if (!w_bar[beats].at)
		sonix_words(&w_bar[beats], BARS[beats], 22, is.bar_w, 1, 0);

	const arm_t arm = arm_at();
	const bool all = dirty & D_ALL;
	if (all || dirty & D_TEMPO)
		dirty |= D_ARM; // the weight
	const sonix_area_t whole = {0, 0, w, h}, own = both(arm.area, arm_was);
	sonix_surface_t on = sonix_begin(all ? &whole : dirty & D_ARM ? &own : NULL);
	sonix_area_t area = {0, 0, 0, 0};
	if (all) {
		sonix_fill(&on, 0, 0, w, h, look->background);
		draw_head(&on);
		if (body)
			for (int y = 0; y < (int)is.h; y++)
				memcpy(on.at + ((int)is.top + y) * on.step_y + is.box_x, body + y * is.box_w, (size_t)is.box_w * 2);
		area = whole;
	}
	if (all || dirty & D_ARM) {
		arm_draw(&on, &arm, own);
		area = both(area, own);
	}
	if (all || dirty & D_DOTS) {
		draw_dots(&on);
		area = both(area, (sonix_area_t){0, is.dots - 12, w, 24});
	}
	if (all || dirty & D_TEMPO) {
		draw_tempo(&on);
		area = both(area, (sonix_area_t){0, is.number - 50, w, is.slider + KNOB_R + 4 - is.number + 50});
	}
	if (all || dirty & D_BUTTONS) {
		draw_buttons(&on);
		area = both(area, (sonix_area_t){0, is.bottom - PLAY_R, w, 2 * PLAY_R});
	}
	sonix_show(area);
	arm_was = arm.area;
	dirty = 0;
}

// ---------------------------------------------------------------------------
// what is done with it
// ---------------------------------------------------------------------------

static void set_bpm(int bpm) {
	const int was = click_bpm();
	click_set_bpm(bpm);
	if (click_bpm() != was)
		dirty |= D_TEMPO;
}

static void run(bool on) {
	click_run(on);
	sonix_awake(on); // the beat is something to watch
	lit = on ? lit : -1;
	dirty |= D_BUTTONS | D_DOTS;
}

static void tap(int64_t now) {
	static int64_t taps[TAPS];
	static int count;
	if (count && now - taps[count - 1] > TAP_RESET_US)
		count = 0;
	if (count == TAPS)
		memmove(taps, taps + 1, (size_t)--count * sizeof(taps[0]));
	taps[count++] = now;
	if (count > 1)
		set_bpm((int)lround(60000000.0 * (count - 1) / (double)(taps[count - 1] - taps[0])));
}

static void choose_bar(void) {
	sonix_menu_t menu = {.count = BEATS_MAX};
	for (int i = 0; i < BEATS_MAX; i++) {
		menu.text[i] = BARS[i + 1];
		menu.value[i] = i + 1 == click_beats() ? "\xE2\x80\xA2" : NULL;
	}
	int chosen = sonix_menu(&menu);
	if (chosen >= 0)
		click_set_beats(chosen + 1);
	dirty |= D_ALL;
}

static bool in_disc(int x, int y, int cx, int cy, int r) { return (x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r; }

static int what_is_at(int x, int y) {
	if (x < PAD + 2 * BACK_R + 8 && y < PAD + 2 * BACK_R + 8)
		return ON_BACK;
	if (abs(y - is.slider) <= 26)
		return ON_SLIDER;
	if (in_disc(x, y, is.less_x, is.number, ROUND_R + 12))
		return ON_LESS;
	if (in_disc(x, y, is.more_x, is.number, ROUND_R + 12))
		return ON_MORE;
	if (in_disc(x, y, look->width / 2, is.bottom, PLAY_R + 6))
		return ON_PLAY;
	if (abs(y - is.bottom) <= PLAY_R)
		return x < look->width / 2 - PLAY_R ? ON_TAP : x > look->width / 2 + PLAY_R ? ON_BAR : ON_NOTHING;
	return ON_NOTHING;
}

static int64_t again_at; // a button is held: when it goes on

static void press(int what) {
	if (what == pressed)
		return;
	dirty |= what == ON_BACK || pressed == ON_BACK ? D_ALL : D_TEMPO | D_BUTTONS;
	pressed = what;
}

// The fingers. False when the page is to be left.
static bool touched(const sonix_event_t *event, int64_t now) {
	static bool down, back;
	static int x0, y0;
	const int x = event->at[0].x, y = event->at[0].y;
	if (event->count && !down) {
		down = true;
		back = false;
		x0 = x, y0 = y;
		press(what_is_at(x, y));
		again_at = pressed == ON_LESS || pressed == ON_MORE ? now + HOLD_US : 0;
		if (pressed == ON_LESS || pressed == ON_MORE)
			set_bpm(click_bpm() + (pressed == ON_MORE ? 1 : -1));
		if (pressed == ON_TAP) // when the finger lands, not when it leaves
			tap(now);
	}
	if (event->count) {
		if (pressed == ON_SLIDER)
			set_bpm(BPM_MIN + ((x - is.slider_x) * (BPM_MAX - BPM_MIN) + is.slider_w / 2) / is.slider_w);
		else if (pressed && what_is_at(x, y) != pressed) {
			press(ON_NOTHING); // it slid off
			again_at = 0;
		}
		// Back the way every page of the player goes back.
		if (pressed != ON_SLIDER)
			back = x - x0 > 130 && abs(y - y0) < 80;
		return true;
	}
	const int let = pressed;
	press(ON_NOTHING);
	again_at = 0;
	down = false;
	if (let == ON_BACK || back)
		return false;
	if (let == ON_PLAY)
		run(!click_running());
	else if (let == ON_BAR)
		choose_bar();
	return true;
}

int main(void) {
	look = sonix_open(CLICK_RATE, CLICK_BUFFER_MS);
	if (!look)
		return 1;
	sonix_settings_were("metronome", (const char *const[][2]){{"bpm", "bpm"}, {"beats", "beats"}, {NULL}});
	if (!click_open((int)sonix_setting("bpm", 100), (int)sonix_setting("beats", 4)))
		return 1;
	layout();
	body_make();

	bool on = true, seen = true;
	int64_t drawn_at = 0;
	while (on) {
		const bool moves = click_running() || angle != 0;
		int64_t now = sonix_now_us(), wait = seen && (moves || dirty) ? drawn_at + FRAME_US - now : 1000000;
		if (again_at && again_at - now < wait)
			wait = again_at - now;
		sonix_event_t event;
		switch (sonix_next(&event, wait > 0 ? (int)((wait + 999) / 1000) : 0)) {
		case SONIX_TOUCH:
			on = touched(&event, sonix_now_us());
			break;
		case SONIX_KEY:
			if (event.key == SONIX_KEY_PLAY)
				run(!click_running());
			else
				set_bpm(click_bpm() + (event.key == SONIX_KEY_NEXT ? 1 : -1));
			break;
		case SONIX_MUTE:
			if (click_running())
				run(false);
			if (event.key) // it was not to be had at all
				sonix_say(T(T_PLAYING));
			break;
		case SONIX_HIDE: // it goes on, heard only
			seen = false;
			press(ON_NOTHING);
			again_at = 0;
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
		now = sonix_now_us();
		if (again_at && now >= again_at) {
			again_at = now + AGAIN_US;
			set_bpm(click_bpm() + (pressed == ON_MORE ? 1 : -1));
		}
		if (!on || !seen || now - drawn_at < FRAME_US)
			continue;

		int beat = -1;
		uint32_t count = 0;
		float phase = 0, to = angle;
		if (click_position(&beat, &count, &phase)) // through the middle on every beat, out to one side and back in between, the other side each time
			to = SWING_DEG * sinf((float)M_PI * phase) * (count & 1 ? -1.0f : 1.0f);
		else if (!click_running())
			to = fabsf(angle) < 0.3f ? 0 : angle * 0.7f;
		if (to != angle)
			dirty |= D_ARM;
		angle = to;
		if (beat != lit)
			dirty |= D_DOTS;
		lit = beat;
		if (dirty) {
			drawn_at = now;
			draw();
		}
	}
	click_close();
	sonix_setting_put("bpm", click_bpm());
	sonix_setting_put("beats", click_beats());
	return 0;
}
