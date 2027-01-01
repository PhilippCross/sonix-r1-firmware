#include "shelf.h"

#include <ctype.h>
#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../sdk/sonix.h"

#define DEEPER 4 // folders inside each other

static film_t films[NOTES];
static int count;

film_t *shelf_at(int i) { return &films[i]; }

film_t *shelf_of(const note_t *note) {
	for (int i = 0; i < count; i++)
		if (films[i].note == note)
			return &films[i];
	return NULL;
}

// ---------------------------------------------------------------------------
// the card
// ---------------------------------------------------------------------------

static bool is_film(const char *name) {
	static const char *const ENDINGS[] = {".mp4", ".m4v", ".mov", ".mkv", ".avi", ".mpg", ".mpeg", ".ts"};
	const char *dot = strrchr(name, '.');
	for (size_t i = 0; dot && i < sizeof(ENDINGS) / sizeof(*ENDINGS); i++)
		if (!strcasecmp(dot, ENDINGS[i]))
			return true;
	return false;
}

// Where films are looked for, in the root of the card.
static bool is_theirs(const char *name) {
	static const char *const NAMES[] = {"Video", "Videos", "Movies", "Films", "MP_ROOT", "Видео", "видео", "ВИДЕО", "Фильмы", "фильмы", "ФИЛЬМЫ"};
	for (size_t i = 0; i < sizeof(NAMES) / sizeof(*NAMES); i++)
		if (!strcasecmp(name, NAMES[i]))
			return true;
	return false;
}

// The folders a PSP makes in MP_ROOT by itself, 100MNV01: that says nothing to anybody.
// What a person has put beside them is as good as in Video.
static bool psp_made(const char *name) {
	for (int i = 0; i < 8; i++)
		if (i < 3 ? !isdigit((unsigned char)name[i]) : !isalnum((unsigned char)name[i]))
			return false;
	return !name[8];
}

// `inside`: the folder as it is shown; NULL for the root of the card, where only the
// folders that are for films are gone into.
static void collect(const char *folder, const char *inside, bool psp, int deeper) {
	char full[900];
	snprintf(full, sizeof(full), "%s/%s", sonix_card(), folder);
	DIR *dir = opendir(full);
	for (struct dirent *one; dir && count < NOTES && (one = readdir(dir));) {
		char path[400], shown[300] = "";
		struct stat st;
		if (one->d_name[0] == '.' || snprintf(path, sizeof(path), "%s%s%s", folder, folder[0] ? "/" : "", one->d_name) >= (int)sizeof(path))
			continue;
		const bool film = is_film(one->d_name);
		if (!film && one->d_type != DT_DIR && one->d_type != DT_UNKNOWN)
			continue;
		if (!film && !inside && !is_theirs(one->d_name))
			continue;
		snprintf(full, sizeof(full), "%s/%s", sonix_card(), path);
		if (stat(full, &st))
			continue;
		if (S_ISDIR(st.st_mode)) {
			if (inside && !(psp && psp_made(one->d_name)) && snprintf(shown, sizeof(shown), "%s%s%s", inside, inside[0] ? "/" : "", one->d_name) >= (int)sizeof(shown))
				continue;
			if (deeper)
				collect(path, shown, !inside && !strcasecmp(one->d_name, "MP_ROOT"), deeper - 1);
			continue;
		}
		if (!film || !S_ISREG(st.st_mode) || st.st_size < 1000)
			continue;
		note_t *note = note_of(path);
		if (note && note->size != st.st_size) { // another film under the same name
			unlink(note_poster(note));
			memset(note, 0, sizeof(*note));
			snprintf(note->path, sizeof(note->path), "%s", path);
			note->size = st.st_size;
		}
		if (!note)
			note = note_new(path);
		if (!note)
			continue;
		note->here = true;
		films[count].note = note;
		snprintf(films[count++].folder, sizeof(films[0].folder), "%s", inside ? inside : "");
	}
	if (dir)
		closedir(dir);
}

int shelf_fill(void) {
	count = 0;
	collect("", NULL, false, DEEPER);
	shelf_order();
	return count;
}

// ---------------------------------------------------------------------------
// letters
// ---------------------------------------------------------------------------

