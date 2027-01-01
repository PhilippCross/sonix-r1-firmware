#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "sonix.h"

uint16_t sonix_mix(uint16_t a, uint16_t b, int of_b) {
	// The three parts of each apart from one another in 32 bits, so that all are mixed
	// by one multiplication.
	uint32_t part = (uint32_t)(of_b + 4) >> 3;
	uint32_t x = (a | (uint32_t)a << 16) & 0x07e0f81fu, y = (b | (uint32_t)b << 16) & 0x07e0f81fu;
	uint32_t mixed = (x + (((y - x) * part + 0x02008010u) >> 5)) & 0x07e0f81fu; // to the nearest
	return (uint16_t)(mixed | mixed >> 16);
}

static bool cut(const sonix_surface_t *on, int *x, int *y, int *w, int *h) {
	int x2 = *x + *w < on->width ? *x + *w : on->width, y2 = *y + *h < on->height ? *y + *h : on->height;
	*x = *x > 0 ? *x : 0;
	*y = *y > 0 ? *y : 0;
	*w = x2 - *x;
	*h = y2 - *y;
	return *w > 0 && *h > 0;
}

void sonix_fill(const sonix_surface_t *on, int x, int y, int w, int h, uint16_t color) {
	if (!cut(on, &x, &y, &w, &h))
		return;
	// Along the rows of the memory, whichever way the surface is turned.
	int along = on->step_x, across = on->step_y;
	uint16_t *at = on->at + x * on->step_x + y * on->step_y;
	if (along != 1 && along != -1) {
		int swap = along;
		along = across, across = swap;
		swap = w, w = h, h = swap;
	}
	if (along < 0)
		at -= w - 1;
	for (int row = 0; row < h; row++, at += across)
		for (int i = 0; i < w; i++)
			at[i] = color;
}

void sonix_shade(const sonix_surface_t *on, int x, int y, int w, int h, int opa) {
	if (!cut(on, &x, &y, &w, &h))
		return;
	uint32_t keep = (uint32_t)(255 - opa + 4) >> 3;
	for (int row = 0; row < h; row++) {
		uint16_t *at = on->at + x * on->step_x + (y + row) * on->step_y;
		for (int i = 0; i < w; i++, at += on->step_x) {
			uint32_t p = ((*at | (uint32_t)*at << 16) & 0x07e0f81fu) * keep >> 5 & 0x07e0f81fu;
			*at = (uint16_t)(p | p >> 16);
		}
	}
}

void sonix_round(const sonix_surface_t *on, int x, int y, int w, int h, int radius, uint16_t color, int opa) {
	int most = (w < h ? w : h) / 2, x0 = x, y0 = y, all_w = w, all_h = h;
	radius = radius > most ? most : radius;
	if (!cut(on, &x, &y, &w, &h))
		return;
	for (int row = y; row < y + h; row++) {
		// How far this row is into the round part at the top or the bottom.
		int from_top = row - y0, from_bottom = y0 + all_h - 1 - row, edge = from_top < from_bottom ? from_top : from_bottom;
		int inset = edge < radius ? radius : 0;
		uint16_t *line = on->at + row * on->step_y;
		if (opa == 255 && x0 + inset < x0 + all_w - inset)
			sonix_fill(on, x0 + inset, row, all_w - 2 * inset, 1, color);
		else
			for (int i = x0 + inset; i < x0 + all_w - inset; i++)
				if (i >= x && i < x + w)
					line[i * on->step_x] = sonix_mix(line[i * on->step_x], color, opa);
		if (!inset)
			continue;
		float dy = (float)radius - (float)edge - 0.5f;
		for (int i = 0; i < radius; i++) {
			float dx = (float)radius - (float)i - 0.5f, over = (float)radius + 0.5f - sqrtf(dx * dx + dy * dy);
			int cover = over <= 0 ? 0 : over >= 1 ? opa : (int)(over * (float)opa);
			if (!cover)
				continue;
			int both[2] = {x0 + i, x0 + all_w - 1 - i};
			for (int side = 0; side < 2; side++)
				if (both[side] >= x && both[side] < x + w) {
					uint16_t *at = line + both[side] * on->step_x;
					*at = cover == 255 ? color : sonix_mix(*at, color, cover);
				}
		}
	}
}

