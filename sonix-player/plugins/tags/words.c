#include "words.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../sdk/sonix.h"
#include "src/system/core/json.h"

#define SLACK 2			 // seconds one record of a song may differ from another and be the same
#define LONGEST (20 * 60) // what goes on for longer is no song

// ---------------------------------------------------------------------------
// beside the track
// ---------------------------------------------------------------------------

static const char *stem_of(const char *path) {
	const char *name = file_name(path), *dot = strrchr(name, '.');
	return say("%.*s", dot && dot != name ? (int)(dot - path) : (int)strlen(path), path);
}

static bool there(const char *path) { return access(on_card(path), R_OK) == 0; }

bool words_beside(const char *path) { return there(say("%s.lrc", stem_of(path))); }

// "[01:02.34]" at `at`: its length, 0 when it is something else.
static size_t stamp(const char *at) {
	size_t i = 1, figures = strspn(at + (*at == '['), "0123456789");
	if (*at != '[' || !figures || at[i + figures] != ':' || !isdigit((unsigned char)at[i + figures + 1]))
		return 0;
	i += figures + 1;
	i += strspn(at + i, "0123456789.:");
	return at[i] == ']' ? i + 1 : 0;
}

static bool timed(const char *text) {
	for (const char *line = text; line; line = strchr(line, '\n')) {
		line += strspn(line, "\r\n\t ");
		if (stamp(line))
			return true;
	}
	return false;
}

void words_have(const char *path, const tags_t *tags, words_have_t *out) {
	char folder[PATH_SIZE];
	memset(out, 0, sizeof(*out));
	folder_of(path, folder);
	const char *title = tags && !strchr(tags->text[TAG_TITLE], '/') ? tags->text[TAG_TITLE] : "";
	const char *stem[2] = {stem_of(path), title[0] ? say("%s%s%s", folder, folder[0] ? "/" : "", title) : NULL};
	for (int pass = 0; pass < 2 && !out->kind; pass++) {
		for (int i = 0; i < 2 && !out->kind; i++) {
			const char *file = stem[i] ? say("%s.%s", stem[i], pass ? "txt" : "lrc") : NULL;
			if (file && there(file)) {
				out->kind = pass ? WORDS_TXT : WORDS_LRC;
				snprintf(out->file, sizeof(out->file), "%s", file);
			}
		}
		if (!pass && !out->kind && tags && tags->words)
			out->kind = WORDS_INSIDE;
	}
	char *text = out->kind == WORDS_LRC ? sonix_read(on_card(out->file), NULL) : NULL;
	out->timed = text && timed(text);
	free(text);
}

bool words_save(const char *path, const char *text) {
	size_t size = strlen(text);
	while (size && isspace((unsigned char)text[size - 1]))
		size--;
	char *all = malloc(size + 2);
	if (!all)
		return false;
	memcpy(all, text, size);
	all[size] = '\n';
	bool well = size && sonix_write(on_card(say("%s.lrc", stem_of(path))), all, size + 1);
	free(all);
	return well;
}

char *lyrics_plain(const char *text) {
	char *out = malloc(strlen(text) + 2), *to = out;
	for (const char *line = text; out && line;) {
		const char *end = strchr(line, '\n'), *from = line;
		size_t length = end ? (size_t)(end - line) : strlen(line), skip;
		const char *stop = line + length;
		while (from < stop && (skip = stamp(from)) && from + skip <= stop) {
			from += skip;
			from += strspn(from, " \t");
		}
		// "[ar:Kino]": of the file, and not of the song.
		bool head = from == line && *from == '[' && isalpha((unsigned char)from[1]) && memchr(from, ':', length) && stop > line && stop[stop[-1] == '\r' ? -2 : -1] == ']';
		while (stop > from && isspace((unsigned char)stop[-1]))
			stop--;
		if (!head && !(stop == from && (to == out || (to - out > 1 && to[-1] == '\n' && to[-2] == '\n')))) {
			memcpy(to, from, (size_t)(stop - from));
			to += stop - from;
			*to++ = '\n';
		}
		line = end ? end + 1 : NULL;
	}
	while (out && to > out && to[-1] == '\n')
		to--;
	if (out)
		*to = '\0';
	return out;
}

// ---------------------------------------------------------------------------
// asking
// ---------------------------------------------------------------------------

