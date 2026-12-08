//go:build windows

package desktop_ui

import (
	"fmt"

	"github.com/kovidgoyal/kitty/tools/cli"
)

func EntryPoint(parent *cli.Command) {
	parent.AddSubCommand(&cli.Command{
		Name:             "desktop-ui",
		ShortDescription: "XDG Desktop Portal integration (Linux only)",
		Run: func(cmd *cli.Command, args []string) (int, error) {
			return 1, fmt.Errorf("desktop-ui is Linux XDG portal only")
		},
	})
}
