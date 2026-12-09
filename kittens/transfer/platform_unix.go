//go:build !windows

// License: GPLv3

package transfer

import (
	"errors"
	"io/fs"
	"os"
	"syscall"
	"time"

	"golang.org/x/sys/unix"
)

type file_stat_info struct {
	dev        uint64
	ino        uint64
	nlink      uint64
	size       int64
	is_regular bool
	is_symlink bool
}

func stat_t_to_info(st *unix.Stat_t) file_stat_info {
	return file_stat_info{
		dev:        uint64(st.Dev),
		ino:        uint64(st.Ino),
		nlink:      uint64(st.Nlink),
		size:       st.Size,
		is_regular: st.Mode&unix.S_IFMT == unix.S_IFREG,
		is_symlink: st.Mode&unix.S_IFMT == unix.S_IFLNK,
	}
}

func lstat_info(path string) (file_stat_info, error) {
	var st unix.Stat_t
	if err := unix.Lstat(path, &st); err != nil {
		return file_stat_info{}, err
	}
	return stat_t_to_info(&st), nil
}

func fstat_info(f *os.File) (file_stat_info, error) {
	var st unix.Stat_t
	if err := unix.Fstat(int(f.Fd()), &st); err != nil {
		return file_stat_info{}, err
	}
	return stat_t_to_info(&st), nil
}

func file_hash_from_info(_ string, st fs.FileInfo, _ bool) (FileHash, bool) {
	if stat, ok := st.Sys().(*syscall.Stat_t); ok {
		return FileHash{uint64(stat.Dev), uint64(stat.Ino)}, true
	}
	return FileHash{}, false
}

func open_dest_in_place(path string) (*os.File, error) {
	// O_NONBLOCK prevents hanging if path is replaced by a FIFO after the
	// check above, it has no effect on regular files.
	return os.OpenFile(path, os.O_WRONLY|unix.O_NOFOLLOW|unix.O_NONBLOCK, 0)
}

func err_is_dir() error {
	return unix.EISDIR
}

func is_out_of_space(err error) bool {
	return errors.Is(err, unix.ENOSPC) || errors.Is(err, unix.EDQUOT) || errors.Is(err, unix.EFBIG)
}

func syscall_mode(i os.FileMode) (o uint32) {
	o |= uint32(i.Perm())
	if i&os.ModeSetuid != 0 {
		o |= unix.S_ISUID
	}
	if i&os.ModeSetgid != 0 {
		o |= unix.S_ISGID
	}
	if i&os.ModeSticky != 0 {
		o |= unix.S_ISVTX
	}
	return
}

func apply_file_metadata(path string, ftype FileType, mtime time.Duration, permissions os.FileMode) {
	t := unix.NsecToTimespec(int64(mtime))
	for {
		if err := unix.UtimesNanoAt(unix.AT_FDCWD, path, []unix.Timespec{t, t}, unix.AT_SYMLINK_NOFOLLOW); err == nil || !(errors.Is(err, unix.EINTR) || errors.Is(err, unix.EAGAIN)) {
			break
		}
	}
	if ftype == FileType_symlink {
		for {
			if err := unix.Fchmodat(unix.AT_FDCWD, path, syscall_mode(permissions), unix.AT_SYMLINK_NOFOLLOW); err == nil || !(errors.Is(err, unix.EINTR) || errors.Is(err, unix.EAGAIN)) {
				break
			}
		}
	} else if st, err := os.Lstat(path); err == nil && st.Mode()&fs.ModeSymlink == 0 {
		_ = os.Chmod(path, permissions)
	}
}
