// The page of the Game Boy.

#include "settings.h"

static int shelf_of(const char *name, int shelf) { return console_ends(name, (const char *const[]){".gbc", NULL}) ? 1 : shelf; }

int main(int argc, char **argv) {
	const console_shelf_t shelf[] = {{"Games/GB", "Game Boy", TR(T_EMPTY_GB)}, {"Games/GBC", "Color", TR(T_EMPTY_GBC)}};
	const console_games_t games = {.shelf = shelf, .shelves = 2, .endings = GAME_ENDINGS, .least = 32 * 1024, .most = 8 * 1024 * 1024, .of = shelf_of, .named = true};
	settings_first_time();
	return console_page(argc, argv, &games, settings(), SETTINGS);
}
