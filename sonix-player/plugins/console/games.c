// The page of a console: which games are on the card and what they are really called.
//
// A file's name is not always a game's name: they go around as pkmn_red_uv.gb. Where the
// console has a list of every cartridge there was, the name comes from there, by the
// CRC-32 of the file, which means reading the whole of it: once, and a little at a time
// while the page is looked at.

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "settings.h"

#define GAMES 3000
#define AT_ONCE 200 // on one page; when there are more, first the letters they begin with
#define READ_US 1200000 // of reading files, before the page is shown as it is
#define RECENT 3

typedef struct {
	char path[400]; // from the card's root
	char name[128];
	long long size, mtime;
	uint32_t crc;
	int shelf;
	bool known;
} game_t;

static game_t *games;
static int count, unread;
static const console_games_t *what;

static bool is_zip(const char *name) {
	static const char *const ZIP[] = {".zip", NULL};
	return console_ends(name, ZIP);
}

static void collect(const char *folder, int shelf, int deeper) {
	char full[900];
	snprintf(full, sizeof(full), "%s/%s", sonix_card(), folder);
	DIR *dir = opendir(full);
	for (struct dirent *one; dir && count < GAMES && (one = readdir(dir));) {
		game_t *game = &games[count];
		struct stat st;
		if (one->d_name[0] == '.' || snprintf(game->path, sizeof(game->path), "%s/%s", folder, one->d_name) >= (int)sizeof(game->path))
			continue;
		snprintf(full, sizeof(full), "%s/%s", sonix_card(), game->path);
		if (stat(full, &st))
			continue;
		if (S_ISDIR(st.st_mode)) {
			char inner[400];
			snprintf(inner, sizeof(inner), "%s", game->path);
			if (deeper)
				collect(inner, shelf, deeper - 1);
			continue;
		}
		// What is in a .zip is seen when it is played: to look into hundreds takes long.
		if (!S_ISREG(st.st_mode) || !(is_zip(one->d_name) ? st.st_size > 100 : console_ends(one->d_name, what->endings) && st.st_size >= what->least && st.st_size <= what->most))
			continue;
		game->shelf = what->of ? what->of(one->d_name, shelf) : shelf;
		game->size = st.st_size;
		game->mtime = st.st_mtime;
		game->crc = 0;
		game->known = false;
		count++;
	}
	if (dir)
		closedir(dir);
}

// ---------------------------------------------------------------------------
// what is in the files
// ---------------------------------------------------------------------------

static bool crc_of(const char *path, uint32_t *out) {
	static uint32_t table[256];
	if (!table[1])
		for (uint32_t i = 0; i < 256; i++) {
			uint32_t c = i;
			for (int k = 0; k < 8; k++)
				c = c & 1 ? 0xedb88320u ^ c >> 1 : c >> 1;
			table[i] = c;
		}
	static uint8_t part[32 * 1024];
	FILE *file = fopen(path, "rbe");
	uint32_t crc = ~0u;
	if (!file)
		return false;
	for (size_t got; (got = fread(part, 1, sizeof(part), file)) > 0;)
		for (size_t i = 0; i < got; i++)
			crc = table[(crc ^ part[i]) & 255] ^ crc >> 8;
	bool well = !ferror(file);
	fclose(file);
	*out = ~crc;
	return well;
}

static int by_path(const void *a, const void *b) { return strcmp(((const game_t *)a)->path, ((const game_t *)b)->path); }
static int by_name(const void *a, const void *b) {
	const game_t *x = a, *y = b;
	int way = strcasecmp(x->name, y->name);
	return way ? way : strcmp(x->path, y->path);
}

