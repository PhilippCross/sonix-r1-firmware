// The receiver's own thread against doubles of ALSA, of the Bluetooth worker and of
// the output, in real time: a phone that goes quiet, a codec change, a track change,
// leaving and coming back at once, an output that somebody else closes.
// From sonix-player: cc -O1 -g -std=gnu11 -Wall -Wextra -I. tests/btreceiver_test.c
// -pthread -o /tmp/btreceiver_test && /tmp/btreceiver_test
// (add -fsanitize=address,undefined or -fsanitize=thread)
#include "src/system/bluetooth/btreceiver.c"

#include <assert.h>
#include <stdatomic.h>
#include <sys/eventfd.h>

// ---- the phone: one stream, and how it is announced ------------------------
static pthread_mutex_t world = PTHREAD_MUTEX_INITIALIZER;
static bt_stream_t on_air = {"SBC", 44100, 2, 16}, answer;
static unsigned moved, answers, read_at, asked;
static bool sends = true, playing = true;
static int answer_late_ms;

static void *worker(void *user) { // one answer, as the Bluetooth worker gives it
	(void)user;
	pthread_mutex_lock(&world);
	unsigned at = moved;
	bt_stream_t read = on_air;
	int late = answer_late_ms;
	pthread_mutex_unlock(&world);
	usleep((useconds_t)(5 + late) * 1000);
	pthread_mutex_lock(&world);
	answer = read;
	read_at = at;
	answers++;
	pthread_mutex_unlock(&world);
	return NULL;
}
void bluetooth_refresh_receiver(void) {
	pthread_mutex_lock(&world);
	asked++;
	pthread_mutex_unlock(&world);
	pthread_t t;
	assert(pthread_create(&t, NULL, worker, NULL) == 0);
	pthread_detach(t);
}
#define LOCKED(type, value) \
	pthread_mutex_lock(&world); \
	type it = value; \
	pthread_mutex_unlock(&world); \
	return it;
unsigned bluetooth_receiver_answers(void) { LOCKED(unsigned, answers) }
bool bluetooth_receiver_current(void) { LOCKED(bool, answers && read_at == moved) }
bool bluetooth_receiver_playing(void) { LOCKED(bool, playing) }
bool bluetooth_receiver_stream(bt_stream_t *out) {
	pthread_mutex_lock(&world);
	*out = answer;
	pthread_mutex_unlock(&world);
	return out->codec[0] != '\0';
}
bool bluetooth_receiver_device(char *mac, int mac_size, char *name, int name_size) {
	if (mac)
		snprintf(mac, (size_t)mac_size, "AA:BB:CC:DD:EE:FF");
	if (name)
		snprintf(name, (size_t)name_size, "Phone");
	return true;
}
int bluetooth_receiver_sending(unsigned *serial_out) {
	if (serial_out)
		*serial_out = 0;
	return 1;
}
void bluetooth_receiver_command(const char *member) { (void)member; }
void bluetooth_receiver_note_playing(bool on) { (void)on; }

// ---- the output ------------------------------------------------------------
static bool begun;
static unsigned begins, ends, writes, overlaps;
static int out_rate, write_blocks_ms;
bool audio_external_begin_latency(int rate, int channels, int bits, int ms) {
	(void)channels, (void)bits, (void)ms;
	pthread_mutex_lock(&world);
	overlaps += begun; // the session before has not let go of it
	begun = true;
	out_rate = rate;
	begins++;
	pthread_mutex_unlock(&world);
	return true;
}
int audio_external_write(const void *frames, int count) {
	(void)frames;
	pthread_mutex_lock(&world);
	int blocks = write_blocks_ms, took = begun ? count : 0;
	writes += begun;
	pthread_mutex_unlock(&world);
	usleep((useconds_t)blocks * 1000);
	return took;
}
bool audio_external_begun(void) { LOCKED(bool, begun) }
void audio_external_end(void) {
	pthread_mutex_lock(&world);
	begun = false;
	ends++;
	pthread_mutex_unlock(&world);
}
void audio_stop(void) {}
long config_get_int(const char *section, const char *key, long fallback) {
	(void)section, (void)key;
	return fallback;
}
const char *tr(const char *key) { return key; }
void thread_be_realtime(const char *name, int priority) { (void)name, (void)priority; }
void thread_be_background(const char *name) { (void)name; }

