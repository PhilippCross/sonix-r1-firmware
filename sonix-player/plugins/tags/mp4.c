#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "file.h"

// MP4 with AAC or ALAC: the tags are in moov/udta/meta/ilst. What the file knows of its
// music is in moov too, with the place of every piece of it: when moov is of another size
// afterwards and stands before the music, those are moved along.

#define SPACE 4096

static const char *const PATH[] = {"udta", "meta", "ilst"};
static const char ITEM[TAG_FIELDS][5] = {"\251nam", "\251ART", "\251alb", "aART", "\251day", "\251gen", "trkn", "disk"};

// The atom at `at`: its length and the length of its head; false when it does not fit.
static bool atom(const uint8_t *data, size_t size, size_t at, size_t *length, size_t *head) {
	if (size - at < 8)
		return false;
	*length = (size_t)get_be(data + at, 4);
	*head = 8;
	if (*length == 1 && size - at >= 16) {
		uint64_t wide = get_be(data + at + 8, 8);
		*head = 16;
		*length = wide > size - at ? 0 : (size_t)wide;
	}
	return *length >= *head && *length <= size - at;
}

// `meta` has four bytes before what is in it, except in some files of QuickTime.
static size_t meta_skip(const uint8_t *body, size_t size) { return size >= 8 && !memcmp(body + 4, "hdlr", 4) ? 0 : size < 4 ? size : 4; }

// ---------------------------------------------------------------------------
// where moov is
// ---------------------------------------------------------------------------

typedef struct {
	int64_t at, size;
	int64_t room; // of what is free right behind it
	bool parts;	  // a file in fragments
} moov_t;

static bool moov_find(int fd, int64_t size, moov_t *out) {
	*out = (moov_t){.at = -1};
	bool behind = false;
	for (int64_t at = 0; at + 8 <= size;) {
		uint8_t *head = file_part(fd, at, at + 16 <= size ? 16 : 8);
		if (!head)
			return false;
		int64_t length = (int64_t)get_be(head, 4);
		if (length == 1 && at + 16 <= size)
			length = (int64_t)get_be(head + 8, 8);
		else if (!length)
			length = size - at;
		bool moov = !memcmp(head + 4, "moov", 4), empty = !memcmp(head + 4, "free", 4) || !memcmp(head + 4, "skip", 4);
		out->parts = out->parts || !memcmp(head + 4, "moof", 4) || !memcmp(head + 4, "mfra", 4);
		free(head);
		if (length < 8 || length > size - at)
			break;
		if (moov && out->at < 0) {
			out->at = at;
			out->size = length;
			behind = true;
		} else if (behind && empty)
			out->room += length;
		else
			behind = false;
		at += length;
	}
	return out->at >= 0 && out->size <= PART_MOST;
}

// ---------------------------------------------------------------------------
// reading
// ---------------------------------------------------------------------------

static void number_text(char out[TAG_SIZE], const uint8_t *data, size_t size) {
	int number = size >= 4 ? (int)get_be(data + 2, 2) : 0, of = size >= 6 ? (int)get_be(data + 4, 2) : 0;
	if (number && of)
		snprintf(out, TAG_SIZE, "%d/%d", number, of);
	else if (number)
		snprintf(out, TAG_SIZE, "%d", number);
}

static void items_read(const uint8_t *data, size_t size, tags_t *out) {
	size_t length, head;
	for (size_t at = 0; atom(data, size, at, &length, &head); at += length) {
		const uint8_t *id = data + at + 4, *body = data + at + head;
		size_t inside, inner;
		if (!atom(body, length - head, 0, &inside, &inner) || memcmp(body + 4, "data", 4) || inside < inner + 8)
			continue;
		const uint8_t *value = body + inner + 8;
		size_t value_size = inside - inner - 8;
		int kind = (int)get_be(body + inner, 4) & 0xffffff;
		out->picture = out->picture || (!memcmp(id, "covr", 4) && value_size > 0);
		out->words = out->words || (!memcmp(id, "\251lyr", 4) && value_size > 1);
		if (!memcmp(id, "gnre", 4) && value_size >= 2 && !out->text[TAG_GENRE][0]) {
			int number = (int)get_be(value, 2) - 1;
			if (number >= 0 && number < GENRES_COUNT)
				snprintf(out->text[TAG_GENRE], TAG_SIZE, "%s", GENRES[number]);
		}
		for (int i = 0; i < TAG_FIELDS; i++)
			if (!memcmp(id, ITEM[i], 4)) {
				if (i == TAG_TRACK || i == TAG_DISC)
					number_text(out->text[i], value, value_size);
				else if (kind == 2)
					text_utf16(out->text[i], value, value_size, true);
				else
					text_utf8(out->text[i], value, value_size);
			}
	}
}

