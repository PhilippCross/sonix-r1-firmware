#ifndef TAGS_LINES_H
#define TAGS_LINES_H

#include <time.h>

#include "work.h"

// What the pages are put together of.

#define SHOWN 300 // files or folders on one page
#define SCAN_US 3000000 // of a look through the card, before the page says how far it is

void heading(const char *title);
void line_open(const char *title, const char *note, const char *open); // page_close() ends it
void line(const char *title, const char *note, const char *open);
void button(const char *title, const char *note, const char *open, bool main, int seconds);
int fetch(const char *url, const char *then); // the whole page: to be asked first
bool fresh(time_t when);

const char *without_end(const char *name); // "Song.flac": "Song"
const char *joined(const char *a, const char *b, const char *c);

// Who and what: by the tags, and where they are silent by the names of the files.
void known(const char *path, const tags_t *tags, guess_t *out);
void known_file(const char *path, guess_t *out);

#endif
