#pragma once

#include <stdio.h>
#include <string.h>

#include "../console/settings.h"
#include "texts.h"

static const char *const GAME_ENDINGS[] __attribute__((unused)) = {".gb", ".gbc", NULL};

enum { S_PALETTE, S_SHADER, S_CORRECTION, S_BOOT, SETTINGS };

static inline const char *palette_name(int i) { return TR(T_PALETTE_1 + i); }
static inline const char *shader_name(int i) { return ((const char *[]){"Pixel perfect", "GBC", "GBC Dot matrix", "GB Dot matrix"})[i]; }

static inline const console_setting_t *settings(void) {
	static console_setting_t all[SETTINGS];
	const console_setting_t made[] = {
		{"palette", 0, 5, palette_name, CR(C_PALETTE), TR(T_PALETTE_NOTE), true},
		{"shader", 0, 4, shader_name, CR(C_SHADERS), NULL, true},
		{"correction", 1, 0, NULL, TR(T_CORRECTION), NULL, true},
		{"boot", 0, 0, NULL, TR(T_BOOT), TR(T_BOOT_NOTE), false},
	};
	return memcpy(all, made, sizeof(all));
}
static inline long chosen(int which) { return console_chosen(&settings()[which]); }

// The emulator was a part of the firmware once, and its settings were the player's:
// what was chosen there goes on being chosen.
static inline void settings_first_time(void) {
	static const char *const NAMES[][2] = {{"palette", "palette"}, {"shader", "shader"}, {"gbc_correction", "correction"}, {"bootrom", "boot"}, {NULL}};
	sonix_settings_were("gearboy", NAMES);
}
