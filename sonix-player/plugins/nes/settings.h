#pragma once

#include <string.h>

#include "../console/settings.h"
#include "texts.h"

static const char *const GAME_ENDINGS[] __attribute__((unused)) = {".nes", NULL};

enum { S_SIDE, S_EDGES, S_PALETTE, S_LINES, S_RAPID, S_STEADY, S_REGION, SETTINGS };

static inline const char *palette_name(int i) { return i ? ((const char *[]){"Smooth", "Sony CXA", "Composite", "RGB"})[i - 1] : TR(T_STANDARD); }

static inline const console_setting_t *settings(void) {
	static console_setting_t all[SETTINGS];
	const console_setting_t made[] = {
		SETTING_SIDE,
		{"edges", 0, 0, NULL, TR(T_EDGES), TR(T_EDGES_NOTE), true},
		{"palette", 0, 5, palette_name, CR(C_PALETTE), NULL, true},
		SETTING_LINES,
		SETTING_RAPID,
		{"steady", 1, 0, NULL, CR(C_STEADY), CR(C_STEADY_NOTE), false},
		SETTING_REGION(4),
	};
	return memcpy(all, made, sizeof(all));
}
static inline long chosen(int which) { return console_chosen(&settings()[which]); }
