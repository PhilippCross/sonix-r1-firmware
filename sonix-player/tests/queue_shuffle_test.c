// Shuffle and what outlives it: which tracks a deal plays, the round after it,
// "play next" and the way back, and the order put back after a restart and after
// the library has changed. The real queue, the real save and load of
// device_state.c and library.c, over a synthetic library in memory.
//
// cc -std=gnu11 -O1 -Wall -Wextra -Werror -Wno-unused-parameter -Wno-unused-function -I. -Ilvgl -DHOST_BUILD \
//    -DLV_CONF_INCLUDE_SIMPLE=1 -ffunction-sections -fdata-sections tests/queue_shuffle_test.c \
//    tests/device_presync_fixture.c src/system/playback/playlist.c src/system/core/utils.c src/system/db/*.c \
//    -Wl,--gc-sections -pthread -ldl -lm -o /tmp/queue_shuffle_test && /tmp/queue_shuffle_test
#define main queue_refresh_checks
#include "queue_refresh_test.c"
#undef main

void queue_test_persist(void);
bool stream_provider_owns(const char *path) {
	(void)path;
	return false;
}

#define MANY 5000

static char at_path[512];

static int id_at(int index) {
	assert(playlist_path_at(index, at_path, sizeof(at_path)));
	return path_id(at_path);
}

static int here(void) { return playlist_current_index(); }

static library_index_t *all_tracks(void) {
	library_index_t *ix = library_index_open(LIBRARY_LIST_TRACKS, LIBRARY_FILTER_NONE, "", LIBRARY_ORDER_ADDED, false);
	assert(ix);
	return ix;
}

// `n` tracks as a library list or as a queue of paths, played from `at`.
static void start_queue(bool library, int n, int at, playback_mode_t mode) {
	reset_library(n);
	playlist_set_mode(mode);
	if (library) {
		assert(playlist_load_index(all_tracks(), at));
		return;
	}
	char **list = calloc((size_t)n, sizeof(*list));
	for (int i = 0; i < n; i++) {
		assert(asprintf(&list[i], "/fixture/%06d.flac", i) > 0);
	}
	playlist_load_paths((const char *const *)list, n, at);
	library_queue_free(list, n);
}

static void step(int n) {
	char path[512];
	for (int i = 0; i < n; i++) {
		assert(playlist_advance_auto(path, sizeof(path)));
	}
}

// Plays to the end of the round by itself, and says how many times each of the
// `n` ids came up, the one playing at the start not counted.
static int play_out(int *times, int n) {
	char path[512];
	int played = 0;
	memset(times, 0, (size_t)n * sizeof(*times));
	while (here() + 1 < playlist_count() && playlist_advance_auto(path, sizeof(path))) {
		times[path_id(path)]++;
		played++;
	}
	return played;
}

// What the player does at power off and at the next start.
static void restart(bool library_changes) {
	char playing[512];
	assert(playlist_current_path(playing, sizeof(playing)));
	queue_test_persist();
	assert(library_checkpoint_flush());
	playlist_clear();
	if (library_changes) {
		for (int i = 0; i < 40; i++) {
			add_track(100000 + i, -5000 + i); // new ones ahead of the list
		}
		bump_generation(GEN_MEDIA);
	}

	library_index_spec_t spec;
	int at = 0;
	library_queue_order_t order;
	bool had_order = library_queue_load_order(&order);
	if (library_queue_load_query(&spec, &at)) {
		library_index_t *ix = library_index_open(spec.kind, spec.filter, spec.value, spec.order, spec.desc);
		char **extra = NULL;
		int *slots = NULL;
		int extra_count = library_queue_load_extra(&extra, &slots);
		bool found = false;
		assert(playlist_restore_index(ix, at, (const char *const *)extra, slots, extra_count, had_order ? &order : NULL, playing, &found) && found);
		library_queue_free(extra, extra_count);
		free(slots);
	} else {
		char **list = NULL;
		bool custom = false;
		int count = library_queue_load(&list, &at, &custom);
		assert(count > 0 && playlist_restore_paths((const char *const *)list, count, at, custom, had_order ? &order : NULL, playing));
		library_queue_free(list, count);
	}
	free(order.slots);
	char now[512];
	assert(playlist_current_path(now, sizeof(now)) && !strcmp(now, playing));
}

