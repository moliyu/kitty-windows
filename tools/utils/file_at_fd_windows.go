//go:build windows

// License: GPLv3
package utils

import (
	"context"
	"errors"
	"io"
	"io/fs"
	"os"
	"path/filepath"
	"sync/atomic"
	"time"

	"golang.org/x/sys/windows"
)

type Win32StatInfo struct {
	Dev   uint64
	Ino   uint64
	Nlink uint64
	Size  int64
	Mtime int64
	Ctime int64
	Birth int64
}

type win32FileInfo struct {
	name    string
	size    int64
	mode    os.FileMode
	modTime time.Time
	isDir   bool
	sys     *Win32StatInfo
}

func (fi *win32FileInfo) Name() string       { return fi.name }
func (fi *win32FileInfo) Size() int64        { return fi.size }
func (fi *win32FileInfo) Mode() os.FileMode  { return fi.mode }
func (fi *win32FileInfo) ModTime() time.Time { return fi.modTime }
func (fi *win32FileInfo) IsDir() bool        { return fi.isDir }
func (fi *win32FileInfo) Sys() any           { return fi.sys }

func fillWin32StatFromHandle(h windows.Handle, fi os.FileInfo) *win32FileInfo {
	st := &Win32StatInfo{
		Nlink: 1,
		Size:  fi.Size(),
		Mtime: fi.ModTime().UnixNano(),
		Ctime: fi.ModTime().UnixNano(),
	}
	var info windows.ByHandleFileInformation
	if windows.GetFileInformationByHandle(h, &info) == nil {
		st.Dev = uint64(info.VolumeSerialNumber)
		st.Ino = (uint64(info.FileIndexHigh) << 32) | uint64(info.FileIndexLow)
		st.Nlink = uint64(info.NumberOfLinks)
		st.Size = (int64(info.FileSizeHigh) << 32) | int64(info.FileSizeLow)
		st.Mtime = info.LastWriteTime.Nanoseconds()
		st.Ctime = info.LastWriteTime.Nanoseconds()
		st.Birth = info.CreationTime.Nanoseconds()
	}
	return &win32FileInfo{
		name:    fi.Name(),
		size:    st.Size,
		mode:    fi.Mode(),
		modTime: fi.ModTime(),
		isDir:   fi.IsDir(),
		sys:     st,
	}
}

func Win32StatPath(path string, follow bool) (os.FileInfo, error) {
	var fi os.FileInfo
	var err error
	if follow {
		fi, err = os.Stat(path)
	} else {
		fi, err = os.Lstat(path)
	}
	if err != nil {
		return nil, err
	}
	p, perr := windows.UTF16PtrFromString(path)
	if perr != nil {
		return fillWin32StatFromHandle(windows.InvalidHandle, fi), nil
	}
	flags := uint32(windows.FILE_FLAG_BACKUP_SEMANTICS)
	if !follow {
		flags |= windows.FILE_FLAG_OPEN_REPARSE_POINT
	}
	h, herr := windows.CreateFile(p, 0, windows.FILE_SHARE_READ|windows.FILE_SHARE_WRITE|windows.FILE_SHARE_DELETE, nil, windows.OPEN_EXISTING, flags, 0)
	if herr != nil {
		return fillWin32StatFromHandle(windows.InvalidHandle, fi), nil
	}
	defer windows.CloseHandle(h)
	return fillWin32StatFromHandle(h, fi), nil
}

func Win32StatFile(f *os.File) (os.FileInfo, error) {
	fi, err := f.Stat()
	if err != nil {
		return nil, err
	}
	return fillWin32StatFromHandle(windows.Handle(f.Fd()), fi), nil
}

func childPath(parent *os.File, name string) string {
	return filepath.Join(parent.Name(), name)
}

func MkdirAt(parentDir *os.File, name string, perm os.FileMode) error {
	return os.Mkdir(childPath(parentDir, name), perm)
}

func OpenAt(dirFile *os.File, name string) (*os.File, error) {
	return os.Open(childPath(dirFile, name))
}

func OpenDirAt(dirFile *os.File, name string) (*os.File, error) {
	return os.Open(childPath(dirFile, name))
}

func SymlinkAt(dirFile *os.File, name, target string) error {
	return os.Symlink(target, childPath(dirFile, name))
}

func CreateAt(dirFile *os.File, name string, permissions os.FileMode) (*os.File, error) {
	return os.OpenFile(childPath(dirFile, name), os.O_RDWR|os.O_CREATE|os.O_TRUNC, permissions)
}

func CreateExclusiveAt(dirFile *os.File, name string, permissions os.FileMode) (*os.File, error) {
	return os.OpenFile(childPath(dirFile, name), os.O_RDWR|os.O_CREATE|os.O_EXCL, permissions)
}

func OpenDirNoFollowAt(dirFile *os.File, name string) (*os.File, error) {
	return os.Open(childPath(dirFile, name))
}

func CreateDirAt(parent *os.File, name string, permissions os.FileMode) (*os.File, error) {
	p := childPath(parent, name)
	if err := os.Mkdir(p, permissions); err != nil && !errors.Is(err, fs.ErrExist) {
		return nil, err
	}
	return os.Open(p)
}

