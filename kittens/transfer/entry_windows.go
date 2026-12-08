//go:build windows

package transfer

import (
	"fmt"

	"github.com/kovidgoyal/kitty/tools/cli"
)

func EntryPoint(parent *cli.Command) {
	parent.AddSubCommand(&cli.Command{
		Name:             "transfer",
		ShortDescription: "Transfer files easily over the TTY device",
		Run: func(cmd *cli.Command, args []string) (int, error) {
			return 1, fmt.Errorf("the transfer kitten is not yet supported on Windows")
		},
	})
}
