#define _GNU_SOURCE
#include "work.h"

#include <dirent.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "../sdk/sonix.h"

#define AT_ONCE_US 4000000 // of work before the page says how far it is
#define FRESH 120		   // seconds; older work was left behind

bool russian;

static char *place(void) {
	static char texts[24][1100];
	static unsigned next;
	return texts[next++ % 24];
}

const char *say(const char *format, ...) {
	char *out = place();
	va_list args;
	va_start(args, format);
	vsnprintf(out, 1100, format, args);
	va_end(args);
	return out;
}

const char *many(long n, const char *en, const char *ru) {
	const char *from = L(en, ru);
	long tens = n % 100, ones = n % 10;
	int which = !russian ? n != 1 : tens > 10 && tens < 15 ? 2 : ones == 1 ? 0 : ones >= 2 && ones <= 4 ? 1 : 2;
	while (which--)
		from = strchr(from, '|') + 1;
	return say("%ld %.*s", n, (int)strcspn(from, "|"), from);
}

const char *on_card(const char *path) { return path[0] ? say("%s/%s", sonix_card(), path) : sonix_card(); }
const char *in_data(const char *name) { return say("%s/%s", sonix_data(), name); }

const char *result_text(tag_result_t result) {
	return result == TAG_UNKNOWN	  ? L("this kind of file cannot be changed", "такие файлы менять нельзя")
		   : result == TAG_DAMAGED	  ? L("the file is damaged where its tags are", "файл повреждён там, где лежат теги")
		   : result == TAG_NO_SPACE ? L("there is no room on the card", "на карте не хватает места")
								  : L("the card did not take it", "карта не дала записать");
}

// ---------------------------------------------------------------------------
// folders
// ---------------------------------------------------------------------------

bool music_name(const char *name) { return name[0] != '.' && tags_known(name); }

static bool picture_name(const char *name) {
	const char *dot = strrchr(name, '.');
	return name[0] != '.' && dot && (!strcasecmp(dot, ".jpg") || !strcasecmp(dot, ".jpeg") || !strcasecmp(dot, ".png"));
}

static int by_path(const void *a, const void *b) { return name_order(((const song_t *)a)->path, ((const song_t *)b)->path); }
static int by_name(const void *a, const void *b) { return name_order(*(char *const *)a, *(char *const *)b); }

static bool stem_is(const char *file, const char *stem) {
	const char *dot = strrchr(file, '.');
	size_t length = dot ? (size_t)(dot - file) : strlen(file);
	return strlen(stem) == length && !strncasecmp(file, stem, length);
}

// Which picture of a folder is its cover, as the player decides it (albumart.c): the one
// named as the folder, one with a usual name, the only one there is.
static int picture_rank(const char *file, const char *folder) {
	static const char *const USUAL[] = {"cover", "folder", "front", "albumart", "albumartsmall", "album", "artwork", "thumb"};
	if (stem_is(file, file_name(folder)))
		return 0;
	for (int i = 0; i < (int)(sizeof(USUAL) / sizeof(USUAL[0])); i++)
		if (stem_is(file, USUAL[i]))
			return 1 + i;
	return 100;
}

