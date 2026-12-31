#include "streamsave.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include "src/system/streaming/podcastdl.h"

#define ROOM_BYTES (150ull * 1024 * 1024)
#define ORDER_MAX_BYTES (4 * 1024 * 1024)
#define ORDER_HEAD "#EXTM3U\n#SONIX-LIST\n"

// "Road / trip" is "Road  trip" once the stroke is out: one space is enough.
static void one_space(char *name) {
	char *to = name;
	for (const char *p = name; *p; p++) {
		if (*p != ' ' || to == name || to[-1] != ' ') {
			*to++ = *p;
		}
	}
	*to = '\0';
}

void streamsave_list_name(const char *title, char *out, size_t size) {
	podcastdl_safe_name(title, "Playlist", out, size);
	one_space(out);
}

void streamsave_name(const char *artist, const char *title, const char *id, char *out, size_t size) {
	char name[260];
	if (artist && artist[0] && title && title[0]) {
		snprintf(name, sizeof(name), "%.90s - %.150s", artist, title);
	} else {
		snprintf(name, sizeof(name), "%.200s", title ? title : "");
	}
	podcastdl_safe_name(name, id, out, size);
	one_space(out);
}

void streamsave_folder(const char *music, const char *service, char *out, size_t size) {
	snprintf(out, size, "%s/%s", music, service);
	DIR *d = opendir(music);
	struct dirent *e;
	while (d && (e = readdir(d)) != NULL) {
		if (strcasecmp(e->d_name, service) == 0) {
			snprintf(out, size, "%s/%s", music, e->d_name);
			if (strcmp(e->d_name, service) == 0) {
				break;
			}
		}
	}
	if (d) {
		closedir(d);
	}
}

bool streamsave_room(const char *card_root) {
	struct statvfs vfs;
	return statvfs(card_root, &vfs) != 0 || (uint64_t)vfs.f_bavail * vfs.f_frsize >= ROOM_BYTES;
}

// ---------------------------------------------------------------------------
// covers
// ---------------------------------------------------------------------------

bool streamsave_is_png(const void *image, size_t len) { return len > 8 && memcmp(image, "\x89PNG", 4) == 0; }

static uint8_t *put32(uint8_t *p, uint32_t v) {
	*p++ = (uint8_t)(v >> 24);
	*p++ = (uint8_t)(v >> 16);
	*p++ = (uint8_t)(v >> 8);
	*p++ = (uint8_t)v;
	return p;
}

bool streamsave_flac_picture(const void *image, size_t len, uint8_t **out, size_t *out_len) {
	const char *mime = streamsave_is_png(image, len) ? "image/png" : "image/jpeg";
	size_t body = 4 + 4 + strlen(mime) + 4 + 16 + 4 + len; // no description, no dimensions
	if (!image || !len || body >= 1u << 24) {
		return false;
	}
	uint8_t *p = *out = malloc(4 + body);
	if (!p) {
		return false;
	}
	p = put32(p, 6u << 24 | (uint32_t)body);
	p = put32(p, 3); // the front cover
	p = put32(p, (uint32_t)strlen(mime));
	memcpy(p, mime, strlen(mime));
	p += strlen(mime);
	memset(p, 0, 4 + 16);
	p = put32(p + 4 + 16, (uint32_t)len);
	memcpy(p, image, len);
	*out_len = 4 + body;
	return true;
}

bool streamsave_id3_picture(const void *image, size_t len, uint8_t **out, size_t *out_len) {
	const char *mime = streamsave_is_png(image, len) ? "image/png" : "image/jpeg";
	size_t body = 1 + strlen(mime) + 1 + 1 + 1 + len; // encoding, type, kind, no description
	if (!image || !len || body >= 1u << 28) {
		return false;
	}
	uint8_t *p = *out = malloc(10 + body);
	if (!p) {
		return false;
	}
	memcpy(p, "APIC", 4);
	for (int i = 0; i < 4; i++) {
		p[4 + i] = (uint8_t)(body >> (7 * (3 - i)) & 0x7f);
	}
	p[8] = p[9] = 0;
	p += 10;
	*p++ = 0;
	memcpy(p, mime, strlen(mime) + 1);
	p += strlen(mime) + 1;
	*p++ = 3; // the front cover
	*p++ = 0;
	memcpy(p, image, len);
	*out_len = 10 + body;
	return true;
}

bool streamsave_has_picture(const uint8_t *blocks, size_t len) {
	for (size_t at = 0; at + 4 <= len;) {
		if ((blocks[at] & 0x7f) == 6) {
			return true;
		}
		at += 4 + ((size_t)blocks[at + 1] << 16 | (size_t)blocks[at + 2] << 8 | blocks[at + 3]);
	}
	return false;
}

// ---------------------------------------------------------------------------
// the order
// ---------------------------------------------------------------------------

void streamsave_order_file(const char *folder, char *out, size_t size) {
	const char *name = strrchr(folder, '/');
	snprintf(out, size, "%s/%s.m3u8", folder, name ? name + 1 : folder);
}