static int *order_now(void) {
	int *ids = malloc((size_t)playlist_count() * sizeof(*ids));
	for (int i = 0; i < playlist_count(); i++) {
		ids[i] = id_at(i);
	}
	return ids;
}

// 1. Shuffle switched on in the middle of a list plays all of it.
static void everything_unheard_is_dealt(void) {
	static int times[100];
	for (int library = 0; library < 2; library++) {
		for (int at = 0; at < 100; at += at == 90 ? 9 : 10) {
			start_queue(library, 100, at, PLAYBACK_MODE_NORMAL);
			int heard = at + 2 < 100 ? 2 : 0;
			step(heard);
			playlist_set_shuffle(true);
			assert(here() == heard && id_at(here()) == at + heard); // what was heard, then the playing one
			for (int i = 0; i < heard; i++) {
				assert(id_at(i) == at + i);
			}
			assert(play_out(times, 100) == 99 - heard);
			for (int i = 0; i < 100; i++) {
				assert(times[i] == !(i >= at && i <= at + heard));
			}
		}
		// Off and on again: what was heard while it was on does not come back.
		start_queue(library, 100, 0, PLAYBACK_MODE_SHUFFLE);
		step(30);
		bool was[100] = {false};
		for (int i = 0; i <= here(); i++) {
			was[id_at(i)] = true;
		}
		playlist_set_shuffle(false);
		assert(here() == id_at(here()));
		playlist_set_shuffle(true);
		assert(here() == 30 && play_out(times, 100) == 69);
		for (int i = 0; i < 100; i++) {
			assert(times[i] == !was[i]);
		}
		// All of it heard: a new round, not a queue of one.
		start_queue(library, 10, 0, PLAYBACK_MODE_NORMAL);
		step(9);
		playlist_set_shuffle(true);
		assert(here() == 0 && id_at(0) == 9 && play_out(times, 10) == 9);
	}
	puts("PASS everything not heard is dealt, wherever shuffle is switched on");
}

