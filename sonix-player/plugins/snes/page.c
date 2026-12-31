// The page of the SNES.

#include "settings.h"

int main(int argc, char **argv) {
	const console_shelf_t shelf[] = {{"Games/SNES", "SNES", TR(T_EMPTY)}};
	const console_games_t games = {.shelf = shelf, .shelves = 1, .endings = GAME_ENDINGS, .least = 32 * 1024, .most = 16 * 1024 * 1024};
	return console_page(argc, argv, &games, settings(), SETTINGS);
}
