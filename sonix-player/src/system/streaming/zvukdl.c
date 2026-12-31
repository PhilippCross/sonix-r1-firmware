#ifdef SONIX_ZVUK

// fopencookie
#define _GNU_SOURCE

#include "zvukdl.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "src/gui/shell/gui.h"
#include "src/system/core/lang.h"
#include "src/system/core/utils.h"
#include "src/system/device/system.h"
#include "src/system/device/usb.h"
#include "src/system/library/audiobookdb.h"
#include "src/system/library/library.h"
#include "src/system/library/mp4flac.h"
#include "src/system/net/http.h"
#include "src/system/streaming/bookdownload.h"
#include "src/system/streaming/podcastdl.h"
#include "src/system/streaming/podcastimport.h"
#include "src/system/streaming/savelist.h"
#include "src/system/streaming/saveplan.h"
#include "src/system/streaming/streamcover.h"
#include "src/system/streaming/streamsave.h"
#include "src/system/streaming/zvukcache.h"

// See zvukdl.h.

#define QUEUE_MAX 300
#define KEEP_BLOCK_MAX (1024 * 1024)

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static char root[400];
static unsigned card_epoch;

// ===========================================================================
// the index
// ===========================================================================

// An entry is its line, as in the file, and the two ids as numbers for the
// lookups the rows do on every redraw.
typedef struct {
	uint64_t id, album;
	char *line; // id \t album \t number \t year \t duration \t title \t artist \t album \t album artist \t path
} saved_t;

static saved_t *saved;
static int saved_count, saved_room;
static bool saved_loaded;

enum { F_ID, F_ALBUM, F_NUMBER, F_YEAR, F_DURATION, F_TITLE, F_ARTIST, F_ALBUM_TITLE, F_ALBUM_ARTIST, F_PATH, F_COUNT };

// Field `f` of a line into `out`.
static void field(const char *line, int f, char *out, size_t size) {
	const char *p = line;
	for (int i = 0; i < f && p; i++) {
		p = strchr(p, '\t');
		p = p ? p + 1 : NULL;
	}
	if (!p) {
		out[0] = '\0';
		return;
	}
	snprintf(out, size, "%.*s", (int)strcspn(p, "\t\n"), p);
}

static void index_path(char *out, size_t size) { snprintf(out, size, "%s/" ZVUKDL_INDEX, root); }

// Call with the lock held.
static void index_add_line(char *line) {
	char id[ZVUK_ID_MAX], album[ZVUK_ID_MAX];
	field(line, F_ID, id, sizeof(id));
	field(line, F_ALBUM, album, sizeof(album));
	uint64_t v = strtoull(id, NULL, 10);
	if (!v) {
		free(line);
		return;
	}
	for (int i = 0; i < saved_count; i++) {
		if (saved[i].id == v) { // a newer line replaces an older one
			free(saved[i].line);
			saved[i].line = line;
			saved[i].album = strtoull(album, NULL, 10);
			return;
		}
	}
	if (saved_count == saved_room) {
		int room = saved_room ? saved_room * 2 : 32;
		saved_t *grown = realloc(saved, (size_t)room * sizeof(*grown));
		if (!grown) {
			free(line);
			return;
		}
		saved = grown;
		saved_room = room;
	}
	saved[saved_count++] = (saved_t){v, strtoull(album, NULL, 10), line};
}

static void index_prune(void);

static void index_load(void) {
	if (saved_loaded || !root[0]) {
		return;
	}
	saved_loaded = true;
	char path[500];
	index_path(path, sizeof(path));
	FILE *f = fopen(path, "r");
	if (!f) {
		return;
	}
	char buf[2048];
	while (fgets(buf, sizeof(buf), f)) {
		size_t len = strlen(buf);
		if (len == 0 || buf[len - 1] != '\n') {
			continue; // a torn last line
		}
		buf[len - 1] = '\0';
		char *line = strdup(buf);
		if (line) {
			index_add_line(line);
		}
	}
	fclose(f);
	index_prune();
}

// Rewrites the whole file (after a delete). Lock held.
static void index_save(void) {
	char path[500], tmp[520];
	index_path(path, sizeof(path));
	snprintf(tmp, sizeof(tmp), "%s.tmp", path);
	FILE *f = fopen(tmp, "w");
	if (!f) {
		return;
	}
	for (int i = 0; i < saved_count; i++) {
		fprintf(f, "%s\n", saved[i].line);
	}
	if (fclose(f) != 0 || rename(tmp, path) != 0) {
		remove(tmp);
	}
}

static void index_forget(void) {
	for (int i = 0; i < saved_count; i++) {
		free(saved[i].line);
	}
	free(saved);
	saved = NULL;
	saved_count = saved_room = 0;
	saved_loaded = false;
}

static void clean(const char *in, char *out, size_t size) {
	size_t n = 0;
	for (const char *p = in ? in : ""; *p && n + 1 < size; p++) {
		out[n++] = (*p == '\t' || *p == '\n' || *p == '\r') ? ' ' : *p;
	}
	out[n] = '\0';
}

static void index_add(const zvuk_track_t *t, const char *album_title, const char *album_artist, int year,
					  const char *abs_path) {
	char title[ZVUK_TITLE_MAX], artist[ZVUK_NAME_MAX], album[ZVUK_TITLE_MAX], aa[ZVUK_NAME_MAX];
	clean(t->title, title, sizeof(title));
	clean(t->artist, artist, sizeof(artist));
	clean(album_title, album, sizeof(album));
	clean(album_artist, aa, sizeof(aa));
	size_t rl = strlen(root);
	const char *rel = strncmp(abs_path, root, rl) == 0 && abs_path[rl] == '/' ? abs_path + rl + 1 : abs_path;
	char line[2000];
	snprintf(line, sizeof(line), "%s\t%s\t%d\t%d\t%d\t%s\t%s\t%s\t%s\t%s", t->id, t->album_id, t->track_number, year,
			 t->duration, title, artist, album, aa, rel);
	pthread_mutex_lock(&lock);
	index_load();
	char path[500];
	index_path(path, sizeof(path));
	FILE *f = fopen(path, "a");
	if (f) {
		fprintf(f, "%s\n", line);
		fclose(f);
	}
	char *copy = strdup(line);
	if (copy) {
		index_add_line(copy);
	}
	pthread_mutex_unlock(&lock);
}

static int find(uint64_t id) {
	for (int i = 0; i < saved_count; i++) {
		if (saved[i].id == id) {
			return i;
		}
	}
	return -1;
}

static void abs_of(const saved_t *s, char *out, size_t size) {
	char rel[600];
	field(s->line, F_PATH, rel, sizeof(rel));
	snprintf(out, size, "%s/%s", root, rel);
}

int zvukdl_saved_count(void) {
	pthread_mutex_lock(&lock);
	index_load();
	int n = saved_count;
	pthread_mutex_unlock(&lock);
	return n;
}

bool zvukdl_saved(const char *track_id) {
	uint64_t v = track_id ? strtoull(track_id, NULL, 10) : 0;
	pthread_mutex_lock(&lock);
	index_load();
	bool yes = v && find(v) >= 0;
	pthread_mutex_unlock(&lock);
	return yes;
}

int zvukdl_album_saved_count(const char *album_id) {
	uint64_t v = album_id ? strtoull(album_id, NULL, 10) : 0;
	int n = 0;
	pthread_mutex_lock(&lock);
	index_load();
	for (int i = 0; v && i < saved_count; i++) {
		n += saved[i].album == v;
	}
	pthread_mutex_unlock(&lock);
	return n;
}

static void drop(int i) {
	free(saved[i].line);
	memmove(saved + i, saved + i + 1, (size_t)(saved_count - i - 1) * sizeof(*saved));
	saved_count--;
}

// Drops the entries whose file is gone -- deleted on a computer, or the
// folder moved -- once, as the index is read: the rows' "on the card" and the
// album's "Saved on the card" would claim them until each was played. One
// access() per saved track, once per card. Lock held.
static void index_prune(void) {
	int before = saved_count;
	for (int i = saved_count - 1; i >= 0; i--) {
		char path[1000];
		abs_of(&saved[i], path, sizeof(path));
		if (access(path, R_OK) != 0) {
			drop(i);
		}
	}
	if (saved_count != before) {
		printf("zvukdl: %d saved track(s) no longer on the card, forgotten\n", before - saved_count);
		index_save();
	}
}

bool zvukdl_local(const char *track_id, char *out, size_t size) {
	uint64_t v = track_id ? strtoull(track_id, NULL, 10) : 0;
	pthread_mutex_lock(&lock);
	index_load();
	int i = v ? find(v) : -1;
	char path[1000] = "";
	if (i >= 0) {
		abs_of(&saved[i], path, sizeof(path));
		if (access(path, R_OK) != 0) {
			// Deleted on a computer: the track streams again.
			printf("zvukdl: %s is gone, its entry dropped\n", path);
			drop(i);
			index_save();
			i = -1;
		}
	}
	pthread_mutex_unlock(&lock);
	if (i >= 0 && out) {
		snprintf(out, size, "%s", path);
	}
	return i >= 0;
}

