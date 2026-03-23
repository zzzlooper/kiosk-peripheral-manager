#include "scanner.h"

#include <errno.h>
#include <poll.h>
#include <string.h>
#include <unistd.h>

#include "app.h"
#include "event.h"
#include "logger.h"
#include "util.h"

static void scanner_push_parse_error(peripheral_t *peripheral, const char *raw_frame, const char *reason)
{
    event_t event;

    memset(&event, 0, sizeof(event));
    event.type = EVENT_PARSE_ERROR;
    event.device_type = DEV_SCANNER;
    util_copy_string(event.device_name, sizeof(event.device_name), peripheral->name);
    util_copy_string(event.payload, sizeof(event.payload), raw_frame);
    util_copy_string(event.status, sizeof(event.status), reason);
    app_queue_event(peripheral->app, &event);
}

static void scanner_handle_line(peripheral_t *peripheral, const char *line)
{
    event_t event;

    if (strncmp(line, "SCAN:", 5) != 0 || line[5] == '\0') {
        scanner_push_parse_error(peripheral, line, "invalid_scan_frame");
        return;
    }

    memset(&event, 0, sizeof(event));
    event.type = EVENT_SCAN_RECEIVED;
    event.device_type = DEV_SCANNER;
    util_copy_string(event.device_name, sizeof(event.device_name), peripheral->name);
    util_copy_string(event.payload, sizeof(event.payload), line + 5);
    app_queue_event(peripheral->app, &event);
}

int scanner_init(peripheral_t *peripheral)
{
    peripheral->connect = scanner_connect;
    peripheral->disconnect = scanner_disconnect;
    peripheral->process_io = scanner_process_io;
    return 0;
}

int scanner_connect(peripheral_t *peripheral)
{
    if (strcmp(peripheral->transport, "fifo") == 0) {
        return peripheral_open_fifo(peripheral, "out", NULL);
    }
    if (strcmp(peripheral->transport, "unix_socket") == 0) {
        return peripheral_open_socket(peripheral);
    }
    return peripheral_open_tty(peripheral);
}

void scanner_disconnect(peripheral_t *peripheral)
{
    peripheral_disconnect_fd(peripheral);
}

int scanner_process_io(peripheral_t *peripheral)
{
    char buffer[1024];
    size_t used = 0U;
    int fd;

    pthread_mutex_lock(&peripheral->mutex);
    fd = peripheral->fd;
    pthread_mutex_unlock(&peripheral->mutex);

    while (peripheral_should_run(peripheral)) {
        struct pollfd poll_fd;
        int rc;
        ssize_t bytes_read;

        memset(&poll_fd, 0, sizeof(poll_fd));
        poll_fd.fd = fd;
        poll_fd.events = POLLIN;

        rc = poll(&poll_fd, 1, 500);
        if (rc < 0) {
            if (errno == EINTR) {
                continue;
            }
            logger_log_fields(&peripheral->app->logger,
                              LOG_LEVEL_ERROR,
                              "scanner",
                              "read_failed",
                              2,
                              (log_field_t[]){LOG_FIELD_STR("device", peripheral->name),
                                              LOG_FIELD_STR("errno", strerror(errno))});
            return -1;
        }

        if (rc == 0) {
            continue;
        }

        if ((poll_fd.revents & (POLLERR | POLLHUP | POLLNVAL)) != 0) {
            logger_log_fields(&peripheral->app->logger,
                              LOG_LEVEL_WARN,
                              "scanner",
                              "disconnected",
                              1,
                              (log_field_t[]){LOG_FIELD_STR("device", peripheral->name)});
            return -1;
        }

        bytes_read = read(fd, buffer + used, sizeof(buffer) - used - 1U);
        if (bytes_read == 0) {
            logger_log_fields(&peripheral->app->logger,
                              LOG_LEVEL_WARN,
                              "scanner",
                              "peer_closed",
                              1,
                              (log_field_t[]){LOG_FIELD_STR("device", peripheral->name)});
            return -1;
        }
        if (bytes_read < 0) {
            if (errno == EINTR) {
                continue;
            }
            logger_log_fields(&peripheral->app->logger,
                              LOG_LEVEL_ERROR,
                              "scanner",
                              "read_failed",
                              2,
                              (log_field_t[]){LOG_FIELD_STR("device", peripheral->name),
                                              LOG_FIELD_STR("errno", strerror(errno))});
            return -1;
        }

        used += (size_t)bytes_read;
        buffer[used] = '\0';

        while (1) {
            char *newline = memchr(buffer, '\n', used);
            if (newline == NULL) {
                break;
            }

            *newline = '\0';
            if (newline > buffer && newline[-1] == '\r') {
                newline[-1] = '\0';
            }

            scanner_handle_line(peripheral, buffer);

            {
                size_t consumed = (size_t)(newline - buffer) + 1U;
                memmove(buffer, buffer + consumed, used - consumed);
                used -= consumed;
                buffer[used] = '\0';
            }
        }

        if (used == sizeof(buffer) - 1U) {
            scanner_push_parse_error(peripheral, buffer, "scan_frame_too_long");
            used = 0U;
            buffer[0] = '\0';
        }
    }

    return 0;
}
