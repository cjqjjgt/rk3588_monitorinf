#include "rga_convert.h"
#include <stdio.h>
#include <string.h>
#include <rga/RgaApi.h>

int rga_convert_nv12_to_bgr(MppFrame frame, int dst_w, int dst_h, uint8_t *dst_buf) {
    if (!frame || !dst_buf) return -1;

    int src_w = mpp_frame_get_width(frame);
    int src_h = mpp_frame_get_height(frame);
    int src_ws = mpp_frame_get_hor_stride(frame);
    int src_hs = mpp_frame_get_ver_stride(frame);

    MppBuffer buffer = mpp_frame_get_buffer(frame);
    if (!buffer) return -1;

    rga_info_t src, dst;
    memset(&src, 0, sizeof(src));
    memset(&dst, 0, sizeof(dst));

    int src_fd = mpp_buffer_get_fd(buffer);
    if (src_fd > 0) {
        src.fd = src_fd;
        src.mmuFlag = 1;
    } else {
        src.virAddr = (unsigned long)mpp_buffer_get_ptr(buffer);
        src.mmuFlag = 1;
    }
    src.format = RK_FORMAT_YCbCr_420_SP;

    rga_set_rect(&src.rect, 0, 0, src_w, src_h, src_ws, src_hs, RK_FORMAT_YCbCr_420_SP);

    dst.virAddr = (unsigned long)dst_buf;
    dst.mmuFlag = 1;
    dst.format = RK_FORMAT_BGR_888;
    rga_set_rect(&dst.rect, 0, 0, dst_w, dst_h, dst_w, dst_h, RK_FORMAT_BGR_888);

    return c_RkRgaBlit(&src, &dst, NULL);
}