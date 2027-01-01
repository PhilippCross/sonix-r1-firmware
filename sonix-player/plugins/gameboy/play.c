// The Game Boy's machine for console.c: the core, and its picture three times larger.

#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "gbcore.h"
#include "settings.h"

#define STATE 1
#define CONSOLE_W (3 * GB_WIDTH)

static gb_core_t *core;
static char saves[700];
static long shader;
static uint16_t picture[2][GB_FRAME_MAX_PIXELS];
static int now; // which of them is the last one

static const uint8_t PALETTE[5][4][3] = {
	{{0x9b, 0xbc, 0x0f}, {0x8b, 0xac, 0x0f}, {0x30, 0x62, 0x30}, {0x0f, 0x38, 0x0f}}, // the first one's green
	{{0xf5, 0xfa, 0xef}, {0x86, 0xc2, 0x70}, {0x2f, 0x69, 0x57}, {0x0b, 0x19, 0x20}},
	{{0xff, 0xff, 0xff}, {0xb6, 0xb6, 0xb6}, {0x67, 0x67, 0x67}, {0x00, 0x00, 0x00}},
	{{0xff, 0xf6, 0xd3}, {0xf9, 0xa8, 0x75}, {0xeb, 0x6b, 0x6f}, {0x7c, 0x3f, 0x58}},
	{{0xe0, 0xf8, 0xd0}, {0x88, 0xc0, 0x70}, {0x34, 0x68, 0x56}, {0x08, 0x18, 0x20}},
};

static void settings_apply(void) {
	gb_core_set_dmg_palette(core, PALETTE[chosen(S_PALETTE)]);
	gb_core_set_color_correction(core, chosen(S_CORRECTION) != 0);
	shader = chosen(S_SHADER);
}

// Every point is three by three, nothing in between: two of them are three whole
// words, which is what this processor writes fastest. The grids darken the third column
// and the third row, as the gaps between the cells of the real panels do.
static inline uint32_t half(uint32_t two) { return two >> 1 & 0x7bef7befu; }
static inline uint32_t quarter(uint32_t two) { return two >> 2 & 0x39e739e7u; }

static void enlarge(const uint16_t *from, uint16_t *to, int stride) {
	const size_t bytes = CONSOLE_W * 2;
	for (int y = 0; y < GB_HEIGHT; y++, from += GB_WIDTH, to += 3 * stride) {
		uint32_t *at = (uint32_t *)to, *third = (uint32_t *)(to + 2 * stride);
		for (int x = 0; x < GB_WIDTH; x += 2, at += 3) {
			uint32_t a = from[x], b = from[x + 1];
			if (!shader) {
				at[0] = a | a << 16;
				at[1] = a | b << 16;
				at[2] = b | b << 16;
				continue;
			}
			uint32_t two = a | b << 16, dark = shader >= 2 ? half(two) : half(two) + quarter(two), corner = shader == 3 ? quarter(two) : dark;
			at[0] = a | a << 16;
			at[1] = (dark & 0xffff) | b << 16;
			at[2] = b | (dark & 0xffff0000u);
			third[0] = (dark & 0xffff) | dark << 16;
			third[1] = (corner & 0xffff) | (dark & 0xffff0000u);
			third[2] = dark >> 16 | (corner & 0xffff0000u);
			third += 3;
		}
		memcpy(to + stride, to, bytes);
		if (!shader)
			memcpy(to + 2 * stride, to, bytes);
	}
}

static void draw(const sonix_surface_t *on, int x, int y) { enlarge(picture[now], on->at + y * on->step_y + x, on->step_y); }

// The core reads a file, and calls what it saves by the file's name: what is in a .zip is
// put down as one for as long as that takes, under the name of the .zip.
static bool from_card(const char *game) {
	static const char *const ZIP[] = {".zip", NULL};
	char path[900], in[900];
	console_zipped_t one;
	size_t size = 0;
	snprintf(path, sizeof(path), "%s/%s", sonix_card(), game);
	if (!console_ends(game, ZIP))
		return gb_core_load_file(core, path, false);
	if (!console_zipped(path, GAME_ENDINGS, &one))
		return false;
	char *image = console_read(game, GAME_ENDINGS, &size);
	const char *name = strrchr(path, '/') + 1;
	snprintf(in, sizeof(in), "%s/%.*s%s", sonix_data(), (int)(strrchr(name, '.') - name), name, one.ending);
	bool well = image && sonix_write(in, image, size);
	free(image);
	well = well && gb_core_load_file(core, in, false);
	unlink(in);
	return well;
}

static bool load(const char *game) {
	char path[900], other[900];
	if (!(core = gb_core_create()))
		return false;
	gb_core_set_sample_rate(core, CONSOLE_RATE);
	if (chosen(S_BOOT)) {
		snprintf(path, sizeof(path), "%s/Games/Bios/dmg_boot.bin", sonix_card());
		snprintf(other, sizeof(other), "%s/Games/Bios/cgb_boot.bin", sonix_card());
		gb_core_set_bootroms(core, path, other); // before the cartridge, whose start asks for them
	}
	settings_apply();
	if (!from_card(game))
		return false;
	console_save_path(game, ""); // which makes the folder
	snprintf(saves, sizeof(saves), "%s/Games/Saves", sonix_card());
	gb_core_load_ram(core, saves);
	return true;
}

static bool frame(int keys, int16_t *sound, int *sounds) {
	int samples = 0;
	now = !now;
	gb_core_set_keys(core, (uint16_t)keys);
	gb_core_run_frame(core, picture[now], sound, &samples);
	*sounds = samples / 2;
	return memcmp(picture[0], picture[1], GB_WIDTH * GB_HEIGHT * 2) != 0;
}

static void keep(void) { gb_core_save_ram(core, saves); }
static bool save(void) { return gb_core_save_state(core, saves, STATE); }
static bool restore(void) { return gb_core_load_state(core, saves, STATE); }

int main(int argc, char **argv) {
	static const console_t IS = {.load = load, .frame = frame, .draw = draw, .keep = keep, .save = save, .restore = restore, .apply = settings_apply};
	console_now.width = CONSOLE_W;
	console_now.height = 3 * GB_HEIGHT;
	settings_first_time();
	return console_run(&IS, argc > 1 ? argv[1] : NULL, settings(), SETTINGS);
}
