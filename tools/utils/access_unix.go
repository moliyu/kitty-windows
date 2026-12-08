//go:build !windows

// License: GPLv3
package utils

import (
	"errors"
	"os"
	"syscall"

	"golang.org/x/sys/unix"
)

func isPathWritable(path string) bool {
	return unix.Access(path, unix.W_OK) == nil
}

func IsPathExecutable(path string) bool { return isPathExecutable(path) }

func IsPathReadable(path string) bool {
	return unix.Access(path, unix.R_OK) == nil
}

func IsPathReadableAndWritable(path string) bool {
	return unix.Access(path, unix.R_OK|unix.W_OK) == nil
}

func IsDirTraversable(path string) bool {
	return unix.Access(path, unix.R_OK|unix.X_OK) == nil
}

func ExecProcess(argv0 string, argv []string, env []string) error {
	return unix.Exec(argv0, argv, env)
}

func IsAgainOrBusy(err error) bool {
	return errors.Is(err, unix.EAGAIN) || errors.Is(err, unix.EBUSY)
}

func IsAgainOrEintr(err error) bool {
	return errors.Is(err, unix.EAGAIN) || errors.Is(err, unix.EINTR)
}

func OpenNonBlockFlag() int { return unix.O_NONBLOCK }

func KillProcessGroup(pid int) {
	_ = unix.Kill(-pid, unix.SIGKILL)
}

func DetachedSysProcAttr() *syscall.SysProcAttr {
	return &syscall.SysProcAttr{Setsid: true}
}

func Dup2(oldfd, newfd int) error {
	return unix.Dup2(oldfd, newfd)
}

func SignalReloadPid(pid int) error {
	return unix.Kill(pid, unix.SIGUSR1)
}

func isPathExecutable(path string) bool {
	return unix.Access(path, unix.X_OK) == nil
}

func isPathRWX(path string) bool {
	return unix.Access(path, unix.X_OK|unix.R_OK|unix.W_OK) == nil
}

func isOwnedPrivateDir(s os.FileInfo, path string) bool {
	stat, ok := s.Sys().(syscall.Stat_t)
	return ok && s.IsDir() && int(stat.Uid) == os.Geteuid() && s.Mode().Perm() == 0o700 && isPathRWX(path)
}

func mmapReadOnly(f *os.File, size int) ([]byte, bool) {
	data, err := unix.Mmap(int(f.Fd()), 0, size, unix.PROT_READ, unix.MAP_PRIVATE)
	return data, err == nil
}

func munmapReadOnly(data []byte) {
	_ = unix.Munmap(data)
}

func isNotDirError(err error) bool {
	return errors.Is(err, unix.ENOTDIR)
}
