#ifndef STREAMSAVE_H
#define STREAMSAVE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// What the services' savers (yandexdl.c, zvukdl.c) share for tracks saved one by
// one and by the list:
//
//   <music>/<service>/<Artist - Title>.<ext>              a track on its own
//   <music>/<service>/<Playlist>/<Artist - Title>.<ext>   the tracks of a list
//
// (or by artist, or by album: saveplan.h). Such a folder holds tracks of many albums, so
// there is no cover.jpg in it: the cover goes into each file. And it is played in the order of the list, not of the
// albums the tracks come from: that order is <Playlist>/<Playlist>.m3u8, an ordinary
// playlist for a computer, and what folderorder.c goes by here.
//
// Worker threads; no state of its own.

// The folder of a list: its name without what FAT forbids.
void streamsave_list_name(const char *title, char *out, size_t size);
// "Artist - Title", without what FAT forbids. `id` when there is no title.
void streamsave_name(const char *artist, const char *title, const char *id, char *out, size_t size);

// <music>/<service>, spelled as the card has it already: FAT finds "Zvuk" by "zvuk",
// but the library knows its files by the folder's own spelling.
void streamsave_folder(const char *music, const char *service, char *out, size_t size);

// Whether the card has room for one more lossless track.
bool streamsave_room(const char *card_root);

// A cover as a FLAC metadata block (header included, never the last one) and as an
// ID3v2.4 frame. The caller frees *out; false when it does not fit one.
bool streamsave_flac_picture(const void *image, size_t len, uint8_t **out, size_t *out_len);
bool streamsave_id3_picture(const void *image, size_t len, uint8_t **out, size_t *out_len);
bool streamsave_is_png(const void *image, size_t len);
// Whether FLAC metadata blocks (headers included) have a picture among them.
bool streamsave_has_picture(const uint8_t *blocks, size_t len);

// The list of a folder: <folder>/<its name>.m3u8.
void streamsave_order_file(const char *folder, char *out, size_t size);
// The order of a list, written into `file` as its tracks come. begin() starts it over,
// add() adds the track at `path` by its way from there, and end() puts it in place --
// unless it is not `whole` and the one there knows more tracks, from an earlier time.
void streamsave_order_begin(const char *file);
void streamsave_order_add(const char *file, const char *path, const char *artist, const char *title, int seconds);
void streamsave_order_end(const char *file, bool whole);

// Where names[i] stands in the folder's list, from 1; 0: not in it. False when the
// folder has no such list -- an .m3u8 somebody else put there is not one.
bool streamsave_order_read(const char *folder, const char *const *names, size_t count, uint16_t *out);

// Removes the list of a folder no track is left in.
void streamsave_order_remove(const char *folder);
// Whether `name` is the list of `folder`.
bool streamsave_order_is(const char *folder, const char *name);

#endif /* STREAMSAVE_H */
