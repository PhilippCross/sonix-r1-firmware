#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "file.h"

// ID3v2: at the head of an MP3 or a raw AAC, at the end of a DSF, in a chunk of a WAV or
// an AIFF. What is written is 2.3 or 2.4, as it was; a 2.2 becomes 2.3.

#define FRAMES 600
#define SPACE 4096 // left behind a tag that had to move the music anyway

typedef struct {
	int version; // 3 or 4
	int count;
	struct {
		char id[5];
		uint8_t flags[2];
		uint8_t *data;
		size_t size;
	} frame[FRAMES];
} id3_t;

static const char *const FRAME[TAG_FIELDS] = {"TIT2", "TPE1", "TALB", "TPE2", "", "TCON", "TRCK", "TPOS"};

// The names of 2.2.
static const char OLD[][2][5] = {
	{"TT1", "TIT1"}, {"TT2", "TIT2"}, {"TT3", "TIT3"}, {"TP1", "TPE1"}, {"TP2", "TPE2"}, {"TP3", "TPE3"}, {"TP4", "TPE4"}, {"TAL", "TALB"}, {"TCO", "TCON"}, {"TRK", "TRCK"}, {"TPA", "TPOS"}, {"TYE", "TYER"}, {"TDA", "TDAT"}, {"TIM", "TIME"}, {"TRD", "TRDA"}, {"TCM", "TCOM"}, {"TXT", "TEXT"}, {"TPB", "TPUB"}, {"TEN", "TENC"}, {"TSS", "TSSE"}, {"TCR", "TCOP"}, {"TBP", "TBPM"}, {"TKE", "TKEY"}, {"TLA", "TLAN"}, {"TLE", "TLEN"}, {"TMT", "TMED"}, {"TOA", "TOPE"}, {"TOT", "TOAL"}, {"TOR", "TORY"}, {"TRC", "TSRC"}, {"TXX", "TXXX"}, {"COM", "COMM"}, {"ULT", "USLT"}, {"SLT", "SYLT"}, {"WXX", "WXXX"}, {"TCP", "TCMP"}, {"TS2", "TSO2"}, {"TSA", "TSOA"}, {"TSC", "TSOC"}, {"TSP", "TSOP"}, {"TST", "TSOT"}, {"UFI", "UFID"}, {"POP", "POPM"}, {"CNT", "PCNT"},
};

static size_t safe(const uint8_t *at) { return (size_t)(at[0] & 0x7f) << 21 | (size_t)(at[1] & 0x7f) << 14 | (size_t)(at[2] & 0x7f) << 7 | (size_t)(at[3] & 0x7f); }

static void put_safe(bytes_t *to, size_t value) {
	uint8_t out[4] = {(uint8_t)(value >> 21 & 0x7f), (uint8_t)(value >> 14 & 0x7f), (uint8_t)(value >> 7 & 0x7f), (uint8_t)(value & 0x7f)};
	put(to, out, 4);
}

static void id3_free(id3_t *of) {
	for (int i = 0; of && i < of->count; i++)
		free(of->frame[i].data);
	free(of);
}

static void frame_drop(id3_t *of, int at) {
	free(of->frame[at].data);
	memmove(&of->frame[at], &of->frame[at + 1], (size_t)(of->count - at - 1) * sizeof(of->frame[0]));
	of->count--;
}

// Takes `data` over.
static bool frame_put(id3_t *of, int at, const char *id, uint8_t *data, size_t size) {
	if (!data || of->count == FRAMES) {
		free(data);
		return false;
	}
	memmove(&of->frame[at + 1], &of->frame[at], (size_t)(of->count - at) * sizeof(of->frame[0]));
	memset(&of->frame[at], 0, sizeof(of->frame[at]));
	memcpy(of->frame[at].id, id, 4);
	of->frame[at].data = data;
	of->frame[at].size = size;
	of->count++;
	return true;
}

// The zero that was put after every 0xff is taken out again.
static size_t joined(uint8_t *data, size_t size) {
	size_t out = 0;
	for (size_t i = 0; i < size; i++) {
		data[out++] = data[i];
		if (data[i] == 0xff && i + 1 < size && !data[i + 1])
			i++;
	}
	return out;
}

