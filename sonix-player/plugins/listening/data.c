#include "data.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#include "../sdk/sonix.h"

listen_t *listens;
int listens_count;
static int listens_room;
names_t tracks, artists, albums, genres, services;
track_t *track;
static int track_room;

// ---------------------------------------------------------------------------
// the calendar
// ---------------------------------------------------------------------------

// Days by arithmetic (the well-known one of Howard Hinnant's), local time only to know
// where a day begins: asked once a day of the log and not once a line.
int day_from(int y, int m, int d) {
	y += m / 12;
	m = m % 12 + 1;
	if (m <= 0)
		m += 12, y--;
	y -= m <= 2;
	int era = (y >= 0 ? y : y - 399) / 400;
	int yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
	return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}

void day_date(int day, int *year, int *month, int *date) {
	int z = day + 719468, era = (z >= 0 ? z : z - 146096) / 146097;
	int doe = z - era * 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	int doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
	*date = doy - (153 * mp + 2) / 5 + 1;
	*month = mp < 10 ? mp + 2 : mp - 10;
	*year = yoe + era * 400 + (*month <= 1);
}

int day_of(int64_t when) {
	static int64_t start;
	static int day = -1;
	if (day >= 0 && when >= start && when < start + 86400)
		return day;
	time_t t = (time_t)when;
	struct tm at;
	if (!localtime_r(&t, &at))
		return -1;
	start = when - at.tm_hour * 3600 - at.tm_min * 60 - at.tm_sec;
	return day = day_from(at.tm_year + 1900, at.tm_mon, at.tm_mday);
}

int64_t day_start(int day) {
	struct tm at = {.tm_isdst = -1};
	int y, m, d;
	day_date(day, &y, &m, &d);
	at.tm_year = y - 1900, at.tm_mon = m, at.tm_mday = d;
	return mktime(&at);
}

// ---------------------------------------------------------------------------
// names
// ---------------------------------------------------------------------------

static uint32_t hash_of(const char *text) {
	uint32_t hash = 2166136261u;
	for (; *text; text++)
		hash = (hash ^ (uint8_t)*text) * 16777619u;
	return hash;
}

static int name_id(names_t *of, const char *key) {
	if (of->count * 2 >= of->slots) {
		int slots = of->slots ? of->slots * 2 : 256;
		int *table = malloc((size_t)slots * sizeof(*table));
		if (!table)
			return -1;
		memset(table, 0xff, (size_t)slots * sizeof(*table));
		for (int i = 0; i < of->count; i++) {
			uint32_t at = hash_of(of->at[i].key) & (uint32_t)(slots - 1);
			while (table[at] >= 0)
				at = (at + 1) & (uint32_t)(slots - 1);
			table[at] = i;
		}
		free(of->table);
		of->table = table;
		of->slots = slots;
	}
	uint32_t at = hash_of(key) & (uint32_t)(of->slots - 1);
	for (; of->table[at] >= 0; at = (at + 1) & (uint32_t)(of->slots - 1))
		if (!strcmp(of->at[of->table[at]].key, key))
			return of->table[at];
	if (of->count == of->room) {
		int room = of->room ? of->room * 2 : 128;
		name_t *grown = realloc(of->at, (size_t)room * sizeof(*grown));
		if (!grown)
			return -1;
		of->at = grown;
		of->room = room;
	}
	name_t *made = &of->at[of->count];
	*made = (name_t){.key = strdup(key), .track = -1};
	if (!made->key)
		return -1;
	made->name = made->key;
	of->table[at] = of->count;
	return of->count++;
}

// The part of a key that is shown: up to the mark that separates it from what tells two
// of the same name apart.
#define APART '\x1f'
static void name_shown(name_t *of) {
	char *mark = strchr(of->key, APART);
	if (!mark)
		return;
	char *shown = strndup(of->key, (size_t)(mark - of->key));
	if (shown)
		of->name = shown;
}

// ---------------------------------------------------------------------------
// the log
// ---------------------------------------------------------------------------

enum { WHEN, HEARD, LENGTH, MARK, SOURCE, CODEC, RATE, BITS, TITLE, ARTIST, ALBUM, GENRE, YEAR, FILE_OF, PARTS };

static uint8_t quality_of(const char *codec, long rate, long bits) {
	static const char *const LOSSY[] = {"mp3", "aac", "ogg", "vorbis", "opus", "m4a", "wma", "mpc", "mp4", "mp2"};
	if (!codec[0])
		return QUALITY_UNKNOWN;
	for (size_t i = 0; i < sizeof(LOSSY) / sizeof(LOSSY[0]); i++)
		if (!strncasecmp(codec, LOSSY[i], strlen(LOSSY[i])))
			return QUALITY_LOSSY;
	return !strncasecmp(codec, "dsd", 3) || !strncasecmp(codec, "dsf", 3) || !strncasecmp(codec, "dff", 3) || rate > 48000 || bits > 16 ? QUALITY_HIRES : QUALITY_CD;
}

