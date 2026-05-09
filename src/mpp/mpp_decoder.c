#include "mpp_decoder.h"
#include <unistd.h>
#include <stdio.h>

MppDecoder *mpp_decoder_create(int w, int h) {
    MppDecoder *dec = (MppDecoder *)malloc(sizeof(MppDecoder));	//动态分配结构体内存
    if (!dec) return NULL;
    dec->ret = -1;		//表示尚未执行任何 MPP 操作
    dec->dec_ctx = NULL;	//解码器上下文句柄
    dec->dec_mpi = NULL;	//解码器接口函数表指针
    dec->dec_packet = NULL;	//MPP 侧的输入包对象
    dec->mpi_cmd = MPP_CMD_BASE;//向解码器发送控制命令的变量
    dec->param = NULL;		//指向传递给control函数的命令参数的指针
    dec->need_split = 0;	//控制解码器是否自动分割输入帧
    dec->width = w;		//保存期望的初始分辨率 宽
    dec->height = h;		//保存期望的初始分辨率 高
    dec->hor_stride = 0;	//硬件解码器输出帧的内存对齐步幅 水平
    dec->ver_stride = 0;	//硬件解码器输出帧的内存对齐步幅 垂直
    dec->type = MPP_VIDEO_CodingAVC;	//指定解码的编码类型 H.264
    dec->frm_grp = NULL;	//缓冲区组对象
    dec->pkt_done = 0;		//标志位，表示当前数据包是否已被成功送入解码器或处理完成
    dec->dec_frame = NULL;	//解码后的输出帧指针
    return dec;
}

//释放所有已分配的硬件与内存资源
void mpp_decoder_destroy(MppDecoder *dec) {

    //防御性检查，若传入空指针，直接返回，避免崩溃
    if (!dec) return;

    //销毁解码器核心上下文
    if (dec->dec_ctx) {
        mpp_destroy(dec->dec_ctx); //mpp_destroy释放硬件解码器上下文所有资源，包括内部状态，缓冲区等
        dec->dec_ctx = NULL;	//置空，防止悬垂指针
    }

    //释放输出帧缓冲区组
    if (dec->frm_grp) {
	//归还由 mpp_buffer_group_get_internal 创建的ION内存池
        mpp_buffer_group_put(dec->frm_grp);
        dec->frm_grp = NULL;
    }

    //释放残留的解码输出帧
    if (dec->dec_frame) {
        //若还有未处理完的解码帧，释放其资源
        //传递二级指针，函数内会将 dec->dec_frame置为 NULL
        mpp_frame_deinit(&dec->dec_frame);
        //调用后dec->dec_frame已经是 NULL，为了保险再次置空
        dec->dec_frame = NULL;
    }

    //释放结构体自身内存
    free(dec);
}

//将 FFmpeg 数据包 (AVPacket) 转换为 MPP 硬件解码器可接收的 MppPacket。
int mpp_decoder_packet_init(MppDecoder *dec, AVPacket *av_packet) {
    // 创建 MPP 数据包，并直接指向 AVPacket 中的数据缓冲区。
    dec->ret = mpp_packet_init(&dec->dec_packet, av_packet->data, av_packet->size);
    
    // 检查返回状态，非0 表示初始化失败（例如内存不足或参数无效）。
    if (dec->ret) {
        // 使用 FFmpeg 日志输出错误信息。
        av_log(NULL, AV_LOG_ERROR, "mpp_packet_init failed\n");
        return 0; // 返回 0 给调用者表明包准备失败，需要跳过当前帧或重试。
    }

    // 将原始包中的显示时间戳 (Presentation Time Stamp) 复制给 MPP 包。
    // 时间戳对于编码器码率控制或音视频同步不是必需的，但保留它有助于调试和后续处理。
    mpp_packet_set_pts(dec->dec_packet, av_packet->pts);

    return 1; // 准备完成，调用者可以紧接着调用 mpp_decoder_decode()。
}

