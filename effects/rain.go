package effects

import (
	"encoding/json"
	"fmt"

	"forgejo.romaine.life/ordos/ambience/sim"
)

// Rain is the rain effect's definition.
var Rain = Definition{
	Type:       "rain",
	Schema:     sim.RainSchema,
	NewRuntime: newRainRuntime,
	// Rain is pure steady-state — independent transient drops, no coupling to
	// a past. Start it fresh on join so it reads as "it began raining".
	FreshJoin: true,
	// sim/rain.go refGridH: fall speed and streak lengths are tuned at 180
	// rows.
	GridHeight: 180,
}

type rainRuntime struct {
	sim *sim.Rain
}

func newRainRuntime(w, h int, seed int64, cfg json.RawMessage) (Runtime, error) {
	var parsed sim.Config
	if len(cfg) > 0 {
		if err := json.Unmarshal(cfg, &parsed); err != nil {
			return nil, fmt.Errorf("decode rain config: %w", err)
		}
	}
	return &rainRuntime{sim: sim.NewRain(w, h, seed, parsed)}, nil
}

func (r *rainRuntime) Type() string { return "rain" }

func (r *rainRuntime) Schema() sim.EffectSchema { return sim.RainSchema() }

func (r *rainRuntime) Snapshot() (Envelope, error) {
	configData, err := json.Marshal(r.sim.EffectiveConfig())
	if err != nil {
		return Envelope{}, err
	}
	snap := r.sim.Snapshot()
	stateData, err := json.Marshal(snap)
	if err != nil {
		return Envelope{}, err
	}
	return Envelope{
		Tick:   snap.Tick,
		Config: configData,
		State:  stateData,
		GridW:  r.sim.W,
		GridH:  r.sim.H,
	}, nil
}

func (r *rainRuntime) Restore(s Envelope) error {
	if len(s.Config) > 0 {
		if err := r.ApplyConfig(s.Config); err != nil {
			return err
		}
	}
	if len(s.State) == 0 {
		return nil
	}
	var state sim.RainSnapshot
	if err := json.Unmarshal(s.State, &state); err != nil {
		return fmt.Errorf("decode rain snapshot: %w", err)
	}
	if s.GridW > 0 && s.GridH > 0 && (r.sim.W != s.GridW || r.sim.H != s.GridH) {
		r.sim.Resize(s.GridW, s.GridH)
	}
	r.sim.RestoreSnapshot(state)
	return nil
}

func (r *rainRuntime) Persisted() (PersistedState, error) {
	configData, err := json.Marshal(r.sim.EffectiveConfig())
	if err != nil {
		return PersistedState{}, err
	}
	stateData, err := json.Marshal(r.sim.SnapshotPersistedState())
	if err != nil {
		return PersistedState{}, err
	}
	return PersistedState{
		Config: configData,
		State:  stateData,
		GridW:  r.sim.W,
		GridH:  r.sim.H,
	}, nil
}

func (r *rainRuntime) RestorePersisted(s PersistedState) error {
	if len(s.Config) > 0 {
		if err := r.ApplyConfig(s.Config); err != nil {
			return err
		}
	}
	if len(s.State) == 0 {
		return nil
	}
	var state sim.PersistedState
	if err := json.Unmarshal(s.State, &state); err != nil {
		return fmt.Errorf("decode rain persisted state: %w", err)
	}
	if s.GridW > 0 && s.GridH > 0 && (r.sim.W != s.GridW || r.sim.H != s.GridH) {
		r.sim.Resize(s.GridW, s.GridH)
	}
	r.sim.RestorePersistedState(state)
	return nil
}

func (r *rainRuntime) Trigger(name string) bool { return r.sim.TriggerEvent(name) }

func (r *rainRuntime) Step() { r.sim.Step() }

func (r *rainRuntime) CurrentTick() int { return r.sim.CurrentTick() }

func (r *rainRuntime) DrainLog() []sim.LogEntry { return r.sim.DrainLog() }

func (r *rainRuntime) ApplyConfig(data json.RawMessage) error {
	var cfg sim.Config
	if len(data) > 0 {
		if err := json.Unmarshal(data, &cfg); err != nil {
			return fmt.Errorf("decode rain config: %w", err)
		}
	}
	r.sim.SetConfig(cfg)
	return nil
}

func (r *rainRuntime) AddEntropy(delta int64) { r.sim.PerturbRNG(delta) }

func (r *rainRuntime) Frame() [][]sim.Pixel { return r.sim.GridCopy() }

func (r *rainRuntime) Resize(width, height int) { r.sim.Resize(width, height) }

// OverlayFrame is rain's near layer, drawn over Frame (the browser draws it on
// its own canvas above the page; the painter composites it).
func (r *rainRuntime) OverlayFrame() [][]sim.Pixel { return r.sim.OverlayGridCopy() }