// As a part of an address no longer than `most`, cut between two words.
static const char *asked(const char *text, size_t most) {
	static char out[3][900];
	static int next;
	char cut[300];
	char *to = out[next++ % 3];
	snprintf(cut, sizeof(cut), "%s", text);
	for (;;) {
		address_words(cut, to, sizeof(out[0]));
		char *space = strrchr(cut, ' ');
		if (strlen(to) <= most || !space)
			return to;
		*space = '\0';
	}
}

// Of "A; B", "A feat. B" and "A / B" the first: whole lists are seldom known.
static void first_of(const char *artist, char out[256]) {
	static const char *const ENDS[] = {"; ", ";", " feat", " ft.", " ft ", " featuring", " / ", " & ", ", "};
	snprintf(out, 256, "%s", artist);
	for (size_t i = 0; i < sizeof(ENDS) / sizeof(ENDS[0]); i++) {
		char *at = strcasestr(out, ENDS[i]);
		if (at && at > out)
			*at = '\0';
	}
}

bool words_senseless(const song_about_t *about) {
	static const char *const WITHOUT[] = {"instrumental", "karaoke", "инструментал", "караоке", "минусовка"};
	char name[256];
	if (!about->title[0] || nobody(about->artist) || about->seconds > LONGEST)
		return true;
	// Folding would take out what is in brackets, and there it stands.
	snprintf(name, sizeof(name), "%s", about->title);
	for (char *c = name; *c; c++)
		if (strchr("()[]", *c))
			*c = ' ';
	char plain[256];
	name_fold(name, plain, sizeof(plain));
	for (size_t i = 0; i < sizeof(WITHOUT) / sizeof(WITHOUT[0]); i++)
		if (strstr(plain, WITHOUT[i]))
			return true;
	return false;
}

const char *lrclib_exact(const song_about_t *about) {
	const char *title = asked(about->title, 480), *artist = asked(about->artist, 360);
	return about->seconds ? say("https://lrclib.net/api/get?track_name=%s&artist_name=%s&duration=%d", title, artist, about->seconds) : say("https://lrclib.net/api/get?track_name=%s&artist_name=%s", title, artist);
}

const char *lrclib_tags(const song_about_t *about) {
	char title[200], artist[256];
	words_join(title, sizeof(title), "", about->title); // without what is in brackets
	first_of(about->artist, artist);
	return say("https://lrclib.net/api/search?track_name=%s&artist_name=%s", asked(title, 480), asked(artist, 360));
}

const char *lrclib_free(const char *words) { return say("https://lrclib.net/api/search?q=%s", asked(words, 840)); }

// ---------------------------------------------------------------------------
// what came
// ---------------------------------------------------------------------------

bool lyrics_load(lyrics_t *out) {
	size_t size, head = offsetof(lyrics_t, one);
	char *all = sonix_read(in_data("lyrics"), &size);
	memset(out, 0, sizeof(*out));
	bool well = all && size >= head;
	if (well)
		memcpy(out, all, head);
	size_t list = well && out->count >= 0 && out->count <= LYRICS_MOST ? (size_t)out->count * sizeof(lyric_t) : size;
	well = well && head + list <= size;
	if (well) {
		memcpy(out->one, all + head, list);
		put(&out->text, all + head + list, size - head - list);
		put(&out->text, "", 1);
		for (int i = 0; i < out->count; i++)
			well = well && (size_t)out->one[i].at + out->one[i].size < out->text.size && !out->text.at[out->one[i].at + out->one[i].size];
	}
	if (!well)
		out->count = 0, out->path[0] = '\0';
	free(all);
	return well;
}

void lyrics_keep(const lyrics_t *lyrics) {
	bytes_t out = {0};
	put(&out, lyrics, offsetof(lyrics_t, one));
	put(&out, lyrics->one, (size_t)lyrics->count * sizeof(lyric_t));
	put(&out, lyrics->text.at, lyrics->text.size);
	if (!out.failed)
		sonix_write(in_data("lyrics"), out.at, out.size);
	free(out.at);
}

const char *lyric_text(const lyrics_t *lyrics, int at) { return (const char *)lyrics->text.at + lyrics->one[at].at; }

