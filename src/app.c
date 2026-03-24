#include "app.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "card_reader.h"
#include "hotplug.h"
#include "printer.h"
#include "scanner.h"
#include "util.h"

static void log_simple(app_t *app, log_level_t level, const char *component, const char *event)
{
    logger_log_fields(&app->logger, level, component, event, 0, NULL);
}

static int parse_amount_and_txn(const char *payload, char *amount, size_t amount_size, char *txn_id, size_t txn_id_size)
{
    const char *separator;

    if (strncmp(payload, "PAY:", 4) != 0) {
        return -1;
    }

    separator = strchr(payload + 4, ':');
    if (separator == NULL) {
        return -1;
    }

    snprintf(amount, amount_size, "%.*s", (int)(separator - (payload + 4)), payload + 4);
    util_copy_string(txn_id, txn_id_size, separator + 1);
    if (amount[0] == '\0' || txn_id[0] == '\0') {
        return -1;
    }

    return 0;
}

static void handle_scan_event(app_t *app, const event_t *event)
{
    logger_log_fields(&app->logger,
                      LOG_LEVEL_INFO,
                      "scanner",
                      "scan_received",
                      2,
                      (log_field_t[]){LOG_FIELD_STR("device", event->device_name),
                                      LOG_FIELD_STR("payload", event->payload)});

    if (strncmp(event->payload, "PAY:", 4) == 0) {
        char amount[64];
        char txn_id[64];

        if (parse_amount_and_txn(event->payload, amount, sizeof(amount), txn_id, sizeof(txn_id)) == 0) {
            app_submit_card_auth(app, amount, txn_id);
        } else {
            logger_log_fields(&app->logger,
                              LOG_LEVEL_WARN,
                              "dispatcher",
                              "invalid_payment_scan",
                              1,
                              (log_field_t[]){LOG_FIELD_STR("payload", event->payload)});
        }
        return;
    }

    if (strncmp(event->payload, "PRINT:", 6) == 0 && event->payload[6] != '\0') {
        app_submit_print_job(app, event->payload + 6);
    }
}

static void handle_card_response(app_t *app, const event_t *event)
{
    logger_log_fields(&app->logger,
                      LOG_LEVEL_INFO,
                      "card_reader",
                      "response_received",
                      4,
                      (log_field_t[]){LOG_FIELD_STR("device", event->device_name),
                                      LOG_FIELD_STR("txn_id", event->id),
                                      LOG_FIELD_STR("status", event->status),
                                      LOG_FIELD_INT("amount", event->amount)});

    if (strcmp(event->status, "APPROVED") == 0) {
        char receipt[256];
        snprintf(receipt,
                 sizeof(receipt),
                 "receipt txn=%s amount=%d status=%s",
                 event->id,
                 event->amount,
                 event->status);
        app_submit_print_job(app, receipt);
    }
}

static void handle_card_timeout(app_t *app, const event_t *event)
{
    logger_log_fields(&app->logger,
                      LOG_LEVEL_ERROR,
                      "card_reader",
                      "timeout",
                      3,
                      (log_field_t[]){LOG_FIELD_STR("device", event->device_name),
                                      LOG_FIELD_STR("txn_id", event->id),
                                      LOG_FIELD_INT("amount", event->amount)});
}

static void handle_print_ack(app_t *app, const event_t *event)
{
    logger_log_fields(&app->logger,
                      LOG_LEVEL_INFO,
                      "printer",
                      "job_acknowledged",
                      2,
                      (log_field_t[]){LOG_FIELD_STR("device", event->device_name),
                                      LOG_FIELD_STR("job_id", event->id)});
}

static void handle_print_error(app_t *app, const event_t *event)
{
    logger_log_fields(&app->logger,
                      LOG_LEVEL_ERROR,
                      "printer",
                      "job_failed",
                      3,
                      (log_field_t[]){LOG_FIELD_STR("device", event->device_name),
                                      LOG_FIELD_STR("job_id", event->id),
                                      LOG_FIELD_STR("reason", event->status)});
}

static void handle_parse_error(app_t *app, const event_t *event)
{
    logger_log_fields(&app->logger,
                      LOG_LEVEL_WARN,
                      device_type_name(event->device_type),
                      "parse_error",
                      3,
                      (log_field_t[]){LOG_FIELD_STR("device", event->device_name),
                                      LOG_FIELD_STR("reason", event->status),
                                      LOG_FIELD_STR("raw", event->payload)});
}

