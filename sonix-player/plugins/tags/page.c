#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "../sdk/sonix.h"
#include "found.h"
#include "src/system/core/json.h"

// Covers and tags: found on the network and put beside the music or into it, typed anew,
// guessed from the names of files. What a page is asked for by its first letters:
//
//   cover, c:path	  covers for the album of this track
//   edit, f:path	  the tags of a track
//   d:path			  a folder
//   n:path			  the tags of a track from the network
//   i:path			  those of a whole album, for a folder
//   b				  albums without covers

#define FRESH 900 // seconds what was found is good for
#define SHOWN 300 // files or folders on one page
#define SCAN_US 3000000

static found_t found;

static void heading(const char *title) {
	page_open(NULL, '{');
	page_text("title", "%s", title);
	page_flag("heading", true);
	page_close();
}

static void line_open(const char *title, const char *note, const char *open) {
	page_open(NULL, '{');
	page_text("title", "%s", title);
	if (note && note[0])
		page_text("note", "%s", note);
	if (open)
		page_text("open", "%s", open);
}

static void line(const char *title, const char *note, const char *open) {
	line_open(title, note, open);
	page_close();
}

static void button(const char *title, const char *note, const char *open, bool main, int seconds) {
	line_open(title, note, open);
	page_flag("button", true);
	page_flag("main", main);
	if (seconds)
		page_number("seconds", seconds);
	page_close();
}

static int fetch(const char *url, const char *then) {
	page_text("fetch", "%s", url);
	page_text("open", "%s", then);
	return page_end();
}

static bool fresh(time_t when) { return llabs((long long)(time(NULL) - when)) < FRESH; }

static const char *without_end(const char *name) {
	const char *dot = strrchr(name, '.');
	return say("%.*s", dot ? (int)(dot - name) : (int)strlen(name), name);
}

// "Artist · Album · 2001", without what is not there.
static const char *joined(const char *a, const char *b, const char *c) {
	return say("%s%s%s%s%s", a, a[0] && b[0] ? " · " : "", b, (a[0] || b[0]) && c[0] ? " · " : "", c);
}

static bool worked(void); // what was planned is done; true when there is nothing to add to the page

// ---------------------------------------------------------------------------
// searching: covers, one track, a whole album
// ---------------------------------------------------------------------------

typedef struct {
	char key;
	const char *file;
	bool songs;
} search_t;
static const search_t COVERS = {'c', "covers", false}, SONGS = {'n', "songs", true}, DISCS = {'i', "discs", false};

static int covers_page(void);
static int songs_page(void);
static int discs_page(void);

static int search_show(const search_t *of) { return of == &COVERS ? covers_page() : of == &SONGS ? songs_page() : discs_page(); }

