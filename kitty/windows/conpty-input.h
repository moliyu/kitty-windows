// License: GPLv3
#pragma once

#include "conpty.h"
#include <stddef.h>
#include <stdint.h>

#define CONPTY_INPUT_DEFAULT_LIMIT (100u * 1024u * 1024u)

typedef struct {
    HANDLE pipe;
    SRWLOCK lock;
    CONDITION_VARIABLE readable;
    uint8_t *buf;
    size_t capacity, start, used, limit;
    BOOL stopping;
} ConPTYInput;

// limit == 0 uses CONPTY_INPUT_DEFAULT_LIMIT (100 MiB, matching child-monitor.c).
// The caller retains ownership of session->input until it hands it off.
HRESULT conpty_input_init(ConPTYInput *input, const ConPTY *session, size_t limit);
void conpty_input_destroy(ConPTYInput *input);

// Thread-safe, non-blocking enqueue for keyboard input, pastes and VT replies.
// Returns HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) if the buffer limit
// would be exceeded, leaving previously queued bytes intact.
HRESULT conpty_input_write(ConPTYInput *input, const void *data, size_t size);

// Run on a dedicated writer thread. Drains queued bytes to input->pipe until
// conpty_input_stop() is called or the pipe closes.
// Returns ERROR_SUCCESS on orderly stop or broken pipe, or the Win32 error code.
DWORD conpty_input_run(ConPTYInput *input);

// Reject new writes and wake an idle writer thread. If the writer is blocked
// in WriteFile on a full pipe, closing the ConPTY terminal unblocks it.
void conpty_input_stop(ConPTYInput *input);
