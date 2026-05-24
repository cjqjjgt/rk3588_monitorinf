#ifndef RGA_CONVERT_H
#define RGA_CONVERT_H

#include <stdint.h>
#include "mpp_decoder.h"

int rga_convert_nv12_to_bgr(MppFrame src_frame, int dst_w, int dst_h, uint8_t *dst_buf);

#endif