bool zvukdl_track_for_path(const char *path, char *id, size_t id_size, char *album_id, size_t album_size) {
	if (id_size) {
		id[0] = '\0';
	}
	if (album_id && album_size) {
		album_id[0] = '\0';
	}
	size_t rl = strlen(root);
	if (!path || !rl || strncmp(path, root, rl) != 0 || path[rl] != '/') {
		return false;
	}
	bool found = false;
	pthread_mutex_lock(&lock);
	index_load();
	for (int i = 0; i < saved_count && !found; i++) {
		char rel[600];
		field(saved[i].line, F_PATH, rel, sizeof(rel));
		if (strcmp(rel, path + rl + 1) == 0) {
			found = true;
			snprintf(id, id_size, "%llu", (unsigned long long)saved[i].id);
			if (album_id && album_size && saved[i].album) {
				snprintf(album_id, album_size, "%llu", (unsigned long long)saved[i].album);
			}
		}
	}
	pthread_mutex_unlock(&lock);
	return found;
}

static void track_of(const saved_t *s, zvuk_track_t *t) {
	memset(t, 0, sizeof(*t));
	char num[16];
	snprintf(t->id, sizeof(t->id), "%llu", (unsigned long long)s->id);
	if (s->album) {
		snprintf(t->album_id, sizeof(t->album_id), "%llu", (unsigned long long)s->album);
	}
	field(s->line, F_NUMBER, num, sizeof(num));
	t->track_number = atoi(num);
	field(s->line, F_YEAR, num, sizeof(num));
	t->year = atoi(num);
	field(s->line, F_DURATION, num, sizeof(num));
	t->duration = atoi(num);
	field(s->line, F_TITLE, t->title, sizeof(t->title));
	field(s->line, F_ARTIST, t->artist, sizeof(t->artist));
	field(s->line, F_ALBUM_TITLE, t->album, sizeof(t->album));
	t->available = true;
}

int zvukdl_albums(zvuk_album_t *out, int max) {
	int n = 0;
	pthread_mutex_lock(&lock);
	index_load();
	for (int i = 0; i < saved_count; i++) {
		if (!saved[i].album) {
			continue;
		}
		char id[ZVUK_ID_MAX];
		snprintf(id, sizeof(id), "%llu", (unsigned long long)saved[i].album);
		int k = 0;
		while (k < n && strcmp(out[k].id, id) != 0) {
			k++;
		}
		if (k == n) {
			if (n == max) {
				continue;
			}
			memset(&out[n], 0, sizeof(out[n]));
			snprintf(out[n].id, sizeof(out[n].id), "%s", id);
			field(saved[i].line, F_ALBUM_TITLE, out[n].title, sizeof(out[n].title));
			field(saved[i].line, F_ALBUM_ARTIST, out[n].artist, sizeof(out[n].artist));
			char year[8];
			field(saved[i].line, F_YEAR, year, sizeof(year));
			out[n].year = atoi(year);
			n++;
		}
		out[k].track_count++;
	}
	pthread_mutex_unlock(&lock);
	// By artist, then title: a handful of rows, a simple sort.
	for (int i = 1; i < n; i++) {
		for (int j = i; j > 0; j--) {
			int c = strcasecmp(out[j - 1].artist, out[j].artist);
			if (c < 0 || (c == 0 && strcasecmp(out[j - 1].title, out[j].title) <= 0)) {
				break;
			}
			zvuk_album_t tmp = out[j];
			out[j] = out[j - 1];
			out[j - 1] = tmp;
		}
	}
	return n;
}

int zvukdl_tracks(const char *album_id, zvuk_track_t *out, int max) {
	uint64_t v = album_id && album_id[0] ? strtoull(album_id, NULL, 10) : 0;
	int n = 0;
	pthread_mutex_lock(&lock);
	index_load();
	for (int i = 0; i < saved_count && n < max; i++) {
		if (saved[i].album != v) {
			continue;
		}
		char path[1000];
		abs_of(&saved[i], path, sizeof(path));
		if (access(path, R_OK) != 0) {
			continue;
		}
		track_of(&saved[i], &out[n++]);
	}
	pthread_mutex_unlock(&lock);
	for (int i = 1; i < n; i++) {
		for (int j = i; j > 0 && out[j - 1].track_number > out[j].track_number; j--) {
			zvuk_track_t tmp = out[j];
			out[j] = out[j - 1];
			out[j - 1] = tmp;
		}
	}
	return n;
}

// Removes the album's folder when nothing but its cover is left in it, and
// the artist's when that leaves it empty (rmdir refuses anything else).
static void prune_dirs(const char *file) {
	char dir[1000];
	snprintf(dir, sizeof(dir), "%s", file);
	char *slash = strrchr(dir, '/');
	if (!slash) {
		return;
	}
	*slash = '\0';
	const char *name = strrchr(dir, '/');
	if (!name || strcasecmp(name + 1, ZVUKDL_FOLDER) == 0) {
		return; // a track by itself: the service's own folder stays
	}
	DIR *d = opendir(dir);
	int others = 0;
	struct dirent *e;
	while (d && (e = readdir(d)) != NULL) {
		others += strcmp(e->d_name, ".") != 0 && strcmp(e->d_name, "..") != 0 && strcmp(e->d_name, "cover.jpg") != 0 && !streamsave_order_is(dir, e->d_name);
	}
	if (d) {
		closedir(d);
	}
	if (others > 0) {
		return;
	}
	char cover[1100];
	snprintf(cover, sizeof(cover), "%s/cover.jpg", dir);
	remove(cover);
	streamsave_order_remove(dir);
	if (rmdir(dir) == 0 && (slash = strrchr(dir, '/')) != NULL) {
		*slash = '\0';
		rmdir(dir);
	}
}

static bool delete_at(int i) {
	char path[1000];
	abs_of(&saved[i], path, sizeof(path));
	bool ok = remove(path) == 0 || errno == ENOENT;
	if (ok) {
		drop(i);
	}
	return ok;
}

bool zvukdl_delete(const char *track_id) {
	uint64_t v = track_id ? strtoull(track_id, NULL, 10) : 0;
	pthread_mutex_lock(&lock);
	index_load();
	int i = v ? find(v) : -1;
	char path[1000] = "";
	bool ok = i < 0;
	if (i >= 0) {
		abs_of(&saved[i], path, sizeof(path));
		ok = delete_at(i);
		index_save();
	}
	pthread_mutex_unlock(&lock);
	if (ok && path[0]) {
		prune_dirs(path);
	}
	return ok;
}

int zvukdl_delete_album(const char *album_id) {
	uint64_t v = album_id ? strtoull(album_id, NULL, 10) : 0;
	int n = 0;
	char last[1000] = "";
	pthread_mutex_lock(&lock);
	index_load();
	for (int i = saved_count - 1; v && i >= 0; i--) {
		if (saved[i].album == v) {
			abs_of(&saved[i], last, sizeof(last));
			if (delete_at(i)) {
				n++;
			}
		}
	}
	index_save();
	pthread_mutex_unlock(&lock);
	if (n > 0 && last[0]) {
		prune_dirs(last);
	}
	return n;
}

// --- claims ------------------------------------------------------------------

static pthread_mutex_t claim_lock = PTHREAD_MUTEX_INITIALIZER;
static char *claims; // the paths, NUL-separated, a second NUL at the end
static size_t claims_len;

void zvukdl_claim(const char *const *paths, int count) {
	size_t len = 1;
	for (int i = 0; i < count; i++) {
		len += strlen(paths[i]) + 1;
	}
	char *block = count > 0 ? malloc(len) : NULL;
	if (block) {
		size_t at = 0;
		for (int i = 0; i < count; i++) {
			size_t n = strlen(paths[i]) + 1;
			memcpy(block + at, paths[i], n);
			at += n;
		}
		block[at] = '\0';
	}
	pthread_mutex_lock(&claim_lock);
	free(claims);
	claims = block;
	claims_len = block ? len : 0;
	pthread_mutex_unlock(&claim_lock);
}

bool zvukdl_claimed(const char *path) {
	if (!path || !claims) {
		return false;
	}
	bool yes = false;
	pthread_mutex_lock(&claim_lock);
	for (const char *p = claims; p && *p && !yes; p += strlen(p) + 1) {
		yes = strcmp(p, path) == 0;
	}
	pthread_mutex_unlock(&claim_lock);
	return yes;
}

// ===========================================================================
// tags on the way to the card (a FILE in front of the real one)
//
// The FLAC and MP3 halves of yandexdl.c's sink: the source's own metadata
// blocks are kept (STREAMINFO first), its tags and padding dropped, and ours
// written with some padding once the last block has gone by; an MP3's ID3v2
// tag is replaced by ours. The audio passes untouched, nothing seeks.
// ===========================================================================

typedef struct {
	char title[ZVUK_TITLE_MAX];
	char artist[ZVUK_NAME_MAX];
	char album[ZVUK_TITLE_MAX];
	char album_artist[ZVUK_NAME_MAX];
	int track, tracks, year;
	const char *picture; // the cover, for a file with no cover.jpg beside it; NULL for none
	size_t picture_len;
} tags_t;

enum { S_MAGIC, S_BLOCK_HEAD, S_BLOCK_BODY, S_ID3_HEAD, S_ID3_SKIP, S_PASS };

typedef struct {
	FILE *out;
	bool flac;
	int state;
	const tags_t *tags;
	uint8_t head[10];
	size_t head_len;
	uint8_t *keep;
	size_t keep_len, keep_cap;
	bool keep_this, last, failed;
	uint32_t left;
} sink_t;

