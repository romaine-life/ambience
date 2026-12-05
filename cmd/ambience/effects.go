package main

import (
	"encoding/json"
	"fmt"
	"net/url"

	"forgejo.romaine.life/ordos/ambience/effects"
	"forgejo.romaine.life/ordos/ambience/rngutil"
	"forgejo.romaine.life/ordos/ambience/sim"
)

// The effect registry and runtime contract live in package effects, shared
// with the WASM build and the painter; these names keep the server's code in
// its own words.
type (
	effectEnvelope       = effects.Envelope
	persistedEffectState = effects.PersistedState
	effectRuntime        = effects.Runtime
	effectDefinition     = effects.Definition
)

// effectRegistry is every effect, from effects.All.
var effectRegistry = effects.Registry(effects.All())

// sceneHooks is what the authority adds to an effect: how it generates scenes
// and how it drifts from one scene's config to the next. An effect with no
// hooks gets schema-randomized scenes and a hard cut.
type sceneHooks struct {
	NewScene     func(rng *rngutil.RNG, startedAt int, durationTicks int) Scene
	NewNearScene func(rng *rngutil.RNG, startedAt int, durationTicks int, previousConfig json.RawMessage, variation float64) Scene
	Transition   *sceneTransition
}

// sceneTransition drifts a scene change over Ticks(duration) ticks,
// interpolating config with Interpolate.
type sceneTransition struct {
	Ticks       func(durationTicks int) int
	Interpolate func(from, to json.RawMessage, progress float64) (json.RawMessage, error)
}

// effectScenes is populated at package init time by each scene_*.go file's
// init() calling registerScenes().
var effectScenes = map[string]sceneHooks{}

func registerScenes(effectType string, hooks sceneHooks) {
	if _, dup := effectScenes[effectType]; dup {
		panic(fmt.Sprintf("scenes for %q registered twice", effectType))
	}
	effectScenes[effectType] = hooks
}

// effectJoinMode reports how a freshly-connected client should treat this
// effect's first snapshot: "fresh" (start from the intro, live edge) or
// "restore" (replay the snapshot as-is). Surfaced to clients in the snapshot.
func effectJoinMode(effectType string) string {
	if def, ok := lookupEffectDefinition(effectType); ok && def.FreshJoin {
		return "fresh"
	}
	return "restore"
}

func lookupEffectDefinition(effectType string) (effectDefinition, bool) {
	def, ok := effectRegistry[effectType]
	return def, ok
}

func mustNewEffectRuntime(effectType string, w, h int, seed int64, cfg json.RawMessage) effectRuntime {
	rt, err := newEffectRuntime(effectType, w, h, seed, cfg)
	if err != nil {
		panic(err)
	}
	return rt
}

func newEffectRuntime(effectType string, w, h int, seed int64, cfg json.RawMessage) (effectRuntime, error) {
	def, ok := lookupEffectDefinition(effectType)
	if !ok {
		return nil, fmt.Errorf("unknown effect type %q", effectType)
	}
	return def.NewRuntime(w, h, seed, cfg)
}

func schemaForEffect(effectType string) (sim.EffectSchema, bool) {
	def, ok := lookupEffectDefinition(effectType)
	if !ok {
		return sim.EffectSchema{}, false
	}
	return def.Schema(), true
}

func parseEffectConfig(q url.Values, schema sim.EffectSchema) (json.RawMessage, error) {
	cfg := map[string]any{}
	for _, knob := range schema.Knobs {
		raw := q.Get(knob.Key)
		if raw == "" {
			continue
		}
		switch knob.Type {
		case sim.KnobInt:
			var n int
			if _, err := fmt.Sscanf(raw, "%d", &n); err != nil {
				return nil, fmt.Errorf("parse %s as int: %w", knob.Key, err)
			}
			cfg[knob.Key] = n
		case sim.KnobFloat:
			var f float64
			if _, err := fmt.Sscanf(raw, "%f", &f); err != nil {
				return nil, fmt.Errorf("parse %s as float: %w", knob.Key, err)
			}
			cfg[knob.Key] = f
		default:
			return nil, fmt.Errorf("unsupported knob type %q for %s", knob.Type, knob.Key)
		}
	}
	data, err := json.Marshal(cfg)
	if err != nil {
		return nil, err
	}
	return data, nil
}

func cloneRaw(data json.RawMessage) json.RawMessage {
	return append(json.RawMessage(nil), data...)
}
