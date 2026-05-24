#include "event_manager.h"
#include "mp4_recorder.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

static RingBuffer hist_buf;
static EventConfig g_cfg;
static int event_state = 0;          // 0=空闲, 1=前录, 2=后录
static int64_t event_start_pts = -1;
static MP4Recorder *active_recorder = NULL;
static int post_frames = 0;
static int codec_id = 0, width = 0, height = 0, fps = 0;
static uint8_t *extradata = NULL;
static size_t extradata_size = 0;
static int64_t local_pts = 0;
static EventType current_event_type = EVENT_NONE;

void event_manager_init(EventConfig cfg) {
    g_cfg = cfg;
    ring_buffer_init(&hist_buf, RING_CAPACITY);
}

void event_manager_set_codec_info(int c_id, int w, int h, int f,
                                  const uint8_t *ext, size_t ext_sz) {
    codec_id = c_id;
    width = w; height = h; fps = f;
    if (ext && ext_sz > 0) {
        if (extradata) free(extradata);
        extradata = malloc(ext_sz);
        memcpy(extradata, ext, ext_sz);
        extradata_size = ext_sz;
        printf("[EVENT] Extradata updated: %zu bytes\n", extradata_size);
    }
}

void event_manager_feed_packet(const uint8_t *data, size_t size, int64_t pts) {
    ring_buffer_put(&hist_buf, data, size, pts);
}

void event_manager_report_falling(EventType type, int64_t pts) {
    if (type == EVENT_NONE || event_state != 0) return;
    current_event_type = type;
    printf("[EVENT] Triggered at pts=%ld, type=%d\n", pts, type);
    event_state = 1;
    event_start_pts = pts;
    local_pts = 0;
}

int event_is_recording() { return (event_state == 2); }
MP4Recorder *event_get_recorder() { return active_recorder; }

static void start_post_recording() {
    char filename[128];
    
    if (current_event_type == EVENT_FALLING) {
        snprintf(filename, sizeof(filename), "falling_%ld.mp4", event_start_pts);
    } else if (current_event_type == EVENT_NO_HELMET) {
        snprintf(filename, sizeof(filename), "no_helmet_%ld.mp4", event_start_pts);
    } else {
        snprintf(filename, sizeof(filename), "event_%ld.mp4", event_start_pts);
    }

    active_recorder = mp4_recorder_create(filename, width, height, fps,
                                          extradata, extradata_size, codec_id);
    if (!active_recorder) {
        printf("[EVENT] ERROR: mp4_recorder_create failed!\n");
        event_state = 0;
        return;
    }

    uint8_t **data_arr; size_t *size_arr; int64_t *pts_arr; int count;
    ring_buffer_get_all(&hist_buf, &data_arr, &size_arr, &pts_arr, &count);

    printf("[EVENT] Pre-record packets: %d\n", count);
    local_pts = 0;
    int64_t pre_boundary = event_start_pts - g_cfg.pre_record_sec * 1000000LL;
    int written_pre = 0;
    for (int i = 0; i < count; i++) {
        if (pts_arr[i] >= pre_boundary && pts_arr[i] <= event_start_pts) {
            mp4_recorder_write_packet(active_recorder, data_arr[i], size_arr[i], local_pts++);
            written_pre++;
        }
        free(data_arr[i]);
    }
    free(data_arr); free(size_arr); free(pts_arr);
    printf("[EVENT] Pre-record written: %d packets\n", written_pre);

    post_frames = g_cfg.post_record_sec * fps;
    printf("[EVENT] Post-record frames set to: %d\n", post_frames);
    event_state = 2;
}

void event_manager_tick() {
    if (event_state == 0) return;
    if (event_state == 1) {
        start_post_recording();
    }
}

void event_write_packet(const uint8_t *data, size_t size) {
    if (event_state != 2 || !active_recorder) return;

    if (post_frames > 0) {
        mp4_recorder_write_packet(active_recorder, data, size, local_pts++);
        post_frames--;
        if (post_frames % 100 == 0)
            printf("[EVENT] Post-record remaining: %d\n", post_frames);
    }

    if (post_frames <= 0) {
        mp4_recorder_close(active_recorder);
        active_recorder = NULL;
        printf("[EVENT] Recording finished.\n");
        event_state = 0;
        ring_buffer_clear(&hist_buf);
    }
}

void event_manager_trim() {
    ring_buffer_trim(&hist_buf);
}
