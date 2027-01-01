#include "film.h"

#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>

#include "../sdk/sonix.h"

#define STACK (512 * 1024)

// Pictures decoded ahead. A film of 500 kbit/s has seconds of 5000, and those take longer
// to decode than to show; with a second of pictures ready it is gone before anybody sees
// it. A PSP's picture takes a fifth of a megabyte, and as many are kept as go into this.
#define READY 32
#define READY_LEAST 4
#define READY_BYTES (6 * 1024 * 1024)

// How far ahead the file is read. The sound and the picture of one moment may lie far
// apart in it, so when one of them has nothing left the reading goes on past this.
#define AHEAD_BYTES (2 * 1024 * 1024)
#define MOST_BYTES (8 * 1024 * 1024)

#define SOUND_MOST 8192 // frames decoded at once, after any change of rate
#define SECOND 1000000LL
#define EARLY 20000 // a picture is given out this much before its time: so long it takes to the glass
#define NOWHERE INT64_MIN

typedef struct node {
	struct node *next;
	AVPacket *packet; // NULL: the end of the file
	unsigned turn;
} node_t;

typedef struct {
	node_t *first, **last;
	int bytes, count;
} queue_t;

typedef struct {
	uint32_t at; // from this frame of the sound on, by sonix_sound_given()
	int64_t time;
} mark_t;
#define MARKS 16

typedef struct {
	int64_t from, to;
	char text[300];
} says_t;
#define SAYS 24

static AVFormatContext *in;
static int64_t zero; // when the film begins, by the file's own clock
static film_info_t info;
static int sound_streams[FILM_TRACKS], text_streams[FILM_TRACKS];
static AVCodecContext *picture_codec;
static int64_t picture_gap; // from one to the next

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t moved = PTHREAD_COND_INITIALIZER;
static pthread_t threads[3];
static int threads_run;
static bool over;

// All below by the lock.
static int picture_stream = -1, sound_stream = -1, text_stream = -1;
static queue_t pictures, sounds;
static unsigned turn;  // one more with every jump: what is of an older one is thrown away
static bool jump;	   // the reader is to go
static int64_t goal, left_from; // there, and from there
static int way;
static int64_t begins; // where the picture is after the jump; NOWHERE: not read yet
static bool read_all;

static struct {
	AVFrame *frame;
	int64_t time;
} ready[READY];
static int ready_first, ready_count, ready_most = READY_LEAST;
static bool pictures_end, sounds_end;

static bool runs, starting; // starting: nothing is heard until there is something to see
static mark_t marks[MARKS];
static uint32_t marks_made;
static bool by_wall; // there is no sound, or not any more
static int64_t wall_time, wall_at;

static says_t says[SAYS];
static unsigned says_made;

static film_work_t work;

static void quiet_log(void *unused, int level, const char *format, va_list list) {
	(void)unused;
	(void)level;
	(void)format;
	(void)list;
}

static int64_t film_time(int64_t stamp, const AVStream *of) { return stamp == AV_NOPTS_VALUE ? NOWHERE : av_rescale_q(stamp, of->time_base, AV_TIME_BASE_Q) - zero; }

// ---------------------------------------------------------------------------
// the file
// ---------------------------------------------------------------------------

static AVCodecContext *codec_for(const AVStream *stream) {
	const AVCodec *codec = avcodec_find_decoder(stream->codecpar->codec_id);
	AVCodecContext *made = codec ? avcodec_alloc_context3(codec) : NULL;
	if (!made)
		return NULL;
	made->thread_count = 1; // there is one processor
	made->flags2 |= AV_CODEC_FLAG2_FAST;
	made->pkt_timebase = stream->time_base;
	if (avcodec_parameters_to_context(made, stream->codecpar) < 0 || avcodec_open2(made, codec, NULL) < 0)
		avcodec_free_context(&made);
	return made;
}

static void track_name(char out[24], const AVStream *stream, int number) {
	const AVDictionaryEntry *title = av_dict_get(stream->metadata, "title", NULL, 0), *language = av_dict_get(stream->metadata, "language", NULL, 0);
	if (title && title->value[0])
		snprintf(out, 24, "%.23s", title->value);
	else if (language && language->value[0] && strcmp(language->value, "und"))
		snprintf(out, 24, "%.23s", language->value);
	else
		snprintf(out, 24, "%d", number);
	for (size_t end = strlen(out); end && (out[end - 1] & 0xc0) == 0x80;) { // not half a letter
		size_t at = end - 1;
		while (at && (out[at] & 0xc0) == 0x80)
			at--;
		uint8_t lead = (uint8_t)out[at];
		if (end - at < (lead >= 0xf0 ? 4u : lead >= 0xe0 ? 3u : 2u))
			out[at] = '\0';
		break;
	}
}