// Lines of "crc size mtime path". One the files have changed since is not used.
static void index_read(const char *path) {
	char line[600];
	FILE *file = fopen(path, "re");
	while (file && fgets(line, sizeof(line), file)) {
		game_t was;
		unsigned crc;
		int at = 0;
		line[strcspn(line, "\n")] = '\0';
		if (sscanf(line, "%x %lld %lld %n", &crc, &was.size, &was.mtime, &at) < 3 || !at || strlen(line + at) >= sizeof(was.path))
			continue;
		snprintf(was.path, sizeof(was.path), "%.*s", (int)sizeof(was.path) - 1, line + at);
		game_t *is = bsearch(&was, games, (size_t)count, sizeof(*games), by_path);
		if (is && is->size == was.size && is->mtime == was.mtime) {
			is->crc = crc;
			is->known = true;
		}
	}
	if (file)
		fclose(file);
}

static void index_write(const char *path) {
	size_t size = 64, length = 0;
	for (int i = 0; i < count; i++)
		size += strlen(games[i].path) + 64;
	char *all = malloc(size);
	for (int i = 0; all && i < count; i++)
		if (games[i].known)
			length += (size_t)snprintf(all + length, size - length, "%08x %lld %lld %s\n", (unsigned)games[i].crc, games[i].size, games[i].mtime, games[i].path);
	if (all)
		sonix_write(path, all, length);
	free(all);
}

static void read_them(void) {
	char path[900];
	int64_t until = sonix_now_us() + READ_US;
	bool news = false;
	snprintf(path, sizeof(path), "%s/index", sonix_data());
	qsort(games, (size_t)count, sizeof(*games), by_path);
	index_read(path);
	for (int i = 0; i < count; i++) {
		if (games[i].known)
			continue;
		if (sonix_now_us() > until) {
			unread++;
			continue;
		}
		char full[900];
		snprintf(full, sizeof(full), "%s/%s", sonix_card(), games[i].path);
		console_zipped_t in;
		if (!is_zip(full))
			crc_of(full, &games[i].crc); // one that does not read is not tried again
		else if (console_zipped(full, what->endings, &in)) // it says so itself
			games[i].crc = in.crc;
		games[i].known = news = true;
	}
	if (news)
		index_write(path);
}

static uint32_t low32(const char *at) {
	const uint8_t *b = (const uint8_t *)at;
	return b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
}

static void name_them(void) {
	char path[900];
	size_t size = 0;
	snprintf(path, sizeof(path), "%s/names.bin", sonix_own());
	char *names = sonix_read(path, &size);
	uint32_t many = names && size > 8 && !memcmp(names, "SGN1", 4) ? low32(names + 4) : 0;
	if (many > (size - 8) / 8)
		many = 0;
	for (int i = 0; i < count; i++) {
		game_t *game = &games[i];
		uint32_t low = 0, high = many;
		while (game->crc && low < high) {
			uint32_t middle = (low + high) / 2, crc = low32(names + 8 + middle * 8);
			if (crc == game->crc) {
				uint32_t at = low32(names + 12 + middle * 8);
				if (at < size)
					snprintf(game->name, sizeof(game->name), "%s", names + at);
				break;
			}
			if (crc < game->crc)
				low = middle + 1;
			else
				high = middle;
		}
		if (game->name[0])
			continue;
		// A translation, or somebody's own: the file's name, tidied.
		snprintf(game->name, sizeof(game->name), "%.*s", (int)sizeof(game->name) - 1, strrchr(game->path, '/') + 1);
		char *dot = strrchr(game->name, '.');
		if (dot && dot != game->name)
			*dot = '\0';
		for (char *c = game->name; *c; c++)
			if (*c == '_')
				*c = ' ';
	}
	free(names);
}

// ---------------------------------------------------------------------------
// the pages
// ---------------------------------------------------------------------------

