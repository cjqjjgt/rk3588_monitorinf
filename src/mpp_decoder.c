#include "mpp_decoder.h"
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

MppDecoder *mpp_decoder_create(MppCodingType type) {
    MppDecoder *dec = (MppDecoder *)malloc(sizeof(MppDecoder));
    if (!dec) return NULL;
    dec->ret = -1;
    dec->dec_ctx = NULL;
    dec->dec_mpi = NULL;
    dec->dec_packet = NULL;
    dec->width = dec->height = 0;
    dec->hor_stride = dec->ver_stride = 0;
    dec->type = type;
    dec->frm_grp = NULL;
    dec->dec_frame = NULL;
    dec->pkt_done = 0;
    dec->need_split = 0;
    dec->mpi_cmd = MPP_CMD_BASE;
    dec->param = NULL;
    return dec;
}

void mpp_decoder_destroy(MppDecoder *dec) {
    if (!dec) return;
    if (dec->dec_ctx) mpp_destroy(dec->dec_ctx);
    if (dec->frm_grp) mpp_buffer_group_put(dec->frm_grp);
    if (dec->dec_frame) mpp_frame_deinit(&dec->dec_frame);
    free(dec);
}

int mpp_decoder_init(MppDecoder *dec) {
    dec->ret = mpp_create(&dec->dec_ctx, &dec->dec_mpi);
    if (MPP_OK != dec->ret) {
        printf("[MPP] mpp_create failed: %d\n", dec->ret);
        return 0;
    }

    dec->mpi_cmd = MPP_DEC_SET_PARSER_SPLIT_MODE;
    dec->param = &dec->need_split;
    dec->ret = dec->dec_mpi->control(dec->dec_ctx, dec->mpi_cmd, dec->param);
    if (MPP_OK != dec->ret) {
        printf("[MPP] MPP_DEC_SET_PARSER_SPLIT_MODE failed: %d\n", dec->ret);
        return 0;
    }

    dec->mpi_cmd = MPP_SET_INPUT_BLOCK;
    dec->param = &dec->need_split;
    dec->ret = dec->dec_mpi->control(dec->dec_ctx, dec->mpi_cmd, dec->param);
    if (MPP_OK != dec->ret) {
        printf("[MPP] MPP_SET_INPUT_BLOCK failed: %d\n", dec->ret);
        return 0;
    }

    dec->ret = mpp_init(dec->dec_ctx, MPP_CTX_DEC, dec->type);
    if (MPP_OK != dec->ret) {
        printf("[MPP] mpp_init failed: %d\n", dec->ret);
        return 0;
    }

    printf("[MPP] Decoder initialized for type %d\n", dec->type);
    return 1;
}

int mpp_decoder_packet_init(MppDecoder *dec, AVPacket *pkt) {
    dec->ret = mpp_packet_init(&dec->dec_packet, pkt->data, pkt->size);
    if (dec->ret) return 0;
    mpp_packet_set_pts(dec->dec_packet, pkt->pts);
    return 1;
}

int mpp_decoder_group_init(MppDecoder *dec, AVPacket *pkt) {
    if (!mpp_decoder_packet_init(dec, pkt)) return 0;

    dec->pkt_done = 0;
    dec->ret = dec->dec_mpi->decode_put_packet(dec->dec_ctx, dec->dec_packet);
    if (MPP_OK == dec->ret) dec->pkt_done = 1;
    else if (dec->ret == MPP_ERR_BUFFER_FULL) dec->pkt_done = 1;
    else return 0;

    do {
        dec->pkt_done = 0;
        if (dec->dec_frame) { mpp_frame_deinit(&dec->dec_frame); dec->dec_frame = NULL; }
        dec->ret = dec->dec_mpi->decode_get_frame(dec->dec_ctx, &dec->dec_frame);
        if (MPP_ERR_TIMEOUT == dec->ret) { usleep(1000); continue; }
        if (MPP_OK != dec->ret) break;

        if (dec->dec_frame && mpp_frame_get_info_change(dec->dec_frame)) {
            dec->width = mpp_frame_get_width(dec->dec_frame);
            dec->height = mpp_frame_get_height(dec->dec_frame);
            dec->hor_stride = mpp_frame_get_hor_stride(dec->dec_frame);
            dec->ver_stride = mpp_frame_get_ver_stride(dec->dec_frame);
            RK_U32 buf_size = mpp_frame_get_buf_size(dec->dec_frame);

            if (!dec->frm_grp) {
                dec->ret = mpp_buffer_group_get_internal(&dec->frm_grp, MPP_BUFFER_TYPE_ION);
                if (dec->ret) break;
                dec->ret = dec->dec_mpi->control(dec->dec_ctx, MPP_DEC_SET_EXT_BUF_GROUP, dec->frm_grp);
                if (dec->ret) break;
            } else {
                dec->ret = mpp_buffer_group_clear(dec->frm_grp);
                if (dec->ret) break;
            }
            dec->ret = mpp_buffer_group_limit_config(dec->frm_grp, buf_size, 10);
            if (dec->ret) break;
            dec->dec_mpi->control(dec->dec_ctx, MPP_DEC_SET_INFO_CHANGE_READY, NULL);
            dec->pkt_done = 1;
        }
        if (dec->pkt_done) break;
    } while (1);

    return dec->pkt_done;
}

int mpp_decoder_decode(MppDecoder *dec) {
    dec->pkt_done = 0;
    dec->ret = dec->dec_mpi->decode_put_packet(dec->dec_ctx, dec->dec_packet);
    if (MPP_OK == dec->ret) dec->pkt_done = 1;
    else if (dec->ret == MPP_ERR_BUFFER_FULL) dec->pkt_done = 1;
    else return 0;

    do {
        dec->pkt_done = 0;
        dec->ret = dec->dec_mpi->decode_get_frame(dec->dec_ctx, &dec->dec_frame);
        if (MPP_ERR_TIMEOUT == dec->ret) { usleep(1000); continue; }
        if (MPP_OK != dec->ret) break;
        if (dec->dec_frame) {
            if (mpp_frame_get_info_change(dec->dec_frame)) return 0;
            if (mpp_frame_get_errinfo(dec->dec_frame)) return 0;
            dec->pkt_done = 1;
        }
        if (dec->pkt_done) break;
    } while (1);
    return dec->pkt_done;
}

void mpp_decoder_frame_deinit(MppDecoder *dec) {
    if (dec->dec_frame) { mpp_frame_deinit(&dec->dec_frame); dec->dec_frame = NULL; }
}

RK_U32 mpp_decoder_get_width(const MppDecoder *dec) { return dec->width; }
RK_U32 mpp_decoder_get_height(const MppDecoder *dec) { return dec->height; }
RK_U32 mpp_decoder_get_hor(const MppDecoder *dec) { return dec->hor_stride; }
RK_U32 mpp_decoder_get_ver(const MppDecoder *dec) { return dec->ver_stride; }