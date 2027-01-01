#define _GNU_SOURCE
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../sdk/sonix.h"
#include "found.h"
#include "lines.h"
#include "words.h"
#include "wordpages.h"

static lyrics_t came;

static const char *clock_of(int seconds) { return say("%d:%02d", seconds / 60, seconds % 60); }

static const char *there_is(const words_have_t *have) {
	return have->kind == WORDS_INSIDE ? L("In the file itself", "В самом файле") : have->kind == WORDS_TXT || !have->timed ? L("Without the time of each line", "Без подсветки строк") : L("Line by line", "С подсветкой строк");
}

// As it is sung: by whom the track is, and not whose album it is on.
static void song_by(const char *path, const tags_t *tags, song_about_t *out) {
	guess_t by;
	char right[TAG_SIZE];
	memset(out, 0, sizeof(*out));
	known(path, tags, &by);
	const char *artist = tags->text[TAG_ARTIST];
	if (text_repair(right, artist))
		artist = right;
	snprintf(out->artist, sizeof(out->artist), "%s", artist[0] && !nobody(artist) ? artist : by.artist);
	snprintf(out->title, sizeof(out->title), "%s", by.title);
	snprintf(out->album, sizeof(out->album), "%s", by.album);
	out->seconds = music_seconds(on_card(path));
}

static void song_about(const char *path, song_about_t *out) {
	static tags_t tags;
	tags_read(on_card(path), &tags);
	song_by(path, &tags, out);
}

static bool both_known(const song_about_t *about) { return about->title[0] && !nobody(about->artist); }

// ---------------------------------------------------------------------------
// one track
// ---------------------------------------------------------------------------

void words_line_for(const char *path, const tags_t *tags) {
	words_have_t have;
	words_have(path, tags, &have);
	line(L("Find lyrics", "Найти текст"), have.kind == WORDS_INSIDE ? L("Has them in the file itself", "Уже есть в самом файле") : have.timed ? L("Has them, line by line", "Уже есть, с подсветкой строк") : have.kind ? L("Has them, without times", "Уже есть, без подсветки строк") : NULL, say("l:%s", path));
}

#define OTHERS 4 // recordings of another length, when there are words for this one

// They go with the music, as far as anybody can tell.
static bool times_fit(const lyric_t *one, int seconds) { return lyric_fits(one, seconds) || !seconds || !one->seconds; }

static int track_page(void) {
	static tags_t tags;
	song_about_t about;
	words_have_t have;
	song_about(came.path, &about);
	tags_read(on_card(came.path), &tags);
	words_have(came.path, &tags, &have);
	lyrics_sort(&came, &about);
	lyrics_keep(&came);
	page_text("title", "%s", L("Find lyrics", "Найти текст"));
	page_open("items", '[');
	line_open(about.title, joined(about.artist, about.album, ""), NULL);
	page_text("cover", "%s", came.path);
	if (about.seconds)
		page_text("value", "%s", clock_of(about.seconds));
	page_close();
	if (have.kind)
		line(L("There are some already", "Текст уже есть"), there_is(&have), have.kind == WORDS_INSIDE ? NULL : say("lo:%s", came.path));
	line_open(L("Looking for", "Что искать"), came.words, "lw");
	page_text("edit", "%s", came.words);
	page_close();
	int fitting = 0, others = 0;
	for (int i = 0; i < came.count; i++)
		fitting += !came.one[i].timed || times_fit(&came.one[i], about.seconds);
	if (!fitting && came.voiceless)
		line(L("There are no words in it", "В этом треке нет слов"), L("The catalogue has it as instrumental.", "В каталоге он записан как инструментальный."), NULL);
	else if (!came.count)
		line(L("Nothing found", "Ничего не нашлось"), L("Try other words: the artist and the name, without what is in brackets.", "Попробуйте другие слова: исполнителя и название без того, что в скобках."), NULL);
	const char *const GROUP[] = {L("Line by line with the music", "С подсветкой строк"), L("Words only", "Только слова"), L("For a recording of another length", "Для записи другой длины")};
	for (int group = 0; group < 3; group++) {
		bool first = true;
		for (int i = 0; i < came.count; i++) {
			const lyric_t *one = &came.one[i];
			if ((one->timed ? times_fit(one, about.seconds) ? 0 : 2 : 1) != group || (group == 2 && fitting && others++ >= OTHERS))
				continue;
			if (first)
				heading(GROUP[group]);
			first = false;
			line_open(one->title, joined(one->artist, one->album, ""), say("lp:%d", i));
			if (one->seconds)
				page_text("value", "%s", clock_of(one->seconds));
			page_close();
		}
	}
	page_close();
	return page_end();
}

