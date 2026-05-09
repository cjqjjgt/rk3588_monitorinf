#include "ffmpeg_getframe.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

//V4L2摄像头实时采集模块核心数据
struct FFmpegContext {
    int ret;            	//保存调用或内部操作的返回值
    int width, height;  	//期望分辨率，
    int fps;			//期望的帧率
    const AVInputFormat *inFmt; //指向输入设备格式描述
    AVDictionary *options;	//初始化时填充，然后传递给 avformat_open_input 作为设备参数
    AVFormatContext *inFmtCtx;	//核心上下文，封装了与设备的 I/O 连接、流信息、编解码参数等
    int videoIndex;		//已找到的 视频流的索引号
    AVPacket *av_packet;	//预分配的复用数据包，每次读取视频帧时复用，避免反复分配
};

//创建FFmpegContext 结构体，设置未被初始化的默认值
FFmpegContext *ffmpeg_context_create(int w, int h, int f) {
    FFmpegContext *ctx = (FFmpegContext *)malloc(sizeof(FFmpegContext));    /*在堆上分配一个 FFmpegContext 大小的内存，并将地址赋给 ctx*/
    if (!ctx) return NULL;	//判断分配是否成功
    ctx->ret = -1;		    //操作返回值初始化为 -1，尚未执行任何操作
    ctx->width = w;		    //期望的视频宽度
    ctx->height = h;		//期望的视频高度
    ctx->fps = f;		    //期望的帧率
    ctx->inFmt = NULL;		//输入格式指针初始化为 NULL
    ctx->options = NULL;	//参数字典指针初始化为 NULL
    ctx->inFmtCtx = NULL;	//设备上下文指针初始化为 NULL
    ctx->videoIndex = -1;	//视频流索引 初始化为 -1，FFmpeg 中有效的流索引从 0 开始，-1 表示未找到
    ctx->av_packet = NULL;	//预分配的包 初始化为 NULL，
    return ctx;			    //返回指向已分配并清零/赋值字段的结构体指针
}

//释放内存资源
void ffmpeg_context_destroy(FFmpegContext *ctx) {
    if (!ctx) return;		//空指针检查
    if (ctx->av_packet)		
        av_packet_free(&ctx->av_packet);	//释放预分配的数据包 av_packet
    if (ctx->inFmtCtx)
        avformat_free_context(ctx->inFmtCtx);	//释放核心设备上下文
    free(ctx);					//释放在堆上分配的 FFmpegContext 结构体内存
}

//打开 V4L2 摄像头设备，配置输入格式（H.264）、分辨率和帧率，探测流信息，并为后续循环读取准备好预分配的 AVPacket
int ffmpeg_init(FFmpegContext *ctx) {
    char temp[64];

    
    avdevice_register_all();	//注册所有内置的 libavdevice 输入/输出设备

    ctx->inFmt = av_find_input_format("v4l2");		//在已注册的输入格式中按名称查找，返回指向静态 AVInputFormat 的指针
    if (ctx->inFmt == NULL) {				//若注册失败或名称拼错，返回 NULL
        av_log(NULL, AV_LOG_ERROR, "find_input_v4l2 fail");
        return 0;
    }
    ctx->options = NULL;
    av_dict_set(&ctx->options, "input_format", "h264", 0); //设置输入格式

    //设置分辨率
    snprintf(temp, sizeof(temp), "%dx%d", ctx->width, ctx->height); 
    av_dict_set(&ctx->options, "video_size", temp, 0); 

    //设置帧率
    snprintf(temp, sizeof(temp), "%d", ctx->fps);
    av_dict_set(&ctx->options, "framerate", temp, 0);

    ctx->inFmtCtx = avformat_alloc_context();//创建一个上下文

    //打开输入流并绑定上下文，并设置参数
ctx->ret = avformat_open_input(&ctx->inFmtCtx, VideoDeviceNode,
                               (AVInputFormat *)ctx->inFmt, &ctx->options);
    if (ctx->ret != 0) {
        av_log(NULL, AV_LOG_ERROR, "open_input fail");
        return 0;
    }

    // 通过上下文寻找流，并填充上下文相关信息
    ctx->ret = avformat_find_stream_info(ctx->inFmtCtx, NULL);
    if (ctx->ret < 0) {
        av_log(NULL, AV_LOG_ERROR, "find_stream fail");
        return 0;
    }

    // 通过上下文返回流的索引
    ctx->videoIndex = av_find_best_stream(ctx->inFmtCtx, AVMEDIA_TYPE_VIDEO, 0, 0, NULL, 0);
    if (ctx->videoIndex < 0) {
        av_log(NULL, AV_LOG_ERROR, "find_best_stream fail");
        return 0;
    }

    // 创建 avpacket
    ctx->av_packet = av_packet_alloc();
    if (!ctx->av_packet) {
        av_log(NULL, AV_LOG_ERROR, "av_packet_alloc fail\n");
        return 0;
    }
    return 1;
}

//从设备上下文里读取一个数据包，如果是视频包则返回，否则丢弃
AVPacket *ffmpeg_get_packet(FFmpegContext *ctx) {
    //从摄像头设备读取下一个压缩数据包，并存入预先分配好的ctx->av_packet中
    if (av_read_frame(ctx->inFmtCtx, ctx->av_packet) >= 0) {
        if (ctx->av_packet->stream_index == ctx->videoIndex) {
            return ctx->av_packet;		//只保留视频流包
        }
    }
    return NULL;
}

//返回初始化时设置的期望帧率
int ffmpeg_get_fps(const FFmpegContext *ctx) {
    return ctx->fps;
}

//返回初始化时设置的期望宽度
int ffmpeg_get_width(const FFmpegContext *ctx) {
    return ctx->width;
}

////返回初始化时设置的期望高度
int ffmpeg_get_heigh(const FFmpegContext *ctx) {
    return ctx->height;
}

//释放数据包引用
void ffmpeg_packet_unref(FFmpegContext *ctx) {
    if (ctx->av_packet)			
        av_packet_unref(ctx->av_packet);	//释放对内部缓冲区的占用
}