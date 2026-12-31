// cc -std=gnu11 -Wall -Wextra -I. tests/listenlog_test.c -lpthread -o /tmp/listenlog_test
// The log of what was listened to: one line a listening, pieces of a long one, a pause, a
// track again, what came before the log, a card that does not take it and one that goes.
#include <assert.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static double test_now = 1000;
static long long test_date = 1798700000; // 31 December 2026
static int test_clock(clockid_t id, struct timespec *out) {
	(void)id;
	*out = (struct timespec){(time_t)test_now, 0};
	return 0;
}
static time_t test_time(time_t *out) {
	(void)out;
	return (time_t)(test_date + (long long)test_now);
}
#define clock_gettime test_clock
#define time test_time
#include "src/system/plugins/listenlog.c"
#undef clock_gettime
#undef time

static char root[64];
static bool wanted = true, set = true;
static int history = 2;
bool plugins_listen(void) { return wanted; }
bool clock_is_set(void) { return set; }
const char *storage_sd_root(void) { return root; }
bool library_is_open(void) { return true; }
bool library_scan_running(void) { return false; }
void thread_be_low_priority(const char *what) { (void)what; }
void audio_get_stream_info(int *rate, int *channels) { *rate = 96000, *channels = 2; }
int audio_get_stream_bits(void) { return 24; }
void audio_get_stream_codec(char *out, size_t size) { snprintf(out, size, "FLAC"); }
const stream_provider_t *stream_provider_for_path(const char *path) {
	static const stream_provider_t yandex = {.id = "yandex"};
	return strstr(path, "/yandex/") ? &yandex : NULL;
}
library_quality_t library_track_quality(const char *path, int *rate, int *bits) {
	(void)path;
	*rate = 44100, *bits = 16;
	return LIBRARY_QUALITY_CD;
}
library_quality_t library_track_quality_length(const char *path, uint32_t *ms) {
	(void)path;
	*ms = 200000;
	return LIBRARY_QUALITY_CD;
}
bool library_track_album_value(const char *path, char *out, size_t size) {
	(void)path;
	snprintf(out, size, "Old");
	return true;
}
bool library_album_info(const char *album, library_album_info_t *out) {
	(void)album;
	snprintf(out->genre, sizeof(out->genre), "Rock");
	out->year = 1971;
	return true;
}
int library_history_items(library_history_item_t **out) {
	*out = calloc(2, sizeof(**out));
	(*out)[0] = (library_history_item_t){1, 1798000000};
	(*out)[1] = (library_history_item_t){2, 1798000050};
	return history;
}
bool library_history_entry(long long id, char *path, size_t ps, char *name, size_t ns, char *artist, size_t as) {
	snprintf(path, ps, "%s/%s", root, id == 1 ? "a.flac" : ".local/yandex/7.mp3");
	snprintf(name, ns, "Track %lld", id);
	snprintf(artist, as, "Artist");
	return true;
}

static char *all(const char *name) {
	static char text[20000];
	char path[200];
	snprintf(path, sizeof(path), "%s/.local/listens/%s", root, name);
	FILE *file = fopen(path, "r");
	text[file ? fread(text, 1, sizeof(text) - 1, file) : 0] = '\0';
	if (file)
		fclose(file);
	return text;
}

static double place;
static void play(const char *file, const char *title, int secs, bool on) {
	char path[200];
	snprintf(path, sizeof(path), "%s/%s", root, file);
	listenlog_now_t now = {.playing = on, .source = file[0] ? "card" : "radio", .file = file[0] ? path : "", .duration = file[0] ? 300 : 0, .title = title, .artist = "A\tB", .album = "", .genre = ""};
	for (int i = 0; i < secs; i++) {
		now.position = place;
		listenlog_note(&now);
		test_now++;
		place += on;
	}
}

static int lines(const char *text) {
	int n = 0;
	for (; *text; text++)
		n += *text == '\n';
	return n;
}

int main(void) {
	char command[200];
	setenv("TZ", "UTC", 1);
	strcpy(root, "/tmp/listenlog_XXXXXX");
	assert(mkdtemp(root));

	// Nobody asks: nothing is written.
	wanted = false;
	play("one.flac", "One", 100, true);
	listenlog_flush();
	snprintf(command, sizeof(command), "%s/.local", root);
	assert(access(command, F_OK));
	mkdir(command, 0755);

	// What there was before, then a track of 100 seconds, one passed by, one twice.
	wanted = true;
	place = 0, play("one.flac", "One", 101, true);
	place = 0, play("two.flac", "Two", 2, true);
	place = 0, play("three.flac", "Three", 61, true);
	place = 0, play("three.flac", "Three", 31, true);
	listenlog_flush();
	char *text = all("history.tsv");
	assert(lines(text) == 2 && strstr(text, "1798000000\t50\t200\th\tcard\tflac\t44100\t16\tTrack 1\tArtist\tOld\tRock\t1971\ta.flac\n"));
	assert(strstr(text, "\t200\t200\th\tyandex\tmp3\t") && strstr(text, "\t.local/yandex/7.mp3\n"));
	text = all("2026-12.tsv");
	assert(strstr(text, "\t100\t300\t\tcard\tFLAC\t96000\t24\tOne\tA B\t\t\t0\tone.flac\n") && !strstr(text, "Two"));
	assert(lines(text) == 3 && strstr(text, "\t60\t300\t\tcard") && strstr(text, "\t30\t300\tc\tcard"));

	// A pause is not listening; after a long one what there was is on the card.
	place = 0, play("four.flac", "Four", 51, true);
	play("four.flac", "Four", 130, false);
	usleep(200000);
	assert(strstr(all("2026-12.tsv"), "\t50\t300\tc\tcard\tFLAC\t96000\t24\tFour"));
	play("four.flac", "Four", 21, true);
	// A station goes in pieces of ten minutes.
	play("", "Radio", 1300, true);
	listenlog_flush();
	text = all("2026-12.tsv");
	assert(strstr(text, "\t20\t300\t\tcard\tFLAC\t96000\t24\tFour") && strstr(text, "\t600\t0\tc\tradio") && lines(text) == 8);

	// No calendar: apart from the rest.
	set = false;
	place = 0, play("five.flac", "Five", 20, true);
	listenlog_flush();
	assert(lines(all("0000-00.tsv")) == 1);
	set = true;

	// A card that takes nothing for a while loses nothing.
	snprintf(command, sizeof(command), "mv %s/.local %s/away", root, root);
	assert(!system(command));
	place = 0, play("six.flac", "Six", 40, true);
	place = 0, play("seven.flac", "Seven", 40, true);
	usleep(200000);
	snprintf(command, sizeof(command), "mv %s/away %s/.local", root, root);
	assert(!system(command));
	play("seven.flac", "Seven", 100, true);
	usleep(200000);
	assert(strstr(all("2026-12.tsv"), "\tSix\t"));
	listenlog_flush();
	assert(strstr(all("2026-12.tsv"), "\t139\t300\tc\tcard\tFLAC\t96000\t24\tSeven"));
	assert(lines(all("history.tsv")) == 2);

	snprintf(command, sizeof(command), "rm -r /tmp/%s", root + 5);
	assert(!system(command));
	puts("listenlog_test: ok");
	return 0;
}