typedef struct {
	uint8_t *data;
	size_t len, cap;
	bool failed;
} buf_t;

static void buf_add(buf_t *b, const void *data, size_t len) {
	if (b->failed || len == 0) {
		return;
	}
	if (b->len + len > b->cap) {
		size_t cap = b->cap ? b->cap * 2 : 1024;
		while (cap < b->len + len) {
			cap *= 2;
		}
		uint8_t *grown = realloc(b->data, cap);
		if (!grown) {
			b->failed = true;
			return;
		}
		b->data = grown;
		b->cap = cap;
	}
	memcpy(b->data + b->len, data, len);
	b->len += len;
}

static void le32(buf_t *b, uint32_t v) {
	uint8_t x[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)};
	buf_add(b, x, 4);
}

static void vorbis_field(buf_t *b, uint32_t *count, const char *name, const char *value) {
	if (!value || !value[0]) {
		return;
	}
	le32(b, (uint32_t)(strlen(name) + 1 + strlen(value)));
	buf_add(b, name, strlen(name));
	buf_add(b, "=", 1);
	buf_add(b, value, strlen(value));
	(*count)++;
}

static void vorbis_number(buf_t *b, uint32_t *count, const char *name, int value) {
	if (value > 0) {
		char text[16];
		snprintf(text, sizeof(text), "%d", value);
		vorbis_field(b, count, name, text);
	}
}

static bool keep_add(sink_t *k, const void *data, size_t len) {
	buf_t b = {k->keep, k->keep_len, k->keep_cap, false};
	buf_add(&b, data, len);
	k->keep = b.data;
	k->keep_len = b.len;
	k->keep_cap = b.cap;
	return !b.failed;
}

static bool flac_header_out(sink_t *k) {
	static const char VENDOR[] = "Sonix Player";
	buf_t c = {0};
	le32(&c, sizeof(VENDOR) - 1);
	buf_add(&c, VENDOR, sizeof(VENDOR) - 1);
	size_t count_at = c.len;
	le32(&c, 0);
	uint32_t fields = 0;
	const tags_t *t = k->tags;
	vorbis_field(&c, &fields, "TITLE", t->title);
	vorbis_field(&c, &fields, "ARTIST", t->artist);
	vorbis_field(&c, &fields, "ALBUM", t->album);
	vorbis_field(&c, &fields, "ALBUMARTIST", t->album_artist);
	vorbis_number(&c, &fields, "TRACKNUMBER", t->track);
	vorbis_number(&c, &fields, "TRACKTOTAL", t->tracks);
	vorbis_number(&c, &fields, "DATE", t->year);
	if (c.failed) {
		free(c.data);
		return false;
	}
	for (int i = 0; i < 4; i++) {
		c.data[count_at + (size_t)i] = (uint8_t)(fields >> (8 * i));
	}
	uint8_t *picture = NULL;
	size_t picture_len = 0;
	if (t->picture && !streamsave_has_picture(k->keep, k->keep_len)) {
		streamsave_flac_picture(t->picture, t->picture_len, &picture, &picture_len);
	}
	static const size_t PADDING = 1024;
	uint8_t comment_head[4] = {4, (uint8_t)(c.len >> 16), (uint8_t)(c.len >> 8), (uint8_t)c.len};
	uint8_t padding_head[4] = {0x80 | 1, (uint8_t)(PADDING >> 16), (uint8_t)(PADDING >> 8), (uint8_t)PADDING};
	uint8_t zeros[256] = {0};
	bool ok = fwrite("fLaC", 1, 4, k->out) == 4 && fwrite(k->keep, 1, k->keep_len, k->out) == k->keep_len &&
			  fwrite(comment_head, 1, 4, k->out) == 4 && fwrite(c.data, 1, c.len, k->out) == c.len &&
			  fwrite(picture ? picture : zeros, 1, picture_len, k->out) == picture_len &&
			  fwrite(padding_head, 1, 4, k->out) == 4;
	for (size_t done = 0; ok && done < PADDING; done += sizeof(zeros)) {
		ok = fwrite(zeros, 1, sizeof(zeros), k->out) == sizeof(zeros);
	}
	free(c.data);
	free(picture);
	free(k->keep);
	k->keep = NULL;
	k->keep_len = k->keep_cap = 0;
	return ok;
}

static void id3_frame(buf_t *b, const char *id, const char *text) {
	if (!text || !text[0]) {
		return;
	}
	uint32_t size = (uint32_t)strlen(text) + 1;
	uint8_t head[10] = {(uint8_t)id[0],
						(uint8_t)id[1],
						(uint8_t)id[2],
						(uint8_t)id[3],
						(uint8_t)((size >> 21) & 0x7f),
						(uint8_t)((size >> 14) & 0x7f),
						(uint8_t)((size >> 7) & 0x7f),
						(uint8_t)(size & 0x7f),
						0,
						0};
	buf_add(b, head, sizeof(head));
	buf_add(b, "\x03", 1); // UTF-8
	buf_add(b, text, strlen(text));
}

static bool id3_out(sink_t *k) {
	buf_t f = {0};
	const tags_t *t = k->tags;
	char num[32];
	id3_frame(&f, "TIT2", t->title);
	id3_frame(&f, "TPE1", t->artist);
	id3_frame(&f, "TALB", t->album);
	id3_frame(&f, "TPE2", t->album_artist);
	if (t->track > 0) {
		snprintf(num, sizeof(num), t->tracks > 0 ? "%d/%d" : "%d", t->track, t->tracks);
		id3_frame(&f, "TRCK", num);
	}
	if (t->year > 0) {
		snprintf(num, sizeof(num), "%d", t->year);
		id3_frame(&f, "TDRC", num);
	}
	uint8_t *picture = NULL;
	size_t picture_len = 0;
	if (t->picture && streamsave_id3_picture(t->picture, t->picture_len, &picture, &picture_len)) {
		buf_add(&f, picture, picture_len);
		free(picture);
	}
	if (f.failed) {
		free(f.data);
		return false;
	}
	uint32_t size = (uint32_t)f.len;
	uint8_t head[10] = {'I', 'D', '3', 4, 0, 0, (uint8_t)((size >> 21) & 0x7f), (uint8_t)((size >> 14) & 0x7f),
						(uint8_t)((size >> 7) & 0x7f), (uint8_t)(size & 0x7f)};
	bool ok = fwrite(head, 1, sizeof(head), k->out) == sizeof(head) && fwrite(f.data, 1, f.len, k->out) == f.len;
	free(f.data);
	return ok;
}

static ssize_t sink_write(void *cookie, const char *data, size_t size) {
	sink_t *k = cookie;
	const uint8_t *p = (const uint8_t *)data;
	size_t n = size;
	while (n > 0 && !k->failed) {
		if (k->state == S_PASS) {
			k->failed = fwrite(p, 1, n, k->out) != n;
			break;
		}
		if (k->state == S_MAGIC || k->state == S_BLOCK_HEAD || k->state == S_ID3_HEAD) {
			size_t want = k->state == S_ID3_HEAD ? 10 : 4;
			size_t take = want - k->head_len < n ? want - k->head_len : n;
			memcpy(k->head + k->head_len, p, take);
			k->head_len += take;
			p += take;
			n -= take;
			if (k->head_len < want) {
				break;
			}
			k->head_len = 0;
			if (k->state == S_MAGIC) {
				if (memcmp(k->head, "fLaC", 4) != 0) { // not a FLAC after all: as it came
					k->failed = fwrite(k->head, 1, 4, k->out) != 4;
					k->state = S_PASS;
				} else {
					k->state = S_BLOCK_HEAD;
				}
				continue;
			}
			if (k->state == S_BLOCK_HEAD) {
				uint8_t type = k->head[0] & 0x7f;
				k->last = (k->head[0] & 0x80) != 0;
				k->left = (uint32_t)k->head[1] << 16 | (uint32_t)k->head[2] << 8 | k->head[3];
				k->keep_this = type != 1 && type != 4 && type != 127 && (type == 0 || k->left <= KEEP_BLOCK_MAX);
				if (k->keep_this) {
					uint8_t h[4] = {type, k->head[1], k->head[2], k->head[3]};
					k->failed = !keep_add(k, h, 4);
				}
				k->state = S_BLOCK_BODY;
			} else if (memcmp(k->head, "ID3", 3) == 0) {
				k->left = ((uint32_t)(k->head[6] & 0x7f) << 21 | (uint32_t)(k->head[7] & 0x7f) << 14 |
						   (uint32_t)(k->head[8] & 0x7f) << 7 | (k->head[9] & 0x7f)) +
						  ((k->head[5] & 0x10) ? 10 : 0);
				k->failed = !id3_out(k);
				k->state = k->left ? S_ID3_SKIP : S_PASS;
				continue;
			} else {
				k->failed = !id3_out(k) || fwrite(k->head, 1, 10, k->out) != 10;
				k->state = S_PASS;
				continue;
			}
		}
		// S_BLOCK_BODY, S_ID3_SKIP
		size_t take = k->left < n ? k->left : n;
		if (k->state == S_BLOCK_BODY && k->keep_this) {
			k->failed = !keep_add(k, p, take);
		}
		p += take;
		n -= take;
		k->left -= (uint32_t)take;
		if (k->left > 0) {
			break;
		}
		if (k->state == S_ID3_SKIP) {
			k->state = S_PASS;
		} else if (k->last) {
			k->failed = !flac_header_out(k);
			k->state = S_PASS;
		} else {
			k->state = S_BLOCK_HEAD;
		}
	}
	return k->failed ? -1 : (ssize_t)size;
}

