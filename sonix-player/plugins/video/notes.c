#include "notes.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../sdk/sonix.h"
#include "psp.h"

static note_t *notes;
static int count = -1;

static const char *file_name(void) {
	static char path[800];
	snprintf(path, sizeof(path), "%s/films", sonix_data());
	return path;
}

// The next field of the line; they stand between tabs.
static char *field(char **line) {
	char *at = *line, *end = at ? strchr(at, '\t') : NULL;
	if (end)
		*end++ = '\0';
	*line = end;
	return at ? at : (char *)"";
}

int notes_read(void) {
	if (count >= 0)
		return count;
	count = 0;
	notes = calloc(NOTES, sizeof(*notes));
	char *all = notes ? sonix_read(file_name(), NULL) : NULL;
	for (char *line = all, *next; line && *line && count < NOTES; line = next) {
		next = strchr(line, '\n');
		if (next)
			*next++ = '\0';
		note_t *note = &notes[count];
		note->size = atoll(field(&line));
		note->length = atol(field(&line));
		note->width = atoi(field(&line));
		note->height = atoi(field(&line));
		note->at = atol(field(&line));
		note->when = atol(field(&line));
		note->seen = atoi(field(&line)) != 0;
		note->look = atoi(field(&line));
		snprintf(note->codec, sizeof(note->codec), "%s", field(&line));
		snprintf(note->title, sizeof(note->title), "%s", field(&line));
		snprintf(note->path, sizeof(note->path), "%s", field(&line));
		count += note->path[0] != '\0';
	}
	free(all);
	return count;
}

note_t *note_at(int i) { return &notes[i]; }

note_t *note_of(const char *path) {
	static int last; // a folder gives its files in the same order each time: it is the next one
	notes_read();
	for (int i = 1; i <= count; i++) {
		note_t *note = &notes[(last + i) % count];
		if (!strcmp(note->path, path)) {
			last = (int)(note - notes);
			return note;
		}
	}
	return NULL;
}

note_t *note_new(const char *path) {
	notes_read();
	if (!notes || strlen(path) >= sizeof(notes->path) || strpbrk(path, "\t\n"))
		return NULL;
	int at = count;
	if (count == NOTES) { // instead of the one that was watched longest ago
		at = 0;
		for (int i = 1; i < count; i++)
			if (!notes[i].here && (notes[at].here || notes[i].when < notes[at].when))
				at = i;
		if (notes[at].here)
			return NULL;
		unlink(note_poster(&notes[at]));
	} else
		count++;
	memset(&notes[at], 0, sizeof(notes[at]));
	snprintf(notes[at].path, sizeof(notes[at].path), "%s", path);
	char full[900];
	struct stat st;
	snprintf(full, sizeof(full), "%s/%s", sonix_card(), path);
	notes[at].size = stat(full, &st) ? 0 : st.st_size;
	return &notes[at];
}

void notes_write(void) {
	size_t size = 64, length = 0;
	for (int i = 0; i < count; i++)
		size += strlen(notes[i].path) + strlen(notes[i].title) + 160;
	char *all = malloc(size);
	if (!all)
		return;
	for (int i = 0; i < count; i++) {
		const note_t *is = &notes[i];
		length += (size_t)snprintf(all + length, size - length, "%lld\t%ld\t%d\t%d\t%ld\t%ld\t%d\t%d\t%s\t%s\t%s\n", is->size, is->length, is->width, is->height, is->at, is->when, is->seen, (int)is->look, is->codec, is->title, is->path);
	}
	sonix_write(file_name(), all, length);
	free(all);
}

const char *note_poster(const note_t *note) {
	static char path[900];
	uint32_t sum = 2166136261u;
	for (const char *c = note->path; *c; c++)
		sum = (sum ^ (uint8_t)*c) * 16777619u;
	snprintf(path, sizeof(path), "%s/posters/%08x-%llx.jpg", sonix_data(), (unsigned)sum, (unsigned long long)note->size);
	return path;
}

// The file's name says it better than what somebody wrote into the file, unless a PSP
// named it.
void note_name(const note_t *note, char out[160]) {
	const char *name = strrchr(note->path, '/');
	name = name ? name + 1 : note->path;
	if (note->title[0] && psp_named(name)) {
		snprintf(out, 160, "%s", note->title);
		return;
	}
	snprintf(out, 160, "%.*s", (int)(strrchr(name, '.') && strrchr(name, '.') != name ? strrchr(name, '.') - name : (long)strlen(name)), name);
	for (char *c = out; *c; c++)
		*c = *c == '_' ? ' ' : *c;
	// Cut in the middle of a letter, it would not be shown at all.
	size_t end = strlen(out);
	while (end == 159 && end && ((uint8_t)out[end - 1] & 0xc0) == 0x80)
		end--;
	if (strlen(out) == 159 && end)
		out[end - 1] = '\0';
}
