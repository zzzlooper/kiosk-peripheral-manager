#include "util.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <termios.h>
#include <unistd.h>

int util_mkdir_p(const char *path, mode_t mode)
{
    char working[PATH_MAX];
    char *cursor;

    if (path == NULL || path[0] == '\0') {
        errno = EINVAL;
        return -1;
    }

    util_copy_string(working, sizeof(working), path);
    cursor = working;

    if (cursor[0] == '/') {
        cursor++;
    }

    while (*cursor != '\0') {
        if (*cursor == '/') {
            *cursor = '\0';
            if (working[0] != '\0' && mkdir(working, mode) != 0 && errno != EEXIST) {
                return -1;
            }
            *cursor = '/';
        }
        cursor++;
    }

    if (mkdir(working, mode) != 0 && errno != EEXIST) {
        return -1;
    }

    return 0;
}

int util_ensure_parent_dir(const char *path, mode_t mode)
{
    char working[PATH_MAX];
    char *slash;

    if (path == NULL || path[0] == '\0') {
        errno = EINVAL;
        return -1;
    }

    util_copy_string(working, sizeof(working), path);
    slash = strrchr(working, '/');
    if (slash == NULL) {
        return 0;
    }

    if (slash == working) {
        return 0;
    }

    *slash = '\0';
    return util_mkdir_p(working, mode);
}

void util_trim(char *value)
{
    char *start;
    char *end;
    size_t length;

    if (value == NULL) {
        return;
    }

    start = value;
    while (*start != '\0' && isspace((unsigned char)*start)) {
        start++;
    }

    if (start != value) {
        memmove(value, start, strlen(start) + 1U);
    }

    length = strlen(value);
    if (length == 0U) {
        return;
    }

    end = value + length - 1U;
    while (end >= value && isspace((unsigned char)*end)) {
        *end = '\0';
        if (end == value) {
            break;
        }
        end--;
    }
}

void util_copy_string(char *dst, size_t dst_size, const char *src)
{
    if (dst == NULL || dst_size == 0U) {
        return;
    }

    if (src == NULL) {
        dst[0] = '\0';
        return;
    }

    snprintf(dst, dst_size, "%s", src);
}

int util_msleep(int ms)
{
    struct timespec request;
    struct timespec remaining;

    if (ms < 0) {
        errno = EINVAL;
        return -1;
    }

    request.tv_sec = ms / 1000;
    request.tv_nsec = (long)(ms % 1000) * 1000000L;
    while (nanosleep(&request, &remaining) != 0) {
        if (errno != EINTR) {
            return -1;
        }
        request = remaining;
    }
    return 0;
}

int util_configure_pty(int fd)
{
    struct termios tty;

    if (tcgetattr(fd, &tty) != 0) {
        return -1;
    }

    cfmakeraw(&tty);
    tty.c_cflag |= (CLOCAL | CREAD);

    if (tcsetattr(fd, TCSANOW, &tty) != 0) {
        return -1;
    }

    return 0;
}

int util_readlink_target(const char *path, char *buffer, size_t buffer_size)
{
    struct stat st;
    ssize_t length;

    if (path == NULL || buffer == NULL || buffer_size == 0U) {
        errno = EINVAL;
        return -1;
    }

    if (lstat(path, &st) != 0) {
        return -1;
    }

    if (S_ISLNK(st.st_mode)) {
        length = readlink(path, buffer, buffer_size - 1U);
        if (length < 0) {
            return -1;
        }
        buffer[length] = '\0';
        return 0;
    }

    util_copy_string(buffer, buffer_size, path);
    return 0;
}

void util_format_timestamp_utc(struct timespec ts, char *buffer, size_t size)
{
    struct tm tm_value;
    long millis;

    millis = ts.tv_nsec / 1000000L;
    gmtime_r(&ts.tv_sec, &tm_value);
    snprintf(buffer,
             size,
             "%04d-%02d-%02dT%02d:%02d:%02d.%03ldZ",
             tm_value.tm_year + 1900,
             tm_value.tm_mon + 1,
             tm_value.tm_mday,
             tm_value.tm_hour,
             tm_value.tm_min,
             tm_value.tm_sec,
             millis);
}

long util_now_ms(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (ts.tv_sec * 1000L) + (ts.tv_nsec / 1000000L);
}
