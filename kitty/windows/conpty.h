// License: GPLv3
#pragma once

#include <windows.h>

typedef struct {
    HPCON terminal;
    HANDLE input;
    HANDLE output;
    HANDLE process;
    DWORD pid;
    SRWLOCK terminal_lock;
} ConPTY;

// Start with a zero-initialized session. This opens two synchronous pipes
// owned by the session. Service output independently of writes to input.
HRESULT conpty_open(ConPTY *session, COORD size);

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
