//go:build windows

// License: GPLv3
package utils

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"sync"
)

var DefaultExeSearchPaths = sync.OnceValue(func() []string {
	var ans []string
	if sysRoot := os.Getenv("SystemRoot"); sysRoot != "" {
		for _, sub := range []string{"System32", ""} {
			p := filepath.Join(sysRoot, sub)
			if s, err := os.Stat(p); err == nil && s.IsDir() {
				ans = append(ans, p)
			}
		}
	}
	return ans
})

func Which(cmd string, paths ...string) string {
	if strings.ContainsAny(cmd, `/\`) {
		return ""
	}
	if len(paths) == 0 {
		if p, err := exec.LookPath(cmd); err == nil {
			return p
		}
		return ""
	}
	exts := []string{""}
	if filepath.Ext(cmd) == "" {
		pathext := os.Getenv("PATHEXT")
		if pathext == "" {
			pathext = ".COM;.EXE;.BAT;.CMD"
		}
		for _, e := range strings.Split(pathext, ";") {
			if e != "" {
				exts = append(exts, strings.ToLower(e))
			}
		}
	}
	for _, dir := range paths {
		for _, ext := range exts {
			q := filepath.Join(dir, cmd+ext)
			if s, err := os.Stat(q); err == nil && !s.IsDir() {
				return q
			}
		}
	}
	return ""
}

func FindExe(name string) string {
	if ans := Which(name); ans != "" {
		return ans
	}
	return Which(name, DefaultExeSearchPaths()...)
}