// The next letter, a small one: in the alphabets that have those.
static unsigned letter(const char **at) {
	const uint8_t *c = (const uint8_t *)*at;
	const int more = *c < 0xc0 ? 0 : *c < 0xe0 ? 1 : *c < 0xf0 ? 2 : 3;
	unsigned code = more ? *c & (0x3fu >> more) : *c;
	int i = 1;
	for (; i <= more && (c[i] & 0xc0) == 0x80; i++)
		code = code << 6 | (c[i] & 0x3f);
	*at += i;
	if (code < 0x80)
		return (unsigned)tolower((int)code);
	if (code == 0x401 || code == 0x451) // ё is often written as е
		return 0x435;
	if (code >= 0x410 && code < 0x430)
		return code + 0x20;
	if (code >= 0x400 && code < 0x410)
		return code + 0x50;
	return code >= 0xc0 && code < 0xdf && code != 0xd7 ? code + 0x20 : code;
}

static bool is_digit(unsigned c) { return c >= '0' && c <= '9'; }
static bool one_of(unsigned c, const char *set) { return c && c < 0x80 && strchr(set, (int)c); }

static bool is_letter(unsigned c) {
	if (c < 0x80)
		return isalpha((int)c);
	return c >= 0xc0 && c != 0xd7 && c != 0xf7 && !(c >= 0x2000 && c < 0x2c00) && !(c >= 0x3000 && c < 0x3040) && !(c >= 0xff00 && c < 0xff10);
}

static size_t put(char *out, unsigned c) {
	if (c < 0x80)
		return out[0] = (char)c, 1;
	if (c < 0x800)
		return out[0] = (char)(0xc0 | c >> 6), out[1] = (char)(0x80 | (c & 63)), 2;
	if (c < 0x10000)
		return out[0] = (char)(0xe0 | c >> 12), out[1] = (char)(0x80 | (c >> 6 & 63)), out[2] = (char)(0x80 | (c & 63)), 3;
	return out[0] = (char)(0xf0 | (c >> 18 & 7)), out[1] = (char)(0x80 | (c >> 12 & 63)), out[2] = (char)(0x80 | (c >> 6 & 63)), out[3] = (char)(0x80 | (c & 63)), 4;
}

// Small letters and numbers, and single spaces for all that is between them.
static void plain(const char *text, char out[160]) {
	size_t to = 0;
	bool space = false;
	while (*text && to < 154) {
		const unsigned c = letter(&text);
		if (!is_letter(c) && !is_digit(c)) {
			space = to > 0;
			continue;
		}
		if (space)
			out[to++] = ' ';
		space = false;
		to += put(out + to, c);
	}
	out[to] = '\0';
}

int shelf_natural(const char *a, const char *b) {
	const char *x = a, *y = b;
	while (*x && *y) {
		if (isdigit((unsigned char)*x) && isdigit((unsigned char)*y)) {
			char *x_end, *y_end;
			const unsigned long m = strtoul(x, &x_end, 10), n = strtoul(y, &y_end, 10);
			if (m != n || x_end - x != y_end - y)
				return m != n ? (m < n ? -1 : 1) : x_end - x < y_end - y ? -1 : 1;
			x = x_end, y = y_end;
			continue;
		}
		// What is in "A show" comes before "A show 2": it is not to be torn apart.
		unsigned c = letter(&x), d = letter(&y);
		c = c == '/' ? 1 : c;
		d = d == '/' ? 1 : d;
		if (c != d)
			return c < d ? -1 : 1;
	}
	return *x || *y ? (*x ? 1 : -1) : strcmp(a, b);
}

// ---------------------------------------------------------------------------
// numbers in names
// ---------------------------------------------------------------------------

#define NUMBERS 6 // of one name are looked at

typedef struct {
	short from, to; // the number with what belongs to it, "S01E05" or "серия 5"
	int season, number, last;
} number_t;

// What stands before or after an episode's number and is not of the series' name.
static bool says_episode(const char *word) {
	static const char *const WORDS[] = {"e", "ep", "eps", "episode", "episodes", "part", "pt", "vol", "серия", "серии", "сер", "эпизод", "эп", "часть", "ч", "выпуск", "вып", "folge", "teil", "episodio", "épisode", "odcinek", "díl", "第", "話", "集"};
	for (size_t i = 0; i < sizeof(WORDS) / sizeof(*WORDS); i++)
		if (!strcmp(word, WORDS[i]))
			return true;
	return false;
}

