// ambience-paint's own executable, for this repo's tests and `go run`; in the world it is
// ordos's ambience-paint role (app/ambience-paint).
package main

import (
	"os"

	ambiencepaint "forgejo.romaine.life/ordos/ambience/app/ambience-paint"
)

func main() { os.Exit(ambiencepaint.Run(os.Args[1:])) }
