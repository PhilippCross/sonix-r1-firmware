#include "paint.h"

#include <libavcodec/avcodec.h>
#include <libavutil/pixfmt.h>
#include <stdlib.h>
#include <string.h>

// ---------------------------------------------------------------------------
// colours
//
// The three parts of a point are added up in one word, ten bits each with 256 on top, so
// that one comparison tells whether any went past black or white; then they are cut to
// size, and otherwise only put together. They lie so that two of them get to where the
// panel wants them by one shift. The panel has 5, 6 and 5 bits: a pattern of two by two
// points, added before the rest is dropped, stands for what is between them.
//
// This goes over every point of every picture: a fifth of all there is to do for a film.
// ---------------------------------------------------------------------------

#define ONES (1u | 1u << 11 | 1u << 21) // blue, red, green
#define WITHIN (0x300u * ONES)
#define MIDDLE (0x100u * ONES)

// Each of 1024 bytes and at a multiple of that: the player's processor puts eight bits
// into the middle of an address by one instruction, and the address may stay as it is
// then, it is still in the same table.
static uint32_t of_y[4][256] __attribute__((aligned(1024))), of_u[256] __attribute__((aligned(1024))), of_v[256] __attribute__((aligned(1024)));
static int tables_for = -1;

#if defined(__mips_isa_rev) && __mips_isa_rev >= 2 && defined(__MIPSEL__)
#define PUT_BITS(to, from, at, count) __asm__("ins %0, %1, " #at ", " #count : "+r"(to) : "r"(from))
#define LOOK(table, i) \
	({ \
		PUT_BITS(table, (uint32_t)(i), 2, 8); \
		*table; \
	})
#else
#define PUT_BITS(to, from, at, count) ((to) = ((to) & ~(((1u << (count)) - 1) << (at))) | ((from) & ((1u << (count)) - 1)) << (at))
#define LOOK(table, i) table[i]
#endif

static void tables(const AVFrame *frame) {
	const bool full = frame->color_range == AVCOL_RANGE_JPEG || frame->format == AV_PIX_FMT_YUVJ420P || frame->format == AV_PIX_FMT_YUVJ422P;
	const bool hd = frame->colorspace == AVCOL_SPC_BT709 || (frame->colorspace == AVCOL_SPC_UNSPECIFIED && frame->height > 576);
	if (tables_for == (full | hd << 1))
		return;
	tables_for = full | hd << 1;
	const double light = full ? 1.0 : 255.0 / 219.0, tint = full ? 1.0 : 255.0 / 224.0;
	const double kr = hd ? 0.2126 : 0.299, kb = hd ? 0.0722 : 0.114, kg = 1 - kr - kb;
	static const int rough[4] = {0, 4, 6, 2}, fine[4] = {0, 2, 3, 1};
	for (int i = 0; i < 256; i++) {
		double y = light * (i - (full ? 0 : 16)), c = tint * (i - 128);
		int whole = y < 0 ? 0 : y > 255 ? 255 : (int)(y + 0.5);
		for (int d = 0; d < 4; d++)
			of_y[d][i] = MIDDLE + (uint32_t)(whole + rough[d]) * (1u | 1u << 11) + ((uint32_t)(whole + fine[d]) << 21);
		int r = (int)(2 * (1 - kr) * c), b = (int)(2 * (1 - kb) * c), gu = (int)(-2 * (1 - kb) * kb / kg * c), gv = (int)(-2 * (1 - kr) * kr / kg * c);
		b = b < -255 ? -255 : b;
		of_u[i] = (uint32_t)b + ((uint32_t)gu << 21); // they may be below nothing: the sum is not
		of_v[i] = ((uint32_t)r << 11) + ((uint32_t)gv << 21);
	}
}

// All parts at once: nothing but ones where 512 or more is reached, nothing at all where
// 256 is not.
static inline uint32_t cut(uint32_t sum) {
	const uint32_t over = sum >> 9 & ONES, enough = (sum >> 8 | sum >> 9) & ONES;
	return (sum | (over * 255)) & (enough * 255);
}

static inline uint32_t point(uint32_t sum) {
	if (__builtin_expect((sum & WITHIN) != MIDDLE, 0))
		sum = cut(sum);
	uint32_t out = sum >> 3 & 0xf81f;
	PUT_BITS(out, sum >> 23, 5, 6);
	return out;
}