static int sink_close(void *cookie) {
	sink_t *k = cookie;
	bool ok = !k->failed && k->state == S_PASS;
	free(k->keep);
	free(k);
	return ok ? 0 : -1;
}

static FILE *sink_open(FILE *out, bool flac, const tags_t *tags) {
	sink_t *k = calloc(1, sizeof(*k));
	if (!k) {
		return NULL;
	}
	k->out = out;
	k->flac = flac;
	k->state = flac ? S_MAGIC : S_ID3_HEAD;
	k->tags = tags;
	cookie_io_functions_t io = {.write = sink_write, .close = sink_close};
	FILE *f = fopencookie(k, "w", io);
	if (!f) {
		free(k);
		return NULL;
	}
	setvbuf(f, NULL, _IOFBF, 64 * 1024);
	return f;
}

// ===========================================================================
// the queue
// ===========================================================================

typedef struct {
	bool album; // only the id and title: expanded on the worker
	bool book;
	char book_folder[AUDIOBOOKDB_FOLDER_MAX];
	zvuk_track_t track;
	saveplan_t plan;  // where it goes, as it was set when it was asked for
	bool loose;		  // a track by itself, not one of an album
	zvuklist_t *list; // a whole list, the entry's own copy; `track.title` its name
	int at;			  // how far into it
	int bad;		  // tracks in a row that did not come
} entry_t;

// A list is given up after this many tracks in a row that would not come: the
// network has gone, or the card.
#define LIST_BAD_MAX 5

static pthread_cond_t ready = PTHREAD_COND_INITIALIZER;
static entry_t *queue;
static int queue_len;
static bool worker_started, running;
static bool music_saved_pending;
static unsigned generation;
static zvukdl_status_t status;
static void (*listener)(zvukdl_event_t, int, const char *);
static char list_name[ZVUK_TITLE_MAX]; // the list being worked on, "" when none
static int list_rest;				   // its tracks after the one in hand
static int part_at, part_count;		   // the part in hand of a book of several, else 0, 0

// How many tracks are still to come, under the lock. An album not yet asked for its
// tracks counts as one.
static int waiting(void) {
	int count = list_rest;
	for (int i = 0; i < queue_len; i++) {
		count += queue[i].list ? zvuklist_count(queue[i].list) - queue[i].at : 1;
	}
	return count;
}

void zvukdl_set_listener(void (*cb)(zvukdl_event_t event, int count, const char *text)) { listener = cb; }

static void tell(zvukdl_event_t event, int count, const char *text) {
	if (listener) {
		listener(event, count, text ? text : "");
	}
}

static bool card_usable(void) {
	return root[0] && storage_card_attached() && !usb_storage_active() && storage_sd_writable();
}

// How far the entry in hand has got, by how far its file has; under the lock.
static void set_percent(int of_file) {
	status.percent = of_file > 100 ? 100 : of_file;
	if (part_count > 1) {
		status.percent = (part_at * 100 + (of_file > 0 ? status.percent : 0)) / part_count;
	}
}

static bool make_dirs(const char *card_root, const char *path) {
	char buf[1024];
	snprintf(buf, sizeof(buf), "%s", path);
	for (char *p = buf + strlen(card_root) + 1; *p; p++) {
		if (*p == '/') {
			*p = '\0';
			if (mkdir(buf, 0755) != 0 && errno != EEXIST) {
				return false;
			}
			*p = '/';
		}
	}
	return mkdir(buf, 0755) == 0 || errno == EEXIST;
}

static void progress_cb(long written, long total, void *user) {
	unsigned asked = (unsigned)(uintptr_t)user;
	pthread_mutex_lock(&lock);
	set_percent(total > 0 ? (int)((long long)written * 100 / total) : -1);
	bool stale = asked != generation;
	pthread_mutex_unlock(&lock);
	if (stale || !storage_card_attached() || usb_storage_active()) {
		zvukcache_fetch_cancel();
	}
}

static bool copy_file(const char *src, FILE *out, unsigned asked) {
	FILE *in = fopen(src, "rb");
	if (!in) {
		return false;
	}
	struct stat st;
	long total = fstat(fileno(in), &st) == 0 ? (long)st.st_size : 0;
	char *buf = malloc(64 * 1024);
	bool ok = buf != NULL;
	long done = 0;
	size_t n;
	while (ok && (n = fread(buf, 1, 64 * 1024, in)) > 0) {
		ok = fwrite(buf, 1, n, out) == n;
		done += (long)n;
		progress_cb(done, total, (void *)(uintptr_t)asked);
		pthread_mutex_lock(&lock);
		ok = ok && asked == generation;
		pthread_mutex_unlock(&lock);
	}
	ok = ok && !ferror(in);
	free(buf);
	fclose(in);
	return ok;
}

static bool exists(const char *path) {
	struct stat st;
	return stat(path, &st) == 0 && st.st_size > 0;
}

static void fetch_cover(const char *folder, const char *url) {
	char path[1100], part[1100];
	snprintf(path, sizeof(path), "%.1024s/cover.jpg", folder);
	if (!url || !url[0] || exists(path)) {
		return;
	}
	char *body = NULL;
	size_t len = 0;
	if (http_get_ex(url, zvuk_stream_headers(), false, &body, &len, 4 * 1024 * 1024, 20, NULL) && len > 0) {
		snprintf(part, sizeof(part), "%.1024s/.cover.jpg.part", folder);
		FILE *f = fopen(part, "wb");
		bool ok = f && fwrite(body, 1, len, f) == len;
		if (f && fclose(f) != 0) {
			ok = false;
		}
		if (!ok || rename(part, path) != 0) {
			remove(part);
		}
	}
	free(body);
}

// The cover last put into a file: the tracks of an artist come one after another.
#define PICTURE_LIMIT (1024 * 1024)
static char picture_url[ZVUK_URL_MAX];
static char *picture;
static size_t picture_len;

static void picture_forget(void) {
	free(picture);
	picture = NULL;
	picture_len = 0;
	picture_url[0] = '\0';
}

static void picture_fetch(const char *url) {
	if (!url[0] || strcmp(url, picture_url) == 0) {
		return;
	}
	picture_forget();
	if (http_get_ex(url, zvuk_stream_headers(), false, &picture, &picture_len, PICTURE_LIMIT, 20, NULL) && picture_len > 0 && picture_len < PICTURE_LIMIT) {
		snprintf(picture_url, sizeof(picture_url), "%s", url);
	} else {
		picture_forget();
	}
}

// The album last asked about: its tracks come one after another.
static zvuk_album_t meta;
static bool meta_ok;

static bool save_allowed(unsigned asked, char *why, size_t why_size) {
	pthread_mutex_lock(&lock);
	bool current = asked == generation;
	pthread_mutex_unlock(&lock);
	if (!current || !card_usable()) {
		snprintf(why, why_size, "%s", tr(current ? "download_no_card" : "download_cancelled"));
		return false;
	}
	return true;
}

static const char *const EXTS[] = {"flac", "mp3"};
#define EXT_COUNT (sizeof(EXTS) / sizeof(EXTS[0]))

// A track of a list, or by itself: `folder`/<Artist - Title>, the name without its
// extension into `base`. `path` is the file when it is there already.
//
// Two tracks may well be called the same (a single and the album's version): the
// second has its id in the name.
static bool loose_name(const zvuk_track_t *t, const char *folder, char *base, size_t base_size, char *path, size_t path_size) {
	streamsave_name(t->artist, t->title, t->id, base, base_size);
	for (int again = 0;; again++) {
		char other[ZVUK_ID_MAX] = "";
		path[0] = '\0';
		for (size_t i = 0; i < EXT_COUNT && !path[0]; i++) {
			snprintf(path, path_size, "%.1024s/%.220s.%s", folder, base, EXTS[i]);
			if (!exists(path)) {
				path[0] = '\0';
			}
		}
		if (again || !path[0] || !zvukdl_track_for_path(path, other, sizeof(other), NULL, 0) || strcmp(other, t->id) == 0) {
			return path[0] != '\0';
		}
		size_t len = strlen(base);
		snprintf(base + len, base_size - len, " (%.40s)", t->id);
	}
}