static bool name_ok(const uint8_t *id, int length) {
	for (int i = 0; i < length; i++)
		if (!((id[i] >= 'A' && id[i] <= 'Z') || (id[i] >= '0' && id[i] <= '9')))
			return false;
	return true;
}

// The picture of a 2.2 tag has its format in three letters.
static uint8_t *old_picture(const uint8_t *data, size_t size, size_t *made) {
	bytes_t out = {0};
	if (size < 6)
		return NULL;
	put(&out, data, 1);
	const char *type = !memcmp(data + 1, "PNG", 3) ? "image/png" : "image/jpeg";
	put(&out, type, strlen(type) + 1);
	put(&out, data + 4, size - 4);
	*made = out.size;
	return out.failed ? NULL : out.at;
}

// `all` is the whole tag, its ten bytes at the head as well; it is written over.
static id3_t *id3_parse(uint8_t *all, size_t length) {
	id3_t *of = calloc(1, sizeof(*of));
	int version = all[3];
	if (!of || version < 2 || version > 4) {
		free(of);
		return NULL;
	}
	of->version = version == 4 ? 4 : 3;
	bool apart = all[5] & 0x80;
	uint8_t *at = all + 10;
	size_t size = length - 10;
	if (apart && version < 4)
		size = joined(at, size);
	if ((all[5] & 0x40) && version > 2 && size >= 4) {
		size_t more = version == 4 ? safe(at) : (size_t)get_be(at, 4) + 4;
		if (more > size)
			more = size;
		at += more;
		size -= more;
	}
	size_t head = version == 2 ? 6 : 10;
	while (size > head && at[0] && name_ok(at, version == 2 ? 3 : 4) && of->count < FRAMES) {
		size_t body = version == 2 ? (size_t)get_be(at + 3, 3) : version == 3 ? (size_t)get_be(at + 4, 4) : safe(at + 4);
		if (version == 4 && body > 127) {
			// iTunes once wrote the plain size there: believed when only that leads to a frame.
			size_t said = (size_t)get_be(at + 4, 4);
			bool leads = head + body == size || (head + body + 4 <= size && (!at[head + body] || name_ok(at + head + body, 4)));
			if (!leads && said <= size - head && (head + said == size || (head + said + 4 <= size && (!at[head + said] || name_ok(at + head + said, 4)))))
				body = said;
		}
		if (body > size - head)
			break;
		char id[5] = "";
		uint8_t *data = NULL;
		size_t made = body;
		const uint8_t *from = at + head;
		if (version == 2) {
			if (!memcmp(at, "PIC", 3)) {
				memcpy(id, "APIC", 5);
				data = old_picture(from, body, &made);
			} else
				for (size_t i = 0; i < sizeof(OLD) / sizeof(OLD[0]); i++)
					if (!memcmp(at, OLD[i][0], 3))
						memcpy(id, OLD[i][1], 5);
		} else
			memcpy(id, at, 4);
		if (id[0] && !data && (data = malloc(body + 1))) {
			memcpy(data, from, body);
			data[body] = 0;
		}
		uint8_t flags[2] = {version > 2 ? at[8] : 0, version > 2 ? at[9] : 0};
		if (data && version == 4 && ((flags[1] & 2) || apart) && !(flags[1] & 0x0c)) {
			made = joined(data, made);
			flags[1] &= (uint8_t)~2;
		}
		if (data && version == 4 && (flags[1] & 1) && !(flags[1] & 0x0c) && made >= 4) { // its length, said once more
			memmove(data, data + 4, made -= 4);
			flags[1] &= (uint8_t)~1;
		}
		if (data && frame_put(of, of->count, id, data, made))
			memcpy(of->frame[of->count - 1].flags, flags, 2);
		at += head + body;
		size -= head + body;
	}
	return of;
}

static void id3_text(const id3_t *of, const char *id, char out[TAG_SIZE]) {
	out[0] = '\0';
	for (int i = 0; i < of->count; i++) {
		const uint8_t *data = of->frame[i].data;
		size_t size = of->frame[i].size;
		if (memcmp(of->frame[i].id, id, 4) || size < 1)
			continue;
		if (data[0] == 1)
			text_utf16(out, data + 1, size - 1, size > 2 && data[1] == 0xfe);
		else if (data[0] == 2)
			text_utf16(out, data + 1, size - 1, true);
		else if (data[0] == 3)
			text_utf8(out, data + 1, size - 1);
		else
			text_plain(out, data + 1, size - 1);
		if (out[0])
			return;
	}
}

