#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "file.h"

// The genres an old tag has a number for.
const char *const GENRES[] = {
	"Blues", "Classic Rock", "Country", "Dance", "Disco", "Funk", "Grunge", "Hip-Hop", "Jazz", "Metal",
	"New Age", "Oldies", "Other", "Pop", "R&B", "Rap", "Reggae", "Rock", "Techno", "Industrial", "Alternative",
	"Ska", "Death Metal", "Pranks", "Soundtrack", "Euro-Techno", "Ambient", "Trip-Hop", "Vocal", "Jazz+Funk",
	"Fusion", "Trance", "Classical", "Instrumental", "Acid", "House", "Game", "Sound Clip", "Gospel", "Noise",
	"AlternRock", "Bass", "Soul", "Punk", "Space", "Meditative", "Instrumental Pop", "Instrumental Rock",
	"Ethnic", "Gothic", "Darkwave", "Techno-Industrial", "Electronic", "Pop-Folk", "Eurodance", "Dream",
	"Southern Rock", "Comedy", "Cult", "Gangsta", "Top 40", "Christian Rap", "Pop/Funk", "Jungle",
	"Native American", "Cabaret", "New Wave", "Psychedelic", "Rave", "Showtunes", "Trailer", "Lo-Fi", "Tribal",
	"Acid Punk", "Acid Jazz", "Polka", "Retro", "Musical", "Rock & Roll", "Hard Rock", "Folk", "Folk-Rock",
	"National Folk", "Swing", "Fast Fusion", "Bebop", "Latin", "Revival", "Celtic", "Bluegrass", "Avantgarde",
	"Gothic Rock", "Progressive Rock", "Psychedelic Rock", "Symphonic Rock", "Slow Rock", "Big Band", "Chorus",
	"Easy Listening", "Acoustic", "Humour", "Speech", "Chanson", "Opera", "Chamber Music", "Sonata", "Symphony",
	"Booty Bass", "Primus", "Porn Groove", "Satire", "Slow Jam", "Club", "Tango", "Samba", "Folklore", "Ballad",
	"Power Ballad", "Rhythmic Soul", "Freestyle", "Duet", "Punk Rock", "Drum Solo", "A Cappella", "Euro-House",
	"Dance Hall", "Goa", "Drum & Bass", "Club-House", "Hardcore", "Terror", "Indie", "BritPop", "Negerpunk",
	"Polsk Punk", "Beat", "Christian Gangsta Rap", "Heavy Metal", "Black Metal", "Crossover",
	"Contemporary Christian", "Christian Rock", "Merengue", "Salsa", "Thrash Metal", "Anime", "JPop",
	"Synthpop", "Abstract", "Art Rock", "Baroque", "Bhangra", "Big Beat", "Breakbeat", "Chillout", "Downtempo",
	"Dub", "EBM", "Eclectic", "Electro", "Electroclash", "Emo", "Experimental", "Garage", "Global", "IDM",
	"Illbient", "Industro-Goth", "Jam Band", "Krautrock", "Leftfield", "Lounge", "Math Rock", "New Romantic",
	"Nu-Breakz", "Post-Punk", "Post-Rock", "Psytrance", "Shoegaze", "Space Rock", "Trop Rock", "World Music",
	"Neoclassical", "Audiobook", "Audio Theatre", "Neue Deutsche Welle", "Podcast", "Indie Rock", "G-Funk",
	"Dubstep", "Garage Rock", "Psybient",
};
const int GENRES_COUNT = (int)(sizeof(GENRES) / sizeof(GENRES[0]));

const char *genre_name(const char *text) {
	static char kept[TAG_SIZE];
	const char *at = text[0] == '(' ? text + 1 : text;
	char *end;
	long number = at[0] >= '0' && at[0] <= '9' ? strtol(at, &end, 10) : -1;
	if (number < 0 || (text[0] == '(' ? *end != ')' : *end != '\0'))
		return text;
	if (text[0] == '(' && end[1] && end[1] != '(') {
		snprintf(kept, sizeof(kept), "%s", end + 1);
		return kept;
	}
	return number < GENRES_COUNT ? GENRES[number] : text;
}

const char *const COMMENT_NAMES[TAG_FIELDS][FIELD_NAMES] = {
	[TAG_TITLE] = {"TITLE"},
	[TAG_ARTIST] = {"ARTIST"},
	[TAG_ALBUM] = {"ALBUM"},
	[TAG_ALBUM_ARTIST] = {"ALBUMARTIST", "ALBUM ARTIST", "ALBUM_ARTIST"},
	[TAG_YEAR] = {"DATE", "YEAR"},
	[TAG_GENRE] = {"GENRE"},
	[TAG_TRACK] = {"TRACKNUMBER", "TRACK"},
	[TAG_DISC] = {"DISCNUMBER", "DISC"},
};