// Of a file, and not of what is in it: the rest of the name from here on is for nobody.
static bool says_file(const char *word) {
	static const char *const WORDS[] = {"360p", "480p", "540p", "576p", "720p", "1080p", "1080i", "2160p", "web", "webrip", "webdl", "webdlrip", "hdtv", "hdtvrip", "bdrip", "brrip", "bluray", "dvdrip", "hdrip", "x264", "x265", "h264", "h265", "hevc", "avc", "xvid", "aac", "psp", "rus", "raw"};
	for (size_t i = 0; i < sizeof(WORDS) / sizeof(*WORDS); i++)
		if (!strcmp(word, WORDS[i]))
			return true;
	return false;
}

typedef struct { // a name, letter by letter
	unsigned c[160];
	short at[161];
	int count;
} spelled_t;

static void spell(const char *name, spelled_t *out) {
	const char *at = name;
	out->count = 0;
	while (*at && out->count < 159) {
		out->at[out->count] = (short)(at - name);
		out->c[out->count++] = letter(&at);
	}
	out->at[out->count] = (short)(at - name);
	out->c[out->count] = 0;
}

static void word_of(const spelled_t *in, int from, int to, char out[40]) {
	size_t length = 0;
	for (; from < to && length < 35; from++)
		length += put(out + length, in->c[from]);
	out[length] = '\0';
}

static int digits_at(const spelled_t *in, int *at) { // -1: none, or too many
	int value = 0, many = 0;
	for (; is_digit(in->c[*at]); ++*at, many++)
		value = many < 5 ? value * 10 + (int)(in->c[*at] - '0') : value;
	return many && many < 5 ? value : -1;
}

// All that might be an episode's number: it stands by itself, or has "серия", "ep" or the
// like beside it, or it is an S01E05 or a 1x05. Years are not.
static int numbers_of(const char *name, number_t out[NUMBERS]) {
	spelled_t in;
	char word[40];
	int many = 0;
	spell(name, &in);
	for (int i = 0; i < in.count && many < NUMBERS;) {
		if (!is_digit(in.c[i])) {
			i++;
			continue;
		}
		int from = i, to = i;
		while (from && is_letter(in.c[from - 1]))
			from--;
		int season = 0, number = digits_at(&in, &to);
		const int begun = i, digits = to - i;
		i = to;
		if (number < 0)
			continue;
		word_of(&in, from, begun, word);
		if (!strcmp(word, "s")) {
			int e = to + (in.c[to] == ' ' || in.c[to] == '.' || in.c[to] == '_' || in.c[to] == '-');
			if (in.c[e] == 'e') {
				e += in.c[e + 1] == 'p' ? 2 : 1;
				const int episode = digits_at(&in, &e);
				if (episode >= 0)
					season = number, number = episode, to = i = e;
			}
		} else if (!word[0] && in.c[to] == 'x' && digits <= 2) {
			int e = to + 1;
			const int episode = digits_at(&in, &e), long_enough = e - to - 1;
			if (episode < 0 || long_enough < 2 || long_enough > 3 || is_letter(in.c[e]))
				continue;
			season = number, number = episode, to = i = e;
		} else if (word[0] && !says_episode(word))
			continue;
		if (is_letter(in.c[to])) { // 5серия, 05v2
			int end = to;
			while (is_letter(in.c[end]))
				end++;
			word_of(&in, to, end, word);
			if (!says_episode(word) && !(in.c[to] == 'v' && is_digit(in.c[to + 1])))
				continue;
		}
		if (!season && digits == 4 && number >= 1900 && number < 2100)
			continue;
		int last = 0;
		if ((in.c[to] == '-' || in.c[to] == 0x2013) && is_digit(in.c[to + 1])) { // 01-04
			int e = to + 1;
			last = digits_at(&in, &e);
			if (last > number && !is_letter(in.c[e]))
				to = i = e;
			else
				last = 0;
		}
		out[many++] = (number_t){in.at[from], in.at[to], season, number, last};
	}
	return many;
}

