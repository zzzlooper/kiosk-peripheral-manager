#include "logger.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "util.h"

static const char *log_level_name(log_level_t level)
{
    switch (level) {
    case LOG_LEVEL_DEBUG:
        return "DEBUG";
    case LOG_LEVEL_INFO:
        return "INFO";
    case LOG_LEVEL_WARN:
        return "WARN";
    case LOG_LEVEL_ERROR:
        return "ERROR";
    default:
        return "INFO";
    }
}

static void logger_write_escaped(FILE *file, const char *value)
{
    const unsigned char *cursor;

    if (value == NULL) {
        return;
    }

    cursor = (const unsigned char *)value;
    while (*cursor != '\0') {
        switch (*cursor) {
        case '\\':
            fputs("\\\\", file);
            break;
        case '"':
            fputs("\\\"", file);
            break;
        case '\n':
            fputs("\\n", file);
            break;
        case '\r':
            fputs("\\r", file);
            break;
        case '\t':
            fputs("\\t", file);
            break;
        default:
            if (*cursor < 0x20U) {
                fprintf(file, "\\u%04x", *cursor);
            } else {
                fputc(*cursor, file);
            }
            break;
        }
        cursor++;
    }
}

int logger_init(logger_t *logger, const char *path)
{
    if (logger == NULL || path == NULL) {
        errno = EINVAL;
        return -1;
    }

    memset(logger, 0, sizeof(*logger));
    util_copy_string(logger->path, sizeof(logger->path), path);

    if (util_ensure_parent_dir(path, 0755) != 0) {
        return -1;
    }

    logger->file = fopen(path, "a");
    if (logger->file == NULL) {
        return -1;
    }

    if (pthread_mutex_init(&logger->mutex, NULL) != 0) {
        fclose(logger->file);
        logger->file = NULL;
        errno = EINVAL;
        return -1;
    }

    return 0;
}

void logger_close(logger_t *logger)
{
    if (logger == NULL) {
        return;
    }

    if (logger->file != NULL) {
        fflush(logger->file);
        fclose(logger->file);
        logger->file = NULL;
    }

    pthread_mutex_destroy(&logger->mutex);
}

void logger_log_fields(logger_t *logger,
                       log_level_t level,
                       const char *component,
                       const char *event,
                       size_t field_count,
                       const log_field_t *fields)
{
    struct timespec ts;
    char timestamp[64];
    size_t index;

    if (logger == NULL || logger->file == NULL) {
        return;
    }

    clock_gettime(CLOCK_REALTIME, &ts);
    util_format_timestamp_utc(ts, timestamp, sizeof(timestamp));

    pthread_mutex_lock(&logger->mutex);
    fprintf(logger->file,
            "{\"ts\":\"%s\",\"level\":\"%s\",\"component\":\"",
            timestamp,
            log_level_name(level));
    logger_write_escaped(logger->file, component != NULL ? component : "");
    fputs("\",\"event\":\"", logger->file);
    logger_write_escaped(logger->file, event != NULL ? event : "");
    fputc('"', logger->file);

    for (index = 0; index < field_count; index++) {
        const log_field_t *field = &fields[index];
        if (field->key == NULL) {
            continue;
        }
        fprintf(logger->file, ",\"%s\":", field->key);
        if (field->type == LOG_FIELD_INT) {
            fprintf(logger->file, "%ld", field->int_value);
        } else {
            fputc('"', logger->file);
            logger_write_escaped(logger->file, field->string_value != NULL ? field->string_value : "");
            fputc('"', logger->file);
        }
    }

    fputs("}\n", logger->file);
    fflush(logger->file);
    pthread_mutex_unlock(&logger->mutex);
}
