#ifndef FFMPEG_GETFRAME_H_
#define FFMPEG_GETFRAME_H_

#ifdef __cplusplus
extern "C" {
#endif

#include <libavformat/avformat.h>
#include <libavdevice/avdevice.h>

#define VideoDeviceNode "/dev/video0"

typedef struct FFmpegContext FFmpegContext;

// 创建上下文，默认分辨率 1920x1080, 帧率 25
FFmpegContext *ffmpeg_context_create(int w, int h, int f);
// 销毁上下文
void ffmpeg_context_destroy(FFmpegContext *ctx);
// 初始化设备，成功返回1，失败返回0
int ffmpeg_init(FFmpegContext *ctx);
// 获取一个数据包，返回 AVPacket 指针，调用者不应释放，用完需调用 ffmpeg_packet_unref
AVPacket *ffmpeg_get_packet(FFmpegContext *ctx);
// 获取配置参数
int ffmpeg_get_fps(const FFmpegContext *ctx);
int ffmpeg_get_width(const FFmpegContext *ctx);
int ffmpeg_get_heigh(const FFmpegContext *ctx);
// 释放当前数据包（减少引用计数）
void ffmpeg_packet_unref(FFmpegContext *ctx);

#ifdef __cplusplus
}
#endif

#endif 