// What kind of picture it is: 3 is the front cover.
static int picture_kind(const uint8_t *data, size_t size) {
	size_t at = 1;
	while (at < size && data[at])
		at++;
	return at + 1 < size ? data[at + 1] : 0;
}

static void id3_read(const id3_t *of, tags_t *out) {
	for (int i = 0; i < TAG_FIELDS; i++)
		if (FRAME[i][0] && !out->text[i][0])
			id3_text(of, FRAME[i], out->text[i]);
	if (!out->text[TAG_YEAR][0])
		id3_text(of, "TDRC", out->text[TAG_YEAR]);
	if (!out->text[TAG_YEAR][0])
		id3_text(of, "TYER", out->text[TAG_YEAR]);
	for (int i = 0; i < of->count; i++) {
		size_t size = of->frame[i].size;
		out->picture = out->picture || !memcmp(of->frame[i].id, "APIC", 4);
		// Nothing at all in it: it was too long to be read. A few bytes: there is no word.
		out->words = out->words || ((!memcmp(of->frame[i].id, "USLT", 4) || !memcmp(of->frame[i].id, "SYLT", 4)) && (!size || size > 9));
	}
	char genre[TAG_SIZE];
	memcpy(genre, out->text[TAG_GENRE], TAG_SIZE);
	snprintf(out->text[TAG_GENRE], TAG_SIZE, "%s", genre_name(genre));
}

static uint8_t *text_frame(const id3_t *of, const char *text, size_t *size) {
	bytes_t out = {0};
	if (text_ascii(text)) {
		put(&out, "", 1);
		put(&out, text, strlen(text));
	} else if (of->version == 4) {
		put(&out, "\3", 1);
		put(&out, text, strlen(text));
	} else {
		put(&out, "\1\xff\xfe", 3);
		for (uint32_t code; (code = text_next(&text));) {
			if (code >= 0x10000) {
				put_le(&out, 0xd800 + ((code - 0x10000) >> 10), 2);
				code = 0xdc00 + ((code - 0x10000) & 0x3ff);
			}
			put_le(&out, code, 2);
		}
	}
	*size = out.size;
	if (out.failed) {
		free(out.at);
		return NULL;
	}
	return out.at;
}

static bool text_set(id3_t *of, const char *id, const char *text) {
	int where = -1;
	for (int i = 0; i < of->count;)
		if (!memcmp(of->frame[i].id, id, 4)) {
			where = where < 0 ? i : where;
			frame_drop(of, i);
		} else
			i++;
	if (!text || !text[0])
		return true;
	size_t size;
	uint8_t *data = text_frame(of, text, &size);
	return frame_put(of, where < 0 ? of->count : where, id, data, size);
}

static bool id3_change(id3_t *of, const tag_change_t *change) {
	bool well = true;
	for (int i = 0; i < TAG_FIELDS; i++) {
		if (!change->text[i])
			continue;
		if (i != TAG_YEAR) {
			well = well && text_set(of, FRAME[i], change->text[i]);
			continue;
		}
		well = well && text_set(of, "TDRC", of->version == 4 ? change->text[i] : NULL) && text_set(of, "TYER", of->version == 3 ? change->text[i] : NULL);
	}
	if (change->picture || change->no_picture)
		for (int i = 0; i < of->count;) {
			int kind = memcmp(of->frame[i].id, "APIC", 4) ? -1 : picture_kind(of->frame[i].data, of->frame[i].size);
			if (kind == 3 || kind == 0)
				frame_drop(of, i);
			else
				i++;
		}
	if (change->picture) {
		int width, height;
		const char *type = picture_type(change->picture, change->picture_size, &width, &height);
		bytes_t out = {0};
		put(&out, "", 1);
		put(&out, type, strlen(type) + 1);
		put(&out, "\3", 2); // the front, and no description
		put(&out, change->picture, change->picture_size);
		if (out.failed)
			free(out.at);
		int at = 0;
		while (at < of->count && memcmp(of->frame[at].id, "APIC", 4))
			at++;
		well = well && !out.failed && frame_put(of, at, "APIC", out.at, out.size);
	}
	return well;
}

