#ifndef SONIX_PLUGINS_H
#define SONIX_PLUGINS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "src/system/core/json.h"

// Plugins: what is added to the player from the project's page on GitHub without a
// new firmware (pluginstore.h fetches them). docs/guides/PLUGINS.md is the guide for
// whoever writes one; tools/plugin_pack.py makes the files.
//
// A plugin is a folder on the card, <card>/.local/plugins/<id>/:
//
//   plugin.signed   what it is and the SHA-256 of every other file, signed
//                   with the project's key (signedtext.h)
//   ...             the files, no folders among them
//
// Two kinds of them:
//
//   service   a program one of the player's own pages works through, for what the
//             firmware has no room for: Spotify's engine
//   pages     a program asked for one page at a time, which the player draws
//             (pluginrun.h): anything a list, a text and a field can say
//
// Nothing of a plugin runs before the files are what the signed list says they are.
//
// The player remembers which plugins it has in sixteen places, so a tile on the home
// screen keeps its place, name and all, while the card is out. A place is let go
// when its plugin is taken off, or needed by a plugin of another card.

#define PLUGIN_SLOTS 16
#define PLUGIN_ID_SIZE 17
#define PLUGIN_FILES_MAX 16

// The picture, two sizes of it, one byte of opacity a point: on a tile, in a row.
#define PLUGIN_ICON_TILE 58
#define PLUGIN_ICON_ROW 34
#define PLUGIN_ICON_BYTES (PLUGIN_ICON_TILE * PLUGIN_ICON_TILE + PLUGIN_ICON_ROW * PLUGIN_ICON_ROW)

typedef enum { PLUGIN_PAGES, PLUGIN_SERVICE } plugin_kind_t;

// A line a plugin puts into the menu of a track on the card, or of an album: it opens the
// plugin's page `open` with the track's path, by its way from the root of the card, as
// what was typed.
#define PLUGIN_TRACK_ITEMS 3
typedef struct {
	char title[64];
	char open[32];
	char icon[12]; // the name of one of the player's own (plugintile.c)
	bool album;	   // in the menu of an album as well, with its first track
} plugin_track_item_t;

// What plugin.signed says, in the player's language where it is written in several.
typedef struct {
	char id[PLUGIN_ID_SIZE]; // a-z, 0-9 and "-"
	char version[16];
	char needs[16]; // the oldest firmware it works with
	char author[64];
	char name[64];
	char about[160];  // a line
	char text[1600]; // the rest, for its page in the store
	plugin_kind_t kind;
	char entry[64]; // the file to run
	char screen[64]; // the one that is given the whole screen (pluginscreen.h), "" for none;
					 // the same file as `entry`: it has no pages, the screen is all of it
	bool listens;	 // it wants to know what was listened to (listenlog.h)
	int track_items;
	plugin_track_item_t track[PLUGIN_TRACK_ITEMS];
	bool has_icon;
	uint8_t icon[PLUGIN_ICON_BYTES];
	int files;
	struct {
		char name[64];
		char sha256[65];
	} file[PLUGIN_FILES_MAX];
} plugin_manifest_t;

// False when something needed is missing or not as it should be.
bool plugin_manifest_parse(const json_doc_t *doc, int obj, plugin_manifest_t *out);

// Below zero, 0, above zero: versions as "1.10.2", whatever follows the numbers left out.
int plugin_version_compare(const char *a, const char *b);

// Whether `name` may be the name of a plugin's file: no folders, nothing hidden.
bool plugin_file_name_ok(const char *name);

typedef struct {
	char id[PLUGIN_ID_SIZE];
	char version[16]; // "" while the card is out and has not been seen
	char name[64];
	char about[160];
	plugin_kind_t kind;
	bool here;	  // on the card that is in the player
	bool damaged; // its files are not the signed ones: it does not run
	bool only_screen; // it has no pages: opened, it is given the screen
	int track_items;
	plugin_track_item_t track[PLUGIN_TRACK_ITEMS];
} plugin_t;

// The places as they were saved. Before the home screen is built.
void plugins_init(void);

// The card came, which is then read in the background; NULL: it went, and nothing
// runs from it or reads it any more when this returns. Any thread.
void plugins_set_root(const char *root);

// Reads the card's folder again: after a plugin was put there or taken away, and
// after a change of the language. Not on the interface's thread when it can be helped.
void plugins_rescan(void);

// Called on the thread that changed something of what follows.
void plugins_set_listener(void (*changed)(void));

bool plugins_at(int slot, plugin_t *out);
int plugins_slot(const char *id); // -1: not among them
int plugins_count(void);
bool plugins_known(const char *id); // here or not
bool plugins_icon(int slot, uint8_t out[PLUGIN_ICON_BYTES]);

// Forgets the plugin and frees its place. The files are pluginstore.c's.
void plugins_forget(const char *id);

// The plugin's program, ready to be run: every file was checked against the signed
// list, which reads them all the first time after the card came. Never on the
// interface's thread. `folder` may be NULL.
bool plugins_program(const char *id, char *path, size_t size, char *folder, size_t folder_size);

// The same for the program that is given the whole screen; false when there is none.
bool plugins_screen_program(const char *id, char *path, size_t size, char *folder, size_t folder_size);

// Whether a plugin on this card wants to know what is listened to.
bool plugins_listen(void);

// What stops a plugin's program before its files go: a service says it once.
void plugins_on_stop(const char *id, void (*stop)(void));
void plugins_stop(const char *id);

// <root>/.local/plugins
void plugins_folder(const char *root, char *out, size_t size);

// "ru", "en"... for the language of the interface.
const char *plugins_language(void);

#endif