static int track_next(int stage) {
	song_about_t about;
	const char *url = NULL;
	song_about(came.path, &about);
	if (came.typed)
		url = stage == 0 ? lrclib_free(came.words) : NULL;
	else {
		if (stage < 2 && !both_known(&about))
			stage = 2;
		url = stage == 0 ? lrclib_exact(&about) : stage == 1 ? lrclib_tags(&about) : stage == 2 && !came.count && !came.voiceless && came.words[0] ? lrclib_free(came.words) : NULL;
	}
	if (!url)
		return track_page();
	lyrics_keep(&came);
	return fetch(url, say("ls:%d", stage));
}

// It is there, and has no time for anybody now.
static bool refused(void) {
	const char *status = getenv("SONIX_STATUS");
	int said = status ? atoi(status) : 0;
	return said == 429 || said >= 500;
}
#define BUSY L("The catalogue does not answer now. Try later", "Каталог сейчас не отвечает. Попробуйте позже")

static int track_answer(int stage) {
	size_t size;
	lyrics_load(&came);
	if (refused()) {
		page_text("toast", "%s", BUSY);
		return track_page();
	}
	char *answer = answer_read(&size);
	lyrics_read(answer, &came);
	free(answer);
	return track_next(stage + 1);
}

static int track_open(const char *path) {
	if (lyrics_load(&came) && !strcmp(came.path, path) && fresh(came.when) && came.count)
		return track_page();
	song_about_t about;
	song_about(path, &about);
	memset(&came, 0, sizeof(came));
	came.when = time(NULL);
	snprintf(came.path, sizeof(came.path), "%s", path);
	words_join(came.words, sizeof(came.words), about.artist, about.title);
	return track_next(0);
}

static int track_words(const char *words) {
	char path[PATH_SIZE];
	lyrics_load(&came);
	memcpy(path, came.path, sizeof(path));
	memset(&came, 0, sizeof(came));
	memcpy(came.path, path, sizeof(path));
	came.when = time(NULL);
	came.typed = true;
	snprintf(came.words, sizeof(came.words), "%s", words);
	return track_next(0);
}

// As much of it as one text of a page holds, up to the end of a line.
static void words_shown(const char *text) {
	char *plain = lyrics_plain(text);
	if (!plain)
		return;
	if (strlen(plain) > 3900) {
		plain[3900] = '\0';
		char *line = strrchr(plain, '\n');
		strcpy(line ? line : plain, "\n…");
	}
	page_text("note", "%s", plain);
	free(plain);
}

static int preview_page(int at) {
	lyrics_load(&came);
	if (at < 0 || at >= came.count) {
		page_number("back", 1);
		return page_end();
	}
	const lyric_t *one = &came.one[at];
	int seconds = music_seconds(on_card(came.path));
	bool other = one->timed && !times_fit(one, seconds);
	const char *instead = words_beside(came.path) ? L(" The old lyrics will be replaced.", " Прежний текст заменится.") : "";
	page_text("title", "%s", L("Lyrics", "Текст песни"));
	page_open("items", '[');
	line_open(one->title, joined(one->artist, one->album, ""), NULL);
	if (one->seconds)
		page_text("value", "%s", clock_of(one->seconds));
	page_close();
	if (other) {
		button(L("Save the words only", "Сохранить только слова"), say(L("The recording is %s long and the track %s: lines lit by its times would be out of step.%s", "Запись длится %s, а трек %s: подсветка строк шла бы невпопад.%s"), clock_of(one->seconds), clock_of(seconds), instead), say("lk:%d:p", at), true, 0);
		button(L("Save with the times", "Сохранить с подсветкой"), NULL, say("lk:%d:t", at), false, 0);
	} else
		button(L("Save", "Сохранить"), say("%s%s", one->timed ? L("The lines will be lit as they are sung.", "Строки будут подсвечиваться вместе с музыкой.") : L("The lines will not be lit: this text has no times.", "Строки подсвечиваться не будут: в этом тексте нет меток времени."), instead), say("lk:%d:t", at), true, 0);
	page_close();
	words_shown(lyric_text(&came, at));
	return page_end();
}

