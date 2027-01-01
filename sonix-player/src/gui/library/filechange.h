#ifndef GUI_FILECHANGE_H
#define GUI_FILECHANGE_H

// Tracks on the card whose tags or picture were changed from inside the player, by a
// plugin: everything that shows them is told -- the index, the kept thumbnails, the
// albums' colours, the player when it is the one playing.
//
// `paths` are the files' full ones, copied. Interface's thread; the work is done on
// another.
void filechange_tell(const char *const *paths, int count);

#endif
