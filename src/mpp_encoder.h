#ifndef MPP_ENCODER_H
#define MPP_ENCODER_H

#include <rk_mpi.h>
#include <stdio.h>
#include <stdint.h>

typedef struct {
    int ret;
    MppCtx enc_ctx;
    MppApi *enc_mpi;
    MppEncCfg enc_cfg;
    MppPacket enc_packet;
    RK_U32 width, height;
    RK_U32 hor_stride, ver_stride;
    MppFrameFormat fmt;
    int fps, gop;
    MppCodingType type;
} MppEncoder;

MppEncoder *mpp_encoder_create(RK_U32 hor, RK_U32 ver,
                               RK_U32 w, RK_U32 h, int fps, int gop,
                               MppCodingType type);
void mpp_encoder_destroy(MppEncoder *enc);
int mpp_encoder_init(MppEncoder *enc);
int mpp_encoder_encode(MppEncoder *enc, MppFrame frame);
int mpp_encoder_write_packet(MppEncoder *enc, FILE *f);
int mpp_encoder_get_extradata(MppEncoder *enc, uint8_t **data, size_t *size);

#endif
