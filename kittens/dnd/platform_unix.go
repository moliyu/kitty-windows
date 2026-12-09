//go:build !windows

package dnd

import (
	"errors"
	"fmt"
	"io/fs"
	"os"
	"path/filepath"
	"syscall"
	"time"

	"golang.org/x/sys/unix"

	"github.com/kovidgoyal/kitty/tools/utils"
)

func open_dir_nofollow(path string) (*os.File, error) {
	return os.OpenFile(path, os.O_RDONLY|unix.O_DIRECTORY|unix.O_NOFOLLOW, 0)
}

func open_file_nofollow(path string) (*os.File, error) {
	return os.OpenFile(path, os.O_RDONLY|unix.O_NOFOLLOW, 0)
}

func open_dir_readonly(path string) (*os.File, error) {
	return os.OpenFile(path, os.O_RDONLY|unix.O_DIRECTORY, 0)
}

func stat_file(f *os.File) (os.FileInfo, error) {
	return f.Stat()
}

func stat_path(path string) (os.FileInfo, error) {
	return os.Stat(path)
}

// Identify a file by device and inode. Unlike os.SameFile this also works
// with the os.FileInfo objects returned by utils.StatAt.
func file_identity(info os.FileInfo) (dev, ino uint64, err error) {
	switch s := info.Sys().(type) {
	case *syscall.Stat_t:
		return uint64(s.Dev), uint64(s.Ino), nil
	case *unix.Stat_t:
		return uint64(s.Dev), uint64(s.Ino), nil
	}
	return 0, 0, fmt.Errorf("unknown stat result type for %s: %T", info.Name(), info.Sys())
}

func new_move_source(info os.FileInfo, birth time.Time) (ans move_source, err error) {
	st, ok := info.Sys().(*unix.Stat_t)
	if !ok {
		return ans, fmt.Errorf("unknown stat result type for %s: %T", info.Name(), info.Sys())
	}
	ans = move_source{
		name: info.Name(), id: file_id{uint64(st.Dev), uint64(st.Ino)}, nlink: uint64(st.Nlink),
		mode: info.Mode(), size: st.Size, mtime: st.Mtim.Nano(), ctime: st.Ctim.Nano(),
	}
	if !birth.IsZero() {
		ans.birth = birth.UnixNano()
	}
	return
}

// Like os.Lstat but the result can be used with new_move_source
func lstat(path string) (os.FileInfo, error) {
	var st unix.Stat_t
	var err error
	for {
		if err = unix.Lstat(path, &st); err != unix.EINTR {
			break
		}
	}
	if err != nil {
		return nil, &fs.PathError{Op: "lstat", Path: path, Err: err}
	}
	return utils.NewUnixFileInfo(filepath.Base(path), &st), nil
}

func is_dir_not_empty_err(err error) bool {
	return errors.Is(err, unix.ENOTEMPTY) || errors.Is(err, unix.EEXIST)
}
