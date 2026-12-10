// License: GPLv3
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include "conpty.h"
#include <wchar.h>

#ifndef PSEUDOCONSOLE_GLYPH_WIDTH_GRAPHEMES
#define PSEUDOCONSOLE_GLYPH_WIDTH_GRAPHEMES 0x08
#endif

typedef HRESULT(WINAPI *pfn_CreatePseudoConsole)(COORD, HANDLE, HANDLE, DWORD, HPCON *);
typedef HRESULT(WINAPI *pfn_ResizePseudoConsole)(HPCON, COORD);
typedef VOID(WINAPI *pfn_ClosePseudoConsole)(HPCON);

static struct {
    INIT_ONCE once;
    HMODULE conpty_mod;
    pfn_CreatePseudoConsole create_fn;
    pfn_ResizePseudoConsole resize_fn;
    pfn_ClosePseudoConsole close_fn;
    bool using_conpty_dll;
} g_conpty_api = {0};

static bool
try_load_conpty_at(const WCHAR *dir, const WCHAR *subpath) {
    WCHAR full[MAX_PATH * 2];
    if (subpath && subpath[0]) {
        if (swprintf(full, sizeof(full) / sizeof(full[0]), L"%ls\\%ls\\conpty.dll", dir, subpath) <= 0) return false;
    } else {
        if (swprintf(full, sizeof(full) / sizeof(full[0]), L"%ls\\conpty.dll", dir) <= 0) return false;
    }
    if (GetFileAttributesW(full) == INVALID_FILE_ATTRIBUTES) return false;
    HMODULE mod = LoadLibraryExW(full, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!mod) return false;
    pfn_CreatePseudoConsole cfn = (pfn_CreatePseudoConsole)(void *)GetProcAddress(mod, "ConptyCreatePseudoConsole");
    pfn_ResizePseudoConsole rfn = (pfn_ResizePseudoConsole)(void *)GetProcAddress(mod, "ConptyResizePseudoConsole");
    pfn_ClosePseudoConsole xfn = (pfn_ClosePseudoConsole)(void *)GetProcAddress(mod, "ConptyClosePseudoConsole");
    if (cfn && rfn && xfn) {
        g_conpty_api.conpty_mod = mod;
        g_conpty_api.create_fn = cfn;
        g_conpty_api.resize_fn = rfn;
        g_conpty_api.close_fn = xfn;
        g_conpty_api.using_conpty_dll = true;
        return true;
    }
    FreeLibrary(mod);
    return false;
}

static void
strip_filename(WCHAR *path) {
    WCHAR *last = NULL;
    for (WCHAR *p = path; *p; p++) {
        if (*p == L'\\' || *p == L'/') last = p;
    }
    if (last) *last = 0;
}

static BOOL CALLBACK
init_conpty_api_once(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once;
    (void)param;
    (void)ctx;

    WCHAR dir[MAX_PATH * 2] = {0};
    // 1. Next to the host executable (portable bundle / installed kitty.exe)
    if (GetModuleFileNameW(NULL, dir, (DWORD)(sizeof(dir) / sizeof(dir[0]) - 1)) > 0) {
        strip_filename(dir);
        if (try_load_conpty_at(dir, NULL)) return TRUE;
    }
    // 2. Relative to this module (fast_data_types.pyd -> kitty/launcher/conpty.dll in dev tree)
    HMODULE self_mod = NULL;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCWSTR)(void *)init_conpty_api_once, &self_mod) &&
        self_mod &&
        GetModuleFileNameW(self_mod, dir, (DWORD)(sizeof(dir) / sizeof(dir[0]) - 1)) > 0) {
        strip_filename(dir);
        if (try_load_conpty_at(dir, NULL)) return TRUE;
        if (try_load_conpty_at(dir, L"launcher")) return TRUE;
    }
    // 3. Fallback to kernel32.dll built-in ConPTY
    g_conpty_api.create_fn = CreatePseudoConsole;
    g_conpty_api.resize_fn = ResizePseudoConsole;
    g_conpty_api.close_fn = ClosePseudoConsole;
    g_conpty_api.using_conpty_dll = false;
    return TRUE;
}