static char *record_text(const json_doc_t *doc, int record, const char *key) {
	int it = json_get(doc, record, key);
	char *text = it >= 0 && doc->toks[it].type == JSON_STRING ? malloc((size_t)(doc->toks[it].end - doc->toks[it].start) + 1) : NULL;
	if (text && (!json_str(doc, it, text, (size_t)(doc->toks[it].end - doc->toks[it].start) + 1) || !text[strspn(text, " \r\n\t")])) {
		free(text);
		text = NULL;
	}
	return text;
}

static void record_read(const json_doc_t *doc, int record, lyrics_t *out) {
	char *text = record_text(doc, record, "syncedLyrics");
	lyric_t one = {.timed = text != NULL};
	if (!text)
		text = record_text(doc, record, "plainLyrics");
	if (!text) {
		out->voiceless = out->voiceless || json_obj_bool(doc, record, "instrumental", false);
		return;
	}
	json_obj_str(doc, record, "trackName", one.title, sizeof(one.title));
	json_obj_str(doc, record, "artistName", one.artist, sizeof(one.artist));
	json_obj_str(doc, record, "albumName", one.album, sizeof(one.album));
	if (!strcmp(one.album, "null"))
		one.album[0] = '\0';
	double seconds = json_double(doc, json_get(doc, record, "duration"), 0);
	one.seconds = seconds > 0 && seconds < 360000 ? (int)(seconds + 0.5) : 0;
	one.at = (uint32_t)out->text.size;
	one.size = (uint32_t)strlen(text);
	// The same again, from another copy of the album: one is enough.
	bool again = out->count == LYRICS_MOST;
	for (int i = 0; i < out->count && !again; i++)
		again = out->one[i].seconds == one.seconds && out->one[i].size == one.size && !strcmp(lyric_text(out, i), text);
	if (!again) {
		put(&out->text, text, one.size + 1);
		if (!out->text.failed)
			out->one[out->count++] = one;
	}
	free(text);
}

bool lyrics_read(const char *answer, lyrics_t *out) {
	json_doc_t doc;
	if (!answer || !json_parse(answer, &doc))
		return false;
	int root = json_root(&doc);
	bool list = root >= 0 && doc.toks[root].type == JSON_ARRAY, one = root >= 0 && doc.toks[root].type == JSON_OBJECT;
	for (int i = 0; list && i < json_len(&doc, root); i++)
		record_read(&doc, json_at(&doc, root, i), out);
	if (one)
		record_read(&doc, root, out);
	json_free(&doc);
	return list || one;
}

bool lyric_fits(const lyric_t *one, int seconds) { return seconds > 0 && one->seconds > 0 && abs(one->seconds - seconds) <= SLACK; }

static bool by_same(const lyric_t *one, const song_about_t *about) {
	char first[256], theirs[256];
	first_of(about->artist, first);
	first_of(one->artist, theirs);
	return name_same(one->artist, about->artist) || name_same(theirs, first);
}

// The length above all, then the times, the album, the name; a nearer length before a
// further one.
static int likely(const lyric_t *one, const song_about_t *about) {
	int off = about->seconds && one->seconds ? abs(one->seconds - about->seconds) : 60;
	return (lyric_fits(one, about->seconds) ? 1000 : 0) + (one->timed ? 200 : 0) + (name_same(one->album, about->album) ? 100 : 0) + (name_same(one->title, about->title) && by_same(one, about) ? 400 : 0) + (off < 99 ? 99 - off : 0);
}

void lyrics_sort(lyrics_t *lyrics, const song_about_t *about) {
	for (int i = 1; i < lyrics->count; i++) {
		lyric_t one = lyrics->one[i];
		int at = i, is = likely(&one, about);
		for (; at > 0 && likely(&lyrics->one[at - 1], about) < is; at--)
			lyrics->one[at] = lyrics->one[at - 1];
		lyrics->one[at] = one;
	}
}

int lyrics_sure(const lyrics_t *lyrics, const song_about_t *about) {
	int best = -1;
	for (int i = 0; i < lyrics->count; i++) {
		const lyric_t *one = &lyrics->one[i];
		if (name_same(one->title, about->title) && by_same(one, about) && (best < 0 || likely(one, about) > likely(&lyrics->one[best], about)))
			best = i;
	}
	return best;
}