// "Tetris (World) (Rev 1) [!]" is Tetris, and under it "World, Rev 1".
static void game_line(const game_t *game) {
	char name[128], note[128] = "";
	snprintf(name, sizeof(name), "%s", game->name);
	size_t from = 1, length = 0;
	while (name[from] && !(name[from] == ' ' && (name[from + 1] == '(' || name[from + 1] == '[')))
		from++;
	if (!name[0] || !name[from])
		from = strlen(name);
	for (const char *c = name + from; *c; c++) {
		if (*c != '(' && *c != '[')
			continue;
		const char *in = ++c;
		for (int deep = 1; *c; c++) { // "[T+Rus1.0 PSCD (14.02.2015)]" is one
			deep += *c == '(' || *c == '[' ? 1 : *c == ')' || *c == ']' ? -1 : 0;
			if (!deep)
				break;
		}
		if (c > in && *in != '!' && length + (size_t)(c - in) + 3 < sizeof(note))
			length += (size_t)snprintf(note + length, sizeof(note) - length, "%s%.*s", length ? ", " : "", (int)(c - in), in);
		if (!*c)
			break;
	}
	name[from] = '\0';
	page_open(NULL, '{');
	page_text("title", "%s", name);
	if (note[0])
		page_text("note", "%s", note);
	page_text("screen", "%s", game->path);
	page_close();
}

// A letter as it is written large, of one or two bytes; "" for what is not a letter.
static void letter_of(const char *name, char out[3]) {
	const uint8_t *c = (const uint8_t *)name;
	uint32_t code = c[0];
	out[0] = out[1] = out[2] = '\0';
	if ((c[0] == 0xd0 || c[0] == 0xd1) && c[1]) {
		code = (uint32_t)(c[0] & 0x1f) << 6 | (c[1] & 0x3f);
		code -= code >= 0x430 && code <= 0x44f ? 0x20 : code == 0x451 ? 0x50 : 0;
		if (code >= 0x401 && code <= 0x42f) {
			out[0] = (char)(0xc0 | code >> 6);
			out[1] = (char)(0x80 | (code & 0x3f));
		}
		return;
	}
	if ((code | 0x20) >= 'a' && (code | 0x20) <= 'z')
		out[0] = (char)(code & ~0x20u);
}

static bool has(const char *name, const char *words) {
	char all[2][256];
	for (int i = 0; i < 2; i++) { // the letters of both alphabets as they are written small
		const uint8_t *in = (const uint8_t *)(i ? words : name);
		size_t to = 0;
		for (; *in && to < sizeof(all[i]) - 2; in++) {
			if (*in == 0xd0 && in[1] >= 0x90 && in[1] <= 0xaf) {
				uint32_t code = (0x400u | (in[1] & 0x3fu)) + 0x20;
				all[i][to++] = (char)(0xc0 | code >> 6);
				all[i][to++] = (char)(0x80 | (code & 0x3f));
				in++;
			} else
				all[i][to++] = (char)(*in >= 'A' && *in <= 'Z' ? *in | 0x20 : *in);
		}
		all[i][to] = '\0';
	}
	for (char *word = strtok(all[1], " "); word; word = strtok(NULL, " "))
		if (!strstr(all[0], word))
			return false;
	return true;
}

static void heading(const char *text) {
	page_open(NULL, '{');
	page_text("title", "%s", text);
	page_flag("heading", true);
	page_close();
}

static int recent_lines(int shelf) {
	char path[900];
	snprintf(path, sizeof(path), "%s/recent", sonix_data());
	char *recent = sonix_read(path, NULL);
	int shown = 0;
	for (char *line = recent; line && *line && shown < RECENT;) {
		char *end = strchr(line, '\n');
		if (end)
			*end = '\0';
		for (int i = 0; i < count; i++)
			if (games[i].shelf == shelf && !strcmp(games[i].path, line)) {
				if (!shown++)
					heading(CR(C_RECENT));
				game_line(&games[i]);
				break;
			}
		line = end ? end + 1 : NULL;
	}
	free(recent);
	return shown;
}

