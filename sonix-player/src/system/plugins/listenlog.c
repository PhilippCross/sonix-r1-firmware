#include "listenlog.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "plugins.h"
#include "src/system/audio/audio.h"
#include "src/system/core/utils.h"
#include "src/system/device/clock.h"
#include "src/system/device/system.h"
#include "src/system/library/library.h"
#include "src/system/streaming/provider.h"

#define STEP_MAX_SECS 5.0	// a longer one is the player having slept (playcount.c)
#define LEAST_SECS 3.0		// on the way to another track, not a listening
#define PIECE_SECS 600.0	// of something long, so that little is lost with the power
#define PAUSE_SECS 120.0	// after that much of a pause what was heard is written
#define AGAIN_NEAR_START 5.0 // back at the beginning from this far: played again
#define AGAIN_BACK 10.0
#define WAITING_MAX 400 // lines, while the card does not take them

typedef struct line {
	struct line *next;
	char month[12];
	char text[];
} line_t;

// Between the interface, which says what is on, and whoever takes the card away.
static pthread_mutex_t note_lock = PTHREAD_MUTEX_INITIALIZER;
static struct {
	bool on, was_playing, known, sounded;
	long long when;
	double heard, last_tick, last_position, paused_at, length;
	char source[24], file[512], title[256], artist[256], album[256], genre[128], codec[24];
	int year, rate, bits;
} now_on;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t idle = PTHREAD_COND_INITIALIZER;
static char card[512]; // the root it all goes to
static line_t *first, *last;
static int waiting;
static bool writing, ready; // the worker runs; the history is there already
static long long try_again;