// `service`: the service's folder. `loose`: NULL for a track that goes with its album
// (its own folders), else the folder it goes into by itself (streamsave.h, saveplan.h).
// `saved_out`, when not NULL: the file.
static bool save_track_pinned(const zvuk_track_t *t, const char *service, const char *loose, unsigned asked, const char *card_root, char *saved_out, size_t saved_size, char *why, size_t why_size) {
	why[0] = '\0';
	if (!save_allowed(asked, why, why_size)) {
		return false;
	}
	char base[220] = "", local[1300] = "";
	if (loose && loose_name(t, loose, base, sizeof(base), local, sizeof(local))) {
		printf("zvukdl: %s is already there\n", local);
		if (!zvukdl_saved(t->id)) { // the index was lost, or what it named was deleted
			index_add(t, t->album, t->artist, t->year, local);
		}
		if (saved_out) {
			snprintf(saved_out, saved_size, "%s", local);
		}
		return true;
	}
	// Saved before, by itself, with its album or with a list: copied, not fetched.
	zvukdl_local(t->id, local, sizeof(local));
	if (t->album_id[0] && (!meta_ok || strcmp(meta.id, t->album_id) != 0)) {
		zvuk_track_t *tmp = calloc(1, sizeof(*tmp));
		meta_ok = tmp && zvuk_album_tracks(t->album_id, tmp, 1, &meta) >= 0;
		free(tmp);
	}
	if (!save_allowed(asked, why, why_size)) {
		return false;
	}
	bool have_meta = meta_ok && strcmp(meta.id, t->album_id) == 0;
	tags_t tags;
	memset(&tags, 0, sizeof(tags));
	snprintf(tags.title, sizeof(tags.title), "%s", t->title);
	snprintf(tags.artist, sizeof(tags.artist), "%s", t->artist);
	snprintf(tags.album, sizeof(tags.album), "%s", have_meta ? meta.title : t->album);
	snprintf(tags.album_artist, sizeof(tags.album_artist), "%s",
			 have_meta && meta.artist[0] ? meta.artist : t->artist);
	tags.track = t->track_number;
	tags.tracks = have_meta ? meta.track_count : 0;
	tags.year = have_meta && meta.year ? meta.year : t->year;

	char artist_dir[160], album_dir[200], album_name[220], title[200];
	podcastdl_safe_name(tags.album_artist, "Unknown Artist", artist_dir, sizeof(artist_dir));
	if (tags.year > 0) {
		snprintf(album_name, sizeof(album_name), "%.180s (%d)", tags.album, tags.year);
	} else {
		snprintf(album_name, sizeof(album_name), "%.180s", tags.album);
	}
	podcastdl_safe_name(album_name, "Unknown Album", album_dir, sizeof(album_dir));
	podcastdl_safe_name(t->title, t->id, title, sizeof(title));
	if (!loose && t->track_number > 0) {
		snprintf(base, sizeof(base), "%02d - %.180s", t->track_number, title);
	} else if (!loose) {
		snprintf(base, sizeof(base), "%s", title);
	}
	char folder[1024];
	if (loose) {
		snprintf(folder, sizeof(folder), "%s", loose);
	} else {
		char artist_folder[800];
		streamsave_folder(service, artist_dir, artist_folder, sizeof(artist_folder));
		streamsave_folder(artist_folder, album_dir, folder, sizeof(folder));
	}
	for (size_t i = 0; !loose && i < EXT_COUNT; i++) {
		char existing[1300];
		snprintf(existing, sizeof(existing), "%.1024s/%.220s.%s", folder, base, EXTS[i]);
		if (exists(existing)) {
			if (!save_allowed(asked, why, why_size)) {
				return false;
			}
			printf("zvukdl: %s is already there\n", existing);
			index_add(t, tags.album, tags.album_artist, tags.year, existing);
			if (saved_out) {
				snprintf(saved_out, saved_size, "%s", existing);
			}
			return true;
		}
	}
	if (!save_allowed(asked, why, why_size)) {
		return false;
	}
	if (!make_dirs(card_root, folder)) {
		snprintf(why, why_size, "%s", tr("download_failed"));
		return false;
	}
	if (loose) {
		picture_fetch(have_meta && meta.cover[0] ? meta.cover : t->cover);
		tags.picture = picture;
		tags.picture_len = picture_len;
	}
	// The copy saved elsewhere; the cached one when it is what would be fetched:
	// FLAC, or anything when FLAC is not asked for.
	char cached[1300] = "";
	snprintf(cached, sizeof(cached), "%s", local);
	bool copy = local[0] != '\0';
	bool from_cache = copy || (zvukcache_find(t->id, cached, sizeof(cached)) &&
							   (strstr(cached, ".flac") || zvuk_get_quality() != ZVUK_QUALITY_FLAC));
	zvuk_stream_t stream;
	memset(&stream, 0, sizeof(stream));
	if (!from_cache && !zvuk_stream(t->id, &stream)) {
		snprintf(why, why_size, "%s", zvuk_last_error());
		return false;
	}
	bool flac = from_cache ? strstr(cached, ".flac") != NULL : stream.got == ZVUK_QUALITY_FLAC;
	const char *ext = flac ? "flac" : "mp3";
	char path[1300], part[1300];
	snprintf(path, sizeof(path), "%.1024s/%.220s.%s", folder, base, ext);
	snprintf(part, sizeof(part), "%.1024s/.%.220s.%s.part", folder, base, ext);
	if (!save_allowed(asked, why, why_size)) {
		return false;
	}
	FILE *out = fopen(part, "wb");
	if (!out) {
		snprintf(why, why_size, "%s", tr("download_failed"));
		return false;
	}
	FILE *sink = sink_open(out, flac, &tags);
	FILE *to = sink ? sink : out;
	uint64_t samples = 0;
	bool ok;
	if (from_cache) {
		printf("zvukdl: %s from the cache\n", t->id);
		ok = copy_file(cached, to, asked);
	} else {
		ok = zvukcache_fetch(t->id, &stream, to, progress_cb, (void *)(uintptr_t)asked, &samples, why, why_size);
	}
	if (sink && fclose(sink) != 0) {
		ok = false;
	}
	if (fclose(out) != 0) {
		ok = false;
	}
	ok = ok && save_allowed(asked, why, why_size);
	if (!ok || rename(part, path) != 0) {
		remove(part);
		if (!why[0]) {
			snprintf(why, why_size, "%s", tr("download_failed"));
		}
		return false;
	}
	if (samples) {
		mp4flac_patch_total_samples(path, samples);
	}
	if (!loose) {
		fetch_cover(folder, have_meta && meta.cover[0] ? meta.cover : t->cover);
	}
	if (!save_allowed(asked, why, why_size)) {
		return false;
	}
	// The index knows one file of a track: the first, or the one in its album.
	if (!copy || !loose) {
		index_add(t, tags.album, tags.album_artist, tags.year, path);
	}
	if (saved_out) {
		snprintf(saved_out, saved_size, "%s", path);
	}
	printf("zvukdl: saved %s\n", path);
	return true;
}

static bool save_track(const zvuk_track_t *t, const saveplan_t *plan, bool loose, unsigned asked, char *why, size_t why_size) {
	char card_root[sizeof(root)];
	int pin = storage_pin_card(card_root, sizeof(card_root));
	if (pin < 0) {
		snprintf(why, why_size, "%s", tr("download_no_card"));
		return false;
	}
	char service[700], folder[1024];
	saveplan_service(plan, card_root, ZVUKDL_FOLDER, service, sizeof(service));
	loose = loose && saveplan_track_folder(plan, service, t->artist, t->artist_first, folder, sizeof(folder));
	bool ok = save_track_pinned(t, service, loose ? folder : NULL, asked, card_root, NULL, 0, why, why_size);
	close(pin);
	return ok;
}

// The next track of a list, into the list's folder or where a track by itself goes. True
// when the list is done with, for whatever reason; `why` says it when it was cut short.
static bool save_list_track(entry_t *e, unsigned asked, char *id, size_t id_size, char *why, size_t why_size) {
	why[0] = id[0] = '\0';
	zvuk_track_t *t = malloc(sizeof(*t));
	int total = zvuklist_count(e->list);
	char card_root[sizeof(root)];
	int pin = t ? storage_pin_card(card_root, sizeof(card_root)) : -1;
	if (pin < 0) {
		free(t);
		snprintf(why, why_size, "%s", tr("download_no_card"));
		return true;
	}
	char service[700], folder[1024], order[1300], path[1300] = "";
	saveplan_service(&e->plan, card_root, ZVUKDL_FOLDER, service, sizeof(service));
	if (e->plan.list_folder) {
		char name[200];
		streamsave_list_name(e->track.title, name, sizeof(name));
		streamsave_folder(service, name, folder, sizeof(folder));
		streamsave_order_file(folder, order, sizeof(order));
	} else {
		savelist_file(card_root, ZVUKDL_FOLDER, e->track.title, order, sizeof(order));
	}
	if (e->at == 0) {
		streamsave_order_begin(order);
	}
	bool room = streamsave_room(card_root);
	bool have = room && (zvuklist_track(e->list, e->at, t) || (zvuklist_fetch_page(e->list, e->at / ZVUKLIST_PAGE) > 0 && zvuklist_track(e->list, e->at, t)));
	// Not to be had, or not music: passed over, not a failure of the network.
	bool wanted = have && t->available && t->content == ZVUK_CONTENT_TRACK;
	if (wanted) {
		pthread_mutex_lock(&lock);
		if (asked == generation) {
			snprintf(status.title, sizeof(status.title), "%.95s", t->title);
		}
		pthread_mutex_unlock(&lock);
	}
	bool loose = e->plan.list_folder || (wanted && saveplan_track_folder(&e->plan, service, t->artist, t->artist_first, folder, sizeof(folder)));
	bool ok = wanted && save_track_pinned(t, service, loose ? folder : NULL, asked, card_root, path, sizeof(path), why, why_size);
	if (ok) {
		streamsave_order_add(order, path, t->artist, t->title, t->duration);
		snprintf(id, id_size, "%s", t->id);
	} else if (wanted || !have) {
		fprintf(stderr, "zvukdl: %s of the list not saved: %s\n", have ? t->id : "a track", have ? why : zvuk_last_error());
	}

	pthread_mutex_lock(&lock);
	bool current = asked == generation;
	if (current) {
		status.done += ok;
		status.failed += !ok;
		music_saved_pending = music_saved_pending || ok;
	}
	pthread_mutex_unlock(&lock);
	e->at++;
	e->bad = ok || (have && !wanted) ? 0 : e->bad + 1;
	bool whole = e->at >= total;
	bool done = whole || !current || !room || e->bad >= LIST_BAD_MAX;
	if (done && e->plan.list_folder) {
		streamsave_order_end(order, whole);
	} else if (done) {
		savelist_publish(order, whole);
	}
	if (!room) {
		snprintf(why, why_size, "%s", tr("card_full"));
	} else if (whole || !current || e->bad < LIST_BAD_MAX) {
		why[0] = '\0'; // one track of many: the count at the end says it
	} else if (!why[0]) {
		snprintf(why, why_size, "%s", have ? tr("download_failed") : zvuk_last_error());
	}
	close(pin);
	free(t);
	return done;
}

