#include "coverloader.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "src/gui/shell/icons.h"
#include "src/system/device/power.h"
#include "src/system/core/utils.h"

// One slot's worth of state. `generation` is what makes abandoning safe: the
// worker records the generation it started with and throws its result away if
// the slot has been asked for something else in the meantime.
typedef struct {
	char path[512];
	int size;
	// Above zero: the picture is made from the player's cover at this size
	// (cover_load_shared) rather than as a list thumbnail.
	int share_w, share_h;

	uint32_t generation; // bumped by every request and every release
	uint32_t seq;		 // when it was asked for, against the other slots
	bool pending;		 // asked for, not started
	bool running;		 // the worker is on it now

	bool done;	// a result is waiting to be collected
	bool found; // ... and whether that result is a picture or "no artwork"
	// This one is shown a stand-in when the record has no artwork: the player's
	// own two neighbours, and nobody else. A list row draws its own placeholder
	// and would pay a full-size buffer for the privilege.
	bool stand_in;
	cover_image_t image;
} slot_t;

static slot_t slots[COVERLOADER_SLOTS];
static uint32_t slot_seq;

// The player's sleeves. They are asked for only while the player is the page on
// show, so whatever a list under it still waits for can wait longer.
static const int player_slots[] = {COVERLOADER_PLAYER_BACK, COVERLOADER_PLAYER_ONWARD, COVERLOADER_PLAYER_BACK2,
								   COVERLOADER_PLAYER_ONWARD2};
#define PLAYER_SLOTS (int)(sizeof(player_slots) / sizeof(player_slots[0]))

static bool is_player_slot(int index) {
	for (int i = 0; i < PLAYER_SLOTS; i++) {
		if (player_slots[i] == index) {
			return true;
		}
	}
	return false;
}

// One file, two pictures out of a single decode: the player's cover and its
// blurred backdrop, or the screensaver's photograph and the blurred block over
// its lower part. Same shape and same generation discipline as the slots; the
// only difference between the two is which loader turns the file into the pair.
typedef struct {
	char path[512];
	int first_w, first_h;
	int second_w, second_h;

	uint32_t generation;
	bool pending;
	bool running;

	bool done;
	bool found;
	bool stand_in; // the player's pair: a record without art is given one to wear
	cover_image_t first;
	cover_image_t second;
} dual_job_t;

typedef bool (*dual_loader_t)(const char *path, int w, int h, cover_image_t *first_out, int second_w,
							  int second_h, cover_image_t *second_out);

// The "what is it" job: the same newest-wins discipline as the others, with
// one number for an answer instead of two pictures.
typedef struct {
	char path[512];
	uint32_t generation;
	bool pending;
	bool running;
	bool done;
	uint64_t id;
} id_job_t;

static id_job_t player_id_job;

// A neighbour's cover, made only to be kept in the cache. No generation and no
// result: a newer request takes a place and its path is what the worker makes.
//
// Two places rather than one, because a track has two neighbours and the prev key
// is pressed about as often as the next one. The row of three sleeves does ask for
// both, but at the size of a *neighbour*, which is not the size the middle of the
// row wants once the track has arrived -- so pressing back used to pay for a full
// decode at that moment, in front of the user, every time. `seq` keeps the queue
// in the order things were asked for: the cover ahead of this one is asked first
// and so is made first, the cover behind waits behind it. When both places are
// taken the oldest guess gives up its place, the record having moved furthest away
// from it. (Asking for a track whose cover is already kept at this size costs the
// worker a look and nothing else -- cover_prefetch_player() says so itself -- so
// the two neighbours of a song whose picture is known are nearly free.)
#define PREFETCH_QUEUED 2
static struct {
	char path[512];
	int w, h;
	uint32_t seq;
	bool waiting;
} prefetch_job[PREFETCH_QUEUED];
static uint32_t prefetch_seq; // counts requests, so arrival order survives

static dual_job_t player_job;
static dual_job_t saver_job;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t wakeup = PTHREAD_COND_INITIALIZER;
static bool started;

