// The NES's machine for console.c: the core, and its picture twice as large.
//
// Twice 240 points is this panel's width to the point. The console's picture has 256,
// but eight at each side and eight lines above and below were behind the frame of a TV,
// and games leave them empty or in disorder; so they are left out, or, where somebody
// wants them, all of it is made 15/8 as large, or as it is with the player on its side.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/Nes_Emu.h"
#include "core/nes_ntsc.h"
#include "palettes.h"
#include "settings.h"

#define WIDE nes_emu_image_width
#define HIGH nes_emu_image_height
#define HIDDEN 8 // points of it at every side
#define ROW (WIDE + 16)
#define KEPT_MOST (64 * 1024)

static nes_emu_t machine;
static const char *playing;
static uint8_t points[2][ROW * (HIGH + 2)];
static nes_emu_frame_t shown[2];
static int now; // which of them is the last one
static uint16_t colors[nes_emu_color_table_size];
static long shader;
static bool edges, started;
static uint8_t *kept; // the cartridge's memory as it is on the card

static uint8_t *memory(size_t *size) { // what a battery or the cartridge itself keeps
	nes_emu_t *e = &machine;
	if (nes_emu_flash(e)) {
		*size = (size_t)nes_emu_flash_size(e);
		return nes_emu_flash(e);
	}
	if (nes_emu_saved_chr_size(e)) {
		*size = (size_t)nes_emu_saved_chr_size(e);
		return (uint8_t *)nes_emu_saved_chr(e);
	}
	*size = nes_emu_eeprom_size(e) ? (size_t)nes_emu_eeprom_size(e) : nes_emu_has_battery_ram(e) ? (size_t)nes_emu_battery_ram_size(e) : 0;
	return *size ? (uint8_t *)nes_emu_high_mem(e) : NULL;
}

static void settings_apply(void) {
	static uint8_t made[nes_emu_color_table_size][3];
	long palette = chosen(S_PALETTE), side = chosen(S_SIDE);
	int vs = nes_emu_vs_ppu(&machine);
	const nes_emu_rgb_t *from = nes_emu_colors;
	if (palette && !vs) {
		nes_ntsc_palette(PALETTE[palette - 1], made[0]);
		from = (const nes_emu_rgb_t *)made;
	} else if (vs) { // an arcade machine, with colours of its own
		nes_vs_palette(vs, made[0]);
		from = (const nes_emu_rgb_t *)made;
	}
	for (int i = 0; i < nes_emu_color_table_size; i++)
		colors[i] = SONIX_RGB(from[i].red, from[i].green, from[i].blue);
	shader = chosen(S_LINES);
	edges = chosen(S_EDGES);
	nes_emu_set_sprite_mode(&machine, chosen(S_STEADY) ? nes_emu_sprites_enhanced : nes_emu_sprites_visible);
	console_now.side = console_side(side);
	console_now.rapid = chosen(S_RAPID);
	console_now.width = !edges ? 480 : side ? 2 * WIDE : 480;
	console_now.height = !edges ? 2 * (HIGH - 2 * HIDDEN) : side ? 2 * HIGH : 450;
}

static void draw(const sonix_surface_t *on, int x, int y) {
	const nes_emu_frame_t *frame = &shown[now];
	uint16_t of[nes_emu_max_palette_size]; // the colours of this picture
	if (!frame->pixels)
		return;
	for (int i = 0; i < nes_emu_max_palette_size; i++)
		of[i] = colors[frame->palette[i] & (nes_emu_color_table_size - 1)];
	int pitch = (int)frame->pitch, cut = edges ? 0 : HIDDEN;
	const console_picture_t picture = {frame->pixels + cut * pitch + cut, pitch, WIDE - 2 * cut, HIGH - 2 * cut, of};
	console_draw(on, x, y, console_now.width, console_now.height, &picture, (int)shader);
}

// ---------------------------------------------------------------------------
// the machine
// ---------------------------------------------------------------------------

static bool frame(int keys, int16_t *sound, int *sounds) {
	static const struct {
		uint8_t key, pad;
	} PAD[] = {{KEY_A, 0x01}, {KEY_B, 0x02}, {KEY_SELECT, 0x04}, {KEY_START, 0x08}, {KEY_UP, 0x10}, {KEY_DOWN, 0x20}, {KEY_LEFT, 0x40}, {KEY_RIGHT, 0x80}};
	int pad = 0;
	for (int i = 0; i < 8; i++)
		pad |= keys & PAD[i].key ? PAD[i].pad : 0;
	if (!started) {
		started = true;
		nes_emu_flash_loaded(&machine);
	}
	const nes_emu_frame_t *was = &shown[now];
	int next = !now;
	nes_emu_set_pixels(&machine, points[next], ROW);
	if (nes_emu_vs_ppu(&machine)) // a coin is as good as Select
		nes_emu_set_vs(&machine, nes_emu_cart(&machine)->vs.switches, keys & KEY_SELECT ? nes_vs_coin_1 : 0, 0);
	nes_emu_emulate_frame(&machine, pad, 0);
	*sounds = (int)nes_emu_read_frames(&machine, sound, CONSOLE_SOUND);
	shown[next] = machine.frame;
	now = next;
	return !was->pixels || memcmp(was->palette, shown[next].palette, sizeof(was->palette)) || memcmp(points[0], points[1], sizeof(points[0]));
}