static bool spoken_same_card(const char *expected_root, unsigned epoch) {
	pthread_mutex_lock(&lock);
	bool same = epoch == card_epoch && strcmp(root, expected_root) == 0;
	pthread_mutex_unlock(&lock);
	return same;
}

static int spoken_pin(const char *expected_root, unsigned epoch) {
	char current[400];
	int pin = storage_pin_card(current, sizeof(current));
	if (pin < 0)
		return -1;
	pthread_mutex_lock(&lock);
	bool same = epoch == card_epoch && strcmp(current, expected_root) == 0;
	pthread_mutex_unlock(&lock);
	if (!same) {
		close(pin);
		return -1;
	}
	return pin;
}

static bool tag_line(FILE *f, const char *key, const char *value) {
	if (fprintf(f, "%s=", key) < 0)
		return false;
	for (const unsigned char *p = (const unsigned char *)value; *p; p++)
		if (fputc(*p < 0x20 ? ' ' : *p, f) == EOF)
			return false;
	return fputc('\n', f) != EOF;
}

static bool book_tags(const char *path, const zvuk_track_t *t) {
	char tags[600], tmp[620];
	if (snprintf(tags, sizeof(tags), "%s.tags", path) >= (int)sizeof(tags) || snprintf(tmp, sizeof(tmp), "%s.part", tags) >= (int)sizeof(tmp))
		return false;
	FILE *f = fopen(tmp, "wb");
	if (!f)
		return false;
	bool ok = tag_line(f, "title", t->title) && tag_line(f, "artist", t->artist) && tag_line(f, "album", t->album) && tag_line(f, "album_artist", t->artist) && fprintf(f, "track=%d\n", t->track_number) >= 0;
	if (fflush(f) != 0 || fsync(fileno(f)) != 0)
		ok = false;
	if (fclose(f) != 0)
		ok = false;
	if (ok)
		ok = rename(tmp, tags) == 0;
	if (!ok)
		remove(tmp);
	return ok;
}

// Caller holds a pin. Metadata/stream-info calls happen before this function;
// only the cancellable audio transfer holds the card busy until checked close.
static bool save_spoken_file(const zvuk_track_t *t, const zvuk_stream_t *stream, unsigned asked, const char *card, unsigned epoch, const char *path, int total, char *why, size_t why_size) {
	if (!save_allowed(asked, why, why_size) || stream->got == ZVUK_QUALITY_FLAC)
		return false;
	char part[540];
	if (snprintf(part, sizeof(part), "%s.part", path) >= (int)sizeof(part))
		return false;
	tags_t tags = {0};
	snprintf(tags.title, sizeof(tags.title), "%s", t->title);
	snprintf(tags.artist, sizeof(tags.artist), "%s", t->artist);
	snprintf(tags.album_artist, sizeof(tags.album_artist), "%s", t->artist);
	snprintf(tags.album, sizeof(tags.album), "%s", t->album);
	tags.track = t->track_number;
	tags.tracks = total;
	FILE *out = fopen(part, "wb");
	if (!out)
		return false;
	FILE *sink = sink_open(out, false, &tags);
	uint64_t samples = 0;
	bool ok = zvukcache_fetch(t->id, stream, sink ? sink : out, progress_cb, (void *)(uintptr_t)asked, &samples, why, why_size);
	if (sink && fclose(sink) != 0)
		ok = false;
	if (fflush(out) != 0 || fsync(fileno(out)) != 0)
		ok = false;
	if (fclose(out) != 0)
		ok = false;
	ok = ok && save_allowed(asked, why, why_size);
	if (ok)
		ok = rename(part, path) == 0;
	if (!ok && spoken_same_card(card, epoch))
		remove(part);
	return ok;
}

typedef struct {
	char folder[512];
	unsigned generation;
} spoken_scan_t;
static void spoken_scan_async(void *user) {
	spoken_scan_t *scan = user;
	char folder[AUDIOBOOKDB_FOLDER_MAX], current[512], why[128];
	audiobookdb_folder(folder, sizeof(folder));
	const char *card = storage_sd_root();
	if (card && snprintf(current, sizeof(current), "%s/%s", card, folder) < (int)sizeof(current) && strcmp(current, scan->folder) == 0 && save_allowed(scan->generation, why, sizeof(why)))
		audiobookdb_request_scan(current);
	free(scan);
}

typedef struct {
	char root[400];
	unsigned epoch, asked;
	dev_t dev;
	ino_t ino;
} spoken_book_scope_t;
static int spoken_book_scope_open(void *user) {
	spoken_book_scope_t *scope = user;
	int pin = spoken_pin(scope->root, scope->epoch);
	if (pin < 0)
		return -1;
	struct stat st;
	if (fstat(pin, &st) != 0 || !S_ISDIR(st.st_mode) || st.st_dev != scope->dev || st.st_ino != scope->ino) {
		close(pin);
		errno = ESTALE;
		return -1;
	}
	return pin;
}

static bool spoken_book_scope_cancelled(void *user) {
	spoken_book_scope_t *scope = user;
	pthread_mutex_lock(&lock);
	bool stop = scope->asked != generation;
        pthread_mutex_unlock(&lock);
        return stop;
}

static bool save_book(const entry_t *entry, unsigned asked, char *saved_path,
                      size_t path_size, char *why, size_t why_size) {
  char card[400], directory[512];
  why[0] = '\0';
  pthread_mutex_lock(&lock);
  unsigned epoch = card_epoch;
  pthread_mutex_unlock(&lock);
  int pin = storage_pin_card(card, sizeof(card));
  if (pin < 0) {
    snprintf(why, why_size, "%s", tr("download_no_card"));
    return false;
  }
  spoken_book_scope_t scope = {.epoch = epoch, .asked = asked};
  snprintf(scope.root, sizeof(scope.root), "%s", card);
  struct stat admitted_root;
  if (fstat(pin, &admitted_root) != 0) {
    close(pin);
    return false;
  }
  scope.dev = admitted_root.st_dev;
  scope.ino = admitted_root.st_ino;
  bookdownload_io_t io = {.open_root = spoken_book_scope_open,
                          .cancelled = spoken_book_scope_cancelled,
                          .user = &scope};
  bool ok = false;
  bookdownload_t *transaction = NULL;
  zvuk_spoken_part_t *parts = NULL;
  char *cover = NULL;
  size_t cover_size = 0;
  if (!save_allowed(asked, why, why_size))
    goto done;
  if (!bookdownload_path(card, entry->book_folder, "zvuk",
                         entry->track.album_id, directory, sizeof(directory)))
    goto done;
  if (bookdownload_ready_admitted(card, directory, &io, saved_path,
                                  path_size)) {
    ok = true;
    goto done;
  }
  struct stat st;
  if (fstatat(pin, directory + strlen(card) + 1, &st, AT_SYMLINK_NOFOLLOW) ==
      0) {
    snprintf(why, why_size, "%s", tr("book_download_conflict"));
    goto done;
  }
  close(pin);
  pin = -1;
  parts = calloc(BOOKDOWNLOAD_MAX_PARTS, sizeof(*parts));
  transaction = calloc(1, sizeof(*transaction));
  if (!parts || !transaction) {
    snprintf(why, why_size, "%s", tr("out_of_memory"));
    goto done;
  }
  zvuk_spoken_t book;
  int count = zvuk_book_parts(entry->track.album_id, parts,
                              BOOKDOWNLOAD_MAX_PARTS, &book);
  if (count < 0) {
    snprintf(why, why_size, "%s", zvuk_last_error());
    goto done;
  }
  if (count == 1)
    snprintf(parts[0].track.title, sizeof(parts[0].track.title), "%s",
             book.title);
  if (!save_allowed(asked, why, why_size) ||
      (pin = spoken_pin(card, epoch)) < 0)
    goto done;
  if (!bookdownload_begin_admitted(transaction, card, directory, &io))
    goto done;
  close(pin);
  pin = -1;
  for (int i = 0; i < count; i++) {
    zvuk_stream_t stream;
    pthread_mutex_lock(&lock);
    part_at = i;
    part_count = count;
    pthread_mutex_unlock(&lock);
    if (!save_allowed(asked, why, why_size))
      goto done;
    if (!zvuk_spoken_stream(parts[i].track.id, &stream)) {
      snprintf(why, why_size, "%s", zvuk_last_error());
      goto done;
    }
    if (!save_allowed(asked, why, why_size) ||
        (pin = spoken_pin(card, epoch)) < 0)
      goto done;
    int stage_fd = bookdownload_open_stage(transaction);
    if (stage_fd < 0)
      goto done;
    char filename[80], path[512];
    if (snprintf(filename, sizeof(filename), "%04d-%s.mp3", i + 1,
                 parts[i].track.id) >= (int)sizeof(filename) ||
        snprintf(path, sizeof(path), "/proc/self/fd/%d/%s", stage_fd,
                 filename) >= (int)sizeof(path)) {
      close(stage_fd);
      goto done;
    }
    bool saved = save_spoken_file(&parts[i].track, &stream, asked, card, epoch,
                                  path, count, why, why_size) &&
                 book_tags(path, &parts[i].track);
    close(stage_fd);
    if (!saved || !bookdownload_record(transaction, filename))
      goto done;
    close(pin);
    pin = -1;
  }
  if (!save_allowed(asked, why, why_size))
    goto done;
  if (book.cover[0])
    http_get_ex(book.cover, zvuk_stream_headers(), false, &cover, &cover_size,
                STREAMCOVER_MAX_BYTES, 15, NULL);
  if (!save_allowed(asked, why, why_size) ||
      (pin = spoken_pin(card, epoch)) < 0)
    goto done;
  int cover_dir = bookdownload_open_stage(transaction);
  if (cover_dir < 0)
    goto done;
  char artwork[96];
  if (cover && snprintf(artwork, sizeof(artwork), "/proc/self/fd/%d/cover.jpg",
                        cover_dir) < (int)sizeof(artwork))
    streamcover_store(artwork, cover, cover_size);
  close(cover_dir);
  if (!bookdownload_publish(transaction, count))
    goto done;
  ok = bookdownload_ready_admitted(card, directory, &io, saved_path, path_size);
done:
  if (transaction && transaction->owned && spoken_same_card(card, epoch)) {
    if (pin < 0)
      pin = spoken_pin(card, epoch);
    if (pin >= 0)
      bookdownload_abort(transaction);
  }
  free(parts);
  free(transaction);
  free(cover);
  if (pin >= 0)
    close(pin);
  if (ok) {
    spoken_scan_t *scan = calloc(1, sizeof(*scan));
    if (scan) {
      snprintf(scan->folder, sizeof(scan->folder), "%s", directory);
      *strrchr(scan->folder, '/') = '\0';
      scan->generation = asked;
      if (!gui_post(spoken_scan_async, scan))
        free(scan);
    }
  } else if (!why[0])
    snprintf(why, why_size, "%s", tr("download_failed"));
  return ok;
}

