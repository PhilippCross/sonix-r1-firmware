#define _GNU_SOURCE 1 // strcasestr

#include "savelist.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "src/system/library/playlists.h"
#include "src/system/streaming/streamsave.h"

// Whether `file` is this service's, from an earlier time, or nobody's yet.
static bool ours(const char *file, const char *name, const char *service) {
	FILE *f = fopen(file, "r");
	if (!f) {
		return !playlists_exists(name);
	}
	char line[1400], folder[64];
	snprintf(folder, sizeof(folder), "/%s/", service);
	bool saved = false, same = false;
	while (!same && fgets(line, sizeof(line), f)) {
		saved = saved || strncmp(line, "#SONIX-LIST", 11) == 0;
		if (line[0] != '#') {
			same = saved && strcasestr(line, folder) != NULL;
			break;
		}
	}
	fclose(f);
	return same;
}

void savelist_file(const char *card_root, const char *service, const char *title, char *out, size_t size) {
	char name[200], folder[500];
	streamsave_list_name(title, name, sizeof(name));
	snprintf(folder, sizeof(folder), "%s/Playlist", card_root);
	mkdir(folder, 0755); // there already, mostly
	snprintf(out, size, "%s/%s.m3u8", folder, name);
	if (!ours(out, name, service)) {
		snprintf(out, size, "%s/%s (%s).m3u8", folder, name, service);
	}
}

// Whether the player's playlist has nothing but what the last save put there: its
// tracks, in their order, stand in the file of that time. What is only missing from it
// comes back, as the listener has asked for the whole list again.
static bool untouched(const char *name, const char *file) {
	if (!playlists_exists(name)) {
		return true;
	}
	FILE *f = fopen(file, "r");
	if (!f) {
		return false;
	}
	char **paths = NULL;
	int count = playlists_load(name, &paths, NULL, NULL);
	int at = 0;
	int root = (int)(strrchr(file, '/') - file) - (int)strlen("/Playlist");
	char line[1400], path[1900];
	while (at < count && fgets(line, sizeof(line), f)) {
		line[strcspn(line, "\r\n")] = '\0';
		if (strncmp(line, "../", 3) != 0) {
			continue;
		}
		snprintf(path, sizeof(path), "%.*s/%s", root, file, line + 3);
		at += strcmp(path, paths[at]) == 0;
	}
	fclose(f);
	playlists_free_list(paths, count > 0 ? count : 0);
	return at == count;
}

void savelist_publish(const char *file, bool whole) {
	char name[200];
	const char *slash = strrchr(file, '/');
	snprintf(name, sizeof(name), "%s", slash ? slash + 1 : file);
	char *dot = strrchr(name, '.');
	if (dot) {
		*dot = '\0';
	}
	bool follows = untouched(name, file);
	streamsave_order_end(file, whole);
	if (access(file, F_OK) != 0) {
		return; // nothing of the list came
	}
	playlists_import_result_t result;
	if (!follows) {
		printf("savelist: the playlist %s has been changed by hand, left as it is\n", name);
	} else if (!playlists_import(file, true, &result)) {
		printf("savelist: %s not taken into the playlists, to be imported by hand\n", file);
	}
}