// ---------------------------------------------------------------------------
// where every point of the panel comes from
// ---------------------------------------------------------------------------

#define PANEL 1024
#define SOURCE 1280
#define STRIP 16 // columns at once: a line of the cache of every line of the picture

// One point is that of the picture, or the mean of two that are next to each other.
typedef struct {
	uint16_t one[PANEL], two[PANEL];
	int count; // points of the panel
	int first, wide; // of the picture's, those that are used
	bool same, thirds; // as many as there were; five from three, as 800 from 480
} way_t;

static struct {
	int side, x, y; // the place on the panel
	bool back_along, back_across;
	way_t along, across; // the panel's lines, and from one to the next
	bool halved;		 // the picture has half as many lines of tint as of light
} aim;

static void way_make(way_t *way, int from, int size, int count) {
	way->first = from; // an even one
	way->wide = (size + 1) & ~1;
	way->count = count;
	way->same = size == count;
	way->thirds = size * 5 >= count * 3 - 4 && size * 5 <= count * 3 + 4;
	for (int i = 0; i < count; i++) {
		if (way->thirds) {
			static const uint8_t one[5] = {0, 0, 1, 1, 2}, two[5] = {0, 1, 1, 2, 2};
			way->one[i] = (uint16_t)(i / 5 * 3 + one[i % 5]);
			way->two[i] = (uint16_t)(i / 5 * 3 + two[i % 5]);
		} else {
			// In quarters of a point, from middle to middle.
			int at = (int)(((int64_t)(2 * i + 1) * size * 2) / count) - 2;
			at = at < 0 ? 0 : at;
			int whole = at / 4, part = at % 4;
			way->one[i] = (uint16_t)(whole + (part == 3));
			way->two[i] = (uint16_t)(whole + (part > 0));
		}
		const int last = way->wide - 1;
		if (way->one[i] > last)
			way->one[i] = (uint16_t)last;
		if (way->two[i] > last)
			way->two[i] = (uint16_t)last;
	}
}

bool paint_aim(const AVFrame *frame, int shown_width, int side, bool fill, paint_place_t box, paint_place_t *place) {
	const int format = frame->format;
	if ((format != AV_PIX_FMT_YUV420P && format != AV_PIX_FMT_YUVJ420P && format != AV_PIX_FMT_YUV422P && format != AV_PIX_FMT_YUVJ422P) || frame->width > SOURCE || frame->height > SOURCE)
		return false;
	double wide = shown_width > 0 ? shown_width : frame->width, high = frame->height;
	double by_w = box.w / wide, by_h = box.h / high, scale = fill == (by_w > by_h) ? by_w : by_h;
	int w = (int)(wide * scale + 0.01), h = (int)(high * scale + 0.01);
	// Within three points of the edge it is the edge.
	w = w > box.w - 3 && w < box.w ? box.w : w;
	h = h > box.h - 3 && h < box.h ? box.h : h;
	int from_x = 0, from_y = 0, size_x = frame->width, size_y = frame->height;
	if (w > box.w) {
		size_x = (int)((int64_t)frame->width * box.w / w);
		from_x = (frame->width - size_x) / 2 & ~1;
		w = box.w;
	}
	if (h > box.h) {
		size_y = (int)((int64_t)frame->height * box.h / h);
		from_y = (frame->height - size_y) / 2 & ~1;
		h = box.h;
	}
	w &= ~1;
	h = side ? h : h & ~1;
	*place = (paint_place_t){box.x + (box.w - w) / 2, box.y + (box.h - h) / 2, w, h};
	// The panel's lines begin at an even point: two are written at a time.
	const int width = sonix_look()->width, height = sonix_look()->height;
	aim.side = side;
	aim.halved = format == AV_PIX_FMT_YUV420P || format == AV_PIX_FMT_YUVJ420P;
	if (!side) {
		place->x &= ~1;
		aim.x = place->x;
		aim.y = place->y;
		way_make(&aim.along, from_x, size_x, w);
		way_make(&aim.across, from_y, size_y, h);
	} else {
		if (side > 0 ? (width - place->y - h) & 1 : place->y & 1)
			place->y--;
		aim.x = side > 0 ? width - place->y - h : place->y;
		aim.y = side > 0 ? place->x : height - place->x - w;
		way_make(&aim.along, from_y, size_y, h);
		way_make(&aim.across, from_x, size_x, w);
	}
	aim.back_along = side > 0;	// the panel's x goes up the picture
	aim.back_across = side < 0; // and its y from right to left
	return true;
}

