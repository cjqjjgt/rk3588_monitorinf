// event_manager.h
#ifndef EVENT_MANAGER_H
#define EVENT_MANAGER_H

#include "ring_buffer.h"
#include <stdint.h>

struct MP4Recorder;

typedef enum { EVENT_NONE = 0, EVENT_FALLING = 1, EVENT_NO_HELMET = 2 } EventType;

typedef struct {
    int pre_record_sec;
    int post_record_sec;
} EventConfig;

void event_manager_init(EventConfig cfg);
void event_manager_set_codec_info(int c_id, int w, int h, int f,
                                  const uint8_t *ext, size_t ext_sz);
void event_manager_feed_packet(const uint8_t *data, size_t size, int64_t pts);
void event_manager_report_falling(EventType type, int64_t pts);
int event_is_recording();
struct MP4Recorder *event_get_recorder();
void event_manager_tick();
void event_manager_trim();
void event_write_packet(const uint8_t *data, size_t size);

#endif
