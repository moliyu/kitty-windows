//go:build windows

// License: GPLv3

package remote_file

import (
	"errors"
	"io/fs"
	"os"
	"os/exec"
	"strings"
	"sync"
)

var (
	rf_cm_mu    sync.Mutex
	rf_cm_cache = map[string]bool{}
)

func ssh_supports_control_master(exe string) bool {
	if exe == "" {
		return false
	}
	rf_cm_mu.Lock()
	if v, ok := rf_cm_cache[exe]; ok {
		rf_cm_mu.Unlock()
		return v
	}
	rf_cm_mu.Unlock()

	out, err := exec.Command(exe, "-V").CombinedOutput()
	supported := err == nil && !strings.Contains(string(out), "OpenSSH_for_Windows")

	rf_cm_mu.Lock()
	rf_cm_cache[exe] = supported
	rf_cm_mu.Unlock()
	return supported
}

func cleanup_signals() []os.Signal {
	return []os.Signal{os.Interrupt}
}

func reraise_signal(_ os.Signal) error {
	os.Exit(1)
	return nil
}

func can_replace(existing, staged *os.File) (bool, error) {
	return false, nil
}

func open_existing_dest(dest string) (*os.File, error) {
	out, err := os.OpenFile(dest, os.O_WRONLY, 0)
	if err != nil {
		if errors.Is(err, fs.ErrNotExist) {
			return nil, nil
		}
		return nil, err
	}
	return out, nil
}