// A record with no artwork of its own is not shown as an empty sleeve. The
// player's row of three, the neighbour a swipe hands over to the middle, the
// picture recognised as the one already on screen, the colour of the page and
// the ground blurred under the controls all work on pixels, and a sleeve without
// them takes part in none of it: it drags the panel's flat ground along a swipe,
// it leaves the middle of a parked row with nothing to take over, and a place
// left empty is a place a neighbour's picture can move into -- which is how a
// recordless track came to wear the next track's cover. So this thread makes a
// picture for it instead: the plate in the colour the palette chose for this
// album, with the note out of the icons in the middle of it, at the half
// strength the interface gave that mark when it was still a widget. Made here,
// out of two colours it was told, at whatever size the request asked for.
static uint32_t placeholder_bg;  // the plate, 0x00RRGGBB
static uint32_t placeholder_ink; // the mark over it
static bool placeholder_known;   // nobody has said the colours yet

void coverloader_placeholder_tone(uint32_t bg_rgb, uint32_t ink_rgb) {
	placeholder_bg = bg_rgb;
	placeholder_ink = ink_rgb;
	// Read without the lock. A request racing this sees two colours from two
	// albums for one picture, and the worst of that is a plate repainted.
	placeholder_known = true;
}

static uint16_t placeholder_pack(uint32_t c) {
	return (uint16_t)((((c >> 16) & 0xff) >> 3 << 11) | (((c >> 8) & 0xff) >> 2 << 5) | (((c >> 0) & 0xff) >> 3));
}

static bool placeholder_picture(int w, int h, bool mark, cover_image_t *out) {
	if (!placeholder_known || w <= 0 || h <= 0) {
		return false;
	}
	uint16_t *buf = malloc((size_t)w * h * sizeof(uint16_t));
	if (!buf) {
		return false;
	}
	const uint16_t plate = placeholder_pack(placeholder_bg);
	for (size_t i = 0, total = (size_t)w * (size_t)h; i < total; i++) {
		buf[i] = plate;
	}

	if (mark) {
		const lv_image_dsc_t *glyph = &icon_music_note;
		int gw = (int)glyph->header.w, gh = (int)glyph->header.h;
		if (glyph->data && glyph->header.cf == LV_COLOR_FORMAT_A8 && gw > 0 && gh > 0 && gw <= w && gh <= h) {
			const uint8_t *src = glyph->data;
			int x0 = (w - gw) / 2, y0 = (h - gh) / 2;
			unsigned ink_r = (placeholder_ink >> 16) & 0xff, ink_g = (placeholder_ink >> 8) & 0xff,
			         ink_b = placeholder_ink & 0xff;
			unsigned bg_r = (placeholder_bg >> 16) & 0xff, bg_g = (placeholder_bg >> 8) & 0xff,
			         bg_b = placeholder_bg & 0xff;
			for (int y = 0; y < gh; y++) {
				uint16_t *dst = buf + (size_t)(y0 + y) * (size_t)w + (size_t)x0;
				const uint8_t *row = src + (size_t)y * glyph->header.stride;
				for (int x = 0; x < gw; x++, row++, dst++) {
					// An icon is how much of the mark there is in each pixel (A8) and
					// no colour: the ink is the palette's. Half strength, as the
					// widget drew it.
					unsigned a = (unsigned)row[0] / 2;
					if (a == 0) {
						continue;
					}
					unsigned r = (ink_r * a + bg_r * (255 - a)) / 255;
					unsigned g = (ink_g * a + bg_g * (255 - a)) / 255;
					unsigned b = (ink_b * a + bg_b * (255 - a)) / 255;
					*dst = placeholder_pack((r << 16) | (g << 8) | b);
				}
			}
		}
	}

	memset(out, 0, sizeof(*out));
	out->pixels = (uint8_t *)buf;
	out->dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
	out->dsc.header.cf = LV_COLOR_FORMAT_RGB565;
	out->dsc.header.w = (uint32_t)w;
	out->dsc.header.h = (uint32_t)h;
	out->dsc.header.stride = (uint32_t)w * 2;
	out->dsc.data_size = (uint32_t)w * h * 2;
	out->dsc.data = out->pixels;
	out->display_generation = cover_new_display_generation();
	out->stand_in = true;
	return true;
}

// Only the worker calls this, after releasing the job lock and immediately
// before I/O/decode. A screen transition during cond_wait must affect the
// first job after wake, without a scheduler syscall for every thumbnail.
static void prepare_job_priority(void) {
	static int applied = -1;
	int visible = power_screen_is_on();
	if (visible != applied) {
		thread_set_background_level(visible);
		applied = visible;
	}
}

