// Which tracks keep a place of their own, and when it is taken up, left alone and
// let go of. The database and the clock are fixtures.
// cc -std=gnu11 -O1 -Wall -Wextra -I. tests/longplace_test.c -pthread -o /tmp/longplace && /tmp/longplace
#define clock_gettime longplace_test_clock
#include "src/system/playback/longplace.c"
#undef clock_gettime
#include <assert.h>

static long clock_s;
static double card = -1; // the place on the card, -1 for no row
static int writes, reads, switched = 1;

int longplace_test_clock(clockid_t id, struct timespec *out) {
	(void)id;
	out->tv_sec = clock_s;
	out->tv_nsec = 0;
	return 0;
}
long config_get_int(const char *section, const char *key, long fallback) {
	assert(!strcmp(section, "audiobook") && !strcmp(key, "long_places") && fallback == 1);
	return switched;
}
void config_set_int(const char *section, const char *key, long value) {
	(void)section;
	(void)key;
	switched = (int)value;
}
bool config_save(void) { return true; }
bool audiobookdb_get_position(const char *path, char *file, size_t size, double *seconds) {
	(void)path;
	assert(!file && !size);
	reads++;
	*seconds = card < 0 ? 0 : card;
	return card >= 0;
}
void audiobookdb_queue_position(const char *path, const char *file, double seconds) {
	assert(!strcmp(path, file));
	card = seconds;
	writes++;
}
void audiobookdb_save_position(const char *path, const char *file, double seconds) { audiobookdb_queue_position(path, file, seconds); }

static void load(const char *path, const char *genre, bool by_hand, double on_card) {
	card = on_card;
	writes = reads = 0;
	longplace_track_changed(path, genre, by_hand);
}

int main(void) {
	const char *mix = "/card/Music/Mix.flac";

	// A song costs nothing and keeps nothing.
	load(mix, "Rock", true, -1);
	longplace_note(mix, 100, 240, true);
	assert(!writes && !reads);

	// Twenty minutes: every thirty seconds, at once when told, nothing while still.
	load(mix, "Rock", true, -1);
	longplace_note(mix, 5, 1200, true);
	assert(!writes); // its first seconds are its beginning, and there was no row to change
	longplace_note(mix, 20, 1200, false);
	assert(!writes);
	clock_s += 30;
	longplace_note(mix, 50, 1200, false);
	assert(writes == 1 && card == 50);
	longplace_note(mix, 55, 1200, true);
	longplace_note(mix, 55, 1200, true);
	assert(writes == 2 && card == 55);
	longplace_note("/card/Music/Other.flac", 60, 1200, true); // the engine still on another file
	longplace_note(mix, 60, 0, true);							// its length not known yet
	assert(writes == 2);
	longplace_note(mix, 1160, 1200, true); // the last forty seconds
	assert(writes == 3 && card == 0 && longplace_resume_point(true) == 0);

	// Taken up by hand only; passed over by a queue until it has got past it.
	load(mix, "Rock", false, 700);
	assert(longplace_resume_point(false) == 0);
	longplace_note(mix, 300, 1500, true);
	longplace_flush(mix, 650, 1500);
	assert(!writes && card == 700);
	longplace_note(mix, 701, 1500, true);
	longplace_note(mix, 500, 1500, true); // from there on it is this listen's
	assert(writes == 2 && card == 500);
	load(mix, "Rock", true, 700);
	assert(longplace_resume_point(true) == 700);

	// Spoken word: whatever its length, by whatever road.
	const char *spoken_files[][2] = {
		{"/card/Music/Tale.m4b", ""},
		{"/card/Music/07.mp3", "Audiobook"},
		{"/card/Music/07.mp3", "\u0410\u0443\u0434\u0438\u043e\u043a\u043d\u0438\u0433\u0430"},
		{"/card/\u0410\u0443\u0434\u0438\u043e\u043a\u043d\u0438\u0433\u0438/Tale/07.mp3", ""},
		{"/card/\u041a\u043d\u0438\u0433\u0438/Tale/07.mp3", ""},
		{"/card/books/07.mp3", ""},
	};
	for (size_t i = 0; i < sizeof(spoken_files) / sizeof(spoken_files[0]); i++) {
		load(spoken_files[i][0], spoken_files[i][1], false, 200);
		assert(longplace_resume_point(false) == 200);
		longplace_note(spoken_files[i][0], 210, 400, true);
		assert(card == 210);
		longplace_note(spoken_files[i][0], 370, 400, true); // a short chapter ends in its last twentieth
		assert(card == 370);
		longplace_note(spoken_files[i][0], 381, 400, true);
		assert(card == 0);
	}
	const char *not_spoken[] = {"/card/Music/Books on Tape/07.mp3", "/card/Music/books.mp3", "/card/Music/\u041a\u043d\u0438\u0433\u0430 \u0434\u0436\u0443\u043d\u0433\u043b\u0435\u0439/07.mp3"};
	for (size_t i = 0; i < sizeof(not_spoken) / sizeof(not_spoken[0]); i++) {
		load(not_spoken[i], "Soundtrack", false, 200);
		assert(longplace_resume_point(false) == 0);
		longplace_note(not_spoken[i], 210, 400, true);
		assert(!writes);
	}

	// Nothing loaded here, and the switch.
	load(NULL, NULL, false, 200);
	longplace_note(mix, 300, 1500, true);
	assert(!writes && longplace_resume_point(true) == 0);
	load(mix, "", true, 200);
	longplace_set_enabled(false); // with it playing
	longplace_note(mix, 300, 1500, true);
	load(mix, "", true, 200);
	longplace_note(mix, 300, 1500, true);
	assert(!writes && longplace_resume_point(true) == 0);
	puts("PASS long recordings and spoken word keep a place; songs, a passing queue and the switch do not touch it");
	return 0;
}
