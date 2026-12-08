//go:build windows

// License: GPLv3
package utils

import (
	"io/fs"
	"os"
)

func CreateAnonymousTemp(dir string, perms ...fs.FileMode) (*os.File, error) {
	return os.CreateTemp(dir, "kitty-tmp-*")
}
