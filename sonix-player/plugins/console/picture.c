// A console's picture as large as it is shown.
//
// All of it goes line by line of the panel, whichever way the player is held: lying, a
// line of the panel is a column of the picture. A line is made once in a buffer of its
// own and copied to where it is wanted, as often as it is.

#include <string.h>

#include "console.h"

#define LONGEST 800

// Which point of `from` a point of `to` shows, and how much of the next one there is in
// it, of 32: points are shared by how much of the place is whose.
typedef struct {
	int from, to;
	uint16_t at[LONGEST];
	uint8_t share[LONGEST];
} map_t;

static void map_make(map_t *map, int from, int to) {
	if (map->from == from && map->to == to)
		return;
	map->from = from;
	map->to = to;
	for (int i = 0; i < to; i++) {
		int at = i * from / to, over = (i + 1) * from - (at + 1) * to, share = over > 0 ? (over * 32 + from / 2) / from : 0;
		map->at[i] = (uint16_t)at;
		map->share[i] = (uint8_t)(at + 1 >= from || share < 0 ? 0 : share > 32 ? 32 : share);
	}
}

static inline uint32_t halves(uint32_t a, uint32_t b) { return ((a ^ b) >> 1 & 0x7bef7bef) + (a & b); } // of two points at once
static inline uint16_t shared(uint32_t a, uint32_t b, uint32_t of_b) {
	a = (a | a << 16) & 0x07e0f81f;
	b = (b | b << 16) & 0x07e0f81f;
	uint32_t sum = (a * (32 - of_b) + b * of_b) >> 5 & 0x07e0f81f;
	return (uint16_t)(sum | sum >> 16);
}

// One line of the picture, `step` points from one to the next, `map->to` points long.
static void line_make(uint16_t *out, const console_picture_t *from, int first, int step, const map_t *map) {
	static uint16_t plain[LONGEST];
	const uint16_t *colors = from->colors;
	const int count = map->from;
	if (map->to == 2 * count) {
		uint32_t *pair = (uint32_t *)(void *)out;
		if (colors)
			for (const uint8_t *at = (const uint8_t *)from->at + first, *end = at + count * step; at != end; at += step) {
				uint32_t p = colors[*at];
				*pair++ = p | p << 16;
			}
		else
			for (const uint16_t *at = (const uint16_t *)from->at + first, *end = at + count * step; at != end; at += step) {
				uint32_t p = *at;
				*pair++ = p | p << 16;
			}
		return;
	}
	uint16_t *to = map->to == count ? out : plain;
	if (colors)
		for (const uint8_t *at = (const uint8_t *)from->at + first, *end = at + count * step; at != end; at += step)
			*to++ = colors[*at];
	else
		for (const uint16_t *at = (const uint16_t *)from->at + first, *end = at + count * step; at != end; at += step)
			*to++ = *at;
	if (map->to == count)
		return;
	if (map->to * 2 == count * 3 && !(count & 1)) { // two become three
		for (const uint16_t *at = plain, *end = plain + count; at < end; at += 2, out += 3) {
			uint32_t a = at[0], b = at[1];
			out[0] = (uint16_t)a;
			out[1] = (uint16_t)halves(a, b);
			out[2] = (uint16_t)b;
		}
		return;
	}
	for (int i = 0; i < map->to; i++) {
		uint32_t a = plain[map->at[i]], share = map->share[i];
		out[i] = share && a != plain[map->at[i] + 1] ? shared(a, plain[map->at[i] + 1], share) : (uint16_t)a;
	}
}

// Darker by a quarter or by half, those points `mask` has.
static void line_dim(uint16_t *line, int count, int lines, uint32_t mask) {
	uint32_t *pair = (uint32_t *)(void *)line;
	for (int i = 0; i < (count + 1) / 2; i++) {
		uint32_t p = pair[i], q = p >> 1 & 0x7bef7bef;
		if (lines == 1)
			q += p >> 2 & 0x39e739e7;
		pair[i] = (p & ~mask) | (q & mask);
	}
}

void console_draw(const sonix_surface_t *on, int x, int y, int w, int h, const console_picture_t *from, int lines) {
	static map_t along, across;
	static uint32_t line[3][LONGEST / 2]; // two of the picture's, and what comes of them
	const bool lying = on->step_x != 1, back = lying && on->step_y < 0;
	const int many = lying ? w : h, length = lying ? h : w;
	int step = lying ? from->pitch : 1, first = 0;
	const int next = lying ? 1 : from->pitch, row = lying ? on->step_x : on->step_y;
	if (w > LONGEST || h > LONGEST || w > on->width || h > on->height || w <= 0 || h <= 0)
		return;
	map_make(&along, lying ? from->height : from->width, length);
	map_make(&across, lying ? from->width : from->height, many);
	uint16_t *to = on->at + x * on->step_x + y * on->step_y;
	if (back) { // from its other end
		first = (along.from - 1) * step;
		step = -step;
		to -= length - 1;
	}
	int held[2] = {-1, -1};
	const uint32_t mask = !lying ? 0xffffffff : back ? 0x0000ffff : 0xffff0000; // the gaps of a TV go along its lines
	for (int i = 0; i < many; i++, to += row) {
		const int at = across.at[i], share = across.share[i];
		for (int k = at; k <= at + (share > 0); k++)
			if (held[k & 1] != k) {
				line_make((uint16_t *)line[k & 1], from, first + k * next, step, &along);
				held[k & 1] = k;
			}
		const uint32_t *a = line[at & 1], *b = line[~at & 1], *made = a;
		if (share == 16) {
			made = line[2];
			for (int p = 0; p < (length + 1) / 2; p++)
				line[2][p] = halves(a[p], b[p]);
		} else if (share) {
			made = line[2];
			const uint16_t *one = (const uint16_t *)a, *other = (const uint16_t *)b;
			uint16_t *out = (uint16_t *)line[2];
			for (int p = 0; p < length; p++)
				out[p] = one[p] == other[p] ? one[p] : shared(one[p], other[p], (uint32_t)share);
		}
		if (lines && (lying || i & 1)) {
			if (made != line[2])
				memcpy(line[2], made, (size_t)length * 2);
			made = line[2];
			line_dim((uint16_t *)line[2], length, lines, mask);
		}
		memcpy(to, made, (size_t)length * 2);
	}
}
