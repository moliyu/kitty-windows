//go:build windows

package dnd

import (
	"fmt"

	"github.com/kovidgoyal/kitty/tools/cli"
)

func EntryPoint(parent *cli.Command) {
	parent.AddSubCommand(&cli.Command{
		Name:             "dnd",
		ShortDescription: "Drag and drop files from/to the terminal",
		Run: func(cmd *cli.Command, args []string) (int, error) {
			return 1, fmt.Errorf("the dnd kitten is not yet supported on Windows")
		},
	})
}
