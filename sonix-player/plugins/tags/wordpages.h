#ifndef TAGS_WORDPAGES_H
#define TAGS_WORDPAGES_H

// The pages of the words of songs, by the first letters of `open`:
//
//   lyrics, l:path	  words for this track
//   lb:path		  the tracks without words in a folder and all below it; "" for the card
//
// False: it is none of them. True: the page is written, `result` is for main() to return.
bool words_pages(const char *open, const char *input, int *result);

void words_line_for(const char *path, const tags_t *tags); // a line of another page, to search for them

#endif
