#ifndef RING_BUFFER_H
#define RING_BUFFER_H

#include <stdint.h>
#include <pthread.h>

#define RING_CAPACITY (30 * 90)   // 60秒缓存，确保前后录像完整

typedef struct {
    uint8_t **data;
    size_t *sizes;
    int64_t *pts;
    int capacity;
    int head, tail, count;
    pthread_mutex_t lock;
    pthread_cond_t not_empty, not_full;
} RingBuffer;

int ring_buffer_init(RingBuffer *rb, int capacity);
void ring_buffer_destroy(RingBuffer *rb);
int ring_buffer_put(RingBuffer *rb, const uint8_t *pkt, size_t size, int64_t pts);
int ring_buffer_get(RingBuffer *rb, uint8_t **data, size_t *size, int64_t *pts);
int ring_buffer_get_all(RingBuffer *rb, uint8_t ***data_arr, size_t **size_arr, int64_t **pts_arr, int *count);
void ring_buffer_clear(RingBuffer *rb);
void ring_buffer_trim(RingBuffer *rb);

#endif