static void inside_read(const uint8_t *data, size_t size, int depth, tags_t *out) {
	size_t length, head;
	if (depth == 3) {
		items_read(data, size, out);
		return;
	}
	for (size_t at = 0; atom(data, size, at, &length, &head); at += length)
		if (!memcmp(data + at + 4, PATH[depth], 4)) {
			size_t skip = depth == 1 ? meta_skip(data + at + head, length - head) : 0;
			inside_read(data + at + head + skip, length - head - skip, depth + 1, out);
		}
}

static bool mp4_read(int fd, int64_t size, tags_t *out) {
	moov_t moov;
	uint8_t *all = moov_find(fd, size, &moov) ? file_part(fd, moov.at, (size_t)moov.size) : NULL;
	size_t length, head;
	if (all && atom(all, (size_t)moov.size, 0, &length, &head))
		inside_read(all + head, length - head, 0, out);
	free(all);
	return all != NULL;
}

// ---------------------------------------------------------------------------
// writing
// ---------------------------------------------------------------------------

static size_t atom_begin(bytes_t *out, const char *id) {
	size_t at = out->size;
	put_zeros(out, 4);
	put(out, id, 4);
	return at;
}

static void atom_end(bytes_t *out, size_t at) {
	for (int i = 0; i < 4 && !out->failed; i++)
		out->at[at + (size_t)i] = (uint8_t)((out->size - at) >> (24 - 8 * i));
}

static void item_put(bytes_t *out, const char *id, int kind, const void *value, size_t size) {
	size_t item = atom_begin(out, id), data = atom_begin(out, "data");
	put_be(out, (uint64_t)kind, 4);
	put_zeros(out, 4);
	put(out, value, size);
	atom_end(out, data);
	atom_end(out, item);
}

static void field_put(bytes_t *out, int field, const char *text) {
	if (!text[0])
		return;
	if (field != TAG_TRACK && field != TAG_DISC) {
		item_put(out, ITEM[field], 1, text, strlen(text));
		return;
	}
	const char *slash = strchr(text, '/');
	int number = atoi(text), of = slash ? atoi(slash + 1) : 0;
	uint8_t value[8] = {0, 0, (uint8_t)(number >> 8), (uint8_t)number, (uint8_t)(of >> 8), (uint8_t)of};
	item_put(out, ITEM[field], 0, value, field == TAG_TRACK ? 8 : 6);
}

static void items_change(const uint8_t *data, size_t size, const tag_change_t *change, bytes_t *out) {
	bool done[TAG_FIELDS] = {false}, pictured = !change->picture;
	int width, height;
	const char *type = change->picture ? picture_type(change->picture, change->picture_size, &width, &height) : "";
	int kind = type && !strcmp(type, "image/png") ? 14 : 13;
	size_t length, head;
	for (size_t at = 0; atom(data, size, at, &length, &head); at += length) {
		int field = -1;
		for (int i = 0; i < TAG_FIELDS; i++)
			if (!memcmp(data + at + 4, ITEM[i], 4))
				field = i;
		if (!memcmp(data + at + 4, "gnre", 4))
			field = TAG_GENRE;
		if (field >= 0 && change->text[field]) {
			if (!done[field])
				field_put(out, field, change->text[field]);
			done[field] = true;
		} else if (!memcmp(data + at + 4, "covr", 4) && (change->picture || change->no_picture)) {
			if (!pictured)
				item_put(out, "covr", kind, change->picture, change->picture_size);
			pictured = true;
		} else if (memcmp(data + at + 4, "free", 4))
			put(out, data + at, length);
	}
	for (int i = 0; i < TAG_FIELDS; i++)
		if (change->text[i] && !done[i])
			field_put(out, i, change->text[i]);
	if (!pictured)
		item_put(out, "covr", kind, change->picture, change->picture_size);
}

