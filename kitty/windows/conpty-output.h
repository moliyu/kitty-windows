// License: GPLv3
#pragma once

#include "conpty.h"
#include "../vt-parser-input.h"

typedef struct {
    HANDLE pipe;
    HANDLE space_available;
    HANDLE discard;
} ConPTYOutput;

// The session owns the pipe and must outlive the output worker.
HRESULT conpty_output_init(ConPTYOutput *output, const ConPTY *session);
void conpty_output_destroy(ConPTYOutput *output);

// Run on a dedicated worker with exclusive write access to the parser's input.
// input_ready schedules parsing on the main thread. The parser's
// write_space_created callback calls conpty_output_space_available().
// Returns ERROR_SUCCESS on EOF or the Win32 error code of the failed read/wait.
DWORD conpty_output_read(ConPTYOutput *output, Parser *parser,
                         void (*input_ready)(void *, size_t), void *data);
void conpty_output_space_available(ConPTYOutput *output);

// During shutdown the owner can drain the pipe even if the main thread has
// stopped parsing. Call before closing ConPTY, then join the worker before
// destroying the output, parser or session. One in-flight read can still commit.
void conpty_output_discard(ConPTYOutput *output);
