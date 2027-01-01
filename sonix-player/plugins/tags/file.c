#define _GNU_SOURCE
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../sdk/sonix.h"
#include "file.h"

static bool ends(const char *name, const char *const *with) {
	const char *dot = strrchr(name, '.');
	for (; dot && *with; with++)
		if (!strcasecmp(dot + 1, *with))
			return true;
	return false;
}

bool tags_known(const char *name) {
	static const char *const ALL[] = {"mp3", "flac", "m4a", "m4b", "mp4", "alac", "ogg", "oga", "opus", "ape", "wv", "wav", "aif", "aiff", "aifc", "dsf", "aac", NULL};
	return ends(name, ALL);
}

// By what is in the file; the name decides where that says nothing.
static const tag_format_t *format_of(int fd, int64_t size, const char *path) {
	static const char *const PLAIN[] = {"mp3", "aac", NULL};
	int64_t at = id3_length(fd, 0, size);
	uint8_t *head = size - at >= 12 ? file_part(fd, at, 12) : NULL;
	const tag_format_t *format = ends(path, PLAIN) ? &FORMAT_MP3 : NULL;
	if (head) {
		if (!memcmp(head, "fLaC", 4))
			format = &FORMAT_FLAC;
		else if (!memcmp(head, "MAC ", 4) || !memcmp(head, "wvpk", 4))
			format = &FORMAT_APE;
		else if (!at && !memcmp(head, "OggS", 4))
			format = &FORMAT_OGG;
		else if (!at && !memcmp(head + 4, "ftyp", 4))
			format = &FORMAT_MP4;
		else if (!at && !memcmp(head, "RIFF", 4) && !memcmp(head + 8, "WAVE", 4))
			format = &FORMAT_WAV;
		else if (!at && !memcmp(head, "FORM", 4) && !memcmp(head + 8, "AIF", 3))
			format = &FORMAT_AIFF;
		else if (!at && !memcmp(head, "DSD ", 4))
			format = &FORMAT_DSF;
	}
	free(head);
	return format;
}

// ---------------------------------------------------------------------------
// "<file>.tags" beside a track from a service: the player believes it more than the file
// ---------------------------------------------------------------------------

static const char *const BESIDE[TAG_FIELDS] = {"title", "artist", "album", "album_artist", "year", "genre", "track", "disc"};

static char *beside_read(const char *path, char at[1100]) {
	snprintf(at, 1100, "%s.tags", path);
	return sonix_read(at, NULL);
}

static int beside_field(const char *line, size_t size) {
	const char *equals = memchr(line, '=', size);
	for (int i = 0; equals && i < TAG_FIELDS; i++)
		if (strlen(BESIDE[i]) == (size_t)(equals - line) && !memcmp(BESIDE[i], line, (size_t)(equals - line)))
			return i;
	return -1;
}

static void beside_apply(const char *path, tags_t *out) {
	char at[1100], *all = beside_read(path, at);
	for (char *line = all; line && *line;) {
		size_t size = strcspn(line, "\r\n");
		int field = beside_field(line, size);
		size_t name = field < 0 ? 0 : strlen(BESIDE[field]) + 1;
		if (field >= 0 && size > name)
			snprintf(out->text[field], TAG_SIZE, "%.*s", (int)(size - name), line + name);
		line += size + strspn(line + size, "\r\n");
	}
	free(all);
}

static bool beside_change(const char *path, const tag_change_t *change) {
	char at[1100], *all = beside_read(path, at);
	if (!all)
		return true;
	bytes_t out = {0};
	for (char *line = all; *line;) {
		size_t size = strcspn(line, "\r\n");
		int field = beside_field(line, size);
		if (field < 0 || !change->text[field]) {
			put(&out, line, size);
			put(&out, "\n", 1);
		}
		line += size + strspn(line + size, "\r\n");
	}
	for (int i = 0; i < TAG_FIELDS; i++)
		if (change->text[i] && change->text[i][0]) {
			put(&out, BESIDE[i], strlen(BESIDE[i]));
			put(&out, "=", 1);
			put(&out, change->text[i], strlen(change->text[i]));
			put(&out, "\n", 1);
		}
	bool well = !out.failed && sonix_write(at, out.at ? (void *)out.at : (void *)"", out.size);
	free(out.at);
	free(all);
	return well;
}

// ---------------------------------------------------------------------------

bool tags_read(const char *path, tags_t *out) {
	memset(out, 0, sizeof(*out));
	struct stat st;
	int fd = open(path, O_RDONLY | O_CLOEXEC);
	const tag_format_t *format = fd >= 0 && fstat(fd, &st) == 0 && S_ISREG(st.st_mode) ? format_of(fd, st.st_size, path) : NULL;
	bool well = format && format->read(fd, st.st_size, out);
	if (fd >= 0)
		close(fd);
	beside_apply(path, out);
	return well;
}

tag_result_t tags_write(const char *path, const tag_change_t *change) {
	struct stat st;
	int width, height, fd = open(path, O_RDONLY | O_CLOEXEC);
	const tag_format_t *format = fd >= 0 && fstat(fd, &st) == 0 && S_ISREG(st.st_mode) ? format_of(fd, st.st_size, path) : NULL;
	tag_result_t result = TAG_UNKNOWN;
	if (format && (!change->picture || picture_type(change->picture, change->picture_size, &width, &height)))
		result = format->write(fd, st.st_size, path, change);
	if (fd >= 0)
		close(fd);
	if (result == TAG_OK && !beside_change(path, change))
		result = TAG_NOT_WRITTEN;
	return result;
}
