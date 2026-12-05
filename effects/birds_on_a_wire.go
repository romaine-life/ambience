package effects

import (
	"encoding/json"
	"fmt"

	"forgejo.romaine.life/ordos/ambience/sim"
)

// BirdsOnAWire is the birds-on-a-wire effect's definition.
var BirdsOnAWire = Definition{
	Type:       "birds-on-a-wire",
	Schema:     sim.BirdsOnAWireSchema,
	NewRuntime: newBirdsOnAWireRuntime,
}

type birdsOnAWireRuntime struct {
	sim *sim.BirdsOnAWire
}

func newBirdsOnAWireRuntime(w, h int, seed int64, cfg json.RawMessage) (Runtime, error) {
	var parsed sim.BirdsOnAWireConfig
	if len(cfg) > 0 {
		if err := json.Unmarshal(cfg, &parsed); err != nil {
			return nil, fmt.Errorf("decode birds-on-a-wire config: %w", err)
		}
	}
	return &birdsOnAWireRuntime{sim: sim.NewBirdsOnAWire(w, h, seed, parsed)}, nil
}

func (r *birdsOnAWireRuntime) Type() string { return "birds-on-a-wire" }

func (r *birdsOnAWireRuntime) Schema() sim.EffectSchema { return sim.BirdsOnAWireSchema() }

func (r *birdsOnAWireRuntime) Snapshot() (Envelope, error) {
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

func (r *birdsOnAWireRuntime) Restore(s Envelope) error {
	if len(s.Config) > 0 {
		if err := r.ApplyConfig(s.Config); err != nil {
			return err
		}
	}
	if len(s.State) == 0 {
		return nil
	}
	var state sim.BirdsOnAWireSnapshot
	if err := json.Unmarshal(s.State, &state); err != nil {
		return fmt.Errorf("decode birds-on-a-wire snapshot: %w", err)
	}
	if s.GridW > 0 && s.GridH > 0 && (r.sim.W != s.GridW || r.sim.H != s.GridH) {
		r.sim.Resize(s.GridW, s.GridH)
	}
	r.sim.RestoreSnapshot(state)
	return nil
}

func (r *birdsOnAWireRuntime) Persisted() (PersistedState, error) {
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

func (r *birdsOnAWireRuntime) RestorePersisted(s PersistedState) error {
	if len(s.Config) > 0 {
		if err := r.ApplyConfig(s.Config); err != nil {
			return err
		}
	}
	if len(s.State) == 0 {
		return nil
	}
	var state sim.BirdsOnAWirePersistedState
	if err := json.Unmarshal(s.State, &state); err != nil {
		return fmt.Errorf("decode birds-on-a-wire persisted state: %w", err)
	}
	if s.GridW > 0 && s.GridH > 0 && (r.sim.W != s.GridW || r.sim.H != s.GridH) {
		r.sim.Resize(s.GridW, s.GridH)
	}
	r.sim.RestorePersistedState(state)
	return nil
}

func (r *birdsOnAWireRuntime) Trigger(name string) bool { return r.sim.TriggerEvent(name) }

func (r *birdsOnAWireRuntime) Frame() [][]sim.Pixel { return r.sim.GridCopy() }

func (r *birdsOnAWireRuntime) Step() { r.sim.Step() }

func (r *birdsOnAWireRuntime) CurrentTick() int { return r.sim.CurrentTick() }

func (r *birdsOnAWireRuntime) DrainLog() []sim.LogEntry { return r.sim.DrainLog() }

func (r *birdsOnAWireRuntime) ApplyConfig(data json.RawMessage) error {
	var cfg sim.BirdsOnAWireConfig
	if len(data) > 0 {
		if err := json.Unmarshal(data, &cfg); err != nil {
			return fmt.Errorf("decode birds-on-a-wire config: %w", err)
		}
	}
	r.sim.SetConfig(cfg)
	return nil
}

func (r *birdsOnAWireRuntime) AddEntropy(delta int64) { r.sim.PerturbRNG(delta) }

func (r *birdsOnAWireRuntime) Resize(width, height int) { r.sim.Resize(width, height) }
