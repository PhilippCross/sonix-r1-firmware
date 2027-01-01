#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include "../sdk/sonix.h"
#include "file.h"

#define COPY_AT_ONCE (256 * 1024)
#define SPARE (2 * 1024 * 1024) // left on the card besides the copy

void put(bytes_t *to, const void *data, size_t size) {
	if (to->failed || !size)
		return;
	if (to->size + size > to->room) {
		size_t room = to->room ? to->room : 4096;
		while (room < to->size + size)
			room += room / 2;
		uint8_t *more = realloc(to->at, room);
		if (!more) {
			to->failed = true;
			return;
		}
		to->at = more;
		to->room = room;
	}
	if (data)
		memcpy(to->at + to->size, data, size);
	else
		memset(to->at + to->size, 0, size);
	to->size += size;
}

void put_zeros(bytes_t *to, size_t size) { put(to, NULL, size); }

void put_room(bytes_t *to, size_t size) {
	uint8_t *more = to->failed || to->size + size <= to->room ? NULL : realloc(to->at, to->size + size);
	if (more) {
		to->at = more;
		to->room = to->size + size;
	}
}

void put_be(bytes_t *to, uint64_t value, int size) {
	uint8_t out[8];
	for (int i = 0; i < size; i++)
		out[i] = (uint8_t)(value >> (8 * (size - 1 - i)));
	put(to, out, (size_t)size);
}

void put_le(bytes_t *to, uint64_t value, int size) {
	uint8_t out[8];
	for (int i = 0; i < size; i++)
		out[i] = (uint8_t)(value >> (8 * i));
	put(to, out, (size_t)size);
}

uint64_t get_be(const uint8_t *at, int size) {
	uint64_t value = 0;
	for (int i = 0; i < size; i++)
		value = value << 8 | at[i];
	return value;
}

uint64_t get_le(const uint8_t *at, int size) {
	uint64_t value = 0;
	for (int i = size; i-- > 0;)
		value = value << 8 | at[i];
	return value;
}

static bool read_all(int fd, void *to, size_t size, int64_t at) {
	for (size_t done = 0; done < size;) {
		ssize_t got = pread(fd, (uint8_t *)to + done, size - done, at + (int64_t)done);
		if (got < 0 && errno == EINTR)
			continue;
		if (got <= 0)
			return false;
		done += (size_t)got;
	}
	return true;
}

static bool write_all(int fd, const void *from, size_t size, int64_t at) {
	for (size_t done = 0; done < size;) {
		ssize_t put = pwrite(fd, (const uint8_t *)from + done, size - done, at + (int64_t)done);
		if (put < 0 && errno == EINTR)
			continue;
		if (put <= 0)
			return false;
		done += (size_t)put;
	}
	return true;
}

uint8_t *file_part(int fd, int64_t at, size_t size) {
	if (size > PART_MOST)
		return NULL;
	uint8_t *part = malloc(size + 1);
	if (part && !read_all(fd, part, size, at)) {
		free(part);
		part = NULL;
	}
	if (part)
		part[size] = 0;
	return part;
}

// ---------------------------------------------------------------------------
// what is kept aside while a file is written: <data>/undo
//
//   "SXU1", the length of the path, the path, the size the file had, its time,
//   how many pieces, and for each: where, how long, the bytes that were there;
//   with no pieces the path is that of an unfinished copy
// ---------------------------------------------------------------------------

static void undo_path(char out[600]) { snprintf(out, 600, "%s/undo", sonix_data()); }

static void set_time(const char *path, int64_t mtime) {
	struct timespec times[2] = {{.tv_nsec = UTIME_OMIT}, {.tv_sec = (time_t)mtime}};
	utimensat(AT_FDCWD, path, times, 0);
}

static bool undo_keep(const char *path, const struct stat *was, int fd, const edit_t *edits, int count) {
	bytes_t out = {0};
	char at[600];
	put(&out, "SXU1", 4);
	put_le(&out, strlen(path), 4);
	put(&out, path, strlen(path));
	put_le(&out, was ? (uint64_t)was->st_size : 0, 8);
	put_le(&out, was ? (uint64_t)was->st_mtime : 0, 8);
	put_le(&out, (uint64_t)count, 4);
	for (int i = 0; i < count; i++) {
		put_le(&out, (uint64_t)edits[i].at, 8);
		put_le(&out, (uint64_t)edits[i].old, 4);
		uint8_t *old = file_part(fd, edits[i].at, (size_t)edits[i].old);
		out.failed = out.failed || !old;
		put(&out, old, (size_t)edits[i].old);
		free(old);
	}
	undo_path(at);
	bool kept = !out.failed && sonix_write(at, out.at, out.size);
	free(out.at);
	return kept;
}