// Firmware before 1.6.3 reads the words of a track only as it starts to play.
static bool seen_at_once(void) {
	int a = 0, b = 0, c = 0;
	const char *version = getenv("SONIX_VERSION");
	sscanf(version ? version : "", "%d.%d.%d", &a, &b, &c);
	return a * 10000 + b * 100 + c >= 10603;
}

static bool playing(const char *path) {
	const char *now = getenv("SONIX_NOW");
	return now && !strcmp(now, path);
}

static void changed(const char *path) {
	page_open("changed", '[');
	page_text(NULL, "%s", path);
	page_close();
}

static void got_add(const char *path);

static int track_save(int at, bool times) {
	lyrics_load(&came);
	if (at < 0 || at >= came.count)
		return preview_page(at);
	char *plain = times ? NULL : lyrics_plain(lyric_text(&came, at));
	bool well = (times || plain) && words_save(came.path, times ? lyric_text(&came, at) : plain);
	free(plain);
	if (!well) {
		page_text("toast", "%s", L("Not saved: the card does not take the file", "Не сохранено: файл не записался на карту"));
		return preview_page(at);
	}
	got_add(came.path);
	changed(came.path);
	page_text("toast", "%s", playing(came.path) && !seen_at_once() ? L("Saved. Seen when the track is started again", "Сохранено. Текст появится, когда трек заиграет заново") : L("Lyrics saved", "Текст сохранён"));
	if (sonix_setting("visiting", 0))
		page_flag("leave", true);
	else
		page_number("back", 2);
	return page_end();
}

static int own_page(const char *path, bool sure) {
	static tags_t tags;
	words_have_t have;
	tags_read(on_card(path), &tags);
	words_have(path, &tags, &have);
	char *text = have.file[0] ? sonix_read(on_card(have.file), NULL) : NULL;
	if (!text) {
		page_number("back", 1);
		return page_end();
	}
	page_text("title", "%s", L("Lyrics", "Текст песни"));
	page_open("items", '[');
	line(file_name(have.file), there_is(&have), NULL);
	button(sure ? L("Yes, delete the file", "Да, удалить файл") : L("Delete", "Удалить"), sure ? L("It cannot be brought back.", "Вернуть его будет нельзя.") : NULL, say("%s:%s", sure ? "lz" : "ly", path), sure, 0);
	if (sure)
		button(L("Keep it", "Оставить"), NULL, say("lo:%s", path), false, 0);
	page_close();
	words_shown(text);
	free(text);
	return page_end();
}

static int own_delete(const char *path) {
	static tags_t tags;
	words_have_t have;
	tags_read(on_card(path), &tags);
	words_have(path, &tags, &have);
	bool gone = have.file[0] && unlink(on_card(have.file)) == 0;
	page_text("toast", "%s", gone ? L("Deleted", "Удалено") : L("Not deleted", "Не удалось удалить"));
	if (gone)
		changed(path);
	page_number("back", 1);
	return page_end();
}

// ---------------------------------------------------------------------------
// the tracks without words, of the card or of a folder and all below it
//
// Each of the two has its own files: "list" begins with the folder, then a line for each
// track, its path, title and artist after tabs; "scan" is where the look through them
// stands; "auto" where the search for all of them stands. For both: "words.none" has those
// that are not in the catalogue, "words.mute" those it has as instrumental, "words.got"
// those that got their words after the card was looked through.
// ---------------------------------------------------------------------------

static const char *kept(char kind, const char *name) { return in_data(say("words.%s.%s", kind == 'c' ? "card" : "part", name)); }
#define NONE in_data("words.none")
#define MUTE in_data("words.mute")
#define GOT in_data("words.got")

static void path_add(const char *file, const char *path) {
	FILE *f = fopen(file, "a");
	if (f) {
		fprintf(f, "%s\n", path);
		fclose(f);
	}
}

