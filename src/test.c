#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include <unistd.h>
#include <signal.h>

#include "ffmpeg_getframe.h"   // 摄像头采集封装
#include "mpp_decoder.h"       // MPP 硬件解码器
#include "mpp_encoder.h"       // MPP 硬件编码器
#include "queue.h"             // 循环队列模板（void* 版本）

//线程参数结构体
// 传递给解码线程的参数
typedef struct {
    MppDecoder *dec;            // 指向已初始化的 MPP 解码器实例
    CircularQueue *pkt_q;       // 输入队列：存放 AVPacket*，由主线程填充
    CircularQueue *frame_q;     // 输出队列：存放解码后的 MppFrame，供编码线程消费
} DecoderParams;

// 传递给编码线程的参数
typedef struct {
    MppEncoder *enc;            // 指向已初始化的 MPP 编码器实例
    FILE *out_file;             // 输出文件指针（二进制写入）
    CircularQueue *frame_q;     // 输入队列：获取解码线程产出的 MppFrame
} EncoderParams;

// 全局运行标志
// volatile 确保多线程下的可见性，running=1 表示继续运行，0 表示准备退出
static volatile int running = 1;

//信号处理函数,当用户按下 Ctrl+C 时，内核发送 SIGINT 信号，此函数被调用。只负责将运行标志置 0，各线程和主循环在安全点退出。
static void sig_handler(int sig) {
    running = 0;
}

//解码线程,从 pkt_q 取出 AVPacket → 转换为 MPP 包 → 硬件解码 → 将得到的 MppFrame 推入 frame_q
void *decoder_thread(void *arg) {
    // 恢复参数结构体
    DecoderParams *params = (DecoderParams *)arg;
    MppDecoder *dec = params->dec;
    CircularQueue *pkt_q = params->pkt_q;
    CircularQueue *frame_q = params->frame_q;

    while (running) {  // 全局运行标志控制循环
        AVPacket *pkt = NULL;
        // 从输入队列中取出一个视频包（阻塞等待，队列空时休眠）
        if (!queue_pop(pkt_q, (void **)&pkt)) {
            usleep(1000);   // 暂时无数据，休眠 1ms 后重试
            continue;
        }

        // 将 FFmpeg 的 AVPacket 封装成 MPP 能识别的 MppPacket
        // 注意：此操作直接引用 pkt 的数据，不会深拷贝 H.264 码流
        if (!mpp_decoder_packet_init(dec, pkt)) {
            // 转换失败（极少发生），释放这个 AVPacket 并继续处理下一个
            av_packet_free(&pkt);
            continue;
        }

        // 执行硬件解码（内部先 put_packet 再 get_frame）
        if (mpp_decoder_decode(dec)) {
            // 解码成功，检查是否真的拿到一帧
            if (dec->dec_frame) {
                // 将解码帧推入帧队列，若队列满则循环等待,同时检测退出标志
                while (running && !queue_push(frame_q, dec->dec_frame)) {
                    usleep(1000);  // 队列满，等待编码线程消费
                }
                // 如果因为 running 变为 0 而退出循环，需要跳出外层循环
                if (!running) {
                    // dec->dec_frame 还持有帧，需要特殊处理
                    // 简单起见跳出，外部循环结束后会在线程退出时由 destroy 统一清理
                    break;
                }
                // 所有权已完全转移给队列，将解码器中的帧指针置空，
                // 防止后续的 frame_deinit 或 decode 再次释放同一帧
                dec->dec_frame = NULL;
            }
        } else {
            // 解码失败（如 info_change、硬件错误等），安全释放可能残留的帧
            mpp_decoder_frame_deinit(dec);
        }

        // 释放 MPP 内部数据包（由 mpp_decoder_packet_init 分配，每次 decode 后必须释放）
        mpp_packet_deinit(&dec->dec_packet);
        // 释放 FFmpeg 数据包（主线程深拷贝的，必须在这里彻底释放）
        av_packet_free(&pkt);
    }
    return NULL;
}


//编码线程,从 frame_q 取出 MppFrame → 硬件编码为 H.264 → 写入文件
void *encoder_thread(void *arg) {
    EncoderParams *params = (EncoderParams *)arg;
    MppEncoder *enc = params->enc;
    FILE *out_file = params->out_file;
    CircularQueue *frame_q = params->frame_q;

    while (running) {
        MppFrame frame = NULL;
        // 从帧队列取出一个待编码的原始帧
        if (!queue_pop(frame_q, (void **)&frame)) {
            usleep(1000);
            continue;
        }

        // 调用硬件编码器：送入原始帧，取出编码后的数据包
        if (mpp_encoder_encode(enc, frame)) {
            // 编码成功，将编码包写入输出文件
            // write_file 内部会调用 mpp_packet_deinit 释放编码包
            mpp_encoder_write_file(enc, out_file);
        }

        // 释放原始帧的 MPP 内部引用（无论编码成功与否，都要释放）
        // 注意：frame 变量本身是指针，这里传递其地址以完成释放
        mpp_frame_deinit(&frame);
    }
    return NULL;
}

