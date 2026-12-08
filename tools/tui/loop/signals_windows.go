//go:build windows

// License: GPLv3
package loop

import (
	"errors"
	"io"
	"os"
	"syscall"
)

type Signal = syscall.Signal

const (
	sigINT   Signal = syscall.SIGINT
	sigTERM  Signal = syscall.SIGTERM
	sigHUP   Signal = syscall.SIGHUP
	sigPIPE  Signal = syscall.SIGPIPE
	sigTSTP  Signal = Signal(20)
	sigWINCH Signal = Signal(28)
	sigSTOP  Signal = Signal(19)
)

func handledSignals() []os.Signal {
	return []os.Signal{os.Interrupt, syscall.SIGTERM}
}

func is_temporary_error(err error) bool {
	return errors.Is(err, io.ErrShortWrite)
}

func is_eintr(err error) bool {
	return false
}

func kill_self(sig Signal) {
	os.Exit(128 + int(sig))
}

func stop_self() {}
