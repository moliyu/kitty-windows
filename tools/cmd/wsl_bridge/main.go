//go:build linux

// License: GPLv3
// Minimal Linux-side PTY bridge for kitty-windows WSL direct-PTY mode.
// Runs inside WSL with raw stdin/stdout pipes from Windows (bypassing ConPTY)
// and allocates a native Linux /dev/ptmx PTY for the shell/command.

package main

import (
	"encoding/binary"
	"fmt"
	"io"
	"net"
	"os"
	"os/exec"
	"os/user"
	"strconv"
	"syscall"
	"time"
	"unsafe"

	"golang.org/x/sys/unix"
)

func openPTY(cols, rows uint16) (master *os.File, slave *os.File, err error) {
	mfd, err := unix.Open("/dev/ptmx", unix.O_RDWR|unix.O_NOCTTY|unix.O_CLOEXEC, 0)
	if err != nil {
		return nil, nil, fmt.Errorf("open /dev/ptmx: %w", err)
	}
	master = os.NewFile(uintptr(mfd), "/dev/ptmx")

	// Unlock slave PTY (TIOCSPTLCK = 0)
	var unlock int32
	if _, _, errno := unix.Syscall(unix.SYS_IOCTL, uintptr(mfd), unix.TIOCSPTLCK, uintptr(unsafe.Pointer(&unlock))); errno != 0 {
		master.Close()
		return nil, nil, fmt.Errorf("TIOCSPTLCK: %w", errno)
	}

	// Query slave PTY number (TIOCGPTN)
	var ptn uint32
	if _, _, errno := unix.Syscall(unix.SYS_IOCTL, uintptr(mfd), unix.TIOCGPTN, uintptr(unsafe.Pointer(&ptn))); errno != 0 {
		master.Close()
		return nil, nil, fmt.Errorf("TIOCGPTN: %w", errno)
	}

	// Set initial window size
	ws := &unix.Winsize{Row: rows, Col: cols}
	_ = unix.IoctlSetWinsize(mfd, unix.TIOCSWINSZ, ws)

	slavePath := fmt.Sprintf("/dev/pts/%d", ptn)
	sfd, err := unix.Open(slavePath, unix.O_RDWR|unix.O_NOCTTY|unix.O_CLOEXEC, 0)
	if err != nil {
		master.Close()
		return nil, nil, fmt.Errorf("open %s: %w", slavePath, err)
	}
	slave = os.NewFile(uintptr(sfd), slavePath)
	return master, slave, nil
}

func defaultShell() string {
	if s := os.Getenv("SHELL"); s != "" {
		if _, err := os.Stat(s); err == nil {
			return s
		}
	}
	if u, err := user.Current(); err == nil && u.Username != "" {
		if data, err := os.ReadFile("/etc/passwd"); err == nil {
			prefix := u.Username + ":"
			for _, line := range splitLines(string(data)) {
				if len(line) > len(prefix) && line[:len(prefix)] == prefix {
					fields := splitColon(line)
					if len(fields) >= 7 && fields[6] != "" {
						return fields[6]
					}
				}
			}
		}
	}
	for _, sh := range []string{"/bin/bash", "/bin/zsh", "/bin/sh"} {
		if _, err := os.Stat(sh); err == nil {
			return sh
		}
	}
	return "/bin/sh"
}

func splitLines(s string) []string {
	var out []string
	start := 0
	for i := 0; i < len(s); i++ {
		if s[i] == '\n' {
			out = append(out, s[start:i])
			start = i + 1
		}
	}
	if start < len(s) {
		out = append(out, s[start:])
	}
	return out
}

func splitColon(s string) []string {
	var out []string
	start := 0
	for i := 0; i <= len(s); i++ {
		if i == len(s) || s[i] == ':' {
			out = append(out, s[start:i])
			start = i + 1
		}
	}
	return out
}

func runResizeControl(masterFd int, ctrlPort int) {
	if ctrlPort <= 0 {
		return
	}
	addr := fmt.Sprintf("127.0.0.1:%d", ctrlPort)
	var conn net.Conn
	var err error
	for attempt := 0; attempt < 5; attempt++ {
		conn, err = net.DialTimeout("tcp4", addr, 1500*time.Millisecond)
		if err == nil {
			break
		}
		time.Sleep(50 * time.Millisecond)
	}
	if err != nil {
		return
	}
	defer conn.Close()

	var pkt [4]byte
	for {
		if _, err := io.ReadFull(conn, pkt[:]); err != nil {
			return
		}
		cols := binary.LittleEndian.Uint16(pkt[0:2])
		rows := binary.LittleEndian.Uint16(pkt[2:4])
		if cols > 0 && rows > 0 {
			ws := &unix.Winsize{Row: rows, Col: cols}
			_ = unix.IoctlSetWinsize(masterFd, unix.TIOCSWINSZ, ws)
		}
	}
}

func main() {
	if len(os.Args) < 4 {
		fmt.Fprintf(os.Stderr, "Usage: %s <cols> <rows> <ctrl_port> [-- cmd args...]\n", os.Args[0])
		os.Exit(2)
	}
	cols64, _ := strconv.ParseUint(os.Args[1], 10, 16)
	rows64, _ := strconv.ParseUint(os.Args[2], 10, 16)
	ctrlPort, _ := strconv.Atoi(os.Args[3])
	cols := uint16(cols64)
	rows := uint16(rows64)
	if cols == 0 {
		cols = 80
	}
	if rows == 0 {
		rows = 24
	}

	var cmdArgs []string
	rest := os.Args[4:]
	if len(rest) > 0 && rest[0] == "--" {
		rest = rest[1:]
	}
	if len(rest) > 0 {
		cmdArgs = rest
	} else {
		sh := defaultShell()
		cmdArgs = []string{sh, "-l"}
	}

	master, slave, err := openPTY(cols, rows)
	if err != nil {
		fmt.Fprintf(os.Stderr, "kitty-wsl-bridge: %v\n", err)
		os.Exit(1)
	}
	defer master.Close()

	// Ensure TERM and COLORTERM are set for full kitty protocol support
	_ = os.Setenv("TERM", "xterm-kitty")
	_ = os.Setenv("COLORTERM", "truecolor")

	cmd := exec.Command(cmdArgs[0], cmdArgs[1:]...)
	cmd.Stdin = slave
	cmd.Stdout = slave
	cmd.Stderr = slave
	cmd.Env = os.Environ()
	cmd.SysProcAttr = &syscall.SysProcAttr{
		Setsid:  true,
		Setctty: true,
		Ctty:    0,
	}

	if err := cmd.Start(); err != nil {
		slave.Close()
		fmt.Fprintf(os.Stderr, "kitty-wsl-bridge: failed to start %s: %v\n", cmdArgs[0], err)
		os.Exit(127)
	}
	slave.Close()

	go runResizeControl(int(master.Fd()), ctrlPort)

	// Pump stdin -> master PTY
	go func() {
		_, _ = io.Copy(master, os.Stdin)
	}()

	// Pump master PTY -> stdout
	doneOut := make(chan struct{})
	go func() {
		_, _ = io.Copy(os.Stdout, master)
		close(doneOut)
	}()

	waitErr := cmd.Wait()
	// Give output pump a brief moment to flush remaining bytes
	select {
	case <-doneOut:
	case <-time.After(150 * time.Millisecond):
	}

	if waitErr != nil {
		if ee, ok := waitErr.(*exec.ExitError); ok {
			os.Exit(ee.ExitCode())
		}
		os.Exit(1)
	}
	os.Exit(0)
}
