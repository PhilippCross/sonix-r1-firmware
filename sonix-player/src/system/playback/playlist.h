#ifndef PLAYLIST_H
#define PLAYLIST_H

#include "src/system/library/library.h"

#include <stdbool.h>
#include <stddef.h>

// How playback proceeds when a track finishes. Two choices in one number: the
// order the queue plays in (as listed, or dealt at random) and what repeats
// (nothing, the queue, the track). It is saved as the number, so what a number
// means never changes and new ones go at the end.
typedef enum {
	PLAYBACK_MODE_NORMAL,	  // play through the queue, then stop
	PLAYBACK_MODE_REPEAT_ALL, // loop the whole queue
	PLAYBACK_MODE_REPEAT_ONE, // loop the current track
	PLAYBACK_MODE_SHUFFLE,	  // random order within the queue, once through
	// Shuffle that keeps going: at the end of the deal the queue is dealt again
	// rather than stopping. A new deal each round and not the old one over
	// again -- what repeats is the shuffling, and the same random sequence for
	// ever is random exactly once.
	PLAYBACK_MODE_SHUFFLE_REPEAT,
	// The track over and over, in a queue that is shuffled when it is left.
	PLAYBACK_MODE_SHUFFLE_REPEAT_ONE,
	PLAYBACK_MODE_COUNT
} playback_mode_t;

typedef enum {
	PLAYBACK_REPEAT_OFF,
	PLAYBACK_REPEAT_LIST,
	PLAYBACK_REPEAT_TRACK,
} playback_repeat_t;

// The two choices a mode is made of, and the mode two choices make.
static inline bool playback_mode_shuffles(playback_mode_t mode) {
	return mode == PLAYBACK_MODE_SHUFFLE || mode == PLAYBACK_MODE_SHUFFLE_REPEAT || mode == PLAYBACK_MODE_SHUFFLE_REPEAT_ONE;
}
static inline playback_repeat_t playback_mode_repeat(playback_mode_t mode) {
	return mode == PLAYBACK_MODE_REPEAT_ALL || mode == PLAYBACK_MODE_SHUFFLE_REPEAT		  ? PLAYBACK_REPEAT_LIST
		   : mode == PLAYBACK_MODE_REPEAT_ONE || mode == PLAYBACK_MODE_SHUFFLE_REPEAT_ONE ? PLAYBACK_REPEAT_TRACK
																						  : PLAYBACK_REPEAT_OFF;
}
static inline playback_mode_t playback_mode_of(bool shuffle, playback_repeat_t repeat) {
	switch (repeat) {
	case PLAYBACK_REPEAT_LIST:
		return shuffle ? PLAYBACK_MODE_SHUFFLE_REPEAT : PLAYBACK_MODE_REPEAT_ALL;
	case PLAYBACK_REPEAT_TRACK:
		return shuffle ? PLAYBACK_MODE_SHUFFLE_REPEAT_ONE : PLAYBACK_MODE_REPEAT_ONE;
	case PLAYBACK_REPEAT_OFF:
	default:
		return shuffle ? PLAYBACK_MODE_SHUFFLE : PLAYBACK_MODE_NORMAL;
	}
}

// Builds the queue from every playable file in `folder`, ordered the same way
// the browser lists them (case-insensitive alphabetical). `selected_filename`
// is the bare name (not a full path) that becomes the current track; if it
// isn't found, the current index falls back to 0. The playback mode is left
// unchanged. This is a *folder* queue: device_state may rebuild it from the
// disk when it drifts.
void playlist_load_folder(const char *folder, const char *selected_filename);

// Builds the queue from an explicit list of full paths -- what the library
// index pages hand over, so next/prev walk the list the track was picked
// from, not its folder. `start_index` is the entry to start at. This is a
// *custom* queue: it is never replaced behind the user's back.
void playlist_load_paths(const char *const *list, int count, int start_index);

// The same, for a queue whose order is part of its meaning: podcast episodes,
// newest first going back in time. Neither shuffle nor repeat touches it --
// shuffling a sequence breaks it rather than reordering it. Stops at the end,
// like a normal queue.
void playlist_load_paths_ordered(const char *const *list, int count, int start_index);

// Declares the queue already loaded to be such a sequence after all: playback
// has landed on a file that turns out to be part of an audiobook, and the
// queue was built -- a folder's files, a restored queue -- before anybody knew
// it. A shuffle dealt before that is undone and the listed order comes back,
// without moving off the playing track.
void playlist_order_sequence(void);

