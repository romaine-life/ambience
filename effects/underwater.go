package effects

import (
	"encoding/json"
	"fmt"

	"forgejo.romaine.life/ordos/ambience/sim"
)

// Underwater is the underwater effect's definition.
var Underwater = Definition{
	Type:       "underwater",
	Schema:     sim.UnderwaterSchema,
	NewRuntime: newUnderwaterRuntime,
}

type underwaterRuntime struct {
	sim *sim.Underwater
}

func newUnderwaterRuntime(w, h int, seed int64, cfg json.RawMessage) (Runtime, error) {
	var parsed sim.UnderwaterConfig
	if len(cfg) > 0 {
		if err := json.Unmarshal(cfg, &parsed); err != nil {
			return nil, fmt.Errorf("decode underwater config: %w", err)
		}
	}
	return &underwaterRuntime{sim: sim.NewUnderwater(w, h, seed, parsed)}, nil
}

func (r *underwaterRuntime) Type() string { return "underwater" }

func (r *underwaterRuntime) Schema() sim.EffectSchema { return sim.UnderwaterSchema() }

func (r *underwaterRuntime) Snapshot() (Envelope, error) {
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

func (r *underwaterRuntime) Restore(s Envelope) error {
	if len(s.Config) > 0 {
		if err := r.ApplyConfig(s.Config); err != nil {
			return err
		}
	}
	if len(s.State) == 0 {
		return nil
	}
	var state sim.UnderwaterSnapshot
	if err := json.Unmarshal(s.State, &state); err != nil {
		return fmt.Errorf("decode underwater snapshot: %w", err)
	}
	if s.GridW > 0 && s.GridH > 0 && (r.sim.W != s.GridW || r.sim.H != s.GridH) {
		r.sim.Resize(s.GridW, s.GridH)
	}
	r.sim.RestoreSnapshot(state)
	return nil
}

func (r *underwaterRuntime) Persisted() (PersistedState, error) {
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

func (r *underwaterRuntime) RestorePersisted(s PersistedState) error {
	if len(s.Config) > 0 {
		if err := r.ApplyConfig(s.Config); err != nil {
			return err
		}
	}
	if len(s.State) == 0 {
		return nil
	}
	var state sim.UnderwaterPersistedState
	if err := json.Unmarshal(s.State, &state); err != nil {
		return fmt.Errorf("decode underwater persisted state: %w", err)
	}
	if s.GridW > 0 && s.GridH > 0 && (r.sim.W != s.GridW || r.sim.H != s.GridH) {
		r.sim.Resize(s.GridW, s.GridH)
	}
	r.sim.RestorePersistedState(state)
	return nil
}

func (r *underwaterRuntime) Trigger(name string) bool { return r.sim.TriggerEvent(name) }

func (r *underwaterRuntime) Step() { r.sim.Step() }

func (r *underwaterRuntime) CurrentTick() int { return r.sim.CurrentTick() }

func (r *underwaterRuntime) DrainLog() []sim.LogEntry { return r.sim.DrainLog() }

func (r *underwaterRuntime) ApplyConfig(data json.RawMessage) error {
	var cfg sim.UnderwaterConfig
	if len(data) > 0 {
		if err := json.Unmarshal(data, &cfg); err != nil {
			return fmt.Errorf("decode underwater config: %w", err)
		}
	}
	r.sim.SetConfig(cfg)
	return nil
}

func (r *underwaterRuntime) AddEntropy(delta int64) { r.sim.PerturbRNG(delta) }

func (r *underwaterRuntime) Frame() [][]sim.Pixel { return r.sim.GridCopy() }

func (r *underwaterRuntime) Resize(width, height int) { r.sim.Resize(width, height) }