// 2. and 3. The order, what has been heard and the track itself come back.
static void a_restart_keeps_the_order(void) {
	static int times[MANY];
	for (int library = 0; library < 2; library++) {
		start_queue(library, 300, 40, PLAYBACK_MODE_SHUFFLE);
		step(20);
		queue_test_persist(); // the order goes down here, the position after it
		step(35);
		int *before = order_now();
		restart(false);
		assert(playlist_count() == 300 && here() == 55 && playlist_is_library_backed() == library);
		for (int i = 0; i < 300; i++) {
			assert(id_at(i) == before[i]);
		}
		assert(play_out(times, 300) == 244);
		for (int i = 0; i <= 55; i++) {
			assert(times[before[i]] == 0);
		}
		// Switched off after it, the queue is the list again.
		playlist_set_shuffle(false);
		for (int i = 0; i < 300; i++) {
			assert(id_at(i) == i);
		}
		free(before);

		// What was heard is known in the listed order too.
		start_queue(library, 100, 80, PLAYBACK_MODE_NORMAL);
		queue_test_persist();
		step(5);
		restart(false);
		assert(here() == 85);
		playlist_set_shuffle(true);
		assert(here() == 5 && play_out(times, 100) == 94);
		for (int i = 0; i < 100; i++) {
			assert(times[i] == !(i >= 80 && i <= 85));
		}

		// The mode changed between the two: the listed order is dealt, a deal is
		// put back in the listed order.
		start_queue(library, 50, 10, PLAYBACK_MODE_SHUFFLE);
		step(3);
		int playing = id_at(here());
		queue_test_persist();
		playlist_clear();
		playlist_set_mode(PLAYBACK_MODE_NORMAL);
		char **list = NULL;
		int at = 0;
		bool custom, found;
		library_queue_order_t order;
		assert(library_queue_load_order(&order) && order.shuffled && order.count == 50);
		snprintf(at_path, sizeof(at_path), "/fixture/%06d.flac", playing);
		if (library) {
			assert(playlist_restore_index(all_tracks(), 0, NULL, NULL, 0, &order, at_path, &found) && found);
		} else {
			int count = library_queue_load(&list, &at, &custom);
			assert(playlist_restore_paths((const char *const *)list, count, at, custom, &order, at_path));
			library_queue_free(list, count);
		}
		free(order.slots);
		for (int i = 0; i < 50; i++) {
			assert(id_at(i) == i);
		}
		assert(here() == playing);
	}

	// The library has changed meanwhile, and is a large one.
	for (int round = 0; round < 5; round++) {
		start_queue(true, MANY, round * 997, PLAYBACK_MODE_SHUFFLE);
		step(1200);
		int *before = order_now();
		restart(true); // on the same track: asserted there
		assert(playlist_count() == MANY + 40);
		for (int i = 0; i <= here(); i++) {
			assert(id_at(i) == before[i]);
		}
		assert(here() == 1200);
		// The rest in the order it had, the new ones somewhere among them.
		int old = here() + 1, newcomers = 0, last = 0;
		for (int i = here() + 1; i < playlist_count(); i++) {
			int id = id_at(i);
			if (id >= 100000) {
				newcomers++;
				last = i;
			} else {
				assert(id == before[old++]);
			}
		}
		assert(newcomers == 40 && last > 2000);
		free(before);
	}

	// A sequence is one after a restart too, whatever the mode.
	const char *episodes[] = {"/fixture/000003.flac", "/fixture/000001.flac", "/fixture/000002.flac", "/fixture/000000.flac"};
	reset_library(4);
	playlist_set_mode(PLAYBACK_MODE_SHUFFLE_REPEAT);
	playlist_load_paths_ordered(episodes, 4, 1);
	restart(false);
	for (int i = 0; i < 4; i++) {
		assert(playlist_path_at(i, at_path, sizeof(at_path)) && !strcmp(at_path, episodes[i]));
	}
	step(2);
	assert(!playlist_advance_auto(at_path, sizeof(at_path)));
	playlist_set_mode(PLAYBACK_MODE_NORMAL);
	puts("PASS a restart keeps the order, what was heard and the track");
}

static void a_change_of_the_library_keeps_the_order(void) {
	static int times[400];
	start_queue(true, 300, 7, PLAYBACK_MODE_SHUFFLE);
	step(50);
	int *before = order_now();
	int gone_ahead = before[200], gone_behind = before[10];
	char sql[120];
	snprintf(sql, sizeof(sql), "DELETE FROM MEDIA_TABLE WHERE id IN (%d, %d)", gone_ahead, gone_behind);
	runsql(sql);
	for (int i = 0; i < 20; i++) {
		add_track(300 + i, -100 + i);
	}
	bump_generation(GEN_MEDIA);
	assert(current() == before[50] && playlist_count() == 318 && here() == 49);
	int out = 0;
	for (int i = 0; i < 300; i++) {
		if (before[i] == gone_ahead || before[i] == gone_behind) {
			continue;
		}
		while (id_at(out) >= 300) {
			assert(out > here());
			out++;
		}
		assert(id_at(out++) == before[i]);
	}
	assert(play_out(times, 400) == 268);
	free(before);

	// The playing track itself gone: the next one there, and nothing heard twice.
	start_queue(true, 300, 7, PLAYBACK_MODE_SHUFFLE);
	step(50);
	before = order_now();
	snprintf(sql, sizeof(sql), "DELETE FROM MEDIA_TABLE WHERE id = %d", before[50]);
	runsql(sql);
	bump_generation(GEN_MEDIA);
	assert(playlist_current_path(at_path, sizeof(at_path)) && here() == 50 && path_id(at_path) == before[51]);
	free(before);

	// A scan from the start numbers the tracks afresh. The numbers of before say
	// nothing then, and are not taken at their word.
	start_queue(true, 300, 7, PLAYBACK_MODE_SHUFFLE);
	step(50);
	int playing = current();
	runsql("DELETE FROM MEDIA_TABLE");
	for (int i = 299; i >= 0; i--) {
		add_track(i, 1000 + i);
	}
	media_rows_serial++;
	bump_generation(GEN_MEDIA);
	assert(current() == playing && playlist_count() == 300);
	assert(here() == 0 && play_out(times, 400) == 299);
	puts("PASS a change of the library keeps the order and what was heard");
}

