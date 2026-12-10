//go:build windows

package config

import (
	"github.com/kovidgoyal/kitty/tools/utils"
	"github.com/shirou/gopsutil/v4/process"
)

func sendReloadSignal(p *process.Process) error {
	return utils.SignalReloadPid(int(p.Pid))
}