static bool save_episode(const zvuk_track_t *episode, unsigned asked, char *saved_path, size_t path_size, char *why, size_t why_size) {
	why[0] = '\0';
	char card[400], folder[512], base[512], stage[512] = "", stage_tags[540] = "", tags[540];
	pthread_mutex_lock(&lock);
	unsigned epoch = card_epoch;
	pthread_mutex_unlock(&lock);
	int pin = storage_pin_card(card, sizeof(card));
	if (pin < 0)
		return false;
	bool ok = false;
	bool published_tags = false;
	if (!save_allowed(asked, why, why_size) || !podcastimport_paths(card, "zvuk", episode->album_id, episode->album, episode->id, episode->title, folder, sizeof(folder), base, sizeof(base)) || snprintf(saved_path, path_size, "%s/%s.mp3", folder, base) >= (int)path_size)
		goto done;
	snprintf(tags, sizeof(tags), "%s.tags", saved_path);
	char key[96], expected_key[96];
	snprintf(expected_key, sizeof(expected_key), "s:zvuk:%s", episode->id);
	if (exists(saved_path) && podcastimport_key(saved_path, key, sizeof(key)) && strcmp(key, expected_key) == 0) {
		ok = true;
		goto done;
	}
	if (exists(saved_path)) {
		// A completed older import missing only display tags needs no audio
		// download. The namespace helper preserves the existing file.
		ok = podcastimport_write_tags(saved_path, "zvuk", episode->album_id, episode->album, episode->id, episode->title, episode->artist, episode->cover, episode->published_at);
		goto done;
	}
	if (snprintf(stage, sizeof(stage), "%s/.%s.mp3.part", folder, base) >= (int)sizeof(stage) || snprintf(stage_tags, sizeof(stage_tags), "%s.tags", stage) >= (int)sizeof(stage_tags))
		goto done;
	close(pin);
	pin = -1;
	zvuk_stream_t stream;
	if (!zvuk_spoken_stream(episode->id, &stream)) {
		snprintf(why, why_size, "%s", zvuk_last_error());
		goto done;
	}
	if (!save_allowed(asked, why, why_size) || (pin = spoken_pin(card, epoch)) < 0)
		goto done;
	if (!make_dirs(card, folder) || !save_spoken_file(episode, &stream, asked, card, epoch, stage, 0, why, why_size))
		goto done;
	// Helper writes the service's own namespace, never Podcast Index IDs.
	ok = podcastimport_write_tags(stage, "zvuk", episode->album_id, episode->album, episode->id, episode->title, episode->artist, episode->cover, episode->published_at);
	if (ok)
		ok = save_allowed(asked, why, why_size) && rename(stage_tags, tags) == 0;
	published_tags = ok;
	if (ok)
		ok = rename(stage, saved_path) == 0;
done:
	if (!ok && spoken_same_card(card, epoch)) {
		if (pin < 0)
			pin = spoken_pin(card, epoch);
		if (pin >= 0) {
			if (stage[0])
				remove(stage);
			if (stage_tags[0])
				remove(stage_tags);
			if (published_tags)
				remove(tags);
		}
	}
	if (pin >= 0)
		close(pin);
	if (!ok && !why[0])
		snprintf(why, why_size, "%s", tr("download_failed"));
	return ok;
}

static void library_look(void *user) {
	(void)user;
	if (storage_sd_root() && storage_sd_root()[0]) {
		library_card_returned(storage_sd_root());
	}
}

static void *worker_main(void *arg) {
	(void)arg;
	thread_be_low_priority("zvuk save");
	http_set_thread_stream_headers(zvuk_stream_headers());
	char list_where[ZVUK_TITLE_MAX] = ""; // the list, when a list is all that was saved
	bool others = false;
	unsigned batch = 0;
	for (;;) {
		pthread_mutex_lock(&lock);
		while (queue_len == 0) {
			pthread_cond_wait(&ready, &lock);
		}
		entry_t e = queue[0];
		memmove(queue, queue + 1, (size_t)(--queue_len) * sizeof(*queue));
		running = true;
		unsigned asked = generation;
		snprintf(status.title, sizeof(status.title), "%.95s", e.track.title);
		snprintf(list_name, sizeof(list_name), "%s", e.list ? e.track.title : "");
		status.percent = -1;
		part_at = part_count = 0;
		list_rest = e.list ? zvuklist_count(e.list) - e.at - 1 : 0;
		status.queued = waiting();
		pthread_mutex_unlock(&lock);

		if (batch != asked) { // what was before was dropped
			list_where[0] = '\0';
			others = false;
			batch = asked;
		}
		if (e.list) {
			char why[256], id[ZVUK_ID_MAX];
			bool done = save_list_track(&e, asked, id, sizeof(id), why, sizeof(why));
			others = others || (list_where[0] && strcmp(list_where, e.track.title) != 0);
			snprintf(list_where, sizeof(list_where), "%s", e.track.title);
			if (id[0]) {
				tell(ZVUKDL_SAVED, 1, id);
			}
			// The rest of the list goes back to the front, unless everything was
			// dropped meanwhile.
			pthread_mutex_lock(&lock);
			bool rest = !done && asked == generation;
			if (rest) {
				memmove(queue + 1, queue, (size_t)queue_len * sizeof(*queue));
				queue[0] = e;
				queue_len++;
			}
			list_rest = 0;
			running = false;
			pthread_mutex_unlock(&lock);
			if (!rest) {
				zvuklist_free(e.list);
			}
			if (why[0]) {
				char line[480];
				snprintf(line, sizeof(line), "%.150s: %s", e.track.title, why);
				tell(ZVUKDL_FAILED, 0, line);
			}
		} else if (e.book || e.track.content == ZVUK_CONTENT_EPISODE) {
			char why[256], saved_path[512];
			bool ok = e.book ? save_book(&e, asked, saved_path, sizeof(saved_path), why, sizeof(why)) : save_episode(&e.track, asked, saved_path, sizeof(saved_path), why, sizeof(why));
			pthread_mutex_lock(&lock);
			bool current = asked == generation;
			if (current) {
				status.done += ok;
				status.failed += !ok;
			}
			status.queued = waiting();
			running = false;
			pthread_mutex_unlock(&lock);
			if (current)
				tell(ok ? (e.book ? ZVUKDL_BOOK_SAVED : ZVUKDL_EPISODE_SAVED) : ZVUKDL_FAILED, ok ? 1 : 0, ok ? saved_path : why);
		} else if (e.album) {
			zvuk_track_t *tracks = calloc(300, sizeof(*tracks));
			int n = tracks ? zvuk_album_tracks(e.track.album_id, tracks, 300, NULL) : -1;
			// What the album's folder has already is seen there, track by track:
			// one saved by itself is still to be put beside the others.
			pthread_mutex_lock(&lock);
			bool current = asked == generation;
			for (int i = 0; current && i < n && queue_len < QUEUE_MAX; i++) {
				// Ahead of what was queued after the album: its tracks in order.
				memmove(queue + 1 + i, queue + i, (size_t)(queue_len - i) * sizeof(*queue));
				queue[i] = (entry_t){.album = false, .track = tracks[i], .plan = e.plan};
				queue_len++;
			}
			status.queued = waiting();
			running = false;
			pthread_mutex_unlock(&lock);
			if (n < 0) {
				char line[400];
				snprintf(line, sizeof(line), "%s: %s", e.track.title, zvuk_last_error());
				tell(ZVUKDL_FAILED, 0, line);
			}
			free(tracks);
		} else {
			char why[256];
			bool ok = save_track(&e.track, &e.plan, e.loose, asked, why, sizeof(why));
			pthread_mutex_lock(&lock);
			bool current = asked == generation;
			if (current) {
				status.done += ok;
				status.failed += !ok;
				music_saved_pending = music_saved_pending || ok;
			}
			others = true;
			status.queued = waiting();
			running = false;
			pthread_mutex_unlock(&lock);
			if (current && ok) {
				tell(ZVUKDL_SAVED, 1, e.track.id);
			} else if (current) {
				char line[480];
				snprintf(line, sizeof(line), "%s: %s", e.track.title, why);
				tell(ZVUKDL_FAILED, 0, line);
			}
		}
		pthread_mutex_lock(&lock);
		bool finished = asked == generation && queue_len == 0 && !running;
		int done_count = status.done;
		bool scan_music = finished && music_saved_pending;
		if (finished) {
			status.active = false;
			status.title[0] = '\0';
			list_name[0] = '\0';
			music_saved_pending = false;
		}
		pthread_mutex_unlock(&lock);
		if (finished) {
			picture_forget();
			char where[400];
			saveplan_shown(&e.plan, ZVUKDL_FOLDER, others || !list_where[0] ? NULL : list_where, where, sizeof(where));
			list_where[0] = '\0';
			others = false;
			tell(ZVUKDL_FINISHED, done_count, e.book ? e.book_folder : e.track.content == ZVUK_CONTENT_EPISODE ? PODCASTDL_FOLDER : where);
			if (scan_music) {
				library_look(NULL);
			}
		}
	}
	return NULL;
}