// 4. "Play next" is next after a restart, and an old one is not next again.
static void play_next_is_kept(void) {
	for (int library = 0; library < 2; library++) {
		start_queue(library, 100, 30, PLAYBACK_MODE_SHUFFLE);
		step(12);
		const char *asked[] = {"/fixture/900001.flac", "/fixture/900002.flac"};
		assert(playlist_queue_paths(asked, 2, PLAYLIST_QUEUE_NEXT) == 2);
		char promised[512];
		assert(playlist_path_at(60, promised, sizeof(promised)) && playlist_move_next(60)); // one of the list's own
		int *before = order_now();
		restart(false);
		assert(playlist_count() == 102 && here() == 12);
		for (int i = 0; i < 102; i++) {
			assert(id_at(i) == before[i]);
		}
		assert(!strcmp((id_at(13), at_path), promised) && playlist_is_queued_next(13) && id_at(14) == 900001 && id_at(15) == 900002);
		// Still promises: a change of order leaves them where they are.
		playlist_set_shuffle(false);
		assert(id_at(here() + 1) == path_id(promised) && id_at(here() + 2) == 900001 && id_at(here() + 3) == 900002);
		free(before);

		// Heard, they are nothing special any more: round again they are dealt
		// with the rest, and a change of order does not bring them to the front.
		start_queue(library, 40, 0, PLAYBACK_MODE_REPEAT_ALL);
		assert(playlist_queue_paths(asked, 2, PLAYLIST_QUEUE_NEXT) == 2);
		step(42); // round to the first track
		assert(id_at(here()) == 0);
		int front = 0;
		for (int i = 0; i < 40; i++) {
			playlist_set_shuffle(true);
			front += id_at(here() + 1) >= 900000;
			assert(!playlist_is_queued_next(here() + 1));
			playlist_set_shuffle(false);
		}
		assert(front < 15);
	}
	puts("PASS play next outlives a restart and is over once heard");
}

// 5. Nothing before the first track of a deal.
static void previous_stops_at_the_start(void) {
	start_queue(true, 50, 20, PLAYBACK_MODE_SHUFFLE);
	char path[512];
	assert(!playlist_peek(-1, path, sizeof(path)) && !playlist_prev(path, sizeof(path)) && here() == 0 && id_at(0) == 20);
	step(1);
	assert(playlist_peek(-1, path, sizeof(path)) && path_id(path) == 20 && playlist_prev(path, sizeof(path)) && here() == 0);
	playlist_set_shuffle(false);
	assert(playlist_set_current(0) && playlist_prev(path, sizeof(path)) && here() == 49); // the listed order comes round
	puts("PASS previous stops at the first track of a deal");
}

// 6. The round after this one is known at its end, is the one that plays, and
// does not begin with the track just heard.
static void the_next_round_is_known(void) {
	char path[512], ahead[3][512];
	int same = 0, repeats = 0;
	for (int round = 0; round < 400; round++) {
		if (round % 100 == 0) {
			start_queue(round < 200, 6, 0, PLAYBACK_MODE_SHUFFLE_REPEAT);
		}
		while (here() + 1 < playlist_count()) {
			step(1);
		}
		int last = id_at(here());
		unsigned revision = playlist_revision();
		int *before = order_now();
		for (int i = 0; i < 3; i++) {
			assert(playlist_peek(i + 1, ahead[i], sizeof(ahead[i])));
		}
		assert(playlist_peek_auto(path, sizeof(path)) && !strcmp(path, ahead[0]) && playlist_revision() == revision && id_at(here()) == last);
		assert(round % 2 ? playlist_next(path, sizeof(path)) : playlist_advance_auto(path, sizeof(path)));
		assert(here() == 0 && !strcmp(path, ahead[0]) && path_id(path) != last);
		for (int i = 1; i < 3; i++) {
			assert(playlist_path_at(i, path, sizeof(path)) && !strcmp(path, ahead[i]));
		}
		int *after = order_now();
		same += !memcmp(before, after, 6 * sizeof(*before));
		repeats += after[0] == before[0];
		free(before);
		free(after);
	}
	assert(same < 10 && repeats < 200);
	// Once through: nothing comes by itself, the key goes on.
	start_queue(true, 6, 0, PLAYBACK_MODE_SHUFFLE);
	step(5);
	assert(!playlist_peek_auto(path, sizeof(path)) && !playlist_advance_auto(ahead[1], sizeof(ahead[1])));
	assert(playlist_peek(1, ahead[0], sizeof(ahead[0])) && playlist_next(path, sizeof(path)) && !strcmp(path, ahead[0]));
	// A queue of one repeats its one.
	start_queue(true, 1, 0, PLAYBACK_MODE_SHUFFLE_REPEAT);
	assert(playlist_advance_auto(path, sizeof(path)) && path_id(path) == 0);
	puts("PASS the round after this one is known, and begins with another track");
}

