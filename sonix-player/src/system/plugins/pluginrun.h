#ifndef SONIX_PLUGINRUN_H
#define SONIX_PLUGINRUN_H

#include <stdbool.h>

// A plugin of the "pages" kind is a program that is run for every page and ends:
//
//     <entry> <open> <input>
//
// `open` is "" for the first page, otherwise what the plugin itself put into the
// line that was tapped; `input` is what was typed, or "". It writes one JSON object
// and leaves (docs/guides/PLUGINS.md says what may be in it). Nothing of it stays
// in memory between two pages, and it can be written in anything the player can
// run, a shell script included.
//
// It has no need for a network of its own: a page {"fetch": "https://...", "open":
// "..."} asks the player to get the address, and the program is run again with that
// `open` and the answer on its standard input.
//
// Around it: SONIX_PLUGIN (its folder, where it is run), SONIX_DATA (a folder of its
// own that survives an update), SONIX_CARD, SONIX_LANG ("ru"), SONIX_VERSION,
// SONIX_STATUS (what the server said to a fetch), SONIX_NOW (the track that is loaded).

typedef enum {
	PLUGINRUN_OK,
	PLUGINRUN_NOT_HERE,	 // no card, or not the one with it
	PLUGINRUN_DAMAGED,	 // its files are not the signed ones
	PLUGINRUN_NO_ANSWER, // a server did not answer
	PLUGINRUN_FAILED,	 // the program ended badly, took too long or said nothing
	PLUGINRUN_CANCELLED,
} pluginrun_result_t;

// What runs is not wanted any more; the number the next page is asked for with.
unsigned pluginrun_begin(void);

#define PLUGINRUN_SECS 20		// for a page
#define PLUGINRUN_SECS_MOST 600 // for one that said it needs more: large files are written

// The page as the plugin wrote it, for free(); NULL otherwise. On a worker thread. `now`
// is the loaded track by its way from the root of the card, or "".
char *pluginrun_page(const char *id, const char *open, const char *input, const char *now, int seconds, unsigned ticket, pluginrun_result_t *how);

// What a plugin's program finds around it: `list` for execve(). `folder` is the one
// plugins_program() gave.
typedef struct {
	char text[11][720];
	char *list[13];
} pluginrun_env_t;
bool pluginrun_env(const char *id, const char *folder, pluginrun_env_t *out);

// Ends what runs and waits for it to be gone: the card is about to go, or the files.
void pluginrun_stop(void);

#endif
