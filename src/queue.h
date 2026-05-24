#ifndef QUEUE_H_
#define QUEUE_H_

#include <pthread.h>

#define QUEUE_SIZE 30

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    void *buffer[QUEUE_SIZE];
    int head, tail;
    pthread_mutex_t lock;
} CircularQueue;

static inline void queue_init(CircularQueue *q) {
    q->head = q->tail = 0;
    pthread_mutex_init(&q->lock, NULL);
}

static inline void queue_destroy(CircularQueue *q) {
    pthread_mutex_destroy(&q->lock);
}

static inline int queue_push(CircularQueue *q, void *in) {
    pthread_mutex_lock(&q->lock);
    int next_tail = (q->tail + 1) % QUEUE_SIZE;
    if (next_tail == q->head) {
        pthread_mutex_unlock(&q->lock);
        return 0;
    }
    q->buffer[q->tail] = in;
    q->tail = next_tail;
    pthread_mutex_unlock(&q->lock);
    return 1;
}

static inline int queue_pop(CircularQueue *q, void **out) {
    pthread_mutex_lock(&q->lock);
    if (q->head == q->tail) {
        pthread_mutex_unlock(&q->lock);
        return 0;
    }
    *out = q->buffer[q->head];
    q->head = (q->head + 1) % QUEUE_SIZE;
    pthread_mutex_unlock(&q->lock);
    return 1;
}

#ifdef __cplusplus
}
#endif
#endif