int mpp_decoder_init(MppDecoder *dec) {
    //mpp_create创建解码器上下文dec_ctx和接口函数表dec_mpi
    dec->ret = mpp_create(&dec->dec_ctx, &dec->dec_mpi);

    // 检查返回值是否不等于 MPP_OK（0），若不等于表示创建失败
    if (MPP_OK != dec->ret) {
        printf("[Mpp_Init] mpp_create failed\n"); // 打印错误日志
        return 0; //返回 0 表示初始化失败
    }

    //设置即将发送的控制命令，解析器自动分割模式
    //如果输入帧被分割成多个slice，自动将它们拼接成一个完整帧再输出
    dec->mpi_cmd = MPP_DEC_SET_PARSER_SPLIT_MODE;

    //将need_split的地址作为参数传递，need_split初始值为 0，表示不启用拆分
    dec->param = &dec->need_split;

    // 通过解码器接口发送控制命令，配置自动分割行为
    dec->ret = dec->dec_mpi->control(dec->dec_ctx, dec->mpi_cmd, dec->param);

    // 检查控制命令是否执行成功
    if (MPP_OK != dec->ret) {
        printf("[Mpp_Init] mpi->control failed\n");
        return 0;
    }

    // 以下开始设置输入阻塞模式
    dec->mpi_cmd = MPP_SET_INPUT_BLOCK; // 命令字：设置输入为阻塞模式
    dec->param = &dec->need_split; // 复用 need_split 的地址作为参数（该命令通常忽略参数值）
    dec->ret = dec->dec_mpi->control(dec->dec_ctx, dec->mpi_cmd, dec->param);
    if (MPP_OK != dec->ret) {
        printf("[Mpp_Init] mpi->control failed\n");
        return 0;
    }

    // 初始化硬件解码器，绑定上下文类型为解码MPP_CTX_DEC
    // 并指定编码格式为 H.264 MPP_VIDEO_CodingAVC
    dec->ret = mpp_init(dec->dec_ctx, MPP_CTX_DEC, dec->type);
    if (MPP_OK != dec->ret) {
        printf("[Mpp_Init] mpp_init failed\n");
        return 0;
    }

    return 1; // 所有步骤成功，返回 1 表示初始化完成
}

