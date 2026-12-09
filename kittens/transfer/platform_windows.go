//go:build windows

// License: GPLv3

package transfer

import (
	"errors"
	"io/fs"
	"os"
	"time"

	"golang.org/x/sys/windows"
)

type file_stat_info struct {
	dev        uint64
	ino        uint64
	nlink      uint64
	size       int64
	is_regular bool
	is_symlink bool
}

func win32_stat_info(path string, follow bool) (file_stat_info, error) {
	var fi fs.FileInfo
	var err error
	if follow {
		fi, err = os.Stat(path)
	} else {
		fi, err = os.Lstat(path)
	}
	if err != nil {
		return file_stat_info{}, err
	}
	ans := file_stat_info{
		nlink:      1,
		size:       fi.Size(),
		is_regular: fi.Mode().IsRegular(),
		is_symlink: fi.Mode()&fs.ModeSymlink != 0,
	}
	p, perr := windows.UTF16PtrFromString(path)
	if perr != nil {
		return ans, nil
	}
	flags := uint32(windows.FILE_FLAG_BACKUP_SEMANTICS)
	if !follow {
		flags |= windows.FILE_FLAG_OPEN_REPARSE_POINT
	}
	h, herr := windows.CreateFile(p, 0, windows.FILE_SHARE_READ|windows.FILE_SHARE_WRITE|windows.FILE_SHARE_DELETE, nil, windows.OPEN_EXISTING, flags, 0)
	if herr == nil {
		defer windows.CloseHandle(h)
		var info windows.ByHandleFileInformation
		if windows.GetFileInformationByHandle(h, &info) == nil {
			ans.dev = uint64(info.VolumeSerialNumber)
			ans.ino = (uint64(info.FileIndexHigh) << 32) | uint64(info.FileIndexLow)
			ans.nlink = uint64(info.NumberOfLinks)
			ans.size = (int64(info.FileSizeHigh) << 32) | int64(info.FileSizeLow)
		}
	}
	return ans, nil
}

func lstat_info(path string) (file_stat_info, error) {
	return win32_stat_info(path, false)
}

func fstat_info(f *os.File) (file_stat_info, error) {
	fi, err := f.Stat()
	if err != nil {
		return file_stat_info{}, err
	}
	ans := file_stat_info{
		nlink:      1,
		size:       fi.Size(),
		is_regular: fi.Mode().IsRegular(),
		is_symlink: fi.Mode()&fs.ModeSymlink != 0,
	}
	var info windows.ByHandleFileInformation
	if windows.GetFileInformationByHandle(windows.Handle(f.Fd()), &info) == nil {
		ans.dev = uint64(info.VolumeSerialNumber)
		ans.ino = (uint64(info.FileIndexHigh) << 32) | uint64(info.FileIndexLow)
		ans.nlink = uint64(info.NumberOfLinks)
		ans.size = (int64(info.FileSizeHigh) << 32) | int64(info.FileSizeLow)
	}
	return ans, nil
}

func file_hash_from_info(path string, _ fs.FileInfo, follow bool) (FileHash, bool) {
	st, err := win32_stat_info(path, follow)
	if err != nil {
		return FileHash{}, false
	}
	return FileHash{st.dev, st.ino}, true
}

func open_dest_in_place(path string) (*os.File, error) {
	return os.OpenFile(path, os.O_WRONLY, 0)
}

func err_is_dir() error {
	return errors.New("is a directory")
}

func is_out_of_space(err error) bool {
	return errors.Is(err, windows.ERROR_DISK_FULL) || errors.Is(err, windows.ERROR_HANDLE_DISK_FULL)
}

func apply_file_metadata(path string, ftype FileType, mtime time.Duration, permissions os.FileMode) {
	if ftype == FileType_symlink {
		return
	}
	if st, err := os.Lstat(path); err == nil && st.Mode()&fs.ModeSymlink == 0 {
		t := time.Unix(0, int64(mtime))
		_ = os.Chtimes(path, t, t)
		_ = os.Chmod(path, permissions)
	}
}
