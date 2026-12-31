#ifndef FOLDERPICK_H
#define FOLDERPICK_H

#include <stdbool.h>
#include <stddef.h>

#include "src/gui/shell/gui.h"

// Choosing a folder of the card: a small browser of its folders. A tap goes into one,
// the back chevron or swipe comes out of it, and "Use this folder" at the top takes the
// one on screen. One page, lent to whoever opens it: the audiobook folder, the folder
// music from the services is saved to.
//
// Folders are paths relative to the root of the card, "" the root itself, and as long as
// the config can hold (AUDIOBOOKDB_FOLDER_MAX).
typedef struct {
	const char *use_note; // under "Use this folder", what taking it does: a tag, or NULL
	bool root;			  // the root of the card may be taken too
	bool create;		  // with "New folder"
	// The folder in force: it stands out, and the page opens on the one that holds it.
	void (*current)(char *out, size_t size);
	// "Use this folder", tapped with `rel` on screen. It leaves the page itself, or says
	// why this one will not do and stays.
	void (*use)(const char *rel);
} folderpick_t;

void folderpick_init(gui_config_t *cfg);
void folderpick_open(const folderpick_t *pick); // `pick` is kept

// Whether the folder is on the card.
bool folderpick_exists(const char *rel);

#endif /* FOLDERPICK_H */
