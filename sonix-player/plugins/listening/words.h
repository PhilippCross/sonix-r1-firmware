#ifndef LISTENING_WORDS_H
#define LISTENING_WORDS_H

#include <stdbool.h>
#include <stdint.h>

// The two languages this plugin speaks: Russian, and English for everybody else.
extern bool russian;
#define L(en, ru) (russian ? (ru) : (en))

// Each of these gives a text of its own that lives for the next dozen calls.
const char *say(const char *format, ...) __attribute__((format(printf, 1, 2)));
const char *span(uint32_t seconds);						// "12 h 40 min"
const char *percent(long part, long whole);				// "64 %"
const char *many(long n, const char *en, const char *ru); // "3 треков" from "track|tracks", "трек|трека|треков"
const char *form(long n, const char *en, const char *ru); // the same without the number
const char *date_of(int day);							// "12 марта"
const char *date_long(int day);							// "12 марта 2026"
const char *month_name(int month, bool alone);			// "март"; for a title "Март"
const char *weekday_name(int day, bool short_one);		// "пн", "понедельник"
const char *range_of(int from, int to);					// "22–28 декабря"

#endif