// Puts `path` into the queue right after the track playing now ("add to
// queue"). Adding a second track puts it after the first one added, a third
// after the second, and so on -- tracks queued this way keep the order they
// were chosen in instead of each one jumping the last.
//
// The chain resets as soon as playback moves on: once the queued tracks start
// coming up, the next addition goes right after whatever is playing then,
// which is where the user is looking.
//
// The queue becomes a custom one, because a folder queue can be rebuilt from
// the directory at any moment and that would quietly throw the addition away.
// Returns false only when the track could not be stored (out of memory).
//
// "Play next" is a promise that holds across a change of order: switching
// shuffle on or off, or a rescan rebuilding a library queue, deals everything
// else again but puts the tracks queued this way and not yet played back right
// after the playing one, in the order they were queued. Repeat-one still
// repeats the playing track: the queued ones come up when it is skipped.
bool playlist_insert_next(const char *path);

// Where queued tracks go.
typedef enum {
	PLAYLIST_QUEUE_NEXT, // "Play next": after the track playing, as above
	PLAYLIST_QUEUE_END,	 // "Add to end of queue": after everything already there
} playlist_queue_where_t;

// Queues a set of tracks at once, in the order given: what the menus and the
// selection bars use for an album, an artist or a chosen handful. One pass
// over the queue for the whole set rather than one per track. NEXT behaves as
// playlist_insert_next() for each in turn; END appends to the playback order --
// under shuffle that is the end of the current deal, played last, and a deal
// dealt afresh (shuffle switched on, shuffle-repeat coming round) mixes them
// in with the rest, since they carry no promise. With nothing queued the set
// simply becomes the queue. Returns how many went in.
//
// 2.0 (the handoff's queue rules): NEXT takes the same tracks out of what is
// still to come before it puts them in, so "Play next" on a track that is
// already further down the queue moves it up instead of playing it twice; the
// track playing is never queued after itself. The history (what has played) is
// left alone. On a queue that is a long library list (more than
// PLAYLIST_DEDUP_IX_MAX rows) only the tracks added by hand are looked at --
// finding a path among the library's rows would mean reading every one of them.
int playlist_queue_paths(const char *const *paths, int count, playlist_queue_where_t where);

#define PLAYLIST_DEDUP_IX_MAX 3000

// Takes out everything after the playing track. The queue becomes a custom
// list of paths, like after playlist_remove(). False when there was nothing
// to take out.
bool playlist_clear_upcoming(void);

// Deals what is still to come in a random order, once, whatever the mode:
// the queue page's "Shuffle what is left". The history and the playing track
// stay where they are; the "play next" entries still to come are dealt with the
// rest (the user asked for a shuffle of everything ahead). The mode does not
// change, so a queue in order stays in order from here on -- this is a deal,
// not the shuffle mode. False when fewer than two tracks are ahead.
bool playlist_shuffle_upcoming(void);

// Moves the entry at `index` (playback order) to play right after the one
// playing, whether it is still to come or has played already (then playback
// moves up a place with the entries behind it, and stays on its track): the
// queue's "Move to next" (2.0). Marked as a "play next", like one queued so.
// False on the playing entry itself, or an index out of range.
bool playlist_move_next(int index);

// ---------------------------------------------------------------------------
// Snapshots, for "Undo"
//
// 2.0 (principle 6): every change to the queue is a toast with "Undo", and
// undoing puts the queue back exactly as it was -- the entries, their order,
// where playback is, the "play next" marks and the chain they form. A snapshot
// is that, copied: the order (one word a track), the paths added by hand, and,
// for a queue that is a library list, a second handle over the same rows
// (library_index_clone: the row ids, four bytes a track, no query). "All
// tracks" of a 20 000-track library costs about 160 KB while a snapshot is
// held, which is why the toast that offers it is the only thing that keeps one
// (see queueundo.h).
//
// Restoring consumes the snapshot. The playing track is not changed by a
// restore: when the snapshot's current entry is not what is loaded now (the
// track moved on while the toast was up), playback is found in the restored
// queue by path and stays where it is -- or, failing that, the snapshot's own
// position is kept and the loaded track simply plays out.
//
// UI thread, like everything else here.
// ---------------------------------------------------------------------------
typedef struct playlist_snapshot playlist_snapshot_t;

// NULL when the queue is empty or memory is short.
playlist_snapshot_t *playlist_snapshot_take(void);

// Puts the queue back as `snap` had it and frees `snap`. `playing_path` is
// the file loaded now (NULL: keep the snapshot's position). False, with the
// queue untouched, when it could not be done (out of memory).
bool playlist_snapshot_restore(playlist_snapshot_t *snap, const char *playing_path);