// Picks up the next slot waiting to be decoded. Called with the lock held.
static int next_pending(void) {
	// The player's first, the one asked for first of all: it asks in the order a
	// finger is likely to want them.
	int first = -1;
	for (int i = 0; i < PLAYER_SLOTS; i++) {
		const slot_t *slot = &slots[player_slots[i]];
		if (slot->pending && !slot->running && (first < 0 || (int32_t)(slot->seq - slots[first].seq) < 0)) {
			first = player_slots[i];
		}
	}
	if (first >= 0) {
		return first;
	}
	for (int i = 0; i < COVERLOADER_SLOTS; i++) {
		if (slots[i].pending && !slots[i].running) {
			return i;
		}
	}
	return -1;
}

// Runs one dual job. Called with the lock held; drops it for the decode and
// returns WITHOUT it, so the caller must not unlock again. Unlocking a mutex
// this thread no longer owns is undefined behaviour, and on glibc it clears
// the futex word: whatever the other thread was holding is released under it,
// and from that moment the mutex excludes nothing.
static void run_dual_job(dual_job_t *job, dual_loader_t load) {
	char path[sizeof(job->path)];
	memcpy(path, job->path, sizeof(path));
	int fw = job->first_w, fh = job->first_h;
	int sw = job->second_w, sh = job->second_h;
	uint32_t generation = job->generation;
	bool stand_in = job->stand_in;

	job->pending = false;
	job->running = true;
	pthread_mutex_unlock(&lock);

	prepare_job_priority();
	cover_image_t first, second;
	bool found = load(path, fw, fh, &first, sw, sh, &second);

	if (!found && stand_in) {
		// No artwork. It gets one made here, at the size that was asked for, so
		// that the sleeve arrives, is parked, is handed to the middle of the row
		// and is known again exactly as a real picture is. Whatever the loader
		// left behind goes first: it fills the second picture even on a failure.
		cover_free(&first);
		cover_free(&second);
		memset(&first, 0, sizeof(first));
		memset(&second, 0, sizeof(second));
		if (placeholder_picture(fw, fh, true, &first)) {
			found = true;
			if (sw > 0 && sh > 0) {
				// The ground under the controls is the same plate. Blurring a flat
				// colour gives that colour back, so there is nothing else to do --
				// and no mark in it, which is how a blurred plate reads anyway.
				placeholder_picture(sw, sh, false, &second);
			}
		}
	}

	pthread_mutex_lock(&lock);
	job->running = false;

	if (job->generation != generation) {
		// Another track (or another picture) was asked for while this one
		// decoded. Nobody wants it. Freed whatever the verdict was: the loaders
		// fill the second image even when they report failure, so gating this on
		// `found` would leak a full-screen buffer per coverless track.
		cover_free(&first);
		cover_free(&second);
	} else {
		job->done = true;
		job->found = found;
		job->first = first;
		job->second = second;
		if (found) {
			job->first.dsc.data = job->first.pixels;
			if (job->second.pixels) {
				job->second.dsc.data = job->second.pixels;
			}
		}
	}
	pthread_mutex_unlock(&lock);
}

// Whether any guess is waiting. Both of these are called with the lock held.
static bool prefetch_waiting(void) {
	for (int i = 0; i < PREFETCH_QUEUED; i++) {
		if (prefetch_job[i].waiting) {
			return true;
		}
	}
	return false;
}

// The guess that has been waiting longest, which after a track change is the
// cover ahead of this one. Counters are compared as a signed distance so that the
// order is still right when the count wraps.
static int prefetch_oldest(void) {
	int oldest = -1;
	for (int i = 0; i < PREFETCH_QUEUED; i++) {
		if (!prefetch_job[i].waiting) {
			continue;
		}
		if (oldest < 0 || (int32_t)(prefetch_job[i].seq - prefetch_job[oldest].seq) < 0) {
			oldest = i;
		}
	}
	return oldest;
}