// While it is being written: hidden, beside where it goes.
static void order_part(const char *file, char *out, size_t size) {
	const char *slash = strrchr(file, '/');
	int dir = slash ? (int)(slash + 1 - file) : 0;
	snprintf(out, size, "%.*s.%s.part", dir, file, file + dir);
}

// The way from the folder of `file` to `path`.
static void order_way(const char *file, const char *path, char *out, size_t size) {
	size_t same = 0, used = 0;
	for (size_t i = 0; file[i] && file[i] == path[i]; i++) {
		if (file[i] == '/') {
			same = i + 1;
		}
	}
	for (const char *p = file + same; (p = strchr(p, '/')) != NULL && used + 3 < size; p++) {
		memcpy(out + used, "../", 3);
		used += 3;
	}
	snprintf(out + used, size - used, "%s", path + same);
}

bool streamsave_order_is(const char *folder, const char *name) {
	char file[1400];
	streamsave_order_file(folder, file, sizeof(file));
	return strcmp(strrchr(file, '/') + 1, name) == 0;
}

void streamsave_order_begin(const char *file) {
	char part[1400];
	order_part(file, part, sizeof(part));
	remove(part);
}

void streamsave_order_add(const char *file, const char *path, const char *artist, const char *title, int seconds) {
	char part[1400], way[1400];
	order_part(file, part, sizeof(part));
	order_way(file, path, way, sizeof(way));
	// Opened for each track: minutes may pass between two, and an open file would
	// keep the card from being taken out or handed to a computer.
	FILE *f = fopen(part, "ab");
	if (!f) {
		return;
	}
	if (ftell(f) <= 0) {
		fputs(ORDER_HEAD, f);
	}
	fprintf(f, "#EXTINF:%d,%s - %s\n%s\n", seconds > 0 ? seconds : -1, artist, title, way);
	fclose(f);
}

static char *read_file(const char *path) {
	struct stat st;
	FILE *f = fopen(path, "rb");
	char *data = NULL;
	if (f && fstat(fileno(f), &st) == 0 && st.st_size > 0 && st.st_size <= ORDER_MAX_BYTES && (data = malloc((size_t)st.st_size + 1))) {
		data[fread(data, 1, (size_t)st.st_size, f)] = '\0';
	}
	if (f) {
		fclose(f);
	}
	if (data && strncmp(data, ORDER_HEAD, strlen(ORDER_HEAD)) != 0) {
		free(data);
		data = NULL;
	}
	return data;
}

static int order_tracks(const char *path) {
	char *data = read_file(path);
	int count = 0;
	for (const char *p = data; p && (p = strstr(p, "\n#EXTINF:")) != NULL; p++) {
		count++;
	}
	free(data);
	return count;
}

void streamsave_order_end(const char *file, bool whole) {
	char part[1400];
	order_part(file, part, sizeof(part));
	int now = order_tracks(part);
	if (now == 0 || (!whole && order_tracks(file) > now) || rename(part, file) != 0) {
		remove(part);
	}
}

void streamsave_order_remove(const char *folder) {
	char file[1400];
	streamsave_order_file(folder, file, sizeof(file));
	remove(file);
}

typedef struct {
	const char *name;
	uint16_t at;
} place_t;

static int place_cmp(const void *a, const void *b) {
	const place_t *x = a, *y = b;
	int c = strcmp(x->name, y->name);
	return c ? c : (int)x->at - (int)y->at;
}

static int place_find(const void *key, const void *item) { return strcmp(key, ((const place_t *)item)->name); }

bool streamsave_order_read(const char *folder, const char *const *names, size_t count, uint16_t *out) {
	char file[1400];
	streamsave_order_file(folder, file, sizeof(file));
	char *data = read_file(file);
	if (!data) {
		return false;
	}
	size_t lines = 1;
	for (const char *p = data; *p; p++) {
		lines += *p == '\n';
	}
	place_t *places = malloc(lines * sizeof(*places));
	size_t n = 0;
	char *rest = NULL;
	for (char *line = places ? strtok_r(data, "\r\n", &rest) : NULL; line && n < UINT16_MAX; line = strtok_r(NULL, "\r\n", &rest)) {
		if (line[0] != '#') {
			places[n].name = line;
			places[n].at = (uint16_t)(n + 1);
			n++;
		}
	}
	if (places) {
		qsort(places, n, sizeof(*places), place_cmp);
		// A track the list holds twice stands where it comes first.
		size_t kept = 0;
		for (size_t i = 0; i < n; i++) {
			if (kept == 0 || strcmp(places[kept - 1].name, places[i].name) != 0) {
				places[kept++] = places[i];
			}
		}
		for (size_t i = 0; i < count; i++) {
			const place_t *p = names[i] ? bsearch(names[i], places, kept, sizeof(*places), place_find) : NULL;
			out[i] = p ? p->at : 0;
		}
	}
	bool ok = places != NULL;
	free(places);
	free(data);
	return ok;
}
