// A sound card that takes its time, for LD_PRELOAD: ALSA's "null" one swallows whatever
// it is given at once, and a program that goes by the sound would run away with it.
//
// SONIX_PACED_OUT names a file for what was played: for every piece the moment its first
// frame is heard (int64, CLOCK_MONOTONIC us), rate, frames (int32) and the left channel
// of them (int16).
#define _GNU_SOURCE
#include <alsa/asoundlib.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static snd_pcm_t *card;
static int64_t written, begun; // frames since the start, and when that was
static unsigned rate, channels;
static snd_pcm_uframes_t room;
static snd_pcm_format_t format;
static bool dry;

static int64_t now(void) {
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

static int64_t held(void) { return begun ? written - (now() - begun) * rate / 1000000 : 0; }

static void meet(snd_pcm_t *pcm) {
	if (card == pcm)
		return;
	snd_pcm_hw_params_t *p;
	snd_pcm_hw_params_alloca(&p);
	card = pcm;
	written = begun = 0;
	dry = false;
	if (snd_pcm_hw_params_current(pcm, p) || snd_pcm_hw_params_get_rate(p, &rate, NULL) || snd_pcm_hw_params_get_buffer_size(p, &room) || snd_pcm_hw_params_get_channels(p, &channels) || snd_pcm_hw_params_get_format(p, &format))
		rate = 44100, room = 4096, channels = 2, format = SND_PCM_FORMAT_S16_LE;
}

static void note(const void *frames, int64_t count, int64_t at) {
	static FILE *file;
	if (!file && !(getenv("SONIX_PACED_OUT") && (file = fopen(getenv("SONIX_PACED_OUT"), "wb"))))
		return;
	int32_t head[2] = {(int32_t)rate, (int32_t)count};
	fwrite(&at, 8, 1, file);
	fwrite(head, 4, 2, file);
	bool wide = format != SND_PCM_FORMAT_S16_LE;
	for (int64_t i = 0; i < count; i++) {
		int16_t left = wide ? (int16_t)(((const int32_t *)frames)[i * channels] >> 16) : ((const int16_t *)frames)[i * channels];
		fwrite(&left, 2, 1, file);
	}
	fflush(file);
}

snd_pcm_sframes_t snd_pcm_writei(snd_pcm_t *pcm, const void *frames, snd_pcm_uframes_t count) {
	pthread_mutex_lock(&lock);
	meet(pcm);
	if (begun && held() < 0 && !dry) {
		dry = true;
		pthread_mutex_unlock(&lock);
		return -EPIPE;
	}
	if (!begun || dry) {
		begun = now();
		written = 0;
		dry = false;
	}
	int64_t some = (int64_t)count < (int64_t)room ? (int64_t)count : (int64_t)room;
	while (held() + some > (int64_t)room) {
		pthread_mutex_unlock(&lock);
		usleep(500);
		pthread_mutex_lock(&lock);
	}
	note(frames, some, begun + written * 1000000 / rate);
	written += some;
	pthread_mutex_unlock(&lock);
	return some;
}

int snd_pcm_delay(snd_pcm_t *pcm, snd_pcm_sframes_t *out) {
	pthread_mutex_lock(&lock);
	int64_t is = card == pcm ? held() : 0;
	*out = is > 0 ? is : 0;
	pthread_mutex_unlock(&lock);
	return 0;
}

int snd_pcm_close(snd_pcm_t *pcm) {
	static int (*real)(snd_pcm_t *);
	if (!real)
		real = (int (*)(snd_pcm_t *))dlsym(RTLD_NEXT, "snd_pcm_close");
	pthread_mutex_lock(&lock);
	if (card == pcm)
		card = NULL;
	pthread_mutex_unlock(&lock);
	return real(pcm);
}