static void undo_drop(void) {
	char at[600];
	undo_path(at);
	unlink(at);
}

void edits_recover(void) {
	char at[600];
	undo_path(at);
	size_t size = 0;
	uint8_t *all = (uint8_t *)sonix_read(at, &size);
	if (!all)
		return;
	size_t length = size > 8 ? (size_t)get_le(all + 4, 4) : 0;
	if (size >= 28 && !memcmp(all, "SXU1", 4) && length < 1024 && 28 + length <= size) {
		char path[1024];
		snprintf(path, sizeof(path), "%.*s", (int)length, all + 8);
		const uint8_t *from = all + 8 + length, *end = all + size;
		int64_t was = (int64_t)get_le(from, 8), mtime = (int64_t)get_le(from + 8, 8);
		int count = (int)get_le(from + 16, 4);
		from += 20;
		if (!count)
			unlink(path);
		else {
			int fd = open(path, O_RDWR | O_CLOEXEC);
			bool well = fd >= 0;
			for (int i = 0; well && i < count && end - from >= 12; i++) {
				size_t old = (size_t)get_le(from + 8, 4);
				well = (size_t)(end - from) >= 12 + old && write_all(fd, from + 12, old, (int64_t)get_le(from, 8));
				from += 12 + old;
			}
			if (fd >= 0) {
				if (ftruncate(fd, was) || fsync(fd))
					well = false;
				close(fd);
				set_time(path, mtime);
				if (!well && errno != ENOENT) { // the card does not take it: another time
					free(all);
					return;
				}
			}
		}
	}
	free(all);
	unlink(at);
}

// ---------------------------------------------------------------------------
// writing
// ---------------------------------------------------------------------------

static uint32_t ogg_crc(uint32_t crc, const uint8_t *data, size_t size) {
	static uint32_t table[256];
	if (!table[1])
		for (uint32_t i = 0; i < 256; i++) {
			uint32_t r = i << 24;
			for (int k = 0; k < 8; k++)
				r = r & 0x80000000u ? r << 1 ^ 0x04c11db7u : r << 1;
			table[i] = r;
		}
	while (size--)
		crc = crc << 8 ^ table[(crc >> 24 ^ *data++) & 255];
	return crc;
}

uint32_t ogg_page_sum(uint8_t *page, size_t size) {
	memset(page + 22, 0, 4);
	return ogg_crc(0, page, size);
}

// Page by page, those of the stream with their numbers moved.
static bool copy_pages(int from, int to, int64_t at, int64_t end, int64_t out, const ogg_tail_t *tail) {
	uint8_t *page = malloc(27 + 255 + 255 * 255);
	bool well = page != NULL;
	while (well && at < end) {
		size_t head = end - at < 27 ? 0 : 27, size;
		if (!head || !read_all(from, page, head, at) || memcmp(page, "OggS", 4)) {
			// Not a page: whatever it is, it goes along as it is.
			uint8_t rest[4096];
			size_t some = end - at < (int64_t)sizeof(rest) ? (size_t)(end - at) : 1;
			well = read_all(from, rest, some, at) && write_all(to, rest, some, out);
			at += (int64_t)some;
			out += (int64_t)some;
			continue;
		}
		size = 27u + page[26];
		if (end - at < (int64_t)size || !read_all(from, page + 27, page[26], at + 27))
			size = 27;
		else
			for (int i = 0; i < page[26]; i++)
				size += page[27 + i];
		if (size > (size_t)(end - at))
			size = (size_t)(end - at);
		well = read_all(from, page, size, at);
		if (well && size >= 27 && (uint32_t)get_le(page + 14, 4) == tail->serial) {
			uint32_t number = (uint32_t)get_le(page + 18, 4) + (uint32_t)tail->more;
			for (int i = 0; i < 4; i++)
				page[18 + i] = (uint8_t)(number >> (8 * i));
			uint32_t sum = ogg_page_sum(page, size);
			for (int i = 0; i < 4; i++)
				page[22 + i] = (uint8_t)(sum >> (8 * i));
		}
		well = well && write_all(to, page, size, out);
		at += (int64_t)size;
		out += (int64_t)size;
	}
	free(page);
	return well;
}

