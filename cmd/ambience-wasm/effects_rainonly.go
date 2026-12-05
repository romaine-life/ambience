//go:build js && wasm && rainonly

package main

import "forgejo.romaine.life/ordos/ambience/effects"

// Rain-scoped effect registry, selected with `-tags rainonly`. This builds the
// client artifact (ambience-rain.wasm) that single-effect consumers vendor —
// e.g. the chess main menu, which subscribes to the rain-pinned /chess world.
// Because this names only these definitions (never effects.All), the Go
// linker dead-code-eliminates every other effect, so the artifact is a
// fraction of the full all-effects bundle.
//
// A client built this way supports only these effects. The world's snapshot
// servedEffects + the consumer handshake guarantee it is only ever paired with
// a world it can render; a mismatch fails loudly rather than rendering nothing.

func definitions() []effects.Definition {
	return []effects.Definition{effects.Rain, effects.RainOnWindow}
}