// Not every minute the same to the card again.
static void keep(void) {
	size_t size;
	uint8_t *at = memory(&size);
	if (!at || !size || size > KEPT_MOST || (kept && !memcmp(kept, at, size)))
		return;
	if (!kept) { // a new one, and nothing in it: no file for that
		size_t used = 0;
		while (used < size && !at[used])
			used++;
		if (used == size)
			return;
	}
	if (sonix_write(console_save_path(playing, ".nes.sav"), at, size) && (kept || (kept = malloc(size))))
		memcpy(kept, at, size);
}

static bool save(void) {
	size_t size = nes_emu_save_state(&machine, NULL, 0);
	uint8_t *state = malloc(size);
	bool well = state && size && nes_emu_save_state(&machine, state, size) == size && sonix_write(console_save_path(playing, ".nes.state1"), state, size);
	free(state);
	return well;
}

static bool restore(void) {
	size_t size;
	char *state = sonix_read(console_save_path(playing, ".nes.state1"), &size);
	bool well = state && size && !nes_emu_load_state(&machine, state, size);
	free(state);
	return well;
}

static void aim(int x, int y, bool pressed) {
	if (pressed) {
		int shift = edges ? 0 : HIDDEN;
		x = edges && !console_now.side ? x * 8 / 15 : x / 2 + shift;
		y = edges && !console_now.side ? y * 8 / 15 : y / 2 + shift;
	}
	// The shot goes where the finger came down also once it has left: the game looks a
	// moment later.
	static int last_x = -1, last_y = -1;
	if (pressed) {
		last_x = x;
		last_y = y;
	}
	nes_emu_set_gun(&machine, last_x, last_y, pressed);
}

static bool named_pal(const char *game) {
	static const char *const MARKS[] = {"(E)", "(Europe", "(PAL", "(F)", "(France", "(G)", "(Germany", "(I)", "(Italy", "(S)", "(Spain", "(Sw)", "(Sweden", "(A)", "(Australia"};
	const char *name = strrchr(game, '/');
	for (size_t i = 0; i < sizeof(MARKS) / sizeof(MARKS[0]); i++)
		if (strstr(name ? name : game, MARKS[i]))
			return true;
	return false;
}

// A file somebody cut the end of still plays, mostly: what is missing is empty.
static char *made_whole(char *image, size_t *size) {
	const uint8_t *head = (const uint8_t *)image;
	if (*size < 16 || memcmp(head, "NES\x1a", 4) || (head[7] & 0x0c) == 0x08)
		return image;
	size_t all = 16 + (head[6] & 4 ? 512 : 0) + head[4] * 16384u + head[5] * 8192u;
	char *more = *size < all ? realloc(image, all) : NULL;
	if (!more)
		return image;
	memset(more + *size, 0xff, all - *size);
	*size = all;
	return more;
}

static bool load(const char *game) {
	size_t size = 0;
	playing = game;
	nes_emu_init(&machine);
	if (nes_emu_set_sample_rate(&machine, CONSOLE_RATE, NULL))
		return false;
	nes_emu_set_equalizer(&machine, &nes_emu_nes_eq);
	nes_emu_set_palette_range(&machine, 0, nes_emu_max_palette_size);
	nes_emu_set_pixels(&machine, points[0], ROW);
	long region = chosen(S_REGION);
	nes_emu_set_region(&machine, region ? (int)region - 1 : -1, named_pal(game) ? nes_region_pal : nes_region_ntsc);
	char *image = console_read(game, GAME_ENDINGS, &size);
	if (!image)
		return false;
	image = made_whole(image, &size);
	const char *wrong = nes_emu_load_ines(&machine, image, size, true); // reads it where it is from now on
	if (wrong) {
		fprintf(stderr, "nes: %s: %s\n", game, wrong);
		return false;
	}
	settings_apply();
	if (nes_emu_cart(&machine)->gun_port) {
		nes_emu_plug_gun(&machine, nes_emu_cart(&machine)->gun_port);
		console_now.gun = true;
		aim(-1, -1, false);
		sonix_say(TR(T_GUN));
	}
	size_t room;
	uint8_t *at = memory(&room);
	char *was = at && room <= KEPT_MOST ? sonix_read(console_save_path(game, ".nes.sav"), &size) : NULL;
	if (was) {
		memcpy(at, was, size < room ? size : room);
		if ((kept = malloc(room)))
			memcpy(kept, at, room);
	}
	free(was);
	return true;
}

int main(int argc, char **argv) {
	console_now.color = SONIX_RGB(178, 34, 40);
	static const console_t IS = {.load = load, .frame = frame, .draw = draw, .keep = keep, .save = save, .restore = restore, .apply = settings_apply, .aim = aim};
	return console_run(&IS, argc > 1 ? argv[1] : NULL, settings(), SETTINGS);
}
