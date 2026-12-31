#ifndef SAVELIST_H
#define SAVELIST_H

#include <stdbool.h>
#include <stddef.h>

// The order of a saved list whose tracks went among the others, by artist or by album
// (saveplan.h), and so have no folder that could keep it:
//
//   <card>/Playlist/<Playlist>.m3u8
//
// an ordinary playlist for a computer, beside the player's own backups, and with it a
// playlist of the player's, in Music > Playlists. Saved again, it follows the service's
// -- unless the listener has put something of their own into it: then only the file is
// new, for Import. Worker threads.

// The file, its folder made; for the streamsave_order_ calls. Where the name is taken --
// by a list of another service, by a playlist or a file of the listener's own -- it is
// "<Playlist> (<service>)".
void savelist_file(const char *card_root, const char *service, const char *title, char *out, size_t size);
// streamsave_order_end(), and the player's playlist after it.
void savelist_publish(const char *file, bool whole);

#endif /* SAVELIST_H */
