//go:build !windows

// License: GPLv3

package remote_file

import (
	"errors"
	"fmt"
	"io/fs"
	"os"
	"syscall"

	"golang.org/x/sys/unix"
)

func ssh_supports_control_master(_ string) bool {
	return true
}

func cleanup_signals() []os.Signal {
	return []os.Signal{unix.SIGINT, unix.SIGTERM, unix.SIGHUP}
}

func reraise_signal(sig os.Signal) error {
	return unix.Kill(os.Getpid(), sig.(syscall.Signal))
}

// can_replace reports whether existing can be replaced by renaming staged, a
// new file in the same directory, over it without losing anything: its inode
// identity (hard links), ownership, extended attributes, ACLs and file flags.
func can_replace(existing, staged *os.File) (bool, error) {
	est, err := existing.Stat()
	if err != nil {
		return false, err
	}
	sst, err := staged.Stat()
	if err != nil {
		return false, err
	}
	e, eok := est.Sys().(*syscall.Stat_t)
	s, sok := sst.Sys().(*syscall.Stat_t)
	if !est.Mode().IsRegular() || !eok || !sok || e.Nlink != 1 || e.Uid != s.Uid || e.Gid != s.Gid {
		return false, nil
	}
	return preserved_by_replacing(existing, staged)
}

func open_existing_dest(dest string) (*os.File, error) {
	// Open an existing destination before downloading so that permission
	// problems are reported up front. O_NONBLOCK prevents hanging on a FIFO
	// that has no reader. The destination is not truncated until later.
	out, err := os.OpenFile(dest, os.O_WRONLY|syscall.O_NONBLOCK, 0)
	switch {
	case err == nil:
		// Writes to a FIFO or device should block, as before.
		if err = unix.SetNonblock(int(out.Fd()), false); err != nil {
			out.Close()
			return nil, err
		}
		return out, nil
	case errors.Is(err, syscall.ENXIO):
		// Also returned for sockets and missing devices.
		if st, serr := os.Stat(dest); serr == nil && st.Mode()&fs.ModeNamedPipe != 0 {
			return nil, fmt.Errorf("%s is a FIFO with no process reading from it", dest)
		}
		return nil, err
	case errors.Is(err, fs.ErrNotExist):
		return nil, nil
	default:
		return nil, err
	}
}