//统一初始化采集与解码模块,打开摄像头, 创建并配置解码器,获取第一个视频包并完成解码器群组初始化
static int init(FFmpegContext *f, MppDecoder *m) {
    // 打开 V4L2 设备，设置 H.264 输入、分辨率、帧率
    if (!ffmpeg_init(f))
        return 0;
    // 初始化 MPP 解码器核心
    if (!mpp_decoder_init(m))
        return 0;
    // 读取第一帧数据
    AVPacket *pkt = ffmpeg_get_packet(f);
    if (!pkt) {
        printf("Failed to get first packet\n");
        return 0;
    }
    // 用第一帧完成解码器群组初始化（解析 SPS/PPS，建立输出缓冲区池）
    if (!mpp_decoder_group_init(m, pkt))
        return 0;
    // 第一帧使用完毕，释放 FFmpeg 内部引用
    ffmpeg_packet_unref(f);
    return 1;
}


int main(int argc, char **argv) {
    if (argc < 2) {
        printf("Usage: %s <output_file>\n", argv[0]);
        exit(EXIT_FAILURE);
    }

    // 注册信号处理函数，使 Ctrl+C 可优雅退出
    signal(SIGINT, sig_handler);

    // 打开输出文件（二进制写入，覆盖已有文件）
    FILE *out_file = fopen(argv[1], "w+b");
    if (!out_file) {
        perror("fopen");
        exit(EXIT_FAILURE);
    }

    // 创建采集上下文和解码器实例
    FFmpegContext *f = ffmpeg_context_create(1920, 1080, 25);
    MppDecoder *Mpp_D = mpp_decoder_create(ffmpeg_get_width(f), ffmpeg_get_heigh(f));

    if (!init(f, Mpp_D)) {
        printf("[Total] Init failed!\n");
        exit(EXIT_FAILURE);
    }

    // 根据解码器实际获取的 stride 等信息创建编码器
    int fps = ffmpeg_get_fps(f);
    MppEncoder *Mpp_E = mpp_encoder_create(
        mpp_decoder_get_hor(Mpp_D),   // 水平步幅
        mpp_decoder_get_ver(Mpp_D),   // 垂直步幅
        ffmpeg_get_width(f),          // 有效宽度
        ffmpeg_get_heigh(f),          // 有效高度
        fps, fps                      // 帧率和 GOP 大小
    );
    if (mpp_encoder_init(Mpp_E) != 0) {
        printf("Mpp_Encoder init failed\n");
        exit(EXIT_FAILURE);
    }
    printf("Mpp_Encoder init success\n");

    // 初始化两个循环队列（用于线程间通信）
    CircularQueue pkt_queue = { .head = 0, .tail = 0 };   // 存放 AVPacket*
    CircularQueue frame_queue = { .head = 0, .tail = 0 };  // 存放 MppFrame

    // 准备线程参数并启动解码线程与编码线程
    DecoderParams dec_params = {
        .dec = Mpp_D,
        .pkt_q = &pkt_queue,
        .frame_q = &frame_queue
    };
    EncoderParams enc_params = {
        .enc = Mpp_E,
        .out_file = out_file,
        .frame_q = &frame_queue
    };

    pthread_t tid_dec, tid_enc;
    pthread_create(&tid_dec, NULL, decoder_thread, &dec_params);
    pthread_create(&tid_enc, NULL, encoder_thread, &enc_params);

    // 线程负责视频采集
    printf("Start capture... (press Ctrl+C to stop)\n");
    while (running) {
        // 从摄像头获取一个视频数据包（指向内部缓冲区的指针，不应跨线程传递）
        AVPacket *pkt = ffmpeg_get_packet(f);
        if (!pkt) {
            usleep(1000);   // 暂无数据，短暂休眠
            continue;
        }

        // 为解码线程分配一个新的 AVPacket 结构体
        AVPacket *new_pkt = av_packet_alloc();
        if (!new_pkt) {
            ffmpeg_packet_unref(f);  // 分配失败，先释放原始包引用
            continue;
        }
        // 深拷贝：增加引用计数并复制元数据，使 new_pkt 与原包共享实际数据缓冲区
        av_packet_ref(new_pkt, pkt);
        // 释放主线程对原始包的引用（内部缓冲区引用计数减1）
        ffmpeg_packet_unref(f);

        // 将新包推入队列，若队列满则等待（同时检查退出标志）
        while (running && !queue_push(&pkt_queue, new_pkt)) {
            usleep(1000);
        }
        // 若因退出标志跳出，则终止主循环
        if (!running) break;
    }

    // 等待解码线程和编码线程结束
    pthread_join(tid_dec, NULL);
    pthread_join(tid_enc, NULL);

    // 清理所有资源
    ffmpeg_context_destroy(f);
    mpp_decoder_destroy(Mpp_D);
    mpp_encoder_destroy(Mpp_E);
    fclose(out_file);

    printf("Program exited.\n");
    return 0;
}