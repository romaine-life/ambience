// Package effects is ambience's effect registry: every effect's definition
// and the runtime contract a consumer drives it through. The server, the
// browser's Go/WASM build and the local painter (cmd/ambience-paint) all build
// effects from this one list (docs/single-runtime-wasm.md: one pixel
// simulation runtime everywhere).
//
// Scene generation is not here: deciding scenes is the authority's job, so it
// stays in cmd/ambience beside the rotation it serves.
package effects

import (
	"encoding/json"
	"fmt"
	"sort"
	"sync"

	"forgejo.romaine.life/ordos/ambience/sim"
)

// Envelope is the generic server/client wire shape for one effect's own
// state. The outer snapshot envelope adds scene metadata, entropy, seed, and
// the effect type.
type Envelope struct {
	Tick   int             `json:"tick"`
	Config json.RawMessage `json:"config"`
	State  json.RawMessage `json:"state"`
	GridW  int             `json:"gridW"`
	GridH  int             `json:"gridH"`
}

// PersistedState is an effect's restart-safe state.
type PersistedState struct {
	Config json.RawMessage `json:"config"`
	State  json.RawMessage `json:"state"`
	GridW  int             `json:"gridW"`
	GridH  int             `json:"gridH"`
}

// Runtime is the contract a concrete effect implements so a consumer works in
// terms of "an effect" rather than one effect's fields.
type Runtime interface {
	Type() string
	Schema() sim.EffectSchema
	Snapshot() (Envelope, error)
	Restore(Envelope) error
	Persisted() (PersistedState, error)
	RestorePersisted(PersistedState) error
	Trigger(name string) bool
	Frame() [][]sim.Pixel
	Resize(w, h int)

	Step()
	CurrentTick() int
	DrainLog() []sim.LogEntry
	ApplyConfig(json.RawMessage) error
	AddEntropy(int64)
}

// Overlayer is the optional near layer an effect draws over its Frame (only
// rain has one today).
type Overlayer interface {
	OverlayFrame() [][]sim.Pixel
}

// Definition is one effect: its name, knobs and constructor.
type Definition struct {
	Type       string
	Schema     func() sim.EffectSchema
	NewRuntime func(w, h int, seed int64, cfg json.RawMessage) (Runtime, error)

	// FreshJoin declares this effect's visible state has no coupling to a past
	// the client missed — it's a steady-state any starting point converges to
	// (rain), not a persistent structure that's "already there" (a tree that
	// fell). Fresh effects start from their intro and render at the live edge on
	// join, so they look like they just began instead of jolting on mid-state.
	// Default false: restore the snapshot as-is, the safe behavior for effects
	// whose current frame IS their history.
	FreshJoin bool

	// GridHeight is the grid height the effect's motion and sizes are
	// calibrated against (rain's refGridH), or 0 when it has none. A consumer
	// sizing a grid to its own screen (cmd/ambience-paint) keeps this height.
	GridHeight int
}

// All is every effect, sorted by Type: the one list. A new effect adds its
// definition here.
//
// It is a function, not a package variable, so a build that names only some
// definitions (cmd/ambience-wasm's rainonly) links only those effects.
func All() []Definition {
	return []Definition{
		Aurora,
		AutumnLeaves,
		Beach,
		BirdsOnAWire,
		Bog,
		BurningTrees,
		Campfire,
		CaveCrystals,
		Constellations,
		CottageChimney,
		CrystalBall,
		DistantStorm,
		Dust,
		Fireflies,
		LavaLamp,
		Lighthouse,
		MagicPortal,
		Meadow,
		MysteriousMan,
		PaperLanterns,
		Pond,
		Rain,
		RainOnWindow,
		Rowboat,
		Sand,
		Slimes,
		Snow,
		SnowGlobe,
		SpiderWeb,
		Starfield,
		Tetris,
		Train,
		Underwater,
		Volcano,
		WaterPipe,
		Waterfall,
		WheatField,
		Windmill,
	}
}

// Registry indexes defs by Type, panicking on a name used twice.
func Registry(defs []Definition) map[string]Definition {
	out := make(map[string]Definition, len(defs))
	for _, def := range defs {
		if _, dup := out[def.Type]; dup {
			panic(fmt.Sprintf("effect %q registered twice", def.Type))
		}
		out[def.Type] = def
	}
	return out
}

var (
	allOnce sync.Once
	all     map[string]Definition
)

// Lookup finds an effect in All by name.
func Lookup(effectType string) (Definition, bool) {
	allOnce.Do(func() { all = Registry(All()) })
	def, ok := all[effectType]
	return def, ok
}

// Names is every effect's name, sorted.
func Names() []string {
	defs := All()
	out := make([]string, 0, len(defs))
	for _, def := range defs {
		out = append(out, def.Type)
	}
	sort.Strings(out)
	return out
}

// New builds a runtime for the named effect.
func New(effectType string, w, h int, seed int64, cfg json.RawMessage) (Runtime, error) {
	def, ok := Lookup(effectType)
	if !ok {
		return nil, fmt.Errorf("unknown effect type %q", effectType)
	}
	return def.NewRuntime(w, h, seed, cfg)
}
