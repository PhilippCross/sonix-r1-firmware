#include "sx_glyph.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "lvgl/src/draw/sw/lv_draw_sw.h"

typedef struct sized {
	struct sized *next;
	const lv_image_dsc_t *glyph;
	lv_image_dsc_t dsc;
	uint8_t pixels[];
} sized_t;

// Some twenty of them, 400 to 1000 bytes each.
static sized_t *made;

// `from` drawn into `pixels` at `side` by the code that draws a scaled picture on the
// screen, so it looks as that one did.
static void draw_sized(const lv_image_dsc_t *from, int side, int pixel_bytes, lv_image_dsc_t *out, uint8_t *pixels) {
	lv_draw_image_dsc_t how;
	lv_draw_image_dsc_init(&how);
	how.scale_x = side * LV_SCALE_NONE / from->header.w;
	how.scale_y = side * LV_SCALE_NONE / from->header.h;
	how.antialias = 1;
	lv_area_t all = {0, 0, side - 1, side - 1};
	int stride = from->header.stride ? from->header.stride : from->header.w * pixel_bytes;
	lv_draw_sw_transform(&all, from->data, from->header.w, from->header.h, stride, &how, NULL, from->header.cf, pixels);
	memset(out, 0, sizeof(*out));
	out->header.magic = LV_IMAGE_HEADER_MAGIC;
	out->header.cf = from->header.cf;
	out->header.w = (uint32_t)side;
	out->header.h = (uint32_t)side;
	out->header.stride = (uint32_t)(side * pixel_bytes);
	out->data_size = (uint32_t)(side * side * pixel_bytes);
	out->data = pixels;
}

bool sx_picture_shrunk(const lv_image_dsc_t *picture, int side, lv_image_dsc_t *out) {
	if (!picture || !picture->data || side <= 0 || picture->header.cf != LV_COLOR_FORMAT_RGB565 || picture->header.w != picture->header.h || (int)picture->header.w <= side) {
		return false;
	}
	size_t area = (size_t)side * (size_t)side;
	uint8_t *pixels = malloc(area * 3); // LVGL puts an alpha behind the picture
	if (!pixels) {
		return false;
	}
	draw_sized(picture, side, 2, out, pixels);
	uint8_t *exact = realloc(pixels, area * 2);
	if (exact) {
		out->data = exact;
	}
	return true;
}

const lv_image_dsc_t *sx_glyph_sized(const lv_image_dsc_t *glyph, int side) {
	if (!glyph || side <= 0 || glyph->header.cf != LV_COLOR_FORMAT_A8 || !glyph->data || !glyph->header.w || !glyph->header.h || (glyph->header.w == side && glyph->header.h == side)) {
		return glyph;
	}
	for (sized_t *s = made; s; s = s->next) {
		if (s->glyph == glyph && s->dsc.header.w == side) {
			return &s->dsc;
		}
	}
	sized_t *s = calloc(1, sizeof(*s) + (size_t)side * (size_t)side);
	if (!s) {
		return glyph;
	}
	draw_sized(glyph, side, 1, &s->dsc, s->pixels);
	s->glyph = glyph;
	s->next = made;
	made = s;
	return &s->dsc;
}
