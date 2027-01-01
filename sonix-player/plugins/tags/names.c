#include "names.h"

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "file.h"

const char *file_name(const char *path) {
	const char *slash = strrchr(path, '/');
	return slash ? slash + 1 : path;
}

void folder_of(const char *path, char out[PATH_SIZE]) {
	snprintf(out, PATH_SIZE, "%s", path);
	char *slash = strrchr(out, '/');
	*(slash ? slash : out) = '\0';
}

// The letter alone, small and without its accent; 0 for what is no letter and no figure.
static uint32_t letter(uint32_t code) {
	static const char LATIN[] = "aaaaaaaceeeeiiiidnooooo\0ouuuuypsaaaaaaaceeeeiiiidnooooo\0ouuuuypy"; // 00C0-00FF
	static const char MORE[] = "aaaaaaccccccccddddeeeeeeeeeegggggggghhhhiiiiiiiiiiiijjkkkllllllllllnnnnnnnnnoooooooorrrrrrssssssssttttttuuuuuuuuuuuuwwyyyzzzzzzs"; // 0100-017F
	if (code < 0x80)
		return isalnum((int)code) ? (uint32_t)tolower((int)code) : 0;
	if (code >= 0xc0 && code < 0x100)
		return (uint32_t)LATIN[code - 0xc0];
	if (code >= 0x100 && code < 0x180)
		return (uint32_t)MORE[code - 0x100];
	if (code >= 0x300 && code < 0x370) // an accent by itself
		return 0;
	if (code >= 0x410 && code < 0x430)
		code += 0x20;
	if (code == 0x401 || code == 0x451)
		return 0x435;
	if (code == 0x439)
		return 0x438;
	if (code >= 0x400 && code < 0x410)
		return code + 0x50;
	if (code < 0xc0 || (code >= 0x2000 && code < 0x2e80) || (code >= 0x3000 && code < 0x3040) || code >= 0xff00)
		return 0;
	return code;
}

void name_fold(const char *text, char *out, size_t size) {
	size_t at = 0;
	int deep = 0;
	uint32_t code;
	const char *from = text;
	while ((code = text_next(&text))) {
		if (code == '(' || code == '[')
			deep++;
		uint32_t kept = deep ? 0 : letter(code);
		if ((code == ')' || code == ']') && deep)
			deep--;
		if (!kept)
			continue;
		if (at + 4 >= size)
			break;
		if (kept < 0x80)
			out[at++] = (char)kept;
		else if (kept < 0x800) {
			out[at++] = (char)(0xc0 | kept >> 6);
			out[at++] = (char)(0x80 | (kept & 63));
		} else {
			out[at++] = (char)(0xe0 | (kept >> 12 & 15));
			out[at++] = (char)(0x80 | (kept >> 6 & 63));
			out[at++] = (char)(0x80 | (kept & 63));
		}
	}
	out[at] = '\0';
	// A name that is nothing but brackets: "( )", "[Untitled]".
	if (!at && strpbrk(from, "([")) {
		char bare[512];
		snprintf(bare, sizeof(bare), "%s", from);
		for (char *c = bare; *c; c++)
			if (strchr("()[]", *c))
				*c = ' ';
		name_fold(bare, out, size);
	}
}

bool name_same(const char *a, const char *b) {
	char one[256], two[256];
	name_fold(a, one, sizeof(one));
	name_fold(b, two, sizeof(two));
	return one[0] && !strcmp(one, two);
}

int name_order(const char *a, const char *b) {
	while (*a && *b) {
		if (isdigit((unsigned char)*a) && isdigit((unsigned char)*b)) {
			char *after_a, *after_b;
			unsigned long x = strtoul(a, &after_a, 10), y = strtoul(b, &after_b, 10);
			if (x != y)
				return x < y ? -1 : 1;
			a = after_a;
			b = after_b;
			continue;
		}
		int x = tolower((unsigned char)*a), y = tolower((unsigned char)*b);
		if (x != y)
			return x < y ? -1 : 1;
		a++;
		b++;
	}
	return *a ? 1 : *b ? -1 : 0;
}

bool nobody(const char *artist) {
	static const char *const NOBODY[] = {"va", "various", "variousartists", "разныеисполнители", "сборник", "unknown", "unknownartist", "неизвестныиисполнитель", "неизвестен"};
	char name[256];
	name_fold(artist, name, sizeof(name));
	for (size_t i = 0; i < sizeof(NOBODY) / sizeof(NOBODY[0]); i++)
		if (!strcmp(name, NOBODY[i]))
			return true;
	return !name[0];
}

static void part_add(char *out, size_t size, const char *text) {
	size_t at = strlen(out);
	int deep = 0;
	if (at && at + 1 < size)
		out[at++] = ' ';
	for (; *text && at + 1 < size; text++) {
		deep += *text == '(' || *text == '[';
		if (!deep && !(*text == ' ' && at && out[at - 1] == ' '))
			out[at++] = *text;
		deep -= deep && (*text == ')' || *text == ']');
	}
	while (at && (out[at - 1] == ' ' || (out[at - 1] & 0xc0) == 0x80) && at + 1 >= size) // cut in the middle of a letter
		at--;
	while (at && out[at - 1] == ' ')
		at--;
	out[at] = '\0';
}

