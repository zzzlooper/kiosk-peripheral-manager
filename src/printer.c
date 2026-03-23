#include "printer.h"

#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "app.h"
#include "event.h"
#include "logger.h"
#include "util.h"

static int write_all(int fd, const char *buffer)
{
    size_t length = strlen(buffer);
    size_t written = 0U;

    while (written < length) {
        ssize_t rc = write(fd, buffer + written, length - written);
        if (rc < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        written += (size_t)rc;
    }

    return 0;
}

static void push_parse_error(peripheral_t *peripheral, const char *raw_frame, const char *reason)
{
    event_t event;

    memset(&event, 0, sizeof(event));
    event.type = EVENT_PARSE_ERROR;
    event.device_type = DEV_PRINTER;
    util_copy_string(event.device_name, sizeof(event.device_name), peripheral->name);
    util_copy_string(event.payload, sizeof(event.payload), raw_frame);
    util_copy_string(event.status, sizeof(event.status), reason);
    app_queue_event(peripheral->app, &event);
}

static void handle_printer_line(peripheral_t *peripheral, const char *line)
{
    char frame[512];
    char *saveptr = NULL;
    char *token;
    char *job_id;
    char *detail;
    event_t event;

    util_copy_string(frame, sizeof(frame), line);
    token = strtok_r(frame, ":", &saveptr);
    job_id = strtok_r(NULL, ":", &saveptr);
    detail = strtok_r(NULL, ":", &saveptr);

    if (token == NULL || job_id == NULL) {
        push_parse_error(peripheral, line, "invalid_printer_frame");
        return;
    }

    memset(&event, 0, sizeof(event));
    event.device_type = DEV_PRINTER;
    util_copy_string(event.device_name, sizeof(event.device_name), peripheral->name);
    util_copy_string(event.id, sizeof(event.id), job_id);

    if (strcmp(token, "ACK") == 0) {
        event.type = EVENT_PRINT_ACK;
        app_queue_event(peripheral->app, &event);
        return;
    }

    if (strcmp(token, "ERR") == 0 && detail != NULL) {
        event.type = EVENT_PRINT_ERROR;
        util_copy_string(event.status, sizeof(event.status), detail);
        app_queue_event(peripheral->app, &event);
        return;
    }

    push_parse_error(peripheral, line, "unknown_printer_frame");
}

int printer_init(peripheral_t *peripheral)
{
    peripheral->connect = printer_connect;
    peripheral->disconnect = printer_disconnect;
    peripheral->process_io = printer_process_io;
    return 0;
}

int printer_connect(peripheral_t *peripheral)
{
    if (strcmp(peripheral->transport, "fifo") == 0) {
        return peripheral_open_fifo(peripheral, "out", "in");
    }
    return peripheral_open_socket(peripheral);
}

void printer_disconnect(peripheral_t *peripheral)
{
    peripheral_disconnect_fd(peripheral);
}

int printer_process_io(peripheral_t *peripheral)
{
    char buffer[1024];
    size_t used = 0U;
    long response_deadline = 0L;
    int fd;
    int tx_fd;

    pthread_mutex_lock(&peripheral->mutex);
    fd = peripheral->fd;
    tx_fd = peripheral->tx_fd;
    pthread_mutex_unlock(&peripheral->mutex);

    while (peripheral_should_run(peripheral)) {
        struct pollfd poll_fd;
        int timeout_ms = 250;
        int rc;

        if (peripheral->current_message == NULL) {
            outbound_message_t *message = peripheral_wait_for_message(peripheral, 250);
            if (message != NULL) {
                if (write_all(tx_fd, message->data) != 0) {
                    logger_log_fields(&peripheral->app->logger,
                                      LOG_LEVEL_ERROR,
                                      "printer",
                                      "write_failed",
                                      3,
                                      (log_field_t[]){LOG_FIELD_STR("device", peripheral->name),
                                                      LOG_FIELD_STR("job_id", message->id),
                                                      LOG_FIELD_STR("errno", strerror(errno))});
                    return -1;
                }

                logger_log_fields(&peripheral->app->logger,
                                  LOG_LEVEL_INFO,
                                  "printer",
                                  "job_sent",
                                  2,
                                  (log_field_t[]){LOG_FIELD_STR("device", peripheral->name),
                                                  LOG_FIELD_STR("job_id", message->id)});
                response_deadline = util_now_ms() + peripheral->io_timeout_ms;
            }
        }

        if (peripheral->current_message != NULL) {
            long remaining = response_deadline - util_now_ms();
            if (remaining <= 0L) {
                logger_log_fields(&peripheral->app->logger,
                                  LOG_LEVEL_WARN,
                                  "printer",
                                  "ack_timeout",
                                  2,
                                  (log_field_t[]){LOG_FIELD_STR("device", peripheral->name),
                                                  LOG_FIELD_STR("job_id", peripheral->current_message->id)});
                return -1;
            }
            if (remaining < timeout_ms) {
                timeout_ms = (int)remaining;
            }
        }

        memset(&poll_fd, 0, sizeof(poll_fd));
        poll_fd.fd = fd;
        poll_fd.events = POLLIN;

        rc = poll(&poll_fd, 1, timeout_ms);
        if (rc < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (rc == 0) {
            continue;
        }

        if ((poll_fd.revents & (POLLERR | POLLHUP | POLLNVAL)) != 0) {
            logger_log_fields(&peripheral->app->logger,
                              LOG_LEVEL_WARN,
                              "printer",
                              "disconnected",
                              1,
                              (log_field_t[]){LOG_FIELD_STR("device", peripheral->name)});
            return -1;
        }

        {
            ssize_t bytes_read = read(fd, buffer + used, sizeof(buffer) - used - 1U);
            if (bytes_read == 0) {
                return -1;
            }
            if (bytes_read < 0) {
                if (errno == EINTR) {
                    continue;
                }
                return -1;
            }

            used += (size_t)bytes_read;
            buffer[used] = '\0';
        }

        while (1) {
            char *newline = memchr(buffer, '\n', used);
            if (newline == NULL) {
                break;
            }

            *newline = '\0';
            if (newline > buffer && newline[-1] == '\r') {
                newline[-1] = '\0';
            }
            handle_printer_line(peripheral, buffer);
            peripheral_finish_current(peripheral);

            {
                size_t consumed = (size_t)(newline - buffer) + 1U;
                memmove(buffer, buffer + consumed, used - consumed);
                used -= consumed;
                buffer[used] = '\0';
            }
        }

        if (used == sizeof(buffer) - 1U) {
            push_parse_error(peripheral, buffer, "printer_frame_too_long");
            used = 0U;
            buffer[0] = '\0';
        }
    }

    return 0;
}
