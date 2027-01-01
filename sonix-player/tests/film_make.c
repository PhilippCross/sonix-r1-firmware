// Films to try the video plugin with, made here and now by the system's ffmpeg:
//
//   film_make OUT.mp4 [seconds=30] [w=480] [h=272] [fps=24] [codec=libx264] [sound=aac]
//             [rate=44100] [gop=250] [kbit=700] [b=2] [late=0] [sounds=1] [subs=0] [format=psp] [title=...]
//
// Every picture has its number on it in black and white squares; at every whole second it
// is white and there is a short beep. So whoever looks and listens can tell to the
// picture whether both go together (tests/film_probe.c). `late`: milliseconds the sound
// begins after the picture.
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int argc_;
static char **argv_;
static const char *said(const char *name, const char *fallback) {
	size_t length = strlen(name);
	for (int i = 2; i < argc_; i++)
		if (!strncmp(argv_[i], name, length) && argv_[i][length] == '=')
			return argv_[i] + length + 1;
	return fallback;
}
static int number(const char *name, int fallback) { return said(name, NULL) ? atoi(said(name, NULL)) : fallback; }

#define NEED(what) \
	do { \
		if (!(what)) { \
			fprintf(stderr, "film_make: %s\n", #what); \
			return 1; \
		} \
	} while (0)

static void out(AVFormatContext *to, AVCodecContext *codec, AVStream *stream, AVFrame *frame) {
	AVPacket *packet = av_packet_alloc();
	avcodec_send_frame(codec, frame);
	while (avcodec_receive_packet(codec, packet) >= 0) {
		av_packet_rescale_ts(packet, codec->time_base, stream->time_base);
		packet->stream_index = stream->index;
		av_interleaved_write_frame(to, packet);
	}
	av_packet_free(&packet);
}

static void paint(AVFrame *frame, int n, int fps) {
	const int w = frame->width, h = frame->height;
	const int flash = n % fps == 0;
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++) {
			// Something for a coder to do: a slow plasma and a disc that goes round.
			double cx = w / 2 + w / 3 * cos(n * 0.05), cy = h / 2 + h / 3 * sin(n * 0.05), d = hypot(x - cx, y - cy);
			int v = flash ? 235 : 90 + (int)(40 * sin((x + n) * 0.05) + 30 * sin((y - 2 * n) * 0.07)) + ((x ^ y) & 7);
			frame->data[0][y * frame->linesize[0] + x] = (uint8_t)(!flash && d < h / 8 ? 200 : v);
		}
	for (int y = 0; y < h / 2; y++)
		for (int x = 0; x < w / 2; x++) {
			frame->data[1][y * frame->linesize[1] + x] = (uint8_t)(flash ? 128 : 128 + 50 * sin(x * 0.03 + n * 0.02));
			frame->data[2][y * frame->linesize[2] + x] = (uint8_t)(flash ? 128 : 128 + 50 * cos(y * 0.05));
		}
	const int box = w / 20; // sixteen squares from the left, where the buttons do not cover them
	for (int bit = 0; bit < 16; bit++)
		for (int y = h * 3 / 10 - box / 2; y < h * 3 / 10 + box / 2; y++)
			memset(frame->data[0] + y * frame->linesize[0] + 2 * box + bit * box, n >> bit & 1 ? 235 : 16, (size_t)box);
}

