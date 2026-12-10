// License: GPLv3
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <windows.h>

typedef struct {
    HPCON terminal;
    HANDLE input;
    HANDLE output;
    HANDLE process;
    HANDLE job;
    DWORD pid;
    SRWLOCK terminal_lock;
    // Direct-pipe mode (WSL Direct-PTY bridge, completely bypassing ConPTY)
    bool direct_pipe;
    HANDLE child_stdin;
    HANDLE child_stdout;
    uintptr_t ctrl_listen_sock;
    uintptr_t ctrl_peer_sock;
    HANDLE ctrl_thread;
    uint16_t ctrl_port;
    COORD last_size;
} ConPTY;

// Returns the active ConPTY backend ("conpty.dll" or "kernel32.dll").
const char *conpty_backend_name(void);

// Start with a zero-initialized session. This opens two synchronous pipes
// owned by the session. Service output independently of writes to input.
HRESULT conpty_open(ConPTY *session, COORD size);

// Open a raw direct-pipe session (no ConPTY) with a loopback TCP resize control
// channel for the WSL direct-PTY bridge.
HRESULT conpty_open_direct_pipe(ConPTY *session, COORD size);

// Start the output reader before spawning. The command line is mutable, as
// required by CreateProcessW. cwd and the UTF-16 environment block are optional.
HRESULT conpty_spawn(ConPTY *session, const WCHAR *exe, WCHAR *command,
                     const WCHAR *cwd, WCHAR *environment);
HRESULT conpty_resize(ConPTY *session, COORD size);

// Keep the output reader running until EOF. On older Windows builds closing
// the terminal can block while there is still output to read.
void conpty_close_terminal(ConPTY *session);

// Call when both I/O workers have stopped. If the terminal is still open,
// discard unread output before closing it so teardown cannot wait on a reader.
// Serialize open, spawn and destroy on the owner thread. Resize and terminal
// close can race; a resize after close has started returns E_UNEXPECTED.
void conpty_destroy(ConPTY *session);
