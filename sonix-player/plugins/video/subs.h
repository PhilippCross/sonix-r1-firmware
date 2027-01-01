#ifndef VIDEO_SUBS_H
#define VIDEO_SUBS_H

#include <stdbool.h>
#include <stdint.h>

// Subtitles in a file of their own beside the film: <the film's name>.srt, or with
// something between, as in "Film.ru.srt". In UTF-8, or as Windows writes Russian.

bool subs_open(const char *film);
const char *subs_say(int64_t at); // microseconds; "" for nothing

#endif
