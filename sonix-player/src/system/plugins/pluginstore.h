#ifndef SONIX_PLUGINSTORE_H
#define SONIX_PLUGINSTORE_H

#include <stdbool.h>

#include "plugins.h"

// Where plugins come from: the release named "plugins" on the project's GitHub page,
// the page the firmware's own updates are on ("ota-repo", ota.h). In it are
//
//   catalog.signed   what there is: every plugin's manifest, the name of its
//                    package, the size and the SHA-256 of it (signedtext.h)
//   <package>.zip    plugin.signed and the files it names
//
// The addresses are put together here out of the page, the release and the name of
// the file; the catalog cannot send the player anywhere else. The last one is kept
// on the card, so the page of plugins has something to show without a network.
//
// One thing at a time, on a thread of its own. The interface asks how it goes and
// nothing here calls it. UI thread only, all of it.

typedef enum {
	PLUGINSTORE_IDLE,
	PLUGINSTORE_LOADING,
	PLUGINSTORE_INSTALLING,
	PLUGINSTORE_REMOVING,
	PLUGINSTORE_FINISHED, // pluginstore_result() says how
} pluginstore_state_t;

typedef enum {
	PLUGINSTORE_OK,
	PLUGINSTORE_NO_NETWORK,
	PLUGINSTORE_NO_CARD,
	PLUGINSTORE_NO_SPACE,
	PLUGINSTORE_NOT_LOADED,	 // the connection failed or ended early
	PLUGINSTORE_NOT_WRITTEN, // the card refused
	PLUGINSTORE_NOT_OURS,	 // not signed by the project, or not what the catalog says
	PLUGINSTORE_CANCELLED,
} pluginstore_result_t;

typedef struct {
	plugin_manifest_t plugin;
	char package[96];
	char sha256[65];
	long size;	   // of the package
	long unpacked; // of the files in it
} pluginstore_entry_t;

// Whether this firmware says where its page is.
bool pluginstore_available(void);

// What the catalog has. An entry is good until the next call of any function here.
int pluginstore_count(void);
const pluginstore_entry_t *pluginstore_at(int index);
const pluginstore_entry_t *pluginstore_find(const char *id);

// A newer version than the one on the card is in the catalog.
bool pluginstore_newer(const plugin_t *installed);
int pluginstore_updates(void);

// Whether the firmware is as new as the plugin asks.
bool pluginstore_fits(const pluginstore_entry_t *entry);

// Each false when something is being done already.
bool pluginstore_load(void);
bool pluginstore_install(const char *id);
bool pluginstore_remove(const char *id); // its own data with it
void pluginstore_cancel(void);
// The card is about to go: lets go of the files. Any thread.
void pluginstore_card_release(void);

pluginstore_state_t pluginstore_state(void);
pluginstore_result_t pluginstore_result(void);
void pluginstore_acknowledge(void); // the result was read
const char *pluginstore_working_on(void); // the plugin's id, "" for the catalog
int pluginstore_percent(void);
// Any thread: the player and Wi-Fi stay awake for it.
bool pluginstore_busy(void);

#endif
