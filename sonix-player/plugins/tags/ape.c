#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "file.h"

// APEv2, at the end of a Monkey's Audio or a WavPack, before the old tag of 128 bytes when
// there is one.

#define COVER "Cover Art (Front)"

typedef struct {
	int64_t at, size; // the whole of it; none: where it is to be
	int count;
	uint8_t *items;
	size_t items_size;
} ape_t;

static bool ape_open(int fd, int64_t size, ape_t *out) {
	*out = (ape_t){0};
	int64_t end = size;
	uint8_t *old = size > 128 ? file_part(fd, size - 128, 3) : NULL;
	if (old && !memcmp(old, "TAG", 3))
		end -= 128;
	free(old);
	out->at = end;
	uint8_t *foot = end >= 32 ? file_part(fd, end - 32, 32) : NULL;
	if (!foot || memcmp(foot, "APETAGEX", 8)) {
		free(foot);
		return true;
	}
	int64_t body = (int64_t)get_le(foot + 12, 4); // with the foot
	out->count = (int)get_le(foot + 16, 4);
	int64_t whole = body + (get_le(foot + 20, 4) & 0x80000000u ? 32 : 0);
	free(foot);
	if (body < 32 || whole > end)
		return false;
	out->at = end - whole;
	out->size = whole;
	out->items_size = (size_t)body - 32;
	out->items = file_part(fd, end - body, out->items_size);
	return out->items != NULL;
}

typedef struct {
	const uint8_t *whole;
	size_t whole_size;
	const char *key;
	const uint8_t *value;
	size_t value_size;
	uint32_t flags;
} item_t;

static bool item_next(const ape_t *ape, size_t *at, item_t *out) {
	if (ape->items_size - *at < 10)
		return false;
	const uint8_t *item = ape->items + *at;
	size_t left = ape->items_size - *at, size = (size_t)get_le(item, 4), key = strnlen((const char *)item + 8, left - 8) + 1;
	if (8 + key > left || size > left - 8 - key)
		return false;
	*out = (item_t){item, 8 + key + size, (const char *)item + 8, item + 8 + key, size, (uint32_t)get_le(item + 4, 4)};
	*at += out->whole_size;
	return true;
}

static bool ape_read(int fd, int64_t size, tags_t *out) {
	ape_t ape;
	bool well = ape_open(fd, size, &ape);
	item_t item;
	for (size_t at = 0; well && item_next(&ape, &at, &item);) {
		int field = field_of(APE_NAMES, item.key, strlen(item.key));
		out->picture = out->picture || !strncasecmp(item.key, "Cover Art", 9);
		out->words = out->words || (item.value_size > 1 && words_name(item.key, strlen(item.key)));
		if (field >= 0 && !(item.flags & 6) && (!out->text[field][0] || !strcasecmp(item.key, APE_NAMES[field][0])))
			text_utf8(out->text[field], item.value, item.value_size);
	}
	free(ape.items);
	if (well)
		short_read(fd, size, out);
	return well;
}

static void item_put(bytes_t *out, const char *key, const void *value, size_t size, uint32_t flags, int *count) {
	put_le(out, size, 4);
	put_le(out, flags, 4);
	put(out, key, strlen(key) + 1);
	put(out, value, size);
	++*count;
}

static void end_put(bytes_t *out, size_t size, int count, bool head) {
	put(out, "APETAGEX", 8);
	put_le(out, 2000, 4);
	put_le(out, size + 32, 4);
	put_le(out, (uint64_t)count, 4);
	put_le(out, head ? 0xa0000000u : 0x80000000u, 4);
	put_zeros(out, 8);
}

static tag_result_t ape_write(int fd, int64_t size, const char *path, const tag_change_t *change) {
	ape_t ape;
	if (!ape_open(fd, size, &ape)) {
		free(ape.items);
		return TAG_DAMAGED;
	}
	bytes_t items = {0}, out = {0};
	bool done[TAG_FIELDS] = {false};
	int count = 0;
	item_t item;
	for (size_t at = 0; item_next(&ape, &at, &item);) {
		int field = field_of(APE_NAMES, item.key, strlen(item.key));
		if (field >= 0 && change->text[field]) {
			if (!done[field] && change->text[field][0])
				item_put(&items, APE_NAMES[field][0], change->text[field], strlen(change->text[field]), 0, &count);
			done[field] = true;
		} else if (strcasecmp(item.key, COVER) || !(change->picture || change->no_picture)) {
			put(&items, item.whole, item.whole_size);
			count++;
		}
	}
	for (int i = 0; i < TAG_FIELDS; i++)
		if (change->text[i] && change->text[i][0] && !done[i])
			item_put(&items, APE_NAMES[i][0], change->text[i], strlen(change->text[i]), 0, &count);
	if (change->picture) {
		int width, height;
		const char *type = picture_type(change->picture, change->picture_size, &width, &height);
		const char *name = type && !strcmp(type, "image/png") ? "cover.png" : "cover.jpg";
		bytes_t value = {0};
		put(&value, name, strlen(name) + 1);
		put(&value, change->picture, change->picture_size);
		items.failed = items.failed || value.failed;
		if (!value.failed)
			item_put(&items, COVER, value.at, value.size, 2, &count);
		free(value.at);
	}
	end_put(&out, items.size, count, true);
	put(&out, items.at, items.size);
	end_put(&out, items.size, count, false);
	uint8_t old[128];
	if (short_change(fd, size, change, old))
		put(&out, old, 128);
	tag_result_t result = TAG_DAMAGED;
	if (!items.failed && !out.failed) {
		edit_t const edit = {ape.at, size - ape.at, out.at, out.size};
		result = edits_apply(path, &edit, 1, NULL);
	}
	free(ape.items);
	free(items.at);
	free(out.at);
	return result;
}

const tag_format_t FORMAT_APE = {ape_read, ape_write};
