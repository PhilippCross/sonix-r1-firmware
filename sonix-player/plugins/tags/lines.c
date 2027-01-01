#include "lines.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../sdk/sonix.h"

#define FRESH 900 // seconds what was found is good for

void heading(const char *title) {
	page_open(NULL, '{');
	page_text("title", "%s", title);
	page_flag("heading", true);
	page_close();
}

void line_open(const char *title, const char *note, const char *open) {
	page_open(NULL, '{');
	page_text("title", "%s", title);
	if (note && note[0])
		page_text("note", "%s", note);
	if (open)
		page_text("open", "%s", open);
}

void line(const char *title, const char *note, const char *open) {
	line_open(title, note, open);
	page_close();
}

void button(const char *title, const char *note, const char *open, bool main, int seconds) {
	line_open(title, note, open);
	page_flag("button", true);
	page_flag("main", main);
	if (seconds)
		page_number("seconds", seconds);
	page_close();
}

int fetch(const char *url, const char *then) {
	page_text("fetch", "%s", url);
	page_text("open", "%s", then);
	return page_end();
}

bool fresh(time_t when) { return llabs((long long)(time(NULL) - when)) < FRESH; }

const char *without_end(const char *name) {
	const char *dot = strrchr(name, '.');
	return say("%.*s", dot ? (int)(dot - name) : (int)strlen(name), name);
}

// "Artist · Album · 2001", without what is not there.
const char *joined(const char *a, const char *b, const char *c) {
	return say("%s%s%s%s%s", a, a[0] && b[0] ? " · " : "", b, (a[0] || b[0]) && c[0] ? " · " : "", c);
}

// Who and what: by the tags, and where they are silent by the names of the files.
void known(const char *path, const tags_t *tags, guess_t *out) {
	guess_t names;
	guess(path, &names);
	memset(out, 0, sizeof(*out));
	const char *artist = tags->text[TAG_ALBUM_ARTIST][0] && !nobody(tags->text[TAG_ALBUM_ARTIST]) ? tags->text[TAG_ALBUM_ARTIST] : tags->text[TAG_ARTIST];
	snprintf(out->artist, sizeof(out->artist), "%s", artist[0] ? artist : names.artist);
	snprintf(out->album, sizeof(out->album), "%s", tags->text[TAG_ALBUM][0] ? tags->text[TAG_ALBUM] : names.album);
	snprintf(out->title, sizeof(out->title), "%s", tags->text[TAG_TITLE][0] ? tags->text[TAG_TITLE] : names.title);
	char right[TAG_SIZE];
	if (text_repair(right, out->artist))
		snprintf(out->artist, sizeof(out->artist), "%s", right);
	if (text_repair(right, out->album))
		snprintf(out->album, sizeof(out->album), "%s", right);
	if (text_repair(right, out->title))
		snprintf(out->title, sizeof(out->title), "%s", right);
}

void known_file(const char *path, guess_t *out) {
	tags_t *tags = calloc(1, sizeof(*tags));
	memset(out, 0, sizeof(*out));
	if (tags) {
		tags_read(on_card(path), tags);
		known(path, tags, out);
	}
	free(tags);
}