// ---- ALSA: frames come at the rate's own pace while the phone sends ----------
typedef struct {
	bt_stream_t of;
	uint32_t from;
	uint64_t taken;
	bool nonblock;
	int fd;
} fake_t;
static unsigned opens;
int snd_pcm_open(snd_pcm_t **pcm, const char *name, snd_pcm_stream_t stream, int mode) {
	assert(stream == SND_PCM_STREAM_CAPTURE && strstr(name, "DEV=AA:BB:CC:DD:EE:FF") && !mode);
	fake_t *f = calloc(1, sizeof(*f));
	pthread_mutex_lock(&world);
	f->of = on_air;
	opens++;
	pthread_mutex_unlock(&world);
	f->from = now_ms();
	f->fd = eventfd(0, EFD_NONBLOCK);
	*pcm = (snd_pcm_t *)f;
	return 0;
}
int snd_pcm_set_params(snd_pcm_t *pcm, snd_pcm_format_t format, snd_pcm_access_t access, unsigned channels, unsigned rate, int resample, unsigned latency) {
	(void)pcm, (void)format, (void)access, (void)channels, (void)rate, (void)resample, (void)latency;
	return 0;
}
int snd_pcm_nonblock(snd_pcm_t *pcm, int on) {
	((fake_t *)pcm)->nonblock = on;
	return 0;
}
int snd_pcm_close(snd_pcm_t *pcm) {
	close(((fake_t *)pcm)->fd);
	free(pcm);
	return 0;
}
static uint64_t ready(fake_t *f) {
	pthread_mutex_lock(&world);
	bool live = sends && !strcmp(f->of.codec, on_air.codec) && f->of.rate == on_air.rate;
	pthread_mutex_unlock(&world);
	uint64_t made = (uint64_t)(now_ms() - f->from) * f->of.rate / 1000;
	if (!live)
		f->from = now_ms() - (uint32_t)(f->taken * 1000 / f->of.rate); // nothing more comes
	return live && made > f->taken ? made - f->taken : 0;
}
snd_pcm_sframes_t snd_pcm_readi(snd_pcm_t *pcm, void *out, snd_pcm_uframes_t want) {
	fake_t *f = (fake_t *)pcm;
	assert(f->nonblock); // or it would wait here for ever
	uint64_t have = ready(f);
	if (!have)
		return -EAGAIN;
	have = have < want ? have : want;
	memset(out, 1, have * f->of.channels * sample_bytes(f->of.bits));
	f->taken += have;
	return (snd_pcm_sframes_t)have;
}
int snd_pcm_poll_descriptors_count(snd_pcm_t *pcm) {
	(void)pcm;
	return 1;
}
int snd_pcm_poll_descriptors(snd_pcm_t *pcm, struct pollfd *fds, unsigned space) {
	assert(space >= 1);
	if (ready((fake_t *)pcm) < 800) // a period of it
		usleep(10000);
	if (ready((fake_t *)pcm))
		eventfd_write(((fake_t *)pcm)->fd, 1);
	*fds = (struct pollfd){.fd = ((fake_t *)pcm)->fd, .events = POLLIN};
	return 1;
}
int snd_pcm_poll_descriptors_revents(snd_pcm_t *pcm, struct pollfd *fds, unsigned count, unsigned short *revents) {
	(void)pcm, (void)count;
	eventfd_t gone;
	eventfd_read(fds->fd, &gone);
	*revents = POLLIN;
	return 0;
}
int snd_pcm_recover(snd_pcm_t *pcm, int error, int silent) {
	(void)pcm, (void)silent;
	return error;
}
const char *snd_strerror(int error) { return strerror(-error); }

