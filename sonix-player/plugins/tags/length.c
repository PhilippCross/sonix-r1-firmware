#define _GNU_SOURCE
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "file.h"

// How long a track is, from what its file says at its head, without a look at the music:
// words with times belong to one recording, and its length tells it from the others.

static int whole(double frames, double rate) { return frames > 0 && rate > 0 && frames / rate < 360000 ? (int)(frames / rate + 0.5) : 0; }

static int flac_length(const uint8_t *info) { // of STREAMINFO
	return whole((double)(get_be(info + 13, 5) & 0xfffffffffu), (double)(get_be(info + 10, 3) >> 4));
}

// The last page of the stream says how many samples have gone by.
static int ogg_length(int fd, int64_t size) {
	uint8_t *head = size > 64 ? file_part(fd, 0, 64) : NULL;
	double rate = 0, before = 0;
	uint32_t serial = 0;
	if (head) {
		const uint8_t *body = head + 27 + (head[26] < 8 ? head[26] : 0);
		serial = (uint32_t)get_le(head + 14, 4);
		if (!memcmp(body, "\1vorbis", 7))
			rate = (double)get_le(body + 12, 4);
		else if (!memcmp(body, "OpusHead", 8)) {
			rate = 48000;
			before = (double)get_le(body + 10, 2);
		}
	}
	free(head);
	size_t some = size < 131072 ? (size_t)size : 131072;
	uint8_t *tail = rate > 0 ? file_part(fd, size - (int64_t)some, some) : NULL;
	int seconds = 0;
	for (size_t at = some; tail && at-- > 0 && !seconds;)
		if (some - at >= 27 && !memcmp(tail + at, "OggS", 4) && (uint32_t)get_le(tail + at + 14, 4) == serial && get_le(tail + at + 6, 8) != UINT64_MAX)
			seconds = whole((double)get_le(tail + at + 6, 8) - before, rate);
	free(tail);
	return seconds;
}

// Where the atom `name` is between `at` and `end`; what is in it goes from *at to *end.
static bool atom_find(int fd, const char *name, int64_t *at, int64_t *end) {
	for (int64_t i = *at; i + 8 <= *end;) {
		uint8_t *head = file_part(fd, i, i + 16 <= *end ? 16 : 8);
		if (!head)
			return false;
		int64_t length = (int64_t)get_be(head, 4), skip = 8;
		if (length == 1 && i + 16 <= *end) {
			length = (int64_t)get_be(head + 8, 8);
			skip = 16;
		} else if (!length)
			length = *end - i;
		bool is = !memcmp(head + 4, name, 4);
		free(head);
		if (length < skip || length > *end - i)
			return false;
		if (is) {
			*at = i + skip;
			*end = i + length;
			return true;
		}
		i += length;
	}
	return false;
}

static int mp4_length(int fd, int64_t size) {
	int64_t at = 0, end = size;
	uint8_t *head = atom_find(fd, "moov", &at, &end) && atom_find(fd, "mvhd", &at, &end) && end - at >= 32 ? file_part(fd, at, 32) : NULL;
	int seconds = !head ? 0 : head[0] == 1 ? whole((double)get_be(head + 24, 8), (double)get_be(head + 20, 4)) : whole((double)get_be(head + 16, 4), (double)get_be(head + 12, 4));
	free(head);
	return seconds;
}

static double wide_float(const uint8_t *at) { // of 80 bits
	double value = (double)get_be(at + 2, 8);
	for (int by = (int)(get_be(at, 2) & 0x7fff) - 16383 - 63; by; by += by < 0 ? 1 : -1)
		value = by < 0 ? value / 2 : value * 2;
	return value;
}

static int chunk_length(int fd, int64_t size, bool big) {
	double rate = 0;
	for (int64_t i = 12; i + 8 <= size;) {
		uint8_t *head = file_part(fd, i, size - i < 32 ? 8 : 32);
		if (!head)
			return 0;
		int64_t body = (int64_t)(big ? get_be(head + 4, 4) : get_le(head + 4, 4));
		int seconds = 0;
		bool full = size - i >= 32, here = false;
		if (big && full && !memcmp(head, "COMM", 4) && (get_be(head + 16, 2) & 0x7fff) < 16500) {
			seconds = whole((double)get_be(head + 10, 4), wide_float(head + 16));
			here = true;
		} else if (!big && full && !memcmp(head, "fmt ", 4))
			rate = (double)get_le(head + 16, 4); // bytes in a second
		else if (!big && !memcmp(head, "data", 4)) {
			seconds = whole((double)(body > size - i - 8 ? size - i - 8 : body), rate);
			here = true;
		}
		free(head);
		if (here)
			return seconds;
		i += 8 + body + (body & 1);
	}
	return 0;
}

static int monkey_length(int fd, int64_t at, int64_t size) {
	uint8_t *head = size - at > 96 ? file_part(fd, at, 96) : NULL;
	int seconds = 0;
	if (head && get_le(head + 4, 2) >= 3980) { // older ones say it in another way
		size_t from = (size_t)get_le(head + 8, 4);
		if (from <= 96 - 24 && get_le(head + from + 12, 4))
			seconds = whole((double)get_le(head + from + 4, 4) * (double)(get_le(head + from + 12, 4) - 1) + (double)get_le(head + from + 8, 4), (double)get_le(head + from + 20, 4));
	}
	free(head);
	return seconds;
}