bool folder_read(const char *path, bool tags, folder_t *out) {
	memset(out, 0, sizeof(*out));
	snprintf(out->folder, sizeof(out->folder), "%s", path);
	DIR *dir = opendir(on_card(path));
	if (!dir)
		return false;
	int rank = 1000, pictures = 0;
	for (struct dirent *one; (one = readdir(dir));) {
		const char *name = one->d_name;
		if (name[0] == '.' || !strcasecmp(name, "System Volume Information"))
			continue;
		bool folder = one->d_type == DT_DIR;
		if (one->d_type == DT_UNKNOWN) {
			struct stat st;
			folder = stat(on_card(say("%s%s%s", path, path[0] ? "/" : "", name)), &st) == 0 && S_ISDIR(st.st_mode);
		}
		if (picture_name(name) && !folder) {
			pictures++;
			int now = picture_rank(name, path);
			if (now < rank) {
				rank = now;
				snprintf(out->picture, sizeof(out->picture), "%s", name);
			}
		}
		if (!folder && !music_name(name))
			continue;
		int count = folder ? out->folders_count : out->count;
		if (!(count & (count - 1))) { // room for twice as many
			size_t room = count ? (size_t)count * 2 : 1, each = folder ? sizeof(char *) : sizeof(song_t);
			void *more = realloc(folder ? (void *)out->folders : (void *)out->song, room * each);
			if (!more)
				break;
			if (folder)
				out->folders = more;
			else
				out->song = more;
		}
		if (folder)
			out->folders[out->folders_count++] = strdup(name);
		else
			out->song[out->count++] = (song_t){strdup(say("%s%s%s", path, path[0] ? "/" : "", name)), NULL};
	}
	closedir(dir);
	// The only one is the cover, unless it is that of one track.
	for (int i = 0; rank == 100 && i < out->count; i++) {
		char stem[256];
		snprintf(stem, sizeof(stem), "%s", file_name(out->song[i].path));
		*strrchr(stem, '.') = '\0';
		pictures += stem_is(out->picture, stem);
	}
	if (rank == 100 && pictures > 1)
		out->picture[0] = '\0';
	if (out->count)
		qsort(out->song, (size_t)out->count, sizeof(song_t), by_path);
	if (out->folders_count)
		qsort(out->folders, (size_t)out->folders_count, sizeof(char *), by_name);
	for (int i = 0; tags && i < out->count && i < FOLDER_MOST; i++)
		if ((out->song[i].tags = calloc(1, sizeof(tags_t))))
			tags_read(on_card(out->song[i].path), out->song[i].tags);
	return true;
}

void folder_free(folder_t *folder) {
	for (int i = 0; i < folder->count; i++) {
		free(folder->song[i].path);
		free(folder->song[i].tags);
	}
	for (int i = 0; i < folder->folders_count; i++)
		free(folder->folders[i]);
	free(folder->song);
	free(folder->folders);
}

void album_of(const char *path, album_t *out) {
	static tags_t alone;
	char folder[PATH_SIZE];
	memset(out, 0, sizeof(*out));
	folder_of(path, folder);
	tags_read(on_card(path), &alone);
	out->own = &alone;
	folder_read(folder, false, &out->folder);
	out->of = calloc((size_t)out->folder.count + 1, sizeof(int));
	out->whole = out->folder.count <= FOLDER_MOST;
	for (int i = 0; out->of && i < out->folder.count; i++) {
		song_t *song = &out->folder.song[i];
		bool own = !strcmp(song->path, path);
		if (out->folder.count <= FOLDER_MOST && (song->tags = calloc(1, sizeof(tags_t))))
			tags_read(on_card(song->path), song->tags);
		bool with = own || (song->tags && !strcasecmp(song->tags->text[TAG_ALBUM], alone.text[TAG_ALBUM]));
		if (with) {
			out->of[out->count++] = i;
			out->pictured += song->tags ? song->tags->picture : own && alone.picture;
		} else
			out->whole = false;
	}
}

// ---------------------------------------------------------------------------
// the draft: the path, what it is, and "3=text" for every field
// ---------------------------------------------------------------------------

bool draft_load(draft_t *out) {
	memset(out, 0, sizeof(*out));
	char *all = sonix_read(in_data("draft"), NULL), *rest = all, *line;
	if (!all)
		return false;
	if ((line = strsep(&rest, "\n")))
		snprintf(out->path, sizeof(out->path), "%s", line);
	if ((line = strsep(&rest, "\n"))) {
		out->folder = strchr(line, 'd') != NULL;
		out->menu = strchr(line, 'm') != NULL;
		out->numbers = strchr(line, 'n') != NULL;
	}
	while ((line = strsep(&rest, "\n")))
		if (line[0] >= '0' && line[0] < '0' + TAG_FIELDS && line[1] == '=') {
			out->has[line[0] - '0'] = true;
			snprintf(out->text[line[0] - '0'], TAG_SIZE, "%s", line + 2);
		}
	free(all);
	return true;
}

void draft_save(const draft_t *draft) {
	bytes_t out = {0};
	const char *head = say("%s\n%s%s%s-\n", draft->path, draft->folder ? "d" : "", draft->menu ? "m" : "", draft->numbers ? "n" : "");
	put(&out, head, strlen(head));
	for (int i = 0; i < TAG_FIELDS; i++)
		if (draft->has[i]) {
			const char *line = say("%d=%s\n", i, draft->text[i]);
			put(&out, line, strlen(line));
		}
	if (!out.failed)
		sonix_write(in_data("draft"), out.at, out.size);
	free(out.at);
}