// Filled up to `room` when it fits into it, else as long as it is and `space` more.
static bool id3_build(const id3_t *of, size_t room, size_t space, bytes_t *out) {
	size_t all = 10 + space;
	for (int i = 0; i < of->count; i++)
		all += 10 + of->frame[i].size;
	put_room(out, all > room ? all : room);
	put(out, "ID3", 3);
	put_be(out, (uint64_t)of->version, 1);
	put_zeros(out, 6);
	for (int i = 0; i < of->count; i++) {
		put(out, of->frame[i].id, 4);
		if (of->version == 4)
			put_safe(out, of->frame[i].size);
		else
			put_be(out, of->frame[i].size, 4);
		put(out, of->frame[i].flags, 2);
		put(out, of->frame[i].data, of->frame[i].size);
	}
	if (out->size <= room)
		put_zeros(out, room - out->size);
	else
		put_zeros(out, space);
	if (out->failed || out->size - 10 >= 1u << 28)
		return false;
	bytes_t size = {0};
	put_safe(&size, out->size - 10);
	if (!size.failed)
		memcpy(out->at + 6, size.at, 4);
	free(size.at);
	return !size.failed;
}

// The tag that begins at `at`, whole: its length, 0 when there is none.
int64_t id3_length(int fd, int64_t at, int64_t size) {
	uint8_t *head = size - at >= 10 ? file_part(fd, at, 10) : NULL;
	int64_t length = 0;
	if (head && !memcmp(head, "ID3", 3) && head[3] >= 2 && head[3] <= 4 && !((head[6] | head[7] | head[8] | head[9]) & 0x80))
		length = 10 + (int64_t)safe(head + 6) + (head[3] == 4 && (head[5] & 0x10) ? 10 : 0);
	free(head);
	return at + length <= size ? length : size - at;
}

static id3_t *id3_load(int fd, int64_t at, int64_t length) {
	uint8_t *all = length > 10 && length <= PART_MOST ? file_part(fd, at, (size_t)length) : NULL;
	id3_t *of = all ? id3_parse(all, (size_t)length) : NULL;
	free(all);
	return of;
}

#define BIG 32768 // a frame that is no text

// For reading only: without what is in the big frames, a picture as a rule, which would be
// most of the time a page of a whole folder takes.
static id3_t *id3_light(int fd, int64_t at, int64_t length) {
	uint8_t *head = length > 10 ? file_part(fd, at, 10) : NULL;
	int version = head ? head[3] : 0;
	bool simple = head && !(head[5] & 0xc0) && version >= 2;
	bytes_t some = {0};
	put(&some, head, head ? 10 : 0);
	free(head);
	int const name = version == 2 ? 6 : 10;
	for (int64_t i = 10; simple && i + name < length;) {
		uint8_t *frame = file_part(fd, at + i, (size_t)name);
		if (!frame || !name_ok(frame, version == 2 ? 3 : 4)) {
			free(frame);
			break;
		}
		size_t size = version == 2 ? (size_t)get_be(frame + 3, 3) : version == 3 ? (size_t)get_be(frame + 4, 4) : safe(frame + 4);
		if (version == 4 && size > 127 && i + name + (int64_t)size + 4 <= length) { // or was that the plain size?
			uint8_t *next = file_part(fd, at + i + name + (int64_t)size, 4);
			simple = next && (!next[0] || name_ok(next, 4));
			free(next);
		}
		if (size > BIG)
			memset(frame + (version == 2 ? 3 : 4), 0, version == 2 ? 3 : 4);
		put(&some, frame, (size_t)name);
		free(frame);
		uint8_t *data = size <= BIG && i + name + (int64_t)size <= length ? file_part(fd, at + i + name, size) : NULL;
		put(&some, data, data ? size : 0);
		if (size <= BIG && !data)
			simple = false;
		free(data);
		i += name + (int64_t)size;
	}
	put_zeros(&some, 16); // the last of them may be one of the big ones, and then it is only its head
	id3_t *of = simple && !some.failed ? id3_parse(some.at, some.size) : id3_load(fd, at, length);
	free(some.at);
	return of;
}