// ---------------------------------------------------------------------------
// a piece of the picture
// ---------------------------------------------------------------------------

typedef uint32_t __attribute__((may_alias)) pair_t; // two points, the first one below

// Some lines or columns of the picture as lines of points, in the order of the panel.
static struct {
	uint16_t at[STRIP][SOURCE + 8] __attribute__((aligned(32)));
	int first, count; // by their number in `across`
} strip;

static void strip_columns(const AVFrame *frame, int first) {
	const int high = aim.along.wide, x0 = aim.across.first + first, left = frame->width - x0;
	const int columns = left < STRIP ? (left + 1) & ~1 : STRIP, step = aim.back_along ? -1 : 1, half = aim.halved ? 1 : 0;
	uint16_t *out = strip.at[0] + (aim.back_along ? high - 1 : 0);
	const ptrdiff_t row = sizeof(strip.at[0]) / 2;
	const uint32_t *y0 = of_y[0], *y1 = of_y[1], *y2 = of_y[2], *y3 = of_y[3], *tint_u = of_u, *tint_v = of_v;
	for (int y = 0; y < high; y += 2, out += 2 * step) {
		int line = aim.along.first + y;
		line = line > frame->height - 1 ? frame->height - 1 : line;
		const uint8_t *a = frame->data[0] + line * frame->linesize[0] + x0, *b = line + 1 < frame->height ? a + frame->linesize[0] : a;
		const uint8_t *u = frame->data[1] + (line >> half) * frame->linesize[1] + x0 / 2, *v = frame->data[2] + (line >> half) * frame->linesize[2] + x0 / 2;
		uint16_t *to = out;
		for (const uint8_t *end = a + columns; a != end; a += 2, b += 2, to += 2 * row) {
			const uint32_t tint = LOOK(tint_u, *u++) + LOOK(tint_v, *v++);
			to[0] = (uint16_t)point(LOOK(y0, a[0]) + tint);
			to[step] = (uint16_t)point(LOOK(y2, b[0]) + tint);
			to[row] = (uint16_t)point(LOOK(y1, a[1]) + tint);
			to[row + step] = (uint16_t)point(LOOK(y3, b[1]) + tint);
		}
	}
	strip.first = first;
	strip.count = columns;
}

static void strip_lines(const AVFrame *frame, int first) {
	int line = aim.across.first + first;
	const int half = aim.halved ? 1 : 0, wide = aim.along.wide, x0 = aim.along.first;
	const uint8_t *u = frame->data[1] + (line >> half) * frame->linesize[1] + x0 / 2, *v = frame->data[2] + (line >> half) * frame->linesize[2] + x0 / 2;
	for (int i = 0; i < 2; i++) {
		int at = line + i < frame->height ? line + i : frame->height - 1;
		const uint8_t *y = frame->data[0] + at * frame->linesize[0] + x0;
		const uint32_t *even = of_y[i ? 2 : 0], *odd = of_y[i ? 3 : 1], *tint_u = of_u, *tint_v = of_v;
		pair_t *to = (pair_t *)(void *)strip.at[i];
		for (int x = 0; x < wide; x += 2) {
			const uint32_t tint = LOOK(tint_u, u[x / 2]) + LOOK(tint_v, v[x / 2]);
			uint32_t two = point(LOOK(even, y[x]) + tint);
			PUT_BITS(two, point(LOOK(odd, y[x + 1]) + tint), 16, 16);
			to[x / 2] = two;
		}
	}
	strip.first = first;
	strip.count = 2;
}

static const uint16_t *source(const AVFrame *frame, int which) {
	if (which < strip.first || which >= strip.first + strip.count) {
		if (aim.side)
			strip_columns(frame, which & ~(STRIP - 1));
		else
			strip_lines(frame, which & ~1);
	}
	return strip.at[which - strip.first];
}

// ---------------------------------------------------------------------------
// to its size
// ---------------------------------------------------------------------------

