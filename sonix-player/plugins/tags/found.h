#ifndef TAGS_FOUND_H
#define TAGS_FOUND_H

#include <time.h>

#include "work.h"

// What the services on the network said: the shop of Apple's and Deezer, both without an
// account. Kept between the runs of a page.

#define FOUND_MOST 24
typedef struct {
	char small[256], big[256]; // the cover
	char text[TAG_FIELDS][TAG_SIZE];
	long id, album; // at Deezer; 0: everything is here already
} one_t;

typedef struct {
	char path[PATH_SIZE]; // what it was looked for
	char words[200];
	bool typed; // the words are the person's own
	time_t when;
	int count;
	one_t one[FOUND_MOST];
} found_t;

bool found_load(const char *name, found_t *out);
void found_save(const char *name, const found_t *found);

// Addresses.
const char *deezer_albums(const char *words);
const char *deezer_tracks(const char *words);
const char *apple(const char *words, bool songs);

// Adds what the answer has, without covers that are there already and, for albums, without
// albums that are.
void deezer_read(const char *answer, bool songs, found_t *out);
void apple_read(const char *answer, bool songs, found_t *out);

// Those that are just what was asked for come first; how many they are.
int found_sort(found_t *found, const char *artist, const char *album);
bool one_exact(const one_t *one, const char *artist, const char *album);

char *answer_read(size_t *size); // what came on the standard input, for free()

#endif
