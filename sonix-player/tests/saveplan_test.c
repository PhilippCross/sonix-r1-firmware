// Where on the card a saved track goes, and how far the saving has got (saveplan.c, saveprogress.c).
// cc -std=gnu11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -DSONIX_ZVUK=1 -I. tests/saveplan_test.c src/system/streaming/saveplan.c src/system/streaming/saveprogress.c -o /tmp/saveplan_test && /tmp/saveplan_test
#include "src/system/streaming/saveplan.h"
#include "src/system/streaming/saveprogress.h"
#include "src/system/streaming/yandexdl.h"
#include "src/system/streaming/zvukdl.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// --- what the two call ---

static char kept_folder[200];
static long kept_tracks, kept_list = 1;
static const char *scanned; // the one folder the library is limited to, NULL for all

const char *config_get_copy(const char *section, const char *key, const char *fallback, char *out, size_t size) {
	assert(!strcmp(section, "streaming") && !strcmp(key, "save_folder"));
	snprintf(out, size, "%s", kept_folder[0] ? kept_folder : fallback);
	return out;
}
long config_get_int(const char *section, const char *key, long fallback) {
	(void)section, (void)fallback;
	return !strcmp(key, "save_tracks") ? kept_tracks : kept_list;
}
void config_set(const char *section, const char *key, const char *value) {
	(void)section, (void)key;
	snprintf(kept_folder, sizeof(kept_folder), "%s", value);
}
void config_set_int(const char *section, const char *key, long value) {
	(void)section;
	*(!strcmp(key, "save_tracks") ? &kept_tracks : &kept_list) = value;
}
void config_save(void) {}
bool audiobookdb_folder_normalise(const char *in, char *out, size_t size) { // enough of it
	snprintf(out, size, "%s", in);
	return in[0] && !strstr(in, "..");
}
char **library_scan_folders(int *count) {
	*count = scanned ? 1 : 0;
	char **names = scanned ? malloc(sizeof(*names)) : NULL;
	if (names)
		names[0] = strdup(scanned);
	return names;
}
void library_scan_folders_free(char **names, int count) {
	for (int i = 0; i < count; i++)
		free(names[i]);
	free(names);
}
void podcastdl_safe_name(const char *title, const char *fallback, char *out, size_t size) {
	size_t n = 0;
	for (const char *p = title; *p && n + 1 < size; p++)
		if (!strchr("/?", *p))
			out[n++] = *p;
	out[n] = '\0';
	if (!n)
		snprintf(out, size, "%s", fallback);
}
void streamsave_folder(const char *parent, const char *name, char *out, size_t size) { snprintf(out, size, "%s/%s", parent, name); }
void streamsave_list_name(const char *title, char *out, size_t size) { podcastdl_safe_name(title, "Playlist", out, size); }

static yandexdl_status_t yandex;
static zvukdl_status_t zvuk;
void yandexdl_status(yandexdl_status_t *out) { *out = yandex; }
void zvukdl_status(zvukdl_status_t *out) { *out = zvuk; }

// ---

static const char *track(const saveplan_t *plan, const char *artist, int first) {
	static char service[300], folder[500];
	saveplan_service(plan, "/card", "yandex", service, sizeof(service));
	return saveplan_track_folder(plan, service, artist, first, folder, sizeof(folder)) ? folder : "its album";
}

static const char *shown(const saveplan_t *plan, const char *list) {
	static char text[300];
	saveplan_shown(plan, "yandex", list, text, sizeof(text));
	return text;
}

int main(void) {
	saveplan_t plan;
	saveplan_get(&plan); // nothing chosen: as it was before there was a choice
	assert(!strcmp(plan.root, "Music") && plan.tracks == SAVEPLAN_TOGETHER && plan.list_folder);
	assert(!strcmp(track(&plan, "A, B", 1), "/card/Music/yandex"));
	assert(!strcmp(shown(&plan, NULL), "Music/yandex") && !strcmp(shown(&plan, "Road / trip?"), "Music/yandex/Road  trip"));
	scanned = "Tunes";
	saveplan_get(&plan);
	assert(!strcmp(plan.root, "Tunes"));

	assert(saveplan_set_root("From the net/Services"));
	saveplan_set_tracks(SAVEPLAN_BY_ARTIST);
	saveplan_set_list_folder(false);
	saveplan_get(&plan);
	assert(!strcmp(plan.root, "From the net/Services"));
	assert(!strcmp(track(&plan, "AC/DC, Guest", 5), "/card/From the net/Services/yandex/ACDC"));
	assert(!strcmp(track(&plan, "Earth, Wind", 0), "/card/From the net/Services/yandex/Earth, Wind")); // one name, a comma in it
	assert(!strcmp(track(&plan, "", 0), "/card/From the net/Services/yandex/Unknown Artist"));
	assert(!strcmp(shown(&plan, "List"), "From the net/Services/yandex")); // no folder of its own
	saveplan_set_tracks(SAVEPLAN_BY_ALBUM);
	assert(saveplan_set_root("")); // the card itself, which is not "never chosen"
	saveplan_get(&plan);
	assert(!plan.root[0] && !strcmp(track(&plan, "A", 0), "its album") && !strcmp(shown(&plan, NULL), "yandex"));
	char service[100];
	saveplan_service(&plan, "/card", "zvuk", service, sizeof(service));
	assert(!strcmp(service, "/card/zvuk"));

	char far[SAVEPLAN_ROOT_MAX + 1];
	memset(far, 'x', sizeof(far));
	far[SAVEPLAN_ROOT_MAX] = '\0';
	assert(!saveplan_set_root(far));
	snprintf(kept_folder, sizeof(kept_folder), "../out"); // by hand: not out of the card
	kept_tracks = 9;
	saveplan_get(&plan);
	assert(!strcmp(plan.root, "Tunes") && plan.tracks == SAVEPLAN_TOGETHER);

	// The ring.
	assert(saveprogress_percent() == SAVEPROGRESS_NONE);
	yandex = (yandexdl_status_t){.active = true, .queued = 0, .percent = -1};
	assert(saveprogress_percent() == 0);
	yandex.percent = 40; // one file: its own
	assert(saveprogress_percent() == 40);
	yandex.percent = 100;
	assert(saveprogress_percent() == 99); // closed only when all of it is there
	yandex = (yandexdl_status_t){.active = true, .done = 1, .failed = 1, .queued = 1, .percent = 50};
	assert(saveprogress_percent() == 62);
	zvuk = (zvukdl_status_t){.active = true, .queued = 3, .percent = 50};
	assert(saveprogress_percent() == 37); // 3 files of 8
	yandex.stopped = true; // called off, the file in hand not yet let go
	assert(saveprogress_percent() == 12);
	zvuk = (zvukdl_status_t){.done = 4, .percent = -1};
	assert(saveprogress_percent() == SAVEPROGRESS_DONE);
	zvuk = (zvukdl_status_t){.failed = 4, .percent = -1};
	assert(saveprogress_percent() == SAVEPROGRESS_NONE); // nothing to close it for
	puts("PASS: the folder, by artist, by album, lists, the default, the ring");
	return 0;
}
