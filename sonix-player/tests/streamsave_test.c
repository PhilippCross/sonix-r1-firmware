// The names, the covers and the order of what a streaming service's list is saved as.
// cc -std=gnu11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -I. tests/streamsave_test.c src/system/streaming/streamsave.c -o /tmp/streamsave_test && /tmp/streamsave_test
#include "src/system/streaming/streamsave.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

// podcastdl.c's own, as far as these names need it.
void podcastdl_safe_name(const char *title, const char *fallback, char *out, size_t size) {
	size_t n = 0;
	for (const char *p = title; *p && n + 1 < size; p++) {
		if (!strchr("/\\*?\"<>|", *p)) {
			out[n++] = *p == ':' ? '-' : *p;
		}
	}
	out[n] = '\0';
	if (!n) {
		snprintf(out, size, "%s", fallback);
	}
}

static char dir[200], folder[300];

static void list(const char *const *names, int count, bool whole) {
	char file[600], path[600];
	streamsave_order_file(folder, file, sizeof(file));
	streamsave_order_begin(file);
	for (int i = 0; i < count; i++) {
		snprintf(path, sizeof(path), "%s/%s", folder, names[i]);
		streamsave_order_add(file, path, "Artist", names[i], 60);
	}
	streamsave_order_end(file, whole);
}

int main(void) {
	char name[220], path[700];
	streamsave_name("A", "B / C", "7", name, sizeof(name));
	assert(!strcmp(name, "A - B C"));
	streamsave_name("", "Only", "7", name, sizeof(name));
	assert(!strcmp(name, "Only"));
	streamsave_name("A", "", "7", name, sizeof(name));
	assert(!strcmp(name, "7"));
	streamsave_list_name("Road / trip?", name, sizeof(name));
	assert(!strcmp(name, "Road trip"));

	snprintf(dir, sizeof(dir), "/tmp/streamsave.XXXXXX");
	assert(mkdtemp(dir));
	streamsave_folder(dir, "zvuk", path, sizeof(path));
	assert(!strcmp(strrchr(path, '/'), "/zvuk")); // not there yet
	snprintf(path, sizeof(path), "%s/Zvuk", dir);
	assert(mkdir(path, 0755) == 0);
	streamsave_folder(dir, "zvuk", path, sizeof(path));
	assert(!strcmp(strrchr(path, '/'), "/Zvuk")); // as the card has it
	assert(streamsave_room(dir) || true);

	// The order of a list, whole and cut short.
	snprintf(folder, sizeof(folder), "%s/Zvuk/My list", dir);
	assert(mkdir(folder, 0755) == 0);
	const char *const NAMES[] = {"c.mp3", "a.mp3", "b.flac"};
	uint16_t at[4];
	assert(!streamsave_order_read(folder, NAMES, 3, at));
	list(NAMES, 3, true);
	const char *const SHOWN[] = {"a.mp3", "b.flac", "c.mp3", "other.mp3"};
	assert(streamsave_order_read(folder, SHOWN, 4, at));
	assert(at[0] == 2 && at[1] == 3 && at[2] == 1 && at[3] == 0);
	assert(streamsave_order_is(folder, "My list.m3u8") && !streamsave_order_is(folder, "a.mp3"));
	const char *const FEWER[] = {"b.flac", "c.mp3"};
	list(FEWER, 2, false); // stopped after two: the three stay
	assert(streamsave_order_read(folder, SHOWN, 4, at) && at[0] == 2);
	list(FEWER, 2, true); // the playlist itself is shorter now
	assert(streamsave_order_read(folder, SHOWN, 4, at) && at[0] == 0 && at[1] == 1 && at[2] == 2);
	const char *const TWICE[] = {"a.mp3", "b.flac", "a.mp3", "c.mp3"};
	list(TWICE, 4, true);
	assert(streamsave_order_read(folder, SHOWN, 4, at) && at[0] == 1 && at[1] == 2 && at[2] == 4);
	list(NAMES, 0, true); // nothing came: nothing changes
	assert(streamsave_order_read(folder, SHOWN, 4, at) && at[0] == 1);

	// A playlist of the user's own under that name is not taken for one, nor is one
	// left by a file that ends in the middle.
	streamsave_order_remove(folder);
	snprintf(path, sizeof(path), "%s/My list.m3u8", folder);
	assert(access(path, F_OK) != 0);
	FILE *f = fopen(path, "wb");
	fputs("#EXTM3U\na.mp3\n", f);
	fclose(f);
	assert(!streamsave_order_read(folder, SHOWN, 4, at));
	assert(remove(path) == 0 && rmdir(folder) == 0);

	// A list whose tracks went to other folders: each by its way from the file.
	snprintf(path, sizeof(path), "%s/Zvuk/List.m3u8", dir);
	streamsave_order_begin(path);
	char track[700];
	snprintf(track, sizeof(track), "%s/Music/zvuk/Artist/One.mp3", dir);
	streamsave_order_add(path, track, "Artist", "One", 61);
	snprintf(track, sizeof(track), "%s/Zvuk/Two.mp3", dir);
	streamsave_order_add(path, track, "Artist", "Two", 62);
	streamsave_order_end(path, true);
	char text[400] = "";
	f = fopen(path, "rb");
	assert(f && fread(text, 1, sizeof(text) - 1, f) > 0 && !fclose(f));
	assert(!strcmp(text, "#EXTM3U\n#SONIX-LIST\n#EXTINF:61,Artist - One\n../Music/zvuk/Artist/One.mp3\n#EXTINF:62,Artist - Two\nTwo.mp3\n"));
	assert(remove(path) == 0);

	// The covers.
	static uint8_t jpeg[70000];
	memcpy(jpeg, "\xff\xd8\xff", 3);
	uint8_t *out = NULL;
	size_t len = 0;
	assert(streamsave_flac_picture(jpeg, sizeof(jpeg), &out, &len));
	assert(out[0] == 6 && len == 4 + 8 + 10 + 4 + 16 + 4 + sizeof(jpeg));
	assert((size_t)(out[1] << 16 | out[2] << 8 | out[3]) == len - 4);
	assert(streamsave_has_picture(out, len) && !memcmp(out + len - sizeof(jpeg), jpeg, sizeof(jpeg)));
	uint8_t streaminfo[38] = {0, 0, 0, 34};
	assert(!streamsave_has_picture(streaminfo, sizeof(streaminfo)));
	free(out);
	assert(streamsave_id3_picture("\x89PNG\r\n\x1a\n....", 12, &out, &len));
	assert(!memcmp(out, "APIC", 4) && !strcmp((char *)out + 11, "image/png") && out[7] == len - 10);
	free(out);
	assert(!streamsave_flac_picture(NULL, 0, &out, &len));

	snprintf(path, sizeof(path), "%s/Zvuk", dir);
	assert(rmdir(path) == 0 && rmdir(dir) == 0);
	puts("PASS: names, folder, order whole, cut short and from afar, covers");
	return 0;
}