func CreateExclusiveDirAt(parent *os.File, name string, permissions os.FileMode) (*os.File, error) {
	p := childPath(parent, name)
	if err := os.Mkdir(p, permissions); err != nil {
		return nil, err
	}
	return os.Open(p)
}

func StatAt(dirFile *os.File, name string) (os.FileInfo, error) {
	return Win32StatPath(childPath(dirFile, name), true)
}

func LstatAt(dirFile *os.File, name string) (os.FileInfo, error) {
	return Win32StatPath(childPath(dirFile, name), false)
}

func UnlinkAt(parent *os.File, name string) error {
	return os.Remove(childPath(parent, name))
}

func RemoveDirAt(parent *os.File, name string) error {
	return os.Remove(childPath(parent, name))
}

func LinkAt(oldparent *os.File, oldname string, newparent *os.File, newname string, follow_symlinks bool) error {
	return os.Link(childPath(oldparent, oldname), childPath(newparent, newname))
}

func RemoveChildren(dirFile *os.File) error {
	entries, err := os.ReadDir(dirFile.Name())
	if err != nil {
		return err
	}
	for _, e := range entries {
		if err := os.RemoveAll(filepath.Join(dirFile.Name(), e.Name())); err != nil {
			return err
		}
	}
	return nil
}

func DupFile(f *os.File) (*os.File, error) {
	return os.Open(f.Name())
}

func ReadLinkAt(parent *os.File, name string) (string, error) {
	return os.Readlink(childPath(parent, name))
}

func RenameAt(old_parent *os.File, old_name string, new_parent *os.File, new_name string) error {
	return os.Rename(childPath(old_parent, old_name), childPath(new_parent, new_name))
}

func RenameNoReplaceAt(old_parent *os.File, old_name string, new_parent *os.File, new_name string) error {
	dst := childPath(new_parent, new_name)
	if _, err := os.Lstat(dst); err == nil {
		return fs.ErrExist
	}
	return os.Rename(childPath(old_parent, old_name), dst)
}

func ConvertFileModeToUnix(goMode os.FileMode) uint32 {
	return uint32(goMode.Perm())
}

func MknodAt(parent *os.File, name string, mode os.FileMode, dev uint64) error {
	return errors.ErrUnsupported
}

type RefCountedFile struct {
	f        *os.File
	refcount atomic.Int64
}

func NewRefCountedFile(f *os.File) *RefCountedFile {
	ans := &RefCountedFile{f: f}
	ans.refcount.Store(1)
	return ans
}

func (f *RefCountedFile) NewRef() *RefCountedFile {
	f.refcount.Add(1)
	return f
}

func (f *RefCountedFile) Unref() *RefCountedFile {
	if f.refcount.Add(-1) == 0 && f.f != nil {
		f.f.Close()
		f.f = nil
	}
	return f
}

func (f *RefCountedFile) File() *os.File { return f.f }

type CopyFolderOptions struct {
	Disallow_hardlinks bool
	Follow_symlinks    bool
	Filter_files       func(parent *os.File, child os.FileInfo) bool
	On_copied          func(parent *os.File, child os.FileInfo, hardlinked bool)
}

func CopyFileAndClose(ctx context.Context, src *os.File, dest *os.File) error {
	defer src.Close()
	defer dest.Close()
	_, err := io.Copy(dest, src)
	return err
}

func CopyFolderContents(ctx context.Context, src_folder *os.File, dest_folder *os.File, opts CopyFolderOptions) error {
	entries, err := os.ReadDir(src_folder.Name())
	if err != nil {
		return err
	}
	for _, e := range entries {
		if ctx.Err() != nil {
			return ctx.Err()
		}
		info, err := LstatAt(src_folder, e.Name())
		if err != nil {
			return err
		}
		if opts.Filter_files != nil && !opts.Filter_files(src_folder, info) {
			continue
		}
		sp := filepath.Join(src_folder.Name(), e.Name())
		dp := filepath.Join(dest_folder.Name(), e.Name())
		if e.IsDir() {
			if err := os.MkdirAll(dp, 0o755); err != nil {
				return err
			}
			if opts.On_copied != nil {
				opts.On_copied(src_folder, info, false)
			}
			sf, err := os.Open(sp)
			if err != nil {
				return err
			}
			df, err := os.Open(dp)
			if err != nil {
				sf.Close()
				return err
			}
			err = CopyFolderContents(ctx, sf, df, opts)
			sf.Close()
			df.Close()
			if err != nil {
				return err
			}
		} else {
			sf, err := os.Open(sp)
			if err != nil {
				return err
			}
			df, err := os.OpenFile(dp, os.O_RDWR|os.O_CREATE|os.O_TRUNC, 0o644)
			if err != nil {
				sf.Close()
				return err
			}
			if err := CopyFileAndClose(ctx, sf, df); err != nil {
				return err
			}
			if opts.On_copied != nil {
				opts.On_copied(src_folder, info, false)
			}
		}
	}
	return nil
}