static bool is_text(enum AVCodecID id) { return id == AV_CODEC_ID_SUBRIP || id == AV_CODEC_ID_MOV_TEXT || id == AV_CODEC_ID_ASS || id == AV_CODEC_ID_SSA || id == AV_CODEC_ID_TEXT; }

film_trouble_t film_open(const char *path, film_info_t *out) {
	av_log_set_callback(quiet_log);
	memset(&info, 0, sizeof(info));
	if (access(path, R_OK))
		return FILM_GONE;
	AVDictionary *how = NULL;
	av_dict_set(&how, "probesize", "2000000", 0);
	av_dict_set(&how, "analyzeduration", "1500000", 0);
	int opened = avformat_open_input(&in, path, NULL, &how);
	av_dict_free(&how);
	if (opened < 0)
		return FILM_STRANGE;
	if (avformat_find_stream_info(in, NULL) < 0) {
		film_close();
		return FILM_STRANGE;
	}
	picture_stream = av_find_best_stream(in, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0);
	if (picture_stream < 0 || in->streams[picture_stream]->disposition & AV_DISPOSITION_ATTACHED_PIC) {
		film_close();
		return FILM_STRANGE;
	}
	AVStream *stream = in->streams[picture_stream];
	snprintf(info.codec, sizeof(info.codec), "%s", avcodec_get_name(stream->codecpar->codec_id));
	info.width = info.shown_width = stream->codecpar->width;
	info.height = stream->codecpar->height;
	const AVDictionaryEntry *title = av_dict_get(in->metadata, "title", NULL, 0);
	if (title)
		snprintf(info.title, sizeof(info.title), "%s", title->value);
	info.length = in->duration > 0 ? in->duration : 0;
	*out = info;
	if (info.width * info.height > FILM_MOST_POINTS) {
		film_close();
		return FILM_LARGE;
	}
	picture_codec = codec_for(stream);
	if (!picture_codec || info.width < 16 || info.height < 16) {
		film_close();
		return FILM_CODEC;
	}
	AVRational shape = av_guess_sample_aspect_ratio(in, stream, NULL);
	if (shape.num > 0 && shape.den > 0)
		info.shown_width = (int)av_rescale(info.width, shape.num, shape.den);
	zero = in->start_time != AV_NOPTS_VALUE ? in->start_time : 0;
	AVRational rate = av_guess_frame_rate(in, stream, NULL);
	picture_gap = rate.num > 0 && rate.den > 0 ? av_rescale(SECOND, rate.den, rate.num) : 0;
	picture_gap = picture_gap < SECOND / 120 || picture_gap > SECOND / 5 ? SECOND / 25 : picture_gap;

	int best = av_find_best_stream(in, AVMEDIA_TYPE_AUDIO, -1, picture_stream, NULL, 0);
	for (unsigned i = 0; i < in->nb_streams; i++) {
		AVStream *one = in->streams[i];
		const AVCodecParameters *is = one->codecpar;
		one->discard = (int)i == picture_stream ? AVDISCARD_DEFAULT : AVDISCARD_ALL;
		if (is->codec_type == AVMEDIA_TYPE_AUDIO && info.sounds < FILM_TRACKS && avcodec_find_decoder(is->codec_id) && is->sample_rate > 0) {
			if ((int)i == best || sound_stream < 0)
				sound_stream = (int)i;
			sound_streams[info.sounds] = (int)i;
			track_name(info.sound[info.sounds], one, info.sounds + 1);
			info.sounds++;
		} else if (is_text(is->codec_id) && info.texts < FILM_TRACKS) {
			text_streams[info.texts] = (int)i;
			track_name(info.text[info.texts], one, info.texts + 1);
			info.texts++;
		}
	}
	if (sound_stream >= 0) {
		in->streams[sound_stream]->discard = AVDISCARD_DEFAULT;
		// The two rates everything plays at. A file may say half of what comes out of its
		// decoder (HE-AAC), so what it says only tells which family it is of.
		info.rate = in->streams[sound_stream]->codecpar->sample_rate % 11025 ? 48000 : 44100;
	}
	*out = info;
	return FILM_FINE;
}

// ---------------------------------------------------------------------------
// packets
// ---------------------------------------------------------------------------

static void queue_empty(queue_t *queue) {
	while (queue->first) {
		node_t *node = queue->first;
		queue->first = node->next;
		av_packet_free(&node->packet);
		free(node);
	}
	queue->last = &queue->first;
	queue->bytes = queue->count = 0;
}

static void queue_put(queue_t *queue, AVPacket *packet) { // the packet is the queue's then
	node_t *node = calloc(1, sizeof(*node));
	if (!node) {
		av_packet_free(&packet);
		return;
	}
	node->packet = packet;
	node->turn = turn;
	*queue->last = node;
	queue->last = &node->next;
	queue->bytes += packet ? packet->size + 200 : 0;
	queue->count++;
}