// What the name says before its number: without the brackets somebody puts in front, the
// dots that stand for spaces, and the word for an episode.
static void title_of(const char *name, int to, char out[160]) {
	const char *from = name, *end = name + to;
	for (const char *at = name; *at == '[';) {
		const char *close = memchr(at, ']', (size_t)(end - at));
		for (at = close ? close + 1 : end; at < end && one_of((uint8_t)*at, " -_.");)
			at++;
		if (at >= end || one_of((uint8_t)*at, "[(#")) // nothing would be left of it: [A name][01]
			break;
		from = at;
	}
	size_t length = (size_t)(end - from) < 159 ? (size_t)(end - from) : 159;
	memcpy(out, from, length);
	out[length] = '\0';
	const bool dots = !strchr(name, ' ');
	size_t start = 0;
	for (size_t i = 0; i < length; i++)
		if (out[i] == '_' || (dots && out[i] == '.') || out[i] == '[' || out[i] == ']')
			out[i] = ' ';
	while (out[start] == ' ')
		start++;
	memmove(out, out + start, length - start + 1);
	for (bool less = true; less;) {
		spelled_t in;
		char word[40];
		spell(out, &in);
		int last = in.count;
		while (last && !is_letter(in.c[last - 1]) && !is_digit(in.c[last - 1]) && !one_of(in.c[last - 1], ")!?"))
			last--;
		int word_at = last;
		while (word_at && is_letter(in.c[word_at - 1]))
			word_at--;
		word_of(&in, word_at, last, word);
		less = last - word_at > 1 && says_episode(word) && (!word_at || !is_digit(in.c[word_at - 1]));
		out[in.at[less ? word_at : last]] = '\0';
	}
}

// "01", "Серия 2", "3. A name": in a folder of its own a series needs no name in front. But
// "12 Angry Men" is not the twelfth of them.
static bool stands_alone(const char *name, const number_t *is) {
	char after[160];
	const char *at = name + is->to;
	if (name[is->from] == '0' || !is_digit((uint8_t)name[is->from]))
		return true;
	plain(at, after);
	while (*at == ' ')
		at++;
	after[strcspn(after, " ")] = '\0';
	return !*at || one_of((uint8_t)*at, ".-_)[(") || !strcmp(after, "из") || !strcmp(after, "of") || says_episode(after);
}

static uint64_t sum_of(const char *text, uint64_t sum) {
	for (; *text; text++)
		sum = (sum ^ (uint8_t)*text) * 1099511628211u;
	return sum;
}

typedef struct {
	uint64_t name;
	int value, film, alike; // how many numbers there are to that name
	number_t is;
} guess_t;

static int by_guess(const void *a, const void *b) {
	const guess_t *x = a, *y = b;
	return x->name != y->name ? (x->name < y->name ? -1 : 1) : x->value != y->value ? (x->value < y->value ? -1 : 1) : x->film - y->film;
}

// Which number of a name is the episode's is seen from the others: with what stands before
// it there are the most of them. In "Code 46 - 01", "Code 46 - 02" that is the second one,
// in "A show 01. Seven 7s", "A show 02. Nine" the first.
static void find_numbers(void) {
	guess_t *all = malloc(sizeof(*all) * (size_t)(count ? count : 1) * NUMBERS);
	int many = 0;
	for (int i = 0; all && i < count; i++) {
		char name[160], title[160], same[160];
		number_t numbers[NUMBERS];
		note_name(films[i].note, name);
		const int found = numbers_of(name, numbers);
		for (int k = 0; k < found; k++) {
			title_of(name, numbers[k].from, title);
			plain(title, same);
			if (same[0] ? !same[1] || strspn(same, "0123456789 ") == strlen(same) : !films[i].folder[0] || !stands_alone(name, &numbers[k]))
				continue;
			all[many++] = (guess_t){.name = sum_of(same, sum_of(films[i].folder, 14695981039346656037u)), .value = numbers[k].season * 10000 + numbers[k].number, .film = i, .is = numbers[k]};
		}
	}
	// Twice: whoever would be alone under that name, for the others have gone elsewhere,
	// is none of a series.
	guess_t *best[NOTES] = {NULL};
	for (int round = 0; all && round < 2; round++) {
		if (!round)
			qsort(all, (size_t)many, sizeof(*all), by_guess);
		for (int i = 0, some; i < many; i += some) {
			int values = 0, last = -1;
			for (some = 0; i + some < many && all[i + some].name == all[i].name; some++)
				if ((!round || best[all[i + some].film] == &all[i + some]) && all[i + some].value != last) {
					last = all[i + some].value;
					values++;
				}
			for (int k = 0; k < some; k++)
				all[i + k].alike = values;
		}
		for (int i = 0; !round && i < many; i++) {
			guess_t **is = &best[all[i].film];
			if (all[i].alike > 1 && (!*is || all[i].alike > (*is)->alike || (all[i].alike == (*is)->alike && all[i].is.from > (*is)->is.from)))
				*is = &all[i];
		}
	}
	for (int i = 0; i < count; i++) {
		char name[160], title[160];
		film_t *film = &films[i];
		const guess_t *is = best[i] && best[i]->alike > 1 ? best[i] : NULL;
		note_name(film->note, name);
		film->numbered = is != NULL;
		film->season = is ? is->is.season : 0;
		film->number = is ? is->is.number : 0;
		film->last = is ? is->is.last : 0;
		film->name_to = (short)(is ? is->is.from : (int)strlen(name));
		film->rest = is ? is->is.to : 0;
		title_of(name, film->name_to, title);
		plain(is ? title : name, film->same);
	}
	free(all);
}