static bool copy_part(int from, int to, int64_t at, int64_t size, int64_t out) {
	uint8_t *some = malloc(COPY_AT_ONCE);
	bool well = some != NULL;
	while (well && size > 0) {
		size_t now = size < COPY_AT_ONCE ? (size_t)size : COPY_AT_ONCE;
		well = read_all(from, some, now, at) && write_all(to, some, now, out);
		at += (int64_t)now;
		out += (int64_t)now;
		size -= (int64_t)now;
	}
	free(some);
	return well;
}

static tag_result_t write_new(const char *path, int fd, const struct stat *was, const edit_t *edits, int count, const ogg_tail_t *tail) {
	char folder[1024], beside[1100];
	snprintf(folder, sizeof(folder), "%s", path);
	char *slash = strrchr(folder, '/');
	if (!slash)
		return TAG_NOT_WRITTEN;
	*slash = '\0';
	snprintf(beside, sizeof(beside), "%s/.sonix-tags.new", folder);

	int64_t size = was->st_size;
	for (int i = 0; i < count; i++)
		size += (int64_t)edits[i].size - edits[i].old;
	struct statvfs room;
	if (statvfs(folder, &room) == 0 && (int64_t)room.f_bavail * (int64_t)room.f_frsize < size + SPARE)
		return TAG_NO_SPACE;

	if (!undo_keep(beside, NULL, -1, NULL, 0))
		return TAG_NOT_WRITTEN;
	int to = open(beside, O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, was->st_mode & 0777);
	bool well = to >= 0;
	int64_t at = 0, out = 0;
	for (int i = 0; well && i <= count; i++) {
		int64_t until = i < count ? edits[i].at : was->st_size;
		if (i == count && tail && tail->more)
			well = copy_pages(fd, to, at, until, out, tail);
		else
			well = copy_part(fd, to, at, until - at, out);
		out += until - at;
		if (i < count) {
			well = well && write_all(to, edits[i].bytes, edits[i].size, out);
			out += (int64_t)edits[i].size;
			at = edits[i].at + edits[i].old;
		}
	}
	well = well && fsync(to) == 0;
	struct stat made;
	well = well && fstat(to, &made) == 0 && made.st_size == size;
	if (to >= 0)
		well = close(to) == 0 && well;
	well = well && rename(beside, path) == 0;
	if (well) {
		int dir = open(folder, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
		if (dir >= 0) {
			fsync(dir);
			close(dir);
		}
	} else
		unlink(beside);
	undo_drop();
	return well ? TAG_OK : TAG_NOT_WRITTEN;
}

static tag_result_t write_there(const char *path, const struct stat *was, const edit_t *edits, int count) {
	int fd = open(path, O_RDWR | O_CLOEXEC);
	if (fd < 0)
		return TAG_NOT_WRITTEN;
	if (!undo_keep(path, was, fd, edits, count)) {
		close(fd);
		undo_drop();
		return TAG_NOT_WRITTEN;
	}
	bool well = true;
	int64_t size = was->st_size;
	for (int i = 0; well && i < count; i++) {
		well = write_all(fd, edits[i].bytes, edits[i].size, edits[i].at);
		size += (int64_t)edits[i].size - edits[i].old;
	}
	well = well && (size >= was->st_size || ftruncate(fd, size) == 0) && fsync(fd) == 0;
	well = close(fd) == 0 && well;
	if (well)
		undo_drop();
	else
		edits_recover();
	return well ? TAG_OK : TAG_NOT_WRITTEN;
}

tag_result_t edits_apply(const char *path, const edit_t *edits, int count, const ogg_tail_t *tail) {
	struct stat was;
	int fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd < 0 || fstat(fd, &was)) {
		if (fd >= 0)
			close(fd);
		return TAG_NOT_WRITTEN;
	}
	bool there = !tail;
	int64_t kept = 0;
	for (int i = 0; i < count; i++) {
		bool last = i == count - 1 && edits[i].at + edits[i].old == was.st_size;
		there = there && (edits[i].old == (int64_t)edits[i].size || last);
		kept += edits[i].old;
	}
	tag_result_t result = there && kept <= PART_MOST ? write_there(path, &was, edits, count) : write_new(path, fd, &was, edits, count, tail);
	close(fd);
	// Its time moves by the least a card can tell: the player reads the file again, and the
	// lists by date keep their order.
	if (result == TAG_OK)
		set_time(path, (int64_t)was.st_mtime + 2);
	return result;
}