void playlist_snapshot_free(playlist_snapshot_t *snap);

// What the snapshot holds, in bytes (for the report and the log).
size_t playlist_snapshot_bytes(const playlist_snapshot_t *snap);

// Reading one without restoring it, in playback order: what the queue page
// shows of the queue a book has parked (device_state_parked()).
int playlist_snapshot_count(const playlist_snapshot_t *snap);
int playlist_snapshot_position(const playlist_snapshot_t *snap);
bool playlist_snapshot_path_at(const playlist_snapshot_t *snap, int index, char *out, size_t size);

// Swaps the entry at `index` (playback order) with its neighbour above
// (`delta` -1) or below (+1). Only entries still to come move, and only among
// themselves.
bool playlist_move(int index, int delta);
// Absolute drop position, only within the upcoming part of the queue.
// Unlike the adjacent-move API, materializes a library-backed order for restart.
bool playlist_move_to(int from, int to);

// Whether the entry at `index` (playback order) is a "Play next" still waiting
// to come up.
bool playlist_is_queued_next(int index);

// The generic menu action follows this preference; explicit swipe-next does not.
bool playlist_enqueue_at_end(void);
bool playlist_enqueue_ask(void);
void playlist_set_enqueue_ask(void);
void playlist_set_enqueue_at_end(bool at_end);
bool playlist_enqueue(const char *path);

// The same, but at a slot chosen by the caller rather than after the current
// track. For putting a saved queue back exactly as it was left.
//
// It is a separate function and not a parameter because the two have opposite
// rules. "Add to queue" may only ever put something ahead of playback; this one
// must be able to put it behind, and when it does, playback stays on the track
// it is on -- which means `pos` moves with the shift. It also breaks the chain
// rather than extending it: restoring a queue is not the user queuing a track.
//
// A slot past the end appends. Returns false only when the track could not be
// stored (out of memory).
bool playlist_insert_at(const char *path, int slot);

// Gives every entry that is `old_path` the name `new_path` instead, in place:
// the order, the position, the "play next" marks and the mode stay as they
// are. For a streaming track whose file name was a guess until it came down
// (the extension follows the codec): rebuilding the queue for a new name, as
// the Yandex page did, lost what had been queued by hand and dealt shuffle
// afresh. Only entries held as paths are looked at -- a library list's own
// rows are the library's. The revision does not move (the queue's copy on
// the card is not rewritten for a name). Returns how many were renamed.
int playlist_replace_path(const char *old_path, const char *new_path);

// Takes the entries at `indices` (positions in playback order) out of the
// queue. The one playing is never taken out, and the others keep their order.
// The queue becomes a custom list of paths. False when nothing was taken out.
bool playlist_remove(const int *indices, int count);

// The same for every entry that is `path`, a file deleted from the card. The rows
// of a library list are not looked at: the library drops its own
// (library_forget_deleted), and the queue follows it.
bool playlist_remove_path(const char *path);

// True while the queue is a custom list rather than a folder.
bool playlist_is_custom(void);

// Whether the queue is sitting on its last entry, in queue order. Says nothing
// about what happens next -- that is the playback mode's business -- only that
// there is nothing after this one. Album chaining needs to know it before the
// mode gets a chance to wrap back to the top.
bool playlist_at_end(void);

// Whether a file name is one this player can play, by extension. The queue's
// own test, exposed because a playlist has to apply the same rule: an entry
// naming something unplayable is a row that does nothing.
bool playlist_is_playable_file(const char *name);

// The card, as the browser sees it: the only tree the folder walk below is
// allowed to move around in. Set once at startup from the same path the browser
// and the playlists are given.
void playlist_set_card_root(const char *root);
const char *playlist_card_root(void);

// The folder that follows `folder` when a folder queue runs out, for the "play
// by folder" option. The walk is depth-first with a folder's own files coming
// AFTER its subfolders, so an artist's albums are followed by that artist's
// loose singles and only then by the next artist; past the last folder it comes
// round to the first. Only folders that hold at least one playable track are
// offered. False when `folder` is not under `root`, when nothing else on the
// card holds music, or when the walk came all the way back to where it started.
bool playlist_next_folder(const char *root, const char *folder, char *out, size_t out_size);

// The other direction, for the prev key: the folder before `folder` on the same
// walk, coming round to the last one from the first. Same rules, same refusals.
bool playlist_prev_folder(const char *root, const char *folder, char *out, size_t out_size);