// "Album" of the folder it lies in, so that two of one name are two; a folder of one of
// its discs is not another album.
static void album_key(char *out, size_t size, char *const part[], uint8_t from) {
	char folder[512] = "";
	if (from == FROM_CARD) {
		snprintf(folder, sizeof(folder), "%s", part[FILE_OF]);
		for (int i = 0; i < 2; i++) {
			char *last = strrchr(folder, '/');
			if (!last) {
				folder[0] = '\0';
				break;
			}
			*last = '\0';
			char *name = strrchr(folder, '/');
			name = name ? name + 1 : folder;
			if (strncasecmp(name, "cd", 2) && strncasecmp(name, "dis", 3) && strncmp(name, "Диск", 8) && strncmp(name, "диск", 8))
				break;
		}
	} else
		snprintf(folder, sizeof(folder), "%s", part[ARTIST]);
	snprintf(out, size, "%s%c%s", part[ALBUM], APART, folder);
}

static void line_read(char *line) {
	static int before = -1; // the listening the last line was of
	static bool goes_on;
	char *part[PARTS];
	int n = 0;
	for (char *at = line; at && n < PARTS;) {
		part[n++] = at;
		at = strchr(at, '\t');
		if (at)
			*at++ = '\0';
	}
	if (n < PARTS)
		return; // torn by a power cut
	part[FILE_OF][strcspn(part[FILE_OF], "\n")] = '\0';
	const char *source = part[SOURCE];
	uint8_t from = !strcmp(source, "card") ? FROM_CARD : !strcmp(source, "book") ? FROM_BOOK : !strcmp(source, "podcast") ? FROM_PODCAST : !strcmp(source, "radio") ? FROM_RADIO : FROM_SERVICE;
	uint32_t when = (uint32_t)strtoul(part[WHEN], NULL, 10), heard = (uint32_t)strtoul(part[HEARD], NULL, 10);
	if (heard > 86400)
		return;

	char key[1200];
	if (part[TITLE][0])
		snprintf(key, sizeof(key), "%s%c%s", part[TITLE], APART, part[ARTIST]);
	else {
		const char *base = strrchr(part[FILE_OF], '/');
		snprintf(key, sizeof(key), "%s", base ? base + 1 : part[FILE_OF]);
	}
	int had = tracks.count, id = name_id(&tracks, key);
	if (id < 0)
		return;
	if (tracks.count > track_room) {
		int room = track_room ? track_room * 2 : 256;
		track_t *grown = realloc(track, (size_t)room * sizeof(*grown));
		if (!grown) {
			tracks.count = had;
			return;
		}
		track = grown;
		track_room = room;
	}
	track_t *of = &track[id];
	if (tracks.count > had) {
		name_shown(&tracks.at[id]);
		*of = (track_t){.artist = -1, .album = -1, .genre = -1, .service = -1, .from = from};
	}
	uint32_t length = (uint32_t)strtoul(part[LENGTH], NULL, 10);
	of->length = length ? length : of->length;
	if (!of->file || strcmp(of->file, part[FILE_OF])) {
		free(of->file);
		of->file = strdup(part[FILE_OF]);
	}
	int year = atoi(part[YEAR]);
	of->year = year > 1000 && year < 3000 ? year : of->year;
	if (part[ARTIST][0] && from <= FROM_SERVICE)
		of->artist = name_id(&artists, part[ARTIST]);
	if (part[GENRE][0] && from <= FROM_SERVICE)
		of->genre = name_id(&genres, part[GENRE]);
	if (from == FROM_SERVICE)
		of->service = name_id(&services, source);
	if (part[ALBUM][0] && from <= FROM_SERVICE) {
		album_key(key, sizeof(key), part, from);
		int had_albums = albums.count;
		of->album = name_id(&albums, key);
		if (albums.count > had_albums)
			name_shown(&albums.at[of->album]);
	}

	bool same = goes_on && before >= 0 && listens[before].track == id;
	goes_on = part[MARK][0] == 'c';
	if (same && when && listens[before].when && when - listens[before].when < 6 * 3600 && is_music(&listens[before])) {
		listens[before].heard += heard; // one listening with a pause in it
		return;
	}
	if (listens_count == listens_room) {
		int room = listens_room ? listens_room * 2 : 1024;
		listen_t *grown = realloc(listens, (size_t)room * sizeof(*grown));
		if (!grown)
			return;
		listens = grown;
		listens_room = room;
	}
	int day = when ? day_of(when) : -1;
	static int64_t start;
	static int start_day = -2;
	if (when && day != start_day) {
		start = day_start(day);
		start_day = day;
	}
	int hour = when ? (int)(((int64_t)when - start) / 3600) : 0;
	before = listens_count++;
	listens[before] = (listen_t){.when = when, .heard = heard, .track = id, .day = day, .hour = (uint8_t)(hour < 0 ? 0 : hour > 23 ? 23 : hour), .from = from, .quality = quality_of(part[CODEC], atol(part[RATE]), atol(part[BITS])), .guess = part[MARK][0] == 'h'};
}

