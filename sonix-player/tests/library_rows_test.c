/* What a row of a list asks the library: the album's first track is the one ORDER BY
 * disc, number LIMIT 1 names, ties and missing numbers included; the stars follow
 * every way they are changed; and nothing kept from one file answers for the next.
 * cc -std=gnu11 -O1 -Wall -Wextra -I. -ffunction-sections -fdata-sections
 * tests/library_rows_test.c build_host/system/db/sqlite3_impl.o
 * -Wl,--gc-sections -pthread -lm -ldl -o /tmp/library-rows && /tmp/library-rows
 */
#include "src/system/library/library.c"
#include <assert.h>

void thread_be_low_priority(const char *name) { (void)name; }
void covertone_library_changed(void) {}

static void run(const char *sql) {
	if (!exec(sql)) {
		printf("%s\n%s\n", sqlite3_errmsg(db), sql);
		abort();
	}
}

static void fresh(void) {
	assert(sqlite3_open(":memory:", &db) == SQLITE_OK);
	run("CREATE TABLE MEDIA_TABLE(path TEXT, name TEXT, album TEXT COLLATE NOCASE, album_key TEXT, artist TEXT COLLATE NOCASE, album_artist TEXT COLLATE NOCASE,"
		" year INT, ctime INT, disc INT, dis_id INT, format INT, sample_rate INT, bit INT, end_time INT)");
	run("CREATE INDEX media_album_key_idx ON MEDIA_TABLE(album, album_key, year, ctime)");
	run("CREATE INDEX media_path_idx ON MEDIA_TABLE(path)");
	run("CREATE TABLE ALBUM_GROUP_TABLE(album TEXT COLLATE NOCASE, album_key TEXT, sortkey TEXT, PRIMARY KEY(album, album_key))");
	run("CREATE TABLE FAVOURITES(path TEXT PRIMARY KEY, name TEXT, artist TEXT, added_at INT)");
	run("CREATE TABLE PLAYBACK_STATE(path TEXT)");
}

// As the program does it: what is prepared goes before the file does.
static void leave(void) {
	finalize_kept();
	assert(sqlite3_close(db) == SQLITE_OK);
	db = NULL;
	bump_all_generations();
}

static char got[3][700];
static bool take_row(const char *name, const char *path, const char *artist, void *user) {
	(void)user;
	snprintf(got[0], sizeof(got[0]), "%s", name ? name : "");
	snprintf(got[1], sizeof(got[1]), "%s", path ? path : "(none)");
	snprintf(got[2], sizeof(got[2]), "%s", artist ? artist : "(none)");
	return true;
}

static void first_tracks(void) {
	fresh();
	srand(5);
	static const char *const DISC[] = {"NULL", "1", "2", "0", "3", "1", "1"};
	static const char *const OWNER[] = {"NULL", "''", "'The owner'"};
	run("BEGIN");
	for (int i = 0; i < 6000; i++) {
		int album = rand() % 500;
		char number[16] = "NULL", sql[500];
		if (rand() % 9)
			snprintf(number, sizeof(number), "%d", rand() % 14);
		snprintf(sql, sizeof(sql), "INSERT INTO MEDIA_TABLE(path,name,album,album_key,artist,album_artist,year,ctime,disc,dis_id) VALUES('/c/%d.flac','n%d','Al %d','%s','ar %d',%s,%d,%d,%s,%s)", i, i, album, album % 3 ? "k" : "",
				 rand() % 50, OWNER[rand() % 3], 1990 + rand() % 3, rand() % 1000, DISC[rand() % 7], number);
		run(sql);
	}
	run("INSERT INTO ALBUM_GROUP_TABLE(album, album_key) SELECT DISTINCT album, album_key FROM MEDIA_TABLE");
	run("INSERT INTO ALBUM_GROUP_TABLE(album, album_key) VALUES('Nothing in it', 'x')");
	run("COMMIT");

	sqlite3_stmt *want = NULL;
#define WANT(column) "(SELECT " column " FROM MEDIA_TABLE m WHERE m.album = g.album AND m.album_key = g.album_key ORDER BY COALESCE(m.disc,1), m.dis_id LIMIT 1)"
	assert(sqlite3_prepare_v2(db, "SELECT rowid, album || char(31) || album_key, " WANT("m.path") ", " WANT("COALESCE(NULLIF(m.album_artist,''), m.artist)") " FROM ALBUM_GROUP_TABLE g", -1, &want, NULL) == SQLITE_OK);
	int albums = 0, bare = 0;
	while (sqlite3_step(want) == SQLITE_ROW) {
		int32_t row = sqlite3_column_int(want, 0);
		struct library_index ix;
		memset(&ix, 0, sizeof(ix));
		ix.kind = LIBRARY_LIST_ALBUMS;
		ix.domain = domain_of(ix.kind);
		ix.generation = generation[ix.domain];
		ix.count = 1;
		ix.rows = &row;
		assert(library_index_window(&ix, 0, 1, take_row, NULL) == 1);
		const char *path = (const char *)sqlite3_column_text(want, 2), *artist = (const char *)sqlite3_column_text(want, 3);
		assert(!strcmp(got[0], (const char *)sqlite3_column_text(want, 1)));
		assert(!strcmp(got[1], path ? path : "(none)") && !strcmp(got[2], artist ? artist : "(none)"));
		albums++;
		bare += !path;
	}
	sqlite3_finalize(want);
	assert(albums > 400 && bare == 1);
	assert(sqlite3_get_autocommit(db)); // the window's reading is over
	leave();
}

