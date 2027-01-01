// Built and run by tags_test.py: the reading and writing of tags of the plugin "tags" from
// the command line. With -DPLAYER, linked with the player's own objects, `player` shows the
// same file as the player reads it.
#include "plugins/tags/file.h"
#ifdef PLAYER
#include "src/system/library/metadata.h"
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const NAMES[TAG_FIELDS] = {"title", "artist", "album", "albumartist", "year", "genre", "track", "disc"};

static uint8_t *whole(const char *path, size_t *size) {
	FILE *f = fopen(path, "rb");
	if (!f)
		return NULL;
	fseek(f, 0, SEEK_END);
	*size = (size_t)ftell(f);
	rewind(f);
	uint8_t *all = malloc(*size + 1);
	if (all && fread(all, 1, *size, f) != *size)
		*size = 0;
	fclose(f);
	return all;
}

// The power goes at the call number SONIX_STOP of those that change the card.
#include <sys/types.h>
#include <unistd.h>
static void one_more(void) {
	static int calls;
	const char *stop = getenv("SONIX_STOP");
	if (stop && ++calls == atoi(stop))
		_exit(9);
}
ssize_t __real_pwrite(int fd, const void *data, size_t size, off_t at);
ssize_t __wrap_pwrite(int fd, const void *data, size_t size, off_t at) {
	const char *stop = getenv("SONIX_STOP");
	one_more();
	// Half of it, and then the other half: a write is cut in the middle as well.
	if (stop && size > 1) {
		ssize_t half = __real_pwrite(fd, data, size / 2, at);
		one_more();
		return half;
	}
	return __real_pwrite(fd, data, size, at);
}
int __real_rename(const char *from, const char *to);
int __wrap_rename(const char *from, const char *to) {
	one_more();
	int well = __real_rename(from, to);
	one_more();
	return well;
}
int __real_ftruncate(int fd, off_t size);
int __wrap_ftruncate(int fd, off_t size) {
	one_more();
	return __real_ftruncate(fd, size);
}
int __real_unlink(const char *path);
int __wrap_unlink(const char *path) {
	one_more();
	return __real_unlink(path);
}

int main(int argc, char **argv) {
	edits_recover();
	if (argc < 3)
		return 2;
	if (!strcmp(argv[1], "get")) {
		tags_t tags;
		if (!tags_read(argv[2], &tags))
			puts("unread");
		for (int i = 0; i < TAG_FIELDS; i++)
			printf("%s=%s\n", NAMES[i], tags.text[i]);
		printf("picture=%d\nwords=%d\nseconds=%d\n", tags.picture, tags.words, music_seconds(argv[2]));
#ifdef PLAYER
	} else if (!strcmp(argv[1], "player")) {
		static song_metadata_t song;
		metadata_read(argv[2], &song);
		printf("title=%s\nartist=%s\nalbum=%s\nalbumartist=%s\nyear=%d\ngenre=%s\ntrack=%d\ndisc=%d\n", song.title, song.artist, song.album, song.album_artist, song.year, song.genre, song.track_number, song.disc_number);
#endif
	} else if (!strcmp(argv[1], "repair")) {
		char right[TAG_SIZE];
		printf("right=%s\n", text_repair(right, argv[2]) ? right : "");
	} else if (!strcmp(argv[1], "lengths")) { // of a list of files
		char path[1024];
		FILE *list = fopen(argv[2], "r");
		while (list && fgets(path, sizeof(path), list)) {
			path[strcspn(path, "\n")] = '\0';
			printf("%d\n", music_seconds(path));
		}
	} else if (!strcmp(argv[1], "set")) {
		tag_change_t change = {0};
		for (int k = 3; k < argc; k++) {
			char *value = strchr(argv[k], '=') + 1;
			value[-1] = '\0';
			for (int i = 0; i < TAG_FIELDS; i++)
				if (!strcmp(argv[k], NAMES[i]))
					change.text[i] = value;
			if (!strcmp(argv[k], "picture") && !(change.picture = whole(value, &change.picture_size)))
				change.no_picture = true;
		}
		printf("result=%d\n", tags_write(argv[2], &change));
		free((void *)change.picture);
	}
	return 0;
}