static int by_name(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }
static int by_when(const void *a, const void *b) {
	const listen_t *x = a, *y = b;
	return x->when != y->when ? (x->when > y->when ? 1 : -1) : x->track - y->track;
}

static void meet(names_t *of, int id, const listen_t *one, bool play) {
	if (id < 0)
		return;
	name_t *name = &of->at[id];
	name->heard_ever += one->heard;
	name->plays_ever += play;
	if (!one->when)
		return;
	if (!name->first)
		name->first = one->when;
	name->last = one->when;
	name->track = one->track;
}

bool data_load(void) {
	const char *folder = getenv("SONIX_LISTENS");
	DIR *dir = folder ? opendir(folder) : NULL;
	char *names[600], path[800];
	int count = 0;
	for (struct dirent *one; dir && count < 600 && (one = readdir(dir));) {
		const char *dot = strrchr(one->d_name, '.');
		if (one->d_name[0] != '.' && dot && !strcmp(dot, ".tsv") && (names[count] = strdup(one->d_name)))
			count++;
	}
	if (dir)
		closedir(dir);
	qsort(names, (size_t)count, sizeof(names[0]), by_name);
	static char line[8192];
	for (int i = 0; i < count; i++) {
		snprintf(path, sizeof(path), "%s/%s", folder, names[i]);
		free(names[i]);
		FILE *file = fopen(path, "re");
		if (!file)
			continue;
		setvbuf(file, NULL, _IOFBF, 64 * 1024);
		while (fgets(line, sizeof(line), file))
			line_read(line);
		fclose(file);
	}
	bool ordered = true;
	for (int i = 1; ordered && i < listens_count; i++)
		ordered = listens[i - 1].when <= listens[i].when;
	if (!ordered)
		qsort(listens, (size_t)listens_count, sizeof(*listens), by_when);
	for (int i = 0; i < listens_count; i++) {
		const listen_t *one = &listens[i];
		const track_t *of = &track[one->track];
		bool play = is_play(one);
		meet(&tracks, one->track, one, play);
		meet(&artists, of->artist, one, play);
		meet(&albums, of->album, one, play);
		meet(&genres, of->genre, one, play);
		meet(&services, of->service, one, play);
	}
	return listens_count > 0;
}

bool is_play(const listen_t *one) {
	uint32_t length = track[one->track].length;
	return is_music(one) && (length ? length >= 30 && (one->heard * 2 >= length || one->heard >= 240) : one->heard >= 60);
}

// ---------------------------------------------------------------------------
// a period
// ---------------------------------------------------------------------------

static void forget(names_t *of) {
	for (int i = 0; i < of->count; i++)
		of->at[i].heard = 0, of->at[i].plays = 0;
}

void count_period(int from, int to) {
	names_t *all[] = {&tracks, &artists, &albums, &genres, &services};
	for (int i = 0; i < 5; i++)
		forget(all[i]);
	for (int i = 0; i < listens_count; i++) {
		const listen_t *one = &listens[i];
		if (one->day < from || one->day > to || !is_music(one))
			continue;
		const track_t *of = &track[one->track];
		int ids[] = {one->track, of->artist, of->album, of->genre, of->service};
		bool play = is_play(one);
		for (int k = 0; k < 5; k++)
			if (ids[k] >= 0) {
				all[k]->at[ids[k]].heard += one->heard;
				all[k]->at[ids[k]].plays += play;
			}
	}
}

static const names_t *ranked;
static bool plays_first;
static int by_most(const void *a, const void *b) {
	const name_t *x = &ranked->at[*(const int *)a], *y = &ranked->at[*(const int *)b];
	if (plays_first && x->plays != y->plays)
		return y->plays - x->plays;
	if (x->heard != y->heard)
		return x->heard < y->heard ? 1 : -1;
	return x->plays != y->plays ? y->plays - x->plays : strcmp(x->key, y->key);
}

int *ranking(const names_t *of, bool by_plays, int *count) {
	int *order = malloc((size_t)(of->count + 1) * sizeof(*order));
	*count = 0;
	for (int i = 0; order && i < of->count; i++)
		if (of->at[i].heard && (!by_plays || of->at[i].plays))
			order[(*count)++] = i;
	ranked = of;
	plays_first = by_plays;
	if (order)
		qsort(order, (size_t)*count, sizeof(*order), by_most);
	return order;
}
