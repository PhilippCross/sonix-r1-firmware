// The SNES's machine for console.c: Snes9x behind the libretro interface it comes with,
// and its picture twice as large, cut and turned as the NES's is (../nes/play.c).

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "libretro.h"
#include "settings.h"

#define WIDE_MOST 512
#define HIGH_MOST 480
#define HIDDEN 8 // points at each side that were behind the frame of a TV

static const char *playing;
static uint16_t points[2][WIDE_MOST * HIGH_MOST];
static struct {
	int width, height;
} shown[2];
static int now; // which of them is the last one
static bool drawn;
static int held; // the pad, as the core has it
static int16_t *sound_to;
static int sound_made;
static retro_audio_buffer_status_callback_t tell_sound;
static uint8_t *kept; // the cartridge's memory as it is on the card

// ---------------------------------------------------------------------------
// what the core asks for
// ---------------------------------------------------------------------------

static const char *wanted(const char *key) {
	const char *of = strrchr(key, '_');
	if (strstr(key, "region"))
		return ((const char *[]){"auto", "NTSC", "PAL"})[chosen(S_REGION)];
	if (strstr(key, "sprite_flicker"))
		return chosen(S_STEADY) ? "enabled" : "disabled";
	if (strstr(key, "transparency"))
		return "enabled";
	return of && !strcmp(of, "_frameskip") ? "auto" : NULL; // as tell_sound() has it
}

static bool ask(unsigned what, void *with) {
	switch (what) {
	case RETRO_ENVIRONMENT_GET_VARIABLE:
		return (((struct retro_variable *)with)->value = wanted(((struct retro_variable *)with)->key)) != NULL;
	case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
		*(bool *)with = false;
		return true;
	case RETRO_ENVIRONMENT_SET_AUDIO_BUFFER_STATUS_CALLBACK:
		tell_sound = with ? ((const struct retro_audio_buffer_status_callback *)with)->callback : NULL;
		return true;
	case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
		return *(const enum retro_pixel_format *)with == RETRO_PIXEL_FORMAT_RGB565;
	case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS:
		return true;
	default:
		return false;
	}
}

static void picture(const void *data, unsigned width, unsigned height, size_t pitch) {
	int next = !now;
	if (!data || width > WIDE_MOST || height > HIGH_MOST)
		return;
	for (unsigned y = 0; y < height; y++)
		memcpy(points[next] + y * width, (const uint8_t *)data + y * pitch, width * 2);
	shown[next].width = (int)width;
	shown[next].height = (int)height;
	now = next;
	drawn = true;
}

static size_t sounds_come(const int16_t *data, size_t frames) {
	size_t room = (size_t)(CONSOLE_SOUND - sound_made), take = frames < room ? frames : room;
	if (sound_to)
		memcpy(sound_to + 2 * sound_made, data, take * 4);
	sound_made += (int)take;
	return frames;
}
static void sound_comes(int16_t left, int16_t right) { sounds_come((const int16_t[]){left, right}, 1); }
static void poll(void) {}
static int16_t pad(unsigned port, unsigned device, unsigned index, unsigned id) {
	(void)index;
	if (port || device != RETRO_DEVICE_JOYPAD)
		return 0;
	return (int16_t)(id == RETRO_DEVICE_ID_JOYPAD_MASK ? held : held >> id & 1);
}

// ---------------------------------------------------------------------------
// the machine
// ---------------------------------------------------------------------------

static void settings_apply(void) {
	console_now.side = console_side(chosen(S_SIDE));
	console_now.rapid = chosen(S_RAPID) != 0;
}

static void sizes(void) {
	bool whole = chosen(S_EDGES);
	int lines = shown[now].height > 240 ? shown[now].height / 2 : shown[now].height ? shown[now].height : 224;
	console_now.width = whole && console_now.side ? 512 : 480;
	console_now.height = whole && !console_now.side ? lines * 15 / 8 : 2 * lines;
}

static void draw(const sonix_surface_t *on, int x, int y) {
	int width = shown[now].width, height = shown[now].height;
	if (!width || !height)
		return;
	int cut = chosen(S_EDGES) ? 0 : HIDDEN * width / 256;
	const console_picture_t from = {points[now] + cut, width, width - 2 * cut, height, NULL};
	console_draw(on, x, y, console_now.width, console_now.height, &from, (int)chosen(S_LINES));
}