bool draft_any(const draft_t *draft) {
	bool any = draft->numbers;
	for (int i = 0; i < TAG_FIELDS; i++)
		any = any || draft->has[i];
	return any;
}

void draft_put(draft_t *draft, int field, const char *text, const char *was) {
	size_t from = strspn(text, " "), size = strlen(text + from);
	while (size && text[from + size - 1] == ' ')
		size--;
	snprintf(draft->text[field], TAG_SIZE, "%.*s", (int)size, text + from);
	draft->has[field] = !was || strcmp(draft->text[field], was) != 0;
}

// ---------------------------------------------------------------------------
// the work: a file of lines
//
//   >1 2			what comes after it: then_t, and how many steps back
//   "text			what is said when it is done
//   *				the picture goes into the files
//   #12 1 3		how many there were, how many could not be written, why
//   3=text			a field: before the first file for all of them
//   +path			a file to be written into
//   ~path			a file of which only the player has to know
// ---------------------------------------------------------------------------

static void line_put(bytes_t *to, const char *text) {
	put(to, text, strlen(text));
	put(to, "\n", 1);
}

void plan_begin(plan_t *plan, then_t then, int steps, const char *said, bool picture) {
	memset(plan, 0, sizeof(*plan));
	line_put(&plan->lines, say(">%d %d", (int)then, steps));
	line_put(&plan->lines, say("\"%s", said));
	if (picture)
		line_put(&plan->lines, "*");
}

void plan_field(plan_t *plan, int field, const char *text) { line_put(&plan->lines, say("%d=%s", field, text)); }

void plan_file(plan_t *plan, const char *path) {
	line_put(&plan->lines, say("+%s", path));
	plan->count++;
}

void plan_changed(plan_t *plan, const char *path) { line_put(&plan->lines, say("~%s", path)); }

bool plan_go(plan_t *plan) {
	line_put(&plan->lines, say("#%d 0 0", plan->count));
	bool well = !plan->lines.failed && sonix_write(in_data("work"), plan->lines.at, plan->lines.size);
	free(plan->lines.at);
	return well;
}

