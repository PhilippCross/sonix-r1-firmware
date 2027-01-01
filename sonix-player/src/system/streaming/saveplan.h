#ifndef SAVEPLAN_H
#define SAVEPLAN_H

#include <stdbool.h>
#include <stddef.h>

// Where on the card the music saved from the services goes ("Settings > Saving to the
// card"): the folder chosen, and in it, per service,
//
//   <folder>/<service>/<Artist - Title>.<ext>                             together
//   <folder>/<service>/<Artist>/<Artist - Title>.<ext>                    by artist
//   <folder>/<service>/<Album artist>/<Album (Year)>/<NN - Title>.<ext>   by album
//
// A list has a folder of its own, <folder>/<service>/<Playlist>/, or its tracks go
// where single ones do; its order is then in the Playlist folder (savelist.h). An album
// saved whole always goes by album.
//
// [streaming] save_folder, save_tracks, save_list_folder. What is saved already stays
// where it is when these change.

#define SAVEPLAN_ROOT_MAX 128 // the config's value length, terminator included

typedef enum {
	SAVEPLAN_TOGETHER,
	SAVEPLAN_BY_ARTIST,
	SAVEPLAN_BY_ALBUM,
	SAVEPLAN_TRACKS_COUNT,
} saveplan_tracks_t;

typedef struct {
	char root[SAVEPLAN_ROOT_MAX]; // relative to the card; "" is the card itself
	saveplan_tracks_t tracks;
	bool list_folder;
} saveplan_t;

// As it is set now. The folder never chosen: the first of those the library's scan is
// limited to, else "Music". Any thread; what is queued keeps the plan of its moment.
void saveplan_get(saveplan_t *out);

// Interface thread. False when the folder's path is too long to keep.
bool saveplan_set_root(const char *rel);
void saveplan_set_tracks(saveplan_tracks_t tracks);
void saveplan_set_list_folder(bool own);

// The service's folder, absolute, as the card spells it.
void saveplan_service(const saveplan_t *plan, const char *card_root, const char *service, char *out, size_t size);

// The folder a track goes to: `service_folder`, or the artist's in it. False when its
// place is its album's. `first`: how much of `artist` is the first of several, 0 all.
bool saveplan_track_folder(const saveplan_t *plan, const char *service_folder, const char *artist, int first, char *out, size_t size);

// "Music/yandex", with "/<list>" after it when the list has a folder of its own (NULL:
// no list): for a message.
void saveplan_shown(const saveplan_t *plan, const char *service, const char *list, char *out, size_t size);

#endif /* SAVEPLAN_H */
