//go:build windows

package ssh

import (
	"os"
	"testing"
)

func TestWindowsControlMasterDetection(t *testing.T) {
	win32SSH := `C:\Windows\System32\OpenSSH\ssh.exe`
	if _, err := os.Stat(win32SSH); err == nil {
		if ssh_supports_control_master(win32SSH) {
			t.Fatalf("expected %s (OpenSSH_for_Windows) to report ControlMaster unsupported", win32SSH)
		}
	}
	if ssh_supports_control_master("") {
		t.Fatalf("expected empty exe path to report ControlMaster unsupported")
	}
}