const char *const APE_NAMES[TAG_FIELDS][FIELD_NAMES] = {
	[TAG_TITLE] = {"Title"},
	[TAG_ARTIST] = {"Artist"},
	[TAG_ALBUM] = {"Album"},
	[TAG_ALBUM_ARTIST] = {"Album Artist", "AlbumArtist", "Album_Artist"},
	[TAG_YEAR] = {"Year", "Date"},
	[TAG_GENRE] = {"Genre"},
	[TAG_TRACK] = {"Track", "TrackNumber"},
	[TAG_DISC] = {"Disc", "DiscNumber"},
};

int field_of(const char *const names[TAG_FIELDS][FIELD_NAMES], const char *name, size_t length) {
	for (int i = 0; i < TAG_FIELDS; i++)
		for (int k = 0; k < FIELD_NAMES && names[i][k]; k++)
			if (strlen(names[i][k]) == length && !strncasecmp(names[i][k], name, length))
				return i;
	return -1;
}

// ---------------------------------------------------------------------------
// letters
// ---------------------------------------------------------------------------

static bool letter_put(char *out, size_t *at, uint32_t code) {
	char text[4];
	int n = code < 0x80 ? 1 : code < 0x800 ? 2 : code < 0x10000 ? 3 : 4;
	if (*at + (size_t)n >= TAG_SIZE)
		return false;
	if (n == 1)
		text[0] = (char)code;
	else {
		for (int i = n; i-- > 1; code >>= 6)
			text[i] = (char)(0x80 | (code & 0x3f));
		text[0] = (char)((n == 2 ? 0xc0 : n == 3 ? 0xe0 : 0xf0) | code);
	}
	memcpy(out + *at, text, (size_t)n);
	*at += (size_t)n;
	out[*at] = '\0';
	return true;
}

uint32_t text_next(const char **text) {
	const uint8_t *at = (const uint8_t *)*text;
	if (!at[0])
		return 0;
	int n = at[0] < 0x80 ? 1 : (at[0] & 0xe0) == 0xc0 ? 2 : (at[0] & 0xf0) == 0xe0 ? 3 : (at[0] & 0xf8) == 0xf0 ? 4 : 1;
	uint32_t code = n == 1 ? at[0] : at[0] & (0x7fu >> n);
	for (int i = 1; i < n; i++) {
		if ((at[i] & 0xc0) != 0x80) {
			*text += i;
			return 0xfffd;
		}
		code = code << 6 | (at[i] & 0x3f);
	}
	*text += n;
	return code;
}

// As the player looks for them (metadata.c).
bool words_name(const char *name, size_t length) {
	static const char *const NAMES[] = {"LYRICS", "UNSYNCEDLYRICS", "UNSYNCED LYRICS", "SYNCEDLYRICS"};
	for (size_t i = 0; i < sizeof(NAMES) / sizeof(NAMES[0]); i++)
		if (strlen(NAMES[i]) == length && !strncasecmp(NAMES[i], name, length))
			return true;
	return false;
}

bool text_ascii(const char *text) {
	for (; *text; text++)
		if ((unsigned char)*text >= 0x80)
			return false;
	return true;
}

// Several values, a zero between them, are shown as the player's own lists take them.
static bool between(char *out, size_t *at) { return letter_put(out, at, ';') && letter_put(out, at, ' '); }

void text_utf8(char out[TAG_SIZE], const uint8_t *data, size_t size) {
	size_t at = 0;
	out[0] = '\0';
	while (size && !data[size - 1])
		size--;
	if (size >= 3 && !memcmp(data, "\xef\xbb\xbf", 3))
		data += 3, size -= 3;
	for (size_t i = 0; i < size;) {
		if (!data[i]) {
			if (!between(out, &at))
				return;
			i++;
			continue;
		}
		size_t n = data[i] < 0x80 ? 1 : (data[i] & 0xe0) == 0xc0 ? 2 : (data[i] & 0xf0) == 0xe0 ? 3 : (data[i] & 0xf8) == 0xf0 ? 4 : 1;
		if (i + n > size || at + n >= TAG_SIZE)
			return;
		memcpy(out + at, data + i, n);
		out[at += n] = '\0';
		i += n;
	}
}

void text_utf16(char out[TAG_SIZE], const uint8_t *data, size_t size, bool big) {
	size_t at = 0;
	out[0] = '\0';
	while (size >= 2 && !data[size - 1] && !data[size - 2])
		size -= 2;
	for (size_t i = 0; i + 1 < size; i += 2) {
		uint32_t code = big ? (uint32_t)(data[i] << 8 | data[i + 1]) : (uint32_t)(data[i + 1] << 8 | data[i]);
		if (code == 0xfeff)
			continue;
		if (code == 0xfffe) { // the other way round than it was said
			big = !big;
			continue;
		}
		if (!code) {
			if (!between(out, &at))
				return;
			continue;
		}
		if (code >= 0xd800 && code < 0xdc00 && i + 3 < size) {
			uint32_t low = big ? (uint32_t)(data[i + 2] << 8 | data[i + 3]) : (uint32_t)(data[i + 3] << 8 | data[i + 2]);
			if (low >= 0xdc00 && low < 0xe000) {
				code = 0x10000 + ((code - 0xd800) << 10) + (low - 0xdc00);
				i += 2;
			}
		}
		if (!letter_put(out, &at, code))
			return;
	}
}