static void list(const console_games_t *of, int shelf, int argc, char **argv) {
	const char *open = argc > 1 ? argv[1] : "", *letter = !strncmp(open, "letter:", 7) ? open + 7 : NULL, *words = !strcmp(open, "find") && argc > 2 ? argv[2] : NULL;
	what = of;
	games = calloc(GAMES, sizeof(*games));
	if (!games)
		return;
	shelf = shelf < 0 || shelf >= of->shelves ? 0 : shelf;
	for (int i = 0; i < of->shelves; i++)
		collect(of->shelf[i].folder, i, 3);
	if (of->named)
		read_them();
	name_them();
	qsort(games, (size_t)count, sizeof(*games), by_name);
	int here = 0, found = 0;
	for (int i = 0; i < count; i++)
		here += games[i].shelf == shelf;

	if (letter || words) {
		page_text("title", "%s", letter && !letter[0] ? "#" : letter ? letter : words);
		page_open("items", '[');
		for (int i = 0; i < count; i++) {
			char first[3];
			letter_of(games[i].name, first);
			if (games[i].shelf == shelf && (letter ? !strcmp(first, letter) : has(games[i].name, words)) && found++ < 3 * AT_ONCE)
				game_line(&games[i]);
		}
		page_close();
		if (!found)
			page_text("text", "%s", CR(C_NOTHING));
		return;
	}

	if (of->shelves > 1) {
		page_open("tabs", '[');
		for (int i = 0; i < of->shelves; i++) {
			page_open(NULL, '{');
			page_text("title", "%s", of->shelf[i].title);
			page_text("open", "shelf:%d", i);
			page_flag("chosen", i == shelf);
			page_close();
		}
		page_close();
	}
	page_text("settings", "settings");
	if (unread) {
		page_text("text", "%s %d / %d", CR(C_LOOKING), count - unread, count);
		page_number("refresh", 1);
	} else if (!here)
		page_text("text", "%s", of->shelf[shelf].empty);

	if (here > AT_ONCE) {
		page_open("field", '{');
		page_text("hint", "%s", CR(C_FIND));
		page_text("open", "find");
		page_close();
	}
	page_open("items", '[');
	if (recent_lines(shelf) || here > AT_ONCE)
		heading(CR(C_ALL));
	for (int i = 0, some; i < count && here > AT_ONCE; i += some) {
		char first[3], next[3];
		letter_of(games[i].name, first);
		int mine = 0;
		for (some = 0; i + some < count; some++) {
			letter_of(games[i + some].name, next);
			if (strcmp(first, next))
				break;
			mine += games[i + some].shelf == shelf;
		}
		if (!mine)
			continue;
		page_open(NULL, '{');
		page_text("title", "%s", first[0] ? first : "#");
		page_text("value", "%d", mine);
		page_text("open", "letter:%s", first);
		page_close();
	}
	for (int i = 0; i < count && here <= AT_ONCE; i++)
		if (games[i].shelf == shelf)
			game_line(&games[i]);
	page_close();
}

static void settings_page(const console_setting_t *settings, int many) {
	page_text("title", "%s", CR(C_SETTINGS));
	page_open("items", '[');
	for (int i = 0; i < many; i++) {
		const console_setting_t *one = &settings[i];
		page_open(NULL, '{');
		page_text("title", "%s", one->title);
		if (one->note)
			page_text("note", "%s", one->note);
		if (one->many) {
			page_text("open", "set:%s:", one->name);
			page_number("chosen", console_chosen(one));
			page_open("choices", '[');
			for (int k = 0; k < one->many; k++)
				page_text(NULL, "%s", one->value(k));
			page_close();
		} else {
			page_text("open", "set:%s", one->name);
			page_flag("switch", console_chosen(one) != 0);
		}
		page_close();
	}
	page_close();
}

int console_page(int argc, char **argv, const console_games_t *games, const console_setting_t *settings, int many) {
	const char *open = argc > 1 ? argv[1] : "";
	page_open(NULL, '{');
	if (!strncmp(open, "set:", 4)) {
		for (int i = 0; i < many; i++) {
			size_t length = strlen(settings[i].name);
			if (strncmp(open + 4, settings[i].name, length) || (open[4 + length] && open[4 + length] != ':'))
				continue;
			console_chosen_put(&settings[i], settings[i].many ? atol(open + 4 + length + 1) : !console_chosen(&settings[i]));
		}
	}
	if (!strncmp(open, "set", 3)) {
		settings_page(settings, many);
		return page_end();
	}
	if (!strncmp(open, "shelf:", 6))
		sonix_setting_put("tab", atol(open + 6));
	list(games, (int)sonix_setting("tab", 0), argc, argv);
	return page_end();
}
