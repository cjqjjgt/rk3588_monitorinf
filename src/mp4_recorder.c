#include "mp4_recorder.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

struct MP4Recorder {
    AVFormatContext *fmt_ctx;
    AVStream *video_stream;
};

MP4Recorder *mp4_recorder_create(const char *filename, int width, int height, int fps,
                                 const uint8_t *extradata, size_t extradata_size, int codec_id) {
    MP4Recorder *rec = calloc(1, sizeof(MP4Recorder));
    if (!rec) return NULL;

    avformat_alloc_output_context2(&rec->fmt_ctx, NULL, "mp4", filename);
    if (!rec->fmt_ctx) { free(rec); return NULL; }

    rec->video_stream = avformat_new_stream(rec->fmt_ctx, NULL);
    if (!rec->video_stream) { avformat_free_context(rec->fmt_ctx); free(rec); return NULL; }

    AVCodecParameters *par = rec->video_stream->codecpar;
    par->codec_type = AVMEDIA_TYPE_VIDEO;
    par->codec_id = codec_id;
    par->width = width;
    par->height = height;
    if (extradata && extradata_size > 0) {
        par->extradata = av_mallocz(extradata_size + AV_INPUT_BUFFER_PADDING_SIZE);
        memcpy(par->extradata, extradata, extradata_size);
        par->extradata_size = extradata_size;
    }

    // 设置时间基准为 1/fps 秒
    rec->video_stream->time_base = (AVRational){1, fps};

    if (avio_open(&rec->fmt_ctx->pb, filename, AVIO_FLAG_WRITE) < 0) {
        avformat_free_context(rec->fmt_ctx); free(rec); return NULL;
    }
    if (avformat_write_header(rec->fmt_ctx, NULL) < 0) {
        avio_close(rec->fmt_ctx->pb); avformat_free_context(rec->fmt_ctx); free(rec); return NULL;
    }
    return rec;
}

int mp4_recorder_write_packet(MP4Recorder *rec, const uint8_t *data, size_t size, int64_t pts) {
    if (!rec || !rec->fmt_ctx) return -1;
    AVPacket pkt = {0};
    pkt.data = (uint8_t*)data;
    pkt.size = size;
    pkt.stream_index = rec->video_stream->index;
    pkt.pts = pts;
    pkt.dts = pts;
    pkt.duration = 1;   // 一帧时长，配合 time_base = 1/fps
    return av_interleaved_write_frame(rec->fmt_ctx, &pkt);
}

void mp4_recorder_close(MP4Recorder *rec) {
    if (rec) {
        if (rec->fmt_ctx) {
            av_write_trailer(rec->fmt_ctx);
            avio_closep(&rec->fmt_ctx->pb);
            avformat_free_context(rec->fmt_ctx);
        }
        free(rec);
    }
}