// Which films belong together and what comes after which (plugins/video/shelf.c), on a card
// made for it. Names are of all the kinds people's files have.
//
//   cc -Wall -Wextra -fsanitize=address,undefined -I. tests/film_shelf_test.c plugins/video/shelf.c
//      plugins/video/notes.c plugins/video/psp.c plugins/sdk/common.c -o /tmp/film_shelf_test
//   /tmp/film_shelf_test [-v]

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../plugins/sdk/sonix.h"
#include "../plugins/video/shelf.h"

static char card[200];
static bool loud;
static int faults;

static void file_make(const char *path) {
	char full[900], *at;
	snprintf(full, sizeof(full), "%s/%s", card, path);
	for (at = full + strlen(card) + 1; (at = strchr(at, '/')); *at++ = '/') {
		*at = '\0';
		mkdir(full, 0755);
	}
	FILE *file = fopen(full, "w");
	assert(file);
	for (int i = 0; i < 1100; i++)
		fputc('x', file);
	fclose(file);
}

static void look(const char *what) {
	shelf_fill();
	if (!loud)
		return;
	printf("--- %s\n", what);
	int i = 0;
	for (; i < 600 && shelf_at(i)->note; i++) {
		char name[240], series[160] = "";
		const film_t *film = shelf_at(i), *next = shelf_next(film);
		shelf_name(film, "Серия %d", "Сезон %d, серия %d", name);
		if (film->numbered)
			shelf_series(film, series);
		printf("%-40s | %-24s | %-30s -> %s\n", film->folder, series, name, next ? strrchr(next->note->path, '/') ? strrchr(next->note->path, '/') + 1 : next->note->path : "");
	}
}

static film_t *film(const char *path) {
	film_t *is = shelf_of(note_of(path));
	if (!is)
		printf("not on the shelf: %s\n", path), exit(1);
	return is;
}

static void is(const char *path, const char *series, const char *name, const char *next) {
	char out[240], common[160] = "";
	film_t *it = film(path), *after = shelf_next(it);
	shelf_name(it, "Серия %d", "Сезон %d, серия %d", out);
	if (it->numbered && !it->folder[0])
		shelf_series(it, common);
	const char *follows = after ? after->note->path : "";
	if (strcmp(common, series) || strcmp(out, name) || strcmp(follows, next)) {
		printf("%s:\n  series \"%s\", not \"%s\"\n  name \"%s\", not \"%s\"\n  next \"%s\", not \"%s\"\n", path, common, series, out, name, follows, next);
		faults++;
	}
}

static const char *const CARD[] = {
	// loose ones, which make five series; and films that do not
	"Video/Naruto - 01.mkv", "Video/Naruto - 02 [720p].mkv", "Video/Naruto_-_10v2_[1080p].mkv",
	"Video/[AniDub]_Тетрадь_смерти_[01]_[720p].mp4", "Video/[AniDub]_Тетрадь_смерти_[02]_[720p].mp4",
	"Movies/Code 46 - 01.avi", "Movies/Code 46 - 02.avi",
	"Show.Name.S01E01.The.Beginning.720p.WEB-DL.x264.mkv", "Show.Name.S01E02.mkv", "Show.Name.s02e01.Again.mkv",
	"Video/Ёлки.mp4", "Video/Елки 2.mp4", "Video/Ёлки 3.mp4",
	"Video/Кин-дза-дза.mp4", "Video/1917.mp4", "Video/Blade Runner 1982.mkv", "Video/Blade Runner 2049.mkv", "Video/Отпуск 480x272.mp4", "Video/01. Первое.mp4", "Video/02. Второе.mp4", "Video/Мост.mp4", "Video/Дюна 2.mp4",
	// folders
	"Video/Сериал/Серия 10.avi", "Video/Сериал/Серия 2.mkv",
	"Video/Наруто/Наруто 1 серия.mp4", "Video/Наруто/Наруто 2-я серия. Мост (часть 1) [480p].mp4", "Video/Наруто/Наруто 11 серия.mp4",
	"Video/Мост/Сезон 1/01 из 02.mp4", "Video/Мост/Сезон 1/02 из 02.mp4", "Video/Мост/Сезон 2/01.mp4", "Video/Мост/Сезон 10/01.mp4",
	"Video/Курс 2/1 серия.mp4", "Video/Курс 2/2 серия.mp4", "Video/Курс/1. Начало.mp4", "Video/Курс/2. Дальше.mp4", "Video/Курс/10 - Конец.mp4", "Video/Кино/12 разгневанных мужчин.mp4", "Video/Кино/7 самураев.mp4",
	"Video/По четыре/Show - 01-04.avi", "Video/По четыре/Show - 05-08 [x264].avi", "Video/По четыре/Show - 09 'It'.avi", "Video/По четыре/Show OVA.avi",
	"Video/Части/1. Первая/01.mp4", "Video/Части/2. Вторая/01.mp4",
	"Video/Разное/Bleach 1x01 Один.mkv", "Video/Разное/Bleach 1x02.mkv", "Video/Разное/Bleach OVA.mkv", "Video/Разное/Чужой.mkv",
	// a PSP's own folder is none; one that somebody has put beside it is
	"MP_ROOT/100MNV01/M4V00001.MP4", "MP_ROOT/Триган/01.mp4", "MP_ROOT/Триган/02.mp4",
	// not for films
	"Music/Клип 1.mp4", "Video/Наруто/Наруто 1 серия.srt", "Video/.скрытое.mp4",
};