// What is to be there instead of the tag of `length` at `at`. NULL: it cannot be.
static tag_result_t id3_made(int fd, int64_t at, int64_t length, size_t space, const tag_change_t *change, bytes_t *out) {
	id3_t *of = length ? id3_load(fd, at, length) : calloc(1, sizeof(*of));
	if (!of)
		return TAG_DAMAGED;
	if (!length)
		of->version = 3;
	bool well = id3_change(of, change) && id3_build(of, (size_t)length, space, out);
	id3_free(of);
	return well ? TAG_OK : TAG_DAMAGED;
}

// ---------------------------------------------------------------------------
// the short tag at the very end: 30 letters a field
// ---------------------------------------------------------------------------

static const struct {
	int field, at, size;
} SHORT[] = {{TAG_TITLE, 3, 30}, {TAG_ARTIST, 33, 30}, {TAG_ALBUM, 63, 30}, {TAG_YEAR, 93, 4}};

void short_read(int fd, int64_t size, tags_t *out) {
	uint8_t *tag = size > 128 ? file_part(fd, size - 128, 128) : NULL;
	if (tag && !memcmp(tag, "TAG", 3)) {
		for (size_t i = 0; i < sizeof(SHORT) / sizeof(SHORT[0]); i++)
			if (!out->text[SHORT[i].field][0])
				text_plain(out->text[SHORT[i].field], tag + SHORT[i].at, (size_t)SHORT[i].size);
		if (!out->text[TAG_GENRE][0] && tag[127] < GENRES_COUNT)
			snprintf(out->text[TAG_GENRE], TAG_SIZE, "%s", GENRES[tag[127]]);
		if (!out->text[TAG_TRACK][0] && !tag[125] && tag[126])
			snprintf(out->text[TAG_TRACK], TAG_SIZE, "%d", tag[126]);
	}
	free(tag);
}

// The same, with what changed; Russian the way every player reads it there. False: none.
bool short_change(int fd, int64_t size, const tag_change_t *change, uint8_t out[128]) {
	uint8_t *tag = size > 128 ? file_part(fd, size - 128, 128) : NULL;
	bool any = tag && !memcmp(tag, "TAG", 3);
	if (any)
		memcpy(out, tag, 128);
	free(tag);
	for (size_t i = 0; any && i < sizeof(SHORT) / sizeof(SHORT[0]); i++) {
		const char *text = change->text[SHORT[i].field];
		if (!text)
			continue;
		memset(out + SHORT[i].at, 0, (size_t)SHORT[i].size);
		uint32_t code;
		for (int k = 0; k < SHORT[i].size && (code = text_next(&text)); k++)
			out[SHORT[i].at + k] = (uint8_t)(code < 0x80 ? code : code >= 0x410 && code < 0x450 ? code - 0x410 + 0xc0 : code == 0x401 ? 0xa8 : code == 0x451 ? 0xb8 : code >= 0xc0 && code < 0x100 ? code : '?');
	}
	if (any && change->text[TAG_TRACK]) {
		out[125] = 0;
		out[126] = (uint8_t)atoi(change->text[TAG_TRACK]);
	}
	if (any && change->text[TAG_GENRE]) {
		out[127] = 255;
		for (int i = 0; i < GENRES_COUNT; i++)
			if (!strcmp(GENRES[i], change->text[TAG_GENRE]))
				out[127] = (uint8_t)i;
	}
	return any;
}

// ---------------------------------------------------------------------------
// MP3 and raw AAC
// ---------------------------------------------------------------------------

static bool mp3_read(int fd, int64_t size, tags_t *out) {
	int64_t length = id3_length(fd, 0, size);
	id3_t *of = length ? id3_light(fd, 0, length) : NULL;
	if (of)
		id3_read(of, out);
	id3_free(of);
	short_read(fd, size, out);
	return true;
}

