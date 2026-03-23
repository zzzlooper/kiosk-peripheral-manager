#ifndef PERIPHERAL_H
#define PERIPHERAL_H

#include <limits.h>
#include <pthread.h>
#include <stddef.h>

typedef enum {
    DEV_SCANNER = 0,
    DEV_CARD_READER,
    DEV_PRINTER
} device_type_t;

typedef enum {
    DEV_INIT = 0,
    DEV_DISCOVERED,
    DEV_CONNECTING,
    DEV_ONLINE,
    DEV_ERROR,
    DEV_RETRY_WAIT,
    DEV_DISCONNECTED
} device_state_t;

struct app;
typedef struct peripheral peripheral_t;

typedef struct outbound_message {
    char data[512];
    char id[64];
    char meta[256];
    int retry_on_disconnect;
    struct outbound_message *next;
} outbound_message_t;

typedef int (*peripheral_connect_fn)(peripheral_t *peripheral);
typedef int (*peripheral_process_fn)(peripheral_t *peripheral);
typedef void (*peripheral_disconnect_fn)(peripheral_t *peripheral);

struct peripheral {
    struct app *app;
    char name[32];
    char transport[32];
    char link_path[PATH_MAX];
    device_type_t type;
    device_state_t state;
    int present;
    int fd;
    int tx_fd;
    int should_run;
    int thread_started;
    pthread_t thread;
    pthread_mutex_t mutex;
    pthread_cond_t cond;
    pthread_mutex_t outbox_mutex;
    pthread_cond_t outbox_cond;
    outbound_message_t *outbox_head;
    outbound_message_t *outbox_tail;
    outbound_message_t *current_message;
    size_t outbox_size;
    int reconnect_interval_ms;
    int io_timeout_ms;
    peripheral_connect_fn connect;
    peripheral_disconnect_fn disconnect;
    peripheral_process_fn process_io;
};

const char *device_type_name(device_type_t type);
const char *device_state_name(device_state_t state);

int peripheral_init(peripheral_t *peripheral,
                    struct app *app,
                    const char *name,
                    const char *transport,
                    device_type_t type,
                    int reconnect_interval_ms,
                    int io_timeout_ms);
int peripheral_start(peripheral_t *peripheral);
void peripheral_stop(peripheral_t *peripheral);
void peripheral_mark_present(peripheral_t *peripheral, const char *link_path);
void peripheral_mark_absent(peripheral_t *peripheral);
int peripheral_is_present(peripheral_t *peripheral);
void peripheral_set_state(peripheral_t *peripheral, device_state_t state, const char *reason);
int peripheral_enqueue_message(peripheral_t *peripheral,
                               const char *data,
                               const char *id,
                               const char *meta,
                               int retry_on_disconnect);
outbound_message_t *peripheral_wait_for_message(peripheral_t *peripheral, int timeout_ms);
void peripheral_requeue_current(peripheral_t *peripheral);
void peripheral_finish_current(peripheral_t *peripheral);
int peripheral_open_tty(peripheral_t *peripheral);
int peripheral_open_socket(peripheral_t *peripheral);
int peripheral_open_fifo(peripheral_t *peripheral, const char *read_endpoint, const char *write_endpoint);
void peripheral_disconnect_fd(peripheral_t *peripheral);
int peripheral_should_run(peripheral_t *peripheral);

#endif