// Whether a name is something a desktop left behind rather than something to
// play or to walk into: macOS's "._Song.flac" resource forks above all, which
// carry an audio extension and four kilobytes of nothing. Exposed because every
// list that reads a folder has to skip the same set.
bool playlist_is_junk_name(const char *name);

// Which album the queue is, when it was built from one on the Album page --
// empty otherwise. It exists for continuous album playback: when the last
// track runs out, that option needs to know which record just ended in order
// to pick the one after it. Set right after the queue is loaded (the loaders
// clear it, so a folder queue or a plain list never claims to be an album).
//
// The label is written down beside the queue as soon as it is set, so that a
// reboot brings it back with the queue. Without that the option stays dead
// until a record is started by hand again.
void playlist_set_album(const char *album);
const char *playlist_album(void);

// Called by the boot restore once the label has been put back, so that putting
// it back is not itself written down again.
void playlist_note_album_restored(void);

// Forces the custom flag. Only the boot-time restore uses this: the saved
// queue comes back through playlist_load_paths() whatever its origin, and a
// queue that was a folder queue before the reboot has to stay one.
void playlist_set_custom(bool custom);

// Bumped whenever the entries or the playback order change (a new queue, a
// fresh shuffle deal). Anything mirroring the queue -- the on-disk copy that
// survives a power cycle -- watches this to know when a full rewrite is due
// rather than rewriting on every track change.
unsigned playlist_revision(void);
// A different queue source, not a next/previous step or an insertion/reorder.
unsigned playlist_source_revision(void);

// GUI-owned bounded export. No worker may read the live queue. A producer
// fills one caller-owned batch; a changed order/query rejects the whole capture.
typedef struct {
	unsigned revision;
	int count;
	bool library_backed;
	library_export_source_t source;
} playlist_export_t;
typedef struct {
	bool indexed;
	int32_t row_id;
	char path[512];
} playlist_export_item_t;
bool playlist_export_begin(playlist_export_t *state);
bool playlist_export_ack(const playlist_export_t *state, const library_export_receipt_t *receipt);
bool playlist_export_batch(const playlist_export_t *state, int offset, playlist_export_item_t *items, int capacity, int *count);

// A queue that IS a library list: the handle is taken over, and the queue holds
// four bytes a track instead of a path each. Paths are read back from the
// database as they are needed, so starting "All tracks" on a large library
// costs the same as starting a short one. Takes ownership of `ix` either way.
bool playlist_load_index(library_index_t *ix, int start);

// True while the queue is one of those. What it means in practice: the entries
// are not held here, so anything that would walk the whole queue has to think
// twice.
bool playlist_is_library_backed(void);

// The query behind a library-backed queue, for writing it down instead of its
// rows. False when the queue is not one, or when something was added to it
// after it was built and the query no longer describes it.
bool playlist_library_spec(library_index_spec_t *out);

// Where playback is, as an index into the entries as stored rather than into
// the order they are being played in.
//
// This is a persistence identity, not the displayed queue position; the
// player and queue UI both use playlist_current_index().
size_t playlist_current_entry(void);

// The entries added to a library-backed queue after it was built. They are not
// in the query, so anything writing the queue down has to take them separately.
int playlist_appended_count(void);
bool playlist_appended_at(int index, char *out, size_t out_size);

// Where each of those entries sits in the playing order.
//
// Without the slots the restore has nowhere to put them but after the current
// track, so tracks played hours ago reappear in front of playback at every boot
// and are played again.
//
// Fills `slots` with the slot of appended entry 0, 1, ... and returns how many
// it wrote (never more than `max`). One pass over the order, not one search per
// entry: this runs on every track change.
int playlist_appended_slots(int *slots, int max);

// Points the current index at `path` if the queue contains it. Returns whether
// it was found. (The custom-queue equivalent of a folder resync.) On a
// library-backed queue the few entries either side of where playback is are
// looked at first; then the library is asked which row of the list it is.
bool playlist_locate(const char *path);

// The order the queue is in, for writing down beside it (library_queue_order_t):
// the caller frees `slots`. False when there is no queue, or no memory.
bool playlist_order_describe(library_queue_order_t *out);