void sonix_shape(const sonix_surface_t *on, const float (*points)[2], int count, uint16_t color) {
	float x1 = points[0][0], y1 = points[0][1], x2 = x1, y2 = y1;
	for (int i = 1; i < count; i++) {
		x1 = points[i][0] < x1 ? points[i][0] : x1, x2 = points[i][0] > x2 ? points[i][0] : x2;
		y1 = points[i][1] < y1 ? points[i][1] : y1, y2 = points[i][1] > y2 ? points[i][1] : y2;
	}
	int x = (int)x1, y = (int)y1, w = (int)x2 + 1 - x, h = (int)y2 + 1 - y;
	if (!cut(on, &x, &y, &w, &h))
		return;
	for (int row = y; row < y + h; row++)
		for (int i = x; i < x + w; i++) {
			int inside = 0; // of 16 places in the point
			for (int s = 0; s < 16; s++) {
				float px = (float)i + ((float)(s & 3) + 0.5f) / 4, py = (float)row + ((float)(s >> 2) + 0.5f) / 4;
				bool in = false;
				for (int a = 0, b = count - 1; a < count; b = a++)
					if ((points[a][1] > py) != (points[b][1] > py) && px < (points[b][0] - points[a][0]) * (py - points[a][1]) / (points[b][1] - points[a][1]) + points[a][0])
						in = !in;
				inside += in;
			}
			if (inside) {
				uint16_t *at = on->at + i * on->step_x + row * on->step_y;
				*at = sonix_mix(*at, color, inside * 255 / 16);
			}
		}
}

void sonix_words_draw(const sonix_surface_t *on, const sonix_words_t *words, int x, int y, uint16_t color) {
	int left = x, top = y, w = words->width, h = words->height;
	if (!words->at || !cut(on, &x, &y, &w, &h))
		return;
	for (int row = 0; row < h; row++) {
		const uint8_t *from = words->at + (size_t)(y - top + row) * (size_t)words->width + (x - left);
		uint16_t *at = on->at + x * on->step_x + (y + row) * on->step_y;
		for (int i = 0; i < w; i++, at += on->step_x)
			if (from[i])
				*at = from[i] == 255 ? color : sonix_mix(*at, color, from[i]);
	}
}

void sonix_letters(sonix_letters_t *out, const char *of, int size, int flags) {
	snprintf(out->of, sizeof(out->of), "%s", of);
	const size_t count = strlen(out->of);
	char two[3] = {out->of[0], out->of[0], 0};
	sonix_words_t pair = {0};
	for (size_t i = 0; i < count; i++)
		sonix_words(&out->at[i], (char[2]){out->of[i], 0}, size, 4 * size, 1, flags);
	// Twice the same letter is wider than one by what there is from one to the next.
	out->air = sonix_words(&pair, two, size, 8 * size, 1, flags) ? 2 * out->at[0].width - pair.width : 0;
	sonix_words_free(&pair);
	out->height = out->at[0].height;
	for (size_t i = 0; i < count; i++)
		out->step[i] = out->at[i].width - out->air;
}

static int letter_of(const sonix_letters_t *letters, char letter) {
	const char *at = strchr(letters->of, letter);
	return at && letter ? (int)(at - letters->of) : -1;
}

int sonix_letters_width(const sonix_letters_t *letters, const char *text) {
	int width = 0;
	for (; *text; text++)
		width += letter_of(letters, *text) >= 0 ? letters->step[letter_of(letters, *text)] : 0;
	return width;
}

void sonix_letters_draw(const sonix_surface_t *on, const sonix_letters_t *letters, const char *text, int x, int y, uint16_t color) {
	x -= letters->air / 2;
	for (; *text; text++) {
		int which = letter_of(letters, *text);
		if (which < 0)
			continue;
		sonix_words_draw(on, &letters->at[which], x, y, color);
		x += letters->step[which];
	}
}

// ---------------------------------------------------------------------------
// the menu
// ---------------------------------------------------------------------------

#define LINE_H 76
#define LINE_GAP 10
#define PAD 16

// What the menus lie on, dimmed: one that comes after another covers other places.
static uint16_t *behind;

