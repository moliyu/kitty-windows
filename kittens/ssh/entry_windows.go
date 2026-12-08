//go:build windows

package ssh

import (
	"fmt"

	"github.com/kovidgoyal/kitty/tools/cli"
	"github.com/kovidgoyal/kitty/tools/utils"
)

func SSHExe() string {
	if p := utils.FindExe("ssh"); p != "" {
		return p
	}
	return "ssh.exe"
}

func RunSSHAskpass() int {
	return 1
}

func EntryPoint(parent *cli.Command) {
	parent.AddSubCommand(&cli.Command{
		Name:             "ssh",
		ShortDescription: "Truly convenient SSH",
		Run: func(cmd *cli.Command, args []string) (int, error) {
			return 1, fmt.Errorf("the ssh kitten is not yet supported on Windows")
		},
	})
}

func TestEntryPoint(parent *cli.Command) {}
