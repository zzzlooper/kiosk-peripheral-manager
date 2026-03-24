#ifndef APP_H
#define APP_H

#include <pthread.h>
#include <signal.h>

#include "config.h"
#include "event.h"
#include "logger.h"
#include "peripheral.h"
#include "queue.h"

typedef struct app {
    app_config_t config;
    logger_t logger;
    queue_t event_queue;
    peripheral_t peripherals[3];
    pthread_t hotplug_thread;
    pthread_t dispatcher_thread;
    pthread_mutex_t sequence_mutex;
    unsigned int next_print_job_id;
    volatile sig_atomic_t shutdown_requested;
    int inotify_fd;
    int logger_ready;
    int queue_ready;
    int sequence_ready;
    int hotplug_started;
    int dispatcher_started;
} app_t;

int app_init(app_t *app, const char *config_path);
int app_run(app_t *app);
void app_request_shutdown(app_t *app);
void app_destroy(app_t *app);
int app_is_shutting_down(app_t *app);
int app_queue_event(app_t *app, const event_t *event);
peripheral_t *app_get_peripheral(app_t *app, device_type_t type);
peripheral_t *app_find_peripheral_by_name(app_t *app, const char *name);
int app_submit_card_auth(app_t *app, const char *amount, const char *txn_id);
int app_submit_print_job(app_t *app, const char *message);

#endif