static void
ensure_conpty_api(void) {
    InitOnceExecuteOnce(&g_conpty_api.once, init_conpty_api_once, NULL, NULL);
}

const char *
conpty_backend_name(void) {
    ensure_conpty_api();
    return g_conpty_api.using_conpty_dll ? "conpty.dll" : "kernel32.dll";
}

static void
send_ctrl_size_locked(ConPTY *session, COORD size) {
    if (session->ctrl_peer_sock == (uintptr_t)INVALID_SOCKET || session->ctrl_peer_sock == 0) return;
    uint8_t pkt[4];
    uint16_t cols = (uint16_t)size.X;
    uint16_t rows = (uint16_t)size.Y;
    pkt[0] = (uint8_t)(cols & 0xff);
    pkt[1] = (uint8_t)((cols >> 8) & 0xff);
    pkt[2] = (uint8_t)(rows & 0xff);
    pkt[3] = (uint8_t)((rows >> 8) & 0xff);
    send((SOCKET)session->ctrl_peer_sock, (const char *)pkt, 4, 0);
}

static DWORD WINAPI
wsl_ctrl_accept_thread(LPVOID param) {
    ConPTY *session = (ConPTY *)param;
    SOCKET lsock = (SOCKET)session->ctrl_listen_sock;
    if (lsock == INVALID_SOCKET) return 0;

    SOCKET peer = accept(lsock, NULL, NULL);
    if (peer == INVALID_SOCKET) return 0;

    int nodelay = 1;
    setsockopt(peer, IPPROTO_TCP, TCP_NODELAY, (const char *)&nodelay, sizeof(nodelay));

    AcquireSRWLockExclusive(&session->terminal_lock);
    if (session->ctrl_listen_sock == (uintptr_t)INVALID_SOCKET) {
        ReleaseSRWLockExclusive(&session->terminal_lock);
        closesocket(peer);
        return 0;
    }
    session->ctrl_peer_sock = (uintptr_t)peer;
    if (session->last_size.X > 0 && session->last_size.Y > 0) {
        send_ctrl_size_locked(session, session->last_size);
    }
    ReleaseSRWLockExclusive(&session->terminal_lock);
    return 0;
}

HRESULT
conpty_open(ConPTY *session, COORD size) {
    if (session->terminal || session->input || session->output || session->process) return E_UNEXPECTED;
    if (size.X <= 0 || size.Y <= 0) return E_INVALIDARG;

    ensure_conpty_api();
    ConPTY opened = {0};
    opened.ctrl_listen_sock = (uintptr_t)INVALID_SOCKET;
    opened.ctrl_peer_sock = (uintptr_t)INVALID_SOCKET;
    HANDLE input_read, output_write;
    if (!CreatePipe(&input_read, &opened.input, NULL, 0)) return HRESULT_FROM_WIN32(GetLastError());
    HRESULT result;
    if (CreatePipe(&opened.output, &output_write, NULL, 0)) {
        DWORD flags = g_conpty_api.using_conpty_dll ? PSEUDOCONSOLE_GLYPH_WIDTH_GRAPHEMES : 0;
        result = g_conpty_api.create_fn(size, input_read, output_write, flags, &opened.terminal);
        if (FAILED(result) && flags != 0) {
            result = g_conpty_api.create_fn(size, input_read, output_write, 0, &opened.terminal);
        }
        CloseHandle(output_write);
        if (FAILED(result)) CloseHandle(opened.output);
    } else {
        result = HRESULT_FROM_WIN32(GetLastError());
    }
    CloseHandle(input_read);
    if (SUCCEEDED(result)) *session = opened;
    else CloseHandle(opened.input);
    return result;
}

