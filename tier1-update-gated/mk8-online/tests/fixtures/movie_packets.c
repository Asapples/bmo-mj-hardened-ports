#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define AVERROR(n) (-(n))
#define AV_NOPTS_VALUE INT64_MIN
typedef struct { int stream_index, size; int64_t dts; } AVPacket;
typedef struct { int codec_type; } CodecParameters;
typedef struct { CodecParameters *codecpar; int time_base; } Stream;
typedef struct { const char *name; } InputFormat;
typedef struct { int nb_streams; Stream *streams[2]; InputFormat *iformat; } AVFormatContext;

static AVPacket input[180];
static int size, cursor, live;
static AVPacket *av_packet_alloc(void) { ++live; return calloc(1, sizeof(AVPacket)); }
static void av_packet_free(AVPacket **p) { assert(*p); free(*p); *p = NULL; --live; }
static void av_packet_move_ref(AVPacket *out, AVPacket *p) { *out = *p; }
static int av_read_frame(AVFormatContext *fmt, AVPacket *out) {
    (void)fmt;
    if (cursor == size) return -1;
    *out = input[cursor++];
    return 0;
}
static int av_compare_ts(int64_t a, int abase, int64_t b, int bbase) {
    return (a * bbase > b * abase) - (a * bbase < b * abase);
}
static void avformat_close_input(AVFormatContext **fmt) { *fmt = NULL; }
#include "services/movie_packets.inc"

int main(void) {
    CodecParameters audio = {1}, video = {0};
    Stream a = {&audio, 48000}, v = {&video, 30};
    InputFormat mp4 = {"mov,mp4"};
    AVFormatContext fmt = {2, {&a, &v}, &mp4};
    Mk8MoviePackets q = {0};
    AVPacket out;
    for (int i = 0; i < 3; ++i) {
        input[i] = (AVPacket){0, 8, i * 1600};
        input[i + 3] = (AVPacket){1, 8, i};
    }
    size = 6;
    for (int i = 0; i < size; ++i) {
        assert(!mk8_read_movie_packet(&fmt, 3, &out, &q));
        assert(out.stream_index == i % 2);
        assert(out.dts == (i / 2) * (i % 2 ? 1 : 1600));
    }
    assert(mk8_read_movie_packet(&fmt, 3, &out, &q) < 0 && !live);
    mk8_clear_movie_packets(&q);

    // A single selected track reads directly. Unknown timestamps retain file order.
    cursor = 0;
    assert(!mk8_read_movie_packet(&fmt, 1, &out, &q) && cursor == 1 && !live);
    input[1].dts = AV_NOPTS_VALUE;
    assert(!mk8_read_movie_packet(&fmt, 3, &out, &q) && out.dts == AV_NOPTS_VALUE);
    assert(live > 0);
    mk8_clear_movie_packets(&q);
    assert(!live && !q.count && !q.bytes && !q.read_error);

    // A long single-track tail reaches the look-ahead limit and still drains in order.
    for (int packet_size = 1; packet_size <= 1024 * 1024; packet_size *= 1024) {
        size = 180; cursor = 0;
        for (int i = 0; i < size; ++i) input[i] = (AVPacket){0, packet_size, i};
        for (int i = 0; i < size; ++i) {
            assert(!mk8_read_movie_packet(&fmt, 3, &out, &q) && out.dts == i);
            assert(q.count < 128 && q.bytes < 4 * 1024 * 1024);
        }
        mk8_clear_movie_packets(&q);
    }
    cursor = 0;
    assert(!mk8_read_movie_packet(&fmt, 3, &out, &q) && live > 0);
    AVFormatContext *open = &fmt;
    mk8_close_movie_input(&open, &q);
    assert(!open && !live);
    return 0;
}
