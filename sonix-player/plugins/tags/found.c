#include "found.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "../sdk/sonix.h"
#include "src/system/core/json.h"

#define COVER_SIZE "800x800" // more than any player shows, and not yet a burden on the card

bool found_load(const char *name, found_t *out) {
	size_t size, head = offsetof(found_t, one);
	char *all = sonix_read(in_data(name), &size);
	memset(out, 0, sizeof(*out));
	bool well = all && size >= head;
	if (well)
		memcpy(out, all, head);
	well = well && out->count >= 0 && out->count <= FOUND_MOST && size == head + (size_t)out->count * sizeof(one_t);
	if (well)
		memcpy(out->one, all + head, size - head);
	else
		memset(out, 0, sizeof(*out));
	free(all);
	return well;
}

void found_save(const char *name, const found_t *found) { sonix_write(in_data(name), found, offsetof(found_t, one) + (size_t)found->count * sizeof(one_t)); }

const char *deezer_albums(const char *words) {
	char out[640];
	address_words(words, out, sizeof(out));
	return say("https://api.deezer.com/search/album?limit=16&q=%s", out);
}

const char *deezer_tracks(const char *words) {
	char out[640];
	address_words(words, out, sizeof(out));
	return say("https://api.deezer.com/search?limit=16&q=%s", out);
}

const char *apple(const char *words, bool songs) {
	static const char *const SHOPS[] = {"us", "ru", "de", "es", "fr", "it", "nl", "pl", "br", "cz", "us", "jp"};
	char out[640];
	address_words(words, out, sizeof(out));
	return say("https://itunes.apple.com/search?limit=16&media=music&entity=%s&country=%s&term=%s", songs ? "song" : "album", SHOPS[sonix_language_index()], out);
}

// The same picture under two sizes: only what is before the size tells.
static bool there(const found_t *found, const one_t *one, bool songs) {
	for (int i = 0; i < found->count; i++) {
		const one_t *was = &found->one[i];
		size_t same = strcspn(was->big, "?");
		if (!songs && !strncmp(was->big, one->big, same) && !one->big[same])
			return true;
		if (name_same(was->text[TAG_ARTIST], one->text[TAG_ARTIST]) && name_same(was->text[TAG_ALBUM], one->text[TAG_ALBUM]) && (!songs || name_same(was->text[TAG_TITLE], one->text[TAG_TITLE])) && !strcmp(was->text[TAG_ALBUM], one->text[TAG_ALBUM]))
			return true;
	}
	return false;
}

static void add(found_t *out, const one_t *one, bool songs) {
	if (out->count < FOUND_MOST && one->small[0] && !there(out, one, songs))
		out->one[out->count++] = *one;
}

void deezer_read(const char *answer, bool songs, found_t *out) {
	json_doc_t doc;
	if (!answer || !json_parse(answer, &doc))
		return;
	int data = json_get(&doc, json_root(&doc), "data");
	for (int i = 0; i < json_len(&doc, data); i++) {
		int it = json_at(&doc, data, i), album = songs ? json_get(&doc, it, "album") : it;
		one_t one = {0};
		json_obj_str(&doc, album, "cover_medium", one.small, sizeof(one.small));
		json_obj_str(&doc, album, "title", one.text[TAG_ALBUM], TAG_SIZE);
		json_obj_str(&doc, json_get(&doc, it, "artist"), "name", one.text[TAG_ARTIST], TAG_SIZE);
		if (songs) {
			json_obj_str(&doc, it, "title", one.text[TAG_TITLE], TAG_SIZE);
			one.id = json_obj_long(&doc, it, "id", 0);
		}
		one.album = json_obj_long(&doc, album, "id", 0);
		// ".../cover/<md5>/250x250-000000-80-0-0.jpg"; none has two slashes there.
		char *size = strstr(one.small, "/250x250-");
		if (!size || size[-1] == '/')
			continue;
		snprintf(one.big, sizeof(one.big), "%.*s/" COVER_SIZE "%s", (int)(size - one.small), one.small, size + 8);
		add(out, &one, songs);
	}
	json_free(&doc);
}

void apple_read(const char *answer, bool songs, found_t *out) {
	json_doc_t doc;
	if (!answer || !json_parse(answer, &doc))
		return;
	int data = json_get(&doc, json_root(&doc), "results");
	for (int i = 0; i < json_len(&doc, data); i++) {
		int it = json_at(&doc, data, i);
		one_t one = {0};
		char text[TAG_SIZE] = "";
		json_obj_str(&doc, it, "artworkUrl100", text, sizeof(text));
		json_obj_str(&doc, it, "collectionName", one.text[TAG_ALBUM], TAG_SIZE);
		json_obj_str(&doc, it, "artistName", one.text[TAG_ARTIST], TAG_SIZE);
		json_obj_str(&doc, it, "primaryGenreName", one.text[TAG_GENRE], TAG_SIZE);
		char *size = strstr(text, "/100x100bb");
		if (!size || strncmp(text, "https://", 8))
			continue;
		snprintf(one.small, sizeof(one.small), "%.*s/300x300bb%s", (int)(size - text), text, size + 10);
		snprintf(one.big, sizeof(one.big), "%.*s/" COVER_SIZE "bb%s", (int)(size - text), text, size + 10);
		// " - Single" and " - EP" are the shop's own words.
		static const char *const SHOP[] = {" - Single", " - EP"};
		for (int k = 0; k < 2; k++) {
			size_t have = strlen(one.text[TAG_ALBUM]), own = strlen(SHOP[k]);
			if (have > own && !strcmp(one.text[TAG_ALBUM] + have - own, SHOP[k]))
				one.text[TAG_ALBUM][have - own] = '\0';
		}
		if (json_obj_str(&doc, it, "releaseDate", text, sizeof(text)))
			snprintf(one.text[TAG_YEAR], TAG_SIZE, "%.4s", text);
		if (songs) {
			json_obj_str(&doc, it, "trackName", one.text[TAG_TITLE], TAG_SIZE);
			json_obj_str(&doc, it, "collectionArtistName", one.text[TAG_ALBUM_ARTIST], TAG_SIZE);
			long track = json_obj_long(&doc, it, "trackNumber", 0), disc = json_obj_long(&doc, it, "discNumber", 0), discs = json_obj_long(&doc, it, "discCount", 0);
			if (track > 0)
				snprintf(one.text[TAG_TRACK], TAG_SIZE, "%ld", track);
			if (disc > 0 && discs > 1)
				snprintf(one.text[TAG_DISC], TAG_SIZE, "%ld", disc);
		}
		add(out, &one, songs);
	}
	json_free(&doc);
}

bool one_exact(const one_t *one, const char *artist, const char *album) {
	return name_same(one->text[TAG_ALBUM], album) && name_same(one->text[TAG_ARTIST], artist);
}

int found_sort(found_t *found, const char *artist, const char *album) {
	int first = 0;
	for (int i = 0; i < found->count; i++)
		if (one_exact(&found->one[i], artist, album)) {
			one_t one = found->one[i];
			memmove(&found->one[first + 1], &found->one[first], (size_t)(i - first) * sizeof(one));
			found->one[first++] = one;
		}
	return first;
}

char *answer_read(size_t *size) {
	bytes_t all = {0};
	char some[8192];
	size_t got;
	while ((got = fread(some, 1, sizeof(some), stdin)) > 0)
		put(&all, some, got);
	*size = all.size;
	put(&all, "", 1);
	if (!all.failed)
		return (char *)all.at;
	free(all.at);
	*size = 0;
	return NULL;
}