// ---- the cases -------------------------------------------------------------
#define GET(what) ({ pthread_mutex_lock(&world); __typeof__(what) it_ = (what); pthread_mutex_unlock(&world); it_; })
#define SET(what) ({ pthread_mutex_lock(&world); what; pthread_mutex_unlock(&world); })
#define WITHIN(ms, what) ({ \
	uint32_t from_ = now_ms(); \
	while (!(what) && now_ms() - from_ < (ms)) \
		usleep(2000); \
	if (!(what)) { \
		fprintf(stderr, "line %d: not within %d ms: %s\n", __LINE__, (ms), #what); \
		abort(); \
	} \
	now_ms() - from_; \
})
static int alive(void) {
	pthread_mutex_lock(&lock);
	int now = threads_alive;
	pthread_mutex_unlock(&lock);
	return now;
}
static bool carries(const char *codec, unsigned rate) {
	btreceiver_state_t st;
	btreceiver_get_state(&st);
	return st.streaming && !strcmp(st.codec, codec) && st.sample_rate == rate;
}

int main(void) {
	alarm(60);
	assert(btreceiver_start());
	WITHIN(1500, carries("SBC", 44100) && GET(writes) > 10);

	// It runs on, and nobody is asked about it: nothing has been announced.
	unsigned before = GET(asked), opened = GET(opens);
	usleep(2500 * 1000);
	assert(GET(asked) == before && GET(opens) == opened);
	// Another track, another level on the phone: asked once, not opened again.
	SET(moved++);
	WITHIN(1000, GET(asked) == before + 1);
	usleep(700 * 1000);
	assert(GET(opens) == opened && btreceiver_is_streaming());
	puts("PASS a stream that runs is left alone");

	// Another codec. The worker's answer is late, and the one it was giving is old.
	SET(answer_late_ms = 120);
	SET((on_air = (bt_stream_t){"LDAC", 96000, 2, 32}, moved++));
	unsigned took = WITHIN(3000, carries("LDAC", 96000));
	assert(GET(opens) == opened + 1 && GET(out_rate) == 96000); // once: not on the old format first
	SET(answer_late_ms = 0);
	printf("PASS another codec: heard again after %u ms\n", took);

	// The phone goes quiet without a word. The page says so, and leaving works.
	SET((sends = false, playing = false));
	WITHIN(1500, !btreceiver_is_streaming());
	assert(btreceiver_is_active());
	btreceiver_stop();
	took = WITHIN(600, alive() == 0);
	assert(!GET(begun));
	printf("PASS leaving while nothing comes: the thread is gone after %u ms\n", took);

	// A handle that never carries a frame while the phone says it plays.
	SET((playing = true, moved++));
	opened = GET(opens);
	assert(btreceiver_start());
	WITHIN(4500, GET(opens) >= opened + 2);
	SET(sends = true);
	WITHIN(1500, btreceiver_is_streaming());
	puts("PASS a handle with no frames is opened again");

	// Out and in again at once, with the last thread held up in a write.
	SET(write_blocks_ms = 700);
	usleep(300 * 1000);
	unsigned overlapped = GET(overlaps), ended = GET(ends);
	for (int i = 0; i < 3; i++) {
		btreceiver_stop();
		assert(btreceiver_start());
	}
	SET(write_blocks_ms = 0);
	WITHIN(4000, alive() == 1 && btreceiver_is_streaming());
	assert(GET(overlaps) == overlapped && GET(ends) == ended + 1 && GET(begun));
	before = GET(writes);
	usleep(300 * 1000);
	assert(GET(writes) > before && GET(begun));
	puts("PASS leaving and coming back at once: one output, and it stays");

	// Somebody else closes the output.
	before = GET(begins);
	audio_external_end();
	WITHIN(2000, GET(begins) == before + 1 && btreceiver_is_streaming());
	puts("PASS an output closed by another is opened again");

	btreceiver_stop();
	WITHIN(600, alive() == 0);
	assert(!GET(begun));

	// Kept apart from the loop for this.
	assert(reopen_decision(false, 99999, true) == REOPEN_TRY);
	assert(reopen_decision(true, REOPEN_WAIT_MS - 1, false) == REOPEN_TRY);
	assert(reopen_decision(true, REOPEN_WAIT_MS, false) == REOPEN_GUESS);
	assert(reopen_decision(true, REOPEN_WAIT_MS, true) == REOPEN_GIVE_UP);
	puts("Bluetooth receiver: PASS");
	return 0;
}
