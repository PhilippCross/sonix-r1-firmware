// What plugins/video/ffmpeg-r1.patch puts into ffmpeg, held against ffmpeg's own plain C:
// the same bits, and nothing written beside. Made-up pictures, some of them all black and
// white, some nearly even; every place between points, size and weight. The plain C comes
// from an ffmpeg built without the patch; plugins/video/README.md tells how.
#include "config.h"
#include "libavcodec/h264_parse.h"
#include "libavcodec/mips/h264_words.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PITCH 64
#define BYTES (PITCH * 48)
#define AT (8 * PITCH + 16)

static uint8_t from[BYTES] __attribute__((aligned(16))), one[BYTES] __attribute__((aligned(16))), two[BYTES] __attribute__((aligned(16))), was[BYTES];
static int kind, wrong;
static long runs;

static void fill(uint8_t *at) {
	for (int i = 0; i < BYTES; i++) {
		const int r = rand();
		at[i] = (uint8_t)(kind == 0 ? r : kind == 1 ? (r & 64 ? 255 : 0) : kind == 2 ? 120 + r % 16 : r & 7 ? 250 + r % 6 : r % 5);
	}
}

static void same(const char *what, int a, int b, int c) {
	runs++;
	if (memcmp(one, two, BYTES) && wrong++ < 20)
		printf("%s %d %d %d differs, picture of kind %d\n", what, a, b, c, kind);
}

// The last of them draws at `to`, by the functions of `c`: the plain ones into one, the new into two.
#define BOTH_WAYS(plain, words, name, a, b, d, ...) \
	do { \
		memcpy(one, was, BYTES); \
		memcpy(two, was, BYTES); \
		for (int turn = 0; turn < 2; turn++) { \
			uint8_t *const to = (turn ? two : one) + AT; \
			const __typeof__(plain) *const c = turn ? &(words) : &(plain); \
			__VA_ARGS__; \
		} \
		same(name, a, b, d); \
	} while (0)

static H264QpelContext luma[2];
static H264ChromaContext tint[2];
static H264DSPContext rest[2];

static void moved(void) {
	const uint8_t *at = from + AT + rand() % 8;
	for (int size = 0; size < 3; size++)
		for (int place = 0; place < 16; place++) {
			BOTH_WAYS(luma[0], luma[1], "luma", size, place, 0, c->put_h264_qpel_pixels_tab[size][place](to, at, PITCH));
			BOTH_WAYS(luma[0], luma[1], "luma, mean", size, place, 0, c->avg_h264_qpel_pixels_tab[size][place](to, at, PITCH));
		}
	for (int size = 0; size < 2; size++)
		for (int place = 0; place < 64; place += 1 + rand() % 9) {
			const int x = place & 7, y = place >> 3, rows = 2 << rand() % 3;
			BOTH_WAYS(tint[0], tint[1], "chroma", size, x, y, c->put_h264_chroma_pixels_tab[size](to, at, PITCH, rows, x, y));
			BOTH_WAYS(tint[0], tint[1], "chroma, mean", size, x, y, c->avg_h264_chroma_pixels_tab[size](to, at, PITCH, rows, x, y));
		}
}

static void weighed(void) {
	uint8_t *other = from + AT;
	for (int size = 0; size < 3; size++)
		for (int i = 0; i < 6; i++) {
			// Anything a stream may say, what they usually say, and something between.
			const int usual = i & 1, near = i == 4, shift = usual || near ? 5 : rand() & 7, rows = 2 << rand() % 4;
			const int a = usual ? rand() % 65 : near ? 20 + rand() % 24 : rand() % 256 - 128, b = usual ? 64 - a : rand() % 256 - 128;
			const int more = usual ? 0 : near ? rand() % 9 - 4 : rand() % 256 - 128;
			BOTH_WAYS(rest[0], rest[1], "weight", size, a, more, c->weight_h264_pixels_tab[size](to, PITCH, rows, shift, a, more));
			BOTH_WAYS(rest[0], rest[1], "two weights", a, b, more, c->biweight_h264_pixels_tab[size](to, other, PITCH, rows, shift, a, b, more));
		}
}

static void added(int range) {
	static int16_t made[16 * 48] __attribute__((aligned(16))), left[2][16 * 48] __attribute__((aligned(16)));
	uint8_t counts[15 * 8] = {0};
	int places[48];
	memset(made, 0, sizeof(made));
	for (int i = 0; i < 48; i++) {
		const int many = rand() & 1 ? 1 : rand() % 17;
		for (int k = 0; k < many; k++)
			made[i * 16 + (many == 1 ? 0 : rand() & 15)] = (int16_t)(rand() % range - range / 2);
		counts[scan8[i]] = (uint8_t)(many == 1 ? rand() & 1 : many);
		places[i] = (i & 3) * 4 + (i >> 2 & 3) * 4 * PITCH;
	}
#define ADDED(name, call) \
	do { \
		BOTH_WAYS(rest[0], rest[1], name, 0, 0, 0, int16_t *block = memcpy(left[turn], made, sizeof(made)); uint8_t *planes[2] = {to, to + 16}; call; (void)planes); \
		if (memcmp(left[0], left[1], sizeof(made)) && wrong++ < 20) \
			printf("%s leaves something else in the block\n", name); \
	} while (0)
	ADDED("block", c->h264_idct_add(to, block, PITCH));
	ADDED("block of one", c->h264_idct_dc_add(to, block, PITCH));
	ADDED("sixteen", c->h264_idct_add16(to, places, block, PITCH, counts));
	ADDED("sixteen, inside", c->h264_idct_add16intra(to, places, block, PITCH, counts));
	ADDED("chroma's", c->h264_idct_add8(planes, places, block, PITCH, counts));
}

int main(void) {
	ff_h264qpel_init(&luma[0], 8);
	ff_h264chroma_init(&tint[0], 8);
	ff_h264dsp_init(&rest[0], 8, 1);
	luma[1] = luma[0], tint[1] = tint[0], rest[1] = rest[0];
	ff_h264_words_qpel(&luma[1]);
	ff_h264_words_chroma(&tint[1]);
	ff_h264_words_dsp(&rest[1], 1);
	if (luma[0].put_h264_qpel_pixels_tab[0][0] == luma[1].put_h264_qpel_pixels_tab[0][0]) {
		printf("this ffmpeg has the patch in it: there is nothing to compare with\n");
		return 2;
	}
	for (int i = 0; i < 4000; i++) {
		kind = i & 3;
		fill(from);
		fill(was);
		moved();
		weighed();
		added(i & 4 ? 3600 : i & 8 ? 1500 : 200); // as large as a stream that keeps to the standard makes them
	}
	printf("%ld times, %d wrong\n", runs, wrong);
	return wrong != 0;
}
