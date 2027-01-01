// A console plugin (plugins/console/console.h) without the player and without a panel:
// every game somebody has, run as fast as this computer goes, to see which start and
// what they cost.
//
//   make -C plugins probes          build_plugins/host/bin/<id>_probe
//   PROBE_FRAMES=1500 PROBE_OUT=out.ppm SONIX_CARD=... SONIX_DATA=... <id>_probe GAME
//
// GAME is taken from SONIX_CARD, that many pictures are made and the last one written.
// PROBE_KEYS is "frame:keys,...", keys being the sum of console.h's, each held for six
// pictures; without it START is pressed now and then, and A. One line comes out:
//
//   ok GAME frame_us draw_us changed sounds peak state
//
// With PROBE_SUM the line ends with a sum of every picture and every sound there was: the
// same before and after a change to a core that is meant to change nothing.
//
// `state` is "same" when a state saved, left for a second and come back to makes the
// same second again.
#include "plugins/console/settings.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typeof(console_now) console_now = {.width = 480, .height = 432};

static sonix_look_t look = {.width = 480, .height = 800};
static int frames, given_count;
static struct {
	int frame, keys;
} given[256];

const sonix_look_t *sonix_look(void) { return &look; }
void sonix_say(const char *text) { (void)text; }
sonix_surface_t sonix_turned(sonix_surface_t on, int side) { // as in sdk/screen.c
	if (side > 0)
		return (sonix_surface_t){on.at + (on.width - 1) * on.step_x, on.height, on.width, on.step_y, -on.step_x};
	if (side < 0)
		return (sonix_surface_t){on.at + (on.height - 1) * on.step_y, on.height, on.width, -on.step_y, on.step_x};
	return on;
}
int sonix_menu(sonix_menu_t *menu) { return (void)menu, -1; }

const char *console_save_path(const char *game, const char *ending) {
	static char path[900];
	(void)game;
	snprintf(path, sizeof(path), "%s/probe%s", sonix_data(), ending);
	return path;
}

static int64_t cpu_us(void) {
	struct timespec t;
	clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
	return (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

static int keys_at(int frame) {
	if (!given_count) // through titles and menus, then something to do
		return frame % 200 >= 120 && frame % 200 < 126 ? KEY_START : frame % 200 >= 180 && frame % 200 < 186 ? KEY_A : frame > 900 && frame % 100 < 60 ? KEY_RIGHT : 0;
	int keys = 0;
	for (int i = 0; i < given_count; i++)
		if (frame >= given[i].frame && frame < given[i].frame + 6)
			keys |= given[i].keys;
	return keys;
}

static uint32_t sum(uint32_t of, const void *data, size_t size) {
	for (const uint8_t *at = data; size--;)
		of = (of ^ *at++) * 16777619u;
	return of;
}

int console_run(const console_t *is, const char *game, const console_setting_t *settings, int many) {
	(void)settings, (void)many;
	static int16_t sound[2 * CONSOLE_SOUND];
	static uint16_t panel[800 * 800];
	const char *length = getenv("PROBE_FRAMES"), *out = getenv("PROBE_OUT");
	frames = length ? atoi(length) : 600;
	for (char *one = getenv("PROBE_KEYS") ? strtok(getenv("PROBE_KEYS"), ",") : NULL; one && given_count < 256; one = strtok(NULL, ","))
		if (sscanf(one, "%d:%d", &given[given_count].frame, &given[given_count].keys) == 2)
			given_count++;
	if (!game || frames < 180)
		return 1;
	if (!is->load(game)) {
		printf("refused %s\n", game);
		return 2;
	}
	sonix_surface_t standing = {panel, look.width, look.height, 1, look.width}, on = sonix_turned(standing, console_now.side);
	int64_t in_frames = 0, in_draw = 0;
	long all = 0, changes = 0, drawn = 0;
	int peak = 0;
	uint32_t was = 0, total = 2166136261u;
	bool sums = getenv("PROBE_SUM") != NULL;
	const char *state = "-";
	for (int i = 0; i < frames; i++) {
		int sounds = 0;
		int64_t t = cpu_us();
		bool changed = is->frame(keys_at(i), sound, &sounds);
		in_frames += cpu_us() - t;
		all += sounds;
		for (int s = 0; s < 2 * sounds; s++)
			peak = abs(sound[s]) > peak ? abs(sound[s]) : peak;
		if (changed)
			changes++;
		if (changed || i == frames - 1) {
			t = cpu_us();
			is->draw(&on, (on.width - console_now.width) / 2, 0);
			in_draw += cpu_us() - t;
			drawn++;
		}
		if (sums) {
			total = sum(total, sound, (size_t)sounds * 4);
			if (changed)
				total = sum(total, panel, sizeof(panel) / 2);
		}
		if (i == frames - 1 - 120) // twice the same second
			state = is->save() ? "saved" : "none";
		if (i >= frames - 120 && i < frames - 60) {
			is->draw(&on, (on.width - console_now.width) / 2, 0); // by what is seen: the sound has echoes of what was before
			was = sum(was, panel, sizeof(panel));
			if (i == frames - 61 && !strcmp(state, "saved")) {
				uint32_t now = 0;
				if (is->restore())
					for (int again = frames - 120; again < frames - 60; again++) {
						is->frame(keys_at(again), sound, &sounds);
						is->draw(&on, (on.width - console_now.width) / 2, 0);
						now = sum(now, panel, sizeof(panel));
					}
				state = now == was ? "same" : "differs";
			}
		}
	}
	is->keep();
	printf("ok %s %.0f %.0f %ld%% %.1f %d %s", game, (double)in_frames / frames, drawn ? (double)in_draw / (double)drawn : 0, changes * 100 / frames, (double)all / frames, peak, state);
	printf(sums ? " %08x\n" : "\n", total);
	FILE *file = out ? fopen(out, "wb") : NULL;
	if (!file)
		return 0;
	fprintf(file, "P6 %d %d 255\n", console_now.width, console_now.height);
	for (int y = 0; y < console_now.height; y++)
		for (int x = 0; x < console_now.width; x++) {
			uint16_t p = on.at[(x + (on.width - console_now.width) / 2) * on.step_x + y * on.step_y];
			fputc(p >> 8 & 0xf8, file);
			fputc(p >> 3 & 0xfc, file);
			fputc(p << 3 & 0xf8, file);
		}
	return fclose(file) ? 1 : 0;
}