HRESULT
conpty_open_direct_pipe(ConPTY *session, COORD size) {
    if (session->terminal || session->input || session->output || session->process) return E_UNEXPECTED;
    if (size.X <= 0 || size.Y <= 0) return E_INVALIDARG;

    WSADATA wsa;
    (void)WSAStartup(MAKEWORD(2, 2), &wsa);

    ConPTY opened = {0};
    opened.direct_pipe = true;
    opened.last_size = size;
    opened.ctrl_listen_sock = (uintptr_t)INVALID_SOCKET;
    opened.ctrl_peer_sock = (uintptr_t)INVALID_SOCKET;

    SECURITY_ATTRIBUTES sa = {0};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    if (!CreatePipe(&opened.child_stdin, &opened.input, &sa, 0)) {
        return HRESULT_FROM_WIN32(GetLastError());
    }
    SetHandleInformation(opened.input, HANDLE_FLAG_INHERIT, 0);

    if (!CreatePipe(&opened.output, &opened.child_stdout, &sa, 0)) {
        HRESULT hr = HRESULT_FROM_WIN32(GetLastError());
        CloseHandle(opened.child_stdin);
        CloseHandle(opened.input);
        return hr;
    }
    SetHandleInformation(opened.output, HANDLE_FLAG_INHERIT, 0);

    // Optional loopback TCP control socket for SIGWINCH resize events
    SOCKET lsock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (lsock != INVALID_SOCKET) {
        struct sockaddr_in addr = {0};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = 0;
        if (bind(lsock, (struct sockaddr *)&addr, sizeof(addr)) == 0 && listen(lsock, 1) == 0) {
            int alen = (int)sizeof(addr);
            if (getsockname(lsock, (struct sockaddr *)&addr, &alen) == 0) {
                opened.ctrl_port = ntohs(addr.sin_port);
                opened.ctrl_listen_sock = (uintptr_t)lsock;
            } else {
                closesocket(lsock);
            }
        } else {
            closesocket(lsock);
        }
    }

    *session = opened;
    if (session->ctrl_listen_sock != (uintptr_t)INVALID_SOCKET) {
        session->ctrl_thread = CreateThread(NULL, 0, wsl_ctrl_accept_thread, session, 0, NULL);
    }
    return S_OK;
}

static void
attach_child_to_job(ConPTY *session, HANDLE process) {
    HANDLE job = CreateJobObjectW(NULL, NULL);
    if (!job) return;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION info = {0};
    info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_BREAKAWAY_OK;
    if (SetInformationJobObject(job, JobObjectExtendedLimitInformation, &info, sizeof(info)) &&
        AssignProcessToJobObject(job, process)) {
        session->job = job;
    } else {
        CloseHandle(job);
    }
}

