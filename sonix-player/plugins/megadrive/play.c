// The Mega Drive's machine for console.c: PicoDrive, and its picture as wide as the panel.
//
// 320 points across are one and a half as many here, and the 224 lines with them: two
// points become three. A game that has only 256 across was as wide on a TV. Lying, all of
// it is twice as large, and the buttons are partly over the picture.

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

#include "pico/pico_int.h"
#include "pico/state.h"
#include "settings.h"

#define WIDE 320
#define HIGH 256
#define RATE CONSOLE_RATE

static const char *playing;
static uint16_t points[2][WIDE * HIGH];
static int now; // which of them is the last one
static struct {
	int top, lines, left, across;
} shown = {0, 224, 0, 320};
static int16_t sound_out[2 * CONSOLE_SOUND], *sound_to;
static int sound_made;
static uint8_t *kept; // the cartridge's memory as it is on the card

// ---------------------------------------------------------------------------
// what the core asks its surroundings for
// ---------------------------------------------------------------------------

void lprintf(const char *format, ...) { (void)format; }
void *p32x_bios_g, *p32x_bios_m, *p32x_bios_s;

void *plat_mmap(unsigned long at, size_t size, int run, int fixed) {
	(void)at, (void)run, (void)fixed;
	void *out = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	return out == MAP_FAILED ? NULL : out;
}
void *plat_mremap(void *at, size_t was, size_t size) {
	void *out = plat_mmap(0, size, 0, 0);
	if (out)
		memcpy(out, at, was < size ? was : size);
	if (out)
		munmap(at, was);
	return out;
}
void plat_munmap(void *at, size_t size) { munmap(at, size); }
void *plat_mem_get_for_drc(size_t size) { return (void)size, NULL; }
int plat_mem_set_exec(void *at, size_t size) { return (void)at, (void)size, 0; }
void cache_flush_d_inval_i(void *from, void *to) { (void)from, (void)to; }

int mp3_get_bitrate(void *file, int size) { return (void)file, (void)size, -1; } // of the drive for discs
void mp3_start_play(void *file, int at) { (void)file, (void)at; }
void mp3_update(s32 *to, int length, int stereo) { (void)to, (void)length, (void)stereo; }
int ogg_get_length(void *file) { return (void)file, 0; }
void ogg_start_play(void *file, int at) { (void)file, (void)at; }
void ogg_stop_play(void) {}
void ogg_update(s32 *to, int length, int stereo) { (void)to, (void)length, (void)stereo; }

unsigned long crc32(unsigned long crc, const unsigned char *data, unsigned int size) {
	uint32_t c = ~(uint32_t)crc;
	for (; size--; data++) {
		c ^= *data;
		for (int k = 0; k < 8; k++)
			c = c & 1 ? 0xedb88320u ^ c >> 1 : c >> 1;
	}
	return (uint32_t)~c;
}

void emu_32x_startup(void) {}
void emu_video_mode_change(int top, int lines, int left, int across) {
	shown.top = top < 0 ? 0 : top;
	shown.lines = lines < 1 ? 224 : lines > 240 ? 240 : lines;
	shown.left = left < 0 ? 0 : left;
	shown.across = across < 1 || across > WIDE ? WIDE : across;
	if (shown.left + shown.across > WIDE)
		shown.left = 0;
	memset(points, 0, sizeof(points));
}

// The core empties its buffer as soon as this returns.
static void sound_written(int bytes) {
	int count = bytes / 4 < CONSOLE_SOUND ? bytes / 4 : CONSOLE_SOUND;
	if (sound_to)
		memcpy(sound_to, sound_out, (size_t)count * 4);
	sound_made = count;
}

// ---------------------------------------------------------------------------
// the machine
// ---------------------------------------------------------------------------

static void settings_apply(void) {
	bool six = chosen(S_SIX) || PicoIn.quirks & PQUIRK_FORCE_6BTN;
	long side = chosen(S_SIDE);
	PicoSetInputDevice(0, six ? PICO_INPUT_PAD_6BTN : PICO_INPUT_PAD_3BTN);
	PicoIn.opt = POPT_EN_STEREO | POPT_EN_FM | POPT_EN_PSG | POPT_EN_Z80 | POPT_ACC_SPRITES | POPT_DIS_32C_BORDER | (chosen(S_STEADY) ? POPT_DIS_SPRITE_LIM : 0);
	console_now.side = console_side(side);
	console_now.rapid = chosen(S_RAPID) != 0;
	console_now.pad = six ? PAD_SIX : PAD_THREE;
}

static void draw(const sonix_surface_t *on, int x, int y) {
	const console_picture_t picture = {points[now] + shown.top * WIDE + shown.left, WIDE, shown.across, shown.lines, NULL};
	console_draw(on, x, y, console_now.width, console_now.height, &picture, (int)chosen(S_LINES));
}

static void sizes(void) {
	int lines = shown.lines > 224 ? 240 : 224;
	console_now.width = console_now.side ? 2 * WIDE : 480;
	console_now.height = console_now.side ? 2 * lines : lines * 3 / 2;
}

