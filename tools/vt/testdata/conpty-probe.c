// License: GPLv3
// Native console fixture for conpty_windows_test.go.
#define _WIN32_WINNT 0x0A00
#include "../../../kitty/windows/conpty-monitor.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s failed at line %d (Win32 error %lu)\n", #condition, __LINE__, (unsigned long)GetLastError()); \
        return 1; \
    } \
} while (0)

static int console_client(BOOL flood) {
    HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    WCHAR env[8];
    CHECK(GetEnvironmentVariableW(L"KITTY_CONPTY_TEST", env, sizeof(env) / sizeof(*env)) == 3 && wcscmp(env, L"yes") == 0);
    CONSOLE_SCREEN_BUFFER_INFO info;
    CHECK(GetConsoleScreenBufferInfo(output, &info));
    DWORD written;
    if (flood) {
        for (unsigned long line = 0;; ++line) {
            WCHAR text[96];
            int length = swprintf(text, sizeof(text) / sizeof(*text),
                L"flood %lu: abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789\r\n", line);
            CHECK(length > 0);
            if (!WriteConsoleW(output, text, (DWORD)length, &written, NULL)) return 0;
        }
    }
    CHECK(SetConsoleTextAttribute(output, FOREGROUND_RED | FOREGROUND_INTENSITY));
    const WCHAR marker[] = L"KITTY-\u989c\u8272";
    CHECK(WriteConsoleW(output, marker, (DWORD)(sizeof(marker) / sizeof(*marker) - 1), &written, NULL));
    CHECK(SetConsoleTextAttribute(output, info.wAttributes));
    WCHAR size[48];
    int length = swprintf(size, sizeof(size) / sizeof(*size), L"\r\nsize=%dx%d\r\n",
        info.srWindow.Right - info.srWindow.Left + 1, info.srWindow.Bottom - info.srWindow.Top + 1);
    CHECK(length > 0 && WriteConsoleW(output, size, (DWORD)length, &written, NULL));
    return 0;
}

// A small parser input buffer for the stand-alone fixture. Only blocked is
// shared with the owner thread. Production uses the real C VT buffer functions.
struct Parser {
    uint8_t buffer[4096];
    size_t reserved, committed;
    HANDLE full;
    volatile LONG blocked;
};

uint8_t *vt_parser_create_write_buffer(Parser *parser, size_t *capacity) {
    if (parser->reserved || parser->committed) abort();
    if (InterlockedCompareExchange(&parser->blocked, 0, 0)) {
        *capacity = 0;
        if (!SetEvent(parser->full)) abort();
    } else {
        *capacity = parser->reserved = sizeof(parser->buffer);
    }
    return parser->buffer;
}

void vt_parser_commit_write(Parser *parser, size_t size) {
    if (!parser->reserved || size > parser->reserved) abort();
    parser->reserved = 0;
    parser->committed = size;
}

struct output_reader {
    ConPTYMonitor monitor;
    Parser parser;
    HANDLE capture, finished;
    ConPTYExit result;
    size_t total;
    BOOL paused_once;
};

static void input_ready(void *data, size_t size) {
    struct output_reader *reader = data;
    if (!size || reader->parser.committed != size) abort();
    if (reader->capture) {
        DWORD written;
        if (!WriteFile(reader->capture, reader->parser.buffer, (DWORD)size, &written, NULL) || written != size) abort();
        if (!reader->paused_once) {
            reader->paused_once = TRUE;
            InterlockedExchange(&reader->parser.blocked, 1);
        }
    } else if ((reader->total += size) >= 65536) {
        InterlockedExchange(&reader->parser.blocked, 1);
    }
    reader->parser.committed = 0;
}

static void child_finished(void *data, ConPTYExit result) {
    struct output_reader *reader = data;
    if (reader->parser.reserved || reader->parser.committed) abort();
    reader->result = result;
    if (!SetEvent(reader->finished)) abort();
}

