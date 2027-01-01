#ifndef CONSOLE_SETTINGS_H
#define CONSOLE_SETTINGS_H

#include "console.h"
#include "texts.h"

// What can be set, once for the page and for the menu over the game.

typedef struct {
	const char *name; // in <data>/settings
	long fallback;
	int many;				  // 0: on or off
	const char *(*value)(int); // what each is called
	const char *title, *note;
	bool in_game;
} console_setting_t;

long console_chosen(const console_setting_t *one);
void console_chosen_put(const console_setting_t *one, long value);

// All a page of a console does: the games, their letters, the search, the settings.
int console_page(int argc, char **argv, const console_games_t *games, const console_setting_t *settings, int many);

// The game: all a program with a screen does. The machine says the rest in console_now.
int console_run(const console_t *is, const char *game, const console_setting_t *settings, int many);

const char *console_side_name(int i);
const char *console_lines_name(int i);
const char *console_region_name(int i);

// Those most have. "side": 0 standing, 1 lying, 2 lying the other way.
#define SETTING_SIDE {"side", 0, 3, console_side_name, CR(C_POSITION), NULL, true}
#define SETTING_LINES {"shader", 0, 3, console_lines_name, CR(C_SHADERS), NULL, true}
#define SETTING_RAPID {"rapid", 0, 0, NULL, CR(C_RAPID), CR(C_RAPID_NOTE), true}
#define SETTING_REGION(many) {"region", 0, many, console_region_name, CR(C_REGION), CR(C_REGION_NOTE), false}

static inline int console_side(long chosen) { return chosen == 2 ? -1 : (int)chosen; } // for sonix_turned()

#endif
