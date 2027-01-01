#ifndef TAGS_NAMES_H
#define TAGS_NAMES_H

#include <stdbool.h>
#include <stddef.h>

// Names of music: compared, guessed from the names of files, put into an address.

#define PATH_SIZE 512

// Without what two ways of writing one name differ in: capitals, accents, punctuation and
// what stands in brackets.
void name_fold(const char *text, char *out, size_t size);
bool name_same(const char *a, const char *b); // folded; never when one of them is nothing
int name_order(const char *a, const char *b); // as a person sorts: 2 before 10

// "Artist Album" for a search, as a part of an address.
void address_words(const char *text, char *out, size_t size);
void words_join(char *out, size_t size, const char *a, const char *b); // cleaned of brackets and of the name of nobody
bool nobody(const char *artist);								   // "Various Artists"

// What the names say when the tags do not: "Artist/2001 - Album/03 - Title.mp3".
typedef struct {
	char artist[256], album[256], title[256], year[8], track[8];
} guess_t;
void guess(const char *path, guess_t *out);

const char *file_name(const char *path);			   // after the last slash
void folder_of(const char *path, char out[PATH_SIZE]); // before it, "" for the root of the card

#endif
