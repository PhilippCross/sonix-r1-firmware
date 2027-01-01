#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "file.h"

// FLAC, Ogg Vorbis and Opus: the same comments, in a block of the one and in a packet of
// the others.

#define SPACE 4096		 // left behind the tags of a file that is written anew anyway
#define BLOCKS 256		 // of a FLAC
#define PICTURE_KEY "METADATA_BLOCK_PICTURE"

// ---------------------------------------------------------------------------
// comments
// ---------------------------------------------------------------------------

typedef struct {
	const uint8_t *at, *end;
	uint32_t left;
	const char *name, *value;
	size_t name_size, value_size;
	const uint8_t *whole;
	size_t whole_size;
} walk_t;

static bool walk_begin(walk_t *walk, const uint8_t *data, size_t size, const uint8_t **vendor, size_t *vendor_size) {
	if (size < 8 || get_le(data, 4) > size - 8)
		return false;
	*vendor = data + 4;
	*vendor_size = (size_t)get_le(data, 4);
	*walk = (walk_t){.at = data + 8 + *vendor_size, .end = data + size, .left = (uint32_t)get_le(data + 4 + *vendor_size, 4)};
	return true;
}

static bool walk_next(walk_t *walk) {
	if (!walk->left || walk->end - walk->at < 4 || (size_t)(walk->end - walk->at - 4) < get_le(walk->at, 4))
		return false;
	size_t size = (size_t)get_le(walk->at, 4);
	const char *text = (const char *)walk->at + 4, *equals = memchr(text, '=', size);
	walk->whole = walk->at;
	walk->whole_size = 4 + size;
	walk->name = text;
	walk->name_size = equals ? (size_t)(equals - text) : size;
	walk->value = equals ? equals + 1 : text + size;
	walk->value_size = equals ? size - walk->name_size - 1 : 0;
	walk->at += 4 + size;
	walk->left--;
	return true;
}

static bool named(const walk_t *walk, const char *name) { return strlen(name) == walk->name_size && !strncasecmp(name, walk->name, walk->name_size); }

bool comments_read(const uint8_t *data, size_t size, tags_t *out) {
	walk_t walk;
	const uint8_t *vendor;
	size_t vendor_size;
	int from[TAG_FIELDS]; // which of its names it was taken from: the first ones are better
	if (!walk_begin(&walk, data, size, &vendor, &vendor_size))
		return false;
	for (int i = 0; i < TAG_FIELDS; i++)
		from[i] = FIELD_NAMES;
	while (walk_next(&walk)) {
		out->picture = out->picture || named(&walk, PICTURE_KEY) || named(&walk, "COVERART");
		out->words = out->words || (walk.value_size > 1 && words_name(walk.name, walk.name_size));
		int field = field_of(COMMENT_NAMES, walk.name, walk.name_size), which = 0;
		if (field < 0 || !walk.value_size)
			continue;
		while (strlen(COMMENT_NAMES[field][which]) != walk.name_size || strncasecmp(COMMENT_NAMES[field][which], walk.name, walk.name_size))
			which++;
		char text[TAG_SIZE];
		text_utf8(text, (const uint8_t *)walk.value, walk.value_size);
		size_t have = strlen(out->text[field]);
		if (which < from[field]) {
			memcpy(out->text[field], text, TAG_SIZE);
			from[field] = which;
		} else if (which == from[field] && have + strlen(text) + 3 < TAG_SIZE && field != TAG_YEAR && field != TAG_TRACK && field != TAG_DISC)
			strcat(strcpy(out->text[field] + have, "; "), text);
	}
	return true;
}

static void comment_put(bytes_t *out, const char *name, const void *value, size_t size, uint32_t *count) {
	put_le(out, strlen(name) + 1 + size, 4);
	put(out, name, strlen(name));
	put(out, "=", 1);
	put(out, value, size);
	++*count;
}