static void *worker(void *arg) {
	(void)arg;

	// One core, so it stays below the interface -- but how far below depends on
	// whether anybody is looking. See the note above the loop.
	thread_be_low_priority("coverloader");

	for (;;) {
		// Where in the background this thread sits, decided again before every
		// job.
		//
		// SCHED_IDLE gets almost nothing from a core the interface is keeping
		// busy, so pictures only arrive once the finger stops; a plain nice
		// value gives it enough to keep up with a scroll.
		//
		// That share is not free with the screen off, where the only thing this
		// thread can be racing is playback -- and over Bluetooth playback is the
		// one stream with no clock behind it: a block written late is a block
		// lost, and after two seconds without progress the link is taken for
		// gone. A picture for a screen nobody can see is not worth that, so with
		// the screen off the thread goes back to the bottom of the pile.
		pthread_mutex_lock(&lock);

		while (next_pending() < 0 && !(player_id_job.pending && !player_id_job.running) &&
			   !(player_job.pending && !player_job.running) && !(saver_job.pending && !saver_job.running) &&
			   !prefetch_waiting()) {
			pthread_cond_wait(&wakeup, &lock);
		}

		// First of all: the question that can spare every other piece of work
		// on this list. It reads a picture and hashes it, which is a fraction
		// of what decoding one costs.
		if (player_id_job.pending && !player_id_job.running) {
			char path[sizeof(player_id_job.path)];
			memcpy(path, player_id_job.path, sizeof(path));
			uint32_t generation = player_id_job.generation;
			player_id_job.pending = false;
			player_id_job.running = true;
			pthread_mutex_unlock(&lock);

			prepare_job_priority();
			uint64_t id = cover_source_id(path);

			pthread_mutex_lock(&lock);
			player_id_job.running = false;
			if (player_id_job.generation == generation) {
				player_id_job.id = id;
				player_id_job.done = true;
			}
			pthread_mutex_unlock(&lock);
			continue;
		}

		// The player's artwork is the picture the user is actually looking
		// at; it goes before any list thumbnail.
		if (player_job.pending && !player_job.running) {
			run_dual_job(&player_job, cover_load_player_images); // returns unlocked
			continue;
		}

		int index = next_pending();
		if (index < 0 && saver_job.pending && !saver_job.running) {
			// It is a picture for a screen that is off, and nothing on screen is
			// waiting for it.
			run_dual_job(&saver_job, cover_load_screensaver_images); // returns unlocked
			continue;
		}
		if (index < 0 && prefetch_waiting()) {
			// Last of all: a guess at a neighbour, wanted by nobody yet. The
			// one asked for first goes first, which is the cover ahead of this
			// track; the one behind it waits its turn.
			int guess = prefetch_oldest();
			char path[sizeof(prefetch_job[0].path)];
			memcpy(path, prefetch_job[guess].path, sizeof(path));
			int w = prefetch_job[guess].w, h = prefetch_job[guess].h;
			prefetch_job[guess].waiting = false;
			pthread_mutex_unlock(&lock);
			prepare_job_priority();
			cover_prefetch_player(path, w, h);
			continue;
		}
		if (index < 0) {
			// Cannot happen while the lock is held from the wait above, but a
			// negative index here would index before the array.
			pthread_mutex_unlock(&lock);
			continue;
		}

		// Copy what the job needs, then let go of the lock: the decode is the
		// slow part and the interface must not wait behind it for anything.
		slot_t *slot = &slots[index];
		char path[sizeof(slot->path)];
		memcpy(path, slot->path, sizeof(path));
		int size = slot->size;
		int share_w = slot->share_w, share_h = slot->share_h;
		uint32_t generation = slot->generation;
		bool stand_in = slot->stand_in;

		slot->pending = false;
		slot->running = true;
		pthread_mutex_unlock(&lock);

		prepare_job_priority();
		cover_image_t image;
		bool found = share_w > 0 ? cover_load_shared(path, share_w, share_h, size, &image)
								  : cover_thumb_load(path, false, size, &image);

		if (!found && stand_in) {
			// One of the player's neighbours has no artwork of its own, and the
			// sleeve is made all the same: a swipe onto an empty one pulls the
			// panel's flat ground after it instead of a record.
			found = placeholder_picture(size, size, true, &image);
		}

		pthread_mutex_lock(&lock);
		slot->running = false;

		if (slot->generation != generation) {
			// The row moved on during the decode. Nobody wants this.
			if (found) {
				cover_free(&image);
			}
		} else {
			slot->done = true;
			slot->found = found;
			slot->image = image;
			if (found) {
				// The descriptor points into its own pixel buffer, which has
				// not moved; only the struct describing it was copied.
				slot->image.dsc.data = slot->image.pixels;
			}
		}
		pthread_mutex_unlock(&lock);
	}

	return NULL;
}