// Waits for the next one. NULL when it is all over.
static node_t *queue_take(queue_t *queue) {
	pthread_mutex_lock(&lock);
	while (!over && !queue->first)
		pthread_cond_wait(&moved, &lock);
	node_t *node = over ? NULL : queue->first;
	if (node) {
		if (!(queue->first = node->next))
			queue->last = &queue->first;
		queue->bytes -= node->packet ? node->packet->size + 200 : 0;
		queue->count--;
		pthread_cond_broadcast(&moved);
	}
	pthread_mutex_unlock(&lock);
	return node;
}

static void node_free(node_t *node) {
	av_packet_free(&node->packet);
	free(node);
}

// Text as it is in the file: SubRip's with <i>, ASS with {\i1} and eight fields before it,
// that of MP4 with its length.
static void says_put(const AVPacket *packet, const AVStream *stream) {
	const char *at = (const char *)packet->data, *end = at + packet->size;
	enum AVCodecID id = stream->codecpar->codec_id;
	if (id == AV_CODEC_ID_MOV_TEXT) {
		if (packet->size < 2)
			return;
		int length = packet->data[0] << 8 | packet->data[1];
		at += 2;
		end = length < end - at ? at + length : end;
	}
	if (id == AV_CODEC_ID_ASS || id == AV_CODEC_ID_SSA)
		for (int commas = 0; at < end && commas < 8; at++)
			commas += *at == ',';
	says_t *one = &says[says_made % SAYS];
	one->from = film_time(packet->pts, stream);
	one->to = one->from + (packet->duration > 0 ? av_rescale_q(packet->duration, stream->time_base, AV_TIME_BASE_Q) : 5 * SECOND);
	size_t to = 0;
	for (; at < end && to < sizeof(one->text) - 1; at++) {
		if (*at == '<' || *at == '{') {
			const char *close = memchr(at, *at == '<' ? '>' : '}', (size_t)(end - at));
			if (close) {
				at = close;
				continue;
			}
		}
		if (*at == '\\' && at + 1 < end && (at[1] == 'N' || at[1] == 'n')) {
			one->text[to++] = '\n';
			at++;
		} else if (*at != '\r' && *at)
			one->text[to++] = *at;
	}
	while (to && (one->text[to - 1] == '\n' || one->text[to - 1] == ' '))
		to--;
	one->text[to] = '\0';
	says_made++;
}

const char *film_says(int64_t at) {
	static char now[300];
	now[0] = '\0';
	pthread_mutex_lock(&lock);
	for (unsigned i = 1; text_stream >= 0 && i <= says_made && i <= SAYS; i++) {
		const says_t *one = &says[(says_made - i) % SAYS];
		if (at >= one->from && at < one->to) {
			memcpy(now, one->text, sizeof(now));
			break;
		}
	}
	pthread_mutex_unlock(&lock);
	return now;
}

// ---------------------------------------------------------------------------
// the reader
// ---------------------------------------------------------------------------

// Of the two places around `to` where a picture stands by itself the nearer one, but past
// `from` when it has to be. By the file's own stamps; `to` when it keeps no list.
static int64_t key_near(AVStream *stream, int64_t to, int64_t from, int direction) {
	int before = av_index_search_timestamp(stream, to, AVSEEK_FLAG_BACKWARD), after = av_index_search_timestamp(stream, to, 0);
	const AVIndexEntry *b = before >= 0 ? avformat_index_get_entry(stream, before) : NULL, *a = after >= 0 ? avformat_index_get_entry(stream, after) : NULL;
	if (b && direction > 0 && b->timestamp <= from)
		b = NULL;
	if (a && direction < 0 && a->timestamp >= from)
		a = NULL;
	if (a && b)
		return a->timestamp - to < to - b->timestamp ? a->timestamp : b->timestamp;
	return a ? a->timestamp : b ? b->timestamp : to;
}

static void go(int64_t to, int64_t from, int direction) {
	AVStream *stream = in->streams[picture_stream];
	int64_t stamp = av_rescale_q(to + zero, AV_TIME_BASE_Q, stream->time_base), was = av_rescale_q(from + zero, AV_TIME_BASE_Q, stream->time_base);
	if (!avformat_index_get_entries_count(stream)) // a list that is only read when it is wanted
		av_seek_frame(in, picture_stream, stamp, AVSEEK_FLAG_BACKWARD);
	int64_t key = key_near(stream, stamp, was, direction);
	if (av_seek_frame(in, picture_stream, key, AVSEEK_FLAG_BACKWARD) < 0 && av_seek_frame(in, picture_stream, key, 0) < 0)
		av_seek_frame(in, picture_stream, stream->start_time != AV_NOPTS_VALUE ? stream->start_time : 0, AVSEEK_FLAG_BACKWARD);
}