static int by_place(const void *a, const void *b) {
	const film_t *x = a, *y = b;
	int way = shelf_natural(x->folder, y->folder);
	way = way ? way : shelf_natural(x->same, y->same);
	way = way ? way : x->season - y->season;
	way = way ? way : x->number - y->number;
	return way ? way : shelf_natural(x->note->path, y->note->path);
}

void shelf_order(void) {
	const bool gather = sonix_setting("gather", 1);
	find_numbers();
	qsort(films, (size_t)count, sizeof(*films), by_place);
	// Those of one folder and one name lie together now.
	for (int i = 0, some, folder = 0, those = 0; i < count; i += some) {
		int numbered = 0, season = -1;
		bool seasons = false;
		for (some = 0; i + some < count && !strcmp(films[i + some].folder, films[i].folder) && !strcmp(films[i + some].same, films[i].same); some++) {
			const film_t *film = &films[i + some];
			numbered += film->numbered;
			seasons = seasons || (film->numbered && season >= 0 && film->season != season);
			season = film->numbered ? film->season : season;
		}
		for (; folder <= i; folder += those) // how many there are in this folder
			for (those = 0; folder + those < count && !strcmp(films[folder + those].folder, films[folder].folder);)
				those++;
		const bool most = 2 * some > those;
		const bool series = numbered > 1 && (films[i].folder[0] || gather);
		for (int k = i; k < i + some; k++) {
			films[k].numbered = series; // the first one may have no number: "A film", "A film 2", "A film 3"
			films[k].brief = series && films[k].rest && (most || !films[k].folder[0]);
			films[k].seasons = seasons;
		}
	}
}

// ---------------------------------------------------------------------------
// what is asked
// ---------------------------------------------------------------------------

// "Season 1" and "Season 2": the same but for the numbers, of which there are some.
static bool alike(const char *a, const char *b) {
	bool number = false;
	while (*a && *b) {
		if (isdigit((unsigned char)*a) && isdigit((unsigned char)*b)) {
			number = true;
			while (isdigit((unsigned char)*a))
				a++;
			while (isdigit((unsigned char)*b))
				b++;
			continue;
		}
		if (letter(&a) != letter(&b))
			return false;
	}
	return number && !*a && !*b;
}

// "A show/1. The first", "A show/2. Another": they are counted.
static bool counted(const char *a, const char *b) {
	const char *x = strrchr(a, '/'), *y = strrchr(b, '/');
	return x && y && x - a == y - b && !strncmp(a, b, (size_t)(x - a)) && isdigit((unsigned char)x[1]) && isdigit((unsigned char)y[1]);
}

film_t *shelf_next(const film_t *film) {
	if (!film || (!film->folder[0] && !film->numbered))
		return NULL;
	film_t *next = (film_t *)film + 1, *const end = films + count;
	if (next < end && !strcmp(next->folder, film->folder) && (film->folder[0] || (next->numbered && !strcmp(next->same, film->same))))
		return next;
	for (; film->folder[0] && next < end; next++)
		if (strcmp(next->folder, film->folder) && (alike(next->folder, film->folder) || counted(next->folder, film->folder)))
			return next;
	return NULL;
}

