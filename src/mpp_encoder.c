#include "mpp_encoder.h"
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <stdio.h>

MppEncoder *mpp_encoder_create(RK_U32 hor, RK_U32 ver,
                               RK_U32 w, RK_U32 h, int fps, int gop,
                               MppCodingType type) {
    MppEncoder *enc = (MppEncoder *)malloc(sizeof(MppEncoder));
    if (!enc) return NULL;
    memset(enc, 0, sizeof(MppEncoder));
    enc->ret = -1;
    enc->width = w; enc->height = h;
    enc->hor_stride = hor; enc->ver_stride = ver;
    enc->fmt = MPP_FMT_YUV420SP;
    enc->fps = fps; enc->gop = gop;
    enc->type = type;
    return enc;
}

void mpp_encoder_destroy(MppEncoder *enc) {
    if (!enc) return;
    if (enc->enc_ctx) mpp_destroy(enc->enc_ctx);
    if (enc->enc_cfg) mpp_enc_cfg_deinit(enc->enc_cfg);
    if (enc->enc_packet) mpp_packet_deinit(&enc->enc_packet);
    free(enc);
}

int mpp_encoder_init(MppEncoder *enc) {
    enc->ret = mpp_create(&enc->enc_ctx, &enc->enc_mpi);
    if (enc->ret) {
        printf("[MPP] mpp_create failed: %d\n", enc->ret);
        return enc->ret;
    }

    RK_S32 timeout = -1;
    enc->ret = enc->enc_mpi->control(enc->enc_ctx, MPP_SET_OUTPUT_TIMEOUT, &timeout);
    if (enc->ret)
        printf("[MPP] MPP_SET_OUTPUT_TIMEOUT warning: %d\n", enc->ret);

    enc->ret = mpp_init(enc->enc_ctx, MPP_CTX_ENC, enc->type);
    if (enc->ret) {
        printf("[MPP] mpp_init failed: %d\n", enc->ret);
        return enc->ret;
    }

    enc->ret = mpp_enc_cfg_init(&enc->enc_cfg);
    if (enc->ret) {
        printf("[MPP] mpp_enc_cfg_init failed: %d\n", enc->ret);
        return enc->ret;
    }

    mpp_enc_cfg_set_s32(enc->enc_cfg, "prep:width", enc->width);
    mpp_enc_cfg_set_s32(enc->enc_cfg, "prep:height", enc->height);
    mpp_enc_cfg_set_s32(enc->enc_cfg, "prep:hor_stride", enc->hor_stride);
    mpp_enc_cfg_set_s32(enc->enc_cfg, "prep:ver_stride", enc->ver_stride);
    mpp_enc_cfg_set_s32(enc->enc_cfg, "prep:format", enc->fmt);
    mpp_enc_cfg_set_s32(enc->enc_cfg, "rc:mode", MPP_ENC_RC_MODE_CBR);
    mpp_enc_cfg_set_s32(enc->enc_cfg, "rc:fps_in_num", enc->fps);
    mpp_enc_cfg_set_s32(enc->enc_cfg, "rc:fps_in_denorm", 1);
    mpp_enc_cfg_set_s32(enc->enc_cfg, "rc:fps_out_num", enc->fps);
    mpp_enc_cfg_set_s32(enc->enc_cfg, "rc:fps_out_denorm", 1);
    mpp_enc_cfg_set_s32(enc->enc_cfg, "rc:gop", enc->gop);
    mpp_enc_cfg_set_s32(enc->enc_cfg, "rc:bps_target", 16000000);
    mpp_enc_cfg_set_s32(enc->enc_cfg, "rc:bps_max", 24000000);
    mpp_enc_cfg_set_s32(enc->enc_cfg, "rc:bps_min", 8000000);
    mpp_enc_cfg_set_s32(enc->enc_cfg, "codec:type", enc->type);

    enc->ret = enc->enc_mpi->control(enc->enc_ctx, MPP_ENC_SET_CFG, enc->enc_cfg);
    if (enc->ret) {
        printf("[MPP] MPP_ENC_SET_CFG failed: %d\n", enc->ret);
        return enc->ret;
    }

    printf("[MPP] Encoder initialized: %dx%d stride:%dx%d fps:%d gop:%d\n",
           enc->width, enc->height, enc->hor_stride, enc->ver_stride,
           enc->fps, enc->gop);
    return 0;
}

int mpp_encoder_encode(MppEncoder *enc, MppFrame frame) {
    int timeout = 0;
    const int max_timeout = 100;

    if (enc->enc_packet) {
        mpp_packet_deinit(&enc->enc_packet);
        enc->enc_packet = NULL;
    }

    enc->ret = enc->enc_mpi->encode_put_frame(enc->enc_ctx, frame);
    if (enc->ret != MPP_OK && enc->ret != MPP_ERR_BUFFER_FULL) {
        printf("[MPP] encode_put_frame failed: %d\n", enc->ret);
        return 0;
    }

    do {
        enc->ret = enc->enc_mpi->encode_get_packet(enc->enc_ctx, &enc->enc_packet);
        if (enc->ret == MPP_OK && enc->enc_packet) {
            return 1;
        }
        if (enc->ret == MPP_ERR_TIMEOUT) {
            usleep(1000);
            timeout++;
            continue;
        }
        break;
    } while (timeout < max_timeout);

    return 0;
}

int mpp_encoder_write_packet(MppEncoder *enc, FILE *f) {
    if (!enc->enc_packet) return 0;
    void *ptr = mpp_packet_get_pos(enc->enc_packet);
    size_t len = mpp_packet_get_length(enc->enc_packet);
    fwrite(ptr, 1, len, f);
    mpp_packet_deinit(&enc->enc_packet);
    return 1;
}

int mpp_encoder_get_extradata(MppEncoder *enc, uint8_t **data, size_t *size) {
    if (!enc->enc_ctx || !enc->enc_mpi) return -1;
    MppPacket packet = NULL;
    enc->ret = enc->enc_mpi->control(enc->enc_ctx, MPP_ENC_GET_EXTRA_INFO, &packet);
    if (enc->ret || !packet) {
        *data = NULL; *size = 0;
        return -1;
    }
    *size = mpp_packet_get_length(packet);
    *data = (uint8_t*)malloc(*size);
    if (!*data) {
        mpp_packet_deinit(&packet);
        return -1;
    }
    memcpy(*data, mpp_packet_get_data(packet), *size);
    mpp_packet_deinit(&packet);
    return 0;
}
