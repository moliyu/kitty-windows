// License: GPLv3
#ifndef _FILE_OFFSET_BITS
#define _FILE_OFFSET_BITS 64
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include "posix-compat.h"

#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdint.h>
#include <string.h>
#include <sys/stat.h>
#include <windows.h>

ssize_t
pread(int fd, void *buf, size_t count, off_t offset) {
    if (offset < 0) {
        errno = EINVAL;
        return -1;
    }
    HANDLE handle = (HANDLE)_get_osfhandle(fd);
    if (handle == INVALID_HANDLE_VALUE) {
        errno = EBADF;
        return -1;
    }
    if (count == 0) return 0;
    OVERLAPPED ov = {0};
    const uint64_t off = (uint64_t)offset;
    ov.Offset = (DWORD)(off & 0xffffffffu);
    ov.OffsetHigh = (DWORD)(off >> 32);
    const DWORD to_read = count > 0x7fffffffu ? 0x7fffffffu : (DWORD)count;
    DWORD read_bytes = 0;
    if (!ReadFile(handle, buf, to_read, &read_bytes, &ov)) {
        const DWORD err = GetLastError();
        if (err == ERROR_HANDLE_EOF) return 0;
        errno = err == ERROR_ACCESS_DENIED ? EACCES : EIO;
        return -1;
    }
    return (ssize_t)read_bytes;
}

ssize_t
pwrite(int fd, const void *buf, size_t count, off_t offset) {
    if (offset < 0) {
        errno = EINVAL;
        return -1;
    }
    HANDLE handle = (HANDLE)_get_osfhandle(fd);
    if (handle == INVALID_HANDLE_VALUE) {
        errno = EBADF;
        return -1;
    }
    if (count == 0) return 0;
    OVERLAPPED ov = {0};
    const uint64_t off = (uint64_t)offset;
    ov.Offset = (DWORD)(off & 0xffffffffu);
    ov.OffsetHigh = (DWORD)(off >> 32);
    const DWORD to_write = count > 0x7fffffffu ? 0x7fffffffu : (DWORD)count;
    DWORD written = 0;
    if (!WriteFile(handle, buf, to_write, &written, &ov)) {
        const DWORD err = GetLastError();
        errno = err == ERROR_ACCESS_DENIED ? EACCES : (err == ERROR_DISK_FULL ? ENOSPC : EIO);
        return -1;
    }
    return (ssize_t)written;
}

void
explicit_bzero(void *s, size_t n) {
    if (s && n) SecureZeroMemory(s, n);
}

static int
fnmatch_impl(const char *p, const char *s) {
    while (*p) {
        if (*p == '*') {
            while (*p == '*') p++;
            if (!*p) return 0;
            for (; *s; s++) {
                if (fnmatch_impl(p, s) == 0) return 0;
            }
            return FNM_NOMATCH;
        }
        if (!*s) return FNM_NOMATCH;
        if (*p == '?') {
            p++;
            s++;
        } else if (*p == '[') {
            p++;
            int neg = 0, matched = 0;
            if (*p == '!' || *p == '^') {
                neg = 1;
                p++;
            }
            const unsigned char sc = (unsigned char)*s;
            while (*p && *p != ']') {
                const unsigned char start = (unsigned char)*p++;
                if (*p == '-' && p[1] && p[1] != ']') {
                    p++;
                    const unsigned char end = (unsigned char)*p++;
                    if (sc >= start && sc <= end) matched = 1;
                } else if (sc == start) {
                    matched = 1;
                }
            }
            if (*p != ']') return FNM_NOMATCH;
            p++;
            if (matched == neg) return FNM_NOMATCH;
            s++;
        } else {
            if (*p == '\\' && p[1]) p++;
            if (*p != *s) return FNM_NOMATCH;
            p++;
            s++;
        }
    }
    return *s ? FNM_NOMATCH : 0;
}

int
fnmatch(const char *pattern, const char *string, int flags) {
    (void)flags;
    if (!pattern || !string) return FNM_NOMATCH;
    return fnmatch_impl(pattern, string);
}

int
kitty_win32_mkstemp(char *template_path) {
    if (!template_path) {
        errno = EINVAL;
        return -1;
    }
    size_t len = strlen(template_path);
    size_t num_x = 0;
    while (num_x < len && template_path[len - 1 - num_x] == 'X') num_x++;
    if (num_x < 6) {
        errno = EINVAL;
        return -1;
    }
    static const char alphabet[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    uint64_t state = GetTickCount64() ^ ((uint64_t)GetCurrentProcessId() << 32) ^ (uintptr_t)template_path;
    for (int attempt = 0; attempt < 256; attempt++) {
        for (size_t i = 0; i < num_x; i++) {
            state = state * 6364136223846793005ull + 1442695040888963407ull;
            template_path[len - num_x + i] = alphabet[(state >> 32) % (sizeof(alphabet) - 1)];
        }
        int fd = _open(template_path, _O_CREAT | _O_EXCL | _O_RDWR | _O_BINARY | _O_NOINHERIT, _S_IREAD | _S_IWRITE);
        if (fd >= 0) return fd;
        if (errno != EEXIST) return -1;
    }
    errno = EEXIST;
    return -1;
}