// The queue put back as it was written down, with playback on `playing` -- the
// file that was loaded -- wherever that is now. What was heard stays heard, a
// "play next" stays next, and the order goes on where it was; tracks the
// library has gained since fall in at random among those still to come. When
// `saved` is NULL or does not fit the queue, the queue is loaded as a new one.
//
// The first is a library list: `start` is the entry playback was on, `extra`
// what had been added to it with the slots it had, `found` whether `playing` is
// in it. Takes ownership of `ix` either way. The second is a queue of paths, in
// the order they play, `at` the slot playback was in. False when there is no
// queue to show for it.
bool playlist_restore_index(library_index_t *ix, int start, const char *const *extra, const int *extra_slots, int extra_count, const library_queue_order_t *saved, const char *playing, bool *found);
bool playlist_restore_paths(const char *const *list, int count, int at, bool custom, const library_queue_order_t *saved, const char *playing);

// Empties the queue.
void playlist_clear(void);

// --- Reading the queue (for the queue page) ---
// Everything here speaks playback order: under shuffle that is the dealt
// random order (decided up front, so the page shows what will really play),
// otherwise the listed order.
int playlist_count(void);
int playlist_current_index(void); // position in playback order; -1 when empty
bool playlist_path_at(int index, char *out, size_t out_size);
bool playlist_set_current(int index);

// Copies the current track's full path into `out`. Returns false (leaving
// `out` untouched) if the queue is empty.
bool playlist_current_path(char *out, size_t out_size);

// Advances for an automatic (track-finished) transition, honoring the mode:
// repeating the track keeps it, repeating the queue goes round at its end -- a
// shuffled one on a new deal -- and otherwise playback stops after the last
// track. On success copies the next track's path into `out` and returns true;
// returns false when playback should stop.
bool playlist_advance_auto(char *out, size_t out_size);
// The track playlist_advance_auto() would move to, without moving. False when
// it would stop.
bool playlist_peek_auto(char *out, size_t out_size);
// The track playlist_prev() would move to, without moving. Asked the same way
// as the track ahead, so the two neighbours of a track -- the cover to the left
// of this one and the cover to its right -- are the two the buttons would
// really play.
bool playlist_peek_prev(char *out, size_t out_size);
// The track `step` presses of next away -- of previous, for a negative step --
// without moving. Past the end of a shuffled deal that is the round after it,
// which is dealt when it is first asked about and is the one that will play.
// False when the queue is empty, and before the first track of a deal.
bool playlist_peek(int step, char *out, size_t out_size);

// User-initiated next/prev, walking the playback order. Copy the new track's
// path into `out`. A listed queue comes round at both ends. A shuffled one goes
// on into a new deal at its end, and has nothing before its first track:
// playlist_prev() is false there, as both are when the queue is empty.
bool playlist_next(char *out, size_t out_size);
bool playlist_prev(char *out, size_t out_size);

// Switching shuffle on deals everything not heard yet, with what has been heard
// as the history; switching it off goes back to the listed order. Either way
// the playing track plays on.
void playlist_set_mode(playback_mode_t mode);
playback_mode_t playlist_get_mode(void);
// One of the mode's two choices, leaving the other as it is.
bool playlist_shuffle(void);
void playlist_set_shuffle(bool on);
playback_repeat_t playlist_repeat(void);
void playlist_set_repeat(playback_repeat_t repeat);
// The order a whole list is about to be started in, "shuffle" or "play": before
// the list is loaded, which deals it as it comes in. What comes at the end of
// the queue stays as it was chosen, except that a track repeating does not carry
// over: the list would be its first track and nothing else.
void playlist_begin_list(bool shuffled);
// Advances to the next of the five the key steps through (NORMAL -> REPEAT_ALL
// -> REPEAT_ONE -> SHUFFLE -> SHUFFLE_REPEAT -> NORMAL) and returns it.
playback_mode_t playlist_cycle_mode(void);

// ---------------------------------------------------------------------------
// Undo (UI 2.0): every change to the queue made from a list comes with a toast
// offering to take it back for a few seconds.
//
// playlist_queue_paths_undoable() is playlist_queue_paths() that also notes
// what it did; playlist_queue_undo() takes exactly that addition out again
// and puts the "play next" chain and the custom flag back as they were.
// It refuses (false) once anything else has changed the queue since, once one
// of the added tracks has come up, and for an addition that made the queue
// out of nothing (there was no queue to go back to). UI thread, like the rest.
// ---------------------------------------------------------------------------
typedef struct {
	bool valid;
	bool was_empty;
	bool custom;
	bool chain_valid;
	size_t first_new;
	size_t added;
	size_t chain_from;
	size_t chain_slot;
	unsigned revision;
} playlist_queue_undo_t;

int playlist_queue_paths_undoable(const char *const *paths, int count, playlist_queue_where_t where, playlist_queue_undo_t *undo);
bool playlist_queue_undo(const playlist_queue_undo_t *undo);

#endif // PLAYLIST_H
