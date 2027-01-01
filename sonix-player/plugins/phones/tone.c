#include "tone.h"

#include <math.h>
#include <pthread.h>
#include <string.h>
#include <unistd.h>

#include "../sdk/sonix.h"

#define CHUNK (TONE_RATE / 200)		  // 5 ms, made at once
#define AHEAD (TONE_RATE * 30 / 1000) // waiting for the card, beside what it holds itself

#define FADE (1.0f / (TONE_RATE * 0.020f)) // of everything, a sample
#define TURN (1.0f / (TONE_RATE * 0.008f)) // of one side

// Quiet: the volume is the listener's to turn up. Peaks for what is a tone, and the
// noise as loud as it is to the ear.
#define LOUD_TONE 0.126f // -18 dB
#define LOUD_BASS 0.20f
#define LOUD_BELL 0.20f
#define LOUD_WHITE 0.087f // of the full swing either way: -26 dB in the mean
#define LOUD_PINK 0.040f

#define RANGE_S 32.0f
#define BASS_S 14.0f // one way

// The balance: this many tones, each so many times on either side.
#define STEPS 20
#define TURNS 4
#define TURN_ON (TONE_RATE * 42 / 100)
#define TURN_ALL (TONE_RATE * 48 / 100)

#define BELL_ALL (TONE_RATE * 8 / 10)
#define BELL_HZ 660.0f

#define SINES 2048
#define MARKS 128 // chunks: more than are on their way at once

typedef struct {
	uint32_t from; // the frame it starts with, by sonix_sound_given()
	tone_heard_t is;
} mark_t;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
static pthread_t thread;
static bool open_, over, running, by_hand, quiet = true;
static struct {
	test_t test;
	int choice;
} want, have;
static float place, put_at; // between the ends; where a hand put it
static mark_t marks[MARKS];
static uint32_t marks_made;
static float sines[SINES + 1];

static const struct {
	float from, to;
} ENDS[TESTS] = {[TEST_RANGE] = {20, 20000}, [TEST_BASS] = {20, 200}, [TEST_BALANCE] = {100, 10000}};

float tone_hz(test_t test, float at) {
	if (test == TEST_BALANCE)
		at = roundf(at * STEPS) / STEPS;
	return test_has_tone(test) ? ENDS[test].from * powf(ENDS[test].to / ENDS[test].from, at) : 0;
}

// The thread's own.
static struct {
	float level, side[2]; // of everything; of the left and the right
	float phase, hz;	  // of a turn; what the last chunk ended with
	int into;			  // the bell, or the turn of the balance
	int turn;
	bool down;
	float pink[3], bell;
	uint32_t random;
} is = {.random = 0x2545F491};

static uint32_t random_next(void) {
	is.random ^= is.random << 13;
	is.random ^= is.random >> 17;
	is.random ^= is.random << 5;
	return is.random;
}

static float noise(void) { return (float)(int32_t)random_next() * (1.0f / 2147483648.0f); }

static float sine(float turn) { // 0 to 1 is once round
	float at = turn * SINES;
	int i = (int)at;
	return sines[i] + (sines[i + 1] - sines[i]) * (at - (float)i);
}

// How far a tone has gone after another few milliseconds. Lock held.
static void go(void) {
	if (by_hand) { // it follows the finger without a jump
		float off = put_at - place;
		place = fabsf(off) < 0.0005f ? put_at : place + off * 0.3f;
		return;
	}
	const float step = (float)CHUNK / TONE_RATE;
	if (have.test == TEST_RANGE)
		place += step / RANGE_S;
	else if (have.test == TEST_BASS) {
		place += (is.down ? -step : step) / BASS_S;
		if (place >= 1 || place <= 0)
			is.down = place >= 1;
	}
	if (place >= 1) {
		place = 1;
		running = running && have.test == TEST_BASS;
	}
	place = place < 0 ? 0 : place;
}