// --- a field that says Latin-1, or nothing: what the player makes of it (metadata.c)

static bool is_utf8(const uint8_t *data, size_t size) {
	bool wide = false;
	for (size_t i = 0; i < size;) {
		size_t n = data[i] < 0x80 ? 1 : data[i] >= 0xc2 && data[i] <= 0xdf ? 2 : data[i] >= 0xe0 && data[i] <= 0xef ? 3 : data[i] >= 0xf0 && data[i] <= 0xf4 ? 4 : 0;
		if (!n || i + n > size)
			return false;
		wide = wide || n > 1;
		for (size_t k = 1; k < n; k++)
			if ((data[i + k] & 0xc0) != 0x80)
				return false;
		i += n;
	}
	return wide;
}

static bool cyrillic(uint8_t c) { return c >= 0xc0 || c == 0xa8 || c == 0xb8; }
static bool plain(uint8_t c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'); }

// A word of high bytes only, with no plain letter at either end of it.
static bool is_1251(const uint8_t *data, size_t size) {
	for (size_t i = 0; i < size; i++) {
		size_t from = i;
		while (i < size && cyrillic(data[i]))
			i++;
		if (i - from >= 2 && (!from || !plain(data[from - 1])) && (i == size || !plain(data[i])))
			return true;
	}
	return false;
}

static uint32_t of_1251(uint8_t c) {
	static const uint16_t HIGH[64] = {
		0x0402, 0x0403, 0x201A, 0x0453, 0x201E, 0x2026, 0x2020, 0x2021, 0x20AC, 0x2030, 0x0409, 0x2039, 0x040A, 0x040C, 0x040B, 0x040F,
		0x0452, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x0098, 0x2122, 0x0459, 0x203A, 0x045A, 0x045C, 0x045B, 0x045F,
		0x00A0, 0x040E, 0x045E, 0x0408, 0x00A4, 0x0490, 0x00A6, 0x00A7, 0x0401, 0x00A9, 0x0404, 0x00AB, 0x00AC, 0x00AD, 0x00AE, 0x0407,
		0x00B0, 0x00B1, 0x0406, 0x0456, 0x0491, 0x00B5, 0x00B6, 0x00B7, 0x0451, 0x2116, 0x0454, 0x00BB, 0x0458, 0x0405, 0x0455, 0x0457,
	};
	return c < 0x80 ? c : c < 0xc0 ? HIGH[c - 0x80] : 0x0410u + (c - 0xc0u);
}

void text_plain(char out[TAG_SIZE], const uint8_t *data, size_t size) {
	size_t at = 0, end = 0;
	out[0] = '\0';
	while (end < size && data[end])
		end++;
	if (is_utf8(data, end)) {
		text_utf8(out, data, end);
		return;
	}
	bool russian = is_1251(data, end);
	for (size_t i = 0; i < end; i++)
		if (!letter_put(out, &at, russian ? of_1251(data[i]) : data[i]))
			return;
	while (at && out[at - 1] == ' ') // an old tag is filled up with them
		out[--at] = '\0';
}

bool text_repair(char out[TAG_SIZE], const char *text) {
	// Windows-1252, where it is not Latin-1: 0x80 to 0x9f.
	static const uint16_t HIGH[32] = {
		0x20AC, 0x81, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x8D, 0x017D, 0x8F,
		0x90, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x9D, 0x017E, 0x0178,
	};
	uint8_t bytes[TAG_SIZE];
	size_t size = 0;
	for (uint32_t code; (code = text_next(&text)) && size < sizeof(bytes);) {
		for (int i = 0; code >= 0x100 && i < 32; i++)
			if (HIGH[i] == code)
				code = 0x80u + (uint32_t)i;
		if (code >= 0x100)
			return false; // no Latin of that time has it
		bytes[size++] = (uint8_t)code;
	}
	if (!is_utf8(bytes, size) && !is_1251(bytes, size))
		return false;
	text_plain(out, bytes, size);
	return true;
}

// ---------------------------------------------------------------------------
// pictures
// ---------------------------------------------------------------------------

const char *picture_type(const uint8_t *data, size_t size, int *width, int *height) {
	*width = *height = 0;
	if (size > 24 && !memcmp(data, "\x89PNG\r\n\x1a\n", 8)) {
		*width = (int)get_be(data + 16, 4);
		*height = (int)get_be(data + 20, 4);
		return "image/png";
	}
	if (size < 4 || data[0] != 0xff || data[1] != 0xd8 || data[2] != 0xff)
		return NULL;
	for (size_t at = 2; at + 9 < size && data[at] == 0xff;) {
		uint8_t mark = data[at + 1];
		if (mark == 0xff) {
			at++;
			continue;
		}
		if (mark >= 0xc0 && mark <= 0xcf && mark != 0xc4 && mark != 0xc8 && mark != 0xcc) {
			*height = (int)get_be(data + at + 5, 2);
			*width = (int)get_be(data + at + 7, 2);
			break;
		}
		at += 2 + (size_t)get_be(data + at + 2, 2);
	}
	return "image/jpeg";
}
