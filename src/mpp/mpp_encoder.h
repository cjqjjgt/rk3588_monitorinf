#ifndef MPP_ENCODER_H
#define MPP_ENCODER_H

#ifdef __cplusplus
extern "C" {
#endif

#include <rk_type.h>
#include <rk_mpi.h>
#include <stdio.h>

typedef struct MppEncoder MppEncoder;

// 创建编码器，参数依次为：水平步幅、垂直步幅、宽、高、帧率、gop
MppEncoder *mpp_encoder_create(RK_U32 hor, RK_U32 ver, RK_U32 w, RK_U32 h, int f, int g);
// 销毁编码器
void mpp_encoder_destroy(MppEncoder *enc);
// 初始化编码器，返回 0 表示成功
int mpp_encoder_init(MppEncoder *enc);
// 编码一帧，成功返回1，失败返回0
int mpp_encoder_encode(MppEncoder *enc, MppFrame frame);
// 将编码结果写入文件，成功返回1
int mpp_encoder_write_file(MppEncoder *enc, FILE *out_file);

#ifdef __cplusplus
}
#endif

#endif /* MPP_ENCODER_H */