work_result_t work_go(then_t *then, int *steps) {
	struct stat st;
	const char *at = in_data("work");
	*then = THEN_STAY;
	*steps = 0;
	if (stat(at, &st) || time(NULL) - st.st_mtime > FRESH || time(NULL) + FRESH < st.st_mtime) {
		unlink(at);
		return WORK_NOTHING;
	}
	char *all = sonix_read(at, NULL), *rest = all, *line, said[TAG_SIZE] = "";
	int total = 0, failed = 0, why = 0, left = 0, next = THEN_STAY;
	bool picture = false, files = false, more = false;
	static char fields[2][TAG_FIELDS][TAG_SIZE]; // for all, for one
	bool has[2][TAG_FIELDS] = {{false}};
	tag_change_t change = {0};
	size_t size = 0;
	uint8_t *image = NULL;
	bytes_t after = {0}, told = {0};
	int64_t until = sonix_now_us() + AT_ONCE_US;
	char *file = NULL;
	if (!all)
		return WORK_NOTHING;
	const char *counts = strrchr(all, '#');
	if (counts)
		sscanf(counts, "#%d %d %d", &total, &failed, &why);
	do {
		line = strsep(&rest, "\n");
		char kind = line ? line[0] : '\0';
		bool field = line && kind >= '0' && kind < '0' + TAG_FIELDS && line[1] == '=';
		if (file && !field) { // all of its fields have been read
			if (more || sonix_now_us() > until) {
				more = true;
				left++;
				line_put(&after, say("+%s", file));
				for (int i = 0; i < TAG_FIELDS; i++)
					if (has[1][i])
						line_put(&after, say("%d=%s", i, fields[1][i]));
			} else {
				for (int i = 0; i < TAG_FIELDS; i++)
					change.text[i] = has[1][i] ? fields[1][i] : has[0][i] ? fields[0][i] : NULL;
				if (picture && !image)
					image = (uint8_t *)sonix_read(in_data(PICTURE_FILE), &size);
				change.picture = picture ? image : NULL;
				change.picture_size = size;
				tag_result_t result = picture && !image ? TAG_NOT_WRITTEN : tags_write(on_card(file), &change);
				if (result == TAG_OK)
					line_put(&told, file);
				else {
					failed++;
					why = (int)result;
				}
			}
			file = NULL;
			memset(has[1], 0, sizeof(has[1]));
		}
		if (field) {
			has[files][kind - '0'] = true;
			snprintf(fields[files][kind - '0'], TAG_SIZE, "%s", line + 2);
		} else if (kind == '>')
			sscanf(line, ">%d %d", &next, steps);
		else if (kind == '"')
			snprintf(said, sizeof(said), "%s", line + 1);
		else if (kind == '*')
			picture = true;
		else if (kind == '~')
			line_put(&told, line + 1);
		else if (kind == '+') {
			file = line + 1;
			files = true;
		}
		if (line && !files && kind != '~' && kind != '#' && kind)
			line_put(&after, line);
	} while (line);
	free(all);
	free(image);

	if (more) {
		line_put(&after, say("#%d %d %d", total, failed, why));
		more = !after.failed && sonix_write(at, after.at, after.size);
		if (!more)
			failed += left, why = TAG_NOT_WRITTEN;
	}
	if (!more)
		unlink(at);
	free(after.at);
	page_open("changed", '[');
	put(&told, "", 1);
	for (char *at_once = told.failed ? NULL : (char *)told.at; at_once && (line = strsep(&at_once, "\n"));)
		if (line[0])
			page_text(NULL, "%s", line);
	page_close();
	free(told.at);
	if (more) {
		page_text("text", L("Writing: %d of %d", "Записываю: %d из %d"), total - left, total);
		page_number("refresh", 0);
		page_number("seconds", 300);
		return WORK_MORE;
	}
	*then = (then_t)next;
	if (failed && failed >= total) {
		page_text("toast", "%s: %s", L("Not written", "Не записано"), result_text((tag_result_t)why));
		*then = THEN_STAY;
	} else if (failed)
		page_text("toast", "%s. %s: %s", said, many(failed, "file was left out|files were left out", "файл пропущен|файла пропущено|файлов пропущено"), result_text((tag_result_t)why));
	else
		page_text("toast", "%s", said);
	return WORK_DONE;
}

// ---------------------------------------------------------------------------
// a cover beside the music
// ---------------------------------------------------------------------------

const char *cover_replaced(const folder_t *folder) {
	int rank = folder->picture[0] ? picture_rank(folder->picture, folder->folder) : 100;
	return rank < 2 ? folder->picture : NULL;
}

tag_result_t cover_beside(const char *folder, const char *track, char out[PATH_SIZE]) {
	size_t size;
	int width, height;
	uint8_t *image = (uint8_t *)sonix_read(in_data(PICTURE_FILE), &size);
	const char *type = image ? picture_type(image, size, &width, &height) : NULL;
	if (!type) {
		free(image);
		return TAG_DAMAGED;
	}
	folder_t have;
	char stem[256] = "cover", was[2][264] = {"", ""};
	folder_read(folder, false, &have);
	if (track) {
		snprintf(stem, sizeof(stem), "%s", file_name(track));
		char *dot = strrchr(stem, '.');
		if (dot)
			*dot = '\0';
	} else if (have.picture[0] && !picture_rank(have.picture, folder)) { // that name is before all others
		snprintf(stem, sizeof(stem), "%.*s", (int)(strrchr(have.picture, '.') - have.picture), have.picture);
	}
	const char *end = !strcmp(type, "image/png") ? "png" : "jpg";
	snprintf(out, PATH_SIZE, "%s%s%s.%s", folder, folder[0] ? "/" : "", stem, end);
	// What had the name before, with another ending, would still be found first.
	static const char *const ENDS[] = {"jpg", "jpeg", "png"};
	int old = 0;
	for (int i = 0; i < 3; i++)
		if (strcmp(ENDS[i], end))
			snprintf(was[old++], sizeof(was[0]), "%s.%s", stem, ENDS[i]);
	bool well = sonix_write(on_card(out), image, size);
	free(image);
	for (int i = 0; well && i < 2; i++)
		unlink(on_card(say("%s%s%s", folder, folder[0] ? "/" : "", was[i])));
	return well ? TAG_OK : TAG_NOT_WRITTEN;
}
