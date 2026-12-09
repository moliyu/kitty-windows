//go:build windows

package dnd

import (
	"errors"
	"fmt"
	"io/fs"
	"os"
	"time"

	"golang.org/x/sys/windows"

	"github.com/kovidgoyal/kitty/tools/utils"
)

func open_dir_nofollow(path string) (*os.File, error) {
	return os.Open(path)
}

func open_file_nofollow(path string) (*os.File, error) {
	return os.Open(path)
}

func open_dir_readonly(path string) (*os.File, error) {
	return os.Open(path)
}

func stat_file(f *os.File) (os.FileInfo, error) {
	return utils.Win32StatFile(f)
}

func stat_path(path string) (os.FileInfo, error) {
	return utils.Win32StatPath(path, true)
}

func file_identity(info os.FileInfo) (dev, ino uint64, err error) {
	switch s := info.Sys().(type) {
	case *utils.Win32StatInfo:
		return s.Dev, s.Ino, nil
	}
	return 0, 0, fmt.Errorf("unknown stat result type for %s: %T", info.Name(), info.Sys())
}

func new_move_source(info os.FileInfo, birth time.Time) (ans move_source, err error) {
	st, ok := info.Sys().(*utils.Win32StatInfo)
	if !ok {
		return ans, fmt.Errorf("unknown stat result type for %s: %T", info.Name(), info.Sys())
	}
	ans = move_source{
		name: info.Name(), id: file_id{st.Dev, st.Ino}, nlink: st.Nlink,
		mode: info.Mode(), size: st.Size, mtime: st.Mtime, ctime: st.Ctime,
	}
	if !birth.IsZero() {
		ans.birth = birth.UnixNano()
	} else if st.Birth != 0 {
		ans.birth = st.Birth
	}
	return
}

func lstat(path string) (os.FileInfo, error) {
	return utils.Win32StatPath(path, false)
}

func is_dir_not_empty_err(err error) bool {
	return errors.Is(err, windows.ERROR_DIR_NOT_EMPTY) || errors.Is(err, fs.ErrExist)
}
