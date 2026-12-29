/* Where a book was left outlives the index of books: a scan stopped halfway, a
 * card written by a player that kept the places in the index, a book indexed
 * under another path, and two books' places waiting for the writer at once.
 * cc -std=gnu11 -O1 -Wall -Wextra -I. -ffunction-sections -fdata-sections
 * tests/audiobook_places_test.c build_host/system/db/sqlite3_impl.o
 * -Wl,--gc-sections -pthread -lm -ldl -o /tmp/book-places && /tmp/book-places
 */
#include "src/system/core/config.h"
#include "src/system/library/audiobookdb.c"
#include <assert.h>

const char *stub_config_get(const char *section, const char *key, const char *fallback) {
	(void)section;
	(void)key;
	(void)fallback;
	return "Books/Audio";
}
const char *config_get_copy(const char *section, const char *key, const char *fallback, char *out, size_t size) {
 const char *v=stub_config_get(section,key,fallback); if(v && size) snprintf(out,size,"%s",v); return v ? out : NULL;
}

void file_identity_read(const char *path, file_identity_t *out) {
	(void)path;
	memset(out, 0, sizeof(*out));
}
void thread_be_background(const char *name) { (void)name; }
void thread_be_low_priority(const char *name) { (void)name; }
bool playlist_is_junk_name(const char *name) {
	(void)name;
	return false;
}
bool has_extension(const char *name, const char *ext) {
	size_t n = strlen(name), e = strlen(ext);
	return n >= e && strcasecmp(name + n - e, ext) == 0;
}
mp4_file_t *mp4_open(const char *path) {
	(void)path;
	return NULL;
}
void mp4_close(mp4_file_t *file) { (void)file; }
int mp4_chapter_count(const mp4_file_t *file) {
	(void)file;
	return 0;
}
bool id3chap_present(const char *path) { (void)path; return false; }
bool vorbischap_present(const char *path) {
	(void)path;
	return false;
}
int library_collate_listorder(void *u, int na, const void *a, int nb, const void *b) {
	(void)u;
	int cmp = strncmp(a, b, (size_t)(na < nb ? na : nb));
	return cmp ? cmp : na - nb;
}
void metadata_read(const char *path, song_metadata_t *m) {
	memset(m, 0, sizeof(*m));
	snprintf(m->title, sizeof(m->title), "%s", strrchr(path, '/') + 1);
	strcpy(m->album, strstr(path, "/Second book ") ? "Second book" : "First book");
}
char *metadata_read_with_description(const char *path, song_metadata_t *m) {
	metadata_read(path, m);
	return NULL;
}
static void put(const char *path, const char *text) {
	FILE *f = fopen(path, "w");
	assert(f);
	assert(fputs(text, f) >= 0 && fclose(f) == 0);
}
static void scan(const char *root, bool stopped) {
	snprintf(scan_root, sizeof(scan_root), "%s", root);
	scan_running = true;
	scan_cancel = stopped; // before its first file: the index is empty by then
	scan_found = 0;
	scan_thread_func(NULL);
	scan_cancel = false;
}
static void stands(const char *book, const char *file, double wanted) {
	char at[512];
	double seconds;
	assert(audiobookdb_get_position(book, at, sizeof(at), &seconds));
	assert(!strcmp(at, file) && seconds == wanted);
}
static char race_book[700], race_one[800], race_single[700];
static void *save_two(void *unused) {
	(void)unused;
	audiobookdb_save_position(race_book, race_one, 12);
	audiobookdb_save_position(race_single, race_single, 22);
	return NULL;
}
static char found_file[4][512];
static double found_at[4];
static int found;
static bool collect_place(const char *file, double seconds, void *unused) {
	(void)unused;
	assert(found < 4);
	snprintf(found_file[found], sizeof(found_file[0]), "%s", file);
	found_at[found++] = seconds;
	return true;
}
int main(void) {
	char temp[] = "/tmp/book-places-XXXXXX", shelf[600], book[700], one[800], two[800], extra[800], single[700], dbpath[600], sql[4096];
	assert(mkdtemp(temp));
	snprintf(shelf, sizeof(shelf), "%s/\u041a\u043d\u0438\u0433\u0438", temp);
	snprintf(book, sizeof(book), "%s/Parts", shelf);
	assert(mkdir(shelf, 0700) == 0 && mkdir(book, 0700) == 0);
	snprintf(one, sizeof(one), "%s/1.mp3", book);
	snprintf(two, sizeof(two), "%s/2.mp3", book);
	snprintf(single, sizeof(single), "%s/Alone.mp3", shelf);
	memcpy(race_book, book, sizeof(book));
	memcpy(race_one, one, sizeof(one));
	memcpy(race_single, single, sizeof(single));
	put(one, "audio");
	put(two, "audio");
	put(single, "audio");
	snprintf(dbpath, sizeof(dbpath), "%s/books.db", temp);

	// The database of the player before this one: the places are in the index.
	assert(sqlite3_open(dbpath, &db) == SQLITE_OK);
	assert(exec("CREATE TABLE AUDIOBOOK_TABLE(path TEXT PRIMARY KEY, name TEXT COLLATE NOCASE, size INT, mtime INT,"
				"last_played INT DEFAULT 0, resume_file TEXT, resume_pos REAL,author TEXT DEFAULT '', series TEXT DEFAULT '',"
				"series_part REAL, added INT DEFAULT 0,folder INT DEFAULT 0, summary TEXT)"));
	snprintf(sql, sizeof(sql), "INSERT INTO AUDIOBOOK_TABLE(path,name,last_played,resume_file,resume_pos,folder) VALUES('%s','P',100,'%s',321.5,1),('%s','A',90,'%s',77,0)", book, two, single, single);
	assert(exec(sql) && sqlite3_close(db) == SQLITE_OK);
	db = NULL;
	assert(audiobookdb_open(dbpath));
	stands(book, two, 321.5);
	stands(single, single, 77);

	// Stopped, or the power gone: the index is empty, and the places are not.
	scan(shelf, true);
	assert(audiobookdb_count() == 0);
	stands(book, two, 321.5);
	audiobookdb_close();
	assert(audiobookdb_open(dbpath));
	scan(shelf, false);
	assert(audiobookdb_count() == 2);
	stands(book, two, 321.5);
	stands(single, single, 77);
	audiobookdb_index_t *left = audiobookdb_index_open(AUDIOBOOK_LIST_CONTINUE, NULL, AUDIOBOOK_ORDER_PLAYED, true);
	assert(audiobookdb_index_count(left) == 2); // and the list of what to go on with has both
	audiobookdb_index_close(left);

	// A book left for another: both places are waiting, and each is answered.
	pthread_mutex_lock(&db_lock);
	audiobookdb_queue_position(book, one, 11);
	audiobookdb_queue_position(single, single, 22);
	audiobookdb_queue_position(book, one, 12);
	pthread_mutex_unlock(&db_lock);
	stands(book, one, 12);
	stands(single, single, 22);
	// A place written at once while the writer waits with an older one of the
	// same book, and then another book's: the older one must not land last.
	pthread_mutex_lock(&db_lock);
	audiobookdb_queue_position(book, one, 5);
	for (bool taken = false; !taken; usleep(1000)) {
		pthread_mutex_lock(&queue_lock);
		taken = queue_busy;
		pthread_mutex_unlock(&queue_lock);
	}
	pthread_t late;
	assert(pthread_create(&late, NULL, save_two, NULL) == 0);
	usleep(20000);
	pthread_mutex_unlock(&db_lock);
	pthread_join(late, NULL);
	position_queue_drain();
	stands(book, one, 12);
	stands(single, single, 22);
	for (int i = 0; i < 40; i++) { // more books than the queue holds
		char many[32];
		snprintf(many, sizeof(many), "/many/%02d.mp3", i % 10);
		audiobookdb_queue_position(many, many, 100 + i);
	}
	for (int i = 0; i < 10; i++) {
		char many[32];
		snprintf(many, sizeof(many), "/many/%02d.mp3", i);
		stands(many, many, 130 + i);
	}

	// A second book in the folder: each is indexed under a path of its own now.
	snprintf(extra, sizeof(extra), "%s/Second book 1.mp3", book);
	put(extra, "audio");
	snprintf(extra, sizeof(extra), "%s/Second book 2.mp3", book);
	put(extra, "audio");
	scan(shelf, false);
	char owner[800];
	assert(audiobookdb_book_for_file(one, owner, sizeof(owner)) && strcmp(owner, book));
	stands(owner, one, 12);
	assert(audiobookdb_book_for_file(extra, owner, sizeof(owner)));
	assert(!audiobookdb_get_position(owner, NULL, 0, NULL)); // the new one was never opened

	// What Files says under the names of a folder, and only of that folder.
	assert(audiobookdb_places_under(book, collect_place, NULL) == found && found >= 1);
	for (int i = 0; i < found; i++)
		assert(!strcmp(found_file[i], one) && found_at[i] == 12);
	found = 0;
	assert(audiobookdb_places_under(shelf, collect_place, NULL) == 1 && !strcmp(found_file[0], single) && found_at[0] == 22);
	assert(audiobookdb_places_under("/man", collect_place, NULL) == 0);
	audiobookdb_close();

	char command[700];
	snprintf(command, sizeof(command), "rm -r '%s'", temp);
	assert(system(command) == 0);
	puts("PASS places outlive a stopped scan, an older index and a new key; queued places of several books are all kept");
	return 0;
}