// The mean of two points, or of two pairs. One rounds down and the other up: a picture is
// put through both, once along and once across, and gets no darker by it.
static inline uint32_t mean_down(uint32_t a, uint32_t b) { return (a & b) + (((a ^ b) & 0xf7def7deu) >> 1); }
static inline uint32_t mean_up(uint32_t a, uint32_t b) { return (a | b) - (((a ^ b) & 0xf7def7deu) >> 1); }

static void stretch(const uint16_t *from, uint16_t *to) {
	const way_t *way = &aim.along;
	const int count = way->count;
	if (way->same) {
		memcpy(to, from, (size_t)count * 2);
		return;
	}
	int i = 0;
	if (way->thirds) {
		// Turned back to front the points lie the other way round, and three make five
		// from that end just as well. Six and ten at a time first, by pairs.
		const pair_t *in = (const pair_t *)(const void *)from;
		pair_t *out = (pair_t *)(void *)to;
		for (; i + 10 <= count && i / 5 * 3 + 6 <= way->wide; i += 10, in += 3, out += 5) {
			const uint32_t ab = in[0], cd = in[1], ef = in[2], b = ab >> 16, e = ef << 16;
			const uint32_t one = mean_up(ab, b | cd << 16), two = mean_up(cd >> 16 | e, ef);
			uint32_t first = ab, second = one, last = ef;
			PUT_BITS(first, one, 16, 16);
			PUT_BITS(second, b, 0, 16);
			PUT_BITS(last, two >> 16, 0, 16);
			out[0] = first;
			out[1] = second;
			out[2] = cd;
			out[3] = (two & 0xffff) | e;
			out[4] = last;
		}
		from = (const uint16_t *)in;
		to = (uint16_t *)out;
		for (; i + 5 <= count && i / 5 * 3 + 3 <= way->wide; i += 5, from += 3, to += 5) {
			uint32_t a = from[0], b = from[1], c = from[2];
			to[0] = (uint16_t)a;
			to[1] = (uint16_t)mean_up(a, b);
			to[2] = (uint16_t)b;
			to[3] = (uint16_t)mean_up(b, c);
			to[4] = (uint16_t)c;
		}
		from -= i / 5 * 3;
		to -= i;
	}
	for (; i < count; i++)
		to[i] = (uint16_t)mean_up(from[way->one[i]], from[way->two[i]]);
}

void paint_picture(const sonix_surface_t *panel, const AVFrame *frame) {
	static uint16_t spare[2][PANEL] __attribute__((aligned(4)));
	const way_t *way = &aim.across;
	const int width = aim.along.count, last = way->count - 1;
	struct {
		int of;
		const uint16_t *at;
	} have[2] = {{-1, NULL}, {-1, NULL}};
	int turn = 0;
	tables(frame);
	strip.count = 0;
	for (int i = 0; i <= last; i++) {
		// The panel's lines go down; the picture's columns may come from the right.
		const int now = aim.back_across ? last - i : i, next = aim.back_across ? now - 1 : now + 1;
		uint16_t *line = panel->at + (aim.y + i) * panel->step_y + aim.x;
		const uint16_t *part[2];
		for (int k = 0; k < 2; k++) {
			const int which = k ? way->two[now] : way->one[now];
			if (have[0].of != which && have[1].of != which) {
				const int other = k ? way->one[now] : way->two[now], slot = have[0].of == other ? 1 : have[1].of == other ? 0 : turn;
				// Straight to where it stays by itself, now or in the next line.
				uint16_t *to = spare[slot];
				if (way->one[now] == way->two[now])
					to = line;
				else if (i < last && way->one[next] == which && way->two[next] == which)
					to = line + panel->step_y;
				stretch(source(frame, which), to);
				have[slot].of = which;
				have[slot].at = to;
				turn = !slot;
			}
			part[k] = have[0].of == which ? have[0].at : have[1].at;
		}
		if (part[0] == part[1]) {
			if (part[0] != line)
				memcpy(line, part[0], (size_t)width * 2);
			continue;
		}
		const pair_t *a = (const pair_t *)(const void *)part[0], *b = (const pair_t *)(const void *)part[1];
		pair_t *to = (pair_t *)(void *)line;
		int k = 0;
		for (const pair_t *end = a + (width / 2 & ~3); a != end; a += 4, b += 4, to += 4, k += 8) {
			const uint32_t a0 = a[0], b0 = b[0], a1 = a[1], b1 = b[1], a2 = a[2], b2 = b[2], a3 = a[3], b3 = b[3];
			to[0] = mean_down(a0, b0);
			to[1] = mean_down(a1, b1);
			to[2] = mean_down(a2, b2);
			to[3] = mean_down(a3, b3);
		}
		for (; k < width; k++)
			line[k] = (uint16_t)mean_down(part[0][k], part[1][k]);
	}
}

