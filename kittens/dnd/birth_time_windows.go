//go:build windows

package dnd

import (
	"os"
	"syscall"
	"time"

	"github.com/kovidgoyal/kitty/tools/utils"
)

// Return the birth time of the file at path, which must be the file
// described by info, or the zero time if it is unknown.
func birth_time(path string, info os.FileInfo) time.Time {
	return birth_time_at(nil, path, info)
}

// Like birth_time but with name relative to the directory parent, or to the
// working directory if parent is nil.
func birth_time_at(parent *os.File, name string, info os.FileInfo) time.Time {
	switch st := info.Sys().(type) {
	case *utils.Win32StatInfo:
		if st.Birth != 0 {
			return time.Unix(0, st.Birth)
		}
	case *syscall.Win32FileAttributeData:
		if ns := st.CreationTime.Nanoseconds(); ns != 0 {
			return time.Unix(0, ns)
		}
	}
	return time.Time{}
}
