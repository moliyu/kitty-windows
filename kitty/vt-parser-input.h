// License: GPLv3
#pragma once

#include <stddef.h>
#include <stdint.h>

typedef struct Parser Parser;

// A non-empty buffer must be committed, including after a failed read.
uint8_t *vt_parser_create_write_buffer(Parser *, size_t *);
void vt_parser_commit_write(Parser *, size_t);

typedef enum {
    PTY_READ_DATA,
    PTY_READ_IDLE,
    PTY_READ_FULL,
    PTY_READ_EOF,
    PTY_READ_ERROR,
} PtyReadStatus;

typedef PtyReadStatus (*PtyRead)(void *source, uint8_t *dest, size_t capacity, size_t *size);

static inline PtyReadStatus
read_pty_into_parser(Parser *parser, PtyRead read, void *source, size_t *size) {
    size_t capacity;
    uint8_t *dest = vt_parser_create_write_buffer(parser, &capacity);
    *size = 0;
    if (!capacity) return PTY_READ_FULL;
    PtyReadStatus status = read(source, dest, capacity, size);
    vt_parser_commit_write(parser, *size);
    return status;
}
