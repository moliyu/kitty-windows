// License: GPLv3
#pragma once

#include <errno.h>
#include <fcntl.h>
#include <stddef.h>
#include <sys/types.h>

#ifdef _WIN32
#ifndef O_CLOEXEC
#define O_CLOEXEC O_NOINHERIT
#endif
#ifndef O_NONBLOCK
#define O_NONBLOCK 0
#endif
#ifndef O_NOFOLLOW
#define O_NOFOLLOW 0
#endif
#ifndef O_DIRECTORY
#define O_DIRECTORY 0
#endif
#ifndef FNM_NOMATCH
#define FNM_NOMATCH 1
#endif
#ifndef S_ISLNK
#define S_ISLNK(m) (0)
#endif
#define lstat stat

ssize_t pread(int fd, void *buf, size_t count, off_t offset);
ssize_t pwrite(int fd, const void *buf, size_t count, off_t offset);
void explicit_bzero(void *s, size_t n);
int fnmatch(const char *pattern, const char *string, int flags);
int kitty_win32_mkstemp(char *template_path);

static inline int
openat(int dirfd, const char *path, int flags, mode_t mode) {
    (void)dirfd;
    (void)path;
    (void)flags;
    (void)mode;
    errno = ENOSYS;
    return -1;
}

static inline int
mkdirat(int dirfd, const char *path, mode_t mode) {
    (void)dirfd;
    (void)path;
    (void)mode;
    errno = ENOSYS;
    return -1;
}

static inline int
symlinkat(const char *target, int newdirfd, const char *linkpath) {
    (void)target;
    (void)newdirfd;
    (void)linkpath;
    errno = ENOSYS;
    return -1;
}

static inline ssize_t
readlink(const char *path, char *buf, size_t bufsiz) {
    (void)path;
    (void)buf;
    (void)bufsiz;
    errno = ENOSYS;
    return -1;
}

static inline int
shm_open(const char *name, int oflag, mode_t mode) {
    (void)name;
    (void)oflag;
    (void)mode;
    errno = ENOSYS;
    return -1;
}

static inline int
shm_unlink(const char *name) {
    (void)name;
    errno = ENOSYS;
    return -1;
}
#endif