// Who and what: by the tags, and where they are silent by the names of the files.
static void known(const char *path, const tags_t *tags, guess_t *out) {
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

static void known_file(const char *path, guess_t *out) {
	tags_t *tags = calloc(1, sizeof(*tags));
	memset(out, 0, sizeof(*out));
	if (tags) {
		tags_read(on_card(path), tags);
		known(path, tags, out);
	}
	free(tags);
}

// The next address to ask, or the page with what there is.
static int search_next(const search_t *of, int stage) {
	const char *url = NULL, *words = found.words;
	guess_t about;
	if (of == &SONGS)
		url = stage == 0 ? apple(words, true) : stage == 1 && found.count < 4 ? deezer_tracks(words) : NULL;
	else if (stage == 0)
		url = deezer_albums(words);
	else if (stage == 1 && of == &COVERS)
		url = found.count < 6 ? apple(words, false) : NULL;
	else if (stage == 2 && !found.count) { // nothing by the album: by the track then
		if (!found.typed) {
			char other[200];
			known_file(found.path, &about);
			words_join(other, sizeof(other), about.artist, about.title);
			words = say("%s", other);
		}
		url = deezer_tracks(words);
	} else if (stage == 1)
		return search_next(of, 2);
	found.when = time(NULL);
	found_save(of->file, &found);
	return url ? fetch(url, say("%cs:%d", of->key, stage)) : search_show(of);
}

static int search_answer(const search_t *of, int stage) {
	size_t size;
	found_load(of->file, &found);
	char *answer = answer_read(&size);
	bool apples = of == &SONGS ? stage == 0 : stage == 1;
	(apples ? apple_read : deezer_read)(answer, of->songs || stage == 2, &found);
	free(answer);
	return search_next(of, stage + 1);
}

static int search_words(const search_t *of, const char *words) {
	found_load(of->file, &found);
	snprintf(found.words, sizeof(found.words), "%s", words);
	found.typed = true;
	found.count = 0;
	return search_next(of, 0);
}

// `path` is a track; for a whole album one of its tracks.
static int search_page(const search_t *of, const char *path) {
	if (found_load(of->file, &found) && !strcmp(found.path, path) && fresh(found.when) && found.count)
		return search_show(of);
	guess_t about;
	known_file(path, &about);
	memset(&found, 0, sizeof(found));
	snprintf(found.path, sizeof(found.path), "%s", path);
	words_join(found.words, sizeof(found.words), about.artist, of->songs || !about.album[0] ? about.title : about.album);
	return search_next(of, 0);
}

static void words_line(char key) {
	line_open(L("Looking for", "Что искать"), found.words, say("%cw", key));
	page_text("edit", "%s", found.words);
	page_close();
}

static void nothing_found(void) {
	line(L("Nothing found", "Ничего не нашлось"), L("Try other words: only the artist, or the name without what is in brackets.", "Попробуйте другие слова: только исполнителя или название без того, что в скобках."), NULL);
}

static void tiles(const char *open) {
	page_open(NULL, '{');
	page_open("tiles", '[');
	for (int i = 0; i < found.count; i++) {
		page_open(NULL, '{');
		page_text("picture", "%s", found.one[i].small);
		page_text("title", "%s", found.one[i].text[TAG_ALBUM]);
		page_text("note", "%s", found.one[i].text[TAG_ARTIST]);
		page_text("open", "%s:%d", open, i);
		page_close();
	}
	page_close();
	page_close();
}

// ---------------------------------------------------------------------------
// covers
// ---------------------------------------------------------------------------

static int covers_page(void) {
	guess_t about;
	known_file(found.path, &about);
	found_sort(&found, about.artist, about.album);
	found_save(COVERS.file, &found);
	page_text("title", "%s", L("Find cover", "Найти обложку"));
	page_open("items", '[');
	line_open(about.album[0] ? about.album : about.title, about.artist, NULL);
	page_text("cover", "%s", found.path);
	page_close();
	words_line('c');
	if (found.count)
		tiles("pick");
	else
		nothing_found();
	page_close();
	return page_end();
}

static int pick_page(int at) {
	found_load(COVERS.file, &found);
	if (at < 0 || at >= found.count) {
		page_number("back", 1);
		return page_end();
	}
	const one_t *one = &found.one[at];
	album_t album;
	album_of(found.path, &album);
	char folder[PATH_SIZE];
	folder_of(found.path, folder);
	bool inside = sonix_setting("inside", 0), whole = album.whole && folder[0], together = whole || (album.own->text[TAG_ALBUM][0] && album.count > 1);
	page_text("title", "%s", L("Cover", "Обложка"));
	page_open("items", '[');
	page_open(NULL, '{');
	page_text("picture", "%s", one->big);
	page_close();
	line(one->text[TAG_ALBUM], one->text[TAG_ARTIST], NULL);
	const char *tracks = many(album.count, "track|tracks", "трек|трека|треков");
	const char *old = whole ? cover_replaced(&album.folder) : NULL;
	if (together)
		button(album.count > 1 ? L("For the whole album", "Всему альбому") : L("Set this cover", "Поставить обложку"),
			   whole ? say(old ? L("%s. The file %s in the folder will be replaced.", "%s. Картинка %s в папке будет заменена.") : L("%s. The picture will be the file %s in the folder.", "%s. Картинка ляжет в папку файлом %s."), tracks, old ? old : "cover.jpg")
					 : say(L("%s. There are other albums in the folder, so the picture goes into the files.", "%s. В папке есть и другие альбомы, поэтому картинка запишется в сами файлы."), tracks),
			   say("put:a:%d", at), true, 300);
	if (!together || album.count > 1)
		button(L("Only for this track", "Только этому треку"), L("The picture goes into the file itself.", "Картинка запишется в сам файл."), say("put:t:%d", at), !together, 300);
	if (whole) {
		line_open(L("Write it into the files too", "Записать и в сами файлы"), album.pictured ? L("Those that have a picture inside already get the new one in any case.", "Там, где картинка внутри уже есть, она заменится в любом случае.") : L("Other programs will see the cover as well.", "Обложку увидят и другие программы."), say("inside:%d", at));
		page_flag("switch", inside);
		page_flag("stay", true);
		page_close();
	}
	page_close();
	return page_end();
}

static bool cover_apply(char what) {
	album_t album;
	album_of(found.path, &album);
	bool inside = sonix_setting("inside", 0), track = what == 't';
	char folder[PATH_SIZE], made[PATH_SIZE];
	folder_of(found.path, folder);
	bool visiting = sonix_setting("visiting", 0);
	plan_t plan;
	plan_begin(&plan, visiting ? THEN_LEAVE : THEN_BACK, visiting ? 0 : 2, L("The cover is set", "Обложка поставлена"), true);
	tag_result_t result = TAG_OK;
	if (track) {
		// Beside the music the picture would be taken for that of others as well.
		tags_t tags;
		if (tags_read(on_card(found.path), &tags))
			plan_file(&plan, found.path);
		else {
			result = cover_beside(folder, found.path, made);
			plan_changed(&plan, found.path);
		}
	} else {
		bool whole = album.whole && folder[0];
		if (whole)
			result = cover_beside(folder, NULL, made);
		for (int i = 0; i < album.count; i++) {
			const song_t *song = &album.folder.song[album.of[i]];
			(!whole || inside || (song->tags && song->tags->picture) ? plan_file : plan_changed)(&plan, song->path);
		}
	}
	if (result != TAG_OK) {
		page_text("toast", "%s: %s", L("Not set", "Не поставлена"), result_text(result));
		return false;
	}
	return plan_go(&plan);
}

// A picture came: into the file for it. False when it is none.
static bool picture_take(void) {
	size_t size;
	int width, height;
	char *body = answer_read(&size);
	bool well = body && picture_type((uint8_t *)body, size, &width, &height) && sonix_write(in_data(PICTURE_FILE), body, size);
	free(body);
	return well;
}

static int put_answer(char what, int at) {
	found_load(COVERS.file, &found);
	if (!picture_take())
		page_text("toast", "%s", L("The picture did not come", "Картинка не пришла"));
	else if (cover_apply(what) && worked())
		return page_end();
	return pick_page(at);
}

// ---------------------------------------------------------------------------
// the tags of a track and of a folder
// ---------------------------------------------------------------------------

static const char *field_name(int field) {
	const char *const EN[TAG_FIELDS] = {"Title", "Artist", "Album", "Album artist", "Year", "Genre", "Track number", "Disc number"};
	const char *const RU[TAG_FIELDS] = {"Название", "Исполнитель", "Альбом", "Исполнитель альбома", "Год", "Жанр", "Номер трека", "Номер диска"};
	return L(EN, RU)[field];
}

// `now`: NULL when the files of a folder do not agree.
static void field_line(int field, const char *now, const draft_t *draft) {
	const char *shown = draft->has[field] ? draft->text[field] : now;
	line_open(field_name(field), shown ? (shown[0] ? shown : "—") : L("Not the same everywhere", "У треков разное"), say("set:%d", field));
	if (draft->has[field])
		page_text("value", "%s", L("changed", "изменено"));
	page_text("edit", "%s", shown ? shown : "");
	page_close();
}

static void draft_buttons(const char *save, const char *note) {
	button(save, note, "save", true, 300);
	button(L("Do not change", "Не менять"), NULL, "drop", false, 0);
}

// The one that is kept, when it is for this path; else a new one.
static void draft_for(const char *path, bool folder, bool menu, draft_t *out) {
	if (draft_load(out) && !strcmp(out->path, path) && out->folder == folder && (out->menu == menu || !folder))
		return;
	memset(out, 0, sizeof(*out));
	snprintf(out->path, sizeof(out->path), "%s", path);
	out->folder = folder;
	out->menu = menu;
	draft_save(out);
}

// The fields whose letters were taken for others, and an example of what becomes of them.
static int garbled(const tags_t *tags, const char **example) {
	static char shown[2 * TAG_SIZE + 16];
	char right[TAG_SIZE];
	int count = 0;
	for (int i = 0; tags && i < TAG_FIELDS; i++)
		if (text_repair(right, tags->text[i])) {
			if (!count++ && !*example) {
				snprintf(shown, sizeof(shown), L("%s will be %s", "«%s» станет «%s»"), tags->text[i], right);
				*example = shown;
			}
		}
	return count;
}

static void garbled_line(const char *example, int tracks) {
	line_open(L("Repair the letters", "Исправить буквы"), example, "letters");
	if (tracks)
		page_text("value", "%d", tracks);
	page_flag("stay", true);
	page_close();
}

static int file_page(const char *path, bool menu) {
	draft_t draft;
	tags_t tags;
	draft_for(path, false, menu, &draft);
	bool known_kind = tags_read(on_card(path), &tags);
	page_text("title", "%s", L("Tags", "Теги"));
	page_open("items", '[');
	line_open(tags.text[TAG_TITLE][0] ? tags.text[TAG_TITLE] : without_end(file_name(path)), file_name(path), NULL);
	page_text("cover", "%s", path);
	page_close();
	if (!known_kind) {
		line(L("This file cannot be changed", "Этот файл изменить нельзя"), L("Its format has no tags this plugin can write.", "Теги такого формата плагин записывать не умеет."), NULL);
		page_close();
		return page_end();
	}
	if (draft_any(&draft))
		draft_buttons(L("Save", "Сохранить"), NULL);
	heading(L("Tags", "Теги"));
	for (int i = 0; i < TAG_FIELDS; i++)
		field_line(i, tags.text[i], &draft);
	heading(L("Fill in", "Заполнить"));
	const char *example = NULL;
	if (garbled(&tags, &example))
		garbled_line(example, 0);
	line(L("From the internet", "Из интернета"), L("Finds the track in Apple's and Deezer's catalogues", "Найти этот трек в каталогах Apple и Deezer"), say("n:%s", path));
	line_open(L("From the file's name", "Из имени файла"), L("\"Artist - Title\", number, folder", "«Исполнитель - Название», номер, папка"), "guess");
	page_flag("stay", true);
	page_close();
	line(L("Find cover", "Найти обложку"), NULL, say("c:%s", path));
	page_close();
	return page_end();
}

static const char *common(const folder_t *folder, int field) {
	const char *is = NULL;
	for (int i = 0; i < folder->count; i++) {
		if (!folder->song[i].tags)
			continue;
		if (is && strcmp(is, folder->song[i].tags->text[field]))
			return NULL;
		is = folder->song[i].tags->text[field];
	}
	return is ? is : "";
}

static int folder_page(const char *path) {
	static const int FIELDS[] = {TAG_ARTIST, TAG_ALBUM, TAG_ALBUM_ARTIST, TAG_YEAR, TAG_GENRE};
	folder_t folder;
	draft_t draft;
	folder_read(path, true, &folder);
	bool music = folder.count > 0 && folder.count <= FOLDER_MOST;
	page_text("title", "%s", path[0] ? file_name(path) : L("Card", "Карта"));
	page_open("items", '[');
	if (music && path[0]) {
		draft_for(path, true, false, &draft);
		const char *album = common(&folder, TAG_ALBUM);
		line_open(album && album[0] ? album : file_name(path), many(folder.count, "track|tracks", "трек|трека|треков"), NULL);
		page_text("cover", "%s", folder.song[0].path);
		page_close();
		if (draft_any(&draft))
			draft_buttons(say(L("Save for all (%d)", "Сохранить всем (%d)"), folder.count), draft.numbers ? L("The tracks will be numbered in the order below.", "Треки получат номера по порядку, как в списке ниже.") : NULL);
		heading(L("For all tracks here", "Для всех треков папки"));
		for (size_t i = 0; i < sizeof(FIELDS) / sizeof(FIELDS[0]); i++)
			field_line(FIELDS[i], common(&folder, FIELDS[i]), &draft);
		heading(L("Fill in", "Заполнить"));
		const char *example = NULL;
		int wrong = 0;
		for (int i = 0; i < folder.count; i++)
			wrong += garbled(folder.song[i].tags, &example) > 0;
		if (wrong)
			garbled_line(example, wrong);
		line(L("The album from the internet", "Альбом из интернета"), L("Names, numbers, year and genre at once", "Сразу названия, номера, год и жанр"), say("i:%s", folder.song[0].path));
		line_open(L("Number the tracks", "Пронумеровать треки"), L("In the order of their files", "По порядку файлов"), "number");
		page_flag("stay", true);
		page_close();
		line(L("Find cover", "Найти обложку"), NULL, say("c:%s", folder.song[0].path));
	}
	if (folder.folders_count) {
		if (folder.count)
			heading(L("Folders", "Папки"));
		for (int i = 0; i < folder.folders_count && i < SHOWN; i++)
			if (strlen(path) + strlen(folder.folders[i]) + 4 < PATH_SIZE)
				line(folder.folders[i], NULL, say("d:%s%s%s", path, path[0] ? "/" : "", folder.folders[i]));
	}
	if (folder.count) {
		heading(L("Tracks", "Треки"));
		for (int i = 0; i < folder.count && i < SHOWN; i++) {
			const tags_t *tags = folder.song[i].tags;
			const char *name = file_name(folder.song[i].path);
			line_open(tags && tags->text[TAG_TITLE][0] ? tags->text[TAG_TITLE] : without_end(name), tags && tags->text[TAG_ARTIST][0] ? tags->text[TAG_ARTIST] : name, say("f:%s", folder.song[i].path));
			if (tags && tags->text[TAG_TRACK][0])
				page_text("value", "%d", atoi(tags->text[TAG_TRACK]));
			page_close();
		}
	}
	if (!folder.count && !folder.folders_count)
		line(L("Nothing here", "Здесь пусто"), L("No music and no folders.", "Нет ни музыки, ни папок."), NULL);
	page_close();
	return page_end();
}

static int draft_page(const draft_t *draft) { return draft->folder ? folder_page(draft->path) : file_page(draft->path, draft->menu); }

static int draft_set(int field, const char *text) {
	draft_t draft;
	if (!draft_load(&draft) || field < 0 || field >= TAG_FIELDS)
		return page_end();
	if (draft.folder) {
		folder_t folder;
		folder_read(draft.path, true, &folder);
		draft_put(&draft, field, text, common(&folder, field));
	} else {
		tags_t tags;
		tags_read(on_card(draft.path), &tags);
		draft_put(&draft, field, text, tags.text[field]);
	}
	draft_save(&draft);
	return draft_page(&draft);
}

static int draft_guess(void) {
	draft_t draft;
	tags_t tags;
	guess_t names;
	if (!draft_load(&draft))
		return page_end();
	tags_read(on_card(draft.path), &tags);
	guess(draft.path, &names);
	const struct {
		int field;
		const char *text;
		bool always;
	} FROM[] = {{TAG_TITLE, names.title, true}, {TAG_TRACK, names.track, true}, {TAG_ARTIST, names.artist, false}, {TAG_ALBUM, names.album, false}, {TAG_YEAR, names.year, false}};
	for (size_t i = 0; i < sizeof(FROM) / sizeof(FROM[0]); i++)
		if (FROM[i].text[0] && (FROM[i].always || !tags.text[FROM[i].field][0]) && !(FROM[i].field == TAG_TRACK && atoi(FROM[i].text) == atoi(tags.text[TAG_TRACK])))
			draft_put(&draft, FROM[i].field, FROM[i].text, tags.text[FROM[i].field]);
	if (!draft_any(&draft))
		page_text("toast", "%s", L("The tags say the same", "В тегах уже то же самое"));
	draft_save(&draft);
	return draft_page(&draft);
}

// Of a track they wait for "Save", as all that is typed does. Every track of a folder has
// its own: they are written at once.
static int letters_right(void) {
	draft_t draft;
	char right[TAG_SIZE];
	if (!draft_load(&draft))
		return page_end();
	if (!draft.folder) {
		tags_t tags;
		tags_read(on_card(draft.path), &tags);
		for (int i = 0; i < TAG_FIELDS; i++)
			if (text_repair(right, tags.text[i]))
				draft_put(&draft, i, right, tags.text[i]);
		draft_save(&draft);
		return draft_page(&draft);
	}
	folder_t folder;
	plan_t plan;
	folder_read(draft.path, true, &folder);
	plan_begin(&plan, THEN_STAY, 0, L("Saved", "Сохранено"), false);
	for (int i = 0; i < folder.count; i++) {
		const tags_t *tags = folder.song[i].tags;
		bool any = false;
		for (int k = 0; tags && k < TAG_FIELDS; k++)
			if (text_repair(right, tags->text[k])) {
				if (!any)
					plan_file(&plan, folder.song[i].path);
				any = true;
				plan_field(&plan, k, right);
			}
	}
	if (plan_go(&plan) && worked())
		return page_end();
	return draft_page(&draft);
}

static void draft_clear(draft_t *draft) {
	draft->numbers = false;
	memset(draft->has, 0, sizeof(draft->has));
	draft_save(draft);
}

static int draft_write(void) {
	draft_t draft;
	plan_t plan;
	if (!draft_load(&draft) || !draft_any(&draft))
		return draft_page(&draft);
	plan_begin(&plan, draft.menu ? THEN_LEAVE : THEN_STAY, 0, L("Saved", "Сохранено"), false);
	for (int i = 0; i < TAG_FIELDS; i++)
		if (draft.has[i])
			plan_field(&plan, i, draft.text[i]);
	if (draft.folder) {
		folder_t folder;
		folder_read(draft.path, false, &folder);
		for (int i = 0; i < folder.count; i++) {
			plan_file(&plan, folder.song[i].path);
			if (draft.numbers)
				plan_field(&plan, TAG_TRACK, say("%d", i + 1));
		}
	} else
		plan_file(&plan, draft.path);
	if (plan_go(&plan)) {
		draft_clear(&draft);
		if (worked())
			return page_end();
	}
	return draft_page(&draft);
}

// ---------------------------------------------------------------------------
// one track from the network
// ---------------------------------------------------------------------------

static int songs_page(void) {
	page_text("title", "%s", L("From the internet", "Из интернета"));
	page_open("items", '[');
	words_line('n');
	if (!found.count)
		nothing_found();
	else
		heading(L("Which one is it?", "Который из них?"));
	for (int i = 0; i < found.count; i++) {
		const one_t *one = &found.one[i];
		line_open(one->text[TAG_TITLE], joined(one->text[TAG_ARTIST], one->text[TAG_ALBUM], one->text[TAG_YEAR]), say("take:%d", i));
		page_text("cover", "%s", one->small);
		page_flag("stay", true);
		page_close();
	}
	page_close();
	return page_end();
}

static int song_taken(const one_t *one) {
	draft_t draft;
	tags_t tags;
	draft_for(found.path, false, draft_load(&draft) && draft.menu, &draft);
	tags_read(on_card(found.path), &tags);
	for (int i = 0; i < TAG_FIELDS; i++)
		if (one->text[i][0] && !((i == TAG_TRACK || i == TAG_DISC || i == TAG_YEAR) && atoi(one->text[i]) == atoi(tags.text[i])))
			draft_put(&draft, i, one->text[i], tags.text[i]);
	draft_save(&draft);
	page_text("toast", "%s", draft_any(&draft) ? L("Look it over and save", "Проверьте и сохраните") : L("The tags say the same", "В тегах уже то же самое"));
	page_number("back", 1);
	return page_end();
}

static int song_take(int at) {
	found_load(SONGS.file, &found);
	if (at < 0 || at >= found.count)
		return songs_page();
	const one_t *one = &found.one[at];
	return one->id ? fetch(say("https://api.deezer.com/track/%ld", one->id), say("took:%d", at)) : song_taken(one);
}

static void genre_of(const json_doc_t *doc, char out[TAG_SIZE]) { json_obj_str(doc, json_at(doc, json_path(doc, json_root(doc), "genres.data"), 0), "name", out, TAG_SIZE); }

static int song_answer(int at, bool album) {
	size_t size;
	json_doc_t doc;
	char *answer = answer_read(&size), text[32];
	found_load(SONGS.file, &found);
	if (at < 0 || at >= found.count)
		return songs_page();
	one_t *one = &found.one[at];
	if (answer && json_parse(answer, &doc)) {
		int root = json_root(&doc);
		if (album) {
			genre_of(&doc, one->text[TAG_GENRE]);
			json_obj_str(&doc, json_get(&doc, root, "artist"), "name", one->text[TAG_ALBUM_ARTIST], TAG_SIZE);
		} else {
			if (json_obj_str(&doc, root, "release_date", text, sizeof(text)) && text[0] != '0')
				snprintf(one->text[TAG_YEAR], TAG_SIZE, "%.4s", text);
			long track = json_obj_long(&doc, root, "track_position", 0);
			if (track > 0)
				snprintf(one->text[TAG_TRACK], TAG_SIZE, "%ld", track);
		}
		json_free(&doc);
		found_save(SONGS.file, &found);
	}
	free(answer);
	return album || !one->album ? song_taken(one) : fetch(say("https://api.deezer.com/album/%ld", one->album), say("tooka:%d", at));
}

// ---------------------------------------------------------------------------
// a whole album from the network
// ---------------------------------------------------------------------------

typedef struct {
	char title[TAG_SIZE], artist[TAG_SIZE];
	int number, disc;
	bool used;
} listed_t;
#define LISTED 200
static struct {
	int count;
	bool discs; // more than one
	listed_t track[LISTED];
} list;

static int discs_page(void) {
	page_text("title", "%s", L("Album from the internet", "Альбом из интернета"));
	page_open("items", '[');
	words_line('i');
	if (found.count)
		tiles("disc");
	else
		nothing_found();
	page_close();
	return page_end();
}

static int disc_begin(int at) {
	found_load(DISCS.file, &found);
	return at < 0 || at >= found.count ? discs_page() : fetch(say("https://api.deezer.com/album/%ld", found.one[at].album), say("disca:%d", at));
}

static int disc_answer(int at) {
	size_t size;
	json_doc_t doc;
	char *answer = answer_read(&size), text[32];
	found_load(DISCS.file, &found);
	if (at < 0 || at >= found.count)
		return discs_page();
	one_t *one = &found.one[at];
	if (answer && json_parse(answer, &doc)) {
		genre_of(&doc, one->text[TAG_GENRE]);
		if (json_obj_str(&doc, json_root(&doc), "release_date", text, sizeof(text)) && text[0] != '0')
			snprintf(one->text[TAG_YEAR], TAG_SIZE, "%.4s", text);
		json_free(&doc);
	}
	free(answer);
	found_save(DISCS.file, &found);
	return fetch(say("https://api.deezer.com/album/%ld/tracks?limit=%d", one->album, LISTED), say("discl:%d", at));
}

// No name at all, or one a program gave: "Track 03", "Дорожка 3", "03".
static bool nameless(const char *title) {
	char name[256];
	name_fold(title, name, sizeof(name));
	const char *from = !strncmp(name, "track", 5) ? name + 5 : !strncmp(name, "дорожка", 14) ? name + 14 : !strncmp(name, "audiotrack", 10) ? name + 10 : !strncmp(name, "трек", 8) ? name + 8 : name;
	return from[strspn(from, "0123456789")] == '\0';
}

// Which of the album's tracks each file is, -1 for none: by the name, by the number, and
// when there are as many of the ones as of the others by the order.
static void discs_match(const folder_t *folder, int *is) {
	struct {
		char title[256];
		int number, disc;
	} *of = calloc((size_t)folder->count + 1, sizeof(*of));
	for (int i = 0; i < folder->count; i++) {
		guess_t names;
		const tags_t *tags = folder->song[i].tags;
		guess(folder->song[i].path, &names);
		is[i] = -1;
		if (!of)
			continue;
		snprintf(of[i].title, sizeof(of[i].title), "%s", tags && !nameless(tags->text[TAG_TITLE]) ? tags->text[TAG_TITLE] : names.title);
		of[i].number = atoi(tags && tags->text[TAG_TRACK][0] ? tags->text[TAG_TRACK] : names.track);
		of[i].disc = tags ? atoi(tags->text[TAG_DISC]) : 0;
	}
	if (!of)
		return;
	bool even = folder->count == list.count;
	for (int pass = 0; pass < 3; pass++)
		for (int i = 0; i < folder->count; i++)
			for (int k = 0; k < list.count && is[i] < 0; k++) {
				listed_t *one = &list.track[k];
				bool same = pass == 0	? name_same(of[i].title, one->title)
							: pass == 1 ? of[i].number > 0 && of[i].number == one->number && (of[i].disc == one->disc || (!of[i].disc && one->disc == 1) || !list.discs) && (even || nameless(of[i].title))
										: even;
				if (same && !one->used) {
					one->used = true;
					is[i] = k;
				}
			}
	free(of);
}

static void list_load(void) {
	size_t size;
	char *all = sonix_read(in_data("list"), &size);
	memset(&list, 0, sizeof(list));
	if (all && size == sizeof(list))
		memcpy(&list, all, size);
	free(all);
	for (int i = 0; i < list.count; i++)
		list.track[i].used = false;
}

static int disc_page(int at) {
	const one_t *one = &found.one[at];
	folder_t folder;
	char path[PATH_SIZE];
	folder_of(found.path, path);
	folder_read(path, true, &folder);
	int *is = calloc((size_t)folder.count + 1, sizeof(int)), known_ones = 0;
	if (!is)
		return page_end();
	discs_match(&folder, is);
	for (int i = 0; i < folder.count; i++)
		known_ones += is[i] >= 0;
	page_text("title", "%s", L("Album from the internet", "Альбом из интернета"));
	page_open("items", '[');
	line_open(one->text[TAG_ALBUM], joined(one->text[TAG_ARTIST], one->text[TAG_YEAR], one->text[TAG_GENRE]), NULL);
	page_text("cover", "%s", one->small);
	page_close();
	if (known_ones)
		button(say(L("Save (%d)", "Сохранить (%d)"), known_ones), known_ones < folder.count ? say(L("Of %d files in the folder. The others stay as they are.", "Из файлов папки (%d) узнаны эти, остальные не изменятся."), folder.count) : NULL, say("discs:%d", at), true, 300);
	else
		line(L("Not this album", "Не тот альбом"), L("None of the files in the folder is one of its tracks.", "Среди файлов папки нет его треков."), NULL);
	heading(L("What the files will be called in the player", "Как треки будут называться в плеере"));
	for (int i = 0; i < folder.count && i < SHOWN; i++) {
		const listed_t *of = is[i] < 0 ? NULL : &list.track[is[i]];
		line_open(of ? of->title : L("— not found", "— не нашлось"), file_name(folder.song[i].path), NULL);
		if (of)
			page_text("value", "%s", list.discs ? say("%d-%d", of->disc, of->number) : say("%d", of->number));
		page_close();
	}
	page_close();
	return page_end();
}

static int disc_list(int at) {
	size_t size;
	json_doc_t doc;
	char *answer = answer_read(&size);
	found_load(DISCS.file, &found);
	if (at < 0 || at >= found.count)
		return discs_page();
	memset(&list, 0, sizeof(list));
	if (answer && json_parse(answer, &doc)) {
		int data = json_get(&doc, json_root(&doc), "data");
		for (int i = 0; i < json_len(&doc, data) && list.count < LISTED; i++) {
			int it = json_at(&doc, data, i);
			listed_t *one = &list.track[list.count++];
			json_obj_str(&doc, it, "title", one->title, sizeof(one->title));
			json_obj_str(&doc, json_get(&doc, it, "artist"), "name", one->artist, sizeof(one->artist));
			one->number = (int)json_obj_long(&doc, it, "track_position", i + 1);
			one->disc = (int)json_obj_long(&doc, it, "disk_number", 1);
			list.discs = list.discs || one->disc > 1;
		}
		json_free(&doc);
	}
	free(answer);
	sonix_write(in_data("list"), &list, sizeof(list));
	return disc_page(at);
}

static int disc_write(int at) {
	folder_t folder;
	plan_t plan;
	char path[PATH_SIZE];
	found_load(DISCS.file, &found);
	list_load();
	folder_of(found.path, path);
	folder_read(path, true, &folder);
	int *is = calloc((size_t)folder.count + 1, sizeof(int));
	if (at < 0 || at >= found.count || !is)
		return discs_page();
	const one_t *one = &found.one[at];
	discs_match(&folder, is);
	plan_begin(&plan, THEN_BACK, 2, L("Saved", "Сохранено"), false);
	plan_field(&plan, TAG_ALBUM, one->text[TAG_ALBUM]);
	plan_field(&plan, TAG_ALBUM_ARTIST, one->text[TAG_ARTIST]);
	if (one->text[TAG_YEAR][0])
		plan_field(&plan, TAG_YEAR, one->text[TAG_YEAR]);
	if (one->text[TAG_GENRE][0])
		plan_field(&plan, TAG_GENRE, one->text[TAG_GENRE]);
	for (int i = 0; i < folder.count; i++) {
		if (is[i] < 0)
			continue;
		const listed_t *of = &list.track[is[i]];
		plan_file(&plan, folder.song[i].path);
		plan_field(&plan, TAG_TITLE, of->title);
		plan_field(&plan, TAG_ARTIST, of->artist);
		plan_field(&plan, TAG_TRACK, say("%d", of->number));
		if (list.discs)
			plan_field(&plan, TAG_DISC, say("%d", of->disc));
	}
	for (int i = 0; i < list.count; i++)
		list.track[i].used = false;
	return plan_go(&plan) && worked() ? page_end() : disc_page(at);
}

// ---------------------------------------------------------------------------
// albums without covers
//
// "bare": a line for each, "a" for an album or "m" for a folder with many of them or "x"
// for one the search at once did not find; the first of its tracks, artist and album
// after tabs. "scan": how many folders have been seen, and those still to be.
// ---------------------------------------------------------------------------

typedef struct {
	char kind, *path, *artist, *album;
} bare_t;
static bare_t *bare;
static int bare_count;

static void bare_load(void) {
	char *rest = sonix_read(in_data("bare"), NULL), *line;
	int room = 0;
	while (rest && (line = strsep(&rest, "\n"))) {
		char *path = strsep(&line, "\t"), *artist = strsep(&line, "\t"), *album = strsep(&line, "\t");
		if (!album || !path[0] || (bare_count == room && !(bare = realloc(bare, (size_t)(room = room ? room * 2 : 64) * sizeof(*bare)))))
			continue;
		bare[bare_count++] = (bare_t){path[0], path + 1, artist, album};
	}
}

static void bare_save(void) {
	bytes_t out = {0};
	for (int i = 0; i < bare_count; i++) {
		const char *line = say("%c%s\t%s\t%s\n", bare[i].kind, bare[i].path, bare[i].artist, bare[i].album);
		if (bare[i].kind)
			put(&out, line, strlen(line));
	}
	put(&out, "", 1);
	if (!out.failed)
		sonix_write(in_data("bare"), out.at, out.size - 1);
	free(out.at);
}

static void no_tabs(char *text) {
	for (; *text; text++)
		if (*text == '\t' || *text == '\n')
			*text = ' ';
}

static void bare_look(const char *path, const folder_t *folder, bytes_t *out) {
	if (!folder->count || folder->picture[0])
		return;
	tags_t tags, last;
	guess_t about;
	const char *first = folder->song[0].path;
	(void)path;
	if (!tags_read(on_card(first), &tags) || tags.picture)
		return;
	tags_read(on_card(folder->song[folder->count - 1].path), &last);
	bool many_of = folder->count > FOLDER_MOST || strcasecmp(tags.text[TAG_ALBUM], last.text[TAG_ALBUM]) || (!tags.text[TAG_ALBUM][0] && strcasecmp(tags.text[TAG_ARTIST], last.text[TAG_ARTIST])) || !folder->folder[0];
	known(first, &tags, &about);
	if (many_of)
		snprintf(about.album, sizeof(about.album), "%s", folder->folder[0] ? file_name(folder->folder) : L("Card", "Карта"));
	no_tabs(about.artist);
	no_tabs(about.album);
	const char *line = say("%c%s\t%s\t%s\n", many_of ? 'm' : 'a', first, many_of ? "" : about.artist, about.album[0] ? about.album : file_name(folder->folder));
	put(out, line, strlen(line));
}

static void folder_free(folder_t *folder) {
	for (int i = 0; i < folder->count; i++) {
		free(folder->song[i].path);
		free(folder->song[i].tags);
	}
	for (int i = 0; i < folder->folders_count; i++)
		free(folder->folders[i]);
	free(folder->song);
	free(folder->folders);
}

// The card, folder by folder, a few seconds of it. True when all of it has been seen.
static bool scan_go(bool anew, int *seen, int *without) {
	size_t size = 0;
	char *was = anew ? NULL : sonix_read(in_data("scan"), &size), *lines = anew ? NULL : sonix_read(in_data("bare.part"), NULL);
	bytes_t out = {0}, left = {0};
	*seen = was ? atoi(was) : 0;
	if (lines)
		put(&out, lines, strlen(lines));
	free(lines);
	// Folders still to be looked into, each ended by a line's end; the last one is next.
	if (was) {
		size_t head = strcspn(was, "\n") + 1;
		if (head < size)
			put(&left, was + head, size - head);
	} else
		put(&left, "\n", 1);
	free(was);
	int64_t until = sonix_now_us() + SCAN_US;
	while (left.size && !left.failed && sonix_now_us() < until) {
		char path[PATH_SIZE];
		size_t from = left.size - 1;
		while (from && left.at[from - 1] != '\n')
			from--;
		snprintf(path, sizeof(path), "%.*s", (int)(left.size - 1 - from), (char *)left.at + from);
		left.size = from;
		folder_t folder;
		folder_read(path, false, &folder);
		bare_look(path, &folder, &out);
		++*seen;
		for (int i = folder.folders_count; i-- > 0;)
			if (strlen(path) + strlen(folder.folders[i]) + 4 < PATH_SIZE && !strchr(folder.folders[i], '\n')) {
				const char *line = say("%s%s%s\n", path, path[0] ? "/" : "", folder.folders[i]);
				put(&left, line, strlen(line));
			}
		folder_free(&folder);
	}
	*without = 0;
	for (size_t i = 0; i < out.size; i++)
		*without += out.at[i] == '\n';
	bool all = !left.size || left.failed || out.failed;
	sonix_write(in_data(all ? "bare" : "bare.part"), out.at ? (void *)out.at : (void *)"", out.failed ? 0 : out.size);
	if (all) {
		unlink(in_data("scan"));
		unlink(in_data("bare.part"));
	} else {
		bytes_t state = {0};
		const char *head = say("%d\n", *seen);
		put(&state, head, strlen(head));
		put(&state, left.at, left.size);
		if (!state.failed)
			sonix_write(in_data("scan"), state.at, state.size);
		free(state.at);
	}
	free(out.at);
	free(left.at);
	return all;
}

// The search for all of them, one album in a run: "auto" has how many were tried and how
// many found.
static int auto_page(int tried, int got) {
	int left = 0;
	for (int i = 0; i < bare_count; i++)
		left += bare[i].kind == 'a';
	page_text("title", "%s", L("Albums without covers", "Альбомы без обложек"));
	page_text("text", L("Looking for covers…\n%d found, %d albums to go.\n\nOnly those are taken whose artist and name are just the same. The search stops when you leave this page.", "Ищу обложки…\nНайдено: %d, осталось альбомов: %d.\n\nБеру только те, где исполнитель и название совпали полностью. Если уйти со страницы, поиск остановится."), got, left);
	page_number("refresh", 0);
	char now[64];
	snprintf(now, sizeof(now), "%d %d", tried, got);
	sonix_write(in_data("auto"), now, strlen(now));
	return page_end();
}

static bool auto_state(int *tried, int *got) {
	struct stat st;
	char *now = stat(in_data("auto"), &st) == 0 && llabs((long long)(time(NULL) - st.st_mtime)) < 60 ? sonix_read(in_data("auto"), NULL) : NULL;
	bool on = now && sscanf(now, "%d %d", tried, got) == 2;
	free(now);
	return on;
}

static int bare_next(void) {
	for (int i = 0; i < bare_count; i++)
		if (bare[i].kind == 'a')
			return i;
	return -1;
}

static int bare_page(void);

static int auto_go(void) {
	int at = bare_next(), tried = 0, got = 0;
	auto_state(&tried, &got);
	if (at < 0) {
		unlink(in_data("auto"));
		page_text("toast", "%s: %d", L("Covers found", "Найдено обложек"), got);
		return bare_page();
	}
	char words[200];
	words_join(words, sizeof(words), bare[at].artist, bare[at].album);
	return fetch(deezer_albums(words), "auto:0");
}

// The answer to the first question, to the second one, or the picture.
static int auto_answer(int stage) {
	int at = bare_next(), tried = 0, got = 0;
	auto_state(&tried, &got);
	if (at < 0)
		return auto_go();
	bare_t *of = &bare[at];
	if (stage < 2) {
		size_t size;
		char *answer = answer_read(&size), words[200];
		memset(&found, 0, sizeof(found));
		(stage ? apple_read : deezer_read)(answer, false, &found);
		free(answer);
		album_t album;
		album_of(of->path, &album);
		if (found_sort(&found, of->artist, of->album) && album.whole)
			return fetch(found.one[0].big, "auto:2");
		words_join(words, sizeof(words), of->artist, of->album);
		if (!stage && album.whole)
			return fetch(apple(words, false), "auto:1");
		of->kind = 'x';
	} else {
		char folder[PATH_SIZE], made[PATH_SIZE];
		folder_of(of->path, folder);
		if (picture_take() && cover_beside(folder, NULL, made) == TAG_OK) {
			folder_t of_it;
			folder_read(folder, false, &of_it);
			page_open("changed", '[');
			for (int i = 0; i < of_it.count; i++)
				page_text(NULL, "%s", of_it.song[i].path);
			page_close();
			of->kind = '\0';
			got++;
		} else
			of->kind = 'x';
	}
	bare_save();
	return auto_page(tried + 1, got);
}

static int scan_page(bool anew) {
	int seen, without;
	if (scan_go(anew, &seen, &without)) {
		bare_load();
		return bare_page();
	}
	page_text("title", "%s", L("Albums without covers", "Альбомы без обложек"));
	page_text("text", L("Looking through the card…\n%d folders seen, %d without a cover.", "Просматриваю карту…\nПапок: %d, без обложки: %d."), seen, without);
	page_number("refresh", 0);
	return page_end();
}

static int bare_page(void) {
	int found_not = 0, album = 0, shown = 0;
	// Those that got one in the meantime are not in the list.
	for (int i = 0; i < bare_count; i++) {
		char folder[PATH_SIZE];
		folder_t now;
		folder_of(bare[i].path, folder);
		if (!bare[i].kind || i >= SHOWN)
			continue;
		folder_read(folder, false, &now);
		if (now.picture[0] || !now.count)
			bare[i].kind = '\0';
		folder_free(&now);
	}
	for (int i = 0; i < bare_count; i++) {
		found_not += bare[i].kind == 'x';
		album += bare[i].kind == 'a';
	}
	page_text("title", "%s", L("Albums without covers", "Альбомы без обложек"));
	page_open("items", '[');
	if (album)
		button(L("Find all at once", "Найти все сразу"), L("Takes only the covers of albums whose artist and name are just the same.", "Поставит обложки только там, где исполнитель и название совпали полностью."), "auto", true, 0);
	for (int pass = 0; pass < 3; pass++) {
		static const char KIND[] = "axm";
		bool first = true;
		for (int i = 0; i < bare_count && shown < SHOWN; i++) {
			if (bare[i].kind != KIND[pass])
				continue;
			if (first && pass)
				heading(pass == 1 ? L("Not found by themselves", "Сами не нашлись") : L("Folders with different albums", "Папки с разными альбомами"));
			first = false;
			char folder[PATH_SIZE];
			folder_of(bare[i].path, folder);
			line_open(bare[i].album, bare[i].artist[0] ? bare[i].artist : folder, KIND[pass] == 'm' ? say("d:%s", folder) : say("c:%s", bare[i].path));
			page_text("cover", "%s", bare[i].path);
			page_close();
			shown++;
		}
	}
	if (!shown)
		line(L("Every album has a cover", "У всех альбомов есть обложки"), NULL, NULL);
	line_open(L("Look through the card again", "Просмотреть карту заново"), NULL, "scan");
	page_flag("stay", true);
	page_close();
	page_close();
	return page_end();
}

static int bare_open(void) {
	int tried, got;
	struct stat st;
	if (stat(in_data("scan"), &st) == 0)
		return scan_page(false);
	if (stat(in_data("bare"), &st))
		return scan_page(true);
	bare_load();
	return auto_state(&tried, &got) ? auto_go() : bare_page();
}

// ---------------------------------------------------------------------------

static int first_page(void) {
	const char *now = getenv("SONIX_NOW");
	sonix_setting_put("visiting", 0);
	page_open("items", '[');
	if (now && now[0] && music_name(file_name(now))) {
		tags_t tags;
		tags_read(on_card(now), &tags);
		heading(L("Playing", "Сейчас играет"));
		line_open(tags.text[TAG_TITLE][0] ? tags.text[TAG_TITLE] : without_end(file_name(now)), joined(tags.text[TAG_ARTIST], tags.text[TAG_ALBUM], ""), say("f:%s", now));
		page_text("cover", "%s", now);
		page_close();
		line(L("Find cover", "Найти обложку"), NULL, say("c:%s", now));
	}
	heading(L("On the card", "На карте"));
	line(L("Albums without covers", "Альбомы без обложек"), L("Finds them all and the covers for them", "Найдёт их все и подберёт обложки"), "b");
	line(L("Folders and tracks", "Папки и треки"), L("Tags of one track or of a whole folder", "Теги одного трека или сразу всей папки"), "d:");
	page_close();
	page_text("text", "%s", L("The same is in the menu of a track: \"Find cover\" and \"Edit tags\".", "То же самое есть в меню трека: «Найти обложку» и «Изменить теги»."));
	return page_end();
}

static bool worked(void) {
	then_t then;
	int steps;
	work_result_t is = work_go(&then, &steps);
	if (is == WORK_DONE && then == THEN_LEAVE)
		page_flag("leave", true);
	if (is == WORK_DONE && then == THEN_BACK)
		page_number("back", steps);
	return is == WORK_MORE || (is == WORK_DONE && then != THEN_STAY);
}

int main(int argc, char **argv) {
	const char *open = argc > 1 ? argv[1] : "", *input = argc > 2 ? argv[2] : "", *colon = strchr(open, ':');
	const char *rest = colon ? colon + 1 : "";
	int number = atoi(rest);
	russian = !strcmp(sonix_language(), "ru");
	page_open(NULL, '{');
	if (!sonix_data()[0] || !sonix_card()[0]) {
		page_text("text", "%s", L("There is no card.", "Нет карты."));
		return page_end();
	}
	edits_recover();
	if (worked())
		return page_end();

#define IS(name) (!strncmp(open, name ":", sizeof(name)))
	const search_t *const SEARCHES[] = {&COVERS, &SONGS, &DISCS};
	for (int i = 0; i < 3; i++)
		if (open[0] == SEARCHES[i]->key) {
			if (open[1] == ':')
				return search_page(SEARCHES[i], rest);
			if (open[1] == 'w' && !open[2])
				return search_words(SEARCHES[i], input);
			if (open[1] == 's' && open[2] == ':')
				return search_answer(SEARCHES[i], number);
		}
	if (!strcmp(open, "cover") || !strcmp(open, "edit")) { // from the menu of a track
		sonix_setting_put("visiting", 1);
		return open[0] == 'c' ? search_page(&COVERS, input) : file_page(input, true);
	}
	if (IS("pick"))
		return pick_page(number);
	if (IS("inside")) {
		sonix_setting_put("inside", !sonix_setting("inside", 0));
		return pick_page(number);
	}
	if (IS("put")) {
		found_load(COVERS.file, &found);
		int at = atoi(rest + 2);
		return at >= 0 && at < found.count ? fetch(found.one[at].big, say("got:%s", rest)) : pick_page(at);
	}
	if (IS("got"))
		return put_answer(rest[0], atoi(rest + 2));
	if (IS("f"))
		return file_page(rest, false);
	if (IS("d"))
		return folder_page(rest);
	if (IS("set"))
		return draft_set(number, input);
	if (!strcmp(open, "guess"))
		return draft_guess();
	if (!strcmp(open, "letters"))
		return letters_right();
	if (!strcmp(open, "save"))
		return draft_write();
	if (!strcmp(open, "drop") || !strcmp(open, "number")) {
		draft_t draft;
		if (!draft_load(&draft))
			return first_page();
		if (open[0] == 'd')
			draft_clear(&draft);
		else {
			draft.numbers = true;
			draft_save(&draft);
		}
		return draft_page(&draft);
	}
	if (IS("take"))
		return song_take(number);
	if (IS("took") || IS("tooka"))
		return song_answer(number, open[4] == 'a');
	if (IS("disc"))
		return disc_begin(number);
	if (IS("disca"))
		return disc_answer(number);
	if (IS("discl"))
		return disc_list(number);
	if (IS("discs"))
		return disc_write(number);
	if (!strcmp(open, "b"))
		return bare_open();
	if (!strcmp(open, "scan"))
		return scan_page(true);
	if (!strcmp(open, "auto") || IS("auto")) {
		bare_load();
		if (!colon)
			sonix_write(in_data("auto"), "0 0", 3);
		return colon ? auto_answer(number) : auto_go();
	}
	return first_page();
}