static int start_shell(ConPTY *session) {
    WCHAR cwd[MAX_PATH], exe[MAX_PATH];
    UINT length = GetCurrentDirectoryW(MAX_PATH, cwd);
    CHECK(length && length < MAX_PATH);
    length = GetSystemDirectoryW(exe, MAX_PATH);
    CHECK(length && length < MAX_PATH - 9);
    CHECK(SetCurrentDirectoryW(exe));
    wcscat(exe, L"\\cmd.exe");

    WCHAR command[] = L"cmd.exe /D /Q";
    WCHAR environment[] = L"KITTY_CONPTY_TEST=yes\0";
    CHECK(conpty_spawn(session, L".\\kitty-conpty-missing.exe", NULL, cwd, environment) == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND));
    CHECK(!session->process && !session->pid);
    CHECK(SUCCEEDED(conpty_spawn(session, exe, command, cwd, environment)));
    CHECK(GetProcessId(session->process) == session->pid);
    CHECK(conpty_spawn(session, exe, command, cwd, environment) == E_UNEXPECTED);
    return 0;
}

static DWORD WINAPI run_input_queue(void *data) {
    return conpty_input_run(data);
}

static int test_input_queue(void) {
    HANDLE r, w;
    CHECK(CreatePipe(&r, &w, NULL, 0));
    ConPTY fake = {.input = w};
    ConPTYInput q = {0};
    CHECK(SUCCEEDED(conpty_input_init(&q, &fake, 16)));
    CHECK(conpty_input_init(&q, &fake, 16) == E_UNEXPECTED);
    CHECK(conpty_input_write(&q, NULL, 1) == E_INVALIDARG);
    CHECK(SUCCEEDED(conpty_input_write(&q, NULL, 0)));
    CHECK(SUCCEEDED(conpty_input_write(&q, "0123456789", 10)));
    CHECK(conpty_input_write(&q, "abcdefg", 7) == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER));
    CHECK(SUCCEEDED(conpty_input_write(&q, "abcdef", 6)));
    conpty_input_stop(&q);
    CHECK(conpty_input_write(&q, "x", 1) == E_UNEXPECTED);
    conpty_input_destroy(&q);
    CloseHandle(r);
    CloseHandle(w);

    // Multi-chunk transfer (> 8 KiB chunk and > 4 KiB pipe buffer) + blocked WriteFile unblock on pipe close.
    CHECK(CreatePipe(&r, &w, NULL, 4096));
    fake.input = w;
    CHECK(SUCCEEDED(conpty_input_init(&q, &fake, 65536)));
    HANDLE writer = CreateThread(NULL, 0, run_input_queue, &q, 0, NULL);
    CHECK(writer);
    uint8_t payload[20000], received[20000];
    for (size_t i = 0; i < sizeof(payload); ++i) payload[i] = (uint8_t)(i * 31u + 7u);
    CHECK(SUCCEEDED(conpty_input_write(&q, payload, sizeof(payload))));
    size_t got = 0;
    while (got < sizeof(received)) {
        DWORD n = 0;
        CHECK(ReadFile(r, received + got, (DWORD)(sizeof(received) - got), &n, NULL) && n > 0);
        got += n;
    }
    CHECK(memcmp(payload, received, sizeof(payload)) == 0);
    // Now fill the 4 KiB pipe without reading so WriteFile blocks, then close the read end.
    CHECK(SUCCEEDED(conpty_input_write(&q, payload, sizeof(payload))));
    Sleep(20);
    conpty_input_stop(&q);
    CloseHandle(r);
    CHECK(WaitForSingleObject(writer, 5000) == WAIT_OBJECT_0);
    DWORD exit_code = 1;
    CHECK(GetExitCodeThread(writer, &exit_code) && exit_code == ERROR_SUCCESS);
    CloseHandle(writer);
    conpty_input_destroy(&q);
    CloseHandle(w);
    return 0;
}

