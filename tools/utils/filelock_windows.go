//go:build windows

// License: GPLv3
package utils

import (
	"io/fs"
	"os"

	"golang.org/x/sys/windows"
)

func LockFileShared(f *os.File) error {
	var ol windows.Overlapped
	err := windows.LockFileEx(windows.Handle(f.Fd()), 0, 0, 1, 0, &ol)
	if err != nil {
		return &fs.PathError{Op: "shared LockFileEx()", Path: f.Name(), Err: err}
	}
	return nil
}

func LockFileExclusive(f *os.File) error {
	var ol windows.Overlapped
	err := windows.LockFileEx(windows.Handle(f.Fd()), windows.LOCKFILE_EXCLUSIVE_LOCK, 0, 1, 0, &ol)
	if err != nil {
		return &fs.PathError{Op: "exclusive LockFileEx()", Path: f.Name(), Err: err}
	}
	return nil
}

func UnlockFile(f *os.File) error {
	var ol windows.Overlapped
	err := windows.UnlockFileEx(windows.Handle(f.Fd()), 0, 1, 0, &ol)
	if err != nil {
		return &fs.PathError{Op: "UnlockFileEx()", Path: f.Name(), Err: err}
	}
	return nil
}
