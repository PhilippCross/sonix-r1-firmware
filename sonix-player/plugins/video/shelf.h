#ifndef VIDEO_SHELF_H
#define VIDEO_SHELF_H

#include <stdbool.h>

#include "notes.h"

// The films on the card, in the order they are watched in, and which of them belong
// together. Used by the list, and by the player at the end of a film: what comes next.
//
// A series is a folder of films; or, for films that lie in no folder of their own, those
// that are called the same and have different numbers.

typedef struct {
	note_t *note;
	char folder[300]; // inside "Video", as it is shown: "A series/Season 1"; "": in none
	char same[160];	  // what it is sorted by; of a `numbered` one that is the series' name
	bool numbered;	  // there are others of the same name, with other numbers
	bool brief;		  // its number says enough: most of that list are such
	bool seasons;	  // more than one of them, there
	int season, number, last; // `last`: there are several in this file, up to that one
	short name_to, rest; // in its name: where the series' name ends, and what follows the number
} film_t;

int shelf_fill(void);  // looks through the card; how many there are
void shelf_order(void); // again, when their names have changed
film_t *shelf_at(int i);
film_t *shelf_of(const note_t *note);

// What is watched after this one, or NULL: of the same folder, then of the next season's,
// or of the same name.
film_t *shelf_next(const film_t *film);

// "Episode 5 · What it is called", or as the file is named. The formats are for a number,
// and for a season and a number.
void shelf_name(const film_t *film, const char *episode, const char *season, char out[240]);
void shelf_series(const film_t *film, char out[160]); // what the `numbered` ones have in common
void shelf_title(const char *folder, char out[300]);  // "A_show_(PSP) [Group]" is "A show"

int shelf_natural(const char *a, const char *b); // "Part 2" is before "Part 10"

#endif
