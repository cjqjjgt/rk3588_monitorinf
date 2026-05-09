#include "mpp_encoder.h"
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>

struct MppEncoder {
    int ret;                // 最近一次 MPP 操作返回值，0 表示成功
    MppCtx enc_ctx;         // 编码器上下文句柄
    MppApi *enc_mpi;        // 编码器接口函数表
    MppEncCfg enc_cfg;      // 编码器配置对象
    MppPacket enc_packet;   // 编码输出数据包
    RK_U32 width;           // 图像有效宽度，像素
    RK_U32 height;          // 图像有效高度，像素
    RK_U32 hor_stride;      // 水平步幅，行字节数，对齐后
    RK_U32 ver_stride;      // 垂直步幅，总行数，对齐后
    MppFrameFormat fmt;     // 输入帧格式，固定为 NV12，MPP_FMT_YUV420SP
    int fps;                // 帧率
    int gop;                // 关键帧间隔
};

//分配并安全初始化一个 MppEncoder 对象
MppEncoder *mpp_encoder_create(RK_U32 hor, RK_U32 ver,
                               RK_U32 w, RK_U32 h, int f, int g) {
    // 在堆上分配结构体内存
    MppEncoder *enc = (MppEncoder *)malloc(sizeof(MppEncoder));
    if (!enc) return NULL;        // 分配失败直接返回 NULL

    // 初始化所有字段，确保安全默认值
    enc->ret = -1;                // -1 表示未执行任何操作
    enc->enc_ctx = NULL;          // 上下文尚未创建
    enc->enc_mpi = NULL;          // 接口尚未获取
    enc->enc_cfg = NULL;          // 配置尚未初始化
    enc->enc_packet = NULL;       // 输出包尚未分配
    enc->width = w;               // 保存有效宽度
    enc->height = h;              // 保存有效高度
    enc->hor_stride = hor;        // 保存水平步幅
    enc->ver_stride = ver;        // 保存垂直步幅
    enc->fmt = MPP_FMT_YUV420SP;  // 固定输入格式为 NV12
    enc->fps = f;                 // 帧率
    enc->gop = g;                 // GOP 大小
    return enc;
}

//资源释放
void mpp_encoder_destroy(MppEncoder *enc) {
    if (!enc) return;                     // 空指针保护

    if (enc->enc_ctx) {                   // 如果上下文存在
        mpp_destroy(enc->enc_ctx);        // 销毁编码器实例
        enc->enc_ctx = NULL;
    }
    if (enc->enc_cfg) {                   // 如果配置对象存在
        mpp_enc_cfg_deinit(enc->enc_cfg); // 销毁配置对象
        enc->enc_cfg = NULL;
    }
    if (enc->enc_packet) {                // 如果还有残留的编码包
        mpp_packet_deinit(&enc->enc_packet); // 释放输出包
    }
    free(enc);                            // 最后释放结构体自身
}

//编码器初始化
int mpp_encoder_init(MppEncoder *enc) {
    //创建编码器核心上下文和接口
    enc->ret = mpp_create(&enc->enc_ctx, &enc->enc_mpi);
    if (enc->ret) return enc->ret;        // 失败时返回错误码

    //初始化编码器，类型为 H.264 编码
    enc->ret = mpp_init(enc->enc_ctx, MPP_CTX_ENC, MPP_VIDEO_CodingAVC);
    if (enc->ret) return enc->ret;

    //创建并初始化编码配置对象
    enc->ret = mpp_enc_cfg_init(&enc->enc_cfg);
    if (enc->ret) return enc->ret;

    //设置编码预处理参数
    mpp_enc_cfg_set_s32(enc->enc_cfg, "prep:width", enc->width);
    mpp_enc_cfg_set_s32(enc->enc_cfg, "prep:height", enc->height);
    mpp_enc_cfg_set_s32(enc->enc_cfg, "prep:hor_stride", enc->hor_stride);
    mpp_enc_cfg_set_s32(enc->enc_cfg, "prep:ver_stride", enc->ver_stride);
    mpp_enc_cfg_set_s32(enc->enc_cfg, "prep:format", enc->fmt); // NV12

    //设置码率控制模式：CBR，恒定码率
    mpp_enc_cfg_set_s32(enc->enc_cfg, "rc:mode", MPP_ENC_RC_MODE_CBR);

    //设置帧率相关，输入输出帧率相同
    mpp_enc_cfg_set_s32(enc->enc_cfg, "rc:fps_in_num", enc->fps);
    mpp_enc_cfg_set_s32(enc->enc_cfg, "rc:fps_in_denorm", 1);
    mpp_enc_cfg_set_s32(enc->enc_cfg, "rc:fps_out_num", enc->fps);
    mpp_enc_cfg_set_s32(enc->enc_cfg, "rc:fps_out_denorm", 1);

    //设置 GOP，关键帧间隔
    mpp_enc_cfg_set_s32(enc->enc_cfg, "rc:gop", enc->gop);

    //设置目标、最大、最小码率，16/24/8 Mbps
    mpp_enc_cfg_set_s32(enc->enc_cfg, "rc:bps_target", 16000000);
    mpp_enc_cfg_set_s32(enc->enc_cfg, "rc:bps_max", 24000000);
    mpp_enc_cfg_set_s32(enc->enc_cfg, "rc:bps_min", 8000000);

    //指定编码类型为 H.264
    mpp_enc_cfg_set_s32(enc->enc_cfg, "codec:type", MPP_VIDEO_CodingAVC);

    //将配置下发给编码器
    enc->ret = enc->enc_mpi->control(enc->enc_ctx, MPP_ENC_SET_CFG, enc->enc_cfg);
    return enc->ret;
}

//编码一帧
int mpp_encoder_encode(MppEncoder *enc, MppFrame frame) {
    //将解码后的帧送入编码器
    enc->ret = enc->enc_mpi->encode_put_frame(enc->enc_ctx, frame);
    if (enc->ret) {
        printf("encode_put_frame failed\n");
        return 0;
    }

    //从编码器获取编码后的数据包
    enc->ret = enc->enc_mpi->encode_get_packet(enc->enc_ctx, &enc->enc_packet);
    if (enc->ret) {
        printf("encode_get_packet failed\n");
        return 0;
    }

    //短暂休眠，避免忙等（可根据实际需要调整或去掉）
    usleep(1000);
    return 1;
}

//写入文件
int mpp_encoder_write_file(MppEncoder *enc, FILE *out_file) {
    if (enc->enc_packet) {
        //获取数据指针和长度
        void *ptr = mpp_packet_get_pos(enc->enc_packet);
        size_t len = mpp_packet_get_length(enc->enc_packet);
        //写入文件
        fwrite(ptr, 1, len, out_file);
        //释放输出包，以便下次编码使用
        mpp_packet_deinit(&enc->enc_packet);
        return 1;
    }
    return 0; // 没有可用包
}