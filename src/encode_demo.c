#include <stdio.h>
#include <unistd.h>
#include "ffmpeg_getframe.h"   // 摄像头采集封装
#include "mpp_decoder.h"       // MPP 硬件解码器
#include "mpp_encoder.h"       // MPP 硬件编码器



//初始化 FFmpeg 采集上下文 (打开摄像头)，初始化 MPP 解码器，获取第一帧视频包并完成解码器群组初始化。提取 SPS/PPS，配置缓冲区
static int init(FFmpegContext *f, MppDecoder *m) {
    // 打开 V4L2 设备，设置格式、分辨率、帧率
    if (!ffmpeg_init(f))
        return 0;
    // 创建并配置 MPP 解码器实例
    if (!mpp_decoder_init(m))
        return 0;
    // 从摄像头读取第一个数据包
    AVPacket *pkt = ffmpeg_get_packet(f);
    if (!pkt) {
        printf("Failed to get first packet\n");
        return 0;
    }
    // 用第一个包完成解码器的群组初始化（解析码流参数、分配输出缓冲区）
    if (!mpp_decoder_group_init(m, pkt))
        return 0;
    // 第一个包使用完毕，释放其占用的 FFmpeg 内部缓冲区引用
    ffmpeg_packet_unref(f);
    return 1;
}

int main(int argc, char **argv) {
    // 检查命令行参数，需要输出文件路径
    if (argc < 2) {
        printf("please enter out path\n");
        exit(EXIT_FAILURE);
    }

    // 打开输出文件（二进制写入模式，若文件存在则截断）
    FILE *out_file = fopen(argv[1], "w+b");
    if (!out_file) {
        perror("fopen");
        exit(EXIT_FAILURE);
    }

    // 创建 FFmpeg 采集上下文，期望分辨率 1920x1080，帧率 25
    FFmpegContext *f = ffmpeg_context_create(1920, 1080, 25);
    // 根据 FFmpeg 上下文中设置的期望宽高创建解码器实例
    MppDecoder *Mpp_D = mpp_decoder_create(ffmpeg_get_width(f), ffmpeg_get_heigh(f));

    // 执行初始化
    if (!init(f, Mpp_D)) {
        printf("[Total] Init false!\n");
        exit(EXIT_FAILURE);
    }

    // 获取帧率，同时作为 GOP 大小（每秒一个关键帧）
    int fps = ffmpeg_get_fps(f);
    // 创建编码器，传入解码后的实际 stride 和有效宽高
    MppEncoder *Mpp_E = mpp_encoder_create(mpp_decoder_get_hor(Mpp_D),
					   mpp_decoder_get_ver(Mpp_D),
                                           ffmpeg_get_width(f),
                                           ffmpeg_get_heigh(f),
                                           fps, fps);
    // 初始化编码器（内部进行 MPP 编码器创建、配置码率等参数）
    if (mpp_encoder_init(Mpp_E) == 0)
        printf("Mpp_Encoder Init Success\n");
    else {
        printf("Mpp_Encoder Init Failed\n");
        exit(EXIT_FAILURE);
    }

    //采集-解码-编码循环
    while (1) {
        // 从摄像头获取一个视频数据包
        AVPacket *pkt = ffmpeg_get_packet(f);
        if (!pkt) {
            // 暂无数据，短暂休眠后重试
            usleep(1000);
            continue;
        }

        // 将 FFmpeg 包转换为 MPP 内部包，准备送入解码器
        if (!mpp_decoder_packet_init(Mpp_D, pkt)) {
            usleep(1000);
            goto deinit;   // 转换失败，跳转到清理区
        }

        // 执行硬件解码（put + get），输出帧保存在 Mpp_D->dec_frame
        if (!mpp_decoder_decode(Mpp_D)) {
            printf("[Total] Decode false!\n");
            goto deinit;
        }

        // 将解码后的帧送入编码器，成功后写出编码数据到文件
        if (mpp_encoder_encode(Mpp_E, Mpp_D->dec_frame))
            mpp_encoder_write_file(Mpp_E, out_file);

deinit:
        // 清理当前循环迭代的资源
        // 释放 FFmpeg 包引用，避免内存泄漏
        ffmpeg_packet_unref(f);
        // 安全释放解码帧
        mpp_decoder_frame_deinit(Mpp_D);
        // 释放 MPP 解码器内部数据包（由 mpp_decoder_packet_init 分配）
        // 此调用对 NULL 是安全的，mpp_packet_deinit 内部会检查
        mpp_packet_deinit(&Mpp_D->dec_packet);
    }

    // 正常退出前关闭文件
    fclose(out_file);
    exit(EXIT_SUCCESS);
}