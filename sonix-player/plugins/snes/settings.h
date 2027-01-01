#pragma once

#include <string.h>

#include "../console/settings.h"
#include "texts.h"

static const char *const GAME_ENDINGS[] __attribute__((unused)) = {".sfc", ".smc", ".swc", ".fig", NULL};

enum { S_SIDE, S_EDGES, S_LINES, S_RAPID, S_STEADY, S_REGION, SETTINGS };

static inline const char *region_name(int i) { return i ? ((const char *[]){"NTSC", "PAL"})[i - 1] : CR(C_AUTO); }

static inline const console_setting_t *settings(void) {
	static console_setting_t all[SETTINGS];
	const console_setting_t made[] = {
		SETTING_SIDE,
		{"edges", 0, 0, NULL, TR(T_EDGES), TR(T_EDGES_NOTE), true},
		SETTING_LINES,
		SETTING_RAPID,
		{"steady", 1, 0, NULL, CR(C_STEADY), CR(C_STEADY_NOTE), false},
		{"region", 0, 3, region_name, CR(C_REGION), CR(C_REGION_NOTE), false},
	};
	return memcpy(all, made, sizeof(all));
}
static inline long chosen(int which) { return console_chosen(&settings()[which]); }
