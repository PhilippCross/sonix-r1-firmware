// The list of films: what is on the card, how far each was watched.
//
//   ""             the films, and the folders they are in
//   dir:<folder>   one of these folders
//   settings, set:<name>:<number>

#include <ctype.h>
#include <dirent.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "notes.h"
#include "texts.h"

#define DEEPER 4		 // folders inside each other
#define LOOK_US 1300000	 // of looking into films, before the page is shown as it is
#define LOOK_ONE_MS 7000 // at one of them: some are broken
#define CONTINUED 3

typedef struct {
	note_t *note;
	char folder[300]; // inside "Video", as it is shown: "A series/Season 1"
} film_t;

static film_t films[NOTES];
static int count;

static bool is_film(const char *name) {
	static const char *const ENDINGS[] = {".mp4", ".m4v", ".mov", ".mkv", ".avi", ".mpg", ".mpeg", ".ts"};
	const char *dot = strrchr(name, '.');
	for (size_t i = 0; dot && i < sizeof(ENDINGS) / sizeof(*ENDINGS); i++)
		if (!strcasecmp(dot, ENDINGS[i]))
			return true;
	return false;
}

// Where films are looked for, in the root of the card. A PSP has folders of numbers in
// MP_ROOT, which say nothing to anybody.
static bool is_theirs(const char *name) {
	static const char *const NAMES[] = {"Video", "Videos", "Movies", "Films", "MP_ROOT", "Видео", "видео", "ВИДЕО", "Фильмы", "фильмы", "ФИЛЬМЫ"};
	for (size_t i = 0; i < sizeof(NAMES) / sizeof(*NAMES); i++)
		if (!strcasecmp(name, NAMES[i]))
			return true;
	return false;
}

