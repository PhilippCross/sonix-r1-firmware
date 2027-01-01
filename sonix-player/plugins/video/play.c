// The film's screen: when which picture is shown, and what is done with fingers.
//
//   video_play <film from the card's root>
//   video_play -look <film> <picture.jpg>    for the list (page.c): no screen, one line

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "film.h"
#include "notes.h"
#include "paint.h"
#include "psp.h"
#include "shelf.h"
#include "subs.h"
#include "texts.h"

#define SECOND 1000000LL
#define CARD_MS 120				 // of sound the card holds
#define JUMP (10 * SECOND)		 // of the buttons
#define SHOWN_FOR (4 * SECOND)	 // the buttons, when nothing is done with them
#define TWICE_US 350000			 // two taps
#define KEEP_EVERY (30 * SECOND) // where it is, to the card
#define POSTER 168
#define CREDITS 6				 // hundredths of a film at its end: whoever leaves there has seen it
#define CREDITS_MOST (180 * SECOND)

#define BLACK 0
#define WHITE 0xffff

static const sonix_look_t *look;
static film_info_t film;
static note_t *note;
static const AVFrame *frame; // the last one there was
static bool own_subs;		 // a file beside the film
static int subs_now;		 // 0: none, then that file, if there is one, then the film's own

static int side; // as for sonix_turned()
static bool fill;
static int W, H; // of the screen as it is held

static paint_place_t place; // of the picture
static bool aimed;

static bool controls = true;
static int64_t controls_until;
static int pressed;
static bool down;	  // a finger is on the glass
static bool dragging; // the place is being looked for, with the slider or on the picture
static int64_t drag_to;

static sonix_words_t w_title, w_says;
static char says_now[300];
static sonix_letters_t small, large;

// ---------------------------------------------------------------------------
// where everything is
// ---------------------------------------------------------------------------

enum { ON_NOTHING, ON_BACK, ON_MENU, ON_BACKWARD, ON_PLAY, ON_FORWARD, ON_SLIDER, ON_PICTURE };

static struct {
	int head;					// the middle of the line at the top
	int buttons, apart, play_r; // the middle of the three, how far the others are, how large it is
	int slider, slider_x, slider_w, times;
	paint_place_t box; // the picture goes in there
} is;

static void layout(void) {
	W = side ? look->height : look->width;
	H = side ? look->width : look->height;
	is.head = side ? 40 : 46;
	if (side) {
		is.box = (paint_place_t){0, 0, W, H};
		is.buttons = H / 2;
		is.apart = 150;
		is.play_r = 48;
		is.slider = is.times = H - 40;
		is.slider_x = 128;
		is.slider_w = W - 2 * 128;
	} else {
		is.buttons = H - 90;
		is.apart = 130;
		is.play_r = 46;
		is.slider = H - 206;
		is.times = H - 168;
		is.slider_x = 38;
		is.slider_w = W - 2 * 38;
		is.box = (paint_place_t){0, 96, W, is.slider - 40 - 96};
	}
	aimed = false;
	char title[160];
	snprintf(title, sizeof(title), "%s", T(T_NAME));
	if (note)
		note_name(note, title);
	sonix_words_free(&w_title);
	sonix_words(&w_title, title, 26, W - 200, 1, SONIX_BOLD);
	sonix_words_free(&w_says);
	says_now[0] = '\0';
}

static uint16_t ink(void) { return side ? WHITE : look->text; }

static void clock_text(char out[16], int64_t time) {
	int s = (int)(time / SECOND);
	if (film.length >= 3600 * SECOND)
		snprintf(out, 16, "%d:%02d:%02d", s / 3600, s / 60 % 60, s % 60);
	else
		snprintf(out, 16, "%d:%02d", s / 60, s % 60);
}

// ---------------------------------------------------------------------------
// drawing
// ---------------------------------------------------------------------------

static void round_button(const sonix_surface_t *on, int x, int y, int r, int which) {
	if (side)
		sonix_round(on, x - r, y - r, 2 * r, 2 * r, r, pressed == which ? sonix_mix(BLACK, WHITE, 90) : BLACK, 150);
	else
		sonix_round(on, x - r, y - r, 2 * r, 2 * r, r, sonix_mix(look->background, look->text, pressed == which ? 64 : 26), 255);
}

