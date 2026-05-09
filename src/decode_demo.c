#include <stdio.h>
#include <unistd.h>
#include "ffmpeg_getframe.h"   // 摄像头采集封装
#include "mpp_decoder.h"       // MPP 硬件解码器


//打开摄像头 (ffmpeg_init)，创建并配置 MPP 解码器 (mpp_decoder_init)，获取第一个视频包并完成解码器的群组初始化，(mpp_decoder_group_init)，从中提取真实的图像参数，并分配输出缓冲区池。
static int init(FFmpegContext *f, MppDecoder *m) {
    // 打开 V4L2 设备，设置输入格式为 H.264，分辨率 1920x1080，帧率 25
    if (!ffmpeg_init(f))
        return 0;

    // 创建 MPP 解码器实例，配置阻塞模式、自动分割等
    if (!mpp_decoder_init(m))
        return 0;

    // 从摄像头读取第一个数据包
    AVPacket *pkt = ffmpeg_get_packet(f);
    if (!pkt) {
        printf("Failed to get first packet\n");
        return 0;
    }

    // 用第一个包完成解码器群组初始化：
    // 送入包  循环取帧  等待 info_change  获取 stride/宽高/buf_size
    // 分配 ION 缓冲区组  通知解码器继续
    if (!mpp_decoder_group_init(m, pkt))
        return 0;

    // 第一个包已经使用完毕，释放它对 FFmpeg 内部缓冲区的引用
    ffmpeg_packet_unref(f);
    return 1;
}

int main(int argc, char **argv) {
    // 检查命令行参数，需要指定输出文件路径
    if (argc < 2) {
        printf("please enter out path\n");
        exit(EXIT_FAILURE);
    }

    // 打开输出文件，二进制写入模式，若文件存在则清空
    FILE *out_file = fopen(argv[1], "w+b");
    if (!out_file) {
        perror("fopen");
        exit(EXIT_FAILURE);
    }

    // 创建 FFmpeg 采集上下文，期望 1920x1080 @ 25fps
    FFmpegContext *f = ffmpeg_context_create(1920, 1080, 25);
    // 根据 FFmpeg 上下文中设定的宽高创建解码器实例
    MppDecoder *Mpp_D = mpp_decoder_create(ffmpeg_get_width(f), ffmpeg_get_heigh(f));

    // 执行初始化
    if (!init(f, Mpp_D)) {
        printf("[Total] Init false!\n");
        exit(EXIT_FAILURE);
    }

    // 主循环：持续采集、解码、写入文件
    while (1) {
        // 从摄像头读取一个视频数据包（一个 H.264 NAL 单元或多个）
        AVPacket *pkt = ffmpeg_get_packet(f);
        if (!pkt) {
            // 暂无可用数据，休眠 1ms 后继续尝试
            usleep(1000);
            continue;
        }

        // 将 FFmpeg 的 AVPacket 转换为 MPP 内部 MppPacket
        if (!mpp_decoder_packet_init(Mpp_D, pkt)) {
            // 转换失败（如内存不足），短暂休眠后跳转到清理区
            usleep(1000);
            goto deinit;
        }

        // 执行硬件解码，先 put_packet，再 get_frame
        // 解码成功后，解码帧保存在 Mpp_D->dec_frame
        if (!mpp_decoder_decode(Mpp_D)) {
            printf("[Total] Decode false!\n");
            goto deinit;   // 解码失败，跳转清理
        }

        // 将解码后的 YUV 帧写入文件（NV12 格式，先 Y 后 UV）
        if (!mpp_decoder_write_file(Mpp_D, out_file)) {
            printf("[Total] Write File false!\n");
            goto deinit;
        }

deinit:
        //释放当前循环迭代涉及的资源：
        //释放 FFmpeg 包对内部缓冲区的引用，避免内存泄漏
        ffmpeg_packet_unref(f);
        //安全释放解码帧（如果 write_file 未释放或解码失败残留）
        mpp_decoder_frame_deinit(Mpp_D);
        //释放 MPP 内部数据包（由 mpp_decoder_packet_init 分配）
        mpp_packet_deinit(&Mpp_D->dec_packet);
    }

    // 正常退出时关闭文件（程序通过 Ctrl+C 结束通常不会执行到这里，
    // 但保留此代码作为规范）
    fclose(out_file);
    exit(EXIT_SUCCESS);
}