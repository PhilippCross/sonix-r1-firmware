#ifndef RADIODIR_H
#define RADIODIR_H

#include <stdbool.h>

// The station directory's servers (radio-browser.info), and what they answered,
// kept on the card.
//
// The directory is several machines with the same contents, and on any day one of
// them may be down or slow. Asked one after another, a dead first one costs its
// whole timeout before the second is tried. Here the next one is asked as soon as
// the one before it has been silent for RADIODIR_HEDGE_MS, and the first answer
// wins; the machine that gave it is asked first next time, after a restart too.
//
// Lists change slowly, so an answer is kept (<card>/.local/radio/): the next time
// it is on screen at once, and asked for again behind it when it is over a day old.
//
// Blocking: the radio's worker calls these, never the GUI thread.

#define RADIODIR_HEDGE_MS 2500
// A server that has begun to answer is given this long before another is asked: on
// a slow Wi-Fi a second download only slows the first.
#define RADIODIR_ANSWERING_MS 8000
#define RADIODIR_DEADLINE_MS 24000

typedef enum {
	RADIODIR_OK,
	RADIODIR_REFUSED, // servers answered, none with a list
	RADIODIR_SILENT,  // no server answered
	RADIODIR_DROPPED, // `dropped` said the answer is not wanted any more
} radiodir_result_t;

// `path` from the servers: a JSON array into *out, the caller's to free. `dropped`
// is asked ten times a second while it waits; may be NULL.
radiodir_result_t radiodir_get(const char *path, bool (*dropped)(void), char **out);

// Tells the directory something: the answer does not matter, and one server is
// told, not several.
void radiodir_tell(const char *path);

// The card's root; NULL when the card is going away: a file being written is
// finished first, and nothing is touched after.
void radiodir_set_root(const char *sd_root);

// The answer kept for `path`, the caller's to free; NULL when there is none.
// `fresh`: under a day old.
char *radiodir_kept(const char *path, bool *fresh);
void radiodir_keep(const char *path, const char *body);

#endif /* RADIODIR_H */
