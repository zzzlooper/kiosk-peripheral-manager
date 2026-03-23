#include "queue.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

int queue_init(queue_t *queue, size_t capacity)
{
    if (queue == NULL || capacity == 0U) {
        errno = EINVAL;
        return -1;
    }

    memset(queue, 0, sizeof(*queue));
    queue->items = calloc(capacity, sizeof(event_t));
    if (queue->items == NULL) {
        return -1;
    }

    queue->capacity = capacity;

    if (pthread_mutex_init(&queue->mutex, NULL) != 0 ||
        pthread_cond_init(&queue->not_empty, NULL) != 0 ||
        pthread_cond_init(&queue->not_full, NULL) != 0) {
        free(queue->items);
        queue->items = NULL;
        errno = EINVAL;
        return -1;
    }

    return 0;
}

void queue_destroy(queue_t *queue)
{
    if (queue == NULL) {
        return;
    }

    free(queue->items);
    queue->items = NULL;
    pthread_mutex_destroy(&queue->mutex);
    pthread_cond_destroy(&queue->not_empty);
    pthread_cond_destroy(&queue->not_full);
}

int queue_push(queue_t *queue, const event_t *event)
{
    if (queue == NULL || event == NULL) {
        errno = EINVAL;
        return -1;
    }

    pthread_mutex_lock(&queue->mutex);
    while (!queue->shutting_down && queue->count == queue->capacity) {
        pthread_cond_wait(&queue->not_full, &queue->mutex);
    }

    if (queue->shutting_down) {
        pthread_mutex_unlock(&queue->mutex);
        errno = ECANCELED;
        return -1;
    }

    queue->items[queue->tail] = *event;
    queue->tail = (queue->tail + 1U) % queue->capacity;
    queue->count++;
    pthread_cond_signal(&queue->not_empty);
    pthread_mutex_unlock(&queue->mutex);
    return 0;
}

int queue_pop(queue_t *queue, event_t *event)
{
    if (queue == NULL || event == NULL) {
        errno = EINVAL;
        return -1;
    }

    pthread_mutex_lock(&queue->mutex);
    while (!queue->shutting_down && queue->count == 0U) {
        pthread_cond_wait(&queue->not_empty, &queue->mutex);
    }

    if (queue->count == 0U && queue->shutting_down) {
        pthread_mutex_unlock(&queue->mutex);
        errno = ECANCELED;
        return -1;
    }

    *event = queue->items[queue->head];
    queue->head = (queue->head + 1U) % queue->capacity;
    queue->count--;
    pthread_cond_signal(&queue->not_full);
    pthread_mutex_unlock(&queue->mutex);
    return 0;
}

void queue_shutdown(queue_t *queue)
{
    if (queue == NULL) {
        return;
    }

    pthread_mutex_lock(&queue->mutex);
    queue->shutting_down = 1;
    pthread_cond_broadcast(&queue->not_empty);
    pthread_cond_broadcast(&queue->not_full);
    pthread_mutex_unlock(&queue->mutex);
}