static void stars(void) {
	fresh();
	assert(!library_fav_contains("/c/a.flac"));
	assert(library_fav_toggle("/c/a.flac", "A", "x") && library_fav_contains("/c/a.flac") && !library_fav_contains("/c/b.flac"));
	assert(!library_fav_toggle("/c/a.flac", "A", "x") && !library_fav_contains("/c/a.flac"));

	static char paths[300][32];
	library_fav_row_t rows[300];
	const char *few[100];
	memset(rows, 0, sizeof(rows));
	for (int i = 0; i < 300; i++) {
		snprintf(paths[i], sizeof(paths[i]), "/c/%s%d.flac", i < 150 ? "" : "deep/", i);
		rows[i].path = paths[i];
	}
	assert(library_fav_add_many(rows, 300) == 300);
	for (int i = 0; i < 300; i++)
		assert(library_fav_contains(paths[i]));
	assert(!library_fav_contains("/c/300.flac") && !library_fav_contains("/c/"));
	for (int i = 0; i < 100; i++)
		few[i] = paths[i];
	assert(library_fav_remove_many(few, 100) == 100);
	for (int i = 0; i < 300; i++)
		assert(library_fav_contains(paths[i]) == (i >= 100));
	assert(library_forget_under("/c/deep/") == 150);
	for (int i = 0; i < 300; i++)
		assert(library_fav_contains(paths[i]) == (i >= 100 && i < 150));
	leave();
	assert(!library_fav_contains(paths[120])); // no card, no stars
	fresh();
	assert(!library_fav_contains(paths[120])); // another card
	assert(library_fav_toggle(paths[5], "", "") && library_fav_contains(paths[5]));
	leave();
}

static void another_file(void) {
	char title[64], artist[64], album[128];
	for (int card = 0; card < 3; card++) {
		fresh();
		char sql[300], want[64];
		snprintf(sql, sizeof(sql), "INSERT INTO MEDIA_TABLE(path,name,album,album_key,artist,format,sample_rate,bit,end_time) VALUES('/c/1.flac','Title %d','Album %d','k%d','Artist %d',%d,96000,24,%d)", card, card, card, card, FORMAT_FLAC, 1000 + card);
		run(sql);
		for (int twice = 0; twice < 2; twice++) {
			assert(library_track_names("/c/1.flac", title, sizeof(title), artist, sizeof(artist)));
			snprintf(want, sizeof(want), "Title %d", card);
			assert(!strcmp(title, want));
			snprintf(want, sizeof(want), "Artist %d", card);
			assert(!strcmp(artist, want));
			assert(library_track_album_value("/c/1.flac", album, sizeof(album)));
			snprintf(want, sizeof(want), "Album %d\x1fk%d", card, card);
			assert(!strcmp(album, want));
			assert(library_track_album("/c/1.flac", album, sizeof(album)));
			snprintf(want, sizeof(want), "Album %d", card);
			assert(!strcmp(album, want));
			uint32_t length = 0;
			assert(library_track_quality_length("/c/1.flac", &length) == LIBRARY_QUALITY_HIFI && length == 1000u + (unsigned)card);
			assert(!library_track_names("/c/2.flac", title, sizeof(title), artist, sizeof(artist)));
			run("ALTER TABLE MEDIA_TABLE ADD COLUMN later INT"); // a table changed under a kept statement
			run("ALTER TABLE MEDIA_TABLE DROP COLUMN later");
		}
		leave();
		assert(!library_track_names("/c/1.flac", title, sizeof(title), artist, sizeof(artist)));
	}
}

int main(void) {
	first_tracks();
	stars();
	another_file();
	puts("library rows: the first track of an album, the stars, one file after another");
	return 0;
}
