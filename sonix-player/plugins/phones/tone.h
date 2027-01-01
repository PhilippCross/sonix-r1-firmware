#pragma once

#include <stdbool.h>

// What is heard of the headphones' checks. Everything that changes does so without a
// click: a sound fades out before another one begins.

#define TONE_RATE 48000
#define TONE_BUFFER_MS 80

typedef enum {
	TEST_SIDES,	  // a bell: left, right, both
	TEST_PHASE,	  // noise, the two sides together or against each other
	TEST_RANGE,	  // a tone from one end of hearing to the other
	TEST_BASS,	  // up and down where things rattle
	TEST_BALANCE, // a tone by turns left and right, higher each time
	TEST_NOISE,	  // white, pink
	TESTS
} test_t;

static inline bool test_has_tone(test_t test) { return test == TEST_RANGE || test == TEST_BASS || test == TEST_BALANCE; }

bool tone_open(void);
void tone_close(void);

void tone_choose(test_t test, int choice);
void tone_run(bool on); // a tone goes on from where it is, or from the start after the end
bool tone_running(void);  // it stops by itself at the end of its way

// Where between the lowest and the highest a tone is, 0 to 1. Put by hand, it stays.
void tone_put(float at);
float tone_hz(test_t test, float at);

// What is in the headphones now: the card has more of it than that.
typedef struct {
	float at;
	bool left, right;
} tone_heard_t;
tone_heard_t tone_heard(void);
