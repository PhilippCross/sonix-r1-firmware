// The list of films: what is on the card, how far each was watched.
//
//   ""             what was begun, the series, the films in none
//   dir:<folder>   a series that is a folder, or a season in it
//   by:<name>      a series gathered from files of one name (shelf.c)
//   settings, set:<name>:<number>, set:gather

#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "notes.h"
#include "shelf.h"
#include "texts.h"

#define LOOK_US 1300000	 // of looking into films, before the page is shown as it is
#define LOOK_ONE_MS 7000 // at one of them: some are broken
#define CONTINUED 3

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

static int count; // of the films on the shelf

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

// A line of the page: a film, or several that are a series or one season of it.
typedef struct {
	int first, many; // on the shelf
	char open[320];	 // "" for a film
	char title[300];
	int seen;
	long when;	   // something of it was watched last
	film_t *where; // to go on with, NULL: nothing was begun, or all of it was seen
	film_t *face;  // whose picture it has
} entry_t;

static entry_t entries[NOTES];
static int entry_count;

// Of some films the one to go on with: the one left in the middle, or what comes after the
// one seen to its end.
static film_t *where_in(int first, int many, long *when) {
	film_t *const from = shelf_at(first), *last = NULL;
	for (film_t *film = from; film < from + many; film++)
		if (film->note->when && (film->note->at || film->note->seen) && (!last || film->note->when > last->note->when))
			last = film;
	*when = last ? last->note->when : 0;
	if (!last || last->note->at)
		return last;
	film_t *next = shelf_next(last);
	while (next && ((next->note->seen && !next->note->at) || next->note->look >= LOOK_LARGE))
		next = shelf_next(next);
	return next >= from && next < from + many ? next : NULL;
}

