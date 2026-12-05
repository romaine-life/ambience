package effects

import (
	"encoding/json"
	"fmt"

	"forgejo.romaine.life/ordos/ambience/sim"
)

// Snow is the snow effect's definition.
var Snow = Definition{
	Type:       "snow",
	Schema:     sim.SnowSchema,
	NewRuntime: newSnowRuntime,
}

type snowRuntime struct {
	sim *sim.Snow
}

func newSnowRuntime(w, h int, seed int64, cfg json.RawMessage) (Runtime, error) {
	var parsed sim.SnowConfig
	if len(cfg) > 0 {
		if err := json.Unmarshal(cfg, &parsed); err != nil {
			return nil, fmt.Errorf("decode snow config: %w", err)
		}
	}
	return &snowRuntime{sim: sim.NewSnow(w, h, seed, parsed)}, nil
}

func (r *snowRuntime) Type() string { return "snow" }

func (r *snowRuntime) Schema() sim.EffectSchema { return sim.SnowSchema() }

func (r *snowRuntime) Snapshot() (Envelope, error) {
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

func (r *snowRuntime) Restore(s Envelope) error {
	if len(s.Config) > 0 {
		if err := r.ApplyConfig(s.Config); err != nil {
			return err
		}
	}
	if len(s.State) == 0 {
		return nil
	}
	var state sim.SnowSnapshot
	if err := json.Unmarshal(s.State, &state); err != nil {
		return fmt.Errorf("decode snow snapshot: %w", err)
	}
	if s.GridW > 0 && s.GridH > 0 && (r.sim.W != s.GridW || r.sim.H != s.GridH) {
		r.sim.Resize(s.GridW, s.GridH)
	}
	r.sim.RestoreSnapshot(state)
	return nil
}

func (r *snowRuntime) Persisted() (PersistedState, error) {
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

func (r *snowRuntime) RestorePersisted(s PersistedState) error {
	if len(s.Config) > 0 {
		if err := r.ApplyConfig(s.Config); err != nil {
			return err
		}
	}
	if len(s.State) == 0 {
		return nil
	}
	var state sim.SnowPersistedState
	if err := json.Unmarshal(s.State, &state); err != nil {
		return fmt.Errorf("decode snow persisted state: %w", err)
	}
	if s.GridW > 0 && s.GridH > 0 && (r.sim.W != s.GridW || r.sim.H != s.GridH) {
		r.sim.Resize(s.GridW, s.GridH)
	}
	r.sim.RestorePersistedState(state)
	return nil
}

func (r *snowRuntime) Trigger(name string) bool { return r.sim.TriggerEvent(name) }

func (r *snowRuntime) Step() { r.sim.Step() }

func (r *snowRuntime) CurrentTick() int { return r.sim.CurrentTick() }

func (r *snowRuntime) DrainLog() []sim.LogEntry { return r.sim.DrainLog() }

func (r *snowRuntime) ApplyConfig(data json.RawMessage) error {
	var cfg sim.SnowConfig
	if len(data) > 0 {
		if err := json.Unmarshal(data, &cfg); err != nil {
			return fmt.Errorf("decode snow config: %w", err)
		}
	}
	r.sim.SetConfig(cfg)
	return nil
}

func (r *snowRuntime) AddEntropy(delta int64) { r.sim.PerturbRNG(delta) }

func (r *snowRuntime) Frame() [][]sim.Pixel { return r.sim.GridCopy() }

func (r *snowRuntime) Resize(width, height int) { r.sim.Resize(width, height) }
