#include "peripheral.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include "app.h"
#include "logger.h"
#include "util.h"

static void *peripheral_thread_main(void *arg);

const char *device_type_name(device_type_t type)
{
    switch (type) {
    case DEV_SCANNER:
        return "scanner";
    case DEV_CARD_READER:
        return "card_reader";
    case DEV_PRINTER:
        return "printer";
    default:
        return "unknown";
    }
}

const char *device_state_name(device_state_t state)
{
    switch (state) {
    case DEV_INIT:
        return "INIT";
    case DEV_DISCOVERED:
        return "DISCOVERED";
    case DEV_CONNECTING:
        return "CONNECTING";
    case DEV_ONLINE:
        return "ONLINE";
    case DEV_ERROR:
        return "ERROR";
    case DEV_RETRY_WAIT:
        return "RETRY_WAIT";
    case DEV_DISCONNECTED:
        return "DISCONNECTED";
    default:
        return "UNKNOWN";
    }
}

static void free_outbox(outbound_message_t *message)
{
    while (message != NULL) {
        outbound_message_t *next = message->next;
        free(message);
        message = next;
    }
}

int peripheral_init(peripheral_t *peripheral,
                    struct app *app,
                    const char *name,
                    const char *transport,
                    device_type_t type,
                    int reconnect_interval_ms,
                    int io_timeout_ms)
{
    if (peripheral == NULL || app == NULL || name == NULL) {
        errno = EINVAL;
        return -1;
    }

    memset(peripheral, 0, sizeof(*peripheral));
    peripheral->app = app;
    util_copy_string(peripheral->name, sizeof(peripheral->name), name);
    util_copy_string(peripheral->transport, sizeof(peripheral->transport), transport);
    peripheral->type = type;
    peripheral->state = DEV_INIT;
    peripheral->fd = -1;
    peripheral->tx_fd = -1;
    peripheral->should_run = 1;
    peripheral->reconnect_interval_ms = reconnect_interval_ms;
    peripheral->io_timeout_ms = io_timeout_ms;

    if (pthread_mutex_init(&peripheral->mutex, NULL) != 0 ||
        pthread_cond_init(&peripheral->cond, NULL) != 0 ||
        pthread_mutex_init(&peripheral->outbox_mutex, NULL) != 0 ||
        pthread_cond_init(&peripheral->outbox_cond, NULL) != 0) {
        errno = EINVAL;
        return -1;
    }

    return 0;
}

int peripheral_start(peripheral_t *peripheral)
{
    if (pthread_create(&peripheral->thread, NULL, peripheral_thread_main, peripheral) != 0) {
        errno = EINVAL;
        return -1;
    }
    peripheral->thread_started = 1;
    return 0;
}

void peripheral_disconnect_fd(peripheral_t *peripheral)
{
    int fd_to_close = -1;
    int tx_fd_to_close = -1;

    if (peripheral == NULL) {
        return;
    }

    pthread_mutex_lock(&peripheral->mutex);
    if (peripheral->fd >= 0) {
        fd_to_close = peripheral->fd;
        peripheral->fd = -1;
    }
    if (peripheral->tx_fd >= 0) {
        tx_fd_to_close = peripheral->tx_fd;
        peripheral->tx_fd = -1;
    }
    pthread_mutex_unlock(&peripheral->mutex);

    if (fd_to_close >= 0) {
        close(fd_to_close);
    }
    if (tx_fd_to_close >= 0 && tx_fd_to_close != fd_to_close) {
        close(tx_fd_to_close);
    }
}

