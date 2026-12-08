//go:build windows

// License: GPLv3
package shm

import (
	"encoding/binary"
	"errors"
	"fmt"
	"io"
	"io/fs"
	"os"
	"path/filepath"
	"strings"
)

const NUM_BYTES_FOR_SIZE = 8

var SHM_DIR = os.TempDir()
var ErrPatternHasSeparator = errors.New("The specified pattern has file path separators in it")
var ErrPatternTooLong = errors.New("The specified pattern for the SHM name is too long")

type ErrNotSupported struct {
	err error
}

func (self *ErrNotSupported) Error() string {
	return fmt.Sprintf("POSIX shared memory not supported on this platform: with underlying error: %v", self.err)
}

func PosixName(name string) string {
	return "/" + strings.TrimLeft(name, "/")
}

type AccessFlags int

const (
	RDONLY AccessFlags = iota
	WRONLY
	RDWR
)

type MMap interface {
	Close() error
	Unlink() error
	Slice() []byte
	Name() string
	IsFileSystemBacked() bool
	FileSystemName() string
	Stat() (fs.FileInfo, error)
	Flush() error
	Seek(offset int64, whence int) (int64, error)
	Read(b []byte) (int, error)
	Write(b []byte) (int, error)
	Truncate(size int64) error
}

type winMMap struct {
	file   *os.File
	name   string
	fsName string
	data   []byte
	pos    int64
}

func (m *winMMap) Close() error {
	_ = m.Flush()
	if m.file != nil {
		err := m.file.Close()
		m.file = nil
		return err
	}
	return nil
}

func (m *winMMap) Unlink() error {
	if m.file != nil {
		_ = m.file.Close()
		m.file = nil
	}
	if m.fsName != "" {
		return os.Remove(m.fsName)
	}
	return nil
}

func (m *winMMap) Slice() []byte             { return m.data }
func (m *winMMap) Name() string              { return m.name }
func (m *winMMap) IsFileSystemBacked() bool  { return true }
func (m *winMMap) FileSystemName() string    { return m.fsName }
func (m *winMMap) Stat() (fs.FileInfo, error) { return os.Stat(m.fsName) }

func (m *winMMap) Flush() error {
	if m.file == nil {
		return nil
	}
	if _, err := m.file.Seek(0, io.SeekStart); err != nil {
		return err
	}
	if _, err := m.file.Write(m.data); err != nil {
		return err
	}
	return m.file.Sync()
}

func (m *winMMap) Seek(offset int64, whence int) (int64, error) {
	var next int64
	switch whence {
	case io.SeekStart:
		next = offset
	case io.SeekCurrent:
		next = m.pos + offset
	case io.SeekEnd:
		next = int64(len(m.data)) + offset
	default:
		return 0, errors.New("invalid whence")
	}
	if next < 0 {
		return 0, errors.New("negative position")
	}
	m.pos = next
	return m.pos, nil
}

func (m *winMMap) Read(b []byte) (int, error) {
	if m.pos >= int64(len(m.data)) {
		return 0, io.EOF
	}
	n := copy(b, m.data[m.pos:])
	m.pos += int64(n)
	return n, nil
}

func (m *winMMap) Write(b []byte) (int, error) {
	if len(b) == 0 {
		return 0, nil
	}
	if m.pos >= int64(len(m.data)) {
		return 0, io.ErrShortWrite
	}
	n := copy(m.data[m.pos:], b)
	m.pos += int64(n)
	if n < len(b) {
		return n, io.ErrShortWrite
	}
	return n, nil
}

func (m *winMMap) Truncate(size int64) error {
	if size < 0 {
		return errors.New("negative size")
	}
	if int(size) <= len(m.data) {
		m.data = m.data[:size]
	} else {
		grown := make([]byte, size)
		copy(grown, m.data)
		m.data = grown
	}
	if m.file != nil {
		return m.file.Truncate(size)
	}
	return nil
}

func CreateTemp(pattern string, size uint64, perms ...fs.FileMode) (MMap, error) {
	clean := strings.TrimLeft(pattern, "/")
	if clean == "" {
		clean = "kitty-shm-*"
	}
	if !strings.Contains(clean, "*") {
		clean += "*"
	}
	f, err := os.CreateTemp(SHM_DIR, clean)
	if err != nil {
		return nil, err
	}
	if size > 0 {
		if err := f.Truncate(int64(size)); err != nil {
			f.Close()
			os.Remove(f.Name())
			return nil, err
		}
	}
	return &winMMap{
		file:   f,
		name:   "/" + filepath.Base(f.Name()),
		fsName: f.Name(),
		data:   make([]byte, size),
	}, nil
}

func Open(name string, size uint64, access ...AccessFlags) (MMap, error) {
	fsPath := name
	if strings.HasPrefix(name, "/") {
		fsPath = filepath.Join(SHM_DIR, strings.TrimLeft(name, "/"))
	}
	data, err := os.ReadFile(fsPath)
	if err != nil {
		return nil, err
	}
	if size > 0 && uint64(len(data)) < size {
		grown := make([]byte, size)
		copy(grown, data)
		data = grown
	}
	f, err := os.OpenFile(fsPath, os.O_RDWR, 0o600)
	if err != nil {
		f, err = os.Open(fsPath)
		if err != nil {
			return nil, err
		}
	}
	return &winMMap{
		file:   f,
		name:   PosixName(filepath.Base(fsPath)),
		fsName: fsPath,
		data:   data,
	}, nil
}

func ShmUnlink(name string) error {
	return Unlink(name)
}

func Unlink(name string) error {
	fsPath := name
	if strings.HasPrefix(name, "/") {
		fsPath = filepath.Join(SHM_DIR, strings.TrimLeft(name, "/"))
	}
	return os.Remove(fsPath)
}

func WriteWithSize(m MMap, data []byte, offset uint64) error {
	s := m.Slice()
	need := offset + NUM_BYTES_FOR_SIZE + uint64(len(data))
	if need > uint64(len(s)) {
		return io.ErrShortWrite
	}
	binary.LittleEndian.PutUint64(s[offset:offset+NUM_BYTES_FOR_SIZE], uint64(len(data)))
	copy(s[offset+NUM_BYTES_FOR_SIZE:], data)
	return nil
}

func ReadWithSize(m MMap, offset uint64) ([]byte, error) {
	s := m.Slice()
	if offset+NUM_BYTES_FOR_SIZE > uint64(len(s)) {
		return nil, io.ErrUnexpectedEOF
	}
	sz := binary.LittleEndian.Uint64(s[offset : offset+NUM_BYTES_FOR_SIZE])
	end := offset + NUM_BYTES_FOR_SIZE + sz
	if end > uint64(len(s)) {
		return nil, io.ErrUnexpectedEOF
	}
	return s[offset+NUM_BYTES_FOR_SIZE : end], nil
}

func ReadWithSizeAndUnlink(name string, file_callback ...func(fs.FileInfo) error) ([]byte, error) {
	mmap, err := Open(name, 0, RDONLY)
	if err != nil {
		return nil, err
	}
	if len(file_callback) > 0 {
		s, err := mmap.Stat()
		if err != nil {
			mmap.Close()
			return nil, fmt.Errorf("Failed to stat SHM file with error: %w", err)
		}
		for _, f := range file_callback {
			if err = f(s); err != nil {
				mmap.Close()
				return nil, err
			}
		}
	}
	defer func() {
		mmap.Close()
		_ = mmap.Unlink()
	}()
	slice, err := ReadWithSize(mmap, 0)
	if err != nil {
		return nil, err
	}
	ans := make([]byte, len(slice))
	copy(ans, slice)
	return ans, nil
}