static bool enough(void) {
	int bytes = pictures.bytes + sounds.bytes;
	return bytes > MOST_BYTES || (bytes > AHEAD_BYTES && pictures.count && (sound_stream < 0 || sounds.count));
}

static void *reader_main(void *unused) {
	(void)unused;
	AVPacket *packet = NULL;
	pthread_mutex_lock(&lock);
	while (!over) {
		if (jump) {
			int64_t to = goal, from = left_from;
			int direction = way;
			jump = false;
			for (unsigned i = 0; i < in->nb_streams; i++)
				in->streams[i]->discard = (int)i == picture_stream || (int)i == sound_stream || (int)i == text_stream ? AVDISCARD_DEFAULT : AVDISCARD_ALL;
			pthread_mutex_unlock(&lock);
			go(to, from, direction);
			pthread_mutex_lock(&lock);
			read_all = false;
			continue;
		}
		if (read_all || enough()) {
			pthread_cond_wait(&moved, &lock);
			continue;
		}
		pthread_mutex_unlock(&lock);
		if (!packet)
			packet = av_packet_alloc();
		int got = packet ? av_read_frame(in, packet) : AVERROR(ENOMEM);
		pthread_mutex_lock(&lock);
		if (jump || over) {
			if (packet)
				av_packet_unref(packet);
			continue;
		}
		if (got < 0) { // the end, or a file that breaks off
			read_all = true;
			if (begins == NOWHERE)
				begins = goal;
			queue_put(&pictures, NULL);
			queue_put(&sounds, NULL);
		} else if (packet->stream_index == picture_stream) {
			if (begins == NOWHERE) {
				int64_t time = film_time(packet->pts != AV_NOPTS_VALUE ? packet->pts : packet->dts, in->streams[picture_stream]);
				begins = time == NOWHERE ? goal : time;
			}
			queue_put(&pictures, packet);
			packet = NULL;
		} else if (packet->stream_index == sound_stream) {
			queue_put(&sounds, packet);
			packet = NULL;
		} else {
			if (packet->stream_index == text_stream)
				says_put(packet, in->streams[text_stream]);
			av_packet_unref(packet);
		}
		pthread_cond_broadcast(&moved);
	}
	pthread_mutex_unlock(&lock);
	av_packet_free(&packet);
	return NULL;
}

// ---------------------------------------------------------------------------
// the sound
// ---------------------------------------------------------------------------

static struct {
	AVCodecContext *codec;
	int stream;
	SwrContext *change;
	int rate, format, channels; // what `change` is made for
	int16_t *out;
	int64_t next; // when the next frame is heard; NOWHERE after a jump
	unsigned turn;
} ear;

// Puts it into the ring, waiting for room. False when there was a jump meanwhile.
static bool sound_put(const int16_t *frames, int count) {
	while (count > 0) {
		sonix_sound_wait(SONIX_SOUND_ROOM - (count < 1024 ? count : 1024), 100);
		pthread_mutex_lock(&lock);
		if (over || turn != ear.turn) {
			pthread_mutex_unlock(&lock);
			return false;
		}
		int put = sonix_sound(frames, count);
		pthread_mutex_unlock(&lock);
		frames += 2 * put;
		count -= put;
	}
	return true;
}

static bool sound_nothing(int64_t length) {
	static const int16_t nothing[2 * 1024];
	for (int64_t left = length * info.rate / SECOND; left > 0; left -= 1024)
		if (!sound_put(nothing, left < 1024 ? (int)left : 1024))
			return false;
	return true;
}

static void sound_mark(int64_t time) {
	pthread_mutex_lock(&lock);
	if (turn == ear.turn) {
		marks[marks_made % MARKS] = (mark_t){sonix_sound_given(), time};
		marks_made++;
	}
	pthread_mutex_unlock(&lock);
}