// The two choices are two: neither changes the other, and the numbers saved in
// the settings mean what they did.
static void shuffle_and_repeat_are_two_choices(void) {
	assert(PLAYBACK_MODE_NORMAL == 0 && PLAYBACK_MODE_REPEAT_ALL == 1 && PLAYBACK_MODE_REPEAT_ONE == 2 && PLAYBACK_MODE_SHUFFLE == 3 && PLAYBACK_MODE_SHUFFLE_REPEAT == 4 && PLAYBACK_MODE_SHUFFLE_REPEAT_ONE == 5);
	start_queue(true, 20, 3, PLAYBACK_MODE_NORMAL);
	for (int mode = 0; mode < PLAYBACK_MODE_COUNT; mode++) {
		playback_repeat_t repeat = playback_mode_repeat((playback_mode_t)mode);
		assert(playback_mode_of(playback_mode_shuffles((playback_mode_t)mode), repeat) == (playback_mode_t)mode);
		playlist_set_mode((playback_mode_t)mode);
		playlist_set_shuffle(!playlist_shuffle());
		assert(playlist_repeat() == repeat);
		playlist_set_repeat(PLAYBACK_REPEAT_LIST);
		assert(playlist_shuffle() == !playback_mode_shuffles((playback_mode_t)mode) && playlist_repeat() == PLAYBACK_REPEAT_LIST);
	}
	playlist_set_mode((playback_mode_t)77);
	assert(playlist_get_mode() == PLAYBACK_MODE_NORMAL);
	// A whole list started: shuffled or not as asked, the repeat left alone but
	// for a repeating track, and the old queue still a queue should the list not
	// load.
	for (int mode = 0; mode < PLAYBACK_MODE_COUNT; mode++) {
		for (int shuffled = 0; shuffled < 2; shuffled++) {
			playlist_set_mode((playback_mode_t)mode);
			playlist_begin_list(shuffled);
			assert(playlist_shuffle() == (bool)shuffled && playlist_repeat() == (playback_mode_repeat((playback_mode_t)mode) == PLAYBACK_REPEAT_LIST ? PLAYBACK_REPEAT_LIST : PLAYBACK_REPEAT_OFF));
			bool seen[20] = {false};
			for (int i = 0; i < 20; i++) {
				assert(!seen[id_at(i)]);
				seen[path_id(at_path)] = true;
				assert(shuffled || path_id(at_path) == i);
			}
			assert(current() == 3);
		}
	}
	// What repeats changes nothing of a deal.
	playlist_set_mode(PLAYBACK_MODE_SHUFFLE);
	step(4);
	int *before = order_now();
	playlist_set_repeat(PLAYBACK_REPEAT_TRACK);
	char path[512];
	assert(playlist_advance_auto(path, sizeof(path)) && path_id(path) == before[here()]);
	playlist_set_repeat(PLAYBACK_REPEAT_OFF);
	for (int i = 0; i < 20; i++) {
		assert(id_at(i) == before[i]);
	}
	free(before);
	playlist_set_mode(PLAYBACK_MODE_NORMAL);
	puts("PASS shuffle and repeat are two choices");
}