static double seconds(void) {
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

// ---------------------------------------------------------------------------
// lines
// ---------------------------------------------------------------------------

typedef struct {
	long long when;
	long heard, length;
	const char *mark, *source, *codec;
	int rate, bits;
	const char *title, *artist, *album, *genre;
	int year;
	const char *file;
} listen_t;

static size_t put(char *out, size_t size, size_t at, const char *text) {
	if (at + 1 < size)
		out[at++] = '\t';
	for (; *text && at + 1 < size; text++)
		out[at++] = (unsigned char)*text < ' ' ? ' ' : *text;
	out[at] = '\0';
	return at;
}

static line_t *line_of(const listen_t *of) {
	line_t *line = malloc(sizeof(*line) + 2600);
	if (!line)
		return NULL;
	line->next = NULL;
	snprintf(line->month, sizeof(line->month), "0000-00");
	time_t when = (time_t)of->when;
	struct tm day;
	if (of->when > 0 && localtime_r(&when, &day))
		strftime(line->month, sizeof(line->month), "%Y-%m", &day);
	size_t size = 2600, at = (size_t)snprintf(line->text, size, "%lld\t%ld\t%ld", of->when, of->heard, of->length);
	char number[24];
	size_t root = strlen(card);
	const char *file = root && !strncmp(of->file, card, root) && of->file[root] == '/' ? of->file + root + 1 : of->file;
	at = put(line->text, size, at, of->mark);
	at = put(line->text, size, at, of->source);
	at = put(line->text, size, at, of->codec);
	snprintf(number, sizeof(number), "%d", of->rate);
	at = put(line->text, size, at, number);
	snprintf(number, sizeof(number), "%d", of->bits);
	at = put(line->text, size, at, number);
	at = put(line->text, size, at, of->title);
	at = put(line->text, size, at, of->artist);
	at = put(line->text, size, at, of->album);
	at = put(line->text, size, at, of->genre);
	snprintf(number, sizeof(number), "%d", of->year);
	at = put(line->text, size, at, number);
	at = put(line->text, size, at, file);
	if (at + 1 < size)
		line->text[at++] = '\n';
	line->text[at] = '\0';
	return line;
}

// ---------------------------------------------------------------------------
// the worker: there while there is something to write
// ---------------------------------------------------------------------------

static const char *kind_of_file(const char *path) {
	const char *dot = strrchr(path, '.');
	return dot && strlen(dot) <= 5 && !strchr(dot, '/') ? dot + 1 : "";
}

// The player's history, oldest first: a title and a moment. How long it was heard is what
// there is until the next one, and the length of the track at the most.
static bool history_put(const char *folder) {
	library_history_item_t *items = NULL;
	int count = library_history_items(&items);
	char name[640];
	snprintf(name, sizeof(name), "%s/history.tsv", folder);
	FILE *file = fopen(name, "we"); // anew, if it was interrupted
	bool well = file != NULL;
	for (int i = 0; well && i < count; i++) {
		char path[512], title[256] = "", artist[256] = "", album[256] = "";
		if (items[i].played_at <= 0 || !library_history_entry(items[i].id, path, sizeof(path), title, sizeof(title), artist, sizeof(artist)))
			continue;
		uint32_t length_ms = 0;
		int rate = 0, bits = 0;
		library_album_info_t about = {0};
		library_track_quality_length(path, &length_ms);
		library_track_quality(path, &rate, &bits);
		if (library_track_album_value(path, album, sizeof(album)) && album[0])
			library_album_info(album, &about);
		long length = (long)(length_ms / 1000), heard = length ? length : 210;
		if (i + 1 < count && items[i + 1].played_at > items[i].played_at && items[i + 1].played_at - items[i].played_at < heard)
			heard = (long)(items[i + 1].played_at - items[i].played_at);
		const stream_provider_t *service = stream_provider_for_path(path);
		listen_t one = {.when = items[i].played_at, .heard = heard, .length = length, .mark = "h", .source = service ? service->id : "card", .codec = kind_of_file(path), .rate = rate, .bits = bits, .title = title, .artist = artist, .album = album, .genre = about.genre, .year = about.year, .file = path};
		line_t *line = line_of(&one);
		if (!line)
			break;
		well = fputs(line->text, file) >= 0;
		free(line);
	}
	if (file && fclose(file))
		well = false;
	free(items);
	printf("listens: %d of the history put into the log\n", count);
	return well;
}

static bool lines_put(const char *folder, const line_t *lines) {
	while (lines) {
		char name[640];
		snprintf(name, sizeof(name), "%s/%s.tsv", folder, lines->month);
		FILE *file = fopen(name, "ae");
		if (!file)
			return false;
		const char *month = lines->month;
		bool well = true;
		for (; well && lines && !strcmp(lines->month, month); lines = lines->next)
			well = fputs(lines->text, file) >= 0;
		if (fclose(file) || !well)
			return false;
	}
	return true;
}

static void *worker(void *unused) {
	(void)unused;
	thread_be_low_priority("listens");
	pthread_mutex_lock(&lock);
	for (;;) {
		bool first_time = !ready;
		line_t *lines = first;
		int count = waiting;
		if ((!lines && !first_time) || !card[0])
			break;
		char folder[560], mark[600];
		snprintf(folder, sizeof(folder), "%s/.local/listens", card);
		snprintf(mark, sizeof(mark), "%s/ready", folder);
		first = last = NULL;
		waiting = 0;
		pthread_mutex_unlock(&lock);

		mkdir(folder, 0755);
		bool well = access(folder, W_OK) == 0;
		if (well && first_time && access(mark, F_OK)) {
			FILE *file = history_put(folder) ? fopen(mark, "we") : NULL;
			well = file && fclose(file) == 0;
		}
		well = well && lines_put(folder, lines);

		pthread_mutex_lock(&lock);
		if (well) {
			ready = true;
			while (lines) {
				line_t *next = lines->next;
				free(lines);
				lines = next;
			}
			continue;
		}
		// Back to the head of the line, for a better day.
		if (lines) {
			line_t *end = lines;
			while (end->next)
				end = end->next;
			end->next = first;
			first = lines;
			last = last ? last : end;
			waiting += count;
		}
		try_again = (long long)seconds() + 60;
		break;
	}
	writing = false;
	pthread_cond_broadcast(&idle);
	pthread_mutex_unlock(&lock);
	return NULL;
}

// Lock held.
static void work(void) {
	if (writing || (ready && !first) || !card[0] || (long long)seconds() < try_again)
		return;
	pthread_t thread;
	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	pthread_attr_setstacksize(&attr, 256 * 1024);
	writing = pthread_create(&thread, &attr, worker, NULL) == 0;
	pthread_attr_destroy(&attr);
}

// ---------------------------------------------------------------------------
// what is on
// ---------------------------------------------------------------------------

// What was heard since the last line; `more` when the same goes on.
static void write_down(bool more) {
	if (now_on.on && now_on.heard >= LEAST_SECS) {
		listen_t one = {.when = now_on.when, .heard = (long)(now_on.heard + 0.5), .length = (long)(now_on.length + 0.5), .mark = more ? "c" : "", .source = now_on.source, .codec = now_on.codec, .rate = now_on.rate, .bits = now_on.bits, .title = now_on.title, .artist = now_on.artist, .album = now_on.album, .genre = now_on.genre, .year = now_on.year, .file = now_on.file};
		pthread_mutex_lock(&lock);
		line_t *line = waiting < WAITING_MAX ? line_of(&one) : NULL;
		if (line) {
			if (last)
				last->next = line;
			else
				first = line;
			last = line;
			waiting++;
		}
		work();
		pthread_mutex_unlock(&lock);
	}
	now_on.heard = 0;
	now_on.when = 0;
	now_on.on = now_on.on && more;
}

static void learn(const listenlog_now_t *now) {
	if (now->duration > 0)
		now_on.length = now->duration;
	if (!now_on.known && (now->title[0] || now->artist[0])) {
		snprintf(now_on.title, sizeof(now_on.title), "%s", now->title);
		snprintf(now_on.artist, sizeof(now_on.artist), "%s", now->artist);
		snprintf(now_on.album, sizeof(now_on.album), "%s", now->album);
		snprintf(now_on.genre, sizeof(now_on.genre), "%s", now->genre);
		now_on.year = now->year;
		now_on.known = true;
	}
	if (!now_on.sounded) {
		int channels;
		audio_get_stream_info(&now_on.rate, &channels);
		now_on.bits = audio_get_stream_bits();
		audio_get_stream_codec(now_on.codec, sizeof(now_on.codec));
		now_on.sounded = now_on.rate > 0 && now_on.codec[0];
	}
}

static void begin(const listenlog_now_t *now, double t) {
	memset(&now_on, 0, sizeof(now_on));
	now_on.on = true;
	now_on.was_playing = true;
	now_on.last_tick = t;
	now_on.last_position = now->position;
	now_on.when = clock_is_set() ? (long long)time(NULL) : 0;
	snprintf(now_on.source, sizeof(now_on.source), "%s", now->source);
	snprintf(now_on.file, sizeof(now_on.file), "%s", now->file);
}

static void note(const listenlog_now_t *now) {
	double t = seconds();
	// The card that is here now. What is still waiting is of the one before.
	const char *root = storage_sd_root();
	pthread_mutex_lock(&lock);
	if (root && !writing && strcmp(root, card)) {
		snprintf(card, sizeof(card), "%s", root);
		ready = false;
		try_again = 0;
	}
	if (ready || (library_is_open() && !library_scan_running()))
		work();
	pthread_mutex_unlock(&lock);

	bool same = now_on.on && !strcmp(now_on.file, now->file) && !strcmp(now_on.source, now->source) && (now->file[0] || !strcmp(now_on.title, now->title));
	bool again = same && now->position < AGAIN_NEAR_START && now->position + AGAIN_BACK < now_on.last_position && now->file[0];
	if (now->playing && (now->file[0] || !strcmp(now->source, "radio")) && (!same || again)) {
		write_down(false);
		begin(now, t);
		learn(now);
		return;
	}
	if (!same) {
		write_down(false);
		return;
	}
	if (now->playing) {
		double step = t - now_on.last_tick;
		if (!now_on.when && clock_is_set())
			now_on.when = (long long)time(NULL);
		if (now_on.was_playing && step > 0 && step < STEP_MAX_SECS)
			now_on.heard += step;
		now_on.paused_at = 0;
		learn(now);
		if (now_on.heard >= PIECE_SECS)
			write_down(true);
	} else if (!now_on.paused_at)
		now_on.paused_at = t;
	else if (now_on.heard > 0 && t - now_on.paused_at > PAUSE_SECS)
		write_down(true);
	now_on.was_playing = now->playing;
	now_on.last_tick = t;
	now_on.last_position = now->position;
}

void listenlog_note(const listenlog_now_t *now) {
	bool wanted = plugins_listen();
	pthread_mutex_lock(&note_lock);
	if (wanted)
		note(now);
	else
		now_on.on = false;
	pthread_mutex_unlock(&note_lock);
}

void listenlog_flush(void) {
	pthread_mutex_lock(&note_lock);
	write_down(true);
	pthread_mutex_unlock(&note_lock);
	pthread_mutex_lock(&lock);
	try_again = 0;
	work();
	while (writing)
		pthread_cond_wait(&idle, &lock);
	card[0] = '\0'; // whichever comes next is looked at anew
	pthread_mutex_unlock(&lock);
}