static void *dispatcher_thread_main(void *arg)
{
    app_t *app = arg;
    event_t event;

    while (queue_pop(&app->event_queue, &event) == 0) {
        switch (event.type) {
        case EVENT_SCAN_RECEIVED:
            handle_scan_event(app, &event);
            break;
        case EVENT_CARD_RESPONSE:
            handle_card_response(app, &event);
            break;
        case EVENT_CARD_TIMEOUT:
            handle_card_timeout(app, &event);
            break;
        case EVENT_PRINT_ACK:
            handle_print_ack(app, &event);
            break;
        case EVENT_PRINT_ERROR:
            handle_print_error(app, &event);
            break;
        case EVENT_PARSE_ERROR:
            handle_parse_error(app, &event);
            break;
        default:
            break;
        }
    }

    return NULL;
}

static int init_peripherals(app_t *app)
{
    if (peripheral_init(&app->peripherals[0],
                        app,
                        app->config.scanner.name,
                        app->config.scanner.type,
                        DEV_SCANNER,
                        app->config.general.reconnect_interval_ms,
                        1000) != 0) {
        return -1;
    }
    scanner_init(&app->peripherals[0]);

    if (peripheral_init(&app->peripherals[1],
                        app,
                        app->config.card_reader.name,
                        app->config.card_reader.type,
                        DEV_CARD_READER,
                        app->config.general.reconnect_interval_ms,
                        app->config.general.card_timeout_ms) != 0) {
        return -1;
    }
    card_reader_init(&app->peripherals[1]);

    if (peripheral_init(&app->peripherals[2],
                        app,
                        app->config.printer.name,
                        app->config.printer.type,
                        DEV_PRINTER,
                        app->config.general.reconnect_interval_ms,
                        app->config.general.printer_timeout_ms) != 0) {
        return -1;
    }
    printer_init(&app->peripherals[2]);

    return 0;
}

int app_init(app_t *app, const char *config_path)
{
    memset(app, 0, sizeof(*app));
    app->inotify_fd = -1;

    if (config_load(config_path, &app->config) != 0) {
        return -1;
    }

    if (util_mkdir_p(app->config.general.device_dir, 0755) != 0) {
        return -1;
    }

    if (logger_init(&app->logger, app->config.general.log_path) != 0) {
        return -1;
    }
    app->logger_ready = 1;

    if (queue_init(&app->event_queue, (size_t)app->config.general.event_queue_size) != 0) {
        return -1;
    }
    app->queue_ready = 1;

    if (pthread_mutex_init(&app->sequence_mutex, NULL) != 0) {
        errno = EINVAL;
        return -1;
    }
    app->sequence_ready = 1;
    app->next_print_job_id = 1U;

    if (init_peripherals(app) != 0) {
        return -1;
    }

    logger_log_fields(&app->logger,
                      LOG_LEVEL_INFO,
                      "app",
                      "startup",
                      3,
                      (log_field_t[]){LOG_FIELD_STR("config", config_path),
                                      LOG_FIELD_STR("device_dir", app->config.general.device_dir),
                                      LOG_FIELD_STR("log_path", app->config.general.log_path)});
    return 0;
}

int app_is_shutting_down(app_t *app)
{
    return app != NULL && app->shutdown_requested;
}

void app_request_shutdown(app_t *app)
{
    if (app == NULL) {
        return;
    }
    app->shutdown_requested = 1;
}

int app_queue_event(app_t *app, const event_t *event)
{
    if (app == NULL) {
        errno = EINVAL;
        return -1;
    }
    return queue_push(&app->event_queue, event);
}

peripheral_t *app_get_peripheral(app_t *app, device_type_t type)
{
    size_t index;

    if (app == NULL) {
        return NULL;
    }

    for (index = 0; index < sizeof(app->peripherals) / sizeof(app->peripherals[0]); index++) {
        if (app->peripherals[index].type == type) {
            return &app->peripherals[index];
        }
    }
    return NULL;
}

peripheral_t *app_find_peripheral_by_name(app_t *app, const char *name)
{
    size_t index;

    if (app == NULL || name == NULL) {
        return NULL;
    }

    for (index = 0; index < sizeof(app->peripherals) / sizeof(app->peripherals[0]); index++) {
        if (strcmp(app->peripherals[index].name, name) == 0) {
            return &app->peripherals[index];
        }
    }
    return NULL;
}

