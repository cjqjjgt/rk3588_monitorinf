#ifndef MPP_DECODER_H
#define MPP_DECODER_H

#include <rk_mpi.h>
#include <libavformat/avformat.h>

typedef struct {
    int ret;
    MppCtx dec_ctx;
    MppApi *dec_mpi;
    MppPacket dec_packet;
    RK_U32 width, height;
    RK_U32 hor_stride, ver_stride;
    MppCodingType type;
    MppBufferGroup frm_grp;
    MppFrame dec_frame;
    int pkt_done;
    RK_U32 need_split;
    MpiCmd mpi_cmd;
    MppParam param;
} MppDecoder;

MppDecoder *mpp_decoder_create(MppCodingType type);
void mpp_decoder_destroy(MppDecoder *dec);
int mpp_decoder_init(MppDecoder *dec);
int mpp_decoder_group_init(MppDecoder *dec, AVPacket *pkt);
int mpp_decoder_packet_init(MppDecoder *dec, AVPacket *pkt);
int mpp_decoder_decode(MppDecoder *dec);
void mpp_decoder_frame_deinit(MppDecoder *dec);

RK_U32 mpp_decoder_get_width(const MppDecoder *dec);
RK_U32 mpp_decoder_get_height(const MppDecoder *dec);
RK_U32 mpp_decoder_get_hor(const MppDecoder *dec);
RK_U32 mpp_decoder_get_ver(const MppDecoder *dec);

#endif