#ifndef TAGS_FILE_H
#define TAGS_FILE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The tags of one file, read and written: FLAC, MP3 and AAC, MP4 and ALAC, Ogg Vorbis and
// Opus, APE and WavPack, WAV, AIFF and DSF. What is not asked to change stays as it was,
// byte for byte: other fields, other pictures, and the sound.

enum { TAG_TITLE, TAG_ARTIST, TAG_ALBUM, TAG_ALBUM_ARTIST, TAG_YEAR, TAG_GENRE, TAG_TRACK, TAG_DISC, TAG_FIELDS };
#define TAG_SIZE 512

typedef struct {
	char text[TAG_FIELDS][TAG_SIZE]; // "" for what the file does not say
	bool picture;					 // there is one inside
	bool words;						 // those of the song are
} tags_t;

typedef struct {
	const char *text[TAG_FIELDS]; // NULL: left as it is; "": taken out
	const uint8_t *picture;		  // the front cover, JPEG or PNG; NULL: left as it is
	size_t picture_size;
	bool no_picture; // the cover is taken out
} tag_change_t;

typedef enum {
	TAG_OK,
	TAG_UNKNOWN,	 // not a format this can write
	TAG_DAMAGED,	 // the file does not hold together where its tags are
	TAG_NO_SPACE,	 // no room on the card for a copy
	TAG_NOT_WRITTEN, // the card did not take it; the file is what it was
} tag_result_t;

bool tags_read(const char *path, tags_t *out);
int music_seconds(const char *path); // how long it is; 0 when the file does not say (length.c)
tag_result_t tags_write(const char *path, const tag_change_t *change);

// Whether the name is one of a format that is written here.
bool tags_known(const char *name);

// "image/jpeg" or "image/png", NULL for anything else; and how large it is, 0 when that
// is not found out.
const char *picture_type(const uint8_t *data, size_t size, int *width, int *height);

// ---------------------------------------------------------------------------
// for the formats
// ---------------------------------------------------------------------------

// Bytes put together. One failed allocation, and `failed` says so to the end.
typedef struct {
	uint8_t *at;
	size_t size, room;
	bool failed;
} bytes_t;
void put(bytes_t *to, const void *data, size_t size);
void put_zeros(bytes_t *to, size_t size);
void put_room(bytes_t *to, size_t size); // for as much more, at once
void put_be(bytes_t *to, uint64_t value, int size);
void put_le(bytes_t *to, uint64_t value, int size);
uint64_t get_be(const uint8_t *at, int size);
uint64_t get_le(const uint8_t *at, int size);

// `size` bytes of the file from `at`, for free(); NULL when they are not all there.
uint8_t *file_part(int fd, int64_t at, size_t size);
#define PART_MOST (10 * 1024 * 1024) // of what is held in memory at once

// In place of `old` bytes from `at` come these. In the order of their places.
typedef struct {
	int64_t at, old;
	const uint8_t *bytes;
	size_t size;
} edit_t;

// The pages of an Ogg stream after the last edit, counted anew.
typedef struct {
	uint32_t serial;
	int32_t more; // than there were
} ogg_tail_t;

uint32_t ogg_page_sum(uint8_t *page, size_t size);

// Either the file has all of the edits afterwards, or none of them, whatever happens in
// between: what fits where it was is written there, with what was there kept aside until
// it is done; for anything else there is a new file, which takes the place of the old.
tag_result_t edits_apply(const char *path, const edit_t *edits, int count, const ogg_tail_t *tail);

// First of all in every run: what the last one was stopped in the middle of is undone.
void edits_recover(void);

// Text as files have it, to UTF-8 and back.
void text_plain(char out[TAG_SIZE], const uint8_t *data, size_t size); // says nothing of what it is, or lies: Latin-1, Windows-1251 or UTF-8
void text_utf16(char out[TAG_SIZE], const uint8_t *data, size_t size, bool big);
void text_utf8(char out[TAG_SIZE], const uint8_t *data, size_t size);
// Russian that was once read as Latin and written down like that, in Unicode: "Ïàðóñà",
// "ÐŸÐ°Ñ€ÑƒÑ\u0081Ð°". False when it is nothing of the kind.
bool text_repair(char out[TAG_SIZE], const char *text);
uint32_t text_next(const char **text); // the next letter, 0 at the end
bool text_ascii(const char *text);

bool words_name(const char *name, size_t length); // whether a comment or an item of this name holds the words of the song

extern const char *const GENRES[];
extern const int GENRES_COUNT;
const char *genre_name(const char *text); // of "17", "(17)" or "(17)Rock"

// What Vorbis comments and APE tags call the field, the first one for writing.
#define FIELD_NAMES 4
extern const char *const COMMENT_NAMES[TAG_FIELDS][FIELD_NAMES];
extern const char *const APE_NAMES[TAG_FIELDS][FIELD_NAMES];
int field_of(const char *const names[TAG_FIELDS][FIELD_NAMES], const char *name, size_t length); // -1: none of them

// The Vorbis comments of FLAC and Ogg. In FLAC the pictures are apart from them.
bool comments_read(const uint8_t *data, size_t size, tags_t *out);
bool comments_change(const uint8_t *data, size_t size, const tag_change_t *change, bool pictures, bytes_t *out);
bool picture_block(const tag_change_t *change, bytes_t *out);

// The tag of 128 bytes at the very end of an MP3 or an APE.
void short_read(int fd, int64_t size, tags_t *out);
bool short_change(int fd, int64_t size, const tag_change_t *change, uint8_t out[128]);
int64_t id3_length(int fd, int64_t at, int64_t size); // 0: none begins there

typedef struct {
	bool (*read)(int fd, int64_t size, tags_t *out);
	tag_result_t (*write)(int fd, int64_t size, const char *path, const tag_change_t *change);
} tag_format_t;
extern const tag_format_t FORMAT_MP3, FORMAT_DSF, FORMAT_WAV, FORMAT_AIFF, FORMAT_FLAC, FORMAT_OGG, FORMAT_MP4, FORMAT_APE;

#endif
