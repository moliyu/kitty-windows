// License: GPLv3
#pragma once

#include "conpty-input.h"
#include "conpty-output.h"

typedef struct {
    DWORD exit_code, error;
    BOOL exited, close_requested;
} ConPTYExit;

typedef struct {
    ConPTY *session;
    Parser *parser;
    ConPTYInput input;
    ConPTYOutput output;
    HANDLE reader, writer, watcher, close_requested;
    void (*input_ready)(void *, size_t);
    void (*finished)(void *, ConPTYExit);
    void *data;
} ConPTYMonitor;

// The owner opens the session, initializes the monitor, then spawns the child
// and starts watching it. Keep the monitor, session and parser alive through
// conpty_monitor_destroy(). The monitor takes ownership of both pipe handles.
HRESULT conpty_monitor_init(ConPTYMonitor *monitor, ConPTY *session, Parser *parser,
                            void (*input_ready)(void *, size_t), void *data);

// Thread-safe, non-blocking write to the child's ConPTY input queue.
HRESULT conpty_monitor_write(ConPTYMonitor *monitor, const void *data, size_t size);

// finished runs on the watcher thread, after the last input_ready and after
// the process is signaled. Both callbacks schedule work on the main thread.
HRESULT conpty_monitor_watch(ConPTYMonitor *monitor, void (*finished)(void *, ConPTYExit));

// Use this directly as the parser's write_space_created callback.
void conpty_monitor_space_available(void *monitor);
void conpty_monitor_request_close(ConPTYMonitor *monitor);

// Join on the owner thread before freeing the parser or destroying the session.
void conpty_monitor_destroy(ConPTYMonitor *monitor);
