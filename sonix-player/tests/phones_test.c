// The sounds of the plugin "phones" (plugins/phones/tone.c), made without a sound card:
//
//   cc -std=gnu11 -I. -o /tmp/phones_test tests/phones_test.c -lm -lpthread && /tmp/phones_test
#include "plugins/phones/tone.c"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static uint32_t given;
int sonix_sound(const int16_t *frames, int count) { return (void)frames, count; }
bool sonix_sound_wait(int most, int ms) { return (void)most, (void)ms, true; }
uint32_t sonix_sound_given(void) { return given; }
uint32_t sonix_sound_heard(void) { return given; }

typedef struct {
	double loud[2], together; // in the mean, and how alike the sides are: 1, -1
	int peak, jump;			  // the highest sample, the widest step between two
	float last_hz;
	int frames;
} heard_t;

static int16_t last[2];

static heard_t listen(float seconds) { // or until it stops by itself
	heard_t is = {0};
	double both = 0;
	int16_t out[2 * CHUNK];
	while (is.frames < (int)(seconds * TONE_RATE) && (running || have.test != want.test || have.choice != want.choice || is.frames == 0 || seconds < 1)) {
		make(out);
		given += CHUNK;
		for (int i = 0; i < CHUNK; i++) {
			for (int k = 0; k < 2; k++) {
				is.loud[k] += (double)out[2 * i + k] * out[2 * i + k];
				is.peak = abs(out[2 * i + k]) > is.peak ? abs(out[2 * i + k]) : is.peak;
				is.jump = abs(out[2 * i + k] - last[k]) > is.jump ? abs(out[2 * i + k] - last[k]) : is.jump;
				last[k] = out[2 * i + k];
			}
			both += (double)out[2 * i] * out[2 * i + 1];
		}
		is.frames += CHUNK;
		is.last_hz = tone_hz(have.test, place);
	}
	is.together = both / sqrt(is.loud[0] * is.loud[1] + 1e-9);
	for (int k = 0; k < 2; k++)
		is.loud[k] = 20 * log10(sqrt(is.loud[k] / is.frames) / 32768 + 1e-9);
	return is;
}

static heard_t test_of(const char *name, test_t test, int choice, float seconds) {
	tone_run(false);
	listen(0.1f); // what sounded before
	tone_choose(test, choice);
	tone_run(true);
	heard_t is = listen(seconds);
	printf("%-16s %6.1f s  left %6.1f dB  right %6.1f dB  peak %5d  step %5d  alike %5.2f  at %5.0f Hz\n", name, (double)is.frames / TONE_RATE, is.loud[0], is.loud[1], is.peak, is.jump, is.together, is.last_hz);
	return is;
}

int main(void) {
	setvbuf(stdout, NULL, _IONBF, 0);
	for (int i = 0; i <= SINES; i++)
		sines[i] = sinf(2 * (float)M_PI * (float)i / SINES);
	heard_t is = test_of("left", TEST_SIDES, 0, 4);
	assert(is.loud[1] < -150 && is.loud[0] > -40);
	tone_run(false);
	is = listen(0.1f);
	assert(is.jump < 800 && !last[0] && !last[1]); // faded, and then nothing at all
	is = test_of("right", TEST_SIDES, 1, 4);
	assert(is.loud[0] < -150 && is.loud[1] > -40);
	is = test_of("both", TEST_SIDES, 2, 4);
	assert(is.together > 0.99 && fabs(is.loud[0] - is.loud[1]) < 0.3);
	is = test_of("in phase", TEST_PHASE, 0, 6);
	assert(is.together > 0.999 && is.peak < 16000);
	is = test_of("out of phase", TEST_PHASE, 1, 6);
	assert(is.together < -0.999 && is.peak < 16000);
	is = test_of("white", TEST_NOISE, 0, 6);
	assert(is.peak < 6000);
	const double white = is.loud[0];
	is = test_of("pink", TEST_NOISE, 1, 6);
	assert(is.peak < 16000 && fabs(is.loud[0] - white) < 8);

	is = test_of("range", TEST_RANGE, 0, 60);
	assert(!running && is.last_hz > 19990 && is.frames > 31 * TONE_RATE && is.frames < 33 * TONE_RATE && is.peak < 4200);
	listen(0.1f);
	assert(!last[0]);
	tone_run(true); // from the start again
	is = listen(0.2f);
	assert(is.last_hz < 30);
	tone_put(0.5f); // and where a finger puts it, it stays
	listen(0.5f);
	is = listen(5);
	assert(running && fabsf(is.last_hz - 632.5f) < 2);
	tone_run(false);
	listen(0.1f);
	tone_run(true); // on from there
	is = listen(3);
	assert(is.last_hz > 900 && is.last_hz < 1300);

	is = test_of("bass", TEST_BASS, 0, 45);
	assert(running && is.last_hz < 200 && is.peak < 6700 && is.jump < 400);
	is = test_of("balance", TEST_BALANCE, 0, 90);
	assert(!running && is.last_hz > 9990 && fabs(is.loud[0] - is.loud[1]) < 0.2 && fabs(is.together) < 0.05);

	// From anything to anything: never a step that the sound itself does not have.
	for (int from = 0; from < TESTS; from++)
		for (int to = 0; to < TESTS; to++) {
			if (from == TEST_NOISE || to == TEST_NOISE || from == TEST_PHASE || to == TEST_PHASE)
				continue;
			tone_choose((test_t)from, 0);
			tone_run(true);
			listen(0.33f);
			tone_choose((test_t)to, 0);
			assert(listen(0.5f).jump < 800);
		}
	puts("phones: well");
	return 0;
}
