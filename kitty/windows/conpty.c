// License: GPLv3
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include "conpty.h"

HRESULT
conpty_open(ConPTY *session, COORD size) {
    if (session->terminal || session->input || session->output || session->process) return E_UNEXPECTED;
    if (size.X <= 0 || size.Y <= 0) return E_INVALIDARG;

    ConPTY opened = {0};
    HANDLE input_read, output_write;
    if (!CreatePipe(&input_read, &opened.input, NULL, 0)) return HRESULT_FROM_WIN32(GetLastError());
    HRESULT result;
    if (CreatePipe(&opened.output, &output_write, NULL, 0)) {
        result = CreatePseudoConsole(size, input_read, output_write, 0, &opened.terminal);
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
conpty_spawn(ConPTY *session, const WCHAR *exe, WCHAR *command, const WCHAR *cwd, WCHAR *environment) {
    if (!session->terminal || session->process) return E_UNEXPECTED;
    if (!exe && !command) return E_INVALIDARG;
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
    }
    DeleteProcThreadAttributeList(startup.lpAttributeList);
    HeapFree(GetProcessHeap(), 0, startup.lpAttributeList);
    return result;
}

HRESULT
conpty_resize(ConPTY *session, COORD size) {
    if (size.X <= 0 || size.Y <= 0) return E_INVALIDARG;
    AcquireSRWLockExclusive(&session->terminal_lock);
    HRESULT result = session->terminal ? ResizePseudoConsole(session->terminal, size) : E_UNEXPECTED;
    ReleaseSRWLockExclusive(&session->terminal_lock);
    return result;
}

void
conpty_close_terminal(ConPTY *session) {
    AcquireSRWLockExclusive(&session->terminal_lock);
    HPCON terminal = session->terminal;
    session->terminal = NULL;
    ReleaseSRWLockExclusive(&session->terminal_lock);
    if (terminal) ClosePseudoConsole(terminal);
}

void
conpty_destroy(ConPTY *session) {
    if (session->output) CloseHandle(session->output);
    if (session->input) CloseHandle(session->input);
    conpty_close_terminal(session);
    if (session->process) CloseHandle(session->process);
    *session = (ConPTY){0};
}