//将 FFmpeg 数据包 AVPacket 转换为 MPP 硬件解码器可接收的 MppPacket
int mpp_decoder_group_init(MppDecoder *dec, AVPacket *av_packet) {

    //先将 FFmpeg数据包转换为 MPP 内部包，失败则返回 0
    if (!mpp_decoder_packet_init(dec, av_packet))
        return 0;

    //状态标志，表示当前包是否已被成功送入解码器或已完成 info_change
    dec->pkt_done = 0;

    //尝试将转换后的数据包送入(写入)硬件解码器
    if (!dec->pkt_done) {
        dec->ret = dec->dec_mpi->decode_put_packet(dec->dec_ctx, dec->dec_packet);
        if (MPP_OK == dec->ret)          // 送入成功
            dec->pkt_done = 1;

	// 解码器内部缓冲区满，需要先取出解码帧再重试
        else if (dec->ret == MPP_ERR_BUFFER_FULL) {
            printf("[MPP Decode] Buffer full, waiting...\n");
            dec->pkt_done = 1;          // 标记为已尝试（后续循环会先取帧）
        } else {
            // 其他错误，打印错误码
            printf("[MPP Decode] decode_put_packet failed: %d\n", dec->ret);
        }
    }

    // 循环获取解码输出帧，直到出现 info_change 或出错
    do {
        dec->pkt_done = 0;

        // 安全释放之前残留的解码帧
        if (dec->dec_frame) {
            mpp_frame_deinit(&dec->dec_frame);
            dec->dec_frame = NULL;
        }
        // 从解码器获取一帧输出
        dec->ret = dec->dec_mpi->decode_get_frame(dec->dec_ctx, &dec->dec_frame);
        if (MPP_ERR_TIMEOUT == dec->ret) {
            // 等待超时，没有立即可用的帧，稍作休眠后继续尝试
            usleep(1000);
            continue;
        }
        if (MPP_OK != dec->ret) {
            // 获取失败，跳出循环
            printf("[MPP Decode] decode_get_frame failed\n");
            break;
        }
        // 成功拿到帧
        if (dec->dec_frame) {
            // 检查帧是否携带信息变化标志，表示 SPS/PPS 被解析
            if (mpp_frame_get_info_change(dec->dec_frame)) {

                //从帧信息中读取真实的宽、高、stride 等参数
                dec->width = mpp_frame_get_width(dec->dec_frame);
                dec->height = mpp_frame_get_height(dec->dec_frame);
                dec->hor_stride = mpp_frame_get_hor_stride(dec->dec_frame);
                dec->ver_stride = mpp_frame_get_ver_stride(dec->dec_frame);

                // 获取每帧所需的缓冲区大小,用于分配内存池
                RK_U32 buf_size = mpp_frame_get_buf_size(dec->dec_frame);

                // 若帧缓冲区组尚未创建，则新建一个 ION 内存池
                if (NULL == dec->frm_grp) {
                    dec->ret = mpp_buffer_group_get_internal(&dec->frm_grp, MPP_BUFFER_TYPE_ION);
                    if (dec->ret) {
                        printf("get mpp buffer group failed\n");
                        break;
                    }
                    // 将创建的缓冲区组注册给解码器，使其用于输出帧的存储
                    dec->ret = dec->dec_mpi->control(dec->dec_ctx, MPP_DEC_SET_EXT_BUF_GROUP, dec->frm_grp);
                    if (dec->ret) {
                        printf("set buffer group failed\n");
                        break;
                    }
                } else {
                    // 如果缓冲区组已存在，清空它以便重新配置
                    dec->ret = mpp_buffer_group_clear(dec->frm_grp);
                    if (dec->ret) {
                        printf("clear buffer group failed\n");
                        break;
                    }
                }

                // 限制缓冲区池中的 buffer 数量10 ，防止内存占用过大
                dec->ret = mpp_buffer_group_limit_config(dec->frm_grp, buf_size, 10);
                if (dec->ret) {
                    printf("[MPP Decode] mpp_buffer_group_limit_config failed\n");
                    dec->pkt_done = 0;
                    break;
                }

                // 通知解码器，信息变化已处理完毕，可以继续正常解码
                dec->dec_mpi->control(dec->dec_ctx, MPP_DEC_SET_INFO_CHANGE_READY, NULL);
                dec->pkt_done = 1; // 标记 info_change 处理完成，准备退出循环
            }
        }
        if (dec->pkt_done == 1)
            break;
    } while (1);

    // 打印最终确定的视频参数
    printf("[MPP INFO]  width: %u height: %u hor_stride: %u ver_stride: %u\n",
           dec->width, dec->height, dec->hor_stride, dec->ver_stride);
    return dec->pkt_done; // 返回最终状态，1 表示成功，0 表示中途失败
}

//执行一次硬件解码操作，将之前通过 mpp_decoder_packet_init 准备好的 MPP 数据包
int mpp_decoder_decode(MppDecoder *dec) {
    dec->pkt_done = 0;  // 重置完成标志

    
    if (!dec->pkt_done) {  
        dec->ret = dec->dec_mpi->decode_put_packet(dec->dec_ctx, dec->dec_packet); //将数据包送入解码器
        if (MPP_OK == dec->ret) {
            dec->pkt_done = 1;   // 送入成功
        } else if (dec->ret == MPP_ERR_BUFFER_FULL) {
            // 解码器输入缓冲区已满，需要先取走一些解码帧
            printf("[MPP Decode] Buffer full, waiting...\n");
            dec->pkt_done = 1;   // 标记为已尝试（后续循环会尝试取帧）
        } else {
            // 其他错误（如参数无效、硬件错误等）
            printf("[MPP Decode] decode_put_packet failed\n");
        }
    }

    // 循环获取解码输出帧，直到拿到有效帧或出错
    do {
        dec->pkt_done = 0;  // 重置状态
        dec->ret = dec->dec_mpi->decode_get_frame(dec->dec_ctx, &dec->dec_frame);  //从硬件解码器中取出一个已解码的视频帧
        if (MPP_ERR_TIMEOUT == dec->ret) {
            // 没有可用帧，等待 1ms 后继续尝试
            usleep(1000);
            continue;
        }
        if (MPP_OK != dec->ret) {
            // 获取失败
            printf("[MPP Decode] decode_get_frame failed\n");
            break;
        }

        // 成功获取到一个帧（dec->dec_frame 非空）
        if (dec->dec_frame) {
            // 检查帧是否携带信息变化标志
            // 如果出现，说明码流参数发生变化，需要重新调用 group_init
            if (mpp_frame_get_info_change(dec->dec_frame)) {
                printf("[MPP Decode] frame info change, please call group_init again\n");
                return 0;  // 返回失败，提示上层需要重新初始化
            }

            // 检查帧是否包含硬件报告的错误信息
            RK_U32 err_info = mpp_frame_get_errinfo(dec->dec_frame);
            if (err_info) {
                printf("[MPP Decode] decode_get_frame unknown error\n");
                return 0;  // 帧数据有误，返回失败
            }

            // 正常获取到一帧，标记完成
            dec->pkt_done = 1;
        }

        if (dec->pkt_done == 1)
            break;
    } while (1);

    return dec->pkt_done;  // 返回 1 成功，0 失败
}

