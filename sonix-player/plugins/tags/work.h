#ifndef TAGS_WORK_H
#define TAGS_WORK_H

#include "file.h"
#include "names.h"

// What the pages keep between one run and the next, in the plugin's folder for its data,
// and the long work, done a few seconds at a time so that the page can say how far it is.
// All paths are from the root of the card.

extern bool russian;
#define L(en, ru) (russian ? (ru) : (en))
const char *say(const char *format, ...) __attribute__((format(printf, 1, 2))); // lives for the next dozen calls
const char *many(long n, const char *en, const char *ru);						 // "3 трека" from "track|tracks", "трек|трека|треков"

const char *on_card(const char *path); // the whole path, for one of the last few calls
const char *in_data(const char *name);

// --- the music of a folder ---
typedef struct {
	char *path;
	tags_t *tags;
} song_t;
typedef struct {
	char folder[PATH_SIZE];
	song_t *song; // by the names of their files
	int count;
	char **folders;
	int folders_count;
	char picture[256]; // the file the player takes for the cover, "" for none
} folder_t;
bool folder_read(const char *path, bool tags, folder_t *out);
void folder_free(folder_t *folder);
bool music_name(const char *name);

// The tracks of one album within a folder. `whole`: nothing else is there.
typedef struct {
	folder_t folder;
	int *of; // into folder.song
	int count, pictured;
	bool whole;
	const tags_t *own; // of the track it was asked for; never NULL
} album_t;
#define FOLDER_MOST 300 // more than this in one folder is no album
void album_of(const char *path, album_t *out);

// --- changes that are not written yet: of a track, or of a whole folder ---
typedef struct {
	char path[PATH_SIZE];
	bool folder, menu; // opened from the menu of a track
	bool numbers;	   // to be numbered in their order
	bool has[TAG_FIELDS];
	char text[TAG_FIELDS][TAG_SIZE];
} draft_t;
bool draft_load(draft_t *out);
void draft_save(const draft_t *draft);
bool draft_any(const draft_t *draft);
void draft_put(draft_t *draft, int field, const char *text, const char *was);

// --- the work ---
typedef enum { THEN_STAY, THEN_LEAVE, THEN_BACK } then_t;
typedef struct {
	bytes_t lines;
	int count;
} plan_t;
void plan_begin(plan_t *plan, then_t then, int steps, const char *said, bool picture);
void plan_field(plan_t *plan, int field, const char *text); // for all that come, or for the last one
void plan_file(plan_t *plan, const char *path);				 // to be written into
void plan_changed(plan_t *plan, const char *path);			 // only to be told of
bool plan_go(plan_t *plan);

// The changes are applied for a few seconds. NOTHING: there is none. MORE: the page is
// written, it comes again at once. DONE: the page has its first words, "toast" and what
// changed, and may have the rest.
typedef enum { WORK_NOTHING, WORK_MORE, WORK_DONE } work_result_t;
work_result_t work_go(then_t *then, int *steps);

#define PICTURE_FILE "picture"
// Puts what is in PICTURE_FILE beside the music: for the whole folder, or for one track.
tag_result_t cover_beside(const char *folder, const char *track, char out[PATH_SIZE]);
const char *cover_replaced(const folder_t *folder); // the picture that goes then, NULL for none
const char *result_text(tag_result_t result);

#endif
