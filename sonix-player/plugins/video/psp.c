#include "psp.h"

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

bool psp_named(const char *path) {
	const char *name = strrchr(path, '/');
	name = name ? name + 1 : path;
	if (toupper((unsigned char)name[0]) != 'M' || strcspn(name, ".") != 8)
		return false;
	for (int i = 3; i < 8; i++)
		if (!isdigit((unsigned char)name[i]))
			return false;
	return isalnum((unsigned char)name[1]) && isalnum((unsigned char)name[2]);
}

static uint32_t big(const uint8_t *at, int bytes) {
	uint32_t all = 0;
	while (bytes--)
		all = all << 8 | *at++;
	return all;
}

static void from_utf16(const uint8_t *in, int count, char *out, size_t size) {
	size_t to = 0;
	for (int i = 0; i < count && to + 4 < size; i++) {
		uint32_t c = big(in + 2 * i, 2);
		if (c >= 0xd800 && c < 0xdc00 && i + 1 < count)
			c = 0x10000 + ((c - 0xd800) << 10) + (big(in + 2 * ++i, 2) - 0xdc00);
		if (!c)
			break;
		c = c < ' ' ? ' ' : c;
		if (c < 0x80)
			out[to++] = (char)c;
		else if (c < 0x800) {
			out[to++] = (char)(0xc0 | c >> 6);
			out[to++] = (char)(0x80 | (c & 63));
		} else if (c < 0x10000) {
			out[to++] = (char)(0xe0 | c >> 12);
			out[to++] = (char)(0x80 | (c >> 6 & 63));
			out[to++] = (char)(0x80 | (c & 63));
		} else {
			out[to++] = (char)(0xf0 | (c >> 18 & 7));
			out[to++] = (char)(0x80 | (c >> 12 & 63));
			out[to++] = (char)(0x80 | (c >> 6 & 63));
			out[to++] = (char)(0x80 | (c & 63));
		}
	}
	out[to] = '\0';
}

// moov/uuid "USMT" ..., in it "MTDT": how many, and of each its size, what it is of
// (1: the title), its language, how it is written (1: UTF-16), and itself.
static bool title_in(const uint8_t *in, uint32_t size, char *out, size_t room) {
	if (size < 26 || memcmp(in, "USMT", 4) || memcmp(in + 20, "MTDT", 4))
		return false;
	const uint32_t count = big(in + 24, 2);
	for (uint32_t i = 0, at = 26; i < count && at + 10 <= size; i++) {
		const uint32_t length = big(in + at, 2);
		if (length < 10 || at + length > size)
			break;
		if (big(in + at + 2, 4) == 1 && big(in + at + 8, 2) == 1) {
			from_utf16(in + at + 10, (int)(length - 10) / 2, out, room);
			return out[0] != '\0';
		}
		at += length;
	}
	return false;
}

static bool boxes(FILE *file, long long from, long long to, bool inner, char *out, size_t room) {
	for (int i = 0; i < 200 && from + 8 <= to; i++) {
		uint8_t head[16], in[4096];
		if (fseeko(file, from, SEEK_SET) || fread(head, 1, 8, file) != 8)
			return false;
		long long size = big(head, 4), skip = 8;
		if (size == 1 && fread(head + 8, 1, 8, file) == 8) {
			size = (long long)((uint64_t)big(head + 8, 4) << 32 | big(head + 12, 4));
			skip = 16;
		} else if (!size)
			size = to - from;
		if (size < skip)
			return false;
		if (!inner && !memcmp(head + 4, "moov", 4))
			return boxes(file, from + skip, from + size, true, out, room);
		if (!memcmp(head + 4, "uuid", 4)) {
			size_t want = size - skip < (long long)sizeof(in) ? (size_t)(size - skip) : sizeof(in);
			if (fread(in, 1, want, file) == want && title_in(in, (uint32_t)want, out, room))
				return true;
		}
		from += size;
	}
	return false;
}

bool psp_title(const char *path, char *out, size_t size) {
	FILE *file = fopen(path, "rbe");
	out[0] = '\0';
	if (!file)
		return false;
	fseeko(file, 0, SEEK_END);
	bool well = boxes(file, 0, ftello(file), false, out, size);
	fclose(file);
	return well;
}