//将解码后的 YUV 帧写入文件  NV12格式原始数据
int mpp_decoder_write_file(MppDecoder *dec, FILE *f) {
    MppFrameFormat fmt = MPP_FMT_YUV420SP; // 期望的帧格式 NV12
    RK_U8 *base = NULL;                     // 帧数据起始地址
    MppBuffer buffer = NULL;                // MPP 缓冲区对象

    //当前没有解码帧，直接返回失败
    if (!dec->dec_frame) return 0;

    // 获取实际帧格式  
    fmt = mpp_frame_get_fmt(dec->dec_frame);
    (void)fmt;  // 显式标记 fmt 已使用，消除编译警告

    // 获取帧对应的MppBuffer  包含实际内存指针和大小
    buffer = mpp_frame_get_buffer(dec->dec_frame);
    if (NULL == buffer)
        return 0; // 无法获取缓冲区

    // 拿到缓冲区的 CPU 可访问地址
    base = (RK_U8 *)mpp_buffer_get_ptr(buffer);

    RK_U32 i;
    // 亮度平面起始位置
    RK_U8 *base_y = base;
    // 色度平面起始位置：跳过整个亮度区域（stride × ver_stride 字节）
    // 注意 NV12 格式中色度紧跟亮度之后
    RK_U8 *base_c = base + dec->hor_stride * dec->ver_stride;

    // 写入亮度 Y：按行写入，每行只写有效宽度 width，跳过 stride 多余的填充
    for (i = 0; i < dec->height; i++, base_y += dec->hor_stride) {
        fwrite(base_y, 1, dec->width, f);
    }

    // 写入色度 UV：高度为 height/2（因为 UV 是 2x2 共享）
    // 同样每行只写 width 字节（UV 交错，每像素对占 2 字节，但我们直接按字节写）
    for (i = 0; i < dec->height / 2; i++, base_c += dec->hor_stride) {
        fwrite(base_c, 1, dec->width, f);
    }

    // 帧数据已写入文件，释放当前解码帧的缓冲区引用
    mpp_frame_deinit(&dec->dec_frame);
    dec->dec_frame = NULL; // 显式清空指针，避免重复释放
    return 1;
}

//获取解码器当前视频帧的几何信息
RK_U32 mpp_decoder_get_hor(const MppDecoder *dec) { return dec->hor_stride; }
RK_U32 mpp_decoder_get_ver(const MppDecoder *dec) { return dec->ver_stride; }
RK_U32 mpp_decoder_get_width(const MppDecoder *dec) { return dec->width; }
RK_U32 mpp_decoder_get_height(const MppDecoder *dec) { return dec->height; }

//安全释放解码帧，并在释放后将指针置 NULL
void mpp_decoder_frame_deinit(MppDecoder *dec) {
    if (dec->dec_frame) {
        mpp_frame_deinit(&dec->dec_frame); // 内部会释放缓冲区引用并将 dec_frame 置 NULL
        dec->dec_frame = NULL;             // 二次保险
    }
}