// The next few milliseconds. Lock held.
static void make(int16_t *out) {
	const bool other = have.test != want.test || have.choice != want.choice;
	if (other && is.level <= 0) {
		if (have.test != want.test)
			is.down = false;
		have.test = want.test;
		have.choice = want.choice;
		is.into = is.turn = 0;
		is.hz = 0;
		memset(is.side, 0, sizeof(is.side));
	}
	const bool tone = test_has_tone(have.test), on = running && (have.test == want.test && have.choice == want.choice);
	if (tone && on)
		go();
	const float to_hz = on || is.hz <= 0 ? tone_hz(have.test, place) : is.hz, from_hz = is.hz > 0 ? is.hz : to_hz;
	mark_t *mark = &marks[marks_made++ % MARKS];
	mark->from = sonix_sound_given();

	for (int i = 0; i < CHUNK; i++) {
		float goal[2] = {1, 1}, sound = 0, loud = 0;
		switch (have.test) {
		case TEST_SIDES: {
			goal[0] = have.choice != 1;
			goal[1] = have.choice != 0;
			float t = (float)is.into / TONE_RATE;
			loud = LOUD_BELL * (t < 0.004f ? t / 0.004f : 1) * (is.into & 15 ? is.bell : (is.bell = expf(-t * 9)));
			is.phase += BELL_HZ / TONE_RATE;
			is.phase -= (float)(int)is.phase;
			sound = 0.8f * sine(is.phase) + 0.2f * sine(2 * is.phase - (float)(int)(2 * is.phase));
			if (++is.into == BELL_ALL)
				is.into = 0;
			break;
		}
		case TEST_PHASE:
			goal[1] = have.choice ? -1 : 1;
			// fallthrough
		case TEST_NOISE: {
			const float white = noise();
			if (have.test == TEST_NOISE && !have.choice) {
				sound = white;
				loud = LOUD_WHITE;
				break;
			}
			// Three decibels less with each octave: Paul Kellet's three poles.
			is.pink[0] = 0.99765f * is.pink[0] + white * 0.0990460f;
			is.pink[1] = 0.96300f * is.pink[1] + white * 0.2965164f;
			is.pink[2] = 0.57000f * is.pink[2] + white * 1.0526913f;
			sound = is.pink[0] + is.pink[1] + is.pink[2] + white * 0.1848f;
			loud = LOUD_PINK;
			break;
		}
		default: // a tone
			if (have.test == TEST_BALANCE) {
				const bool sounds = is.into < TURN_ON;
				goal[0] = sounds && !(is.turn & 1);
				goal[1] = sounds && is.turn & 1;
				if (++is.into == TURN_ALL) {
					is.into = 0;
					if (++is.turn == TURNS) {
						is.turn = 0;
						if (on && !by_hand) {
							place = roundf(place * STEPS + 1) / STEPS;
							running = place <= 1;
							place = place > 1 ? 1 : place;
						}
					}
				}
			}
			is.phase += (from_hz + (to_hz - from_hz) * (float)i / CHUNK) / TONE_RATE;
			is.phase -= (float)(int)is.phase;
			sound = sine(is.phase);
			loud = have.test == TEST_BASS ? LOUD_BASS : LOUD_TONE;
			break;
		}
		is.level += on ? FADE : -FADE;
		is.level = is.level < 0 ? 0 : is.level > 1 ? 1 : is.level;
		for (int side = 0; side < 2; side++) {
			float off = goal[side] - is.side[side];
			is.side[side] = off > TURN ? is.side[side] + TURN : off < -TURN ? is.side[side] - TURN : goal[side];
			// Less than one step of sixteen bits is left to chance, not cut off: a quiet
			// tone stays a tone.
			float value = sound * loud * is.level * is.side[side] * 32767.0f;
			if (is.level > 0 && is.side[side] != 0)
				value += (noise() + noise()) * 0.5f;
			out[2 * i + side] = (int16_t)lrintf(value);
		}
	}
	is.hz = to_hz;
	mark->is = (tone_heard_t){place, is.level > 0 && is.side[0] != 0, is.level > 0 && is.side[1] != 0};
}

static void *tone_main(void *unused) {
	(void)unused;
	int16_t out[2 * CHUNK];
	pthread_mutex_lock(&lock);
	while (!over) {
		if (!running && is.level <= 0) {
			quiet = true;
			pthread_cond_broadcast(&changed);
			pthread_cond_wait(&changed, &lock);
			continue;
		}
		quiet = false;
		pthread_mutex_unlock(&lock);
		bool room = sonix_sound_wait(AHEAD, 200);
		pthread_mutex_lock(&lock);
		if (!room) {
			if (!running)
				is.level = 0; // nobody takes it any more
			continue;
		}
		make(out);
		sonix_sound(out, CHUNK);
	}
	pthread_mutex_unlock(&lock);
	return NULL;
}

bool tone_open(void) {
	for (int i = 0; i <= SINES; i++)
		sines[i] = sinf(2 * (float)M_PI * (float)i / SINES);
	return open_ = pthread_create(&thread, NULL, tone_main, NULL) == 0;
}

void tone_close(void) {
	if (!open_)
		return;
	tone_run(false);
	for (int i = 0; i < 30 && !quiet; i++)
		usleep(10000);
	sonix_sound_wait(0, 200);
	pthread_mutex_lock(&lock);
	over = true;
	pthread_cond_broadcast(&changed);
	pthread_mutex_unlock(&lock);
	pthread_join(thread, NULL);
	open_ = false;
}

void tone_choose(test_t test, int choice) {
	pthread_mutex_lock(&lock);
	if (test != want.test) {
		place = 0;
		by_hand = false;
	}
	want.test = test;
	want.choice = choice;
	pthread_mutex_unlock(&lock);
}

void tone_run(bool on) {
	pthread_mutex_lock(&lock);
	if (running != on) {
		running = on;
		if (on) {
			by_hand = false;
			if (place >= 1 && want.test != TEST_BASS)
				place = 0;
			is.into = is.turn = 0; // the bell and the balance begin anew; it is silent now, or nearly
		}
		pthread_cond_broadcast(&changed);
	}
	pthread_mutex_unlock(&lock);
}

bool tone_running(void) { return running; }

void tone_put(float at) {
	pthread_mutex_lock(&lock);
	put_at = at < 0 ? 0 : at > 1 ? 1 : at;
	if (!running)
		place = put_at;
	by_hand = running = true;
	pthread_cond_broadcast(&changed);
	pthread_mutex_unlock(&lock);
}

tone_heard_t tone_heard(void) {
	uint32_t heard = sonix_sound_heard();
	pthread_mutex_lock(&lock);
	tone_heard_t found = {place, false, false};
	for (uint32_t i = 1; !quiet && i <= marks_made && i <= MARKS; i++) {
		const mark_t *one = &marks[(marks_made - i) % MARKS];
		if ((int32_t)(heard - one->from) >= 0) {
			found = one->is;
			break;
		}
	}
	pthread_mutex_unlock(&lock);
	return found;
}
