// From sonix-player:
// cc -std=gnu11 -O1 -g -Wall -Wextra -Werror -ffunction-sections -fdata-sections -I. tests/ota_download_test.c
// src/system/core/sha256.c -Wl,--gc-sections -pthread -o /tmp/ota_download_test
// /tmp/ota_download_test
//
// The download of a release onto the card: what stands there afterwards when it
// goes well, when the connection drops, when the file is not the one that was
// published, when it is stopped and when the card is taken away. A server in
// memory stands in for the network, a folder in /tmp for the card.
#define _GNU_SOURCE
#define sleep(seconds) fixture_sleep(seconds)
unsigned fixture_sleep(unsigned seconds);
#include "src/system/device/ota.c"
#undef sleep
#include <assert.h>
#include <sys/stat.h>

#define SIZE (700 * 1024 + 13)

static unsigned char published[SIZE];
static char card[64], sum[SHA256_HEX_LEN];

// The server.
static long at, drop_at, says; // where the stream is; where it ends too soon; the length it announces
static int opens, resumes, drops, refuse_resumes, slept;
static bool refuse_open, open_stream, card_open_while_connecting;
static long cancel_at, wrong_at;

static bool part_is_open(void) {
	char link[700], target[700];
	for (int fd = 3; fd < 64; fd++) {
		snprintf(link, sizeof(link), "/proc/self/fd/%d", fd);
		ssize_t n = readlink(link, target, sizeof(target) - 1);
		if (n > 0) {
			target[n] = '\0';
			if (strstr(target, ".part")) {
				return true;
			}
		}
	}
	return false;
}

unsigned fixture_sleep(unsigned seconds) {
	slept += (int)seconds;
	card_open_while_connecting |= part_is_open();
	return 0;
}

const char *storage_sd_root(void) { return card; }
const char *http_last_error(void) { return NULL; }
const char *sysinfo_ota_repo(void) { return "owner/firmware"; }
const char *sysinfo_os_version(void) { return "1.5.3"; }

bool http_stream_open(http_stream_t *st, const char *url, int timeout) {
	assert(strcmp(url, release.url) == 0 && timeout == DOWNLOAD_TIMEOUT_SECS && !open_stream);
	opens++;
	card_open_while_connecting |= part_is_open();
	if (refuse_open) {
		return false;
	}
	st->content_length = says;
	at = 0;
	open_stream = true;
	return true;
}

bool http_stream_resume(http_stream_t *st, const char *url, long have, int timeout) {
	(void)st, (void)url, (void)timeout;
	assert(!open_stream);
	resumes++;
	card_open_while_connecting |= part_is_open();
	if (refuse_resumes > 0) {
		refuse_resumes--;
		return false;
	}
	at = have;
	open_stream = true;
	return true;
}

int http_stream_read(http_stream_t *st, void *buf, int len) {
	(void)st;
	assert(open_stream);
	if (cancel_at && at >= cancel_at) {
		cancel_at = 0;
		ota_card_release();
		return -1; // the socket shut under the reader
	}
	if (drops > 0 && at >= drop_at) {
		drops--;
		drop_at += 100 * 1024;
		return 0;
	}
	int n = len > 10000 ? 10000 : len;
	if (at + n > SIZE) {
		n = (int)(SIZE - at);
	}
	memcpy(buf, published + at, (size_t)n);
	if (wrong_at && wrong_at >= at && wrong_at < at + n) {
		((unsigned char *)buf)[wrong_at - at] ^= 1;
	}
	at += n;
	return n;
}

void http_stream_close(http_stream_t *st) {
	(void)st;
	assert(open_stream);
	open_stream = false;
}

static int woken;
void http_stream_wake(http_stream_t *st) {
	assert(st);
	woken++;
}

static const char *on_card(const char *name) {
	static char path[256];
	snprintf(path, sizeof(path), "%s/%s", card, name);
	return path;
}

static bool there(const char *name) { return access(on_card(name), F_OK) == 0; }

static void put(const char *name, const char *text) {
	FILE *f = fopen(on_card(name), "wb");
	assert(f && fputs(text, f) >= 0 && fclose(f) == 0);
}

