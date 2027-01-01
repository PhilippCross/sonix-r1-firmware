#include "subs.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "../sdk/sonix.h"

typedef struct {
	int32_t from, to; // milliseconds
	char *text;
} sub_t;

static char *all;
static sub_t *subs;
static int count;

static bool is_utf8(const char *text) {
	for (const uint8_t *c = (const uint8_t *)text; *c;) {
		int more = *c < 0x80 ? 0 : (*c & 0xe0) == 0xc0 ? 1 : (*c & 0xf0) == 0xe0 ? 2 : (*c & 0xf8) == 0xf0 ? 3 : -1;
		if (more < 0)
			return false;
		for (c++; more; more--, c++)
			if ((*c & 0xc0) != 0x80)
				return false;
	}
	return true;
}

// Windows-1251, whose letters lie in one piece; the few signs people do write.
static char *from_1251(const char *text) {
	static const struct {
		uint8_t is;
		uint16_t code;
	} SIGN[] = {{0xa8, 0x401}, {0xb8, 0x451}, {0xab, 0xab}, {0xbb, 0xbb}, {0x96, 0x2013}, {0x97, 0x2014}, {0x85, 0x2026}, {0xb9, 0x2116}, {0x93, 0x201c}, {0x94, 0x201d}, {0x84, 0x201e}, {0x91, 0x2018}, {0x92, 0x2019}, {0xb3, 0x456}, {0xb2, 0x406}, {0xbf, 0x457}, {0xaf, 0x407}, {0xba, 0x454}, {0xaa, 0x404}};
	char *out = malloc(strlen(text) * 3 + 1), *to = out;
	for (const uint8_t *c = (const uint8_t *)text; out && *c; c++) {
		unsigned code = *c >= 0xc0 ? 0x410u + *c - 0xc0u : *c;
		for (size_t i = 0; *c >= 0x80 && *c < 0xc0 && i < sizeof(SIGN) / sizeof(SIGN[0]); i++)
			if (SIGN[i].is == *c)
				code = SIGN[i].code;
		if (code < 0x80)
			*to++ = (char)code;
		else if (code < 0x800) {
			*to++ = (char)(0xc0 | code >> 6);
			*to++ = (char)(0x80 | (code & 63));
		} else {
			*to++ = (char)(0xe0 | code >> 12);
			*to++ = (char)(0x80 | (code >> 6 & 63));
			*to++ = (char)(0x80 | (code & 63));
		}
	}
	if (out)
		*to = '\0';
	return out;
}

static int by_time(const void *a, const void *b) {
	int32_t x = ((const sub_t *)a)->from, y = ((const sub_t *)b)->from;
	return (x > y) - (x < y);
}

// Without <i> and {\an8}, in place.
static void tidy(char *text) {
	char *to = text;
	for (const char *c = text; *c; c++) {
		const char *end = *c == '<' ? strchr(c, '>') : *c == '{' ? strchr(c, '}') : NULL;
		if (end)
			c = end;
		else if (*c != '\r')
			*to++ = *c;
	}
	while (to > text && (to[-1] == '\n' || to[-1] == ' '))
		to--;
	*to = '\0';
}

static bool parse(void) {
	int room = 0;
	for (char *line = all; line && *line;) {
		int h1, m1, s1, t1, h2, m2, s2, t2;
		char *next = strchr(line, '\n');
		if (sscanf(line, "%d:%d:%d%*[,.]%d --> %d:%d:%d%*[,.]%d", &h1, &m1, &s1, &t1, &h2, &m2, &s2, &t2) != 8 || !next) {
			line = next ? next + 1 : NULL;
			continue;
		}
		// Up to an empty line.
		char *text = next + 1, *end = text;
		while (*end && !(*end == '\n' || (*end == '\r' && end[1] == '\n'))) {
			char *over = strchr(end, '\n');
			end = over ? over + 1 : end + strlen(end);
		}
		line = *end ? end + 1 : NULL;
		*end = '\0';
		if (count == room) {
			sub_t *more = realloc(subs, (size_t)(room = room ? 2 * room : 512) * sizeof(*subs));
			if (!more)
				break;
			subs = more;
		}
		tidy(text);
		if (*text)
			subs[count++] = (sub_t){((h1 * 60 + m1) * 60 + s1) * 1000 + t1, ((h2 * 60 + m2) * 60 + s2) * 1000 + t2, text};
	}
	qsort(subs, (size_t)count, sizeof(*subs), by_time);
	return count > 0;
}

bool subs_open(const char *film) {
	char folder[900], found[900] = "";
	snprintf(folder, sizeof(folder), "%s", film);
	char *slash = strrchr(folder, '/');
	if (!slash)
		return false;
	*slash = '\0';
	const char *name = slash + 1, *dot = strrchr(name, '.');
	size_t stem = dot ? (size_t)(dot - name) : strlen(name), best = 0;
	DIR *dir = opendir(folder);
	for (struct dirent *one; dir && (one = readdir(dir));) {
		size_t length = strlen(one->d_name);
		if (length < stem + 4 || strncasecmp(one->d_name, name, stem) || one->d_name[stem] != '.' || strcasecmp(one->d_name + length - 4, ".srt"))
			continue;
		if (!best || length < best) { // the one with nothing between before the others
			best = length;
			snprintf(found, sizeof(found), "%s/%s", folder, one->d_name);
		}
	}
	if (dir)
		closedir(dir);
	size_t size = 0;
	free(all); // of the film before
	all = NULL;
	count = 0;
	if (!best || !(all = sonix_read(found, &size)) || size > 2 * 1024 * 1024)
		return false;
	if (!is_utf8(all)) {
		char *turned = from_1251(all);
		free(all);
		all = turned;
	}
	return all && parse();
}

const char *subs_say(int64_t at) {
	int32_t ms = (int32_t)(at / 1000);
	int low = 0, high = count; // the first that begins later
	while (low < high) {
		int middle = (low + high) / 2;
		if (subs[middle].from <= ms)
			low = middle + 1;
		else
			high = middle;
	}
	return low && ms < subs[low - 1].to ? subs[low - 1].text : "";
}