static void got_add(const char *path) { path_add(GOT, path); }

typedef struct {
	char *all, **at;
	int count;
} paths_t;

static int by_name(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

static void paths_load(const char *file, paths_t *out) {
	memset(out, 0, sizeof(*out));
	char *rest = out->all = sonix_read(file, NULL), *line;
	int room = 0;
	while (rest && (line = strsep(&rest, "\n"))) {
		if (out->count == room) {
			char **more = realloc(out->at, (size_t)(room = room ? room * 2 : 64) * sizeof(char *));
			if (!more)
				break;
			out->at = more;
		}
		if (line[0])
			out->at[out->count++] = line;
	}
	if (out->count)
		qsort(out->at, (size_t)out->count, sizeof(char *), by_name);
}

static bool paths_has(const paths_t *of, const char *path) { return of->count && bsearch(&path, of->at, (size_t)of->count, sizeof(char *), by_name); }

static bool below(const char *path, const char *folder) {
	size_t length = strlen(folder);
	return !length || (!strncmp(path, folder, length) && path[length] == '/');
}

static void clean_put(bytes_t *out, const char *text, char end) {
	for (; *text; text++)
		put(out, *text == '\t' || *text == '\n' ? " " : text, 1);
	put(out, &end, 1);
}

// The names of the files with words in a folder, without their ends.
typedef struct {
	char **at;
	int count;
} stems_t;

static int by_stem(const void *a, const void *b) { return strcasecmp(*(char *const *)a, *(char *const *)b); }

static void stems_read(const char *folder, stems_t *out) {
	memset(out, 0, sizeof(*out));
	DIR *dir = opendir(on_card(folder));
	for (struct dirent *one; dir && (one = readdir(dir));) {
		char *dot = strrchr(one->d_name, '.');
		if (one->d_name[0] == '.' || !dot || (strcasecmp(dot, ".lrc") && strcasecmp(dot, ".txt")))
			continue;
		if (!(out->count & (out->count - 1))) {
			char **more = realloc(out->at, (out->count ? (size_t)out->count * 2 : 1) * sizeof(char *));
			if (!more)
				break;
			out->at = more;
		}
		*dot = '\0';
		if ((out->at[out->count] = strdup(one->d_name)))
			out->count++;
	}
	if (dir)
		closedir(dir);
	if (out->count)
		qsort(out->at, (size_t)out->count, sizeof(char *), by_stem);
}

static bool stems_have(const stems_t *of, const char *name) { return of->count && name[0] && bsearch(&name, of->at, (size_t)of->count, sizeof(char *), by_stem); }

static void stems_free(stems_t *of) {
	for (int i = 0; i < of->count; i++)
		free(of->at[i]);
	free(of->at);
}

static bool spoken(const char *name) { // a folder or a genre
	static const char *const OF[] = {"Audiobooks", "Audiobook", "Podcasts", "Podcast", "Speech", "Аудиокниги", "Аудиокнига", "Подкаст"};
	for (size_t i = 0; i < sizeof(OF) / sizeof(OF[0]); i++)
		if (!strcasecmp(name, OF[i]))
			return true;
	return false;
}

static bool lacking(const char *path, const stems_t *stems, bytes_t *out) {
	static tags_t tags;
	song_about_t about;
	if (stems_have(stems, without_end(file_name(path))) || !tags_read(on_card(path), &tags) || tags.words || spoken(tags.text[TAG_GENRE]) || stems_have(stems, tags.text[TAG_TITLE]) || strchr(path, '\n') || strchr(path, '\t'))
		return false;
	song_by(path, &tags, &about);
	if (words_senseless(&about))
		return false;
	clean_put(out, path, '\t');
	clean_put(out, about.title, '\t');
	clean_put(out, about.artist, '\n');
	return true;
}

// Folder by folder, a few seconds of it, and within a folder from the track it stopped at.
// True when all has been seen.
static bool lack_scan(char kind, const char *scope, bool anew, int *seen, int *without) {
	size_t size = 0;
	char *was = anew ? NULL : sonix_read(kept(kind, "scan"), &size), *lines = was ? sonix_read(kept(kind, "part"), NULL) : NULL;
	bytes_t out = {0}, left = {0};
	int from = 0;
	*seen = *without = 0;
	if (was && sscanf(was, "%d %d %d", seen, &from, without) != 3) {
		free(was);
		was = NULL;
	}
	if (was && lines) {
		size_t head = strcspn(was, "\n") + 1;
		put(&out, lines, strlen(lines));
		if (head < size)
			put(&left, was + head, size - head);
	} else {
		*seen = *without = from = 0;
		put(&out, scope, strlen(scope));
		put(&out, "\n", 1);
		put(&left, scope, strlen(scope));
		put(&left, "\n", 1);
	}
	free(lines);
	free(was);
	int64_t until = sonix_now_us() + SCAN_US;
	while (left.size && !left.failed && !out.failed && sonix_now_us() < until) {
		char path[PATH_SIZE];
		folder_t folder;
		stems_t stems;
		size_t at = left.size - 1;
		while (at && left.at[at - 1] != '\n')
			at--;
		snprintf(path, sizeof(path), "%.*s", (int)(left.size - 1 - at), (char *)left.at + at);
		folder_read(path, false, &folder);
		stems_read(path, &stems);
		for (; from < folder.count && sonix_now_us() < until; from++) {
			*without += lacking(folder.song[from].path, &stems, &out);
			++*seen;
		}
		if (from >= folder.count) {
			from = 0;
			left.size = at;
			for (int i = folder.folders_count; i-- > 0;)
				if (strlen(path) + strlen(folder.folders[i]) + 4 < PATH_SIZE && !strchr(folder.folders[i], '\n') && (path[0] || !spoken(folder.folders[i]))) {
					const char *line = say("%s%s%s\n", path, path[0] ? "/" : "", folder.folders[i]);
					put(&left, line, strlen(line));
				}
		}
		stems_free(&stems);
		folder_free(&folder);
	}
	bool all = !left.size || left.failed || out.failed;
	if (!out.failed)
		sonix_write(kept(kind, all ? "list" : "part"), out.at, out.size);
	if (all) {
		unlink(kept(kind, "scan"));
		unlink(kept(kind, "part"));
		unlink(kept(kind, "auto"));
		if (kind == 'c')
			unlink(GOT);
	} else {
		bytes_t state = {0};
		const char *head = say("%d %d %d\n", *seen, from, *without);
		put(&state, head, strlen(head));
		put(&state, left.at, left.size);
		if (!state.failed)
			sonix_write(kept(kind, "scan"), state.at, state.size);
		free(state.at);
	}
	free(out.at);
	free(left.at);
	return all;
}

typedef struct {
	char *path, *title, *artist;
	bool tried; // and not in the catalogue
} lack_t;
typedef struct {
	char *scope;
	lack_t *one;
	int count, tried;
} lacks_t;

// What is still without words, by what was seen and what has been found since.
static void lacks_load(char kind, lacks_t *out) {
	paths_t none, got, mute;
	memset(out, 0, sizeof(*out));
	out->scope = "";
	char *rest = sonix_read(kept(kind, "list"), NULL), *line;
	if (!rest || !(out->scope = strsep(&rest, "\n")))
		return;
	paths_load(NONE, &none);
	paths_load(GOT, &got);
	paths_load(MUTE, &mute);
	int room = 0;
	while (rest && (line = strsep(&rest, "\n"))) {
		lack_t one = {.path = strsep(&line, "\t")};
		one.title = strsep(&line, "\t");
		one.artist = strsep(&line, "\t");
		if (!one.artist || paths_has(&got, one.path) || paths_has(&mute, one.path))
			continue;
		if (out->count == room) {
			lack_t *more = realloc(out->one, (size_t)(room = room ? room * 2 : 64) * sizeof(*more));
			if (!more)
				break;
			out->one = more;
		}
		one.tried = paths_has(&none, one.path);
		out->tried += one.tried;
		out->one[out->count++] = one;
	}
}

static void lack_line(const lack_t *of) {
	line_open(of->title, of->artist, say("l:%s", of->path));
	page_text("cover", "%s", of->path);
	page_close();
}

static int lacks_page(char kind) {
	lacks_t of;
	int shown = 0;
	lacks_load(kind, &of);
	page_text("title", "%s", L("Tracks without lyrics", "Треки без текстов"));
	page_open("items", '[');
	if (of.scope[0])
		line(file_name(of.scope), of.count ? many(of.count, "track without lyrics|tracks without lyrics", "трек без текста|трека без текста|треков без текстов") : NULL, NULL);
	if (of.count > of.tried)
		button(say(L("Find all at once (%d)", "Найти все сразу (%d)"), of.count - of.tried), L("Takes only songs whose artist and name are just the same. Each text becomes an .lrc file beside its track.", "Берёт только песни, у которых исполнитель и название совпали полностью. Тексты лягут рядом с треками файлами .lrc."), say("lg:%c", kind), true, 0);
	if (kind == 'c') {
		char folder[PATH_SIZE], next[PATH_SIZE];
		for (int i = 0, end; i < of.count && shown < SHOWN; i = end, shown++) {
			int tried = 0;
			bool mixed = false;
			folder_of(of.one[i].path, folder);
			for (end = i; end < of.count; end++) {
				folder_of(of.one[end].path, next);
				if (strcmp(next, folder))
					break;
				tried += of.one[end].tried;
				mixed = mixed || strcasecmp(of.one[end].artist, of.one[i].artist);
			}
			if (!shown)
				heading(L("Folders", "Папки"));
			line_open(folder[0] ? file_name(folder) : L("Card", "Карта"), tried == end - i ? L("Not found by themselves", "Сами не нашлись") : mixed ? L("Different artists", "Разные исполнители") : of.one[i].artist, folder[0] ? say("lb:%s", folder) : say("l:%s", of.one[i].path));
			page_text("cover", "%s", of.one[i].path);
			page_text("value", "%d", end - i);
			page_close();
		}
	} else
		for (int tried = 0; tried < 2; tried++) {
			char folder[PATH_SIZE], was[PATH_SIZE] = "";
			if (tried && of.tried)
				heading(L("Not found by themselves", "Сами не нашлись"));
			for (int i = 0; i < of.count && shown < SHOWN; i++) {
				if (of.one[i].tried != tried)
					continue;
				folder_of(of.one[i].path, folder);
				if (!tried && strcmp(folder, was) && strcmp(folder, of.scope))
					heading(file_name(folder));
				memcpy(was, folder, sizeof(was));
				lack_line(&of.one[i]);
				shown++;
			}
		}
	if (shown == SHOWN)
		line(L("There are more", "Это не все"), say(L("The first %d are shown.", "Показаны первые %d."), SHOWN), NULL);
	if (!of.count)
		line(L("Every song has its lyrics", "У всех песен есть тексты"), L("Instrumentals and very long recordings do not count.", "Инструментальные и очень длинные записи не в счёт."), NULL);
	if (of.tried)
		button(say(L("Look for those not found again (%d)", "Искать ненайденные ещё раз (%d)"), of.tried), NULL, say("lr:%c", kind), of.tried == of.count, 0);
	if (kind == 'c') {
		line_open(L("Look through the card again", "Просмотреть карту заново"), NULL, "lc");
		page_flag("stay", true);
		page_close();
	}
	page_close();
	return page_end();
}

static int lack_scan_page(char kind, const char *scope, bool anew) {
	int seen, without;
	if (lack_scan(kind, scope, anew, &seen, &without))
		return lacks_page(kind);
	page_text("title", "%s", L("Tracks without lyrics", "Треки без текстов"));
	page_text("text", L("Looking through the music…\n%d tracks seen, %d without lyrics.", "Просматриваю музыку…\nТреков: %d, без текста: %d."), seen, without);
	page_number("refresh", 0);
	return page_end();
}

// --- all of them at once: one after another, for as long as the page is open ---

typedef struct {
	long at; // in the list
	int left, got;
	char path[PATH_SIZE]; // the next one
	long after;
} auto_t;

static bool auto_read(char kind, int most, auto_t *out) {
	struct stat st;
	memset(out, 0, sizeof(*out));
	if (stat(kept(kind, "auto"), &st) || (most && llabs((long long)(time(NULL) - st.st_mtime)) > most))
		return false;
	char *now = sonix_read(kept(kind, "auto"), NULL);
	bool on = now && sscanf(now, "%ld %d %d", &out->at, &out->left, &out->got) == 3;
	free(now);
	return on;
}

static void auto_keep(char kind, const auto_t *of) {
	const char *now = say("%ld %d %d\n", of->at, of->left, of->got);
	sonix_write(kept(kind, "auto"), now, strlen(now));
}

// The next of the list that has not got its words, or a mark, since.
static bool auto_next(char kind, auto_t *of) {
	paths_t none, mute;
	char *line = NULL;
	size_t room = 0;
	bool any = false;
	FILE *list = fopen(kept(kind, "list"), "r");
	paths_load(NONE, &none);
	paths_load(MUTE, &mute);
	if (list && !of->at && getline(&line, &room, list) > 0) // the folder
		of->at = ftell(list);
	if (list && !fseek(list, of->at, SEEK_SET))
		while (!any && getline(&line, &room, list) > 0) {
			line[strcspn(line, "\t\n")] = '\0';
			any = line[0] && strlen(line) < PATH_SIZE && !paths_has(&none, line) && !paths_has(&mute, line) && !words_beside(line) && access(on_card(line), R_OK) == 0;
			of->after = ftell(list);
			if (any)
				memcpy(of->path, line, strlen(line) + 1);
			else
				of->at = of->after;
		}
	if (list)
		fclose(list);
	free(line);
	return any;
}

static int auto_page(const auto_t *of) {
	page_text("title", "%s", L("Tracks without lyrics", "Треки без текстов"));
	page_text("text", L("Lyrics found: %d\nTracks to go: %d\nThe search goes on while this page is open.", "Найдено текстов: %d\nОсталось треков: %d\nПоиск идёт, пока открыта эта страница."), of->got, of->left);
	page_number("refresh", 0);
	return page_end();
}

static int auto_end(char kind, const char *said) {
	unlink(kept(kind, "auto"));
	page_text("toast", "%s", said);
	return lacks_page(kind);
}

#define ASKED 3 // questions before the page says how far it is

// `asked`: how many questions this page has had already.
static int auto_go(char kind, auto_t *of, int asked) {
	song_about_t about;
	while (auto_next(kind, of)) {
		song_about(of->path, &about);
		if (!words_senseless(&about)) {
			auto_keep(kind, of);
			return asked >= ASKED ? auto_page(of) : fetch(lrclib_exact(&about), say("la:%c0%d", kind, asked + 1));
		}
		path_add(NONE, of->path);
	}
	return auto_end(kind, say("%s: %d", L("Lyrics found", "Найдено текстов"), of->got));
}

// A question that gets no answer at all ends the page, and the next one begins with the
// same track. Twice is enough: then that one is left for another time.
static bool asked_enough(const char *path) {
	char *was = sonix_read(in_data("words.asked"), NULL);
	int times = was && !strcmp(was + (was[0] != '\0'), path) ? was[0] - '0' + 1 : 1;
	free(was);
	const char *now = say("%d%s", times < 9 ? times : 9, path);
	sonix_write(in_data("words.asked"), now, strlen(now));
	return times > 2;
}

static int auto_begin(char kind, auto_t *of) {
	if (auto_next(kind, of) && asked_enough(of->path)) {
		unlink(in_data("words.asked"));
		of->at = of->after;
		of->left -= of->left > 0;
	}
	return auto_go(kind, of, 0);
}

static int auto_start(char kind) {
	lacks_t of;
	lacks_load(kind, &of);
	auto_t now = {.left = of.count - of.tried};
	return auto_begin(kind, &now);
}

static int auto_answer(char kind, int stage, int asked) {
	auto_t of;
	song_about_t about;
	size_t size;
	unlink(in_data("words.asked")); // there was an answer, whatever it is
	if (!auto_read(kind, 0, &of) || !auto_next(kind, &of))
		return auto_go(kind, &of, asked);
	if (refused())
		return auto_end(kind, BUSY);
	song_about(of.path, &about);
	if (!stage || !lyrics_load(&came) || strcmp(came.path, of.path)) {
		memset(&came, 0, sizeof(came));
		snprintf(came.path, sizeof(came.path), "%s", of.path);
	}
	char *answer = answer_read(&size);
	lyrics_read(answer, &came);
	free(answer);
	// What was asked for by its name and length is it, whatever its brackets say.
	int best = stage ? lyrics_sure(&came, &about) : came.count - 1;
	if (stage && best < 0 && came.exact)
		best = 0;
	if (!stage && !came.voiceless && (best < 0 || !came.one[best].timed)) {
		came.exact = best >= 0;
		lyrics_keep(&came);
		return fetch(lrclib_tags(&about), say("la:%c1%d", kind, asked + 1));
	}
	if (best < 0)
		path_add(came.voiceless ? MUTE : NONE, of.path);
	else {
		const lyric_t *one = &came.one[best];
		// The times of a longer or a shorter recording would be out of step.
		char *plain = !one->timed || times_fit(one, about.seconds) ? NULL : lyrics_plain(lyric_text(&came, best));
		bool well = words_save(of.path, plain ? plain : lyric_text(&came, best));
		free(plain);
		if (!well)
			return auto_end(kind, L("Not saved: the card does not take the file", "Не сохранено: файл не записался на карту"));
		got_add(of.path);
		of.got++;
		if (playing(of.path))
			changed(of.path);
	}
	of.at = of.after;
	of.left -= of.left > 0;
	auto_keep(kind, &of);
	return auto_go(kind, &of, asked);
}

// Forgets that they were not found, and looks again.
static int auto_again(char kind) {
	lacks_t of;
	paths_t none;
	bytes_t out = {0};
	lacks_load(kind, &of);
	paths_load(NONE, &none);
	for (int i = 0; i < none.count; i++)
		if (!below(none.at[i], of.scope))
			clean_put(&out, none.at[i], '\n');
	if (!out.failed)
		sonix_write(NONE, out.at ? (void *)out.at : (void *)"", out.size);
	free(out.at);
	return auto_start(kind);
}

static int lacks_open(const char *scope) {
	char kind = scope[0] ? 'p' : 'c', *list = sonix_read(kept(kind, "list"), NULL);
	bool same = list && !strncmp(list, scope, strlen(scope)) && list[strlen(scope)] == '\n';
	auto_t of;
	struct stat st;
	free(list);
	// Coming by itself once more it is at once; later it is a person who came back.
	if (same && auto_read(kind, 5, &of))
		return auto_begin(kind, &of);
	if (kind == 'c') {
		bool on = stat(kept(kind, "scan"), &st) == 0;
		return same && !on ? lacks_page(kind) : lack_scan_page(kind, scope, !on);
	}
	char *was = sonix_read(kept(kind, "part"), NULL);
	bool on = was && !strncmp(was, scope, strlen(scope)) && was[strlen(scope)] == '\n' && stat(kept(kind, "scan"), &st) == 0;
	free(was);
	return lack_scan_page(kind, scope, !on);
}

// ---------------------------------------------------------------------------

bool words_pages(const char *open, const char *input, int *result) {
	const char *colon = strchr(open, ':'), *rest = colon ? colon + 1 : "";
	size_t name = colon ? (size_t)(colon - open) : strlen(open);
#define IS(text) (name == sizeof(text) - 1 && !memcmp(open, text, name))
	if (IS("lyrics")) { // from the menu of a track
		sonix_setting_put("visiting", 1);
		*result = track_open(input);
	} else if (IS("l"))
		*result = track_open(rest);
	else if (IS("ls"))
		*result = track_answer(atoi(rest));
	else if (IS("lw"))
		*result = track_words(input);
	else if (IS("lp"))
		*result = preview_page(atoi(rest));
	else if (IS("lk"))
		*result = track_save(atoi(rest), rest[0] && rest[strlen(rest) - 1] == 't');
	else if (IS("lo") || IS("ly"))
		*result = own_page(rest, open[1] == 'y');
	else if (IS("lz"))
		*result = own_delete(rest);
	else if (IS("lb"))
		*result = lacks_open(rest);
	else if (IS("lc"))
		*result = lack_scan_page('c', "", true);
	else if (IS("lg"))
		*result = auto_start(rest[0]);
	else if (IS("lr"))
		*result = auto_again(rest[0]);
	else if (IS("la") && strlen(rest) >= 3)
		*result = auto_answer(rest[0], rest[1] - '0', atoi(rest + 2));
	else
		return false;
	return true;
}
