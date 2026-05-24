cmake_minimum_required(VERSION 3.10)
project(zhi_an_gong_dun)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wall -O2 -pthread")

find_package(PkgConfig REQUIRED)
pkg_check_modules(FFMPEG REQUIRED libavformat libavcodec libavutil libswscale libavdevice)

include_directories(${CMAKE_SOURCE_DIR}/src /usr/include ${FFMPEG_INCLUDE_DIRS})
link_directories(/usr/lib /usr/lib/aarch64-linux-gnu)

set(LINK_LIBS rockchip_mpp ${FFMPEG_LIBRARIES} rga rknnrt pthread m dl)

add_executable(zhi_an_gong_dun
    src/main.c
    src/ffmpeg_getframe.c
    src/mpp_decoder.c
    src/mpp_encoder.c
    src/rga_convert.c
    src/ring_buffer.c
    src/mp4_recorder.c
    src/event_manager.c
    src/detect.c
)
target_link_libraries(zhi_an_gong_dun ${LINK_LIBS})