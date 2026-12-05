package effects

import (
	"encoding/json"
	"fmt"

	"forgejo.romaine.life/ordos/ambience/sim"
)

// Windmill is the windmill effect's definition.
var Windmill = Definition{
	Type:       "windmill",
	Schema:     sim.WindmillSchema,
	NewRuntime: newWindmillRuntime,
}

type windmillRuntime struct {
	sim *sim.Windmill
}

func newWindmillRuntime(w, h int, seed int64, cfg json.RawMessage) (Runtime, error) {
	var parsed sim.WindmillConfig
	if len(cfg) > 0 {
		if err := json.Unmarshal(cfg, &parsed); err != nil {
			return nil, fmt.Errorf("decode windmill config: %w", err)
		}
	}
	return &windmillRuntime{sim: sim.NewWindmill(w, h, seed, parsed)}, nil
}

func (r *windmillRuntime) Type() string { return "windmill" }

func (r *windmillRuntime) Schema() sim.EffectSchema { return sim.WindmillSchema() }

func (r *windmillRuntime) Snapshot() (Envelope, error) {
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

func (r *windmillRuntime) Restore(s Envelope) error {
	if len(s.Config) > 0 {
		if err := r.ApplyConfig(s.Config); err != nil {
			return err
		}
	}
	if len(s.State) == 0 {
		return nil
	}
	var state sim.WindmillSnapshot
	if err := json.Unmarshal(s.State, &state); err != nil {
		return fmt.Errorf("decode windmill snapshot: %w", err)
	}
	if s.GridW > 0 && s.GridH > 0 && (r.sim.W != s.GridW || r.sim.H != s.GridH) {
		r.sim.Resize(s.GridW, s.GridH)
	}
	r.sim.RestoreSnapshot(state)
	return nil
}

func (r *windmillRuntime) Persisted() (PersistedState, error) {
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

func (r *windmillRuntime) RestorePersisted(s PersistedState) error {
	if len(s.Config) > 0 {
		if err := r.ApplyConfig(s.Config); err != nil {
			return err
		}
	}
	if len(s.State) == 0 {
		return nil
	}
	var state sim.WindmillPersistedState
	if err := json.Unmarshal(s.State, &state); err != nil {
		return fmt.Errorf("decode windmill persisted state: %w", err)
	}
	if s.GridW > 0 && s.GridH > 0 && (r.sim.W != s.GridW || r.sim.H != s.GridH) {
		r.sim.Resize(s.GridW, s.GridH)
	}
	r.sim.RestorePersistedState(state)
	return nil
}

func (r *windmillRuntime) Trigger(name string) bool { return r.sim.TriggerEvent(name) }

func (r *windmillRuntime) Step() { r.sim.Step() }

func (r *windmillRuntime) CurrentTick() int { return r.sim.CurrentTick() }

func (r *windmillRuntime) DrainLog() []sim.LogEntry { return r.sim.DrainLog() }

func (r *windmillRuntime) ApplyConfig(data json.RawMessage) error {
	var cfg sim.WindmillConfig
	if len(data) > 0 {
		if err := json.Unmarshal(data, &cfg); err != nil {
			return fmt.Errorf("decode windmill config: %w", err)
		}
	}
	r.sim.SetConfig(cfg)
	return nil
}

func (r *windmillRuntime) AddEntropy(delta int64) { r.sim.PerturbRNG(delta) }

func (r *windmillRuntime) Frame() [][]sim.Pixel { return r.sim.GridCopy() }

func (r *windmillRuntime) Resize(width, height int) { r.sim.Resize(width, height) }