static bool frame(int keys, int16_t *sound, int *sounds) {
	static const struct {
		uint16_t key, pad; // MXYZ SACB RLDU
	} PAD[] = {{KEY_UP, 0x001}, {KEY_DOWN, 0x002}, {KEY_LEFT, 0x004}, {KEY_RIGHT, 0x008}, {KEY_B, 0x010}, {KEY_C, 0x020}, {KEY_A, 0x040}, {KEY_START, 0x080}, {KEY_Z, 0x100}, {KEY_Y, 0x200}, {KEY_X, 0x400}, {KEY_SELECT, 0x800}};
	int pad = 0, next = !now;
	for (size_t i = 0; i < sizeof(PAD) / sizeof(PAD[0]); i++)
		pad |= keys & PAD[i].key ? PAD[i].pad : 0;
	PicoIn.pad[0] = (unsigned short)pad;
	PicoIn.skipFrame = console_now.skip;
	sound_to = sound;
	sound_made = 0;
	PicoDrawSetOutBuf(points[next], WIDE * 2);
	PicoFrame();
	*sounds = sound_made;
	sizes();
	if (console_now.skip)
		return false;
	now = next;
	return memcmp(points[0], points[1], sizeof(points[0])) != 0;
}

static void keep(void) {
	size_t size = Pico.sv.data ? Pico.sv.size : 0, used = 0;
	if (!size || (kept && !memcmp(kept, Pico.sv.data, size)))
		return;
	while (!kept && used < size && (!Pico.sv.data[used] || Pico.sv.data[used] == 0xff))
		used++;
	if (used == size) // a new one, and nothing in it
		return;
	if (sonix_write(console_save_path(playing, ".md.sav"), Pico.sv.data, size) && (kept || (kept = malloc(size))))
		memcpy(kept, Pico.sv.data, size);
}

// A file in memory, as the core's states want one.
typedef struct {
	uint8_t *at;
	size_t size, place, room;
} memory_file_t;

static size_t file_write(void *from, size_t one, size_t many, void *of) {
	memory_file_t *file = of;
	size_t size = one * many;
	if (file->place + size > file->room) {
		size_t room = (file->place + size) * 2;
		uint8_t *more = realloc(file->at, room);
		if (!more)
			return 0;
		file->at = more;
		file->room = room;
	}
	memcpy(file->at + file->place, from, size);
	file->place += size;
	file->size = file->place > file->size ? file->place : file->size;
	return many;
}
static size_t file_read(void *to, size_t one, size_t many, void *of) {
	memory_file_t *file = of;
	size_t left = file->size - file->place, size = one * many < left ? one * many : left;
	memcpy(to, file->at + file->place, size);
	file->place += size;
	return one ? size / one : 0;
}
static size_t file_end(void *of) { return ((memory_file_t *)of)->place >= ((memory_file_t *)of)->size; }
static int file_seek(void *of, long by, int from) {
	memory_file_t *file = of;
	long to = by + (from == SEEK_SET ? 0 : (long)(from == SEEK_CUR ? file->place : file->size));
	if (to < 0 || to > (long)file->size)
		return -1;
	file->place = (size_t)to;
	return 0;
}

static bool save(void) {
	memory_file_t file = {0};
	bool well = !PicoStateFP(&file, 1, NULL, file_write, file_end, file_seek) && sonix_write(console_save_path(playing, ".md.state1"), file.at, file.size);
	free(file.at);
	return well;
}

static bool restore(void) {
	memory_file_t file = {0};
	file.at = (uint8_t *)sonix_read(console_save_path(playing, ".md.state1"), &file.size);
	bool well = file.at && !PicoStateFP(&file, 0, file_read, NULL, file_end, file_seek);
	free(file.at);
	return well;
}

static bool load(const char *game) {
	static const unsigned char REGION[] = {0, 4, 8, 1};
	size_t size = 0;
	playing = game;
	char *image = console_read(game, GAME_ENDINGS, &size);
	if (!image)
		return false;
	PicoIn.opt = POPT_EN_STEREO | POPT_EN_FM | POPT_EN_PSG | POPT_EN_Z80;
	PicoIn.sndRate = RATE;
	PicoIn.autoRgnOrder = 0x184; // USA, Europe, Japan
	PicoIn.regionOverride = REGION[chosen(S_REGION)];
	PicoInit();
	enum media_type_e kind = PicoLoadMedia("game.md", (const unsigned char *)image, (unsigned int)size, "", NULL, NULL, NULL);
	free(image);
	if (kind != PM_MD_CART || PicoIn.AHW & ~PAHW_SVP) {
		fprintf(stderr, "megadrive: %s: not a cartridge of this console (%d)\n", game, (int)kind);
		return false;
	}
	PicoLoopPrepare();
	PicoIn.sndOut = sound_out;
	PicoIn.writeSound = sound_written;
	settings_apply();
	sizes();
	PicoDrawSetOutFormat(PDF_RGB555, 0);
	PicoDrawSetOutBuf(points[0], WIDE * 2);
	PsndRerate(0);
	char *was = Pico.sv.data ? sonix_read(console_save_path(game, ".md.sav"), &size) : NULL;
	if (was) {
		memcpy(Pico.sv.data, was, size < Pico.sv.size ? size : Pico.sv.size);
		if ((kept = malloc(Pico.sv.size)))
			memcpy(kept, Pico.sv.data, Pico.sv.size);
	}
	free(was);
	return true;
}

int main(int argc, char **argv) {
	static const console_t IS = {.load = load, .frame = frame, .draw = draw, .keep = keep, .save = save, .restore = restore, .apply = settings_apply};
	console_now.color = SONIX_RGB(90, 90, 98);
	return console_run(&IS, argc > 1 ? argv[1] : NULL, settings(), SETTINGS);
}