static tag_result_t mp3_write(int fd, int64_t size, const char *path, const tag_change_t *change) {
	int64_t length = id3_length(fd, 0, size);
	bytes_t out = {0};
	uint8_t end[128];
	tag_result_t result = id3_made(fd, 0, length, SPACE, change, &out);
	if (result == TAG_OK) {
		edit_t edits[2] = {{0, length, out.at, out.size}, {size - 128, 128, end, 128}};
		result = edits_apply(path, edits, short_change(fd, size, change, end) ? 2 : 1, NULL);
	}
	free(out.at);
	return result;
}

const tag_format_t FORMAT_MP3 = {mp3_read, mp3_write};

// ---------------------------------------------------------------------------
// DSF: the tag is the last thing in the file, and its head says where
// ---------------------------------------------------------------------------

static int64_t dsf_tag(int fd, int64_t size) {
	uint8_t *head = size > 28 ? file_part(fd, 0, 28) : NULL;
	int64_t at = head && !memcmp(head, "DSD ", 4) ? (int64_t)get_le(head + 20, 8) : -1;
	free(head);
	return at > size ? -1 : at;
}

static bool dsf_read(int fd, int64_t size, tags_t *out) {
	int64_t at = dsf_tag(fd, size), length = at > 0 ? id3_length(fd, at, size) : 0;
	id3_t *of = length ? id3_light(fd, at, length) : NULL;
	if (of)
		id3_read(of, out);
	id3_free(of);
	return at >= 0;
}

static tag_result_t dsf_write(int fd, int64_t size, const char *path, const tag_change_t *change) {
	int64_t at = dsf_tag(fd, size);
	if (at < 0)
		return TAG_DAMAGED;
	if (!at)
		at = size;
	bytes_t out = {0}, head = {0};
	tag_result_t result = id3_made(fd, at, id3_length(fd, at, size), 0, change, &out);
	put_le(&head, (uint64_t)(at + (int64_t)out.size), 8);
	put_le(&head, (uint64_t)at, 8);
	if (result == TAG_OK && !head.failed) {
		edit_t const edits[2] = {{12, 16, head.at, 16}, {at, size - at, out.at, out.size}};
		result = edits_apply(path, edits, 2, NULL);
	}
	free(head.at);
	free(out.at);
	return result;
}

const tag_format_t FORMAT_DSF = {dsf_read, dsf_write};

// ---------------------------------------------------------------------------
// WAV and AIFF: a chunk among the others
// ---------------------------------------------------------------------------

typedef struct {
	int64_t at;
	size_t size;
	uint8_t *all; // what is in the list "INFO" of a WAV, for free()
} info_t;

static int info_next(const info_t *info, size_t *at, size_t *size) { // the field, -1: another one, -2: the end
	static const char ID[TAG_FIELDS][5] = {"INAM", "IART", "IPRD", "", "ICRD", "IGNR", "ITRK", ""};
	if (!info->all || info->size < 8 || *at > info->size - 8)
		return -2;
	*size = (size_t)get_le(info->all + *at + 4, 4);
	if (*size > info->size - 8 - *at)
		return -2;
	int field = -1;
	for (int i = 0; i < TAG_FIELDS; i++)
		if (ID[i][0] && !memcmp(info->all + *at, ID[i], 4))
			field = i;
	*at += 8;
	return field;
}

static void info_read(const info_t *info, tags_t *out) {
	size_t size;
	int field;
	for (size_t at = 0; (field = info_next(info, &at, &size)) != -2; at += size + (size & 1))
		if (field >= 0 && !out->text[field][0])
			text_plain(out->text[field], info->all + at, size);
}

// The new text where the old one was; nothing when it does not fit there.
static void info_change(info_t *info, const tag_change_t *change) {
	size_t size;
	int field;
	for (size_t at = 0; (field = info_next(info, &at, &size)) != -2; at += size + (size & 1))
		if (field >= 0 && change->text[field]) {
			memset(info->all + at, 0, size);
			if (strlen(change->text[field]) <= size)
				memcpy(info->all + at, change->text[field], strlen(change->text[field]));
		}
}

