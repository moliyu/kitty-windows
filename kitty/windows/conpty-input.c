// License: GPLv3
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include "conpty-input.h"

#include <stdlib.h>
#include <string.h>

#define CONPTY_INPUT_SHRINK_THRESHOLD 4096u
#define CONPTY_INPUT_WRITE_CHUNK 8192u

HRESULT
conpty_input_init(ConPTYInput *input, const ConPTY *session, size_t limit) {
    if (input->pipe || !session->input) return E_UNEXPECTED;
    *input = (ConPTYInput){
        .pipe = session->input,
        .lock = SRWLOCK_INIT,
        .readable = CONDITION_VARIABLE_INIT,
        .limit = limit ? limit : CONPTY_INPUT_DEFAULT_LIMIT,
    };
    return S_OK;
}

void
conpty_input_destroy(ConPTYInput *input) {
    free(input->buf);
    *input = (ConPTYInput){0};
}

HRESULT
conpty_input_write(ConPTYInput *input, const void *data, size_t size) {
    if (size && !data) return E_INVALIDARG;
    AcquireSRWLockExclusive(&input->lock);
    if (!input->pipe || input->stopping) {
        ReleaseSRWLockExclusive(&input->lock);
        return E_UNEXPECTED;
    }
    if (!size) {
        ReleaseSRWLockExclusive(&input->lock);
        return S_OK;
    }
    const size_t pending = input->used - input->start;
    if (size > input->limit || pending > input->limit - size) {
        ReleaseSRWLockExclusive(&input->lock);
        return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
    }
    if (input->capacity - input->used < size) {
        if (input->start) {
            memmove(input->buf, input->buf + input->start, pending);
            input->start = 0;
            input->used = pending;
        }
        if (input->capacity - pending < size) {
            const size_t needed = pending + size;
            size_t grown = input->capacity ? (input->capacity <= input->limit / 2 ? input->capacity * 2 : input->limit)
                                           : CONPTY_INPUT_SHRINK_THRESHOLD;
            if (grown < needed) grown = needed;
            if (grown > input->limit) grown = input->limit;
            uint8_t *next = realloc(input->buf, grown);
            if (!next) {
                ReleaseSRWLockExclusive(&input->lock);
                return E_OUTOFMEMORY;
            }
            input->buf = next;
            input->capacity = grown;
        }
    }
    memcpy(input->buf + input->used, data, size);
    input->used += size;
    const BOOL was_empty = pending == 0;
    ReleaseSRWLockExclusive(&input->lock);
    if (was_empty) WakeConditionVariable(&input->readable);
    return S_OK;
}

DWORD
conpty_input_run(ConPTYInput *input) {
    uint8_t chunk[CONPTY_INPUT_WRITE_CHUNK];
    for (;;) {
        AcquireSRWLockExclusive(&input->lock);
        while (input->start == input->used && !input->stopping) {
            if (!SleepConditionVariableSRW(&input->readable, &input->lock, INFINITE, 0)) {
                DWORD err = GetLastError();
                input->stopping = TRUE;
                ReleaseSRWLockExclusive(&input->lock);
                return err;
            }
        }
        if (input->stopping) {
            input->start = input->used = 0;
            ReleaseSRWLockExclusive(&input->lock);
            return ERROR_SUCCESS;
        }
        size_t avail = input->used - input->start;
        size_t chunk_len = avail < sizeof(chunk) ? avail : sizeof(chunk);
        memcpy(chunk, input->buf + input->start, chunk_len);
        input->start += chunk_len;
        const size_t remaining = input->used - input->start;
        if (!remaining) {
            input->start = input->used = 0;
            if (input->capacity > CONPTY_INPUT_SHRINK_THRESHOLD) {
                uint8_t *shrunk = realloc(input->buf, CONPTY_INPUT_SHRINK_THRESHOLD);
                if (shrunk) {
                    input->buf = shrunk;
                    input->capacity = CONPTY_INPUT_SHRINK_THRESHOLD;
                }
            }
        } else if (input->start > remaining) {
            memmove(input->buf, input->buf + input->start, remaining);
            input->start = 0;
            input->used = remaining;
        }
        ReleaseSRWLockExclusive(&input->lock);

        size_t offset = 0;
        while (offset < chunk_len) {
            DWORD written = 0;
            if (!WriteFile(input->pipe, chunk + offset, (DWORD)(chunk_len - offset), &written, NULL)) {
                DWORD err = GetLastError();
                AcquireSRWLockExclusive(&input->lock);
                input->stopping = TRUE;
                input->start = input->used = 0;
                ReleaseSRWLockExclusive(&input->lock);
                if (err == ERROR_BROKEN_PIPE || err == ERROR_NO_DATA || err == ERROR_OPERATION_ABORTED) {
                    return ERROR_SUCCESS;
                }
                return err;
            }
            if (!written) break;
            offset += written;
        }
    }
}

void
conpty_input_stop(ConPTYInput *input) {
    AcquireSRWLockExclusive(&input->lock);
    input->stopping = TRUE;
    ReleaseSRWLockExclusive(&input->lock);
    WakeConditionVariable(&input->readable);
}