static bool sound_frame(const AVFrame *frame, int64_t from) {
	const int format = frame->format, channels = frame->ch_layout.nb_channels;
	if (!ear.change || ear.rate != frame->sample_rate || ear.format != format || ear.channels != channels) {
		AVChannelLayout two = AV_CHANNEL_LAYOUT_STEREO, is;
		if (frame->ch_layout.order == AV_CHANNEL_ORDER_UNSPEC)
			av_channel_layout_default(&is, channels);
		else
			is = frame->ch_layout;
		swr_free(&ear.change);
		if (swr_alloc_set_opts2(&ear.change, &two, AV_SAMPLE_FMT_S16, info.rate, &is, format, frame->sample_rate, 0, NULL) < 0 || swr_init(ear.change) < 0) {
			swr_free(&ear.change);
			return true;
		}
		ear.rate = frame->sample_rate;
		ear.format = format;
		ear.channels = channels;
	}
	uint8_t *out = (uint8_t *)ear.out;
	int count = swr_convert(ear.change, &out, SOUND_MOST, (const uint8_t *const *)frame->extended_data, frame->nb_samples);
	if (count <= 0)
		return true;
	int64_t time = film_time(frame->best_effort_timestamp, in->streams[ear.stream]);
	if (time == NOWHERE)
		time = ear.next == NOWHERE ? from : ear.next;
	int64_t length = (int64_t)count * SECOND / info.rate;
	if (time + length <= from) // of before the first picture
		return true;
	int skip = time < from ? (int)((from - time) * info.rate / SECOND) : 0;
	time += (int64_t)skip * SECOND / info.rate;
	if (ear.next == NOWHERE) {
		// What the clock begins with is the first picture, though the sound may come later.
		int64_t silent = time - from;
		sound_mark(silent > 0 && silent < 20 * SECOND ? from : time);
		if (silent > 0 && silent < 20 * SECOND && !sound_nothing(silent))
			return false;
	} else {
		int64_t gap = time - ear.next;
		if (gap > SECOND / 10 && gap < 20 * SECOND) {
			if (!sound_nothing(gap))
				return false;
		} else if (gap > SECOND / 10 || gap < -SECOND / 10)
			sound_mark(time);
		else
			time = ear.next; // stamps are rounded; the frames are what counts
	}
	ear.next = time + (int64_t)(count - skip) * SECOND / info.rate;
	return sound_put(ear.out + 2 * skip, count - skip);
}

static void *sound_main(void *unused) {
	(void)unused;
	AVFrame *frame = av_frame_alloc();
	ear.out = malloc(SOUND_MOST * 4);
	ear.stream = -1;
	ear.turn = ~0u;
	for (node_t *node; (node = queue_take(&sounds)); node_free(node)) {
		pthread_mutex_lock(&lock);
		bool old = node->turn != turn;
		int stream = sound_stream;
		while (!over && !old && begins == NOWHERE) {
			pthread_cond_wait(&moved, &lock);
			old = node->turn != turn;
		}
		int64_t from = begins;
		pthread_mutex_unlock(&lock);
		if (old || !frame || !ear.out)
			continue;
		if (ear.turn != node->turn) {
			ear.turn = node->turn;
			ear.next = NOWHERE;
			if (ear.stream != stream) {
				avcodec_free_context(&ear.codec);
				ear.codec = stream >= 0 ? codec_for(in->streams[stream]) : NULL;
				ear.stream = stream;
			} else if (ear.codec)
				avcodec_flush_buffers(ear.codec);
			swr_free(&ear.change);
		}
		bool wanted = ear.codec && avcodec_send_packet(ear.codec, node->packet) >= 0;
		while (wanted && avcodec_receive_frame(ear.codec, frame) >= 0) {
			wanted = sound_frame(frame, from);
			av_frame_unref(frame);
		}
		if (node->packet)
			continue;
		pthread_mutex_lock(&lock);
		if (node->turn == turn)
			sounds_end = true;
		pthread_cond_broadcast(&moved);
		pthread_mutex_unlock(&lock);
	}
	av_frame_free(&frame);
	avcodec_free_context(&ear.codec);
	swr_free(&ear.change);
	free(ear.out);
	return NULL;
}

// ---------------------------------------------------------------------------
// time
// ---------------------------------------------------------------------------

static int64_t time_now(void) { // the lock is held
	if (starting)
		return begins == NOWHERE ? goal : begins;
	if (by_wall)
		return wall_time + (runs ? sonix_now_us() - wall_at : 0);
	uint32_t heard = sonix_sound_heard();
	int64_t time = begins;
	for (uint32_t i = 1; i <= marks_made && i <= MARKS; i++) {
		const mark_t *mark = &marks[(marks_made - i) % MARKS];
		int32_t since = (int32_t)(heard - mark->at);
		if (since >= 0) {
			time = mark->time + (int64_t)since * SECOND / info.rate;
			break;
		}
	}
	if (sounds_end && (int32_t)(sonix_sound_given() - heard) <= 0) { // the picture may be longer
		by_wall = true;
		wall_time = time;
		wall_at = sonix_now_us();
	}
	return time;
}

int64_t film_at(void) {
	pthread_mutex_lock(&lock);
	int64_t time = time_now();
	pthread_mutex_unlock(&lock);
	return time;
}

bool film_waits(void) { return starting; }
bool film_runs(void) { return runs; }

void film_run(bool on) {
	pthread_mutex_lock(&lock);
	if (runs != on) {
		wall_time = by_wall ? time_now() : wall_time;
		wall_at = sonix_now_us();
		runs = on;
		if (!starting)
			sonix_sound_hold(!on);
	}
	pthread_mutex_unlock(&lock);
}

// ---------------------------------------------------------------------------
// the picture
// ---------------------------------------------------------------------------

