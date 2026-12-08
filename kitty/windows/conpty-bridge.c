// License: GPLv3
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif

#include "conpty-bridge.h"
#include "conpty-monitor.h"
#include <stdio.h>
#include <stdlib.h>

struct ConPTYBridge {
    ConPTY session;
    ConPTYMonitor monitor;
    conpty_bridge_input_ready_fn input_ready;
    conpty_bridge_finished_fn finished;
    void *userdata;
};

static WCHAR *
utf8_to_wide(const char *s) {
    if (!s || !s[0]) return NULL;
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    if (n <= 0) return NULL;
    WCHAR *w = calloc((size_t)n, sizeof(WCHAR));
    if (!w) return NULL;
    if (!MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n)) {
        free(w);
        return NULL;
    }
    return w;
}

static WCHAR *
utf8_env_block_to_wide(const char *env_utf8, size_t len) {
    if (!env_utf8 || len == 0) return NULL;
    int n = MultiByteToWideChar(CP_UTF8, 0, env_utf8, (int)len, NULL, 0);
    if (n <= 0) return NULL;
    WCHAR *w = calloc((size_t)n + 2, sizeof(WCHAR));
    if (!w) return NULL;
    if (!MultiByteToWideChar(CP_UTF8, 0, env_utf8, (int)len, w, n)) {
        free(w);
        return NULL;
    }
    w[n] = 0;
    w[n + 1] = 0;
    return w;
}

static void
on_input_ready(void *data, size_t nbytes) {
    ConPTYBridge *b = (ConPTYBridge *)data;
    if (b && b->input_ready) b->input_ready(b->userdata, nbytes);
}

static void
on_finished(void *data, ConPTYExit ex) {
    ConPTYBridge *b = (ConPTYBridge *)data;
    if (b && b->finished) {
        b->finished(b->userdata, ex.exited ? true : false, (int)ex.exit_code, ex.close_requested ? true : false);
    }
}

ConPTYBridge *
conpty_bridge_spawn(
    const char *command_utf8,
    const char *cwd_utf8,
    const char *env_block_utf8,
    size_t env_block_len,
    uint16_t rows,
    uint16_t cols,
    Parser *parser,
    conpty_bridge_input_ready_fn input_ready,
    conpty_bridge_finished_fn finished,
    void *userdata,
    uint32_t *out_pid,
    char *errbuf,
    size_t errbuf_sz) {
    ConPTYBridge *b = calloc(1, sizeof(ConPTYBridge));
    if (!b) {
        if (errbuf && errbuf_sz) snprintf(errbuf, errbuf_sz, "Out of memory");
        return NULL;
    }
    b->input_ready = input_ready;
    b->finished = finished;
    b->userdata = userdata;

    COORD size = {.X = (SHORT)(cols > 0 ? cols : 80), .Y = (SHORT)(rows > 0 ? rows : 24)};
    HRESULT hr = conpty_open(&b->session, size);
    if (FAILED(hr)) {
        if (errbuf && errbuf_sz) snprintf(errbuf, errbuf_sz, "conpty_open failed: HRESULT 0x%08lx", (unsigned long)hr);
        free(b);
        return NULL;
    }

    hr = conpty_monitor_init(&b->monitor, &b->session, parser, on_input_ready, b);
    if (FAILED(hr)) {
        if (errbuf && errbuf_sz) snprintf(errbuf, errbuf_sz, "conpty_monitor_init failed: HRESULT 0x%08lx", (unsigned long)hr);
        conpty_destroy(&b->session);
        free(b);
        return NULL;
    }

    WCHAR *cmd_w = utf8_to_wide(command_utf8);
    WCHAR *cwd_w = utf8_to_wide(cwd_utf8);
    WCHAR *env_w = utf8_env_block_to_wide(env_block_utf8, env_block_len);
    if (!cmd_w) {
        free(cwd_w);
        free(env_w);
        if (errbuf && errbuf_sz) snprintf(errbuf, errbuf_sz, "Invalid command string");
        conpty_monitor_destroy(&b->monitor);
        conpty_destroy(&b->session);
        free(b);
        return NULL;
    }

    hr = conpty_spawn(&b->session, NULL, cmd_w, cwd_w, env_w);
    free(cmd_w);
    free(cwd_w);
    free(env_w);
    if (FAILED(hr)) {
        if (errbuf && errbuf_sz) snprintf(errbuf, errbuf_sz, "conpty_spawn failed: HRESULT 0x%08lx", (unsigned long)hr);
        conpty_monitor_destroy(&b->monitor);
        conpty_destroy(&b->session);
        free(b);
        return NULL;
    }

    if (out_pid) *out_pid = (uint32_t)b->session.pid;
    hr = conpty_monitor_watch(&b->monitor, on_finished);
    if (FAILED(hr)) {
        if (errbuf && errbuf_sz) snprintf(errbuf, errbuf_sz, "conpty_monitor_watch failed: HRESULT 0x%08lx", (unsigned long)hr);
        conpty_monitor_request_close(&b->monitor);
        conpty_monitor_destroy(&b->monitor);
        conpty_destroy(&b->session);
        free(b);
        return NULL;
    }
    return b;
}

bool
conpty_bridge_write(ConPTYBridge *bridge, const void *data, size_t size) {
    if (!bridge) return false;
    return SUCCEEDED(conpty_monitor_write(&bridge->monitor, data, size));
}

bool
conpty_bridge_resize(ConPTYBridge *bridge, uint16_t rows, uint16_t cols) {
    if (!bridge) return false;
    COORD size = {.X = (SHORT)(cols > 0 ? cols : 1), .Y = (SHORT)(rows > 0 ? rows : 1)};
    return SUCCEEDED(conpty_resize(&bridge->session, size));
}

void
conpty_bridge_space_available(ConPTYBridge *bridge) {
    if (bridge) conpty_monitor_space_available(&bridge->monitor);
}

void
conpty_bridge_request_close(ConPTYBridge *bridge) {
    if (bridge) conpty_monitor_request_close(&bridge->monitor);
}

void
conpty_bridge_destroy(ConPTYBridge *bridge) {
    if (!bridge) return;
    conpty_monitor_destroy(&bridge->monitor);
    conpty_destroy(&bridge->session);
    free(bridge);
}