int main(int argc, char **argv) {
	argc_ = argc, argv_ = argv;
	NEED(argc > 1);
	const int seconds = number("seconds", 30), w = number("w", 480), h = number("h", 272), fps = number("fps", 24), rate = number("rate", 44100), late = number("late", 0), sounds = number("sounds", 1);
	av_log_set_level(AV_LOG_ERROR);
	AVFormatContext *to = NULL;
	NEED(avformat_alloc_output_context2(&to, NULL, said("format", NULL), argv[1]) >= 0);
	const AVCodec *vc = avcodec_find_encoder_by_name(said("codec", "libx264")), *ac = avcodec_find_encoder_by_name(said("sound", "aac"));
	NEED(vc);
	AVCodecContext *v = avcodec_alloc_context3(vc), *a[4] = {0};
	AVStream *vs = avformat_new_stream(to, NULL), *as[4] = {0}, *ts = NULL;
	v->width = w, v->height = h, v->pix_fmt = !strcmp(vc->name, "mjpeg") ? AV_PIX_FMT_YUVJ420P : AV_PIX_FMT_YUV420P;
	v->time_base = (AVRational){1, fps}, v->framerate = (AVRational){fps, 1};
	v->gop_size = number("gop", 250), v->max_b_frames = strcmp(vc->name, "mjpeg") ? number("b", 2) : 0;
	v->bit_rate = number("kbit", 700) * 1000;
	av_opt_set(v->priv_data, "preset", "fast", 0);
	av_opt_set(v->priv_data, "profile", said("profile", "main"), 0);
	if (to->oformat->flags & AVFMT_GLOBALHEADER)
		v->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
	NEED(avcodec_open2(v, vc, NULL) >= 0);
	avcodec_parameters_from_context(vs->codecpar, v);
	vs->time_base = v->time_base, vs->avg_frame_rate = v->framerate;
	for (int i = 0; i < sounds && ac; i++) {
		a[i] = avcodec_alloc_context3(ac);
		as[i] = avformat_new_stream(to, NULL);
		a[i]->sample_rate = rate, a[i]->bit_rate = 128000, a[i]->time_base = (AVRational){1, rate};
		const enum AVSampleFormat *formats = NULL;
		avcodec_get_supported_config(a[i], ac, AV_CODEC_CONFIG_SAMPLE_FORMAT, 0, (const void **)&formats, NULL);
		a[i]->sample_fmt = formats ? formats[0] : AV_SAMPLE_FMT_FLTP;
		av_channel_layout_default(&a[i]->ch_layout, 2);
		if (to->oformat->flags & AVFMT_GLOBALHEADER)
			a[i]->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
		NEED(avcodec_open2(a[i], ac, NULL) >= 0);
		avcodec_parameters_from_context(as[i]->codecpar, a[i]);
		as[i]->time_base = a[i]->time_base;
		av_dict_set(&as[i]->metadata, "language", i ? "eng" : "rus", 0);
	}
	if (number("subs", 0)) {
		ts = avformat_new_stream(to, NULL);
		ts->codecpar->codec_type = AVMEDIA_TYPE_SUBTITLE, ts->codecpar->codec_id = AV_CODEC_ID_SUBRIP;
		ts->time_base = (AVRational){1, 1000};
		av_dict_set(&ts->metadata, "language", "rus", 0);
	}
	av_dict_set(&to->metadata, "title", said("title", ""), 0);
	NEED(avio_open(&to->pb, argv[1], AVIO_FLAG_WRITE) >= 0 && avformat_write_header(to, NULL) >= 0);
	AVFrame *picture = av_frame_alloc(), *sound = av_frame_alloc();
	picture->width = w, picture->height = h, picture->format = v->pix_fmt;
	NEED(av_frame_get_buffer(picture, 0) >= 0);
	if (v->pix_fmt == AV_PIX_FMT_YUVJ420P)
		picture->color_range = AVCOL_RANGE_JPEG;
	long long heard = 0;
	for (int n = 0; n < seconds * fps; n++) {
		av_frame_make_writable(picture);
		paint(picture, n, fps);
		picture->pts = n;
		out(to, v, vs, picture);
		if (ts && n % (2 * fps) == 0) {
			AVPacket *packet = av_packet_alloc();
			char text[80];
			int length = snprintf(text, sizeof(text), "<i>Секунда %d</i>\nи ещё строка", n / fps);
			av_new_packet(packet, length);
			memcpy(packet->data, text, (size_t)length);
			packet->pts = packet->dts = n * 1000LL / fps, packet->duration = 1500, packet->stream_index = ts->index;
			av_packet_rescale_ts(packet, (AVRational){1, 1000}, ts->time_base);
			av_interleaved_write_frame(to, packet);
			av_packet_free(&packet);
		}
		while (ac && sounds && heard < (long long)(n + 1) * rate / fps) {
			for (int i = 0; i < sounds; i++) {
				av_frame_unref(sound);
				sound->format = a[i]->sample_fmt, sound->sample_rate = rate, sound->nb_samples = a[i]->frame_size ? a[i]->frame_size : 1024;
				av_channel_layout_copy(&sound->ch_layout, &a[i]->ch_layout);
				av_frame_get_buffer(sound, 0);
				for (int k = 0; k < sound->nb_samples; k++) {
					long long at = heard + k;
					int in = (int)(at % rate);
					double x = at >= (long long)late * rate / 1000 && in < rate / 20 ? 0.6 * sin(in * 6.2831853 * (i ? 500 : 1000) / rate) : 0;
					for (int c = 0; c < 2; c++)
						if (a[i]->sample_fmt == AV_SAMPLE_FMT_FLTP)
							((float *)sound->data[c])[k] = (float)x;
						else if (a[i]->sample_fmt == AV_SAMPLE_FMT_S16P)
							((int16_t *)sound->data[c])[k] = (int16_t)(32767 * x);
						else
							((int16_t *)sound->data[0])[2 * k + c] = (int16_t)(32767 * x);
				}
				sound->pts = heard;
				if (heard + sound->nb_samples > (long long)late * rate / 1000)
					out(to, a[i], as[i], sound);
			}
			heard += sound->nb_samples;
		}
	}
	out(to, v, vs, NULL);
	for (int i = 0; i < sounds && ac; i++)
		out(to, a[i], as[i], NULL);
	av_write_trailer(to);
	avio_closep(&to->pb);
	return 0;
}