static void entry_add(int first, int many, const char *how, const char *open, const char *title) {
	entry_t *entry = &entries[entry_count++];
	film_t *const from = shelf_at(first);
	memset(entry, 0, sizeof(*entry));
	entry->first = first;
	entry->many = many;
	if (many > 1) // a film in a folder of its own is a film
		snprintf(entry->open, sizeof(entry->open), "%s%s", how, open);
	snprintf(entry->title, sizeof(entry->title), "%s", many > 1 ? title : how[0] ? from->same : "");
	for (int i = 0; i < many; i++)
		entry->seen += from[i].note->seen && !from[i].note->at;
	entry->where = where_in(first, many, &entry->when);
	entry->face = entry->where ? entry->where : from;
	for (int i = 0; i < many && entry->face->note->look > LOOK_FINE; i++)
		entry->face = &from[i];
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

// On the first page the series come before the films, all by their names. In a series the
// parts come as they are on the shelf, and then what else is in folders there.
static bool on_top;
static int by_line(const void *a, const void *b) {
	const entry_t *x = a, *y = b;
	if (!x->open[0] != !y->open[0])
		return !x->open[0] == on_top ? 1 : -1;
	const int way = shelf_natural(x->title, y->title);
	return way ? way : x->first - y->first;
}

// What there is in a folder; or, with `name`, of that name among those in none.
static void plan(const char *in, const char *name) {
	entry_count = 0;
	for (int i = 0, some; i < count; i += some) {
		char sub[300], next[300], title[300], path[310];
		const film_t *film = shelf_at(i);
		some = 1;
		if (name) {
			if (!film->folder[0] && film->numbered && !strcmp(film->same, name))
				entry_add(i, 1, "", "", "");
			continue;
		}
		if (!under(film->folder, in, sub))
			continue;
		if (sub[0]) {
			while (i + some < count && under(shelf_at(i + some)->folder, in, next) && !strcmp(sub, next))
				some++;
			snprintf(path, sizeof(path), "%s%s%s", in, in[0] ? "/" : "", sub);
			shelf_title(sub, title);
			entry_add(i, some, "dir:", path, title);
		} else if (!in[0] && film->numbered) {
			while (i + some < count && !shelf_at(i + some)->folder[0] && !strcmp(shelf_at(i + some)->same, film->same))
				some++;
			shelf_series(film, title);
			entry_add(i, some, "by:", film->same, title);
		} else
			entry_add(i, 1, in[0] ? "" : "by:", "", "");
	}
	on_top = !in[0];
	qsort(entries, (size_t)entry_count, sizeof(*entries), by_line);
}

static void name_of(const film_t *film, char out[240]) { shelf_name(film, T(T_EPISODE), T(T_SEASON), out); }

static void cover(const note_t *note) {
	const char *poster = note_poster(note);
	const size_t root = strlen(sonix_card());
	if (note->look == LOOK_FINE && !strncmp(poster, sonix_card(), root) && poster[root] == '/')
		page_text("cover", "%s", poster + root + 1);
}

// `series`: what it is of, where that is not to be seen otherwise. `in`: the page's folder.
static void film_line(const film_t *film, const char *series, const char *in) {
	const note_t *note = film->note;
	char name[560], note_text[256] = "", time[64] = "";
	const char *below = !strncmp(film->folder, in, strlen(in)) ? film->folder + strlen(in) : "";
	below += *below == '/';
	if (series && !in[0]) // "A series" is said already
		below += strcspn(below, "/"), below += *below == '/';
	char season[300] = "";
	if ((series || in[0]) && below[0])
		shelf_title(below, season);
	name_of(film, name + (season[0] ? snprintf(name, sizeof(name), "%s · ", season) : 0));
	page_open(NULL, '{');
	page_text("title", "%s", series ? series : name);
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
	else if (time[0] && series)
		snprintf(note_text, sizeof(note_text), "%s", time);
	else if (time[0])
		snprintf(note_text, sizeof(note_text), "%s · %d × %d", time, note->width, note->height);
	if (series)
		page_text("note", "%s%s%s%s%s", note->at ? "" : T(T_NEXT), note->at ? "" : ": ", name, note_text[0] ? " · " : "", note_text);
	else if (note_text[0])
		page_text("note", "%s", note_text);
	cover(note);
	if (note->at && note->length)
		page_number("share", note->at * 100 / note->length);
	if (!cannot)
		page_text("screen", "%s", note->path);
	page_close();
}

static void series_line(const entry_t *entry) {
	page_open(NULL, '{');
	page_text("title", "%s", entry->title);
	if (entry->seen)
		page_text("note", T(T_SEEN_OF), entry->seen, entry->many);
	else
		page_text("note", T(T_MANY), entry->many);
	cover(entry->face->note);
	if (entry->seen)
		page_number("share", entry->seen * 100L / entry->many);
	page_text("open", "%s", entry->open);
	page_close();
}

// What was begun and not finished, the last one first. Of a series there is one line.
static int begun_of(const entry_t *out[CONTINUED]) {
	int many = 0;
	for (int i = 0; i < entry_count; i++) {
		const entry_t *one = &entries[i];
		if (!one->where)
			continue;
		int at = many;
		while (at && out[at - 1]->when < one->when)
			at--;
		if (at == CONTINUED)
			continue;
		many += many < CONTINUED;
		for (int k = many - 1; k > at; k--)
			out[k] = out[k - 1];
		out[at] = one;
	}
	return many;
}

static void look_at(film_t *film, int64_t until, int *here, int *looked) {
	if (!film->note->look && sonix_now_us() < until)
		look_into(film->note);
	++*here;
	*looked += film->note->look != LOOK_NOT_YET;
}

// `in` for a folder, `name` for a series gathered by its name; neither for the first page.
static void list(const char *in, const char *name) {
	const entry_t *begun[CONTINUED];
	char posters[900], deeper[300], title[300] = "";
	long when = 0;
	const bool inside = in[0] || name;
	count = shelf_fill();
	if (!count) {
		page_text("text", "%s %s\n\n%s", T(T_EMPTY), T(T_FOLDERS), T(T_HINT));
		page_text("settings", "settings");
		return;
	}
	snprintf(posters, sizeof(posters), "%s/posters", sonix_data());
	mkdir(posters, 0755);
	if (in[0])
		shelf_title(strrchr(in, '/') ? strrchr(in, '/') + 1 : in, title);
	plan(in, name);
	while (in[0] && entry_count == 1 && !strncmp(entries[0].open, "dir:", 4)) { // nothing but a folder in it
		snprintf(deeper, sizeof(deeper), "%.299s", entries[0].open + 4);
		in = deeper;
		plan(in, name);
	}

	// A page of films shows a picture of each; of a series it is one.
	const int64_t until = sonix_now_us() + LOOK_US;
	int here = 0, looked = 0, before = 0;
	for (int i = 0; i < entry_count; i++)
		before += entries[i].face->note->look != LOOK_NOT_YET;
	for (int i = 0; i < entry_count; i++)
		look_at(entries[i].face, until, &here, &looked);
	notes_write();
	if (looked > before) { // a PSP's films have their names inside
		shelf_order();
		plan(in, name);
	}
	if (looked < here) {
		page_text("text", T(T_POSTERS), looked, here);
		page_number("refresh", 1);
	}
	if (name && entry_count)
		shelf_series(shelf_at(entries[0].first), title);
	if (inside)
		page_text("title", "%s", title);
	else
		page_text("settings", "settings");

	page_open("items", '[');
	int series = 0, first = count, end = 0, many = 0;
	for (int i = 0; i < entry_count; i++) {
		const int after = entries[i].first + entries[i].many;
		series += entries[i].open[0] != '\0';
		first = entries[i].first < first ? entries[i].first : first;
		end = after > end ? after : end;
	}
	if (inside) {
		const film_t *where = first < end ? where_in(first, end - first, &when) : NULL; // in whichever season
		if (where) {
			heading(T(T_CONTINUE));
			film_line(where, NULL, in);
			heading(T(T_EPISODES));
		}
	} else {
		many = begun_of(begun);
		if (many)
			heading(T(T_CONTINUE));
		for (int i = 0; i < many; i++)
			film_line(begun[i]->where, begun[i]->open[0] ? begun[i]->title : NULL, "");
		if (series && (many || series < entry_count))
			heading(T(T_SERIES));
	}
	for (int i = 0; i < entry_count; i++) {
		if (!inside && i == series && (series || many))
			heading(T(series ? T_FILMS : T_ALL));
		if (entries[i].open[0])
			series_line(&entries[i]);
		else
			film_line(shelf_at(entries[i].first), NULL, in);
	}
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
	page_open(NULL, '{');
	page_text("title", "%s", T(T_GATHER));
	page_text("note", "%s", T(T_GATHER_NOTE));
	page_text("open", "set:gather");
	page_flag("switch", sonix_setting("gather", 1) != 0);
	page_flag("stay", true);
	page_close();
	page_close();
	page_text("note", "%s\n\n%s", T(T_FOLDERS), T(T_HINT));
}

int main(int argc, char **argv) {
	const char *open = argc > 1 ? argv[1] : "";
	page_open(NULL, '{');
	if (!strncmp(open, "set:side:", 9)) {
		const long which = atol(open + 9);
		sonix_setting_put("side", which == 1 ? -1 : which == 2 ? 0 : 1);
	} else if (!strncmp(open, "set:fill:", 9))
		sonix_setting_put("fill", atol(open + 9) != 0);
	else if (!strcmp(open, "set:gather"))
		sonix_setting_put("gather", !sonix_setting("gather", 1));
	if (!strncmp(open, "set", 3))
		settings();
	else
		list(!strncmp(open, "dir:", 4) ? open + 4 : "", !strncmp(open, "by:", 3) ? open + 3 : NULL);
	return page_end();
}
