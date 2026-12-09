// License: GPLv3
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif

#include "conpty-bridge.h"
#include "conpty-monitor.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

static void
strip_filename_utf8(char *path) {
    char *last = NULL;
    for (char *p = path; *p; p++) {
        if (*p == '\\' || *p == '/') last = p;
    }
    if (last) *last = 0;
}

static bool
find_wsl_bridge_mnt_path(char *out_mnt, size_t out_sz) {
    const char *env_disable = getenv("KITTY_WSL_BRIDGE");
    if (env_disable && strcmp(env_disable, "0") == 0) return false;

    char candidates[3][MAX_PATH * 2];
    int ncand = 0;
    WCHAR wbuf[MAX_PATH * 2] = {0};

    if (GetModuleFileNameW(NULL, wbuf, (DWORD)(sizeof(wbuf) / sizeof(wbuf[0]) - 1)) > 0) {
        char utf8[MAX_PATH * 2] = {0};
        if (WideCharToMultiByte(CP_UTF8, 0, wbuf, -1, utf8, (int)sizeof(utf8), NULL, NULL) > 0) {
            strip_filename_utf8(utf8);
            snprintf(candidates[ncand++], sizeof(candidates[0]), "%s\\kitty-wsl-bridge", utf8);
        }
    }
    HMODULE self_mod = NULL;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCWSTR)(void *)find_wsl_bridge_mnt_path, &self_mod) &&
        self_mod &&
        GetModuleFileNameW(self_mod, wbuf, (DWORD)(sizeof(wbuf) / sizeof(wbuf[0]) - 1)) > 0) {
        char utf8[MAX_PATH * 2] = {0};
        if (WideCharToMultiByte(CP_UTF8, 0, wbuf, -1, utf8, (int)sizeof(utf8), NULL, NULL) > 0) {
            strip_filename_utf8(utf8);
            snprintf(candidates[ncand++], sizeof(candidates[0]), "%s\\kitty-wsl-bridge", utf8);
            snprintf(candidates[ncand++], sizeof(candidates[0]), "%s\\launcher\\kitty-wsl-bridge", utf8);
        }
    }

    for (int i = 0; i < ncand; i++) {
        WCHAR *wc = utf8_to_wide(candidates[i]);
        if (!wc) continue;
        DWORD attr = GetFileAttributesW(wc);
        free(wc);
        if (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
            // Convert "D:\foo\bar" -> "/mnt/d/foo/bar"
            const char *p = candidates[i];
            if (isalpha((unsigned char)p[0]) && p[1] == ':' && (p[2] == '\\' || p[2] == '/')) {
                char drv = (char)tolower((unsigned char)p[0]);
                int n = snprintf(out_mnt, out_sz, "/mnt/%c/", drv);
                if (n <= 0 || (size_t)n >= out_sz) return false;
                size_t j = (size_t)n;
                for (const char *q = p + 3; *q && j + 1 < out_sz; q++) {
                    out_mnt[j++] = (*q == '\\') ? '/' : *q;
                }
                out_mnt[j] = 0;
                return true;
            }
        }
    }
    return false;
}