static bool enqueue(const entry_t *e) {
	saveplan_t plan;
	saveplan_get(&plan);
	pthread_mutex_lock(&lock);
	if (!root[0] || queue_len >= QUEUE_MAX) {
		pthread_mutex_unlock(&lock);
		return false;
	}
	if (!queue) {
		queue = malloc((QUEUE_MAX + 1) * sizeof(*queue)); // one more: a list's rest goes back in
		if (!queue) {
			pthread_mutex_unlock(&lock);
			return false;
		}
	}
	if (!status.active) {
		memset(&status, 0, sizeof(status));
		status.active = true;
		music_saved_pending = false;
	}
	queue[queue_len] = *e;
	queue[queue_len].plan = plan;
	if (e->book)
		audiobookdb_folder(queue[queue_len].book_folder, sizeof(queue[queue_len].book_folder));
	queue_len++;
	status.queued = waiting();
	if (!worker_started) {
		pthread_t th;
		pthread_attr_t attr;
		pthread_attr_init(&attr);
		pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
		pthread_attr_setstacksize(&attr, 256 * 1024);
		worker_started = pthread_create(&th, &attr, worker_main, NULL) == 0;
		pthread_attr_destroy(&attr);
	}
	pthread_cond_signal(&ready);
	pthread_mutex_unlock(&lock);
	tell(ZVUKDL_QUEUED, 1, e->track.title);
	return true;
}

bool zvukdl_track(const zvuk_track_t *track) {
	if (!track || !track->id[0]) {
		return false;
	}
	if (track->content == ZVUK_CONTENT_EPISODE)
		return zvukdl_episode(track);
	if (track->content == ZVUK_CONTENT_CHAPTER)
		return zvukdl_book(track->album_id, track->album);
	entry_t e = {.loose = true, .track = *track};
	return enqueue(&e);
}

bool zvukdl_list(zvuklist_t *list, const char *title) {
	if (!list || zvuklist_count(list) == 0 || !title || !title[0] || zvukdl_list_active(title)) {
		return false;
	}
	entry_t e;
	memset(&e, 0, sizeof(e));
	snprintf(e.track.title, sizeof(e.track.title), "%s", title);
	e.list = zvuklist_clone(list);
	if (!e.list || !enqueue(&e)) {
		zvuklist_free(e.list);
		return false;
	}
	return true;
}

void zvukdl_list_folder(const char *title, char *out, size_t size) {
	saveplan_t plan;
	saveplan_get(&plan);
	saveplan_shown(&plan, ZVUKDL_FOLDER, title, out, size);
}

bool zvukdl_list_active(const char *title) {
	pthread_mutex_lock(&lock);
	bool active = title && title[0] && strcmp(list_name, title) == 0;
	for (int i = 0; i < queue_len && !active; i++) {
		active = title && queue[i].list && strcmp(queue[i].track.title, title) == 0;
	}
	pthread_mutex_unlock(&lock);
	return active;
}

bool zvukdl_album(const char *album_id, const char *title) {
	if (!album_id || !album_id[0]) {
		return false;
	}
	entry_t e;
	memset(&e, 0, sizeof(e));
	e.album = true;
	snprintf(e.track.album_id, sizeof(e.track.album_id), "%s", album_id);
	snprintf(e.track.title, sizeof(e.track.title), "%s", title ? title : "");
	return enqueue(&e);
}

bool zvukdl_book(const char *book_id, const char *title) {
	if (!book_id || !book_id[0] || strlen(book_id) >= ZVUK_ID_MAX || strspn(book_id, "0123456789") != strlen(book_id))
		return false;
	entry_t e = {.book = true};
	snprintf(e.track.album_id, sizeof(e.track.album_id), "%s", book_id);
	snprintf(e.track.title, sizeof(e.track.title), "%s", title ? title : "");
	return enqueue(&e);
}

bool zvukdl_local_book(const char *book_id, char *out, size_t size) {
	char card[400], folder[AUDIOBOOKDB_FOLDER_MAX], path[512];
	int pin = storage_pin_card(card, sizeof(card));
	if (pin < 0)
		return false;
	audiobookdb_folder(folder, sizeof(folder));
	bool ok = bookdownload_path(card, folder, "zvuk", book_id, path, sizeof(path)) && bookdownload_ready(path, out, size);
	close(pin);
	return ok;
}

bool zvukdl_episode(const zvuk_track_t *episode) {
	if (!episode || episode->content != ZVUK_CONTENT_EPISODE || !episode->id[0] || !episode->album_id[0])
		return false;
	entry_t e = {.track = *episode};
	return enqueue(&e);
}

bool zvukdl_local_episode(const zvuk_track_t *episode, char *out, size_t size) {
	if (!episode || episode->content != ZVUK_CONTENT_EPISODE || !out || !size)
		return false;
	out[0] = '\0';
	char card[400], folder[512], base[512], path[512], key[96], wanted[96];
	int pin = storage_pin_card(card, sizeof(card));
	if (pin < 0)
		return false;
	snprintf(wanted, sizeof(wanted), "s:zvuk:%s", episode->id);
	bool ok = podcastimport_paths(card, "zvuk", episode->album_id, episode->album, episode->id, episode->title, folder, sizeof(folder), base, sizeof(base)) && snprintf(path, sizeof(path), "%s/%s.mp3", folder, base) < (int)sizeof(path) && exists(path) && podcastimport_key(path, key, sizeof(key)) && strcmp(key, wanted) == 0 && strlen(path) < size;
	if (ok)
		snprintf(out, size, "%s", path);
	close(pin);
	return ok;
}

void zvukdl_status(zvukdl_status_t *out) {
	pthread_mutex_lock(&lock);
	*out = status;
	pthread_mutex_unlock(&lock);
}

bool zvukdl_busy(void) {
	pthread_mutex_lock(&lock);
	bool busy = queue_len > 0 || running;
	pthread_mutex_unlock(&lock);
	return busy;
}

void zvukdl_cancel_all(void) {
	pthread_mutex_lock(&lock);
	bool any = queue_len > 0 || running;
	for (int i = 0; i < queue_len; i++) {
		zvuklist_free(queue[i].list);
	}
	queue_len = 0;
	list_name[0] = '\0';
	list_rest = 0;
	status.queued = status.done = status.failed = 0;
	generation++;
	status.active = false;
	status.stopped = true;
	status.title[0] = '\0';
	music_saved_pending = false;
	pthread_mutex_unlock(&lock);
	zvukcache_fetch_cancel();
	if (any) {
		tell(ZVUKDL_STOPPED, 0, tr("zvuk_save_stopped"));
	}
}

void zvukdl_set_root(const char *sd_root) {
	pthread_mutex_lock(&lock);
	bool changed = strcmp(root, sd_root ? sd_root : "") != 0;
	if (changed) {
		card_epoch++;
		snprintf(root, sizeof(root), "%s", sd_root ? sd_root : "");
		index_forget();
	}
	pthread_mutex_unlock(&lock);
	if (changed) {
		zvukdl_cancel_all();
	}
}

#endif /* SONIX_ZVUK */
