#include "click.h"

#include <math.h>
#include <pthread.h>
#include <string.h>

#include "../sdk/sonix.h"

#define CHUNK (CLICK_RATE / 200)		// 5 ms, made at once
#define AHEAD (CLICK_RATE * 30 / 1000) // waiting for the card, beside what it holds itself

// Each click: a bright tone and its octave, struck in a millisecond and dying away in a
// few more, faded to nothing at the end.
#define CLICK_FRAMES (CLICK_RATE * 60 / 1000)
#define ATTACK_S 0.001
#define FADE_FRAMES (CLICK_RATE * 5 / 1000)
#define STRONG_HZ 1760.0
#define WEAK_HZ 1320.0

#define MARKS 16 // the last beats made: more than are on their way at once

typedef struct {
	uint32_t at; // the frame it starts with, by sonix_sound_given()
	uint32_t interval, count;
	int beat;
} mark_t;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
static pthread_t thread;
static bool open_, over, running, new_bar;
static int bpm_now, beats_now;
static mark_t marks[MARKS];
static uint32_t marks_made; // since it was started
static int16_t strong[CLICK_FRAMES], weak[CLICK_FRAMES];

static void strike(int16_t *out, double hz, double level, double decay_ms) {
	for (int i = 0; i < CLICK_FRAMES; i++) {
		double t = (double)i / CLICK_RATE;
		double loud = (t < ATTACK_S ? t / ATTACK_S : 1.0) * exp(-t * 1000.0 / decay_ms);
		if (i >= CLICK_FRAMES - FADE_FRAMES)
			loud *= (double)(CLICK_FRAMES - i) / FADE_FRAMES;
		double tone = (sin(2.0 * M_PI * hz * t) + 0.35 * sin(4.0 * M_PI * hz * t)) / 1.35;
		out[i] = (int16_t)lrint(32767.0 * level * loud * tone);
	}
}

// Where the last beat fell and what still sounds of it; the thread's own.
static struct {
	double last;		   // in frames since the start
	uint64_t frame;		   // of those made
	const int16_t *sounds; // NULL: nothing does
	int into, place;
	bool any;
} at;

// The next few milliseconds. Lock held.
static void make(int16_t *out) {
	const double interval = CLICK_RATE * 60.0 / bpm_now;
	if (new_bar)
		at.place = 0;
	new_bar = false;
	for (int i = 0; i < CHUNK; i++) {
		double now = (double)(at.frame + (uint64_t)i);
		if (!at.any || now >= at.last + interval) {
			// On the grid when this is the beat that was expected; from here when the
			// tempo has just gone up past where the grid was.
			at.last = at.any && now - (at.last + interval) < 1.0 ? at.last + interval : now;
			at.any = true;
			int beat = at.place % beats_now;
			at.sounds = beats_now > 1 && beat == 0 ? strong : weak;
			at.into = 0;
			at.place = beat + 1;
			marks[marks_made % MARKS] = (mark_t){sonix_sound_given() + (uint32_t)i, (uint32_t)interval, marks_made, beat};
			marks_made++;
		}
		int16_t sample = at.sounds ? at.sounds[at.into++] : 0;
		if (at.into == CLICK_FRAMES)
			at.sounds = NULL;
		out[2 * i] = out[2 * i + 1] = sample;
	}
	at.frame += CHUNK;
}

static void *click_main(void *unused) {
	(void)unused;
	int16_t out[2 * CHUNK];
	pthread_mutex_lock(&lock);
	while (!over) {
		if (!running) {
			memset(&at, 0, sizeof(at));
			pthread_cond_wait(&changed, &lock);
			continue;
		}
		pthread_mutex_unlock(&lock);
		bool room = sonix_sound_wait(AHEAD, 200);
		pthread_mutex_lock(&lock);
		if (!room || !running)
			continue;
		make(out);
		sonix_sound(out, CHUNK);
	}
	pthread_mutex_unlock(&lock);
	return NULL;
}

bool click_open(int bpm, int beats) {
	strike(strong, STRONG_HZ, 0.80, 14.0);
	strike(weak, WEAK_HZ, 0.55, 10.0);
	click_set_bpm(bpm);
	click_set_beats(beats);
	return open_ = pthread_create(&thread, NULL, click_main, NULL) == 0;
}

void click_close(void) {
	if (!open_)
		return;
	click_run(false);
	pthread_mutex_lock(&lock);
	over = true;
	pthread_cond_signal(&changed);
	pthread_mutex_unlock(&lock);
	pthread_join(thread, NULL);
	open_ = false;
}

void click_run(bool on) {
	pthread_mutex_lock(&lock);
	if (running != on) {
		running = on;
		marks_made = 0;
		new_bar = true;
		if (!on)
			sonix_sound_drop();
		pthread_cond_signal(&changed);
	}
	pthread_mutex_unlock(&lock);
}

bool click_running(void) { return running; }

static int within(int value, int least, int most) { return value < least ? least : value > most ? most : value; }

void click_set_bpm(int bpm) {
	pthread_mutex_lock(&lock);
	bpm_now = within(bpm, BPM_MIN, BPM_MAX);
	pthread_mutex_unlock(&lock);
}

void click_set_beats(int beats) {
	pthread_mutex_lock(&lock);
	beats = within(beats, 1, BEATS_MAX);
	new_bar = new_bar || beats != beats_now;
	beats_now = beats;
	pthread_mutex_unlock(&lock);
}

int click_bpm(void) { return bpm_now; }
int click_beats(void) { return beats_now; }

bool click_position(int *beat, uint32_t *count, float *phase) {
	uint32_t heard = sonix_sound_heard();
	bool found = false;
	pthread_mutex_lock(&lock);
	for (uint32_t i = 1; running && !found && i <= marks_made && i <= MARKS; i++) {
		const mark_t *one = &marks[(marks_made - i) % MARKS];
		int32_t since = (int32_t)(heard - one->at);
		if (since < 0)
			continue; // on its way still
		*beat = one->beat;
		*count = one->count;
		*phase = (uint32_t)since < one->interval ? (float)since / (float)one->interval : 1.0f;
		found = true;
	}
	pthread_mutex_unlock(&lock);
	return found;
}
