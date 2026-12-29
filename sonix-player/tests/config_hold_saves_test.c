// A drag along a slider writes the settings file once, at its end; a hold
// nobody ends does not keep the file unwritten for ever.
// cc -O2 -std=gnu11 -Wall -Wextra -Werror -pthread -I. tests/config_hold_saves_test.c
// -Wl,--wrap=clock_gettime -Wl,--wrap=rename -o /tmp/config-hold-saves-test
#include "src/system/core/config.c"
#include <assert.h>

static long clock_ms = 1000;
int __wrap_clock_gettime(clockid_t id, struct timespec *out) {
	(void)id;
	out->tv_sec = clock_ms / 1000;
	out->tv_nsec = clock_ms % 1000 * 1000000;
	return 0;
}
static int writes;
int __real_rename(const char *from, const char *to);
int __wrap_rename(const char *from, const char *to) {
	writes++;
	return __real_rename(from, to);
}

int main(void) {
	char dir[] = "/tmp/config-hold-XXXXXX", path[64];
	assert(mkdtemp(dir));
	snprintf(path, sizeof(path), "%s/config.ini", dir);
	config_init(path);

	config_hold_saves(true);
	int before = writes;
	for (int i = 0; i < 40; i++) {
		config_set_int("power", "brightness", i);
		assert(config_save());
	}
	assert(writes == before && config_get_int("power", "brightness", -1) == 39);
	config_hold_saves(false);
	assert(writes == before + 1);
	config_hold_saves(false); // no hold, nothing to write
	assert(writes == before + 1);

	// The release that never came: a save goes through every ten seconds.
	config_hold_saves(true);
	config_set_int("power", "brightness", 50);
	config_save();
	assert(writes == before + 1);
	clock_ms += 10000;
	config_set_int("power", "brightness", 51);
	config_save();
	assert(writes == before + 2);
	config_set_int("power", "brightness", 52);
	config_save();
	assert(writes == before + 2);
	config_hold_saves(false);
	assert(writes == before + 3);

	unlink(path);
	rmdir(dir);
	puts("config_hold_saves_test: ok");
	return 0;
}
