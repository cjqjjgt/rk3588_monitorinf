#ifndef FFMPEG_GETFRAME_H
#define FFMPEG_GETFRAME_H

#include <libavformat/avformat.h>

typedef struct {
    int ret;
    char url[256];
    AVFormatContext *inFmtCtx;
    int videoIndex;
    AVPacket *av_packet;
    int codec_id;
    int is_v4l2;
} FFmpegContext;

FFmpegContext *ffmpeg_context_create(const char *url);
void ffmpeg_context_destroy(FFmpegContext *ctx);
int ffmpeg_init(FFmpegContext *ctx);
AVPacket *ffmpeg_get_packet(FFmpegContext *ctx);
void ffmpeg_packet_unref(FFmpegContext *ctx);
int ffmpeg_get_codec_id(const FFmpegContext *ctx);

#endif