void shelf_series(const film_t *film, char out[160]) {
	char name[160];
	note_name(film->note, name);
	title_of(name, film->name_to, out);
}

// What the episode itself is called, when the name goes on behind its number.
static void behind(const char *name, int from, char out[160]) {
	spelled_t in;
	const bool dots = !strchr(name, ' ');
	size_t to = 0;
	int kept = 0;
	spell(name + from, &in);
	for (int i = 0; i < in.count;) {
		if (in.c[i] == '[') { // who made the file, and of what size
			while (i < in.count && in.c[i] != ']')
				i++;
			i += i < in.count;
			continue;
		}
		int end = i;
		while (is_letter(in.c[end]) || is_digit(in.c[end]))
			end++;
		if (end > i) {
			char word[40];
			word_of(&in, i, end, word);
			if (says_file(word))
				break;
			// "5 серия", "5-я серия", "01 of 12", "05v2"
			const bool of = !strcmp(word, "of") || !strcmp(word, "из");
			if (!to && (says_episode(word) || !strcmp(word, "я") || of || (word[0] == 'v' && word[1] && !word[2]))) {
				for (i = end; of && i < in.count && !is_letter(in.c[i]); i++)
					;
				continue;
			}
		} else if (!to && !one_of(in.c[i], "(\"'") && in.c[i] != 0xab) { // what is between them is not wanted
			i++;
			continue;
		}
		end += end == i;
		const size_t length = (size_t)(in.at[end] - in.at[i]);
		const char *is = name + from + in.at[i];
		if (to + length > 150)
			break;
		if (length == 1 && (*is == '_' || (dots && *is == '.')))
			out[to] = ' ';
		else
			memcpy(out + to, is, length);
		to += length;
		if (is_letter(in.c[i]) || is_digit(in.c[i]) || one_of(in.c[i], ")!?\"'") || in.c[i] == 0xbb || in.c[i] == 0x2026)
			kept = (int)to;
		i = end;
	}
	out[kept] = '\0';
}

void shelf_title(const char *folder, char out[300]) {
	char word[40];
	size_t to = 0, kept = 0;
	const bool dots = !strchr(folder, ' ');
	for (const char *at = folder; *at && to < 295;) {
		const char *close = *at == '[' ? strchr(at, ']') : NULL, *end = at;
		if (close) {
			at = close + 1;
			continue;
		}
		size_t length = 0;
		while (*end) { // a word
			const char *next = end;
			const unsigned c = letter(&next);
			if (!is_letter(c) && !is_digit(c))
				break;
			length += length < 35 ? put(word + length, c) : 0;
			end = next;
		}
		word[length] = '\0';
		if (length && kept && says_file(word))
			break;
		if (!length)
			letter(&end);
		const size_t some = (size_t)(end - at);
		if (to + some > 295)
			break;
		memcpy(out + to, at, some);
		if (*at == '_' || (dots && *at == '.'))
			out[to] = ' ';
		to += some;
		if (length || one_of((uint8_t)*at, ")!?'\"") || (uint8_t)*at >= 0x80)
			kept = to;
		at = end;
	}
	out[kept] = '\0';
	if (!kept)
		snprintf(out, 300, "%s", folder);
}

// The number in the format becomes "1–4" when there are several in one file.
static int numbered_as(const film_t *film, const char *format, char out[240]) {
	char both[120];
	const char *at = strstr(format, "%d"), *more = at ? strstr(at + 2, "%d") : NULL;
	at = more ? more : at;
	if (film->last && at) {
		snprintf(both, sizeof(both), "%.*s–%d%s", (int)(at + 2 - format), format, film->last, at + 2);
		format = both;
	}
	return more ? snprintf(out, 240, format, film->season, film->number) : snprintf(out, 240, format, film->number);
}

void shelf_name(const film_t *film, const char *episode, const char *season, char out[240]) {
	char name[160], own[160];
	note_name(film->note, name);
	if (!film->brief) {
		snprintf(out, 240, "%s", name);
		return;
	}
	behind(name, film->rest, own);
	const int at = numbered_as(film, film->seasons ? season : episode, out);
	if (own[0] && at > 0 && at < 240)
		snprintf(out + at, 240 - (size_t)at, " · %s", own);
}