static int neighbours(const int *artist_of, int from) {
	int n = 0;
	for (int i = from; i + 1 < playlist_count(); i++) {
		n += artist_of[id_at(i)] == artist_of[id_at(i + 1)];
	}
	return n;
}

// 4 of the proposal: an artist's tracks apart, and still a shuffle.
static void artists_are_spread(void) {
	static int artist_of[400];
	for (int kind = 0; kind < 4; kind++) {
		reset_library(400);
		int plain = 0;
		for (int i = 0; i < 400; i++) {
			// 0, 1: twenty artists, twenty tracks each; 2: one has half of it;
			// 3: nobody is tagged, and all lie in one folder.
			artist_of[i] = kind < 2 ? i / 20 : kind == 2 ? (i < 200 ? 0 : i / 20) : i;
			char sql[160];
			snprintf(sql, sizeof(sql), "UPDATE MEDIA_TABLE SET artist='%s %d' WHERE id=%d", kind == 3 ? "" : "Artist", artist_of[i], i);
			if (kind == 3) {
				snprintf(sql, sizeof(sql), "UPDATE MEDIA_TABLE SET artist='' WHERE id=%d", i);
			}
			runsql(sql);
		}
		bump_generation(GEN_MEDIA);
		runsql("CREATE INDEX IF NOT EXISTS media_artist_ctime_idx ON MEDIA_TABLE(artist, ctime)");
		int total = 0, tail = 0;
		static int first_half[400];
		memset(first_half, 0, sizeof(first_half));
		playlist_set_mode(PLAYBACK_MODE_SHUFFLE);
		for (int deal = 0; deal < 20; deal++) {
			if (kind == 1) {
				char **list = calloc(400, sizeof(*list));
				for (int i = 0; i < 400; i++) {
					assert(asprintf(&list[i], "/fixture/%06d.flac", i) > 0);
				}
				playlist_load_paths((const char *const *)list, 400, deal);
				library_queue_free(list, 400);
			} else {
				assert(playlist_load_index(all_tracks(), deal));
			}
			bool seen[400] = {false};
			for (int i = 0; i < 400; i++) {
				int id = id_at(i);
				assert(!seen[id]);
				seen[id] = true;
				first_half[id] += i < 200;
				tail += kind == 2 && i >= 380 && artist_of[id] == 0;
			}
			total += neighbours(artist_of, 0);
		}
		plain = kind == 2 ? 20 * 104 : 20 * 19; // what a uniform deal would have
		printf("  artists, case %d: %d tracks beside one of the same artist in 20 deals, about %d without\n", kind, total, kind == 3 ? 0 : plain);
		assert(kind == 3 ? total == 0 : kind == 2 ? total < plain / 2 : total < plain / 20);
		// Half the queue by one artist: they are not left over for its end.
		assert(kind != 2 || tail < 320);
		int uneven = 0;
		for (int i = 20; i < 400; i++) {
			uneven += first_half[i] < 3 || first_half[i] > 17;
		}
		assert(uneven < 12); // every track lands in either half, as in any deal
	}
	reset_library(1);
	playlist_set_mode(PLAYBACK_MODE_NORMAL);
	puts("PASS an artist's tracks are apart, and the deal is a deal");
}