static const char LETTERS[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static bool base64(const uint8_t *data, size_t size, bytes_t *out) {
	put_room(out, (size + 2) / 3 * 4);
	for (size_t i = 0; i < size; i += 3) {
		uint32_t some = (uint32_t)data[i] << 16 | (i + 1 < size ? (uint32_t)data[i + 1] << 8 : 0) | (i + 2 < size ? data[i + 2] : 0);
		char four[4] = {LETTERS[some >> 18], LETTERS[some >> 12 & 63], i + 1 < size ? LETTERS[some >> 6 & 63] : '=', i + 2 < size ? LETTERS[some & 63] : '='};
		put(out, four, 4);
	}
	return !out->failed;
}

// The kind of a picture is in its first four bytes, which are the first six letters.
static bool front(const walk_t *walk) {
	uint32_t kind = 0;
	for (size_t i = 0; i < 6 && i < walk->value_size; i++) {
		const char *at = strchr(LETTERS, walk->value[i]);
		kind = kind << 6 | (uint32_t)(at && *at ? at - LETTERS : 0);
	}
	kind >>= 4;
	return kind == 3 || kind == 0;
}

bool picture_block(const tag_change_t *change, bytes_t *out) {
	int width, height;
	const char *type = picture_type(change->picture, change->picture_size, &width, &height);
	if (!type)
		return false;
	put_room(out, change->picture_size + 64);
	put_be(out, 3, 4);
	put_be(out, strlen(type), 4);
	put(out, type, strlen(type));
	put_be(out, 0, 4); // no description
	put_be(out, (uint64_t)width, 4);
	put_be(out, (uint64_t)height, 4);
	put_be(out, 24, 4);
	put_be(out, 0, 4);
	put_be(out, change->picture_size, 4);
	put(out, change->picture, change->picture_size);
	return !out->failed;
}

bool comments_change(const uint8_t *data, size_t size, const tag_change_t *change, bool pictures, bytes_t *out) {
	walk_t walk;
	const uint8_t *vendor = (const uint8_t *)"";
	size_t vendor_size = 0;
	bool done[TAG_FIELDS] = {false}, any = data != NULL;
	if (any && !walk_begin(&walk, data, size, &vendor, &vendor_size))
		return false;
	size_t start = out->size + 4 + vendor_size;
	uint32_t count = 0;
	put_le(out, vendor_size, 4);
	put(out, vendor, vendor_size);
	put_zeros(out, 4);
	while (any && walk_next(&walk)) {
		int field = field_of(COMMENT_NAMES, walk.name, walk.name_size);
		if (field >= 0 && change->text[field]) {
			if (!done[field] && change->text[field][0])
				comment_put(out, COMMENT_NAMES[field][0], change->text[field], strlen(change->text[field]), &count);
			done[field] = true;
			continue;
		}
		if (pictures && (change->picture || change->no_picture) && ((named(&walk, PICTURE_KEY) && front(&walk)) || named(&walk, "COVERART") || named(&walk, "COVERARTMIME")))
			continue;
		put(out, walk.whole, walk.whole_size);
		count++;
	}
	for (int i = 0; i < TAG_FIELDS; i++)
		if (change->text[i] && change->text[i][0] && !done[i])
			comment_put(out, COMMENT_NAMES[i][0], change->text[i], strlen(change->text[i]), &count);
	if (pictures && change->picture) {
		bytes_t block = {0}, letters = {0};
		if (picture_block(change, &block) && base64(block.at, block.size, &letters))
			comment_put(out, PICTURE_KEY, letters.at, letters.size, &count);
		else
			out->failed = true;
		free(block.at);
		free(letters.at);
	}
	if (out->failed)
		return false;
	for (int i = 0; i < 4; i++)
		out->at[start + (size_t)i] = (uint8_t)(count >> (8 * i));
	return true;
}

// ---------------------------------------------------------------------------
// FLAC
// ---------------------------------------------------------------------------

enum { STREAMINFO = 0, PADDING = 1, COMMENTS = 4, PICTURE = 6 };

typedef struct {
	int count;
	int64_t end; // where the music begins
	struct {
		int type;
		int64_t at; // of its four bytes
		size_t size;
	} block[BLOCKS];
} flac_t;

static bool flac_open(int fd, int64_t size, flac_t *out) {
	int64_t at = id3_length(fd, 0, size) + 4;
	out->count = 0;
	for (bool last = false; !last;) {
		uint8_t *head = at + 4 <= size && out->count < BLOCKS ? file_part(fd, at, 4) : NULL;
		if (!head)
			return false;
		last = head[0] & 0x80;
		out->block[out->count].type = head[0] & 0x7f;
		out->block[out->count].at = at;
		out->block[out->count].size = (size_t)get_be(head + 1, 3);
		at += 4 + (int64_t)out->block[out->count++].size;
		free(head);
	}
	out->end = at;
	return at <= size && out->block[0].type == STREAMINFO;
}

static bool flac_read(int fd, int64_t size, tags_t *out) {
	flac_t *flac = malloc(sizeof(*flac));
	bool well = flac && flac_open(fd, size, flac);
	for (int i = 0; well && i < flac->count; i++) {
		out->picture = out->picture || flac->block[i].type == PICTURE;
		uint8_t *data = flac->block[i].type == COMMENTS ? file_part(fd, flac->block[i].at + 4, flac->block[i].size) : NULL;
		if (data)
			comments_read(data, flac->block[i].size, out);
		free(data);
	}
	free(flac);
	return well;
}

static void block_put(bytes_t *out, int type, const uint8_t *data, size_t size, size_t *last) {
	if (size >= 1u << 24) {
		out->failed = true;
		return;
	}
	*last = out->size;
	put_be(out, (uint64_t)type << 24 | size, 4);
	put(out, data, size);
}

static tag_result_t flac_write(int fd, int64_t size, const char *path, const tag_change_t *change) {
	flac_t *flac = malloc(sizeof(*flac));
	bytes_t out = {0}, made = {0};
	size_t last = 0;
	tag_result_t result = TAG_DAMAGED;
	bool commented = false, pictured = !change->picture;
	if (!flac || !flac_open(fd, size, flac))
		goto end;
	// Everything behind the first block; what is filled up with zeros goes to the end.
	for (int i = 1; i < flac->count; i++) {
		int type = flac->block[i].type;
		if (type == PADDING)
			continue;
		uint8_t *data = file_part(fd, flac->block[i].at + 4, flac->block[i].size);
		if (!data)
			goto end;
		if (type == COMMENTS && !commented) {
			made.size = 0;
			if (comments_change(data, flac->block[i].size, change, false, &made))
				block_put(&out, COMMENTS, made.at, made.size, &last);
			else
				made.failed = true;
			commented = true;
		} else if (type == PICTURE && (change->picture || change->no_picture) && flac->block[i].size >= 4 && (get_be(data, 4) == 3 || get_be(data, 4) == 0)) {
			made.size = 0;
			if (!pictured && picture_block(change, &made))
				block_put(&out, PICTURE, made.at, made.size, &last);
			pictured = true;
		} else
			block_put(&out, type, data, flac->block[i].size, &last);
		free(data);
		if (made.failed || out.failed)
			goto end;
	}
	if (!commented) {
		made.size = 0;
		if (!comments_change(NULL, 0, change, false, &made))
			goto end;
		block_put(&out, COMMENTS, made.at, made.size, &last);
	}
	if (!pictured) {
		made.size = 0;
		if (!picture_block(change, &made))
			goto end;
		block_put(&out, PICTURE, made.at, made.size, &last);
	}
	int64_t from = flac->block[0].at + 4 + (int64_t)flac->block[0].size;
	size_t room = (size_t)(flac->end - from);
	if (out.size + 4 <= room)
		block_put(&out, PADDING, NULL, room - out.size - 4, &last);
	else if (out.size != room)
		block_put(&out, PADDING, NULL, SPACE, &last);
	if (out.failed)
		goto end;
	out.at[last] |= 0x80;
	// The first block may have been the last one.
	uint8_t first = STREAMINFO;
	edit_t const edits[2] = {{flac->block[0].at, 1, &first, 1}, {from, (int64_t)room, out.at, out.size}};
	result = edits_apply(path, edits, 2, NULL);
end:
	free(flac);
	free(out.at);
	free(made.at);
	return result;
}

const tag_format_t FORMAT_FLAC = {flac_read, flac_write};

// ---------------------------------------------------------------------------
// Ogg: the first page says what it is; the packets behind it are the comments, and in
// Vorbis one more; the music begins on a page of its own
// ---------------------------------------------------------------------------

typedef struct {
	bool opus;
	uint32_t serial;
	int64_t from, to; // of the pages the packets are on
	int pages;
	int packets;
	bytes_t packet[2];
} ogg_t;

static void ogg_free(ogg_t *ogg) {
	free(ogg->packet[0].at);
	free(ogg->packet[1].at);
}

static bool ogg_open(int fd, int64_t size, ogg_t *out) {
	*out = (ogg_t){0};
	int64_t at = 0;
	for (int number = 0;; number++) {
		uint8_t *head = at + 27 <= size ? file_part(fd, at, 27) : NULL;
		bool well = head && !memcmp(head, "OggS", 4);
		int segments = well ? head[26] : 0;
		uint32_t serial = well ? (uint32_t)get_le(head + 14, 4) : 0;
		free(head);
		uint8_t *lace = well && at + 27 + segments <= size ? file_part(fd, at + 27, (size_t)segments) : NULL;
		if (!lace)
			return false;
		size_t body = 0;
		for (int i = 0; i < segments; i++)
			body += lace[i];
		uint8_t *data = at + 27 + segments + (int64_t)body <= size ? file_part(fd, at + 27 + segments, body) : NULL;
		at += 27 + segments + (int64_t)body;
		if (!data) {
			free(lace);
			return false;
		}
		if (!number) {
			out->serial = serial;
			out->opus = body >= 8 && !memcmp(data, "OpusHead", 8);
			out->from = at;
			well = out->opus || (body >= 7 && !memcmp(data, "\1vorbis", 7));
		} else {
			well = serial == out->serial;
			size_t from = 0;
			for (int i = 0; well && i < segments; i++) {
				if (out->packets == (out->opus ? 1 : 2)) { // more on the page: not as it should be
					well = false;
					break;
				}
				bytes_t *packet = &out->packet[out->packets];
				put(packet, data + from, lace[i]);
				from += lace[i];
				well = !packet->failed && packet->size <= PART_MOST;
				if (lace[i] < 255)
					out->packets++;
			}
			out->pages++;
		}
		free(lace);
		free(data);
		if (!well)
			return false;
		out->to = at;
		if (number && out->packets == (out->opus ? 1 : 2))
			break;
	}
	return out->packet[0].size > 8 && !memcmp(out->packet[0].at, out->opus ? "OpusTags" : "\3vorbis", out->opus ? 8 : 7);
}

static bool ogg_read(int fd, int64_t size, tags_t *out) {
	ogg_t ogg;
	bool well = ogg_open(fd, size, &ogg);
	size_t head = ogg.opus ? 8 : 7;
	well = well && comments_read(ogg.packet[0].at + head, ogg.packet[0].size - head, out);
	ogg_free(&ogg);
	return well;
}

static tag_result_t ogg_write(int fd, int64_t size, const char *path, const tag_change_t *change) {
	ogg_t ogg;
	bytes_t made = {0}, out = {0};
	tag_result_t result = TAG_DAMAGED;
	if (!ogg_open(fd, size, &ogg))
		goto end;
	size_t head = ogg.opus ? 8 : 7, old = ogg.packet[0].size;
	put(&made, ogg.packet[0].at, head);
	if (!comments_change(ogg.packet[0].at + head, old - head, change, true, &made))
		goto end;
	put(&made, "\1", ogg.opus ? 0 : 1);
	put_zeros(&made, made.size <= old && old - made.size <= 2 * SPACE ? old - made.size : SPACE / 2);
	if (made.failed)
		goto end;
	free(ogg.packet[0].at);
	ogg.packet[0] = made;
	made = (bytes_t){0};

	int pages = 0;
	size_t which = 0, done = 0;
	put_room(&out, ogg.packet[0].size + ogg.packet[1].size + 65536);
	while ((int)which < ogg.packets) {
		uint8_t lace[255];
		int segments = 0;
		bool goes_on = done > 0, ends = false;
		size_t page = out.size, first = which, from = done, body = 0;
		while (segments < 255 && (int)which < ogg.packets) {
			size_t left = ogg.packet[which].size - done;
			lace[segments] = (uint8_t)(left < 255 ? left : 255);
			body += lace[segments];
			done += lace[segments];
			if (lace[segments++] < 255) {
				ends = true;
				which++;
				done = 0;
			}
		}
		put(&out, "OggS", 5);
		put_be(&out, goes_on ? 1 : 0, 1);
		put_le(&out, ends ? 0 : UINT64_MAX, 8);
		put_le(&out, ogg.serial, 4);
		put_le(&out, (uint64_t)++pages, 4);
		put_zeros(&out, 4);
		put_be(&out, (uint64_t)segments, 1);
		put(&out, lace, (size_t)segments);
		for (size_t i = first; body; i++, from = 0) {
			size_t some = ogg.packet[i].size - from;
			some = some < body ? some : body;
			put(&out, ogg.packet[i].at + from, some);
			body -= some;
		}
		if (out.failed)
			goto end;
		uint32_t sum = ogg_page_sum(out.at + page, out.size - page);
		for (int i = 0; i < 4; i++)
			out.at[page + 22 + (size_t)i] = (uint8_t)(sum >> (8 * i));
	}
	edit_t const edit = {ogg.from, ogg.to - ogg.from, out.at, out.size};
	ogg_tail_t const tail = {ogg.serial, pages - ogg.pages};
	result = edits_apply(path, &edit, 1, tail.more ? &tail : NULL);
end:
	ogg_free(&ogg);
	free(made.at);
	free(out.at);
	return result;
}

const tag_format_t FORMAT_OGG = {ogg_read, ogg_write};