static bool frame(int keys, int16_t *sound, int *sounds) {
	static const struct {
		uint16_t key, id;
	} PAD[] = {{KEY_A, RETRO_DEVICE_ID_JOYPAD_A}, {KEY_B, RETRO_DEVICE_ID_JOYPAD_B}, {KEY_X, RETRO_DEVICE_ID_JOYPAD_X}, {KEY_Y, RETRO_DEVICE_ID_JOYPAD_Y}, {KEY_L, RETRO_DEVICE_ID_JOYPAD_L}, {KEY_R, RETRO_DEVICE_ID_JOYPAD_R}, {KEY_SELECT, RETRO_DEVICE_ID_JOYPAD_SELECT}, {KEY_START, RETRO_DEVICE_ID_JOYPAD_START}, {KEY_UP, RETRO_DEVICE_ID_JOYPAD_UP}, {KEY_DOWN, RETRO_DEVICE_ID_JOYPAD_DOWN}, {KEY_LEFT, RETRO_DEVICE_ID_JOYPAD_LEFT}, {KEY_RIGHT, RETRO_DEVICE_ID_JOYPAD_RIGHT}};
	held = 0;
	for (size_t i = 0; i < sizeof(PAD) / sizeof(PAD[0]); i++)
		held |= keys & PAD[i].key ? 1 << PAD[i].id : 0;
	sound_to = sound;
	sound_made = 0;
	drawn = false;
	if (tell_sound)
		tell_sound(true, console_now.skip ? 0 : 100, console_now.skip);
	int was = now;
	retro_run();
	*sounds = sound_made;
	sizes();
	return drawn && (shown[was].width != shown[now].width || shown[was].height != shown[now].height || memcmp(points[0], points[1], (size_t)(shown[now].width * shown[now].height) * 2));
}

static void keep(void) {
	size_t size = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM), used = 0;
	uint8_t *at = retro_get_memory_data(RETRO_MEMORY_SAVE_RAM);
	if (!size || !at || (kept && !memcmp(kept, at, size)))
		return;
	while (!kept && used < size && at[used] == at[0])
		used++;
	if (used == size) // a new one, and nothing in it
		return;
	if (sonix_write(console_save_path(playing, ".sfc.sav"), at, size) && (kept || (kept = malloc(size))))
		memcpy(kept, at, size);
}

static bool save(void) {
	size_t size = retro_serialize_size();
	uint8_t *state = calloc(1, size);
	bool well = state && retro_serialize(state, size) && sonix_write(console_save_path(playing, ".sfc.state1"), state, size);
	free(state);
	return well;
}

static bool restore(void) {
	size_t size;
	char *state = sonix_read(console_save_path(playing, ".sfc.state1"), &size);
	bool well = state && retro_unserialize(state, size);
	free(state);
	return well;
}

static bool load(const char *game) {
	struct retro_game_info info = {.path = game};
	playing = game;
	char *image = console_read(game, GAME_ENDINGS, &info.size);
	if (!image)
		return false;
	info.data = image;
	retro_set_environment(ask);
	retro_set_video_refresh(picture);
	retro_set_audio_sample(sound_comes);
	retro_set_audio_sample_batch(sounds_come);
	retro_set_input_poll(poll);
	retro_set_input_state(pad);
	retro_init();
	bool well = retro_load_game(&info);
	free(image);
	if (!well) {
		fprintf(stderr, "snes: %s: not a cartridge of this console\n", game);
		return false;
	}
	settings_apply();
	sizes();
	size_t size = 0, room = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
	uint8_t *at = retro_get_memory_data(RETRO_MEMORY_SAVE_RAM);
	char *was = at && room ? sonix_read(console_save_path(game, ".sfc.sav"), &size) : NULL;
	if (was) {
		memcpy(at, was, size < room ? size : room);
		if ((kept = malloc(room)))
			memcpy(kept, at, room);
	}
	free(was);
	return true;
}

int main(int argc, char **argv) {
	static const console_t IS = {.load = load, .frame = frame, .draw = draw, .keep = keep, .save = save, .restore = restore, .apply = settings_apply};
	console_now.color = SONIX_RGB(112, 88, 168);
	console_now.pad = PAD_FOUR;
	return console_run(&IS, argc > 1 ? argv[1] : NULL, settings(), SETTINGS);
}
