package effects

import (
	"encoding/json"
	"fmt"

	"forgejo.romaine.life/ordos/ambience/sim"
)

// Constellations is the constellations effect's definition.
var Constellations = Definition{
	Type:       "constellations",
	Schema:     sim.ConstellationsSchema,
	NewRuntime: newConstellationsRuntime,
}

type constellationsRuntime struct {
	sim *sim.Constellations
}

func newConstellationsRuntime(w, h int, seed int64, cfg json.RawMessage) (Runtime, error) {
	var parsed sim.ConstellationsConfig
	if len(cfg) > 0 {
		if err := json.Unmarshal(cfg, &parsed); err != nil {
			return nil, fmt.Errorf("decode constellations config: %w", err)
		}
	}
	return &constellationsRuntime{sim: sim.NewConstellations(w, h, seed, parsed)}, nil
}

func (r *constellationsRuntime) Type() string { return "constellations" }

func (r *constellationsRuntime) Schema() sim.EffectSchema { return sim.ConstellationsSchema() }

func (r *constellationsRuntime) Snapshot() (Envelope, error) {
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

func (r *constellationsRuntime) Restore(s Envelope) error {
	if len(s.Config) > 0 {
		if err := r.ApplyConfig(s.Config); err != nil {
			return err
		}
	}
	if len(s.State) == 0 {
		return nil
	}
	var state sim.ConstellationsSnapshot
	if err := json.Unmarshal(s.State, &state); err != nil {
		return fmt.Errorf("decode constellations snapshot: %w", err)
	}
	if s.GridW > 0 && s.GridH > 0 && (r.sim.W != s.GridW || r.sim.H != s.GridH) {
		r.sim.Resize(s.GridW, s.GridH)
	}
	r.sim.RestoreSnapshot(state)
	return nil
}

func (r *constellationsRuntime) Persisted() (PersistedState, error) {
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

func (r *constellationsRuntime) RestorePersisted(s PersistedState) error {
	if len(s.Config) > 0 {
		if err := r.ApplyConfig(s.Config); err != nil {
			return err
		}
	}
	if len(s.State) == 0 {
		return nil
	}
	var state sim.ConstellationsPersistedState
	if err := json.Unmarshal(s.State, &state); err != nil {
		return fmt.Errorf("decode constellations persisted state: %w", err)
	}
	if s.GridW > 0 && s.GridH > 0 && (r.sim.W != s.GridW || r.sim.H != s.GridH) {
		r.sim.Resize(s.GridW, s.GridH)
	}
	r.sim.RestorePersistedState(state)
	return nil
}

func (r *constellationsRuntime) Trigger(name string) bool { return r.sim.TriggerEvent(name) }

func (r *constellationsRuntime) Frame() [][]sim.Pixel { return r.sim.GridCopy() }

func (r *constellationsRuntime) Step() { r.sim.Step() }

func (r *constellationsRuntime) CurrentTick() int { return r.sim.CurrentTick() }

func (r *constellationsRuntime) DrainLog() []sim.LogEntry { return r.sim.DrainLog() }

func (r *constellationsRuntime) ApplyConfig(data json.RawMessage) error {
	var cfg sim.ConstellationsConfig
	if len(data) > 0 {
		if err := json.Unmarshal(data, &cfg); err != nil {
			return fmt.Errorf("decode constellations config: %w", err)
		}
	}
	r.sim.SetConfig(cfg)
	return nil
}

func (r *constellationsRuntime) AddEntropy(delta int64) { r.sim.PerturbRNG(delta) }

func (r *constellationsRuntime) Resize(width, height int) { r.sim.Resize(width, height) }