static void ready_empty(void) {
	for (; ready_count; ready_count--, ready_first = (ready_first + 1) % READY)
		av_frame_free(&ready[ready_first].frame);
}

// Is there a picture that stands by itself, and is it time for it already?
static bool key_is_due(int64_t now, const AVStream *stream) {
	bool is = false;
	pthread_mutex_lock(&lock);
	for (const node_t *node = pictures.first; node && node->packet && !is; node = node->next) {
		const int64_t time = film_time(node->packet->pts != AV_NOPTS_VALUE ? node->packet->pts : node->packet->dts, stream);
		if (time != NOWHERE && time > now + SECOND / 4)
			break;
		is = node->packet->flags & AV_PKT_FLAG_KEY && time != NOWHERE;
	}
	pthread_mutex_unlock(&lock);
	return is;
}

// Are other pictures made from this one? Where that cannot be told they are.
static bool needed(const AVPacket *packet) {
	const AVCodecParameters *is = in->streams[picture_stream]->codecpar;
	const uint8_t *at = packet->data, *end = at + packet->size;
	if (is->codec_id == AV_CODEC_ID_H264 && is->extradata_size > 4 && is->extradata[0] == 1) { // each part has its length before it
		const int size = (is->extradata[4] & 3) + 1;
		while (end - at > size) {
			uint32_t length = 0;
			for (int i = 0; i < size; i++)
				length = length << 8 | *at++;
			if ((*at & 31) >= 1 && (*at & 31) <= 5)
				return *at & 0x60;
			if (length >= (uint32_t)(end - at))
				break;
			at += length;
		}
	} else if (is->codec_id == AV_CODEC_ID_H264 || is->codec_id == AV_CODEC_ID_MPEG4) // or a mark
		for (; end - at > 4; at++)
			if (!at[0] && !at[1] && at[2] == 1) {
				if (is->codec_id == AV_CODEC_ID_MPEG4 && at[3] == 0xb6)
					return at[4] >> 6 != 2;
				if (is->codec_id == AV_CODEC_ID_H264 && (at[3] & 31) >= 1 && (at[3] & 31) <= 5)
					return at[3] & 0x60;
			}
	return true;
}

// What to give up, by how long there is still until the picture that comes next: that is
// how much is left of those kept ready. Little by little while it runs out, so that it
// lasts to the end of what is too much, and back when there is more of it again:
//
//   1  no smoothing between blocks in pictures no other is made from
//   2  every other one of those is left out
//   3  all of them are
//   4  no smoothing at all; what comes of that stays until the next key picture
//   5  far behind: all up to that one, if it is near. There may be ten seconds to it:
//      rather goes on behind the sound then, and catches up as it can.
//
// After a jump there is nothing ready yet, and nothing wrong with that: it `fills`, and
// as long as it does not come too late the first of these is enough.
static bool fills;

static int hurry(int64_t now, int64_t lead, bool key, const AVStream *stream) {
	static const int LEFT[] = {500, 300, 120, 20}; // thousandths of a second, or of all there may be
	const int64_t second = picture_gap * ready_most < SECOND ? picture_gap * ready_most : SECOND, some = second * 15 / 100;
	int level = work.level;
	if (level == 5) {
		if (!key)
			return level;
		level = 4;
	}
	if (lead < -SECOND && key_is_due(now, stream))
		return 5;
	fills = fills && lead < second * LEFT[0] / 1000;
	while (level < (fills && lead > 0 ? 1 : 4) && lead < second * LEFT[level] / 1000)
		level++;
	while (level && lead > second * LEFT[level - 1] / 1000 + some)
		level--;
	return level;
}

static void picture_discard(int level, bool out) {
	work.level = level;
	work.worst = level > work.worst ? level : work.worst;
	picture_codec->skip_loop_filter = level >= 4 ? AVDISCARD_ALL : level ? AVDISCARD_NONREF : AVDISCARD_DEFAULT;
	picture_codec->skip_frame = level == 5 ? AVDISCARD_NONKEY : out ? AVDISCARD_NONREF : AVDISCARD_DEFAULT;
}

