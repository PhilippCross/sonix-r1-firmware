// What one second of a film costs: film_speed FILM [pictures=200] [skip] [side]. Decodes
// that many pictures and draws them, without a player; prints microseconds a picture for
// each. `skip`: 1 no smoothing for pictures no other is made from, 2 none at all.
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/time.h>
#include <stdio.h>
#include <stdlib.h>

#include "plugins/video/paint.h"

static sonix_look_t look = {.width = 480, .height = 800};
const sonix_look_t *sonix_look(void) { return &look; }
bool sonix_write(const char *path, const void *data, size_t size) { return path && data && size; }
static int64_t now(void) { return av_gettime_relative(); }

int main(int argc, char **argv) {
	AVFormatContext *in = NULL;
	const int most = argc > 2 ? atoi(argv[2]) : 200, skip = argc > 3 ? atoi(argv[3]) : 0, side = argc > 4 ? atoi(argv[4]) : 1;
	if (avformat_open_input(&in, argv[1], NULL, NULL) < 0 || avformat_find_stream_info(in, NULL) < 0)
		return 1;
	int which = av_find_best_stream(in, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0);
	const AVCodec *codec = avcodec_find_decoder(in->streams[which]->codecpar->codec_id);
	AVCodecContext *made = avcodec_alloc_context3(codec);
	avcodec_parameters_to_context(made, in->streams[which]->codecpar);
	made->thread_count = 1;
	made->flags2 |= AV_CODEC_FLAG2_FAST;
	made->skip_loop_filter = skip > 1 ? AVDISCARD_ALL : skip ? AVDISCARD_NONREF : AVDISCARD_DEFAULT;
	avcodec_open2(made, codec, NULL);
	AVPacket *packet = av_packet_alloc();
	AVFrame *frame = av_frame_alloc();
	uint16_t *panel = calloc(480 * 800, 2);
	sonix_surface_t on = {panel, 480, 800, 1, 480};
	paint_place_t box = side ? (paint_place_t){0, 0, 800, 480} : (paint_place_t){0, 0, 480, 500}, place;
	int64_t decode = 0, paint = 0;
	int count = 0;
	while (count < most && av_read_frame(in, packet) >= 0) {
		if (packet->stream_index == which) {
			int64_t t = now();
			avcodec_send_packet(made, packet);
			int got = avcodec_receive_frame(made, frame);
			decode += now() - t;
			if (got >= 0) {
				if (!count++)
					paint_aim(frame, frame->width, side, false, box, &place);
				t = now();
				paint_picture(&on, frame);
				paint += now() - t;
			}
		}
		av_packet_unref(packet);
	}
	printf("%d pictures of %dx%d: decoding %.0f us, drawing %.0f us\n", count, made->width, made->height, (double)decode / count, (double)paint / count);
	return 0;
}
