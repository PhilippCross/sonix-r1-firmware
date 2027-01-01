#ifndef LISTENLOG_H
#define LISTENLOG_H

#include <stdbool.h>

// What was listened to, written down for the plugins that ask for it ("listens" in the
// manifest, docs/guides/PLUGINS.md). Without one of them on the card nothing is written.
//
// <card>/.local/listens/2026-12.tsv, a line for every listening, its parts between tabs:
//
//   when      it began, seconds of the calendar; 0 when the clock is not set
//   heard     seconds it was really playing
//   length    seconds of the whole, 0 when not known
//   mark      "" it ended or another was put on; "c" the next line goes on with it;
//             "h" from the history of before there was this log, heard is a guess
//   source    card, book, podcast, radio, or the service: yandex, tidal, ...
//   codec, rate (Hz), bits
//   title, artist, album, genre, year
//   file      from the card's root
//
// The first time, the player's own history is put there as history.tsv, so that there is
// something to look at from the first day; after that there is an empty file "ready".

typedef struct {
	bool playing;
	const char *source;
	const char *file; // "" for a station
	double position, duration;
	const char *title, *artist, *album, *genre; // "" while they are not known
	int year;
} listenlog_now_t;

// GUI thread, about once a second, with what is playing now.
void listenlog_note(const listenlog_now_t *now);

// Everything heard so far is on the card when it returns: before the card goes and before
// the player does.
void listenlog_flush(void);

#endif
