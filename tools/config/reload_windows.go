//go:build windows

package config

import "github.com/shirou/gopsutil/v4/process"

func sendReloadSignal(p *process.Process) error {
	return nil
}
