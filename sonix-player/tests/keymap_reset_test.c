// "Reset the buttons" on the remapping page.
// cc -O2 -std=gnu11 -Wall -Wextra -Werror -I. tests/keymap_reset_test.c
// src/system/input/keymap.c src/system/core/config.c -pthread -o /tmp/keymap-reset-test
#include "src/system/input/keymap.h"
#include "src/system/core/config.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static void original(void) {
	assert(keymap_get(KEYMAP_BTN_PREV) == KEYMAP_ACTION_PREV && keymap_get(KEYMAP_BTN_PLAY) == KEYMAP_ACTION_PLAY_PAUSE);
	assert(keymap_get(KEYMAP_BTN_NEXT) == KEYMAP_ACTION_NEXT && keymap_get(KEYMAP_BTN_VOL_UP) == KEYMAP_ACTION_VOLUME_UP);
	assert(keymap_get(KEYMAP_BTN_VOL_DOWN) == KEYMAP_ACTION_VOLUME_DOWN && !keymap_double_enabled());
}

int main(void) {
	char dir[] = "/tmp/keymap-reset-XXXXXX", path[64];
	assert(mkdtemp(dir));
	snprintf(path, sizeof(path), "%s/config.ini", dir);
	config_init(path);
	keymap_init();
	original();
	keymap_set(KEYMAP_BTN_PLAY, KEYMAP_ACTION_NONE);
	keymap_set(KEYMAP_BTN_NEXT, KEYMAP_ACTION_NEXT_ALBUM);
	keymap_set_double(KEYMAP_BTN_NEXT, KEYMAP_ACTION_FAVOURITE);
	assert(keymap_double_enabled() && keymap_get(KEYMAP_BTN_PLAY) == KEYMAP_ACTION_NONE);
	keymap_reset();
	original();
	keymap_init(); // and after a restart
	original();
	unlink(path);
	rmdir(dir);
	puts("keymap_reset_test: ok");
	return 0;
}