// A playlist's rows are renumbered by any change to it; its queue goes by name.
static void a_playlist_edited_keeps_its_order(void) {
	reset_library(60);
	assert(library_playlist_create("Mix"));
	static library_playlist_row_t rows[61];
	for (int i = 0; i < 61; i++) {
		memset(&rows[i], 0, sizeof(rows[i]));
		snprintf(rows[i].path, sizeof(rows[i].path), "/fixture/%06d.flac", i % 60); // the first track twice
	}
	assert(library_playlist_append_all("Mix", rows, 61));
	playlist_set_mode(PLAYBACK_MODE_SHUFFLE);
	library_index_t *ix = library_index_open(LIBRARY_LIST_PLAYLIST, LIBRARY_FILTER_NONE, "Mix", LIBRARY_ORDER_DEFAULT, false);
	assert(library_index_count(ix) == 61 && playlist_load_index(ix, 5));
	step(15);
	int *before = order_now();
	int gone = before[30];
	snprintf(at_path, sizeof(at_path), "/fixture/%06d.flac", gone);
	assert(library_playlist_remove_path("Mix", at_path));
	assert(current() == before[15] && playlist_count() == 60 && here() == 15);
	for (int i = 0, out = 0; i < 61; i++) {
		if (i == 30) {
			continue;
		}
		assert(id_at(out++) == before[i]);
	}
	free(before);
	before = order_now();
	restart(false);
	for (int i = 0; i < 60; i++) {
		assert(id_at(i) == before[i]);
	}
	free(before);
	playlist_set_mode(PLAYBACK_MODE_NORMAL);
	puts("PASS a playlist edited while it plays keeps its order");
}

// A damaged or foreign copy of the order is not taken at its word.
static void a_bad_order_is_not_used(void) {
	start_queue(true, 50, 10, PLAYBACK_MODE_SHUFFLE);
	step(5);
	queue_test_persist();
	static const char *const HARM[] = {
		"UPDATE PLAYBACK_QUEUE_ORDER SET count=49", "UPDATE PLAYBACK_QUEUE_ORDER SET pos=50", "UPDATE PLAYBACK_QUEUE_ORDER SET pos=-1", "UPDATE PLAYBACK_QUEUE_ORDER SET heard_from=9", "UPDATE PLAYBACK_QUEUE_ORDER SET slots=x'0102'", "DELETE FROM PLAYBACK_QUEUE_ORDER",
	};
	library_queue_order_t order;
	for (size_t i = 0; i < sizeof(HARM) / sizeof(HARM[0]); i++) {
		runsql("SAVEPOINT harm");
		runsql(HARM[i]);
		assert(!library_queue_load_order(&order) && !order.slots);
		runsql("ROLLBACK TO harm");
		runsql("RELEASE harm");
	}
	// Whole, and nonsense: every slot the same, slots of nobody, own paths that
	// are not there.
	uint32_t fill[] = {0, 7, LIBRARY_QUEUE_SLOT_ID, LIBRARY_QUEUE_SLOT_OWN | 3, 0xffffffffu};
	for (size_t f = 0; f < sizeof(fill) / sizeof(fill[0]); f++) {
		for (int library = 0; library < 2; library++) {
			assert(library_queue_load_order(&order) && order.slots);
			for (int s = 0; s < order.count; s++) {
				order.slots[s] = fill[f];
			}
			bool found;
			if (library) {
				assert(playlist_restore_index(all_tracks(), 3, NULL, NULL, 0, &order, "/fixture/000022.flac", &found) && found);
			} else {
				const char *list[50];
				static char names[50][32];
				for (int i = 0; i < 50; i++) {
					snprintf(names[i], sizeof(names[i]), "/fixture/%06d.flac", i);
					list[i] = names[i];
				}
				assert(playlist_restore_paths(list, 50, 3, true, &order, "/fixture/000022.flac"));
			}
			free(order.slots);
			assert(current() == 22 && playlist_count() == 50);
			bool seen[50] = {false};
			for (int i = 0; i < 50; i++) {
				assert(!seen[id_at(i)]);
				seen[path_id(at_path)] = true;
			}
		}
	}
	playlist_set_mode(PLAYBACK_MODE_NORMAL);
	puts("PASS a damaged order is not used");
}

int main(void) {
	setbuf(stdout, NULL);
	open_test_db();
	bump_all_generations(); // the database is open: what is saved has a card to go to
	everything_unheard_is_dealt();
	a_restart_keeps_the_order();
	a_change_of_the_library_keeps_the_order();
	play_next_is_kept();
	previous_stops_at_the_start();
	the_next_round_is_known();
	shuffle_and_repeat_are_two_choices();
	artists_are_spread();
	a_playlist_edited_keeps_its_order();
	a_bad_order_is_not_used();
	playlist_clear();
	library_checkpoint_shutdown();
	assert(sqlite3_close(db) == SQLITE_OK);
	db = NULL;
	return 0;
}