static void draw_controls(const sonix_surface_t *on, int64_t at) {
	char text[16];
	if (side) {
		sonix_shade(on, 0, 0, W, 80, 150);
		sonix_shade(on, 0, H - 80, W, 80, 150);
	}

	round_button(on, 46, is.head, 28, ON_BACK);
	const float a = 9, t = 2.1f, x = 43, y = (float)is.head;
	const float arrow[][2] = {{x - t, y}, {x + a - t, y - a}, {x + a + t, y - a + 2 * t}, {x + 2 * t, y}, {x + a + t, y + a - 2 * t}, {x + a - t, y + a}};
	sonix_shape(on, arrow, 6, ink());
	sonix_words_draw(on, &w_title, 92, is.head - w_title.height / 2, ink());
	round_button(on, W - 46, is.head, 28, ON_MENU);
	for (int i = -1; i <= 1; i++)
		sonix_round(on, W - 46 - 3, is.head + 10 * i - 3, 6, 6, 3, ink(), 255);

	const int r = 36, by = is.buttons;
	round_button(on, W / 2 - is.apart, by, r, ON_BACKWARD);
	round_button(on, W / 2 + is.apart, by, r, ON_FORWARD);
	for (int i = 0; i < 2; i++) {
		const char *say = i ? "+10" : "-10";
		int width = sonix_letters_width(&small, say);
		sonix_letters_draw(on, &small, say, W / 2 + (i ? is.apart : -is.apart) - width / 2, by - small.height / 2, ink());
	}
	const bool accent = !side;
	if (accent)
		sonix_round(on, W / 2 - is.play_r, by - is.play_r, 2 * is.play_r, 2 * is.play_r, is.play_r, pressed == ON_PLAY ? sonix_mix(look->accent, look->text, 50) : look->accent, 255);
	else
		round_button(on, W / 2, by, is.play_r, ON_PLAY);
	const uint16_t glyph = accent ? look->on_accent : WHITE;
	if (film_runs()) {
		sonix_round(on, W / 2 - 15, by - 17, 10, 34, 3, glyph, 255);
		sonix_round(on, W / 2 + 5, by - 17, 10, 34, 3, glyph, 255);
	} else {
		const float px = (float)W / 2, py = (float)by, play[][2] = {{px - 13, py - 20}, {px + 21, py}, {px - 13, py + 20}};
		sonix_shape(on, play, 3, glyph);
	}

	if (dragging)
		at = drag_to;
	clock_text(text, at);
	sonix_letters_draw(on, &small, text, side ? is.slider_x - 26 - sonix_letters_width(&small, text) : is.slider_x - 10, is.times - small.height / 2, ink());
	if (!film.length)
		return;
	clock_text(text, film.length);
	sonix_letters_draw(on, &small, text, side ? is.slider_x + is.slider_w + 26 : W - is.slider_x + 10 - sonix_letters_width(&small, text), is.times - small.height / 2, side ? sonix_mix(BLACK, WHITE, 190) : look->dim);
	int done = (int)(at * is.slider_w / film.length);
	done = done < 0 ? 0 : done > is.slider_w ? is.slider_w : done;
	sonix_round(on, is.slider_x, is.slider - 4, is.slider_w, 8, 4, side ? WHITE : sonix_mix(look->background, look->text, 48), side ? 70 : 255);
	sonix_round(on, is.slider_x, is.slider - 4, done > 8 ? done : 8, 8, 4, look->accent, 255);
	const int knob = pressed == ON_SLIDER ? 17 : 13;
	sonix_round(on, is.slider_x + done - knob, is.slider - knob, 2 * knob, 2 * knob, knob, side ? WHITE : look->accent, 255);
}

static void draw_says(const sonix_surface_t *on) {
	if (!w_says.at)
		return;
	const int w = w_says.width + 28, h = w_says.height + 10;
	const int bottom = side ? H - (controls ? 92 : 18) : place.y + place.h - 6;
	sonix_round(on, (W - w) / 2, bottom - h, w, h, 12, BLACK, 140);
	sonix_words_draw(on, &w_says, (W - w_says.width) / 2, bottom - h + 5, WHITE);
}

enum { D_PICTURE = 1, D_ALL = 2 };
static unsigned dirty = D_ALL;

