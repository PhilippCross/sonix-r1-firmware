#ifndef ZVUKWAVE_H
#define ZVUKWAVE_H

#include <stdbool.h>

#include "src/system/streaming/zvuk.h"

// Zvuk's "My wave" (Мой поток) kept going: the service answers the same request
// with other tracks each time, and this asks again while two or fewer are left
// after the one playing. yandexwave.h for Zvuk, and much shorter: there is no
// session to keep, nothing to report -- the site tells what was heard to its
// analytics, not to the service -- and what a request may repeat is dropped by
// whoever takes the batch (zvukplay.c, which knows the queue).
//
// Contract: every call but the batch callback is the GUI thread's. The callback
// runs on this module's worker, which must hand the tracks over and return; it
// is started by the first request and there is none before.

#define ZVUKWAVE_BATCH 15 // what the site asks for at a time

typedef void (*zvukwave_batch_cb)(const zvuk_track_t *tracks, int count);

// The queue is a wave now; `options` as zvukwave_options() writes them, for
// every request of it.
void zvukwave_begin(const char *options, zvukwave_batch_cb batch);
void zvukwave_end(void);

// Once a second while the wave is what plays: how many are queued after the
// track playing.
void zvukwave_watch(int remaining);

// The batch handed over has been dealt with: how many of it were new. None is
// a failure like any other: the next request waits, longer each time.
void zvukwave_batch_done(int added);

// A request is out, or its tracks are on their way into the queue.
bool zvukwave_requesting(void);

#endif /* ZVUKWAVE_H */