void peripheral_stop(peripheral_t *peripheral)
{
    if (peripheral == NULL) {
        return;
    }

    pthread_mutex_lock(&peripheral->mutex);
    peripheral->should_run = 0;
    pthread_cond_broadcast(&peripheral->cond);
    pthread_mutex_unlock(&peripheral->mutex);

    pthread_mutex_lock(&peripheral->outbox_mutex);
    pthread_cond_broadcast(&peripheral->outbox_cond);
    pthread_mutex_unlock(&peripheral->outbox_mutex);

    peripheral_disconnect_fd(peripheral);

    if (peripheral->thread_started) {
        pthread_join(peripheral->thread, NULL);
        peripheral->thread_started = 0;
    }

    pthread_mutex_lock(&peripheral->outbox_mutex);
    free_outbox(peripheral->outbox_head);
    peripheral->outbox_head = NULL;
    peripheral->outbox_tail = NULL;
    if (peripheral->current_message != NULL) {
        free(peripheral->current_message);
        peripheral->current_message = NULL;
    }
    pthread_mutex_unlock(&peripheral->outbox_mutex);

    pthread_mutex_destroy(&peripheral->mutex);
    pthread_cond_destroy(&peripheral->cond);
    pthread_mutex_destroy(&peripheral->outbox_mutex);
    pthread_cond_destroy(&peripheral->outbox_cond);
}

int peripheral_is_present(peripheral_t *peripheral)
{
    int present;

    pthread_mutex_lock(&peripheral->mutex);
    present = peripheral->present;
    pthread_mutex_unlock(&peripheral->mutex);
    return present;
}

int peripheral_should_run(peripheral_t *peripheral)
{
    int should_run;

    pthread_mutex_lock(&peripheral->mutex);
    should_run = peripheral->should_run;
    pthread_mutex_unlock(&peripheral->mutex);
    return should_run && !app_is_shutting_down(peripheral->app);
}

void peripheral_set_state(peripheral_t *peripheral, device_state_t state, const char *reason)
{
    device_state_t previous;

    pthread_mutex_lock(&peripheral->mutex);
    previous = peripheral->state;
    if (previous == state) {
        pthread_mutex_unlock(&peripheral->mutex);
        return;
    }
    peripheral->state = state;
    pthread_mutex_unlock(&peripheral->mutex);

    {
        log_field_t fields[4];
        size_t field_count = 0;
        fields[field_count++] = LOG_FIELD_STR("device", peripheral->name);
        fields[field_count++] = LOG_FIELD_STR("from", device_state_name(previous));
        fields[field_count++] = LOG_FIELD_STR("to", device_state_name(state));
        if (reason != NULL && reason[0] != '\0') {
            fields[field_count++] = LOG_FIELD_STR("reason", reason);
        }
        logger_log_fields(&peripheral->app->logger,
                          LOG_LEVEL_INFO,
                          device_type_name(peripheral->type),
                          "transition",
                          field_count,
                          fields);
    }
}

void peripheral_mark_present(peripheral_t *peripheral, const char *link_path)
{
    int discovered = 0;

    pthread_mutex_lock(&peripheral->mutex);
    if (!peripheral->present || strcmp(peripheral->link_path, link_path) != 0) {
        peripheral->present = 1;
        util_copy_string(peripheral->link_path, sizeof(peripheral->link_path), link_path);
        if (peripheral->state == DEV_INIT ||
            peripheral->state == DEV_DISCONNECTED ||
            peripheral->state == DEV_RETRY_WAIT) {
            discovered = 1;
        }
    }
    pthread_cond_broadcast(&peripheral->cond);
    pthread_mutex_unlock(&peripheral->mutex);

    if (discovered) {
        peripheral_set_state(peripheral, DEV_DISCOVERED, "device_available");
    }
}

void peripheral_mark_absent(peripheral_t *peripheral)
{
    int was_present = 0;

    pthread_mutex_lock(&peripheral->mutex);
    if (peripheral->present) {
        was_present = 1;
        peripheral->present = 0;
        peripheral->link_path[0] = '\0';
    }
    pthread_cond_broadcast(&peripheral->cond);
    pthread_mutex_unlock(&peripheral->mutex);

    if (was_present) {
        peripheral_set_state(peripheral, DEV_DISCONNECTED, "device_removed");
    }
}