static void draw(int64_t at) {
	const sonix_area_t whole = {0, 0, look->width, look->height};
	if (frame && !aimed) {
		if (!paint_aim(frame, film.shown_width, side, fill && side, is.box, &place))
			place = is.box, frame = NULL;
		aimed = true;
		dirty |= D_ALL;
	}
	// What lies over the picture is drawn anew with each: all of the panel, then.
	const bool over = side ? controls || w_says.at || dragging : w_says.at != NULL;
	sonix_area_t mine = sonix_turned_area((sonix_area_t){place.x, place.y, place.w, place.h}, side);
	const bool all = dirty & D_ALL || (side && over);
	sonix_surface_t panel = sonix_begin(all ? &whole : &mine), on = sonix_turned(panel, side);
	if (all) {
		const uint16_t edge = side ? BLACK : look->background;
		if (frame) { // round the picture only: most of the panel is written once
			sonix_fill(&on, 0, 0, W, place.y, edge);
			sonix_fill(&on, 0, place.y + place.h, W, H - place.y - place.h, edge);
			sonix_fill(&on, 0, place.y, place.x, place.h, edge);
			sonix_fill(&on, place.x + place.w, place.y, W - place.x - place.w, place.h, edge);
		} else
			sonix_fill(&on, 0, 0, W, H, edge);
	}
	if (frame)
		paint_picture(&panel, frame);
	else if (!side)
		sonix_fill(&on, is.box.x, is.box.y, is.box.w, is.box.h, look->background);
	if (all && (controls || !side))
		draw_controls(&on, at);
	draw_says(&on);
	if (dragging && pressed != ON_SLIDER) {
		char text[16];
		clock_text(text, drag_to);
		const int w = sonix_letters_width(&large, text) + 48, h = large.height + 8, y = side ? 96 : place.y + place.h / 2 - h / 2;
		sonix_round(&on, (W - w) / 2, y, w, h, h / 2, BLACK, 170);
		sonix_letters_draw(&on, &large, text, (W - w) / 2 + 24, y + 4, WHITE);
	}
	sonix_show(all ? whole : mine);
	dirty = 0;
}

// ---------------------------------------------------------------------------
// what is done
// ---------------------------------------------------------------------------

static void controls_show(bool on) {
	if (controls != on)
		dirty |= D_ALL;
	controls = on;
	controls_until = sonix_now_us() + SHOWN_FOR;
}

static void note_put(bool seen) {
	if (!note)
		return;
	const int64_t left = film.length - film_at();
	seen = seen || (film.length && left < CREDITS_MOST && left * 100 < film.length * CREDITS);
	long now = (long)time(NULL), last = 0;
	for (int i = 0; i < notes_read(); i++)
		last = note_at(i)->when > last ? note_at(i)->when : last;
	note->when = now > last ? now : last + 1; // the player's clock may have been set back
	note->at = seen ? 0 : (long)(film_at() / SECOND);
	note->seen = seen || (note->seen && note->at < 5);
	note->length = film.length ? (long)(film.length / SECOND) : note->length;
	note->width = film.width;
	note->height = film.height;
	notes_write();
}

static void run(bool on) {
	film_run(on);
	sonix_awake(on);
	controls_show(true);
	dirty |= D_ALL;
	if (!on)
		note_put(false);
}

static void jump(int64_t to, int way) {
	film_go(to, way);
	controls_until = sonix_now_us() + SHOWN_FOR;
	dirty |= D_ALL;
}

static void turn_to(int new_side) {
	side = new_side;
	sonix_setting_put("side", side);
	layout();
	dirty |= D_ALL;
}

// What was chosen counts for the next film too: none, the file beside it, or its own.
static void subs_set(int which) {
	const int file = own_subs ? 1 : 0;
	subs_now = which > file + film.texts ? 0 : which;
	film_set_text(subs_now > file ? subs_now - file - 1 : -1);
}

static void menu_open(void) {
	enum { M_SOUND, M_TEXT, M_FRAME, M_SIDE, M_AGAIN };
	const bool ran = film_runs();
	film_run(false);
	sonix_awake(false);
	sonix_menu_t menu = {.side = side};
	for (;;) {
		int does[SONIX_MENU_LINES];
		menu.count = 0;
#define LINE(what, words, now) (does[menu.count] = what, menu.text[menu.count] = words, menu.value[menu.count++] = now)
		const int file = own_subs ? 1 : 0;
		if (film.sounds > 1)
			LINE(M_SOUND, T(T_SOUND), film.sound[film_sound()]);
		if (film.texts || own_subs)
			LINE(M_TEXT, T(T_TEXT), !subs_now ? T(T_OFF) : subs_now == file ? ".srt" : film.text[subs_now - file - 1]);
		if (side)
			LINE(M_FRAME, T(T_FRAME), fill ? T(T_FULL) : T(T_WHOLE));
		LINE(M_SIDE, T(T_SIDE), side > 0 ? T(T_LYING) : side ? T(T_OTHER) : T(T_STANDING));
		LINE(M_AGAIN, T(T_AGAIN), NULL);
		const int chosen = sonix_menu(&menu);
		if (chosen < 0)
			break;
		const int what = does[chosen];
		if (what == M_SOUND)
			film_set_sound((film_sound() + 1) % film.sounds);
		else if (what == M_TEXT) {
			subs_set(subs_now + 1);
			sonix_setting_put("subs", !subs_now ? 0 : subs_now == file ? 1 : 2);
		} else if (what == M_FRAME) {
			fill = !fill;
			sonix_setting_put("fill", fill);
			aimed = false;
		} else if (what == M_SIDE) {
			turn_to(side > 0 ? -1 : side ? 0 : 1);
			menu.side = side;
			menu.shown = false;
			draw(film_at());
		} else {
			film_go(0, 0);
			break;
		}
	}
	film_run(ran);
	sonix_awake(ran);
	controls_show(true);
	dirty |= D_ALL;
}

