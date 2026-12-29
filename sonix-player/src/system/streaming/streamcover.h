#ifndef STREAMCOVER_H
#define STREAMCOVER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define STREAMCOVER_MAX_BYTES (2 * 1024 * 1024)

// Bounded header and end-marker checks, not a full pixel decode. Disk callers
// must hold a storage pin; HTTP waits must happen before taking that pin.
bool streamcover_valid(const void *data, size_t size);
bool streamcover_file_valid(const char *path);
// Writes alongside the destination and publishes only after checked close.
// Failure leaves the previous file intact and removes this call's temp file.
bool streamcover_store(const char *path, const void *data, size_t size);

// The cover of a track in a service's cache: "<id>.jpg" beside "<id>.flac", the
// name albumart.c looks for.
void streamcover_path(const char *track_path, char *out, size_t size);

// Covers that did not come with their track -- the picture server was slow, or
// said no. Nobody used to ask twice: the track was in the cache, so it was
// "there", and it played without a picture every time after. This says when to
// ask again for the two tracks that matter, the one playing and the next: at
// once, then further and further apart, and after STREAMCOVER_TRIES not at all.
#define STREAMCOVER_TRIES 4
typedef struct {
	struct {
		char path[512];
		uint64_t asked_ms;
		int asked; // so many times; STREAMCOVER_TRIES: it is here, or given up
	} of[2];
	int next; // the place that goes when a third track comes
} streamcover_tries_t;

// Whether to ask for the cover of `track_path` now. True counts as having asked.
// False for a track that is not on the card itself, and for one that has its
// cover, which is looked at once.
bool streamcover_due(streamcover_tries_t *tries, const char *track_path, uint64_t now_ms);

#endif
