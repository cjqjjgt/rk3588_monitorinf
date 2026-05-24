#ifndef MP4_RECORDER_H
#define MP4_RECORDER_H

#include <stdint.h>
#include <libavformat/avformat.h>

typedef struct MP4Recorder MP4Recorder;

MP4Recorder *mp4_recorder_create(const char *filename, int width, int height, int fps,
                                 const uint8_t *extradata, size_t extradata_size, int codec_id);
int mp4_recorder_write_packet(MP4Recorder *rec, const uint8_t *data, size_t size, int64_t pts);
void mp4_recorder_close(MP4Recorder *rec);

#endif