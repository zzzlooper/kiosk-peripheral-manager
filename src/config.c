#include "config.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "util.h"

static int parse_int_value(const char *value, int *target)
{
    char *endptr = NULL;
    long parsed;

    errno = 0;
    parsed = strtol(value, &endptr, 10);
    if (errno != 0 || endptr == value || *endptr != '\0' || parsed <= 0 || parsed > 1000000L) {
        return -1;
    }

    *target = (int)parsed;
    return 0;
}

static int assign_key_value(app_config_t *config, const char *section, const char *key, const char *value)
{
    if (strcmp(section, "general") == 0) {
        if (strcmp(key, "log_path") == 0) {
            util_copy_string(config->general.log_path, sizeof(config->general.log_path), value);
            return 0;
        }
        if (strcmp(key, "device_dir") == 0) {
            util_copy_string(config->general.device_dir, sizeof(config->general.device_dir), value);
            return 0;
        }
        if (strcmp(key, "reconnect_interval_ms") == 0) {
            return parse_int_value(value, &config->general.reconnect_interval_ms);
        }
        if (strcmp(key, "event_queue_size") == 0) {
            return parse_int_value(value, &config->general.event_queue_size);
        }
        if (strcmp(key, "card_timeout_ms") == 0) {
            return parse_int_value(value, &config->general.card_timeout_ms);
        }
        if (strcmp(key, "printer_timeout_ms") == 0) {
            return parse_int_value(value, &config->general.printer_timeout_ms);
        }
        return -1;
    }

    if (strcmp(section, "scanner") == 0) {
        if (strcmp(key, "name") == 0) {
            util_copy_string(config->scanner.name, sizeof(config->scanner.name), value);
            return 0;
        }
        if (strcmp(key, "type") == 0) {
            util_copy_string(config->scanner.type, sizeof(config->scanner.type), value);
            return 0;
        }
        return -1;
    }

    if (strcmp(section, "card_reader") == 0) {
        if (strcmp(key, "name") == 0) {
            util_copy_string(config->card_reader.name, sizeof(config->card_reader.name), value);
            return 0;
        }
        if (strcmp(key, "type") == 0) {
            util_copy_string(config->card_reader.type, sizeof(config->card_reader.type), value);
            return 0;
        }
        return -1;
    }

    if (strcmp(section, "printer") == 0) {
        if (strcmp(key, "name") == 0) {
            util_copy_string(config->printer.name, sizeof(config->printer.name), value);
            return 0;
        }
        if (strcmp(key, "type") == 0) {
            util_copy_string(config->printer.type, sizeof(config->printer.type), value);
            return 0;
        }
        return -1;
    }

    return -1;
}

void config_init_defaults(app_config_t *config)
{
    memset(config, 0, sizeof(*config));

    util_copy_string(config->general.log_path,
                     sizeof(config->general.log_path),
                     "/tmp/kiosk/logs/kiosk.log");
    util_copy_string(config->general.device_dir,
                     sizeof(config->general.device_dir),
                     "/tmp/kiosk/dev");
    config->general.reconnect_interval_ms = 1000;
    config->general.event_queue_size = 256;
    config->general.card_timeout_ms = 3000;
    config->general.printer_timeout_ms = 3000;

    util_copy_string(config->scanner.name, sizeof(config->scanner.name), "scanner0");
    util_copy_string(config->scanner.type, sizeof(config->scanner.type), "fifo");

    util_copy_string(config->card_reader.name, sizeof(config->card_reader.name), "card0");
    util_copy_string(config->card_reader.type, sizeof(config->card_reader.type), "fifo");

    util_copy_string(config->printer.name, sizeof(config->printer.name), "printer0");
    util_copy_string(config->printer.type, sizeof(config->printer.type), "fifo");
}

int config_load(const char *path, app_config_t *config)
{
    FILE *file;
    char line[512];
    char section[64] = "";
    unsigned int line_number = 0;

    if (path == NULL || config == NULL) {
        errno = EINVAL;
        return -1;
    }

    config_init_defaults(config);

    file = fopen(path, "r");
    if (file == NULL) {
        return -1;
    }

    while (fgets(line, sizeof(line), file) != NULL) {
        char *equals;
        char *key;
        char *value;

        line_number++;
        util_trim(line);

        if (line[0] == '\0' || line[0] == '#' || line[0] == ';') {
            continue;
        }

        if (line[0] == '[') {
            char *closing = strchr(line, ']');
            if (closing == NULL) {
                fclose(file);
                errno = EINVAL;
                return -1;
            }
            *closing = '\0';
            util_copy_string(section, sizeof(section), line + 1);
            continue;
        }

        equals = strchr(line, '=');
        if (equals == NULL) {
            fclose(file);
            errno = EINVAL;
            return -1;
        }

        *equals = '\0';
        key = line;
        value = equals + 1;
        util_trim(key);
        util_trim(value);

        if (assign_key_value(config, section, key, value) != 0) {
            fclose(file);
            errno = EINVAL;
            return -1;
        }
    }

    fclose(file);
    return 0;
}
