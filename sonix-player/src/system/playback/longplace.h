#ifndef LONGPLACE_H
#define LONGPLACE_H

#include <stdbool.h>

// Where a long recording was left, for the files that are no book's.
//
// A book in the audiobook folder keeps its place through audiobook.h. But a
// book is just as often one long file among the music, or an .m4b opened from
// Files, and all such a file had was the one last track the player comes back
// to after a restart: a song played in between took it. So a recording keeps a
// place of its own, a row each beside the books' (audiobookdb.h), when it is
//
//   spoken word, whatever its length: an .m4b, a file tagged as an audiobook
//   or speech, or one under a folder named for books; or
//
//   anything twenty minutes or longer.
//
// Spoken word is picked up by whatever road it is reached. The merely long --
// it may be a symphony -- only when it is started by hand: a queue that comes to
// it by itself plays it from its beginning, as any track, and leaves the place
// alone until it has got past it, or a book dealt in the middle of shuffled
// music would lose where it was left.
//
// [audiobook] long_places, on unless switched off. The functions below may be
// called for any track; the ones that do not qualify cost a comparison.

bool longplace_enabled(void);
void longplace_set_enabled(bool on);

// The track loaded now, with the genre its tags give; NULL when it is a book, a
// stream, an episode -- anything with a place of its own or none at all.
// `by_hand`: started by the user rather than by the queue.
void longplace_track_changed(const char *path, const char *genre, bool by_hand);

// Where the track named above should start, in seconds: where it was left, and 0
// for the beginning -- it never was, was heard to its end, was left in its
// first seconds, or was not asked for by hand and is no spoken word.
double longplace_resume_point(bool by_hand);

// How far the loaded track has got. Written every thirty seconds, and at once
// with `now` (a pause, a change of track); the background writer takes both.
// Ignored when `path` is not the track named above.
void longplace_note(const char *path, double seconds, double total, bool now);

// The same, written before returning: the power going off, the card going away.
void longplace_flush(const char *path, double seconds, double total);

#endif /* LONGPLACE_H */
