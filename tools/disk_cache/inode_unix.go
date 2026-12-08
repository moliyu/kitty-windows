//go:build !windows

package disk_cache

import (
	"io/fs"
	"syscall"
)

func fileInfoInode(fi fs.FileInfo) uint64 {
	if stat, ok := fi.Sys().(*syscall.Stat_t); ok {
		return stat.Ino
	}
	return 0
}