static void *picture_main(void *unused) {
	(void)unused;
	setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), getpriority(PRIO_PROCESS, 0) + 4); // behind the sound
	AVStream *stream = in->streams[picture_stream];
	AVFrame *frame = av_frame_alloc();
	unsigned mine = ~0u;
	bool odd = false;
	for (node_t *node; (node = queue_take(&pictures)); node_free(node)) {
		pthread_mutex_lock(&lock);
		bool old = node->turn != turn || !frame, waits = starting;
		int64_t now = time_now();
		pthread_mutex_unlock(&lock);
		if (old)
			continue;
		if (mine != node->turn) {
			mine = node->turn;
			avcodec_flush_buffers(picture_codec);
			picture_discard(0, false);
			fills = true;
		} else if (node->packet) {
			int64_t time = film_time(node->packet->pts != AV_NOPTS_VALUE ? node->packet->pts : node->packet->dts, stream);
			if (time != NOWHERE && !waits) {
				const int level = hurry(now, time - now, node->packet->flags & AV_PKT_FLAG_KEY, stream);
				const bool may = level >= 2 && !needed(node->packet), out = may && (level > 2 || (odd = !odd));
				work.left_out += out || (level == 5 && !(node->packet->flags & AV_PKT_FLAG_KEY));
				picture_discard(level, out);
			}
		}
		if (avcodec_send_packet(picture_codec, node->packet) < 0 && node->packet)
			continue; // broken: the next one may do
		while (avcodec_receive_frame(picture_codec, frame) >= 0) {
			work.decoded++;
			pthread_mutex_lock(&lock);
			while (!over && node->turn == turn && ready_count == ready_most)
				pthread_cond_wait(&moved, &lock);
			if (!over && node->turn == turn) {
				int64_t time = film_time(frame->best_effort_timestamp, stream);
				AVFrame *copy = av_frame_alloc();
				if (copy) {
					int last = (ready_first + ready_count - 1 + READY) % READY;
					av_frame_move_ref(copy, frame);
					ready[(ready_first + ready_count) % READY].frame = copy;
					ready[(ready_first + ready_count) % READY].time = time != NOWHERE ? time : ready_count ? ready[last].time + 40000 : time_now();
					ready_count++;
				}
			}
			pthread_mutex_unlock(&lock);
			av_frame_unref(frame);
		}
		if (node->packet)
			continue;
		pthread_mutex_lock(&lock);
		if (node->turn == turn)
			pictures_end = true;
		pthread_mutex_unlock(&lock);
	}
	av_frame_free(&frame);
	return NULL;
}

const AVFrame *film_picture(int64_t *wait) {
	static AVFrame *shown;
	static unsigned shown_turn; // the first picture after a jump is seen at once
	static int64_t shown_when;
	AVFrame *due = NULL;
	int64_t behind = 0;
	pthread_mutex_lock(&lock);
	*wait = SECOND / 100;
	if (starting && begins != NOWHERE && (ready_count || pictures_end)) {
		// The sound waits for the first picture, and that for some sound to go with it.
		bool heard = sound_stream < 0 || sounds_end || sonix_sound_waiting() > info.rate / 5;
		if (ready_count && shown_turn != turn) {
			shown_turn = turn;
			due = ready[ready_first].frame;
			ready_first = (ready_first + 1) % READY;
			ready_count--;
			work.jumps++;
		}
		if (heard) {
			starting = false;
			by_wall = sound_stream < 0;
			wall_time = begins;
			wall_at = sonix_now_us();
			sonix_sound_hold(!runs);
		}
	} else if (!starting) {
		int64_t now = time_now();
		while (ready_count && ready[ready_first].time <= now + EARLY) {
			if (due) {
				av_frame_free(&due);
				work.late++;
			}
			due = ready[ready_first].frame;
			behind = now - ready[ready_first].time;
			ready_first = (ready_first + 1) % READY;
			ready_count--;
		}
		if (ready_count)
			*wait = ready[ready_first].time - now - EARLY;
		if (!runs)
			*wait = SECOND;
	}
	if (due)
		pthread_cond_broadcast(&moved);
	pthread_mutex_unlock(&lock);
	if (!due)
		return NULL;
	// Far behind, the time is for decoding: to draw a few of them shows that it goes on.
	const int64_t clock = sonix_now_us();
	if (behind > SECOND / 10 && clock - shown_when < SECOND / 4) {
		av_frame_free(&due);
		work.late++;
		return NULL;
	}
	shown_when = clock;
	av_frame_free(&shown);
	return shown = due;
}

bool film_over(void) {
	pthread_mutex_lock(&lock);
	bool is = !starting && pictures_end && !ready_count && (sound_stream < 0 || (sounds_end && by_wall));
	pthread_mutex_unlock(&lock);
	return is;
}

film_work_t film_work(void) { return work; }

// ---------------------------------------------------------------------------
// from outside
// ---------------------------------------------------------------------------

static void go_locked(int64_t to, int64_t from, int direction) {
	const int64_t last = info.length ? info.length - SECOND : INT64_MAX;
	turn++;
	jump = true;
	goal = to > last ? last : to;
	goal = goal < 0 ? 0 : goal;
	left_from = from;
	way = direction;
	begins = NOWHERE;
	starting = true;
	pictures_end = sounds_end = by_wall = false;
	marks_made = 0;
	says_made = 0;
	queue_empty(&pictures);
	queue_empty(&sounds);
	ready_empty();
	sonix_sound_hold(true);
	sonix_sound_drop();
	pthread_cond_broadcast(&moved);
}

