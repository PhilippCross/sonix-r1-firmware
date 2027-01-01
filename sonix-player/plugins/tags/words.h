#ifndef TAGS_WORDS_H
#define TAGS_WORDS_H

#include <time.h>

#include "work.h"

// The words of songs: where a track has them, what LRCLIB knows (lrclib.net, without an
// account), and the file beside the track they are put into, "<its name>.lrc", which is
// where the player looks first.

typedef enum { WORDS_NONE, WORDS_LRC, WORDS_INSIDE, WORDS_TXT } words_kind_t;
typedef struct {
	words_kind_t kind;
	char file[PATH_SIZE]; // of LRC and TXT, from the root of the card
	bool timed;			  // of LRC
} words_have_t;
void words_have(const char *path, const tags_t *tags, words_have_t *out); // as the player looks for them
bool words_beside(const char *path);									  // an .lrc by the name of the file, without a look into either

bool words_save(const char *path, const char *text);

// --- what is asked for ---
typedef struct {
	char title[256], artist[256], album[256];
	int seconds; // 0: not known
} song_about_t;
bool words_senseless(const song_about_t *about); // without a voice, or as long as a book: not to be asked for by itself
const char *lrclib_exact(const song_about_t *about);	// one record, of this very length
const char *lrclib_tags(const song_about_t *about);		// all by this name
const char *lrclib_free(const char *words);

// --- what came ---
#define LYRICS_MOST 24
typedef struct {
	char title[160], artist[160], album[160];
	int seconds;
	bool timed;
	uint32_t at, size; // in `text`
} lyric_t;
typedef struct {
	char path[PATH_SIZE]; // what it was looked for
	char words[200];
	bool typed;		 // the words are the person's own
	bool voiceless;	 // one of the records says there is nothing to sing
	bool exact;		 // the first one was asked for by its name and length
	time_t when;
	int count;
	lyric_t one[LYRICS_MOST];
	bytes_t text;
} lyrics_t;
bool lyrics_load(lyrics_t *out);
void lyrics_keep(const lyrics_t *lyrics);
bool lyrics_read(const char *answer, lyrics_t *out); // adds them; one record or a list. False: no answer that can be read
void lyrics_sort(lyrics_t *lyrics, const song_about_t *about);
const char *lyric_text(const lyrics_t *lyrics, int at);
bool lyric_fits(const lyric_t *one, int seconds); // it is as long as the track: the times are right

// The one to take without being asked: by the same people and of the same name. -1: none.
int lyrics_sure(const lyrics_t *lyrics, const song_about_t *about);

char *lyrics_plain(const char *text); // without the times, for free()

#endif
