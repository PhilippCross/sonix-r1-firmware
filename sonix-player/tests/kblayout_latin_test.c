// The keyboard layouts a login can be typed in: which ones the first boot puts
// within reach, which one a password field opens in, and the last one staying.
// cc -O2 -std=gnu11 -Wall -Wextra -Werror -I. tests/kblayout_latin_test.c
// src/system/input/kblayout.c -o /tmp/kblayout-latin-test
#include "src/system/input/kblayout.h"
#include "src/system/core/config.h"
#include "src/system/core/lang.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static const char *language = "English";
const char *lang_current(void) { return language; }

static char in_use[256], off[256];
static char *slot(const char *key) { return strcmp(key, "layouts") ? off : in_use; }
const char *config_get_copy(const char *section, const char *key, const char *fallback, char *out, size_t size) {
	(void)section;
	const char *value = slot(key)[0] ? slot(key) : fallback;
	if (!value)
		return NULL;
	snprintf(out, size, "%s", value);
	return out;
}
void config_set(const char *section, const char *key, const char *value) {
	(void)section;
	snprintf(slot(key), sizeof(in_use), "%s", value ? value : "");
}
bool config_save(void) { return true; }

int main(void) {
	// First boot, then the language is picked.
	assert(kblayout_in_use_count() == 1 && kblayout_default() == KB_LAYOUT_ENGLISH);
	language = "Russian";
	kblayout_language_changed();
	assert(kblayout_in_use_count() == 2 && kblayout_default() == KB_LAYOUT_RUSSIAN);
	assert(kblayout_is_in_use(KB_LAYOUT_ENGLISH) && kblayout_latin() == KB_LAYOUT_ENGLISH);
	language = "Deutsch";
	kblayout_language_changed();
	assert(kblayout_in_use_count() == 1 && kblayout_latin() == KB_LAYOUT_GERMAN);
	language = "Russian";
	kblayout_language_changed();

	// Russian alone is allowed, and a login is still typed in Latin.
	assert(kblayout_move_others(KB_LAYOUT_ENGLISH, 0));
	assert(kblayout_in_use_count() == 1 && kblayout_latin() == KB_LAYOUT_ENGLISH);
	// The last one stays, and the caller hears about it.
	assert(!kblayout_move_others(KB_LAYOUT_RUSSIAN, 0));
	assert(kblayout_in_use_count() == 1 && kblayout_default() == KB_LAYOUT_RUSSIAN);
	puts("kblayout_latin_test: ok");
	return 0;
}
