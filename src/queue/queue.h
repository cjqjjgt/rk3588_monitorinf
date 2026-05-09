#ifndef QUEUE_H_
#define QUEUE_H_

#ifndef QUEUE_SIZE
#define QUEUE_SIZE 5
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    void *buffer[QUEUE_SIZE];
    int head;
    int tail;
} CircularQueue;

// 入队，成功返回1，队列满返回0
static int queue_push(CircularQueue *q, void *in) {
    int next_tail = (q->tail + 1) % QUEUE_SIZE;
    if (next_tail == q->head) {
        return 0;
    }
    q->buffer[q->tail] = in;
    q->tail = next_tail;
    return 1;
}

// 出队，成功返回1，队列空返回0
static int queue_pop(CircularQueue *q, void **out) {
    if (q->head == q->tail)
        return 0;
    *out = q->buffer[q->head];
    q->head = (q->head + 1) % QUEUE_SIZE;
    return 1;
}

#ifdef __cplusplus
}
#endif

#endif /* QUEUE_H_ */