int main(int argc, char **argv) {
	char data[240];
	loud = argc > 1 && !strcmp(argv[1], "-v");
	snprintf(card, sizeof(card), "/tmp/film-shelf-XXXXXX");
	assert(mkdtemp(card));
	snprintf(data, sizeof(data), "%s/.data", card);
	mkdir(data, 0755);
	setenv("SONIX_CARD", card, 1);
	setenv("SONIX_DATA", data, 1);
	for (size_t i = 0; i < sizeof(CARD) / sizeof(*CARD); i++)
		file_make(CARD[i]);
	look("the card");

	is("Video/Naruto - 01.mkv", "Naruto", "Серия 1", "Video/Naruto - 02 [720p].mkv");
	is("Video/Naruto - 02 [720p].mkv", "Naruto", "Серия 2", "Video/Naruto_-_10v2_[1080p].mkv");
	is("Video/Naruto_-_10v2_[1080p].mkv", "Naruto", "Серия 10", "");
	is("Video/[AniDub]_Тетрадь_смерти_[01]_[720p].mp4", "Тетрадь смерти", "Серия 1", "Video/[AniDub]_Тетрадь_смерти_[02]_[720p].mp4");
	is("Movies/Code 46 - 01.avi", "Code 46", "Серия 1", "Movies/Code 46 - 02.avi");
	is("Show.Name.S01E01.The.Beginning.720p.WEB-DL.x264.mkv", "Show Name", "Сезон 1, серия 1 · The Beginning", "Show.Name.S01E02.mkv");
	is("Show.Name.S01E02.mkv", "Show Name", "Сезон 1, серия 2", "Show.Name.s02e01.Again.mkv");
	is("Show.Name.s02e01.Again.mkv", "Show Name", "Сезон 2, серия 1 · Again", "");
	is("Video/Ёлки.mp4", "Ёлки", "Ёлки", "Video/Елки 2.mp4");
	is("Video/Елки 2.mp4", "Елки", "Серия 2", "Video/Ёлки 3.mp4");
	static const char *const ALONE[][2] = {{"Video/Кин-дза-дза.mp4", "Кин-дза-дза"}, {"Video/1917.mp4", "1917"}, {"Video/Blade Runner 1982.mkv", "Blade Runner 1982"}, {"Video/Blade Runner 2049.mkv", "Blade Runner 2049"}, {"Video/Отпуск 480x272.mp4", "Отпуск 480x272"}, {"Video/01. Первое.mp4", "01. Первое"}, {"Video/02. Второе.mp4", "02. Второе"}, {"Video/Мост.mp4", "Мост"}, {"Video/Дюна 2.mp4", "Дюна 2"}, {"MP_ROOT/100MNV01/M4V00001.MP4", "M4V00001"}};
	for (size_t i = 0; i < sizeof(ALONE) / sizeof(*ALONE); i++)
		is(ALONE[i][0], "", ALONE[i][1], "");

	is("Video/Сериал/Серия 2.mkv", "", "Серия 2", "Video/Сериал/Серия 10.avi");
	is("Video/Сериал/Серия 10.avi", "", "Серия 10", "");
	is("Video/Наруто/Наруто 1 серия.mp4", "", "Серия 1", "Video/Наруто/Наруто 2-я серия. Мост (часть 1) [480p].mp4");
	is("Video/Наруто/Наруто 2-я серия. Мост (часть 1) [480p].mp4", "", "Серия 2 · Мост (часть 1)", "Video/Наруто/Наруто 11 серия.mp4");
	is("Video/Мост/Сезон 1/01 из 02.mp4", "", "Серия 1", "Video/Мост/Сезон 1/02 из 02.mp4");
	is("Video/Мост/Сезон 1/02 из 02.mp4", "", "Серия 2", "Video/Мост/Сезон 2/01.mp4");
	is("Video/Мост/Сезон 2/01.mp4", "", "01", "Video/Мост/Сезон 10/01.mp4");
	is("Video/Мост/Сезон 10/01.mp4", "", "01", "");
	is("Video/Курс/2. Дальше.mp4", "", "Серия 2 · Дальше", "Video/Курс/10 - Конец.mp4");
	is("Video/Курс 2/1 серия.mp4", "", "Серия 1", "Video/Курс 2/2 серия.mp4");
	is("Video/Кино/7 самураев.mp4", "", "7 самураев", "Video/Кино/12 разгневанных мужчин.mp4");
	is("Video/По четыре/Show - 01-04.avi", "", "Серия 1–4", "Video/По четыре/Show - 05-08 [x264].avi");
	is("Video/По четыре/Show - 05-08 [x264].avi", "", "Серия 5–8", "Video/По четыре/Show - 09 'It'.avi");
	is("Video/По четыре/Show - 09 'It'.avi", "", "Серия 9 · 'It'", "Video/По четыре/Show OVA.avi"); // most of them are
	is("Video/Части/1. Первая/01.mp4", "", "01", "Video/Части/2. Вторая/01.mp4");
	is("Video/Разное/Bleach 1x01 Один.mkv", "", "Bleach 1x01 Один", "Video/Разное/Bleach 1x02.mkv"); // there are others in there
	assert(!strcmp(film("MP_ROOT/Триган/01.mp4")->folder, "Триган") && !film("MP_ROOT/100MNV01/M4V00001.MP4")->folder[0]);
	assert(!note_of("Music/Клип 1.mp4") && !note_of("Video/.скрытое.mp4"));

	static const char *const FOLDERS[][2] = {{"Night Train[AB CDE]", "Night Train"}, {"Long_Road_(PSP)", "Long Road"}, {"A show - [AB CDE]", "A show"}, {"Go-Go!", "Go-Go!"}, {"Show.Name.S01.720p.WEB-DL", "Show Name S01"}, {"Dr. Somebody (2015)", "Dr. Somebody (2015)"}, {"[Group]", "[Group]"}, {"PSP", "PSP"}, {"Сезон 2", "Сезон 2"}, {"Кто там…", "Кто там…"}};
	for (size_t i = 0; i < sizeof(FOLDERS) / sizeof(*FOLDERS); i++) {
		char title[300];
		shelf_title(FOLDERS[i][0], title);
		if (strcmp(title, FOLDERS[i][1]))
			printf("folder \"%s\": \"%s\", not \"%s\"\n", FOLDERS[i][0], title, FOLDERS[i][1]), faults++;
	}

	// A PSP names its files by itself: the series is seen when what is in them was read.
	file_make("MP_ROOT/100MNV01/M4V00002.MP4");
	shelf_fill();
	is("MP_ROOT/100MNV01/M4V00002.MP4", "", "M4V00002", "");
	strcpy(note_of("MP_ROOT/100MNV01/M4V00002.MP4")->title, "Триган 2");
	strcpy(note_of("MP_ROOT/100MNV01/M4V00001.MP4")->title, "Триган 1");
	shelf_order();
	is("MP_ROOT/100MNV01/M4V00001.MP4", "Триган", "Серия 1", "MP_ROOT/100MNV01/M4V00002.MP4");

	// Not gathered when that is not wanted; folders stay what they are.
	sonix_setting_put("gather", 0);
	look("nothing is gathered");
	is("Video/Naruto - 01.mkv", "", "Naruto - 01", "");
	is("Video/Наруто/Наруто 1 серия.mp4", "", "Серия 1", "Video/Наруто/Наруто 2-я серия. Мост (часть 1) [480p].mp4");

	// As many as there can be.
	sonix_setting_put("gather", 1);
	for (int i = 0; i < NOTES + 100; i++) {
		char name[200];
		snprintf(name, sizeof(name), "Video/Длинный сериал %d, серия %d, часть %d.mp4", i % 7, i, i % 3);
		file_make(name);
	}
	shelf_fill();
	const int64_t from = sonix_now_us();
	const int all = shelf_fill(); // all of them are known by now
	printf("%d films in %lld ms\n", all, (long long)(sonix_now_us() - from) / 1000);
	assert(all == NOTES);

	char command[300];
	snprintf(command, sizeof(command), "rm -r '%s'", card);
	assert(!strncmp(card, "/tmp/film-shelf-", 16) && !system(command));
	printf(faults ? "%d FAULTS\n" : "film shelf: PASS\n", faults);
	return faults != 0;
}
