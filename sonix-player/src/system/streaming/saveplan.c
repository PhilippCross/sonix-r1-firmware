#include "saveplan.h"

#include <stdio.h>
#include <string.h>

#include "src/system/core/config.h"
#include "src/system/library/audiobookdb.h"
#include "src/system/library/library.h"
#include "src/system/streaming/podcastdl.h"
#include "src/system/streaming/streamsave.h"

#define SECTION "streaming"
#define CARD_ITSELF "/" // an empty value reads as one never set

static void default_root(char *out, size_t size) {
	int count = 0;
	char **names = library_scan_folders(&count);
	const char *folder = "Music";
	for (int i = 0; i < count; i++) {
		if (names[i] && names[i][0]) {
			folder = names[i];
			break;
		}
	}
	snprintf(out, size, "%s", folder);
	library_scan_folders_free(names, count);
}

void saveplan_get(saveplan_t *out) {
	char saved[CONFIG_VALUE_SIZE];
	config_get_copy(SECTION, "save_folder", "", saved, sizeof(saved));
	if (strcmp(saved, CARD_ITSELF) == 0) {
		out->root[0] = '\0';
	} else if (!audiobookdb_folder_normalise(saved, out->root, sizeof(out->root))) {
		default_root(out->root, sizeof(out->root)); // never chosen, or no folder a hand would have picked
	}
	long tracks = config_get_int(SECTION, "save_tracks", SAVEPLAN_TOGETHER);
	out->tracks = tracks >= 0 && tracks < SAVEPLAN_TRACKS_COUNT ? (saveplan_tracks_t)tracks : SAVEPLAN_TOGETHER;
	out->list_folder = config_get_int(SECTION, "save_list_folder", 1) != 0;
}

bool saveplan_set_root(const char *rel) {
	if (strlen(rel) >= SAVEPLAN_ROOT_MAX) {
		return false;
	}
	config_set(SECTION, "save_folder", rel[0] ? rel : CARD_ITSELF);
	config_save();
	return true;
}

void saveplan_set_tracks(saveplan_tracks_t tracks) {
	config_set_int(SECTION, "save_tracks", tracks);
	config_save();
}

void saveplan_set_list_folder(bool own) {
	config_set_int(SECTION, "save_list_folder", own ? 1 : 0);
	config_save();
}

void saveplan_service(const saveplan_t *plan, const char *card_root, const char *service, char *out, size_t size) {
	char root[600];
	snprintf(root, sizeof(root), "%.460s%s%s", card_root, plan->root[0] ? "/" : "", plan->root);
	streamsave_folder(root, service, out, size);
}

bool saveplan_track_folder(const saveplan_t *plan, const char *service_folder, const char *artist, int first, char *out, size_t size) {
	if (plan->tracks == SAVEPLAN_BY_ALBUM) {
		return false;
	}
	if (plan->tracks == SAVEPLAN_BY_ARTIST) {
		char name[200], folder[160];
		snprintf(name, sizeof(name), "%.*s", first > 0 && first < (int)sizeof(name) ? first : (int)sizeof(name) - 1, artist);
		podcastdl_safe_name(name, "Unknown Artist", folder, sizeof(folder));
		streamsave_folder(service_folder, folder, out, size);
	} else {
		snprintf(out, size, "%s", service_folder);
	}
	return true;
}

void saveplan_shown(const saveplan_t *plan, const char *service, const char *list, char *out, size_t size) {
	char name[200] = "";
	if (list && plan->list_folder) {
		streamsave_list_name(list, name, sizeof(name));
	}
	snprintf(out, size, "%s%s%s%s%s", plan->root, plan->root[0] ? "/" : "", service, name[0] ? "/" : "", name);
}