void coverloader_start(void) {
	pthread_mutex_lock(&lock);

	if (started) {
		pthread_mutex_unlock(&lock);
		return;
	}
	started = true;
	// The player's pair is the one shown a stand-in; the screensaver's is not,
	// nor is any list's. Said once, because it never changes: the worker may read
	// it without the lock.
	player_job.stand_in = true;
	pthread_mutex_unlock(&lock);

	pthread_t thread;
	if (pthread_create(&thread, NULL, worker, NULL) != 0) {
		fprintf(stderr, "coverloader: could not start the worker; artwork will not load\n");
		started = false;
		return;
	}
	pthread_detach(thread);
}

// Drops whatever the slot is holding. Called with the lock held.
static void discard(slot_t *slot) {
	slot->generation++;
	slot->pending = false;

	if (slot->done && slot->found) {
		cover_free(&slot->image);
	}
	slot->done = false;
	slot->found = false;
	memset(&slot->image, 0, sizeof(slot->image));
}

void coverloader_request(int slot_index, const char *path, int size) {
	if (slot_index < 0 || slot_index >= COVERLOADER_SLOTS || !path) {
		return;
	}

	pthread_mutex_lock(&lock);

	slot_t *slot = &slots[slot_index];
	discard(slot);

	snprintf(slot->path, sizeof(slot->path), "%s", path);
	slot->size = size;
	slot->share_w = 0;
	slot->share_h = 0;
	slot->stand_in = false;
	slot->pending = true;

	pthread_cond_signal(&wakeup);
	pthread_mutex_unlock(&lock);
}

void coverloader_request_shared(int slot_index, const char *path, int size, int player_w, int player_h) {
	if (slot_index < 0 || slot_index >= COVERLOADER_SLOTS || !path) {
		return;
	}

	pthread_mutex_lock(&lock);

	slot_t *slot = &slots[slot_index];
	discard(slot);

	snprintf(slot->path, sizeof(slot->path), "%s", path);
	slot->size = size;
	slot->share_w = player_w;
	slot->share_h = player_h;
	// The sleeves beside the player's own are asked for through here, as the big
	// cover at the head of an album's tracks is; only the player's are shown a
	// stand-in.
	slot->stand_in = is_player_slot(slot_index);
	slot->seq = ++slot_seq;
	slot->pending = true;

	pthread_cond_signal(&wakeup);
	pthread_mutex_unlock(&lock);
}

void coverloader_release(int slot_index) {
	if (slot_index < 0 || slot_index >= COVERLOADER_SLOTS) {
		return;
	}

	pthread_mutex_lock(&lock);
	discard(&slots[slot_index]);
	pthread_mutex_unlock(&lock);
}

bool coverloader_take(int slot_index, cover_image_t *out, bool *finished) {
	if (finished) {
		*finished = false;
	}

	if (slot_index < 0 || slot_index >= COVERLOADER_SLOTS || !out) {
		return false;
	}

	pthread_mutex_lock(&lock);
	slot_t *slot = &slots[slot_index];

	if (!slot->done) {
		pthread_mutex_unlock(&lock);
		return false;
	}

	if (finished) {
		*finished = true;
	}

	bool found = slot->found;
	if (found) {
		*out = slot->image;
		out->dsc.data = out->pixels;
	}

	// Handed over: the slot keeps nothing, so releasing it later cannot free
	// pixels the caller is drawing from.
	slot->done = false;
	slot->found = false;
	memset(&slot->image, 0, sizeof(slot->image));

	pthread_mutex_unlock(&lock);
	return found;
}

// Called with the lock held: forgets whatever the job holds.
static void dual_discard(dual_job_t *job) {
	job->generation++;
	job->pending = false;

	if (job->done) {
		// Not gated on `found`: the second image is filled even when the decode
		// reports failure, so a coverless track would leave one behind.
		cover_free(&job->first);
		cover_free(&job->second);
	}
	job->done = false;
	job->found = false;
	memset(&job->first, 0, sizeof(job->first));
	memset(&job->second, 0, sizeof(job->second));
}

static void dual_request(dual_job_t *job, const char *path, int first_w, int first_h, int second_w,
						 int second_h) {
	if (!path) {
		return;
	}

	pthread_mutex_lock(&lock);
	dual_discard(job);

	snprintf(job->path, sizeof(job->path), "%s", path);
	job->first_w = first_w;
	job->first_h = first_h;
	job->second_w = second_w;
	job->second_h = second_h;
	job->pending = true;

	pthread_cond_signal(&wakeup);
	pthread_mutex_unlock(&lock);
}

