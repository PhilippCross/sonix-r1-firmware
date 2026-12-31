#ifndef VIDEO_PSP_H
#define VIDEO_PSP_H

#include <stdbool.h>
#include <stddef.h>

// A PSP keeps its films as M4V00001.MP4 and what they are called inside, in a box of
// Sony's own that ffmpeg writes but does not read.
bool psp_named(const char *path); // is it such a name
bool psp_title(const char *path, char *out, size_t size);

#endif
