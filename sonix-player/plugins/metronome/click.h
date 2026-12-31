#ifndef METRONOME_CLICK_H
#define METRONOME_CLICK_H

#include <stdbool.h>
#include <stdint.h>

// The metronome's sound: a click on every beat, the first of each bar higher and
// louder. The beats are counted in samples, not by a timer, so the tempo holds for as
// long as the sound card's clock does. A change of tempo applies from the beat that is
// sounding: the next one falls one new interval after it.
//
// It is made on a thread of its own, a little ahead of what is heard, so that nothing
// the picture does can delay a beat.

#define CLICK_RATE 48000
#define CLICK_BUFFER_MS 40 // what the sound card may hold: a change is heard after that

#define BPM_MIN 30
#define BPM_MAX 250
#define BEATS_MAX 7

bool click_open(int bpm, int beats); // starts the thread, silent
void click_close(void);

void click_run(bool on);
bool click_running(void);

void click_set_bpm(int bpm); // kept within the ranges above, as is the next one
int click_bpm(void);
void click_set_beats(int beats); // in a bar; with 1 none is stressed. A new bar starts.
int click_beats(void);

// The beat being heard now: its place in the bar from 0, how many there were before it,
// and how much of the way to the next one has gone, 0 to 1. False: none yet.
bool click_position(int *beat, uint32_t *count, float *phase);

#endif
