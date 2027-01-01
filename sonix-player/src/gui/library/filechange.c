#include "filechange.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include "src/gui/library/browser.h"
#include "src/gui/library/medialist.h"
#include "src/gui/nowplaying/cover.h"
#include "src/gui/nowplaying/player.h"
#include "src/gui/shell/gui.h"
#include "src/system/core/utils.h"
#include "src/system/library/covertone.h"
#include "src/system/library/library.h"
#include "src/system/playback/device_state.h"

typedef struct {
	int count;
	char *path[];
} changed_t;

static void changed_free(changed_t *of) {
	for (int i = 0; i < of->count; i++)
		free(of->path[i]);
	free(of);
}

// Back on the interface's thread: what was kept is gone, and whoever asks for a picture
// now has it made of the new one.
static void seen_to(void *user) {
	changed_t *of = user;
	device_state_t state;
	device_state_get(&state);
	for (int i = 0; i < of->count; i++)
		if (!state.live && !strcmp(state.current_file, of->path[i])) {
			device_state_reread_metadata(of->path[i]);
			player_file_changed();
		}
	browser_covers_changed();
	medialist_covers_changed();
	library_files_changed((const char *const *)of->path, of->count);
	changed_free(of);
}

static void *worker(void *user) {
	changed_t *of = user;
	thread_be_background("files changed");
	int64_t last = 0;
	for (int i = 0; i < of->count; i++) {
		char album[600];
		cover_thumb_forget(of->path[i]);
		int64_t id = library_track_album_value(of->path[i], album, sizeof(album)) ? covertone_album_id(album) : 0;
		if (id && id != last)
			covertone_look_again(id);
		last = id;
	}
	if (!gui_post(seen_to, of))
		changed_free(of);
	return NULL;
}

void filechange_tell(const char *const *paths, int count) {
	changed_t *of = count > 0 ? calloc(1, sizeof(*of) + (size_t)count * sizeof(char *)) : NULL;
	if (!of)
		return;
	for (int i = 0; i < count; i++)
		if ((of->path[of->count] = strdup(paths[i])))
			of->count++;
	pthread_t thread;
	if (of->count && pthread_create(&thread, NULL, worker, of) == 0)
		pthread_detach(thread);
	else
		changed_free(of);
}