int peripheral_enqueue_message(peripheral_t *peripheral,
                               const char *data,
                               const char *id,
                               const char *meta,
                               int retry_on_disconnect)
{
    outbound_message_t *message;

    if (peripheral == NULL || data == NULL) {
        errno = EINVAL;
        return -1;
    }

    message = calloc(1U, sizeof(*message));
    if (message == NULL) {
        return -1;
    }

    util_copy_string(message->data, sizeof(message->data), data);
    util_copy_string(message->id, sizeof(message->id), id);
    util_copy_string(message->meta, sizeof(message->meta), meta);
    message->retry_on_disconnect = retry_on_disconnect;

    pthread_mutex_lock(&peripheral->outbox_mutex);
    if (peripheral->outbox_tail == NULL) {
        peripheral->outbox_head = message;
        peripheral->outbox_tail = message;
    } else {
        peripheral->outbox_tail->next = message;
        peripheral->outbox_tail = message;
    }
    peripheral->outbox_size++;
    pthread_cond_signal(&peripheral->outbox_cond);
    pthread_mutex_unlock(&peripheral->outbox_mutex);
    return 0;
}

outbound_message_t *peripheral_wait_for_message(peripheral_t *peripheral, int timeout_ms)
{
    struct timespec deadline;
    outbound_message_t *message = NULL;
    int rc = 0;

    pthread_mutex_lock(&peripheral->outbox_mutex);
    while (peripheral->current_message == NULL &&
           peripheral->outbox_head == NULL &&
           peripheral_should_run(peripheral)) {
        if (timeout_ms < 0) {
            pthread_cond_wait(&peripheral->outbox_cond, &peripheral->outbox_mutex);
            continue;
        }

        clock_gettime(CLOCK_REALTIME, &deadline);
        deadline.tv_sec += timeout_ms / 1000;
        deadline.tv_nsec += (long)(timeout_ms % 1000) * 1000000L;
        if (deadline.tv_nsec >= 1000000000L) {
            deadline.tv_sec++;
            deadline.tv_nsec -= 1000000000L;
        }
        rc = pthread_cond_timedwait(&peripheral->outbox_cond, &peripheral->outbox_mutex, &deadline);
        if (rc == ETIMEDOUT) {
            break;
        }
    }

    if (peripheral->current_message == NULL && peripheral->outbox_head != NULL) {
        message = peripheral->outbox_head;
        peripheral->outbox_head = message->next;
        if (peripheral->outbox_head == NULL) {
            peripheral->outbox_tail = NULL;
        }
        message->next = NULL;
        peripheral->current_message = message;
        if (peripheral->outbox_size > 0U) {
            peripheral->outbox_size--;
        }
    }
    pthread_mutex_unlock(&peripheral->outbox_mutex);
    return message;
}

void peripheral_requeue_current(peripheral_t *peripheral)
{
    outbound_message_t *message;

    pthread_mutex_lock(&peripheral->outbox_mutex);
    message = peripheral->current_message;
    peripheral->current_message = NULL;

    if (message != NULL) {
        if (message->retry_on_disconnect) {
            message->next = peripheral->outbox_head;
            peripheral->outbox_head = message;
            if (peripheral->outbox_tail == NULL) {
                peripheral->outbox_tail = message;
            }
            peripheral->outbox_size++;
        } else {
            free(message);
        }
    }
    pthread_mutex_unlock(&peripheral->outbox_mutex);
}

void peripheral_finish_current(peripheral_t *peripheral)
{
    pthread_mutex_lock(&peripheral->outbox_mutex);
    if (peripheral->current_message != NULL) {
        free(peripheral->current_message);
        peripheral->current_message = NULL;
    }
    pthread_mutex_unlock(&peripheral->outbox_mutex);
}