// Where the chunk with the tag is, its eight bytes and all, or -1; and where the last
// chunk ends. False when it does not hold together.
static bool chunks(int fd, int64_t size, bool big, int64_t *at, int64_t *length, int64_t *end, info_t *info) {
	*at = -1;
	*info = (info_t){0};
	*length = 0;
	int64_t i = 12;
	while (i + 8 <= size) {
		uint8_t *head = file_part(fd, i, 12 <= size - i ? 12 : 8);
		if (!head)
			return false;
		int64_t body = (int64_t)(big ? get_be(head + 4, 4) : get_le(head + 4, 4));
		bool tag = !memcmp(head, "id3 ", 4) || !memcmp(head, "ID3 ", 4);
		if (!memcmp(head, "LIST", 4) && size - i >= 12 && !memcmp(head + 8, "INFO", 4) && body > 4 && body < 65536 && !info->all) {
			info->at = i + 12;
			info->size = (size_t)body - 4;
			info->all = file_part(fd, info->at, info->size);
		}
		free(head);
		int64_t whole = 8 + body + (body & 1);
		if (tag && *at < 0) {
			*at = i;
			*length = whole > size - i ? size - i : whole;
		}
		if (whole > size - i) { // the sound of a file that was cut short, or not told its size
			i = size;
			break;
		}
		i += whole;
	}
	*end = i > size ? size : i;
	return true;
}

static bool chunk_read(int fd, int64_t size, tags_t *out, bool big) {
	int64_t at, length, end;
	info_t info;
	bool well = chunks(fd, size, big, &at, &length, &end, &info);
	id3_t *of = well && at >= 0 && length > 18 ? id3_light(fd, at + 8, id3_length(fd, at + 8, at + length)) : NULL;
	if (of)
		id3_read(of, out);
	id3_free(of);
	info_read(&info, out);
	free(info.all);
	return well;
}

static tag_result_t chunk_write(int fd, int64_t size, const char *path, const tag_change_t *change, bool big) {
	int64_t at, length, end;
	info_t info;
	bytes_t tag = {0}, chunk = {0}, head = {0};
	tag_result_t result = TAG_DAMAGED;
	if (!chunks(fd, size, big, &at, &length, &end, &info))
		goto end;
	bool had = at >= 0;
	// Behind the last chunk when there was none, on an even place.
	if (!had) {
		at = end;
		length = size - end;
		if (at & 1)
			put_zeros(&chunk, 1);
	}
	int64_t old = had && length > 18 ? id3_length(fd, at + 8, at + length) : 0;
	result = id3_made(fd, at + 8, old, had && at + length < size ? SPACE : 0, change, &tag);
	if (result != TAG_OK)
		goto end;
	if (tag.size & 1)
		put_zeros(&tag, 1);
	put(&chunk, big ? "ID3 " : "id3 ", 4);
	(big ? put_be : put_le)(&chunk, tag.size, 4);
	put(&chunk, tag.at, tag.size);
	(big ? put_be : put_le)(&head, (uint64_t)(size - length + (int64_t)chunk.size - 8), 4);
	result = TAG_DAMAGED;
	if (tag.failed || chunk.failed || head.failed || size + (int64_t)chunk.size > UINT32_MAX)
		goto end;
	edit_t edits[3] = {{4, 4, head.at, 4}};
	int count = 1;
	bool before = info.all && info.at < at;
	info_change(&info, change);
	if (before)
		edits[count++] = (edit_t){info.at, (int64_t)info.size, info.all, info.size};
	edits[count++] = (edit_t){at, length, chunk.at, chunk.size};
	if (info.all && !before)
		edits[count++] = (edit_t){info.at, (int64_t)info.size, info.all, info.size};
	result = edits_apply(path, edits, count, NULL);
end:
	free(info.all);
	free(tag.at);
	free(chunk.at);
	free(head.at);
	return result;
}

static bool wav_read(int fd, int64_t size, tags_t *out) { return chunk_read(fd, size, out, false); }
static bool aiff_read(int fd, int64_t size, tags_t *out) { return chunk_read(fd, size, out, true); }
static tag_result_t wav_write(int fd, int64_t size, const char *path, const tag_change_t *change) { return chunk_write(fd, size, path, change, false); }
static tag_result_t aiff_write(int fd, int64_t size, const char *path, const tag_change_t *change) { return chunk_write(fd, size, path, change, true); }

const tag_format_t FORMAT_WAV = {wav_read, wav_write}, FORMAT_AIFF = {aiff_read, aiff_write};