void film_go(int64_t to, int direction) {
	pthread_mutex_lock(&lock);
	go_locked(to, time_now(), direction);
	pthread_mutex_unlock(&lock);
}

int film_sound(void) {
	for (int i = 0; i < info.sounds; i++)
		if (sound_streams[i] == sound_stream)
			return i;
	return -1;
}

void film_set_sound(int track) {
	if (track < 0 || track >= info.sounds || track == film_sound())
		return;
	pthread_mutex_lock(&lock);
	sound_stream = sound_streams[track];
	go_locked(time_now(), 0, 0);
	pthread_mutex_unlock(&lock);
}

int film_text(void) {
	for (int i = 0; i < info.texts; i++)
		if (text_streams[i] == text_stream)
			return i;
	return -1;
}

void film_set_text(int track) {
	if (track >= info.texts || track == film_text())
		return;
	pthread_mutex_lock(&lock);
	text_stream = track < 0 ? -1 : text_streams[track];
	if (track >= 0 && threads_run) // those of now have gone by already
		go_locked(time_now(), 0, 0);
	pthread_mutex_unlock(&lock);
}

// In bytes, those the decoder adds around it as well.
static int picture_takes(void) { return (info.width + 32) * (info.height + 32) * 3 / 2; }

static int64_t memory_left(void) { // 0: it cannot be told
	char line[100];
	long left = 0;
	FILE *file = fopen("/proc/meminfo", "re");
	while (file && fgets(line, sizeof(line), file) && sscanf(line, "MemAvailable: %ld", &left) != 1)
		;
	if (file)
		fclose(file);
	return (int64_t)left * 1024;
}

// The decoder has its own, up to eight of them usually; and the file is read ahead.
#define BESIDES(one) ((int64_t)8 * (one) + 6 * 1024 * 1024)

bool film_fits(void) {
	const int64_t left = memory_left();
	return !left || left > BESIDES(picture_takes()) + (int64_t)READY_LEAST * picture_takes();
}

void film_rate(int rate) { info.rate = info.rate ? rate : 0; }

void film_start(int64_t from) {
	const int64_t one = picture_takes(), left = memory_left(), spare = left ? left - BESIDES(one) : READY_BYTES;
	const int64_t most = (spare < READY_BYTES ? spare : READY_BYTES) / one;
	ready_most = most < READY_LEAST ? READY_LEAST : most > READY ? READY : (int)most;
	work = (film_work_t){.kept = ready_most};
	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, STACK);
	pictures.last = &pictures.first;
	sounds.last = &sounds.first;
	pthread_mutex_lock(&lock);
	over = false;
	go_locked(from, 0, 0);
	pthread_mutex_unlock(&lock);
	void *(*const mains[3])(void *) = {reader_main, picture_main, sound_main};
	for (threads_run = 0; threads_run < 3; threads_run++)
		if (pthread_create(&threads[threads_run], &attr, mains[threads_run], NULL))
			break;
	pthread_attr_destroy(&attr);
}

void film_close(void) {
	pthread_mutex_lock(&lock);
	over = true;
	pthread_cond_broadcast(&moved);
	pthread_mutex_unlock(&lock);
	while (threads_run)
		pthread_join(threads[--threads_run], NULL);
	queue_empty(&pictures);
	queue_empty(&sounds);
	ready_empty();
	avcodec_free_context(&picture_codec);
	avformat_close_input(&in);
	picture_stream = sound_stream = text_stream = -1;
}

const AVFrame *film_glimpse(int64_t from) {
	static AVFrame *frame;
	AVPacket *packet = av_packet_alloc();
	av_frame_free(&frame);
	frame = av_frame_alloc();
	bool found = false, end = false;
	if (sound_stream >= 0)
		in->streams[sound_stream]->discard = AVDISCARD_ALL;
	picture_codec->skip_loop_filter = AVDISCARD_ALL;
	picture_codec->skip_frame = AVDISCARD_NONKEY;
	avcodec_flush_buffers(picture_codec);
	go(from, 0, 0);
	for (int i = 0; packet && frame && !found && !end && i < 600; i++) {
		end = av_read_frame(in, packet) < 0;
		if (end || packet->stream_index == picture_stream) {
			avcodec_send_packet(picture_codec, end ? NULL : packet);
			found = avcodec_receive_frame(picture_codec, frame) >= 0;
			if (!found && !end && packet->flags & AV_PKT_FLAG_KEY) { // that is the one: let it out
				avcodec_send_packet(picture_codec, NULL);
				found = avcodec_receive_frame(picture_codec, frame) >= 0;
				avcodec_flush_buffers(picture_codec);
			}
		}
		av_packet_unref(packet);
	}
	av_packet_free(&packet);
	return found ? frame : NULL;
}
