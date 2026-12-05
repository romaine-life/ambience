// Package ambiencepaint is ambience-paint: it runs ambience's effects locally and
// writes their frames to stdout, for at-terminal to draw as a tab's background
// (ATT-43). It talks to no server: each effect is a local sim, not the shared world.
// In the world it is ordos's role ambience-paint (Run); cmd/ambience-paint is it as
// its own program.
//
//	ambience-paint list          print every effect's name, one per line
//	ambience-paint version       print the release this build is
//	ambience-paint [-fps 12]     paint, driven by commands on stdin
//
// The protocol is in docs/ambience-paint.md. In short: stdin takes one
// command a line, `size <W> <H>` (the window in screen pixels),
// `show <effect>` and `hold`; stdout carries only frames, each "AMBF" then
// little-endian uint32 width, height and scale, then width*height RGBA8
// pixels, rows top down. stdin's end exits.
package ambiencepaint

import (
	"bufio"
	"flag"
	"fmt"
	"io"
	"os"
	"runtime"

	"forgejo.romaine.life/ordos/ambience/effects"
	"forgejo.romaine.life/ordos/buildinfo"
)

// Run is ambience-paint with its arguments (the role's argv after its name), and
// returns its exit code.
func Run(args []string) int {
	// One effect steps at a time; it never needs more than a core, and this
	// runs behind Nelson's terminal on his gaming PC.
	runtime.GOMAXPROCS(1)

	fs := flag.NewFlagSet("ambience-paint", flag.ContinueOnError)
	fs.SetOutput(os.Stderr)
	fps := fs.Int("fps", 12, "frames a second written while an effect is shown and not held")
	seed := fs.Int64("seed", 0, "seed for every effect's sim (0: a fresh one each run)")
	if err := fs.Parse(args); err != nil {
		return 2
	}
	if fs.Arg(0) == "version" {
		// The release's stamp, or the one ordos gave this role (buildinfo.Use).
		if tag := buildinfo.Tag(); tag == "" {
			fmt.Println("unreleased")
		} else {
			fmt.Println(tag)
		}
		return 0
	}
	if fs.Arg(0) == "list" {
		for _, name := range effects.Names() {
			fmt.Println(name)
		}
		return 0
	}
	if fs.NArg() > 0 || *fps < 1 || *fps > tickRate {
		fmt.Fprintf(os.Stderr, "usage: ambience-paint list | ambience-paint version | ambience-paint [-fps 1..%d] [-seed N]\n", tickRate)
		return 2
	}
	out := bufio.NewWriterSize(os.Stdout, 1<<20)
	p := newPainter(out, *fps, *seed)
	if err := p.serve(os.Stdin); err != nil && err != io.EOF {
		fmt.Fprintln(os.Stderr, "ambience-paint:", err)
		return 1
	}
	return 0
}
