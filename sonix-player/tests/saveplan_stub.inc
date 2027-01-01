// For the tests that build a service's downloader by itself: the music goes where it goes
// until the listener says otherwise. saveplan.c has a test of its own.
#include "src/system/streaming/savelist.h"
#include "src/system/streaming/saveplan.h"
#include "src/system/streaming/streamsave.h"

static const saveplan_t PLAN = {.root = "Music", .tracks = SAVEPLAN_TOGETHER, .list_folder = true};
void saveplan_get(saveplan_t *out) { *out = PLAN; }
void saveplan_service(const saveplan_t *plan, const char *card_root, const char *service, char *out, size_t size) {
	char music[600];
	snprintf(music, sizeof(music), "%.460s/%s", card_root, plan->root);
	streamsave_folder(music, service, out, size);
}
bool saveplan_track_folder(const saveplan_t *plan, const char *service_folder, const char *artist, int first, char *out, size_t size) {
	(void)plan, (void)artist, (void)first;
	snprintf(out, size, "%s", service_folder);
	return true;
}
void saveplan_shown(const saveplan_t *plan, const char *service, const char *list, char *out, size_t size) {
	snprintf(out, size, "%s/%s%s%s", plan->root, service, list ? "/" : "", list ? list : "");
}
void savelist_file(const char *card_root, const char *service, const char *title, char *out, size_t size) {
	(void)service;
	snprintf(out, size, "%s/Playlist/%s.m3u8", card_root, title);
}
void savelist_publish(const char *file, bool whole) { streamsave_order_end(file, whole); }
