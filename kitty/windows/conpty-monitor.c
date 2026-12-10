// License: GPLv3
#include "conpty-monitor.h"

static DWORD WINAPI
write_input(void *data) {
    ConPTYMonitor *monitor = data;
    return conpty_input_run(&monitor->input);
}

static DWORD WINAPI
read_output(void *data) {
    ConPTYMonitor *monitor = data;
    DWORD error = conpty_output_read(&monitor->output, monitor->parser, monitor->input_ready, monitor->data);
    // On a read failure, closing this end also unblocks ConPTY shutdown on
    // Windows builds where ClosePseudoConsole waits for pending output.
    CloseHandle(monitor->output.pipe);
    return error;
}

HRESULT
conpty_monitor_init(ConPTYMonitor *monitor, ConPTY *session, Parser *parser,
                    void (*input_ready)(void *, size_t), void *data) {
    if (monitor->reader || monitor->writer || !session->input || !session->output) return E_UNEXPECTED;
    if (!parser || !input_ready) return E_INVALIDARG;
    HRESULT result = conpty_input_init(&monitor->input, session, 0);
    if (FAILED(result)) return result;
    result = conpty_output_init(&monitor->output, session);
    if (FAILED(result)) {
        conpty_input_destroy(&monitor->input);
        return result;
    }
    monitor->close_requested = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (monitor->close_requested) {
        monitor->session = session;
        monitor->parser = parser;
        monitor->input_ready = input_ready;
        monitor->data = data;
        monitor->writer = CreateThread(NULL, 0, write_input, monitor, 0, NULL);
        if (monitor->writer) {
            monitor->reader = CreateThread(NULL, 0, read_output, monitor, 0, NULL);
            if (monitor->reader) {
                session->input = NULL;
                session->output = NULL;
                return S_OK;
            }
            result = HRESULT_FROM_WIN32(GetLastError());
            conpty_input_stop(&monitor->input);
            WaitForSingleObject(monitor->writer, INFINITE);
            CloseHandle(monitor->writer);
        } else {
            result = HRESULT_FROM_WIN32(GetLastError());
        }
        CloseHandle(monitor->close_requested);
    } else {
        result = HRESULT_FROM_WIN32(GetLastError());
    }
    conpty_output_destroy(&monitor->output);
    conpty_input_destroy(&monitor->input);
    *monitor = (ConPTYMonitor){0};
    return result;
}

HRESULT
conpty_monitor_write(ConPTYMonitor *monitor, const void *data, size_t size) {
    if (!monitor->writer) return E_UNEXPECTED;
    return conpty_input_write(&monitor->input, data, size);
}

static DWORD WINAPI
watch_child(void *data) {
    ConPTYMonitor *monitor = data;
    ConPTY *session = monitor->session;
    const HANDLE events[] = {session->process, monitor->close_requested, monitor->reader};
    ConPTYExit result = {0};
    if (WaitForMultipleObjects(3, events, FALSE, INFINITE) == WAIT_FAILED) {
        result.error = GetLastError();
        conpty_output_discard(&monitor->output);
    }
    conpty_input_stop(&monitor->input);
    conpty_close_terminal(session);
    WaitForSingleObject(monitor->writer, INFINITE);
    result.close_requested = WaitForSingleObject(monitor->close_requested, 0) == WAIT_OBJECT_0;
    if (result.close_requested) {
        if (WaitForSingleObject(session->process, 1500) == WAIT_TIMEOUT) {
            if (session->job) TerminateJobObject(session->job, 1);
            TerminateProcess(session->process, 1);
            WaitForSingleObject(session->process, 2000);
        }
        if (WaitForSingleObject(monitor->reader, 1500) == WAIT_TIMEOUT) {
            CancelSynchronousIo(monitor->reader);
            WaitForSingleObject(monitor->reader, 1000);
        }
    } else {
        WaitForSingleObject(monitor->reader, INFINITE);
        WaitForSingleObject(session->process, INFINITE);
    }
    if (!result.error && !GetExitCodeThread(monitor->reader, &result.error)) result.error = GetLastError();
    if (!result.error) {
        DWORD writer_error = ERROR_SUCCESS;
        if (!GetExitCodeThread(monitor->writer, &writer_error)) result.error = GetLastError();
        else if (writer_error != ERROR_SUCCESS) result.error = writer_error;
    }
    if (GetExitCodeProcess(session->process, &result.exit_code)) {
        result.exited = TRUE;
    } else if (!result.error) {
        result.error = GetLastError();
    }
    monitor->finished(monitor->data, result);
    return 0;
}

HRESULT
conpty_monitor_watch(ConPTYMonitor *monitor, void (*finished)(void *, ConPTYExit)) {
    if (!monitor->reader || monitor->watcher || !monitor->session->process) return E_UNEXPECTED;
    if (!finished) return E_INVALIDARG;
    monitor->finished = finished;
    monitor->watcher = CreateThread(NULL, 0, watch_child, monitor, 0, NULL);
    return monitor->watcher ? S_OK : HRESULT_FROM_WIN32(GetLastError());
}

void
conpty_monitor_space_available(void *data) {
    ConPTYMonitor *monitor = data;
    conpty_output_space_available(&monitor->output);
}

void
conpty_monitor_request_close(ConPTYMonitor *monitor) {
    if (!monitor->reader) return;
    SetEvent(monitor->close_requested);
    conpty_input_stop(&monitor->input);
    conpty_output_discard(&monitor->output);
}

void
conpty_monitor_destroy(ConPTYMonitor *monitor) {
    if (!monitor->reader) return;
    conpty_monitor_request_close(monitor);
    if (monitor->watcher) {
        WaitForSingleObject(monitor->watcher, INFINITE);
        CloseHandle(monitor->watcher);
    } else {
        conpty_close_terminal(monitor->session);
        WaitForSingleObject(monitor->writer, INFINITE);
        WaitForSingleObject(monitor->reader, INFINITE);
        if (monitor->session->process) WaitForSingleObject(monitor->session->process, INFINITE);
    }
    CloseHandle(monitor->writer);
    CloseHandle(monitor->reader);
    CloseHandle(monitor->close_requested);
    if (monitor->input.pipe) CloseHandle(monitor->input.pipe);
    conpty_output_destroy(&monitor->output);
    conpty_input_destroy(&monitor->input);
    *monitor = (ConPTYMonitor){0};
}
