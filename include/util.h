#ifndef UTIL_H
#define UTIL_H

#include <stddef.h>
#include <sys/types.h>
#include <time.h>

int util_mkdir_p(const char *path, mode_t mode);
int util_ensure_parent_dir(const char *path, mode_t mode);
void util_trim(char *value);
void util_copy_string(char *dst, size_t dst_size, const char *src);
int util_msleep(int ms);
int util_configure_pty(int fd);
int util_readlink_target(const char *path, char *buffer, size_t buffer_size);
void util_format_timestamp_utc(struct timespec ts, char *buffer, size_t size);
long util_now_ms(void);

#endif