int peripheral_open_tty(peripheral_t *peripheral)
{
    char path[PATH_MAX];
    char resolved[PATH_MAX];
    int fd;

    pthread_mutex_lock(&peripheral->mutex);
    util_copy_string(path, sizeof(path), peripheral->link_path);
    pthread_mutex_unlock(&peripheral->mutex);

    if (path[0] == '\0') {
        errno = ENOENT;
        return -1;
    }

    if (util_readlink_target(path, resolved, sizeof(resolved)) != 0) {
        logger_log_fields(&peripheral->app->logger,
                          LOG_LEVEL_ERROR,
                          device_type_name(peripheral->type),
                          "resolve_failed",
                          2,
                          (log_field_t[]){LOG_FIELD_STR("device", peripheral->name),
                                          LOG_FIELD_STR("path", path)});
        return -1;
    }

    fd = open(resolved, O_RDWR | O_NOCTTY);
    if (fd < 0) {
        logger_log_fields(&peripheral->app->logger,
                          LOG_LEVEL_ERROR,
                          device_type_name(peripheral->type),
                          "connect_failed",
                          3,
                          (log_field_t[]){LOG_FIELD_STR("device", peripheral->name),
                                          LOG_FIELD_STR("path", resolved),
                                          LOG_FIELD_STR("errno", strerror(errno))});
        return -1;
    }

    if (util_configure_pty(fd) != 0) {
        close(fd);
        logger_log_fields(&peripheral->app->logger,
                          LOG_LEVEL_ERROR,
                          device_type_name(peripheral->type),
                          "configure_failed",
                          3,
                          (log_field_t[]){LOG_FIELD_STR("device", peripheral->name),
                                          LOG_FIELD_STR("path", resolved),
                                          LOG_FIELD_STR("errno", strerror(errno))});
        return -1;
    }

    pthread_mutex_lock(&peripheral->mutex);
    peripheral->fd = fd;
    peripheral->tx_fd = fd;
    pthread_mutex_unlock(&peripheral->mutex);

    logger_log_fields(&peripheral->app->logger,
                      LOG_LEVEL_INFO,
                      device_type_name(peripheral->type),
                      "connected",
                      2,
                      (log_field_t[]){LOG_FIELD_STR("device", peripheral->name),
                                      LOG_FIELD_STR("path", resolved)});
    return 0;
}

int peripheral_open_socket(peripheral_t *peripheral)
{
    char socket_path[PATH_MAX];
    struct sockaddr_un address;
    int fd;

    pthread_mutex_lock(&peripheral->mutex);
    util_copy_string(socket_path, sizeof(socket_path), peripheral->link_path);
    pthread_mutex_unlock(&peripheral->mutex);

    if (socket_path[0] == '\0') {
        errno = ENOENT;
        return -1;
    }

    fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) {
        return -1;
    }

    memset(&address, 0, sizeof(address));
    address.sun_family = AF_UNIX;
    util_copy_string(address.sun_path, sizeof(address.sun_path), socket_path);

    if (connect(fd, (struct sockaddr *)&address, sizeof(address)) != 0) {
        logger_log_fields(&peripheral->app->logger,
                          LOG_LEVEL_ERROR,
                          device_type_name(peripheral->type),
                          "connect_failed",
                          3,
                          (log_field_t[]){LOG_FIELD_STR("device", peripheral->name),
                                          LOG_FIELD_STR("path", socket_path),
                                          LOG_FIELD_STR("errno", strerror(errno))});
        close(fd);
        return -1;
    }

    pthread_mutex_lock(&peripheral->mutex);
    peripheral->fd = fd;
    peripheral->tx_fd = fd;
    pthread_mutex_unlock(&peripheral->mutex);

    logger_log_fields(&peripheral->app->logger,
                      LOG_LEVEL_INFO,
                      device_type_name(peripheral->type),
                      "connected",
                      2,
                      (log_field_t[]){LOG_FIELD_STR("device", peripheral->name),
                                      LOG_FIELD_STR("path", socket_path)});
    return 0;
}

