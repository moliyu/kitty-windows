// License: GPLv3

package vt

import (
	"context"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
	"time"
)

func TestConPTY(t *testing.T) {
	gcc, err := exec.LookPath("gcc")
	if err != nil {
		t.Skip("MinGW-w64 gcc is required for the ConPTY fixture")
	}
	dir := t.TempDir()
	probe := filepath.Join(dir, "conpty-probe.exe")
	ctx, cancel := context.WithTimeout(t.Context(), 20*time.Second)
	defer cancel()
	build := exec.CommandContext(ctx, gcc, "-std=c11", "-Wall", "-Wextra", "-Werror",
		"testdata/conpty-probe.c", "../../kitty/windows/conpty.c", "../../kitty/windows/conpty-input.c",
		"../../kitty/windows/conpty-output.c", "../../kitty/windows/conpty-monitor.c", "-lws2_32", "-o", probe)
	if out, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build ConPTY fixture: %v\n%s", err, out)
	}

	run := func(t *testing.T, args ...string) []byte {
		t.Helper()
		ctx, cancel := context.WithTimeout(t.Context(), 20*time.Second)
		defer cancel()
		cmd := exec.CommandContext(ctx, probe, args...)
		cmd.Dir = dir
		cmd.WaitDelay = time.Second
		out, err := cmd.Output()
		if err != nil {
			if exit, ok := err.(*exec.ExitError); ok {
				t.Fatalf("run ConPTY fixture: %v\n%s\nVT output: %q", err, exit.Stderr, out)
			}
			t.Fatalf("run ConPTY fixture: %v", err)
		}
		return out
	}

	t.Run("natural exit after output", func(t *testing.T) {
		out := run(t)
		screen, err := NewScreen(80, 25, 0)
		if err != nil {
			t.Fatal(err)
		}
		if err := screen.Resize(32, 100); err != nil {
			t.Fatal(err)
		}
		parser := NewParser(screen)
		for len(out) != 0 {
			size := min(len(out), 7)
			parser.Parse(out[:size])
			out = out[size:]
		}

		var lines []string
		var markerFound, sizeFound bool
		for y := range screen.Lines() {
			line := screen.Line(y)
			text := line.String()
			lines = append(lines, text)
			if strings.HasPrefix(text, "KITTY-颜色") {
				markerFound = true
				if got := line.Style(0).Fg; got != IndexColor(9) {
					t.Errorf("marker foreground = %#v, want bright red", got)
				}
				if first, second := line.Width(6), line.Width(8); first != 2 || second != 2 {
					t.Errorf("CJK cell widths = %d and %d, want 2 and 2", first, second)
				}
			}
			if text == "size=100x32" {
				sizeFound = true
			}
		}
		if !markerFound || !sizeFound {
			t.Errorf("marker found: %t, resized dimensions found: %t\n%s", markerFound, sizeFound, strings.Join(lines, "\n"))
		}
	})
	t.Run("close with a full parser", func(t *testing.T) {
		run(t, "close")
	})
}
