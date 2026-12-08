//go:build windows

package disk_cache

import "io/fs"

func fileInfoInode(fi fs.FileInfo) uint64 {
	return 0
}
