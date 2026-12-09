//go:build windows

// License: GPLv3

package ssh

import (
	"io/fs"
	"os"
	"os/exec"
	"os/signal"
	"strings"
	"sync"
	"time"

	"github.com/kovidgoyal/kitty/tools/utils"
)

var (
	cm_support_mu    sync.Mutex
	cm_support_cache = map[string]bool{}
)

// Microsoft's Win32-OpenSSH ("OpenSSH_for_Windows") does not support
// ControlMaster (Windows AF_UNIX lacks SCM_RIGHTS fd passing).
// Git for Windows / MSYS2 / Cygwin ssh.exe emulates SCM_RIGHTS and supports it.
func ssh_supports_control_master(exe string) bool {
	if exe == "" {
		return false
	}
	cm_support_mu.Lock()
	if v, ok := cm_support_cache[exe]; ok {
		cm_support_mu.Unlock()
		return v
	}
	cm_support_mu.Unlock()

	out, err := exec.Command(exe, "-V").CombinedOutput()
	supported := err == nil && !strings.Contains(string(out), "OpenSSH_for_Windows")

	cm_support_mu.Lock()
	cm_support_cache[exe] = supported
	cm_support_mu.Unlock()
	return supported
}

func check_shm_owner(_ fs.FileInfo) error {
	return nil
}

func notify_ssh_signals(sigs chan<- os.Signal) {
	signal.Notify(sigs, os.Interrupt)
}

func signal_terminate(p *os.Process) {
	_ = p.Kill()
}

func reraise_sigint() {}

type tar_file_stat struct {
	is_regular bool
	is_dir     bool
	is_symlink bool
	perm       int64
	mtime      time.Time
	atime      time.Time
	ctime      time.Time
	dev        uint64
	ino        uint64
}

func tar_lstat(local_path string) (tar_file_stat, error) {
	fi, err := utils.Win32StatPath(local_path, false)
	if err != nil {
		return tar_file_stat{}, err
	}
	mode := fi.Mode()
	ans := tar_file_stat{
		is_regular: mode.IsRegular(),
		is_dir:     mode.IsDir(),
		is_symlink: mode&fs.ModeSymlink != 0,
		perm:       int64(mode.Perm()),
		mtime:      fi.ModTime(),
		atime:      fi.ModTime(),
		ctime:      fi.ModTime(),
	}
	if st, ok := fi.Sys().(*utils.Win32StatInfo); ok {
		ans.dev = st.Dev
		ans.ino = st.Ino
	}
	return ans, nil
}