// `inside`: the folder as it is shown; NULL for the root of the card, where only the
// folders that are for films are gone into.
static void collect(const char *folder, const char *inside, bool flat, int deeper) {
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
			const bool numbers = flat || !strcasecmp(one->d_name, "MP_ROOT");
			if (inside && !numbers && snprintf(shown, sizeof(shown), "%s%s%s", inside, inside[0] ? "/" : "", one->d_name) >= (int)sizeof(shown))
				continue;
			if (deeper)
				collect(path, shown, numbers, deeper - 1);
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

// "Part 2" is before "Part 10".
static int natural(const char *a, const char *b) {
	const char *x = a, *y = b;
	while (*x && *y) {
		if (isdigit((unsigned char)*x) && isdigit((unsigned char)*y)) {
			char *x_end, *y_end;
			const unsigned long m = strtoul(x, &x_end, 10), n = strtoul(y, &y_end, 10);
			if (m != n)
				return m < n ? -1 : 1;
			x = x_end, y = y_end;
			continue;
		}
		const int c = tolower((unsigned char)*x), d = tolower((unsigned char)*y);
		if (c != d)
			return c - d;
		x++, y++;
	}
	return *x || *y ? (*x ? 1 : -1) : strcmp(a, b);
}

static int by_name(const void *a, const void *b) {
	const film_t *x = a, *y = b;
	char m[160], n[160];
	const int way = natural(x->folder, y->folder);
	if (way)
		return way;
	note_name(x->note, m);
	note_name(y->note, n);
	const int names = natural(m, n);
	return names ? names : strcmp(x->note->path, y->note->path);
}

// ---------------------------------------------------------------------------
// looking into them: with the player's own program, which has ffmpeg in it
// ---------------------------------------------------------------------------

static bool ask(const note_t *note, char *out, size_t size) {
	char program[900], full[900];
	int ends[2];
	snprintf(program, sizeof(program), "%s/video_play", sonix_own());
	snprintf(full, sizeof(full), "%s/%s", sonix_card(), note->path);
	const char *poster = note_poster(note);
	if (pipe(ends))
		return false;
	const pid_t pid = fork();
	if (!pid) {
		dup2(ends[1], 1);
		close(ends[0]);
		close(ends[1]);
		execl(program, program, "-look", full, poster, (char *)NULL);
		_exit(127);
	}
	close(ends[1]);
	size_t length = 0;
	const int64_t until = sonix_now_us() + LOOK_ONE_MS * 1000LL;
	while (pid > 0 && length + 1 < size) {
		struct pollfd on = {.fd = ends[0], .events = POLLIN};
		const int64_t left = until - sonix_now_us();
		if (left <= 0 || poll(&on, 1, (int)(left / 1000) + 1) <= 0)
			break;
		const ssize_t got = read(ends[0], out + length, size - 1 - length);
		if (got <= 0)
			break;
		length += (size_t)got;
	}
	out[length] = '\0';
	close(ends[0]);
	if (pid > 0) {
		if (!length)
			kill(pid, SIGKILL);
		waitpid(pid, NULL, 0);
	}
	return length > 0;
}

static void look_into(note_t *note) {
	char said[400];
	int look = 0, at = 0;
	note->look = LOOK_NO_POSTER; // if there is no answer it is not asked again
	if (!ask(note, said, sizeof(said)) || sscanf(said, "%d %d %d %ld %7s %n", &look, &note->width, &note->height, &note->length, note->codec, &at) < 5)
		return;
	note->look = look;
	said[strcspn(said, "\n")] = '\0';
	if (at)
		snprintf(note->title, sizeof(note->title), "%.*s", (int)sizeof(note->title) - 1, said + at);
}

// ---------------------------------------------------------------------------
// the pages
// ---------------------------------------------------------------------------

static void time_text(char *out, size_t size, long seconds) {
	const int minutes = (int)((seconds + 30) / 60);
	if (minutes >= 60)
		snprintf(out, size, T(T_HOURS), minutes / 60, minutes % 60);
	else
		snprintf(out, size, T(T_MINUTES), minutes ? minutes : 1);
}

static void heading(const char *text) {
	page_open(NULL, '{');
	page_text("title", "%s", text);
	page_flag("heading", true);
	page_close();
}

static void film_line(const film_t *film) {
	const note_t *note = film->note;
	char name[160], note_text[256] = "", time[64] = "";
	note_name(note, name);
	page_open(NULL, '{');
	page_text("title", "%s", name);
	if (note->length)
		time_text(time, sizeof(time), note->at ? note->length - note->at : note->length);
	const bool cannot = note->look >= LOOK_LARGE;
	if (note->look == LOOK_LARGE)
		snprintf(note_text, sizeof(note_text), T(T_LARGE), note->width, note->height);
	else if (note->look == LOOK_CODEC)
		snprintf(note_text, sizeof(note_text), T(T_CODEC), note->codec);
	else if (note->look == LOOK_STRANGE)
		snprintf(note_text, sizeof(note_text), "%s", T(T_STRANGE));
	else if (note->at && time[0])
		snprintf(note_text, sizeof(note_text), T(T_LEFT), time);
	else if (note->seen)
		snprintf(note_text, sizeof(note_text), "%s%s%s", time, time[0] ? " · " : "", T(T_SEEN));
	else if (time[0])
		snprintf(note_text, sizeof(note_text), "%s · %d × %d", time, note->width, note->height);
	if (note_text[0])
		page_text("note", "%s", note_text);
	if (note->look == LOOK_FINE) {
		const char *poster = note_poster(note);
		const size_t root = strlen(sonix_card());
		if (!strncmp(poster, sonix_card(), root) && poster[root] == '/')
			page_text("cover", "%s", poster + root + 1);
	}
	if (note->at && note->length)
		page_number("share", note->at * 100 / note->length);
	if (!cannot)
		page_text("screen", "%s", note->path);
	page_close();
}

// What was begun and not finished, the last one first; and when that one is finished,
// what comes after it.
static int continued(film_t *out[CONTINUED]) {
	film_t *last = NULL;
	int many = 0;
	for (int i = 0; i < count; i++)
		if (films[i].note->when && (!last || films[i].note->when > last->note->when))
			last = &films[i];
	if (last && last->note->seen && !last->note->at) {
		film_t *next = last + 1;
		if (next < films + count && last->folder[0] && !strcmp(next->folder, last->folder) && !next->note->seen && next->note->look < LOOK_LARGE)
			out[many++] = next;
	}
	for (long before = 0; many < CONTINUED;) {
		film_t *best = NULL;
		for (int i = 0; i < count; i++) {
			const note_t *note = films[i].note;
			if (note->at && (!before || note->when < before) && (!best || note->when > best->note->when))
				best = &films[i];
		}
		if (!best)
			break;
		before = best->note->when;
		if (!many || out[0] != best)
			out[many++] = best;
	}
	return many;
}

// The part of `folder` just under `in`, when it is under it.
static bool under(const char *folder, const char *in, char out[300]) {
	const size_t length = strlen(in);
	if (strncmp(folder, in, length) || (length && folder[length] && folder[length] != '/'))
		return false;
	folder += length + (length && folder[length] == '/');
	snprintf(out, 300, "%.*s", (int)strcspn(folder, "/"), folder);
	return true;
}

static void list(const char *in) {
	film_t *first[CONTINUED];
	char posters[900], sub[300];
	collect("", NULL, false, DEEPER);
	qsort(films, (size_t)count, sizeof(*films), by_name);
	const int begun = in[0] ? 0 : continued(first);

	snprintf(posters, sizeof(posters), "%s/posters", sonix_data());
	mkdir(posters, 0755);
	const int64_t until = sonix_now_us() + LOOK_US;
	int here = 0, looked = 0;
	for (int i = -begun; i < count; i++) {
		film_t *film = i < 0 ? first[i + begun] : &films[i];
		const bool mine = i < 0 || !strcmp(film->folder, in);
		if (mine && !film->note->look && sonix_now_us() < until)
			look_into(film->note);
		here += mine && i >= 0;
		looked += mine && i >= 0 && film->note->look;
	}
	notes_write();
	if (!count) {
		page_text("text", "%s\n\n%s", T(T_EMPTY), T(T_HINT));
		page_text("settings", "settings");
		return;
	}
	if (in[0])
		page_text("title", "%s", strrchr(in, '/') ? strrchr(in, '/') + 1 : in);
	else
		page_text("settings", "settings");
	if (looked < here) {
		page_text("text", T(T_POSTERS), looked, here);
		page_number("refresh", 1);
	}
	page_open("items", '[');
	if (begun) {
		heading(T(T_CONTINUE));
		for (int i = 0; i < begun; i++)
			film_line(first[i]);
		heading(T(T_ALL));
	}
	for (int i = 0, some; i < count; i += some) {
		char next[300];
		int seen = 0;
		some = 1;
		if (!under(films[i].folder, in, sub) || !sub[0])
			continue;
		for (some = 0; i + some < count && under(films[i + some].folder, in, next) && !strcmp(sub, next); some++)
			seen += films[i + some].note->seen;
		page_open(NULL, '{');
		page_text("title", "%s", sub);
		if (seen)
			page_text("value", "%d / %d", seen, some);
		else
			page_text("value", "%d", some);
		page_text("open", "dir:%s%s%s", in, in[0] ? "/" : "", sub);
		page_close();
	}
	for (int i = 0; i < count; i++)
		if (!strcmp(films[i].folder, in))
			film_line(&films[i]);
	page_close();
}

static void choice(const char *title, const char *name, long chosen, const char *const *of, int many) {
	page_open(NULL, '{');
	page_text("title", "%s", title);
	page_text("open", "set:%s:", name);
	page_number("chosen", chosen);
	page_open("choices", '[');
	for (int i = 0; i < many; i++)
		page_text(NULL, "%s", of[i]);
	page_close();
	page_close();
}

static void settings(void) {
	const long side = sonix_setting("side", 1);
	page_text("title", "%s", T(T_SETTINGS));
	page_open("items", '[');
	choice(T(T_SIDE), "side", side > 0 ? 0 : side ? 1 : 2, (const char *const[]){T(T_LYING), T(T_OTHER), T(T_STANDING)}, 3);
	choice(T(T_FRAME), "fill", sonix_setting("fill", 0) != 0, (const char *const[]){T(T_WHOLE), T(T_FULL)}, 2);
	page_close();
	page_text("note", "%s", T(T_HINT));
}

int main(int argc, char **argv) {
	const char *open = argc > 1 ? argv[1] : "";
	page_open(NULL, '{');
	if (!strncmp(open, "set:side:", 9)) {
		const long which = atol(open + 9);
		sonix_setting_put("side", which == 1 ? -1 : which == 2 ? 0 : 1);
	} else if (!strncmp(open, "set:fill:", 9))
		sonix_setting_put("fill", atol(open + 9) != 0);
	if (!strncmp(open, "set", 3))
		settings();
	else
		list(!strncmp(open, "dir:", 4) ? open + 4 : "");
	return page_end();
}
