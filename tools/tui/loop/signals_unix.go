//go:build !windows

// License: GPLv3
package loop

import (
	"errors"
	"io"
	"os"
	"time"

	"golang.org/x/sys/unix"
)

type Signal = unix.Signal

const (
	sigINT   Signal = unix.SIGINT
	sigTERM  Signal = unix.SIGTERM
	sigHUP   Signal = unix.SIGHUP
	sigPIPE  Signal = unix.SIGPIPE
	sigTSTP  Signal = unix.SIGTSTP
	sigWINCH Signal = unix.SIGWINCH
	sigSTOP  Signal = unix.SIGSTOP
)

func handledSignals() []os.Signal {
	return []os.Signal{unix.SIGINT, unix.SIGTERM, unix.SIGTSTP, unix.SIGHUP, unix.SIGWINCH, unix.SIGPIPE}
}

func is_temporary_error(err error) bool {
	return errors.Is(err, unix.EINTR) || errors.Is(err, unix.EAGAIN) || errors.Is(err, unix.EWOULDBLOCK) || errors.Is(err, io.ErrShortWrite)
}

func is_eintr(err error) bool {
	return err == unix.EINTR
}

func kill_self(sig Signal) {
	_ = unix.Kill(os.Getpid(), sig)
	time.Sleep(20 * time.Millisecond)
}

func stop_self() {
	_ = unix.Kill(os.Getpid(), unix.SIGSTOP)
	time.Sleep(20 * time.Millisecond)
}