static int
ascii_casecmp(const char *a, const char *b) {
    while (*a && *b) {
        int ca = tolower((unsigned char)*a++);
        int cb = tolower((unsigned char)*b++);
        if (ca != cb) return ca - cb;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

static bool
is_wsl_management_flag(const char *tok) {
    static const char *const mgmt[] = {
        "-l", "--list", "--status", "--version", "-v", "--shutdown",
        "-t", "--terminate", "--install", "--unregister", "--export",
        "--import", "--import-in-place", "--mount", "--unmount",
        "--update", "--set-default", "-s", "--set-version",
        "--set-default-version", "--manage", "-h", "--help", NULL
    };
    for (int i = 0; mgmt[i]; i++) {
        if (ascii_casecmp(tok, mgmt[i]) == 0) return true;
    }
    return false;
}

static bool
is_wsl_flag_with_arg(const char *tok) {
    static const char *const with_arg[] = {
        "-d", "--distribution", "-u", "--user", "--cd", "--shell-type", NULL
    };
    for (int i = 0; with_arg[i]; i++) {
        if (ascii_casecmp(tok, with_arg[i]) == 0) return true;
    }
    return false;
}

// If command_utf8 is an interactive wsl.exe invocation, returns a malloc'd
// rewritten command line that runs kitty-wsl-bridge inside WSL without ConPTY.
static char *
maybe_build_wsl_bridge_command(const char *command_utf8, const char *bridge_mnt, uint16_t cols, uint16_t rows, uint16_t ctrl_port) {
    if (!command_utf8 || !command_utf8[0]) return NULL;
    const char *p = command_utf8;
    while (*p == ' ' || *p == '\t') p++;
    if (!*p) return NULL;

    const char *exe_start = p;
    bool quoted = (*p == '"');
    if (quoted) {
        p++;
        while (*p && *p != '"') p++;
        if (*p == '"') p++;
    } else {
        while (*p && *p != ' ' && *p != '\t') p++;
    }
    size_t exe_raw_len = (size_t)(p - exe_start);
    if (exe_raw_len == 0 || exe_raw_len >= MAX_PATH * 2) return NULL;

    char exe_tok[MAX_PATH * 2];
    memcpy(exe_tok, exe_start, exe_raw_len);
    exe_tok[exe_raw_len] = 0;

    // Extract unquoted basename
    const char *unq = exe_tok;
    size_t unq_len = exe_raw_len;
    if (unq_len >= 2 && unq[0] == '"' && unq[unq_len - 1] == '"') {
        unq++;
        unq_len -= 2;
    }
    char base[MAX_PATH * 2];
    if (unq_len >= sizeof(base)) return NULL;
    memcpy(base, unq, unq_len);
    base[unq_len] = 0;
    const char *slash = strrchr(base, '\\');
    const char *fslash = strrchr(base, '/');
    const char *bname = base;
    if (slash && slash + 1 > bname) bname = slash + 1;
    if (fslash && fslash + 1 > bname) bname = fslash + 1;
    if (ascii_casecmp(bname, "wsl") != 0 && ascii_casecmp(bname, "wsl.exe") != 0) {
        return NULL;
    }

    // Split wsl flags vs subcommand
    const char *flags_start = p;
    const char *flags_end = p;
    const char *subcmd = NULL;
    while (*p) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        const char *tok_start = p;
        if (*p == '"') {
            p++;
            while (*p && *p != '"') p++;
            if (*p == '"') p++;
        } else {
            while (*p && *p != ' ' && *p != '\t') p++;
        }
        size_t tlen = (size_t)(p - tok_start);
        char tok[128] = {0};
        if (tlen < sizeof(tok)) {
            memcpy(tok, tok_start, tlen);
            tok[tlen] = 0;
        }
        if (strcmp(tok, "--") == 0 || ascii_casecmp(tok, "-e") == 0 || ascii_casecmp(tok, "--exec") == 0) {
            while (*p == ' ' || *p == '\t') p++;
            if (*p) subcmd = p;
            break;
        }
        if (tok[0] == '-') {
            if (is_wsl_management_flag(tok)) return NULL;
            flags_end = p;
            if (is_wsl_flag_with_arg(tok)) {
                while (*p == ' ' || *p == '\t') p++;
                if (*p == '"') {
                    p++;
                    while (*p && *p != '"') p++;
                    if (*p == '"') p++;
                } else {
                    while (*p && *p != ' ' && *p != '\t') p++;
                }
                flags_end = p;
            }
            continue;
        }
        subcmd = tok_start;
        break;
    }

    size_t flags_len = (size_t)(flags_end - flags_start);
    size_t sub_len = subcmd ? strlen(subcmd) : 0;
    size_t need = exe_raw_len + flags_len + strlen(bridge_mnt) + sub_len + 128;
    char *rewritten = calloc(need, 1);
    if (!rewritten) return NULL;

    if (subcmd && sub_len > 0) {
        snprintf(rewritten, need, "%.*s%.*s -- \"%s\" %u %u %u -- %s",
                 (int)exe_raw_len, exe_start,
                 (int)flags_len, flags_start,
                 bridge_mnt, (unsigned)cols, (unsigned)rows, (unsigned)ctrl_port,
                 subcmd);
    } else {
        snprintf(rewritten, need, "%.*s%.*s -- \"%s\" %u %u %u",
                 (int)exe_raw_len, exe_start,
                 (int)flags_len, flags_start,
                 bridge_mnt, (unsigned)cols, (unsigned)rows, (unsigned)ctrl_port);
    }
    return rewritten;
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

    uint16_t init_cols = cols > 0 ? cols : 80;
    uint16_t init_rows = rows > 0 ? rows : 24;
    COORD size = {.X = (SHORT)init_cols, .Y = (SHORT)init_rows};

    char bridge_mnt[MAX_PATH * 2] = {0};
    char *wsl_cmd = NULL;
    bool use_wsl_direct = false;
    if (find_wsl_bridge_mnt_path(bridge_mnt, sizeof(bridge_mnt))) {
        // Probe whether command_utf8 is an interactive wsl.exe launch
        char *probe = maybe_build_wsl_bridge_command(command_utf8, bridge_mnt, init_cols, init_rows, 0);
        if (probe) {
            free(probe);
            use_wsl_direct = true;
        }
    }

    HRESULT hr;
    if (use_wsl_direct) {
        hr = conpty_open_direct_pipe(&b->session, size);
        if (SUCCEEDED(hr)) {
            wsl_cmd = maybe_build_wsl_bridge_command(command_utf8, bridge_mnt, init_cols, init_rows, b->session.ctrl_port);
        }
    } else {
        hr = conpty_open(&b->session, size);
    }
    if (FAILED(hr)) {
        free(wsl_cmd);
        if (errbuf && errbuf_sz) snprintf(errbuf, errbuf_sz, "conpty_open failed: HRESULT 0x%08lx", (unsigned long)hr);
        free(b);
        return NULL;
    }

    hr = conpty_monitor_init(&b->monitor, &b->session, parser, on_input_ready, b);
    if (FAILED(hr)) {
        free(wsl_cmd);
        if (errbuf && errbuf_sz) snprintf(errbuf, errbuf_sz, "conpty_monitor_init failed: HRESULT 0x%08lx", (unsigned long)hr);
        conpty_destroy(&b->session);
        free(b);
        return NULL;
    }

    WCHAR *cmd_w = utf8_to_wide(wsl_cmd ? wsl_cmd : command_utf8);
    free(wsl_cmd);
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
