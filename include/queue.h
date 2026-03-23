#ifndef QUEUE_H
#define QUEUE_H

#include <pthread.h>
#include <stddef.h>

#include "event.h"

typedef struct {
    event_t *items;
    size_t capacity;
    size_t head;
    size_t tail;
    size_t count;
    int shutting_down;
    pthread_mutex_t mutex;
    pthread_cond_t not_empty;
    pthread_cond_t not_full;
} queue_t;

int queue_init(queue_t *queue, size_t capacity);
void queue_destroy(queue_t *queue);
int queue_push(queue_t *queue, const event_t *event);
int queue_pop(queue_t *queue, event_t *event);
void queue_shutdown(queue_t *queue);

#endif