int sonix_menu(sonix_menu_t *menu) {
	const sonix_look_t *look = sonix_look();
	int count = menu->count < SONIX_MENU_LINES ? menu->count : SONIX_MENU_LINES;
	int all_w = menu->side ? look->height : look->width, all_h = menu->side ? look->width : look->height;
	sonix_words_t title = {0}, text[SONIX_MENU_LINES] = {0}, value[SONIX_MENU_LINES] = {0};
	bool valued = false;
	for (int i = 0; i < count; i++)
		valued = valued || menu->value[i];
	int width = valued ? 440 : 360, head = 0, line_h = LINE_H, inner = width - 2 * PAD - 40;
	if (menu->title && sonix_words(&title, menu->title, 24, inner, 1, SONIX_BOLD))
		head = title.height + LINE_GAP + 6;
	while (line_h > 48 && head + 2 * PAD + count * (line_h + LINE_GAP) > all_h)
		line_h -= 4;
	for (int i = 0; i < count; i++) {
		if (menu->value[i])
			sonix_words(&value[i], menu->value[i], 20, inner / 2, 1, 0);
		sonix_words(&text[i], menu->text[i], valued ? 22 : 24, inner - (value[i].at ? value[i].width + 12 : 0), line_h > 60 ? 2 : 1, 0);
	}
	int height = head + 2 * PAD + count * line_h + (count - 1) * LINE_GAP;
	int x = (all_w - width) / 2, y = (all_h - height) / 2, lines_y = y + PAD + head;

	int pressed = -1, chosen = -2;
	menu->at = menu->at < 0 || menu->at >= count ? 0 : menu->at;
	if (sonix_by_pad())
		pressed = menu->at;
	bool draw = true, first = true;
	bool armed = !sonix_fingers(); // the finger that opened it has left
	bool outside = false, finger = false;
	uint16_t line_color = sonix_mix(look->surface, look->background, 40), held_color = sonix_mix(look->surface, look->accent, 90);
	while (chosen == -2) {
		if (draw) {
			draw = false;
			sonix_surface_t standing = sonix_begin(NULL), on = sonix_turned(standing, menu->side);
			size_t all = (size_t)standing.width * (size_t)standing.height * 2;
			if (first && !menu->shown) {
				sonix_shade(&standing, 0, 0, standing.width, standing.height, 150);
				if (behind || (behind = malloc(all)))
					memcpy(behind, standing.at, all);
			} else if (first && behind)
				memcpy(standing.at, behind, all);
			sonix_round(&on, x, y, width, height, 18, look->background, 255);
			sonix_words_draw(&on, &title, x + PAD + 20, y + PAD, look->text);
			for (int i = 0; i < count; i++) {
				int at = lines_y + i * (line_h + LINE_GAP);
				sonix_round(&on, x + PAD, at, width - 2 * PAD, line_h, 12, i == pressed ? held_color : line_color, 255);
				int left = valued ? x + PAD + 20 : x + (width - text[i].width) / 2;
				sonix_words_draw(&on, &text[i], left, at + (line_h - text[i].height) / 2, look->text);
				sonix_words_draw(&on, &value[i], x + width - PAD - 20 - value[i].width, at + (line_h - value[i].height) / 2, look->dim);
			}
			// The one before may have been taller.
			sonix_show(first ? (sonix_area_t){0, 0, standing.width, standing.height} : sonix_turned_area((sonix_area_t){x, y, width, height}, menu->side));
			first = false;
			menu->shown = true;
		}
		sonix_event_t event;
		switch (sonix_next(&event, 1000)) {
		case SONIX_TOUCH: {
			if (!event.count) {
				if (finger && pressed >= 0)
					chosen = pressed;
				else if (finger && outside)
					chosen = -1;
				armed = true;
				finger = false;
				break;
			}
			if (!armed)
				break;
			finger = true;
			sonix_finger_t at = event.at[0];
			sonix_turned_finger(&at, menu->side);
			int now = -1;
			for (int i = 0; i < count; i++) {
				int top = lines_y + i * (line_h + LINE_GAP);
				if (at.x >= x && at.x < x + width && at.y >= top - LINE_GAP / 2 && at.y < top + line_h + LINE_GAP / 2)
					now = i;
			}
			outside = at.x < x || at.x >= x + width || at.y < y || at.y >= y + height;
			draw = now != pressed;
			pressed = now;
			break;
		}
		case SONIX_PAD:
			if (!event.down)
				break;
			// The first press only says where one is, when that was not to be seen.
			if (pressed >= 0 && event.down & (SONIX_PAD_UP | SONIX_PAD_DOWN))
				menu->at = (pressed + (event.down & SONIX_PAD_UP ? count - 1 : 1)) % count;
			else if (pressed >= 0 && event.down & SONIX_PAD_YES)
				chosen = pressed;
			else if (event.down & (SONIX_PAD_NO | SONIX_PAD_HOME | SONIX_PAD_START))
				chosen = -1;
			draw = pressed != menu->at;
			pressed = menu->at;
			break;
		case SONIX_QUIT:
			chosen = -1;
			break;
		default:
			break;
		}
	}
	if (chosen >= 0)
		menu->at = chosen;
	sonix_words_free(&title);
	for (int i = 0; i < count; i++) {
		sonix_words_free(&text[i]);
		sonix_words_free(&value[i]);
	}
	return chosen;
}
