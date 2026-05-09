cmake_minimum_required(VERSION 3.10)

# 项目名称
project(rk3588)

# 强制使用 C99 标准，并设置为必需
set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

# 添加全局 C 编译选项
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wall -O2 -pthread -mcpu=cortex-a76.cortex-a55 -ffast-math")

# 寻找 pkg-config 程序，用于获取第三方库的编译/链接参数
find_package(PkgConfig REQUIRED)

# 通过 pkg-config 查找 FFmpeg 的多个组件库，要求必须找到
pkg_check_modules(FFMPEG REQUIRED libavformat libavcodec libavutil libswscale libavdevice)

# 添加全局头文件搜索路径
include_directories(
    ${CMAKE_SOURCE_DIR}/src             # 项目源码根目录
    ${CMAKE_SOURCE_DIR}/src/ffmpeg      # FFmpeg 采集模块
    ${CMAKE_SOURCE_DIR}/src/mpp         # MPP 编解码模块
    ${CMAKE_SOURCE_DIR}/src/queue       # 队列模块（仅头文件）
    /usr/include                        # 系统标准头文件目录
    ${FFMPEG_INCLUDE_DIRS}              # pkg-config 提供的 FFmpeg 头文件路径
)

# 添加链接时搜索库文件的目录
link_directories(
    /usr/lib
    /usr/lib/aarch64-linux-gnu          # ARM64 系统的库目录
)

# 设置所有目标都要链接的公共库列表
set(LINK_LIBS
    rockchip_mpp                       # Rockchip 多媒体处理平台库
    ${FFMPEG_LIBRARIES}                # pkg-config 返回的 FFmpeg 库列表
    pthread                            # POSIX 线程库
    m                                  # 数学库
)

# 构建目标 test：多线程采集→解码→编码演示程序
add_executable(test
    src/test.c
    src/ffmpeg/ffmpeg_getframe.c
    src/mpp/mpp_decoder.c
    src/mpp/mpp_encoder.c 
    src/queue/queue.h                  # 头文件
)
target_link_libraries(test ${LINK_LIBS})

# 构建目标 encoder_demo：单线程采集→解码→编码示例
add_executable(encoder_demo
    src/encode_demo.c
    src/ffmpeg/ffmpeg_getframe.c
    src/mpp/mpp_decoder.c
    src/mpp/mpp_encoder.c
)
target_link_libraries(encoder_demo ${LINK_LIBS})

# 构建目标 decoder_demo：单线程采集→解码→存 YUV 文件示例
add_executable(decoder_demo
    src/decode_demo.c
    src/ffmpeg/ffmpeg_getframe.c
    src/mpp/mpp_decoder.c
)
target_link_libraries(decoder_demo ${LINK_LIBS})