int peripheral_open_fifo(peripheral_t *peripheral, const char *read_endpoint, const char *write_endpoint)
{
    char base_path[PATH_MAX];
    char read_path[PATH_MAX];
    char write_path[PATH_MAX];
    int read_fd = -1;
    int write_fd = -1;
    size_t base_length;
    size_t read_length;
    size_t write_length;

    pthread_mutex_lock(&peripheral->mutex);
    util_copy_string(base_path, sizeof(base_path), peripheral->link_path);
    pthread_mutex_unlock(&peripheral->mutex);

    if (base_path[0] == '\0' || read_endpoint == NULL) {
        errno = ENOENT;
        return -1;
    }

    base_length = strlen(base_path);
    read_length = strlen(read_endpoint);
    if (base_length + 1U + read_length + 1U > sizeof(read_path)) {
        errno = ENAMETOOLONG;
        return -1;
    }

    memcpy(read_path, base_path, base_length);
    read_path[base_length] = '/';
    memcpy(read_path + base_length + 1U, read_endpoint, read_length);
    read_path[base_length + 1U + read_length] = '\0';

    read_fd = open(read_path, O_RDONLY | O_NONBLOCK);
    if (read_fd < 0) {
        logger_log_fields(&peripheral->app->logger,
                          LOG_LEVEL_ERROR,
                          device_type_name(peripheral->type),
                          "connect_failed",
                          3,
                          (log_field_t[]){LOG_FIELD_STR("device", peripheral->name),
                                          LOG_FIELD_STR("path", read_path),
                                          LOG_FIELD_STR("errno", strerror(errno))});
        return -1;
    }

    if (write_endpoint != NULL) {
        write_length = strlen(write_endpoint);
        if (base_length + 1U + write_length + 1U > sizeof(write_path)) {
            close(read_fd);
            errno = ENAMETOOLONG;
            return -1;
        }
        memcpy(write_path, base_path, base_length);
        write_path[base_length] = '/';
        memcpy(write_path + base_length + 1U, write_endpoint, write_length);
        write_path[base_length + 1U + write_length] = '\0';

        write_fd = open(write_path, O_WRONLY | O_NONBLOCK);
        if (write_fd < 0) {
            logger_log_fields(&peripheral->app->logger,
                              LOG_LEVEL_ERROR,
                              device_type_name(peripheral->type),
                              "connect_failed",
                              3,
                              (log_field_t[]){LOG_FIELD_STR("device", peripheral->name),
                                              LOG_FIELD_STR("path", write_path),
                                              LOG_FIELD_STR("errno", strerror(errno))});
            close(read_fd);
            return -1;
        }
    } else {
        write_fd = read_fd;
    }

    pthread_mutex_lock(&peripheral->mutex);
    peripheral->fd = read_fd;
    peripheral->tx_fd = write_fd;
    pthread_mutex_unlock(&peripheral->mutex);

    logger_log_fields(&peripheral->app->logger,
                      LOG_LEVEL_INFO,
                      device_type_name(peripheral->type),
                      "connected",
                      2,
                      (log_field_t[]){LOG_FIELD_STR("device", peripheral->name),
                                      LOG_FIELD_STR("path", base_path)});
    return 0;
}

static void *peripheral_thread_main(void *arg)
{
    peripheral_t *peripheral = arg;

    while (peripheral_should_run(peripheral)) {
        pthread_mutex_lock(&peripheral->mutex);
        while (peripheral->should_run && !peripheral->present) {
            pthread_cond_wait(&peripheral->cond, &peripheral->mutex);
        }
        pthread_mutex_unlock(&peripheral->mutex);

        if (!peripheral_should_run(peripheral)) {
            break;
        }

        peripheral_set_state(peripheral, DEV_CONNECTING, "open_attempt");
        if (peripheral->connect(peripheral) != 0) {
            peripheral_set_state(peripheral, DEV_ERROR, "connect_failed");
            if (!peripheral_should_run(peripheral)) {
                break;
            }
            peripheral_set_state(peripheral, DEV_RETRY_WAIT, "retrying_connect");
            util_msleep(peripheral->reconnect_interval_ms);
            continue;
        }

        peripheral_set_state(peripheral, DEV_ONLINE, "connected");
        if (peripheral->process_io(peripheral) != 0) {
            peripheral_set_state(peripheral, DEV_ERROR, "io_failure");
        }

        peripheral_requeue_current(peripheral);
        peripheral->disconnect(peripheral);

        if (!peripheral_should_run(peripheral)) {
            break;
        }

        if (peripheral_is_present(peripheral)) {
            peripheral_set_state(peripheral, DEV_RETRY_WAIT, "retry_after_disconnect");
            util_msleep(peripheral->reconnect_interval_ms);
        } else {
            peripheral_set_state(peripheral, DEV_DISCONNECTED, "awaiting_hotplug");
        }
    }

    peripheral_requeue_current(peripheral);
    peripheral_disconnect_fd(peripheral);
    return NULL;
}