// ---------------------------------------------------------------------------
// a poster
// ---------------------------------------------------------------------------

static void shrink(const uint8_t *from, int pitch, int size, uint8_t *to, int to_pitch, int count) {
	for (int y = 0; y < count; y++)
		for (int x = 0; x < count; x++) {
			int x1 = x * size / count, x2 = (x + 1) * size / count, y1 = y * size / count, y2 = (y + 1) * size / count;
			unsigned sum = 0, many = 0;
			for (int j = y1; j < (y2 > y1 ? y2 : y1 + 1); j++)
				for (int i = x1; i < (x2 > x1 ? x2 : x1 + 1); i++, many++)
					sum += from[j * pitch + i];
			to[y * to_pitch + x] = (uint8_t)((sum + many / 2) / many);
		}
}

bool paint_poster(const AVFrame *frame, int size, const char *path, int *light) {
	const int side = (frame->width < frame->height ? frame->width : frame->height) & ~3, x = (frame->width - side) / 2 & ~1, y = (frame->height - side) / 2 & ~1;
	const bool halved = frame->format == AV_PIX_FMT_YUV420P || frame->format == AV_PIX_FMT_YUVJ420P;
	const bool full = frame->color_range == AVCOL_RANGE_JPEG || frame->format == AV_PIX_FMT_YUVJ420P;
	if (!halved || side < 16)
		return false;
	bool well = false;
	AVFrame *small = av_frame_alloc();
	AVPacket *packet = av_packet_alloc();
	const AVCodec *codec = avcodec_find_encoder(AV_CODEC_ID_MJPEG);
	AVCodecContext *made = codec ? avcodec_alloc_context3(codec) : NULL;
	if (small && packet && made) {
		small->format = AV_PIX_FMT_YUVJ420P;
		small->width = small->height = made->width = made->height = size & ~1;
		small->color_range = made->color_range = AVCOL_RANGE_JPEG;
		made->pix_fmt = AV_PIX_FMT_YUVJ420P;
		made->time_base = (AVRational){1, 25};
		made->flags |= AV_CODEC_FLAG_QSCALE;
		made->global_quality = small->quality = 4 * FF_QP2LAMBDA;
		if (avcodec_open2(made, codec, NULL) >= 0 && av_frame_get_buffer(small, 0) >= 0) {
			shrink(frame->data[0] + y * frame->linesize[0] + x, frame->linesize[0], side, small->data[0], small->linesize[0], size & ~1);
			for (int i = 1; i < 3; i++)
				shrink(frame->data[i] + y / 2 * frame->linesize[i] + x / 2, frame->linesize[i], side / 2, small->data[i], small->linesize[i], size / 2);
			unsigned long sum = 0;
			for (int j = 0; j < small->height; j++)
				for (int i = 0; i < small->width; i++) {
					uint8_t *at = &small->data[0][j * small->linesize[0] + i];
					int is = full ? *at : (*at - 16) * 255 / 219;
					*at = (uint8_t)(is < 0 ? 0 : is > 255 ? 255 : is);
					sum += *at;
				}
			for (int k = 1; k < 3 && !full; k++)
				for (int j = 0; j < small->height / 2; j++)
					for (int i = 0; i < small->width / 2; i++) {
						uint8_t *at = &small->data[k][j * small->linesize[k] + i];
						int is = (*at - 128) * 255 / 224 + 128;
						*at = (uint8_t)(is < 0 ? 0 : is > 255 ? 255 : is);
					}
			*light = (int)(sum / (unsigned long)(small->width * small->height));
			if (avcodec_send_frame(made, small) >= 0 && avcodec_send_frame(made, NULL) >= 0 && avcodec_receive_packet(made, packet) >= 0)
				well = sonix_write(path, packet->data, (size_t)packet->size);
		}
	}
	avcodec_free_context(&made);
	av_packet_free(&packet);
	av_frame_free(&small);
	return well;
}
