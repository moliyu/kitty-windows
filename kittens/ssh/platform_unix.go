//go:build !windows

// License: GPLv3

package ssh

import (
	"fmt"
	"io/fs"
	"os"
	"os/signal"
	"syscall"
	"time"

	"golang.org/x/sys/unix"
)

func ssh_supports_control_master(_ string) bool {
	return true
}

func check_shm_owner(s fs.FileInfo) error {
	if stat, ok := s.Sys().(syscall.Stat_t); ok {
		if os.Getuid() != int(stat.Uid) || os.Getgid() != int(stat.Gid) {
			return fmt.Errorf("Incorrect owner on SHM file")
		}
	}
	if s.Mode().Perm() != 0o600 {
		return fmt.Errorf("Incorrect permissions on SHM file")
	}
	return nil
}

func notify_ssh_signals(sigs chan<- os.Signal) {
	signal.Notify(sigs, unix.SIGINT, unix.SIGTERM)
}

func signal_terminate(p *os.Process) {
	_ = p.Signal(unix.SIGTERM)
}

func reraise_sigint() {
	_ = unix.Kill(os.Getpid(), unix.SIGINT)
}

type tar_file_stat struct {
	is_regular bool
	is_dir     bool
	is_symlink bool
	perm       int64
	mtime      time.Time
	atime      time.Time
	ctime      time.Time
	dev        uint64
	ino        uint64
}

func tar_lstat(local_path string) (tar_file_stat, error) {
	var s unix.Stat_t
	if err := unix.Lstat(local_path, &s); err != nil {
		return tar_file_stat{}, err
	}
	kind := s.Mode & unix.S_IFMT
	return tar_file_stat{
		is_regular: kind == unix.S_IFREG,
		is_dir:     kind == unix.S_IFDIR,
		is_symlink: kind == unix.S_IFLNK,
		perm:       int64(s.Mode & 0o777),
		mtime:      time.Unix(s.Mtim.Unix()),
		atime:      time.Unix(s.Atim.Unix()),
		ctime:      time.Unix(s.Ctim.Unix()),
		dev:        uint64(s.Dev),
		ino:        uint64(s.Ino),
	}, nil
}
