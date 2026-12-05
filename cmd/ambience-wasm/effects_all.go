//go:build js && wasm && !rainonly

package main

import "forgejo.romaine.life/ordos/ambience/effects"

// Full effect registry — every effect the server's own site/runtime can render.
// This is the default build (no extra tags), so the produced ambience.wasm is
// the complete all-effects bundle the ambience site serves at /ambience.wasm.
//
// The rain-scoped client artifact (served at /ambience-rain.wasm for vendoring
// consumers like chess) is built with `-tags rainonly`, which swaps in
// effects_rainonly.go and lets the linker drop every effect it doesn't name.

func definitions() []effects.Definition { return effects.All() }