static bool in_disc(int x, int y, int cx, int cy, int r) { return (x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r; }

static int what_is_at(int x, int y) {
	if (controls || !side) {
		if (x < 92 && y < is.head + 44)
			return ON_BACK;
		if (x > W - 92 && y < is.head + 44)
			return ON_MENU;
		if (film.length && abs(y - is.slider) < 30 && x > is.slider_x - 24 && x < is.slider_x + is.slider_w + 24)
			return ON_SLIDER;
		if (in_disc(x, y, W / 2, is.buttons, is.play_r + 8))
			return ON_PLAY;
		if (in_disc(x, y, W / 2 - is.apart, is.buttons, 48))
			return ON_BACKWARD;
		if (in_disc(x, y, W / 2 + is.apart, is.buttons, 48))
			return ON_FORWARD;
	}
	return side || (y >= is.box.y && y < is.box.y + is.box.h) ? ON_PICTURE : ON_NOTHING;
}

static int64_t by_slider(int x) {
	x = x - is.slider_x;
	x = x < 0 ? 0 : x > is.slider_w ? is.slider_w : x;
	return film.length * x / is.slider_w;
}

// False when the film is to be left.
static bool touched(const sonix_event_t *event) {
	static bool slid;
	static int x0, y0;
	static int64_t from, tapped;
	static int tapped_x;
	const int64_t now = sonix_now_us();
	sonix_finger_t finger = event->at[0];
	sonix_turned_finger(&finger, side);
	const int x = finger.x, y = finger.y;
	controls_until = now + SHOWN_FOR;
	if (event->count) {
		if (!down) {
			down = true;
			slid = false;
			x0 = x, y0 = y;
			from = film_at();
			pressed = what_is_at(x, y);
			dirty |= D_ALL;
		}
		if (pressed == ON_SLIDER) {
			dragging = true;
			drag_to = by_slider(x);
			dirty |= D_ALL;
		} else if (pressed == ON_PICTURE) {
			if (!dragging && film.length && abs(x - x0) > 30 && abs(x - x0) > 2 * abs(y - y0))
				dragging = true;
			slid = slid || abs(x - x0) > 20 || abs(y - y0) > 20;
			if (dragging) { // across all of the screen: three minutes, or a short film
				int64_t all = film.length < 180 * SECOND ? film.length : 180 * SECOND;
				drag_to = from + (x - x0) * all / W;
				drag_to = drag_to < 0 ? 0 : drag_to > film.length ? film.length : drag_to;
				dirty |= D_ALL;
			}
		} else if (pressed && what_is_at(x, y) != pressed) {
			pressed = ON_NOTHING;
			dirty |= D_ALL;
		}
		return true;
	}
	if (!down)
		return true;
	const int let = pressed;
	down = false;
	pressed = ON_NOTHING;
	dirty |= D_ALL;
	if (dragging) {
		dragging = false;
		jump(drag_to, 0);
		return true;
	}
	switch (let) {
	case ON_BACK:
		return false;
	case ON_MENU:
		menu_open();
		break;
	case ON_PLAY:
		run(!film_runs());
		break;
	case ON_BACKWARD:
	case ON_FORWARD:
		jump(film_at() + (let == ON_FORWARD ? JUMP : -JUMP), let == ON_FORWARD ? 1 : -1);
		break;
	case ON_PICTURE:
		if (slid)
			break;
		if (now - tapped < TWICE_US && abs(x0 - tapped_x) < 120 && (x0 < W / 4 || x0 > W * 3 / 4)) {
			jump(film_at() + (x0 > W / 2 ? JUMP : -JUMP), x0 > W / 2 ? 1 : -1);
			tapped = now; // a third goes on
			controls_show(true);
			break;
		}
		tapped = now;
		tapped_x = x0;
		if (side)
			controls_show(!controls);
		else
			turn_to(1); // it is seen larger lying
		break;
	default:
		break;
	}
	return true;
}

// ---------------------------------------------------------------------------

static void trouble_say(film_trouble_t trouble) {
	char text[160];
	if (trouble == FILM_LARGE)
		snprintf(text, sizeof(text), T(T_LARGE), film.width, film.height);
	else if (trouble == FILM_CODEC)
		snprintf(text, sizeof(text), T(T_CODEC), film.codec);
	else
		snprintf(text, sizeof(text), "%s", T(trouble == FILM_GONE ? T_GONE : T_STRANGE));
	sonix_say(text);
}

// Says what the film is: what came of looking (LOOK_...), its size, seconds, codec, title.
// The picture is from a tenth of the film on: there is something on it more often than at
// its start.
static int look_into(const char *path, const char *out) {
	const film_trouble_t trouble = film_open(path, &film);
	bool well = false;
	if (psp_named(path))
		psp_title(path, film.title, sizeof(film.title));
	for (char *c = film.title; *c; c++)
		*c = (uint8_t)*c < ' ' ? ' ' : *c;
	for (int i = 0; i < 3 && trouble == FILM_FINE; i++) {
		int light = 0;
		const AVFrame *one = film_glimpse(film.length * (2 * i + 1) / 10);
		if (one && paint_poster(one, POSTER, out, &light))
			well = true;
		if (light > 28 || !film.length)
			break;
	}
	if (trouble == FILM_FINE)
		film_close();
	printf("%d %d %d %ld %s %s\n", trouble == FILM_LARGE ? LOOK_LARGE : trouble == FILM_CODEC ? LOOK_CODEC : trouble != FILM_FINE ? LOOK_STRANGE : well ? LOOK_FINE : LOOK_NO_POSTER, film.width, film.height, (long)(film.length / SECOND), film.codec[0] ? film.codec : "-", film.title);
	return 0;
}

// A film has ended: what comes after it in its series, if that is wanted. NULL: back to the
// list. Nothing goes on by itself: whoever fell asleep wants to find the place again.
static const char *what_next(void) {
	shelf_fill();
	const film_t *next = shelf_next(shelf_of(note));
	while (next && next->note->look >= LOOK_LARGE)
		next = shelf_next(next);
	if (!next)
		return NULL;
	char name[240];
	shelf_name(next, T(T_EPISODE), T(T_SEASON), name);
	sonix_awake(false);
	sonix_menu_t menu = {.side = side, .title = T(T_NEXT), .count = 2, .text = {name, T(T_TO_LIST)}};
	return sonix_menu(&menu) ? NULL : next->note->path;
}

// One film, from where it was left. Returns the next one, if there is to be another.
static const char *play(const char *name) {
	char path[900];
	static int rate = -1; // of the sound, as it was opened for the first one
	snprintf(path, sizeof(path), "%s/%s", sonix_card(), name);
	film_trouble_t trouble = film_open(path, &film);
	if (rate < 0) {
		rate = trouble == FILM_FINE ? film.rate : 0;
		look = sonix_open(rate, CARD_MS);
		if (!look)
			exit(1);
		side = (int)sonix_setting("side", 1);
		side = side > 0 ? 1 : side < 0 ? -1 : 0;
		fill = sonix_setting("fill", 0);
		sonix_letters(&small, "0123456789:+-", 22, SONIX_BOLD);
		sonix_letters(&large, "0123456789:", 40, SONIX_BOLD);
	}
	film_rate(rate);
	// When the memory runs out something is ended without a word. A PSP's film is not
	// asked: it fits.
	if (trouble == FILM_FINE && film.width * film.height > 250000 && !film_fits())
		trouble = FILM_LARGE;
	if (trouble != FILM_FINE) {
		trouble_say(trouble);
		return NULL;
	}
	note = note_of(name);
	if (!note)
		note = note_new(name);
	own_subs = subs_open(path);
	frame = NULL;
	pressed = ON_NOTHING;
	down = dragging = false;
	layout();

	const long subs = sonix_setting("subs", 1);
	subs_set(own_subs && subs ? 1 : subs > 1 && film.texts ? 1 : 0);
	film_start(note && note->at > 5 ? note->at * SECOND : 0);
	run(true);
	bool on = true, seen = true, ended = false;
	int64_t second = -1, kept = sonix_now_us(), due = 0;
	while (on) {
		sonix_event_t event;
		switch (sonix_next(&event, dirty ? 0 : due > 0 ? (int)(due / 1000) : 0)) {
		case SONIX_TOUCH:
			on = touched(&event);
			break;
		case SONIX_KEY:
			if (event.key == SONIX_KEY_PLAY)
				run(!film_runs());
			else {
				jump(film_at() + (event.key == SONIX_KEY_NEXT ? JUMP : -JUMP), event.key == SONIX_KEY_NEXT ? 1 : -1);
				controls_show(true);
			}
			break;
		case SONIX_PAD:
			if (event.down & (SONIX_PAD_HOME | SONIX_PAD_SELECT))
				menu_open();
			else if (event.down & (SONIX_PAD_YES | SONIX_PAD_START))
				run(!film_runs());
			else if (event.down & (SONIX_PAD_LEFT | SONIX_PAD_RIGHT | SONIX_PAD_L | SONIX_PAD_R)) { // a minute by the shoulders
				const bool on_ward = event.down & (SONIX_PAD_RIGHT | SONIX_PAD_R);
				const int64_t far = event.down & (SONIX_PAD_L | SONIX_PAD_R) ? 6 * JUMP : JUMP;
				jump(film_at() + (on_ward ? far : -far), on_ward ? 1 : -1);
				controls_show(true);
			} else if (event.down & (SONIX_PAD_UP | SONIX_PAD_DOWN))
				controls_show(!controls);
			else if (event.down & SONIX_PAD_NO)
				on = false;
			break;
		case SONIX_MUTE:
			if (!event.key) // whoever has the sound now, the film waits
				run(false);
			break;
		case SONIX_HIDE:
			seen = false;
			pressed = ON_NOTHING;
			dragging = false;
			run(false);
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
		if (!on || !seen) {
			due = SECOND;
			continue;
		}
		const AVFrame *next = film_picture(&due);
		if (next) {
			static int shape[3]; // the last picture is gone by now
			if (next->width != shape[0] || next->height != shape[1] || next->format != shape[2])
				aimed = false;
			shape[0] = next->width, shape[1] = next->height, shape[2] = next->format;
			frame = next;
			dirty |= D_PICTURE;
		}
		const int64_t now = sonix_now_us(), at = film_at();
		if (controls && side && film_runs() && !pressed && !film_waits() && now > controls_until)
			controls_show(false);
		if ((controls || !side) && at / SECOND != second)
			dirty |= D_ALL;
		second = at / SECOND;
		const char *say = !subs_now ? "" : own_subs && subs_now == 1 ? subs_say(at) : film_says(at);
		if (strcmp(say, says_now)) {
			snprintf(says_now, sizeof(says_now), "%s", say);
			sonix_words_free(&w_says);
			if (say[0])
				sonix_words(&w_says, say, (side ? 28 : 22) + 3 * look->text_size, W - (side ? 140 : 60), 3, SONIX_BOLD | SONIX_CENTRE);
			dirty |= D_ALL;
		}
		if (dirty)
			draw(at);
		if (now - kept > KEEP_EVERY) {
			kept = now;
			note_put(false);
		}
		if (film_over()) {
			ended = true;
			on = false;
		}
		due = due > SECOND / 5 ? SECOND / 5 : due;
	}
	if (frame && !ended && note && film_at() > 5 * SECOND) {
		char last[900];
		int light;
		snprintf(last, sizeof(last), "%s/posters", sonix_data());
		mkdir(last, 0755);
		if (paint_poster(frame, POSTER, note_poster(note), &light))
			note->look = LOOK_FINE;
	}
	note_put(ended);
	const char *next = ended && rate ? what_next() : NULL;
	const film_work_t work = film_work();
	fprintf(stderr, "video: %dx%d, %d pictures decoded, %d left out, %d came too late, %d jumps, hurried up to %d, %d ahead\n", film.width, film.height, work.decoded, work.left_out, work.late, work.jumps, work.worst, work.kept);
	film_close();
	return next;
}

int main(int argc, char **argv) {
	if (argc > 3 && !strcmp(argv[1], "-look"))
		return look_into(argv[2], argv[3]);
	for (const char *name = argc > 1 ? argv[1] : ""; name;)
		name = play(name);
	return 0;
}
