#ifndef VIDEO_NOTES_H
#define VIDEO_NOTES_H

#include <stdbool.h>
#include <stdint.h>

// What is remembered of every film, in <data>/films: what it is, so that the list does
// not open them all each time, and how far it was watched. Written by the list and by the
// player.

typedef struct {
	char path[400]; // from the card's root
	char title[160];
	char codec[8];
	long long size; // of the file: when it changes, all of this is of another film
	long length;		   // seconds, 0: not known
	int width, height;
	long at; // where it was left, seconds
	long when; // it was watched last
	bool seen; // to its end
	enum { LOOK_NOT_YET, LOOK_FINE, LOOK_NO_POSTER, LOOK_LARGE, LOOK_CODEC, LOOK_STRANGE } look; // what came of looking into it
	bool here; // it is on the card: for the list
} note_t;

#define NOTES 1500

int notes_read(void); // how many
note_t *note_at(int i);
note_t *note_of(const char *path); // NULL: nothing is known of it
note_t *note_new(const char *path);
void notes_write(void);

const char *note_poster(const note_t *note); // the whole path
void note_name(const note_t *note, char out[160]); // as it is shown

#endif
