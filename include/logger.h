#ifndef LOGGER_H
#define LOGGER_H

#include <limits.h>
#include <pthread.h>
#include <stddef.h>
#include <stdio.h>

typedef enum {
    LOG_LEVEL_DEBUG = 0,
    LOG_LEVEL_INFO,
    LOG_LEVEL_WARN,
    LOG_LEVEL_ERROR
} log_level_t;

typedef enum {
    LOG_FIELD_STRING = 0,
    LOG_FIELD_INT
} log_field_type_t;

typedef struct {
    const char *key;
    log_field_type_t type;
    const char *string_value;
    long int_value;
} log_field_t;

#define LOG_FIELD_STR(key_, value_) \
    (log_field_t){.key = (key_), .type = LOG_FIELD_STRING, .string_value = (value_)}
#define LOG_FIELD_INT(key_, value_) \
    (log_field_t){.key = (key_), .type = LOG_FIELD_INT, .int_value = (value_)}

typedef struct {
    FILE *file;
    char path[PATH_MAX];
    pthread_mutex_t mutex;
} logger_t;

int logger_init(logger_t *logger, const char *path);
void logger_close(logger_t *logger);
void logger_log_fields(logger_t *logger,
                       log_level_t level,
                       const char *component,
                       const char *event,
                       size_t field_count,
                       const log_field_t *fields);

#endif