static int wavpack_length(int fd, int64_t at, int64_t size) {
	static const int RATE[16] = {6000, 8000, 9600, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000, 64000, 88200, 96000, 192000, 0};
	uint8_t *head = size - at > 32 ? file_part(fd, at, 32) : NULL;
	int seconds = head && get_le(head + 12, 4) != UINT32_MAX ? whole((double)get_le(head + 12, 4), RATE[get_le(head + 24, 4) >> 23 & 15]) : 0;
	free(head);
	return seconds;
}

static int dsf_length(int fd, int64_t size) {
	uint8_t *head = size > 80 ? file_part(fd, 0, 80) : NULL;
	int seconds = head && !memcmp(head + 28, "fmt ", 4) ? whole((double)get_le(head + 64, 8), (double)get_le(head + 56, 4)) : 0;
	free(head);
	return seconds;
}

// A frame of MPEG sound of the third layer: how long it is, 0 when it is none.
typedef struct {
	int size, rate, bits, samples, side;
} frame_t;

static bool frame_read(const uint8_t *at, frame_t *out) {
	static const short BITS[2][15] = {{0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320}, {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160}};
	static const int RATE[3] = {44100, 48000, 32000};
	int version = at[1] >> 3 & 3, layer = at[1] >> 1 & 3, bits = at[2] >> 4, rate = at[2] >> 2 & 3;
	if (at[0] != 0xff || (at[1] & 0xe0) != 0xe0 || version == 1 || layer != 1 || !bits || bits == 15 || rate == 3)
		return false;
	bool first = version == 3, mono = at[3] >> 6 == 3;
	out->rate = RATE[rate] >> (first ? 0 : version == 2 ? 1 : 2);
	out->bits = BITS[!first][bits] * 1000;
	out->samples = first ? 1152 : 576;
	out->size = out->samples / 8 * out->bits / out->rate + (at[2] >> 1 & 1);
	out->side = first ? (mono ? 17 : 32) : (mono ? 9 : 17);
	return true;
}

// -1: it does not say how long it is, and too little was looked at to reckon.
static int mp3_look(int fd, int64_t at, int64_t size, size_t most, bool reckon) {
	size_t some = size - at < (int64_t)most ? (size_t)(size - at) : most;
	uint8_t *data = size > at ? file_part(fd, at, some) : NULL;
	frame_t frame, next;
	int seconds = -1;
	for (size_t i = 0; data && i + 4 <= some; i++) {
		if (!frame_read(data + i, &frame) || (i + (size_t)frame.size + 4 <= some && !frame_read(data + i + frame.size, &next)))
			continue;
		const uint8_t *said = data + i + 4 + frame.side, *other = data + i + 36;
		if (i + 4 + (size_t)frame.side + 12 <= some && (!memcmp(said, "Xing", 4) || !memcmp(said, "Info", 4)) && (said[7] & 1))
			seconds = whole((double)get_be(said + 8, 4) * frame.samples, frame.rate);
		else if (i + 36 + 18 <= some && !memcmp(other, "VBRI", 4))
			seconds = whole((double)get_be(other + 14, 4) * frame.samples, frame.rate);
		else if (reckon) {
			// By its size, when all of it takes as much: else there is no telling.
			bool even = true;
			for (size_t k = i; k + 4 <= some && frame_read(data + k, &next); k += (size_t)next.size)
				even = even && next.bits == frame.bits;
			seconds = even ? whole((double)(size - at - (int64_t)i) * 8, frame.bits) : 0;
		}
		break;
	}
	free(data);
	return seconds;
}

// As a rule it says so right at its head.
static int mp3_length(int fd, int64_t at, int64_t size) {
	int seconds = mp3_look(fd, at, size, 8192, false);
	if (seconds < 0)
		seconds = mp3_look(fd, at, size, 131072, true);
	return seconds > 0 ? seconds : 0;
}

int music_seconds(const char *path) {
	struct stat st;
	int fd = open(path, O_RDONLY | O_CLOEXEC), seconds = 0;
	if (fd < 0)
		return 0;
	int64_t size = fstat(fd, &st) == 0 && S_ISREG(st.st_mode) ? st.st_size : 0, at = id3_length(fd, 0, size);
	uint8_t *head = size - at >= 48 ? file_part(fd, at, 48) : NULL;
	if (head) {
		if (!memcmp(head, "fLaC", 4))
			seconds = (head[4] & 0x7f) == 0 ? flac_length(head + 8) : 0;
		else if (!memcmp(head, "MAC ", 4))
			seconds = monkey_length(fd, at, size);
		else if (!memcmp(head, "wvpk", 4))
			seconds = wavpack_length(fd, at, size);
		else if (!memcmp(head, "OggS", 4))
			seconds = ogg_length(fd, size);
		else if (!memcmp(head + 4, "ftyp", 4))
			seconds = mp4_length(fd, size);
		else if (!memcmp(head, "RIFF", 4) && !memcmp(head + 8, "WAVE", 4))
			seconds = chunk_length(fd, size, false);
		else if (!memcmp(head, "FORM", 4) && !memcmp(head + 8, "AIF", 3))
			seconds = chunk_length(fd, size, true);
		else if (!memcmp(head, "DSD ", 4))
			seconds = dsf_length(fd, size);
		else
			seconds = mp3_length(fd, at, size);
	}
	free(head);
	close(fd);
	return seconds;
}