static bool whole(void) {
	static unsigned char got[SIZE + 1];
	FILE *f = fopen(on_card("r1.upt"), "rb");
	size_t n = f ? fread(got, 1, sizeof(got), f) : 0;
	if (f) {
		fclose(f);
	}
	return n == SIZE && memcmp(got, published, SIZE) == 0;
}

static ota_result_t run(void) {
	opens = resumes = slept = woken = 0;
	card_open_while_connecting = false;
	state = OTA_DOWNLOADING; // as ota_download_start() leaves it for the worker
	cancel_requested = false;
	progress_done = 0;
	finish(do_download());
	assert(!open_stream && !part_is_open() && !active_stream);
	assert(!there("r1.upt.part") && !card_open_while_connecting);
	assert(ota_state() == OTA_FINISHED && !ota_busy());
	return ota_result();
}

int main(void) {
	for (long i = 0; i < SIZE; i++) {
		published[i] = (unsigned char)(i * 31 + (i >> 9));
	}
	sha256_ctx c;
	sha256_init(&c);
	sha256_update(&c, published, SIZE);
	sha256_final_hex(&c, sum);

	snprintf(card, sizeof(card), "/tmp/ota-card.XXXXXX");
	assert(mkdtemp(card));
	snprintf(stem, sizeof(stem), "r1");
	snprintf(release.url, sizeof(release.url), "https://github.com/owner/firmware/releases/download/v1.5.4/r1.upt");
	snprintf(release.sha256, sizeof(release.sha256), "%s", sum);
	release.size = SIZE;
	release_valid = true;
	says = SIZE;

	// In one go; an older file goes, whatever way it is spelled, and nothing else does.
	put("R1.UPT", "old");
	put("r3proii.upt", "another model");
	assert(run() == OTA_OK && whole() && !there("R1.UPT") && there("r3proii.upt"));
	assert(opens == 1 && resumes == 0 && progress_done == SIZE);

	// The connection drops three times, and the server is not back at once.
	drops = 3;
	drop_at = 50 * 1024;
	refuse_resumes = 2;
	assert(run() == OTA_OK && whole());
	assert(opens == 1 && resumes == 5 && slept == 5 * RESUME_PAUSE_SECS);

	// It never comes back: given up, and the file that was there stays.
	drops = 1;
	drop_at = 200 * 1024;
	refuse_resumes = 1000;
	assert(run() == OTA_DOWNLOAD_FAILED && whole() && resumes == DOWNLOAD_RESUMES);
	refuse_resumes = 0;

	// Not the file that was published: by its sum, and by its length.
	wrong_at = 300 * 1024;
	assert(run() == OTA_CORRUPT && whole());
	wrong_at = 0;
	says = SIZE - 1;
	assert(run() == OTA_CORRUPT && whole());
	says = 0; // a server that does not say
	assert(run() == OTA_OK && whole());
	says = SIZE;

	// Stopped while a read waits, and while the connection is down.
	cancel_at = 100 * 1024;
	assert(run() == OTA_CANCELLED && whole() && woken == 1 && resumes == 0);

	// No server, no card, no room.
	refuse_open = true;
	assert(run() == OTA_DOWNLOAD_FAILED && opens == 1);
	refuse_open = false;
	release.size = 1L << 52;
	assert(run() == OTA_NO_SPACE && opens == 0);
	release.size = SIZE;
	char was[sizeof(card)];
	memcpy(was, card, sizeof(card));
	card[0] = '\0';
	assert(do_download() == OTA_NO_CARD);
	memcpy(card, was, sizeof(card));
	assert(whole());

	// A check is not the card's business.
	state = OTA_CHECKING;
	cancel_requested = false;
	ota_card_release();
	assert(!cancel_requested);
	state = OTA_IDLE;
	assert(!cancel_requested && !ota_busy());

	assert(remove(on_card("r1.upt")) == 0 && remove(on_card("r3proii.upt")) == 0 && rmdir(card) == 0);
	puts("ota_download_test: ok");
	return 0;
}
