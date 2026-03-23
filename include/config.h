#ifndef CONFIG_H
#define CONFIG_H

#include <limits.h>

typedef struct {
    char log_path[PATH_MAX];
    char device_dir[PATH_MAX];
    int reconnect_interval_ms;
    int event_queue_size;
    int card_timeout_ms;
    int printer_timeout_ms;
} general_config_t;

typedef struct {
    char name[32];
    char type[32];
} peripheral_config_t;

typedef struct {
    general_config_t general;
    peripheral_config_t scanner;
    peripheral_config_t card_reader;
    peripheral_config_t printer;
} app_config_t;

void config_init_defaults(app_config_t *config);
int config_load(const char *path, app_config_t *config);

#endif
