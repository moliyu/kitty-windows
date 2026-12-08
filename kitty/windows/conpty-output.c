// License: GPLv3
#include "conpty-output.h"

HRESULT
conpty_output_init(ConPTYOutput *output, const ConPTY *session) {
    if (output->pipe || !session->output) return E_UNEXPECTED;
    HANDLE space = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!space) return HRESULT_FROM_WIN32(GetLastError());
    HANDLE discard = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!discard) {
        HRESULT result = HRESULT_FROM_WIN32(GetLastError());
        CloseHandle(space);
        return result;
    }
    *output = (ConPTYOutput){.pipe = session->output, .space_available = space, .discard = discard};
    return S_OK;
}

void
conpty_output_destroy(ConPTYOutput *output) {
    if (output->discard) CloseHandle(output->discard);
    if (output->space_available) CloseHandle(output->space_available);
    *output = (ConPTYOutput){0};
}

typedef struct {
    HANDLE pipe;
    DWORD error;
} PipeRead;

static PtyReadStatus
read_pipe(void *source, uint8_t *dest, size_t capacity, size_t *size) {
    PipeRead *read = source;
    DWORD count;
    if (ReadFile(read->pipe, dest, capacity > MAXDWORD ? MAXDWORD : (DWORD)capacity, &count, NULL)) {
        *size = count;
        return count ? PTY_READ_DATA : PTY_READ_EOF;
    }
    read->error = GetLastError();
    return read->error == ERROR_BROKEN_PIPE || read->error == ERROR_HANDLE_EOF ? PTY_READ_EOF : PTY_READ_ERROR;
}

DWORD
conpty_output_read(ConPTYOutput *output, Parser *parser, void (*input_ready)(void *, size_t), void *data) {
    PipeRead read = {.pipe = output->pipe};
    const HANDLE events[] = {output->discard, output->space_available};
    uint8_t discarded[4096];
    for (;;) {
        DWORD wait = WaitForSingleObject(output->discard, 0);
        if (wait == WAIT_FAILED) return GetLastError();
        size_t size;
        const PtyReadStatus status = wait == WAIT_OBJECT_0 ?
            read_pipe(&read, discarded, sizeof(discarded), &size) :
            read_pty_into_parser(parser, read_pipe, &read, &size);
        if (status == PTY_READ_EOF) return ERROR_SUCCESS;
        if (status == PTY_READ_ERROR) return read.error;
        if (status == PTY_READ_FULL) {
            if (WaitForMultipleObjects(2, events, FALSE, INFINITE) == WAIT_FAILED) return GetLastError();
        } else if (status == PTY_READ_DATA && wait == WAIT_TIMEOUT) {
            input_ready(data, size);
        }
    }
}

void
conpty_output_space_available(ConPTYOutput *output) {
    SetEvent(output->space_available);
}

void
conpty_output_discard(ConPTYOutput *output) {
    SetEvent(output->discard);
}