// What is in moov, udta and meta, by `depth`, with the way down to the items made where
// there is none.
static void inside_change(const uint8_t *data, size_t size, int depth, const tag_change_t *change, bytes_t *out) {
	if (depth == 3) {
		items_change(data, size, change, out);
		return;
	}
	bool found = false;
	size_t length, head, at = 0;
	for (; atom(data, size, at, &length, &head); at += length) {
		const uint8_t *id = data + at + 4;
		if (!found && !memcmp(id, PATH[depth], 4)) {
			size_t made = atom_begin(out, PATH[depth]), skip = depth == 1 ? meta_skip(data + at + head, length - head) : 0;
			put(out, data + at + head, skip);
			inside_change(data + at + head + skip, length - head - skip, depth + 1, change, out);
			atom_end(out, made);
			found = true;
		} else if (!depth || (memcmp(id, "free", 4) && memcmp(id, "skip", 4)))
			put(out, data + at, length);
	}
	if (!found) {
		size_t made = atom_begin(out, PATH[depth]);
		if (depth == 1) {
			put_zeros(out, 4);
			size_t handler = atom_begin(out, "hdlr");
			put_zeros(out, 8);
			put(out, "mdirappl", 8);
			put_zeros(out, 9);
			atom_end(out, handler);
		}
		inside_change(NULL, 0, depth + 1, change, out);
		atom_end(out, made);
	}
	put(out, data ? data + at : NULL, size - at); // the four zeros QuickTime ends a list with
}

// The places of the pieces that are at `behind` or further are moved.
static bool places_move(uint8_t *data, size_t size, int64_t behind, int64_t by) {
	static const char *const WAY[] = {"trak", "mdia", "minf", "stbl"};
	size_t length, head;
	for (size_t at = 0; atom(data, size, at, &length, &head); at += length) {
		uint8_t *id = data + at + 4, *body = data + at + head;
		size_t inside = length - head;
		for (int i = 0; i < 4; i++)
			if (!memcmp(id, WAY[i], 4) && !places_move(body, inside, behind, by))
				return false;
		int wide = !memcmp(id, "stco", 4) ? 4 : !memcmp(id, "co64", 4) ? 8 : 0;
		if (!wide)
			continue;
		if (inside < 8 || get_be(body + 4, 4) > (inside - 8) / (size_t)wide)
			return false;
		for (size_t i = 0, count = (size_t)get_be(body + 4, 4); i < count; i++) {
			uint8_t *place = body + 8 + i * (size_t)wide;
			int64_t value = (int64_t)get_be(place, wide);
			if (value < behind)
				continue;
			value += by;
			if (value < 0 || (wide == 4 && value > UINT32_MAX))
				return false;
			for (int k = 0; k < wide; k++)
				place[k] = (uint8_t)((uint64_t)value >> (8 * (wide - 1 - k)));
		}
	}
	return true;
}

static tag_result_t mp4_write(int fd, int64_t size, const char *path, const tag_change_t *change) {
	moov_t moov;
	bytes_t out = {0};
	size_t length, head;
	tag_result_t result = TAG_DAMAGED;
	uint8_t *all = moov_find(fd, size, &moov) ? file_part(fd, moov.at, (size_t)moov.size) : NULL;
	if (!all || !atom(all, (size_t)moov.size, 0, &length, &head))
		goto end;
	put_room(&out, length + change->picture_size + SPACE + 1024);
	atom_begin(&out, "moov");
	inside_change(all + head, length - head, 0, change, &out);
	atom_end(&out, 0);
	free(all);
	all = NULL;

	size_t made = out.size, room = (size_t)(moov.size + moov.room);
	bool last = moov.at + (int64_t)room == size;
	if (!last && made != room && made + 8 > room)
		room = made + 8 + SPACE;
	else if (last)
		room = made;
	if (room != made) {
		put_be(&out, room - made, 4);
		put(&out, "free", 4);
		put_zeros(&out, room - made - 8);
	}
	int64_t by = (int64_t)room - moov.size - moov.room;
	if (by && !last && moov.parts) { // the places of the parts are kept all over the file
		result = TAG_UNKNOWN;
		goto end;
	}
	if (out.failed || (by && !last && !places_move(out.at + 8, made - 8, moov.at + moov.size + moov.room, by)))
		goto end;
	edit_t const edit = {moov.at, moov.size + moov.room, out.at, out.size};
	result = edits_apply(path, &edit, 1, NULL);
end:
	free(all);
	free(out.at);
	return result;
}

const tag_format_t FORMAT_MP4 = {mp4_read, mp4_write};