int app_submit_card_auth(app_t *app, const char *amount, const char *txn_id)
{
    char frame[256];
    peripheral_t *card = app_get_peripheral(app, DEV_CARD_READER);

    if (card == NULL || amount == NULL || txn_id == NULL) {
        errno = EINVAL;
        return -1;
    }

    snprintf(frame, sizeof(frame), "REQ:AUTH:%s:%s\n", amount, txn_id);
    if (peripheral_enqueue_message(card, frame, txn_id, amount, 1) != 0) {
        return -1;
    }

    logger_log_fields(&app->logger,
                      LOG_LEVEL_INFO,
                      "dispatcher",
                      "auth_queued",
                      3,
                      (log_field_t[]){LOG_FIELD_STR("device", card->name),
                                      LOG_FIELD_STR("txn_id", txn_id),
                                      LOG_FIELD_STR("amount", amount)});
    return 0;
}

int app_submit_print_job(app_t *app, const char *message)
{
    char frame[512];
    char job_id[64];
    unsigned int sequence;
    peripheral_t *printer = app_get_peripheral(app, DEV_PRINTER);

    if (printer == NULL || message == NULL) {
        errno = EINVAL;
        return -1;
    }

    pthread_mutex_lock(&app->sequence_mutex);
    sequence = app->next_print_job_id++;
    pthread_mutex_unlock(&app->sequence_mutex);

    snprintf(job_id, sizeof(job_id), "%u", sequence);
    snprintf(frame, sizeof(frame), "PRINT:%s:%s\n", job_id, message);

    if (peripheral_enqueue_message(printer, frame, job_id, message, 1) != 0) {
        return -1;
    }

    logger_log_fields(&app->logger,
                      LOG_LEVEL_INFO,
                      "dispatcher",
                      "print_job_queued",
                      3,
                      (log_field_t[]){LOG_FIELD_STR("device", printer->name),
                                      LOG_FIELD_STR("job_id", job_id),
                                      LOG_FIELD_STR("message", message)});
    return 0;
}

int app_run(app_t *app)
{
    size_t index;
    sigset_t wait_set;
    sigset_t previous_set;
    int mask_installed = 0;

    sigemptyset(&wait_set);
    sigaddset(&wait_set, SIGINT);
    sigaddset(&wait_set, SIGTERM);
    if (pthread_sigmask(SIG_BLOCK, &wait_set, &previous_set) != 0) {
        errno = EINVAL;
        return -1;
    }
    mask_installed = 1;

    if (pthread_create(&app->dispatcher_thread, NULL, dispatcher_thread_main, app) != 0) {
        errno = EINVAL;
        pthread_sigmask(SIG_SETMASK, &previous_set, NULL);
        return -1;
    }
    app->dispatcher_started = 1;

    for (index = 0; index < sizeof(app->peripherals) / sizeof(app->peripherals[0]); index++) {
        if (peripheral_start(&app->peripherals[index]) != 0) {
            return -1;
        }
    }

    if (hotplug_start(app) != 0) {
        pthread_sigmask(SIG_SETMASK, &previous_set, NULL);
        return -1;
    }

    while (!app->shutdown_requested) {
        struct timespec timeout;
        int signal_number;

        timeout.tv_sec = 0;
        timeout.tv_nsec = 200L * 1000000L;
        signal_number = sigtimedwait(&wait_set, NULL, &timeout);
        if (signal_number == SIGINT || signal_number == SIGTERM) {
            app->shutdown_requested = 1;
            break;
        }
        if (signal_number < 0 && errno != EAGAIN && errno != EINTR) {
            app->shutdown_requested = 1;
            break;
        }
    }

    log_simple(app, LOG_LEVEL_INFO, "app", "shutdown_requested");

    hotplug_stop(app);
    for (index = 0; index < sizeof(app->peripherals) / sizeof(app->peripherals[0]); index++) {
        peripheral_stop(&app->peripherals[index]);
    }

    queue_shutdown(&app->event_queue);
    if (app->dispatcher_started) {
        pthread_join(app->dispatcher_thread, NULL);
        app->dispatcher_started = 0;
    }

    logger_log_fields(&app->logger, LOG_LEVEL_INFO, "app", "shutdown_complete", 0, NULL);
    if (mask_installed) {
        pthread_sigmask(SIG_SETMASK, &previous_set, NULL);
    }
    return 0;
}

void app_destroy(app_t *app)
{
    if (app == NULL) {
        return;
    }

    if (app->queue_ready) {
        queue_destroy(&app->event_queue);
        app->queue_ready = 0;
    }

    if (app->logger_ready) {
        logger_close(&app->logger);
        app->logger_ready = 0;
    }

    if (app->sequence_ready) {
        pthread_mutex_destroy(&app->sequence_mutex);
        app->sequence_ready = 0;
    }
}
