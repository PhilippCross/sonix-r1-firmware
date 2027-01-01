#ifndef LISTENING_DATA_H
#define LISTENING_DATA_H

#include <stdbool.h>
#include <stdint.h>

// What the player wrote down (src/system/plugins/listenlog.h), read whole: a year of it
// is some two megabytes, and nothing here is worth keeping apart from it.

enum { FROM_CARD, FROM_SERVICE, FROM_BOOK, FROM_PODCAST, FROM_RADIO, FROM_KINDS };
enum { QUALITY_UNKNOWN, QUALITY_LOSSY, QUALITY_CD, QUALITY_HIRES, QUALITY_KINDS };

typedef struct {
	uint32_t when; // 0: the clock was not set
	uint32_t heard;
	int track;
	int day; // days since 1970 by the player's own calendar, -1 without one
	uint8_t hour, from, quality;
	bool guess; // from the history of before the log
} listen_t;

// An artist, an album, a genre, a service or a track.
typedef struct {
	char *key; // what tells it from the others
	const char *name;
	uint32_t first, last; // when it was heard
	int plays, plays_ever;
	uint32_t heard, heard_ever; // of the period that is counted, and of all time
	int track;					// the last one of it that was heard
} name_t;

typedef struct {
	int artist, album, genre, service, year;
	uint32_t length;
	char *file;
	uint8_t from;
} track_t;

typedef struct {
	name_t *at;
	int count, room;
	int *table;
	int slots;
} names_t;

extern listen_t *listens;
extern int listens_count;
extern names_t tracks, artists, albums, genres, services;
extern track_t *track; // by the same number as tracks.at

bool data_load(void); // false: there is nothing yet

static inline bool is_music(const listen_t *one) { return one->from <= FROM_SERVICE; }
bool is_play(const listen_t *one); // half of it or four minutes, as everybody counts

// Local time.
int day_of(int64_t when);
int64_t day_start(int day);
void day_date(int day, int *year, int *month, int *date); // month 0 to 11
int day_from(int year, int month, int date);
static inline int weekday(int day) { return (day + 3) % 7; } // 0 is Monday

// heard and plays of every name for listens from day `from` to `to`, both in.
void count_period(int from, int to);
// The numbers of the names with something heard, the most first; free it. `music` leaves
// out what books and stations bring.
int *ranking(const names_t *of, bool by_plays, int *count);

#endif
