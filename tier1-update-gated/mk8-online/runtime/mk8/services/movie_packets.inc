// The credits MP4s store about a second of AAC followed by a second of video.
// Feed the decoder the earlier of the two track heads so neither output has to
// drain a whole chunk before the other gets its next packet.
typedef struct {
    AVPacket *packets[128];
    size_t count, bytes;
    int read_error;
} Mk8MoviePackets;

static void mk8_clear_movie_packets(Mk8MoviePackets *q) {
    for (size_t i = 0; i < q->count; ++i) av_packet_free(&q->packets[i]);
    q->count = q->bytes = 0;
    q->read_error = 0;
}

static void mk8_close_movie_input(AVFormatContext **fmt, Mk8MoviePackets *q) {
    mk8_clear_movie_packets(q);
    avformat_close_input(fmt);
}

static int mk8_read_movie_packet(AVFormatContext *fmt, uint64_t selected, AVPacket *out, Mk8MoviePackets *q) {
    if (fmt->nb_streams != 2 || selected != 3 || !strstr(fmt->iformat->name, "mp4") ||
        fmt->streams[0]->codecpar->codec_type == fmt->streams[1]->codecpar->codec_type)
        return av_read_frame(fmt, out);

    int head[2] = {-1, -1};
    for (size_t i = 0; head[0] < 0 || head[1] < 0; ++i) {
        if (i == q->count) {
            // Bound read-ahead for widely separated tracks or a long single-track tail.
            if (q->read_error || q->count == sizeof q->packets / sizeof q->packets[0] ||
                q->bytes >= 4 * 1024 * 1024) break;
            AVPacket *p = av_packet_alloc();
            if (!p) { q->read_error = AVERROR(ENOMEM); break; }
            int result = av_read_frame(fmt, p);
            if (result < 0) {
                av_packet_free(&p);
                q->read_error = result;
                break;
            }
            q->packets[q->count++] = p;
            q->bytes += (size_t)p->size;
        }
        int track = q->packets[i]->stream_index;
        if (head[track] < 0) head[track] = (int)i;
    }
    if (!q->count) return q->read_error;

    int first = 0;
    if (head[0] >= 0 && head[1] >= 0) {
        const AVPacket *a = q->packets[head[0]], *b = q->packets[head[1]];
        if (a->dts != AV_NOPTS_VALUE && b->dts != AV_NOPTS_VALUE) {
            int order = av_compare_ts(a->dts, fmt->streams[0]->time_base, b->dts, fmt->streams[1]->time_base);
            if (order) first = head[order < 0 ? 0 : 1];
        }
    }
    q->bytes -= (size_t)q->packets[first]->size;
    av_packet_move_ref(out, q->packets[first]);
    av_packet_free(&q->packets[first]);
    --q->count;
    memmove(q->packets + first, q->packets + first + 1, (q->count - first) * sizeof q->packets[0]);
    return 0;
}