static bool dual_take(dual_job_t *job, cover_image_t *first, cover_image_t *second, bool *finished) {
	if (finished) {
		*finished = false;
	}
	if (!first || !second) {
		return false;
	}

	pthread_mutex_lock(&lock);

	if (!job->done) {
		pthread_mutex_unlock(&lock);
		return false;
	}

	if (finished) {
		*finished = true;
	}

	bool found = job->found;
	if (found) {
		*first = job->first;
		first->dsc.data = first->pixels;
		*second = job->second;
		if (second->pixels) {
			second->dsc.data = second->pixels;
		}
	}

	// Handed over: the job keeps nothing. Freed rather than merely zeroed when
	// nothing was handed over, the same way dual_discard() does it -- a job that
	// reported failure can still have filled the second image, which at
	// full-screen size is most of a megabyte per track.
	if (!found) {
		cover_free(&job->first);
		cover_free(&job->second);
	}
	job->done = false;
	job->found = false;
	memset(&job->first, 0, sizeof(job->first));
	memset(&job->second, 0, sizeof(job->second));

	pthread_mutex_unlock(&lock);
	return found;
}

void coverloader_request_player(const char *path, int cover_w, int cover_h, int backdrop_w, int backdrop_h) {
	dual_request(&player_job, path, cover_w, cover_h, backdrop_w, backdrop_h);
}

bool coverloader_take_player(cover_image_t *cover, cover_image_t *backdrop, bool *finished) {
	return dual_take(&player_job, cover, backdrop, finished);
}

void coverloader_release_player(void) {
	pthread_mutex_lock(&lock);
	dual_discard(&player_job);
	pthread_mutex_unlock(&lock);
}

void coverloader_request_player_id(const char *path) {
	pthread_mutex_lock(&lock);
	player_id_job.generation++;
	player_id_job.done = false;
	player_id_job.id = 0;
	snprintf(player_id_job.path, sizeof(player_id_job.path), "%s", path ? path : "");
	player_id_job.pending = true;
	pthread_cond_signal(&wakeup);
	pthread_mutex_unlock(&lock);
}

bool coverloader_take_player_id(uint64_t *id, bool *finished) {
	if (finished) {
		*finished = false;
	}
	pthread_mutex_lock(&lock);
	bool done = player_id_job.done;
	if (done) {
		if (id) {
			*id = player_id_job.id;
		}
		player_id_job.done = false;
		if (finished) {
			*finished = true;
		}
	}
	pthread_mutex_unlock(&lock);
	return done;
}

void coverloader_prefetch_player(const char *path, int cover_w, int cover_h) {
	if (!path || !path[0] || cover_w <= 0 || cover_h <= 0) {
		return;
	}
	pthread_mutex_lock(&lock);
	int place = -1;
	for (int i = 0; i < PREFETCH_QUEUED; i++) {
		if (prefetch_job[i].waiting && !strcmp(prefetch_job[i].path, path)) {
			// The same neighbour asked twice -- two of the ways a track can
			// change lead to the same pair. The worker would make it twice.
			pthread_mutex_unlock(&lock);
			return;
		}
		if (place < 0 && !prefetch_job[i].waiting) {
			place = i;
		}
	}
	if (place < 0) {
		place = prefetch_oldest(); // both places taken: the stalest guess gives way
	}
	snprintf(prefetch_job[place].path, sizeof(prefetch_job[place].path), "%s", path);
	prefetch_job[place].w = cover_w;
	prefetch_job[place].h = cover_h;
	prefetch_job[place].seq = ++prefetch_seq;
	prefetch_job[place].waiting = true;
	pthread_cond_signal(&wakeup);
	pthread_mutex_unlock(&lock);
}

void coverloader_request_screensaver(const char *path, int w, int h, int strip_w, int strip_h) {
	dual_request(&saver_job, path, w, h, strip_w, strip_h);
}

bool coverloader_take_screensaver(cover_image_t *image, cover_image_t *strip, bool *finished) {
	return dual_take(&saver_job, image, strip, finished);
}

void coverloader_release_screensaver(void) {
	pthread_mutex_lock(&lock);
	dual_discard(&saver_job);
	pthread_mutex_unlock(&lock);
}
