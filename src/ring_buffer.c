#include "ring_buffer.h"
#include <stdlib.h>
#include <string.h>

int ring_buffer_init(RingBuffer *rb, int cap) {
    rb->data = calloc(cap, sizeof(uint8_t*));
    rb->sizes = calloc(cap, sizeof(size_t));
    rb->pts = calloc(cap, sizeof(int64_t));
    if (!rb->data || !rb->sizes || !rb->pts) return -1;
    rb->capacity = cap;
    rb->head = rb->tail = rb->count = 0;
    pthread_mutex_init(&rb->lock, NULL);
    pthread_cond_init(&rb->not_empty, NULL);
    pthread_cond_init(&rb->not_full, NULL);
    return 0;
}

void ring_buffer_destroy(RingBuffer *rb) {
    pthread_mutex_lock(&rb->lock);
    while (rb->count > 0) {
        free(rb->data[rb->head]);
        rb->head = (rb->head + 1) % rb->capacity;
        rb->count--;
    }
    free(rb->data); free(rb->sizes); free(rb->pts);
    pthread_mutex_unlock(&rb->lock);
    pthread_mutex_destroy(&rb->lock);
    pthread_cond_destroy(&rb->not_empty);
    pthread_cond_destroy(&rb->not_full);
}

int ring_buffer_put(RingBuffer *rb, const uint8_t *pkt, size_t size, int64_t pts) {
    pthread_mutex_lock(&rb->lock);
    // 满则覆盖最旧数据
    if (rb->count == rb->capacity) {
        free(rb->data[rb->head]);
        rb->head = (rb->head + 1) % rb->capacity;
        rb->count--;
    }
    uint8_t *copy = malloc(size);
    if (!copy) { pthread_mutex_unlock(&rb->lock); return -1; }
    memcpy(copy, pkt, size);
    rb->data[rb->tail] = copy;
    rb->sizes[rb->tail] = size;
    rb->pts[rb->tail] = pts;
    rb->tail = (rb->tail + 1) % rb->capacity;
    rb->count++;
    pthread_cond_signal(&rb->not_empty);
    pthread_mutex_unlock(&rb->lock);
    return 0;
}

int ring_buffer_get(RingBuffer *rb, uint8_t **data, size_t *size, int64_t *pts) {
    pthread_mutex_lock(&rb->lock);
    while (rb->count == 0) pthread_cond_wait(&rb->not_empty, &rb->lock);
    *data = rb->data[rb->head];
    *size = rb->sizes[rb->head];
    *pts = rb->pts[rb->head];
    rb->head = (rb->head + 1) % rb->capacity;
    rb->count--;
    pthread_cond_signal(&rb->not_full);
    pthread_mutex_unlock(&rb->lock);
    return 0;
}

int ring_buffer_get_all(RingBuffer *rb, uint8_t ***data_arr, size_t **size_arr, int64_t **pts_arr, int *count) {
    pthread_mutex_lock(&rb->lock);
    *count = rb->count;
    *data_arr = malloc(*count * sizeof(uint8_t*));
    *size_arr = malloc(*count * sizeof(size_t));
    *pts_arr = malloc(*count * sizeof(int64_t));
    int idx = rb->head;
    for (int i = 0; i < *count; i++) {
        (*data_arr)[i] = rb->data[idx];
        (*size_arr)[i] = rb->sizes[idx];
        (*pts_arr)[i] = rb->pts[idx];
        idx = (idx + 1) % rb->capacity;
    }
    rb->head = rb->tail = rb->count = 0;
    pthread_cond_signal(&rb->not_full);
    pthread_mutex_unlock(&rb->lock);
    return 0;
}

void ring_buffer_clear(RingBuffer *rb) {
    pthread_mutex_lock(&rb->lock);
    while (rb->count > 0) {
        free(rb->data[rb->head]);
        rb->head = (rb->head + 1) % rb->capacity;
        rb->count--;
    }
    pthread_mutex_unlock(&rb->lock);
}

// 释放最旧的一半数据
void ring_buffer_trim(RingBuffer *rb) {
    pthread_mutex_lock(&rb->lock);
    int to_remove = rb->count / 2;
    for (int i = 0; i < to_remove; i++) {
        free(rb->data[rb->head]);
        rb->head = (rb->head + 1) % rb->capacity;
        rb->count--;
    }
    pthread_cond_signal(&rb->not_full);
    pthread_mutex_unlock(&rb->lock);
}