//go:build windows

package remote_file

import (
	"fmt"

	"github.com/kovidgoyal/kitty/tools/cli"
)

func EntryPoint(parent *cli.Command) {
	parent.AddSubCommand(&cli.Command{
		Name:             "remote-file",
		ShortDescription: "Edit/open remote files over SSH",
		Run: func(cmd *cli.Command, args []string) (int, error) {
			return 1, fmt.Errorf("the remote-file kitten is not yet supported on Windows")
		},
	})
}