void words_join(char *out, size_t size, const char *a, const char *b) {
	out[0] = '\0';
	if (!nobody(a))
		part_add(out, size, a);
	part_add(out, size, b);
	if (!out[0])
		snprintf(out, size, "%s", b[0] ? b : a);
}

void address_words(const char *text, char *out, size_t size) {
	size_t at = 0;
	for (; *text && at + 4 < size; text++)
		if (isalnum((unsigned char)*text) || strchr("-_.~", *text))
			out[at++] = *text;
		else
			at += (size_t)snprintf(out + at, size - at, "%%%02X", (unsigned char)*text);
	out[at] = '\0';
}

// ---------------------------------------------------------------------------
// guessing
// ---------------------------------------------------------------------------

static void trimmed(char *out, size_t size, const char *from, size_t length) {
	while (length && (*from == ' ' || *from == '_'))
		from++, length--;
	while (length && (from[length - 1] == ' ' || from[length - 1] == '_'))
		length--;
	snprintf(out, size, "%.*s", (int)length, from);
	if (!strchr(out, ' ')) // "Some_name_like_this"
		for (char *c = out; *c; c++)
			if (*c == '_')
				*c = ' ';
}

static size_t year_at(const char *text) { // the length of a year in figures it begins with
	return (!strncmp(text, "19", 2) || !strncmp(text, "20", 2)) && isdigit((unsigned char)text[2]) && isdigit((unsigned char)text[3]) && !isdigit((unsigned char)text[4]) ? 4 : 0;
}

// "2001 - Album", "Album (2001)", "[2001] Album"
static void album_guess(const char *folder, guess_t *out) {
	char name[256];
	snprintf(name, sizeof(name), "%s", folder);
	const char *from = name;
	size_t skip = strspn(from, "([ ");
	if (year_at(from + skip) && (skip || strchr(" -_.", from[4]))) {
		snprintf(out->year, sizeof(out->year), "%.4s", from + skip);
		from += skip + 4;
		from += strspn(from, " )].-_");
	} else
		for (char *open = name; (open = strpbrk(open, "([")); open++)
			if (year_at(open + 1) && strchr(")]", open[5]) && open[5]) {
				snprintf(out->year, sizeof(out->year), "%.4s", open + 1);
				if (open > name)
					*open = '\0';
				break;
			}
	const char *dash = strstr(from, " - ");
	if (dash) { // "Artist - Album", "Artist - 2001 - Album"
		trimmed(out->artist, sizeof(out->artist), from, (size_t)(dash - from));
		from = dash + 3;
		if (year_at(from) && !strncmp(from + 4, " - ", 3)) {
			snprintf(out->year, sizeof(out->year), "%.4s", from);
			from += 7;
		}
	}
	trimmed(out->album, sizeof(out->album), from, strlen(from));
}

void guess(const char *path, guess_t *out) {
	memset(out, 0, sizeof(*out));
	char folder[PATH_SIZE], name[256];
	folder_of(path, folder);
	if (folder[0]) {
		const char *own = file_name(folder);
		char up[PATH_SIZE];
		folder_of(folder, up);
		if (!strncasecmp(own, "cd", 2) && strlen(own) < 6 && strpbrk(own, "0123456789") && up[0]) { // a disc of an album
			memcpy(folder, up, sizeof(folder));
			own = file_name(folder);
			folder_of(folder, up);
		}
		static const char *const PLAIN[] = {"music", "музыка", "download", "downloads", "загрузки", "mp3", "flac"};
		bool plain = false;
		for (size_t i = 0; i < sizeof(PLAIN) / sizeof(PLAIN[0]); i++)
			plain = plain || !strcasecmp(own, PLAIN[i]) || name_same(own, PLAIN[i]);
		if (!plain) {
			album_guess(own, out);
			const char *above = file_name(up);
			for (size_t i = 0; i < sizeof(PLAIN) / sizeof(PLAIN[0]); i++)
				plain = plain || name_same(above, PLAIN[i]);
			if (!out->artist[0] && !plain)
				snprintf(out->artist, sizeof(out->artist), "%s", above);
		}
	}
	snprintf(name, sizeof(name), "%s", file_name(path));
	char *dot = strrchr(name, '.');
	if (dot)
		*dot = '\0';
	char *from = name;
	size_t figures = strspn(from, "0123456789");
	if (figures && figures <= 3 && from[figures] && strchr(" .-_)", from[figures])) {
		snprintf(out->track, sizeof(out->track), "%d", atoi(from));
		from += figures;
		from += strspn(from, " .-_)");
	} else if (figures && !from[figures] && figures <= 3)
		snprintf(out->track, sizeof(out->track), "%d", atoi(from));
	char *dash = strstr(from, " - ");
	if (dash) {
		char first[256];
		trimmed(first, sizeof(first), from, (size_t)(dash - from));
		from = dash + 3;
		if (strspn(first, "0123456789") == strlen(first)) // "Artist - 03 - Title" has been cut already
			snprintf(out->track, sizeof(out->track), "%d", atoi(first));
		else
			memcpy(out->artist, first, sizeof(out->artist));
		size_t more = strspn(from, "0123456789");
		if (more && more <= 3 && !strncmp(from + more, " - ", 3)) {
			snprintf(out->track, sizeof(out->track), "%d", atoi(from));
			from += more + 3;
		}
	}
	trimmed(out->title, sizeof(out->title), from, strlen(from));
}
