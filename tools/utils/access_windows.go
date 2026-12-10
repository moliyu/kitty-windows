//go:build windows

// License: GPLv3
package utils

import (
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"syscall"

	"golang.org/x/sys/windows"
)

func isPathWritable(path string) bool {
	st, err := os.Stat(path)
	return err == nil && st.Mode().Perm()&0o200 != 0
}

func IsPathExecutable(path string) bool { return isPathExecutable(path) }

func IsPathReadable(path string) bool {
	f, err := os.Open(path)
	if err != nil {
		return false
	}
	f.Close()
	return true
}

func IsPathReadableAndWritable(path string) bool {
	st, err := os.Stat(path)
	return err == nil && st.Mode().Perm()&0o600 != 0
}

func IsDirTraversable(path string) bool {
	st, err := os.Stat(path)
	return err == nil && st.IsDir()
}

func ExecProcess(argv0 string, argv []string, env []string) error {
	var args []string
	if len(argv) > 1 {
		args = argv[1:]
	}
	cmd := exec.Command(argv0, args...)
	cmd.Stdin = os.Stdin
	cmd.Stdout = os.Stdout
	cmd.Stderr = os.Stderr
	if env != nil {
		cmd.Env = env
	}
	err := cmd.Run()
	if err != nil {
		if ee, ok := err.(*exec.ExitError); ok {
			os.Exit(ee.ExitCode())
		}
		return err
	}
	os.Exit(0)
	return nil
}

func IsAgainOrBusy(err error) bool {
	return false
}

func IsAgainOrEintr(err error) bool {
	return false
}

func OpenNonBlockFlag() int { return 0 }

func KillProcessGroup(pid int) {
	if p, err := os.FindProcess(pid); err == nil {
		_ = p.Kill()
	}
}

func DetachedSysProcAttr() *syscall.SysProcAttr {
	return &syscall.SysProcAttr{CreationFlags: 0x00000200} // CREATE_NEW_PROCESS_GROUP
}

func Dup2(oldfd, newfd int) error {
	return nil
}

func SignalReloadPid(pid int) error {
	name, err := windows.UTF16PtrFromString(fmt.Sprintf("Local\\kitty-reload-%d", pid))
	if err != nil {
		return err
	}
	h, err := windows.OpenEvent(windows.EVENT_MODIFY_STATE, false, name)
	if err != nil {
		return err
	}
	defer windows.CloseHandle(h)
	return windows.SetEvent(h)
}

func isPathExecutable(path string) bool {
	st, err := os.Stat(path)
	if err != nil || st.IsDir() {
		return false
	}
	ext := strings.ToLower(filepath.Ext(path))
	switch ext {
	case ".exe", ".com", ".bat", ".cmd", ".ps1":
		return true
	}
	return false
}

func isPathRWX(path string) bool {
	st, err := os.Stat(path)
	return err == nil && st.IsDir()
}

func isOwnedPrivateDir(s os.FileInfo, path string) bool {
	return s.IsDir() && isPathRWX(path)
}

func mmapReadOnly(f *os.File, size int) ([]byte, bool) {
	return nil, false
}

func munmapReadOnly(data []byte) {}

func isNotDirError(err error) bool {
	return false
}
