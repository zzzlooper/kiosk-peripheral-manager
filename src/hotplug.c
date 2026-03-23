#include "hotplug.h"

#include <dirent.h>
#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <unistd.h>

#include "logger.h"
#include "util.h"

static void refresh_one(app_t *app, peripheral_t *peripheral)
{
    char path[PATH_MAX];
    struct stat st;
    int exists;
    int was_present;
    size_t dir_len;
    size_t name_len;

    dir_len = strlen(app->config.general.device_dir);
    name_len = strlen(peripheral->name);
    if (dir_len + 1U + name_len + 1U > sizeof(path)) {
        logger_log_fields(&app->logger,
                          LOG_LEVEL_ERROR,
                          "hotplug",
                          "path_too_long",
                          1,
                          (log_field_t[]){LOG_FIELD_STR("device", peripheral->name)});
        return;
    }

    memcpy(path, app->config.general.device_dir, dir_len);
    path[dir_len] = '/';
    memcpy(path + dir_len + 1U, peripheral->name, name_len);
    path[dir_len + 1U + name_len] = '\0';
    exists = (lstat(path, &st) == 0);
    was_present = peripheral_is_present(peripheral);

    if (exists) {
        peripheral_mark_present(peripheral, path);
        if (!was_present) {
            logger_log_fields(&app->logger,
                              LOG_LEVEL_INFO,
                              "hotplug",
                              "device_added",
                              2,
                              (log_field_t[]){LOG_FIELD_STR("device", peripheral->name),
                                              LOG_FIELD_STR("path", path)});
        }
    } else if (was_present) {
        peripheral_mark_absent(peripheral);
        logger_log_fields(&app->logger,
                          LOG_LEVEL_WARN,
                          "hotplug",
                          "device_removed",
                          2,
                          (log_field_t[]){LOG_FIELD_STR("device", peripheral->name),
                                          LOG_FIELD_STR("path", path)});
    }
}

static void refresh_devices(app_t *app)
{
    size_t index;

    for (index = 0; index < sizeof(app->peripherals) / sizeof(app->peripherals[0]); index++) {
        refresh_one(app, &app->peripherals[index]);
    }
}

static void *hotplug_thread_main(void *arg)
{
    app_t *app = arg;
    int watch_fd;

    app->inotify_fd = inotify_init1(IN_NONBLOCK);
    if (app->inotify_fd < 0) {
        logger_log_fields(&app->logger,
                          LOG_LEVEL_ERROR,
                          "hotplug",
                          "inotify_init_failed",
                          1,
                          (log_field_t[]){LOG_FIELD_STR("errno", strerror(errno))});
        return NULL;
    }

    watch_fd = inotify_add_watch(app->inotify_fd,
                                 app->config.general.device_dir,
                                 IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO | IN_ATTRIB);
    if (watch_fd < 0) {
        logger_log_fields(&app->logger,
                          LOG_LEVEL_ERROR,
                          "hotplug",
                          "watch_failed",
                          2,
                          (log_field_t[]){LOG_FIELD_STR("path", app->config.general.device_dir),
                                          LOG_FIELD_STR("errno", strerror(errno))});
        close(app->inotify_fd);
        app->inotify_fd = -1;
        return NULL;
    }

    logger_log_fields(&app->logger,
                      LOG_LEVEL_INFO,
                      "hotplug",
                      "watch_started",
                      1,
                      (log_field_t[]){LOG_FIELD_STR("path", app->config.general.device_dir)});

    refresh_devices(app);

    while (!app_is_shutting_down(app)) {
        struct pollfd poll_fd;
        char buffer[4096];
        int rc;

        memset(&poll_fd, 0, sizeof(poll_fd));
        poll_fd.fd = app->inotify_fd;
        poll_fd.events = POLLIN;

        rc = poll(&poll_fd, 1, 500);
        if (rc < 0) {
            if (errno == EINTR) {
                refresh_devices(app);
                continue;
            }
            break;
        }
        if (rc == 0) {
            refresh_devices(app);
            continue;
        }
        if ((poll_fd.revents & (POLLERR | POLLHUP | POLLNVAL)) != 0) {
            refresh_devices(app);
            break;
        }

        if (read(app->inotify_fd, buffer, sizeof(buffer)) > 0) {
            refresh_devices(app);
            continue;
        }

        refresh_devices(app);
    }

    close(app->inotify_fd);
    app->inotify_fd = -1;
    return NULL;
}

int hotplug_start(app_t *app)
{
    if (pthread_create(&app->hotplug_thread, NULL, hotplug_thread_main, app) != 0) {
        errno = EINVAL;
        return -1;
    }
    app->hotplug_started = 1;
    return 0;
}

void hotplug_stop(app_t *app)
{
    if (app == NULL || !app->hotplug_started) {
        return;
    }

    if (app->inotify_fd >= 0) {
        close(app->inotify_fd);
        app->inotify_fd = -1;
    }

    pthread_join(app->hotplug_thread, NULL);
    app->hotplug_started = 0;
}
