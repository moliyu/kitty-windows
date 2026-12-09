//go:build windows

// License: GPLv3

package transfer

import (
	"golang.org/x/sys/windows"
)

// The number of bytes available to unprivileged users on the filesystem containing path
func available_space(path string) (uint64, error) {
	p, err := windows.UTF16PtrFromString(path)
	if err != nil {
		return 0, err
	}
	var free_bytes_available uint64
	if err := windows.GetDiskFreeSpaceEx(p, &free_bytes_available, nil, nil); err != nil {
		return 0, err
	}
	return free_bytes_available, nil
}
