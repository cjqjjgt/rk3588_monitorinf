#ifndef MPP_DECODER_H_
#define MPP_DECODER_H_

#ifdef __cplusplus
extern "C" {
#endif

#include <rk_mpi.h>
#include <mpp_frame.h>
#include <rk_type.h>
/* 注意：解码器不需要编码器头文件，已移除 rk_venc_cmd.h */
#include <libavformat/avformat.h>
#include <libavdevice/avdevice.h>
#include <stdio.h>

typedef struct {
    int ret;
    MppCtx dec_ctx;
    MppApi *dec_mpi;
    MppPacket dec_packet;
    MpiCmd mpi_cmd;
    MppParam param;
    RK_U32 need_split;
    RK_U32 width;
    RK_U32 height;
    RK_U32 hor_stride;
    RK_U32 ver_stride;
    MppCodingType type;
    MppBufferGroup frm_grp;
    int pkt_done;
    MppFrame dec_frame;
} MppDecoder;

// 创建解码器，返回 NULL 表示失败
MppDecoder *mpp_decoder_create(int w, int h);
// 销毁解码器
void mpp_decoder_destroy(MppDecoder *dec);
// 初始化解码器，成功返回1，失败返回0
int mpp_decoder_init(MppDecoder *dec);
// 群组初始化（主要在开始时调用），成功返回1，失败返回0
int mpp_decoder_group_init(MppDecoder *dec, AVPacket *av_packet);
// 将 ffmpeg 的 packet 转换为 mpp 的 packet，成功返回1
int mpp_decoder_packet_init(MppDecoder *dec, AVPacket *av_packet);
// 解码，成功返回1，失败返回0
int mpp_decoder_decode(MppDecoder *dec);
// 将解码后的帧写入文件，成功返回1
int mpp_decoder_write_file(MppDecoder *dec, FILE *f);
// 获取参数
RK_U32 mpp_decoder_get_hor(const MppDecoder *dec);
RK_U32 mpp_decoder_get_ver(const MppDecoder *dec);
RK_U32 mpp_decoder_get_width(const MppDecoder *dec);
RK_U32 mpp_decoder_get_height(const MppDecoder *dec);
// 释放当前帧
void mpp_decoder_frame_deinit(MppDecoder *dec);

#ifdef __cplusplus
}
#endif

#endif /* MPP_DECODER_H_ */