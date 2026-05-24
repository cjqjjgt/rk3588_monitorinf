#include "ffmpeg_getframe.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <libavdevice/avdevice.h>

FFmpegContext *ffmpeg_context_create(const char *url) {
    FFmpegContext *ctx = (FFmpegContext*)malloc(sizeof(FFmpegContext));
    if (!ctx) return NULL;
    ctx->ret = -1;
    strncpy(ctx->url, url, sizeof(ctx->url) - 1);
    ctx->url[sizeof(ctx->url) - 1] = '\0';
    ctx->inFmtCtx = NULL;
    ctx->videoIndex = -1;
    ctx->av_packet = NULL;
    ctx->codec_id = AV_CODEC_ID_NONE;
    ctx->is_v4l2 = (strncmp(url, "/dev/", 5) == 0);
    return ctx;
}

void ffmpeg_context_destroy(FFmpegContext *ctx) {
    if (!ctx) return;
    if (ctx->av_packet) av_packet_free(&ctx->av_packet);
    if (ctx->inFmtCtx) avformat_close_input(&ctx->inFmtCtx);
    free(ctx);
}

int ffmpeg_init(FFmpegContext *ctx) {
    AVDictionary *options = NULL;
    const AVInputFormat *inFmt = NULL;

    if (ctx->is_v4l2) {
        avdevice_register_all();
        inFmt = av_find_input_format("v4l2");
        av_dict_set(&options, "input_format", "h264", 0);
        av_dict_set(&options, "video_size", "1920x1080", 0);
        av_dict_set(&options, "framerate", "25", 0);
    } else {
        av_dict_set(&options, "rtsp_transport", "tcp", 0);
        av_dict_set(&options, "stimeout", "5000000", 0);
    }

    ctx->ret = avformat_open_input(&ctx->inFmtCtx, ctx->url, inFmt, &options);
    if (ctx->ret < 0) {
        av_log(NULL, AV_LOG_ERROR, "Cannot open input: %s\n", ctx->url);
        return 0;
    }

    ctx->ret = avformat_find_stream_info(ctx->inFmtCtx, NULL);
    if (ctx->ret < 0) {
        av_log(NULL, AV_LOG_ERROR, "Could not find stream information\n");
        return 0;
    }

    ctx->videoIndex = av_find_best_stream(ctx->inFmtCtx, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0);
    if (ctx->videoIndex < 0) {
        av_log(NULL, AV_LOG_ERROR, "No video stream found\n");
        return 0;
    }

    ctx->codec_id = ctx->inFmtCtx->streams[ctx->videoIndex]->codecpar->codec_id;

    ctx->av_packet = av_packet_alloc();
    if (!ctx->av_packet) {
        av_log(NULL, AV_LOG_ERROR, "Could not allocate packet\n");
        return 0;
    }
    return 1;
}

AVPacket *ffmpeg_get_packet(FFmpegContext *ctx) {
    ctx->ret = av_read_frame(ctx->inFmtCtx, ctx->av_packet);
    if (ctx->ret >= 0) {
        if (ctx->av_packet->stream_index == ctx->videoIndex) {
            return ctx->av_packet;
        }
        av_packet_unref(ctx->av_packet);
    }
    return NULL;
}

void ffmpeg_packet_unref(FFmpegContext *ctx) {
    if (ctx->av_packet) av_packet_unref(ctx->av_packet);
}

int ffmpeg_get_codec_id(const FFmpegContext *ctx) {
    return ctx->codec_id;
}