static int run_session(BOOL flood) {
    if (test_input_queue()) return 1;
    ConPTY session = {0};
    CHECK(conpty_open(&session, (COORD){0, 25}) == E_INVALIDARG);
    CHECK(SUCCEEDED(conpty_open(&session, (COORD){80, 25})));
    CHECK(conpty_open(&session, (COORD){80, 25}) == E_UNEXPECTED);

    static struct output_reader reader;
    reader.finished = CreateEventW(NULL, TRUE, FALSE, NULL);
    reader.parser.full = CreateEventW(NULL, TRUE, FALSE, NULL);
    CHECK(reader.finished && reader.parser.full);
    if (!flood) {
        reader.capture = GetStdHandle(STD_OUTPUT_HANDLE);
        CHECK(reader.capture && reader.capture != INVALID_HANDLE_VALUE);
    }
    CHECK(SUCCEEDED(conpty_monitor_init(&reader.monitor, &session, &reader.parser, input_ready, &reader)));
    CHECK(!session.input && !session.output);
    CHECK(conpty_monitor_watch(&reader.monitor, child_finished) == E_UNEXPECTED);
    if (start_shell(&session)) return 1;
    CHECK(SUCCEEDED(conpty_monitor_watch(&reader.monitor, child_finished)));
    CHECK(conpty_resize(&session, (COORD){100, 0}) == E_INVALIDARG);
    CHECK(SUCCEEDED(conpty_resize(&session, (COORD){100, 32})));
    const char *command = flood ? ".\\conpty-probe.exe flood\r" :
        ".\\conpty-probe.exe client && exit /b 13\r";
    CHECK(SUCCEEDED(conpty_monitor_write(&reader.monitor, command, strlen(command))));

    CHECK(WaitForSingleObject(reader.parser.full, 8000) == WAIT_OBJECT_0);
    CHECK(WaitForSingleObject(reader.finished, 0) == WAIT_TIMEOUT);
    if (flood) {
        CHECK(WaitForSingleObject(session.process, 0) == WAIT_TIMEOUT);
        // Queue 128 KiB while the child is flooding stdout and not reading stdin,
        // verifying writes do not block the caller and close unblocks WriteFile.
        static char bulk[128 * 1024];
        memset(bulk, 'A', sizeof(bulk));
        CHECK(SUCCEEDED(conpty_monitor_write(&reader.monitor, bulk, sizeof(bulk))));
        conpty_monitor_request_close(&reader.monitor);
        conpty_monitor_request_close(&reader.monitor);
        CHECK(conpty_monitor_write(&reader.monitor, "x", 1) == E_UNEXPECTED);
    } else {
        InterlockedExchange(&reader.parser.blocked, 0);
        conpty_monitor_space_available(&reader.monitor);
    }

    CHECK(WaitForSingleObject(reader.finished, 8000) == WAIT_OBJECT_0);
    CHECK(conpty_resize(&session, (COORD){100, 32}) == E_UNEXPECTED);
    CHECK(conpty_monitor_write(&reader.monitor, "x", 1) == E_UNEXPECTED);
    CHECK(reader.result.error == ERROR_SUCCESS && reader.result.exited);
    CHECK(reader.result.close_requested == flood);
    if (!flood) CHECK(reader.result.exit_code == 13);
    CHECK(WaitForSingleObject(session.process, 0) == WAIT_OBJECT_0);
    conpty_monitor_destroy(&reader.monitor);
    conpty_destroy(&session);
    CHECK(!session.terminal && !session.input && !session.output && !session.process && !session.pid);

    CHECK(SUCCEEDED(conpty_open(&session, (COORD){80, 25})));
    CHECK(SUCCEEDED(conpty_monitor_init(&reader.monitor, &session, &reader.parser, input_ready, &reader)));
    conpty_monitor_destroy(&reader.monitor);
    conpty_monitor_destroy(&reader.monitor);
    conpty_destroy(&session);
    CloseHandle(reader.parser.full);
    CloseHandle(reader.finished);
    return 0;
}

int main(int argc, char **argv) {
    if (argc == 1) return run_session(FALSE);
    if (strcmp(argv[1], "close") == 0) return run_session(TRUE);
    if (strcmp(argv[1], "client") == 0) return console_client(FALSE);
    if (strcmp(argv[1], "flood") == 0) return console_client(TRUE);
    return 1;
}