HRESULT
conpty_spawn(ConPTY *session, const WCHAR *exe, WCHAR *command, const WCHAR *cwd, WCHAR *environment) {
    if (session->process) return E_UNEXPECTED;
    if (!exe && !command) return E_INVALIDARG;

    if (session->direct_pipe) {
        if (!session->child_stdin || !session->child_stdout) return E_UNEXPECTED;
        STARTUPINFOW si = {0};
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = session->child_stdin;
        si.hStdOutput = session->child_stdout;
        si.hStdError = session->child_stdout;

        PROCESS_INFORMATION child = {0};
        HRESULT result = S_OK;
        if (!CreateProcessW(exe, command, NULL, NULL, TRUE, CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT,
                            environment, cwd, &si, &child)) {
            result = HRESULT_FROM_WIN32(GetLastError());
        } else {
            CloseHandle(child.hThread);
            session->process = child.hProcess;
            session->pid = child.dwProcessId;
            attach_child_to_job(session, child.hProcess);
        }
        CloseHandle(session->child_stdin);
        CloseHandle(session->child_stdout);
        session->child_stdin = NULL;
        session->child_stdout = NULL;
        return result;
    }

    if (!session->terminal) return E_UNEXPECTED;
    STARTUPINFOEXW startup = {0};
    startup.StartupInfo.cb = sizeof(startup);
    // An explicit empty set lets ConPTY provide the console handles. Without
    // this flag, redirected host standard handles can take precedence.
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;

    SIZE_T size = 0;
    InitializeProcThreadAttributeList(NULL, 1, 0, &size);
    if (!size) return HRESULT_FROM_WIN32(GetLastError());
    startup.lpAttributeList = HeapAlloc(GetProcessHeap(), 0, size);
    if (!startup.lpAttributeList) return E_OUTOFMEMORY;
    if (!InitializeProcThreadAttributeList(startup.lpAttributeList, 1, 0, &size)) {
        HRESULT result = HRESULT_FROM_WIN32(GetLastError());
        HeapFree(GetProcessHeap(), 0, startup.lpAttributeList);
        return result;
    }

    HRESULT result = S_OK;
    PROCESS_INFORMATION child;
    if (!UpdateProcThreadAttribute(startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE,
        session->terminal, sizeof(session->terminal), NULL, NULL)) {
        result = HRESULT_FROM_WIN32(GetLastError());
    } else if (!CreateProcessW(exe, command, NULL, NULL, FALSE, EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT,
        environment, cwd, &startup.StartupInfo, &child)) {
        result = HRESULT_FROM_WIN32(GetLastError());
    } else {
        CloseHandle(child.hThread);
        session->process = child.hProcess;
        session->pid = child.dwProcessId;
        attach_child_to_job(session, child.hProcess);
    }
    DeleteProcThreadAttributeList(startup.lpAttributeList);
    HeapFree(GetProcessHeap(), 0, startup.lpAttributeList);
    return result;
}

HRESULT
conpty_resize(ConPTY *session, COORD size) {
    if (size.X <= 0 || size.Y <= 0) return E_INVALIDARG;
    AcquireSRWLockExclusive(&session->terminal_lock);
    HRESULT result;
    if (session->direct_pipe) {
        session->last_size = size;
        send_ctrl_size_locked(session, size);
        result = S_OK;
    } else {
        ensure_conpty_api();
        result = session->terminal ? g_conpty_api.resize_fn(session->terminal, size) : E_UNEXPECTED;
    }
    ReleaseSRWLockExclusive(&session->terminal_lock);
    return result;
}

void
conpty_close_terminal(ConPTY *session) {
    AcquireSRWLockExclusive(&session->terminal_lock);
    HPCON terminal = session->terminal;
    session->terminal = NULL;
    SOCKET lsock = (SOCKET)session->ctrl_listen_sock;
    SOCKET psock = (SOCKET)session->ctrl_peer_sock;
    session->ctrl_listen_sock = (uintptr_t)INVALID_SOCKET;
    session->ctrl_peer_sock = (uintptr_t)INVALID_SOCKET;
    ReleaseSRWLockExclusive(&session->terminal_lock);
    if (terminal) {
        ensure_conpty_api();
        g_conpty_api.close_fn(terminal);
    }
    if (lsock != INVALID_SOCKET && lsock != 0) closesocket(lsock);
    if (psock != INVALID_SOCKET && psock != 0) closesocket(psock);
}

void
conpty_destroy(ConPTY *session) {
    if (session->child_stdin) CloseHandle(session->child_stdin);
    if (session->child_stdout) CloseHandle(session->child_stdout);
    if (session->output) CloseHandle(session->output);
    if (session->input) CloseHandle(session->input);
    conpty_close_terminal(session);
    if (session->ctrl_thread) {
        WaitForSingleObject(session->ctrl_thread, 2000);
        CloseHandle(session->ctrl_thread);
    }
    if (session->process) CloseHandle(session->process);
    if (session->job) CloseHandle(session->job);
    *session = (ConPTY){0};
}
