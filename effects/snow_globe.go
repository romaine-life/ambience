package effects

import (
	"encoding/json"
	"fmt"

	"forgejo.romaine.life/ordos/ambience/sim"
)

// SnowGlobe is the snow-globe effect's definition.
var SnowGlobe = Definition{
	Type:       "snow-globe",
	Schema:     sim.SnowGlobeSchema,
	NewRuntime: newSnowGlobeRuntime,
}

type snowGlobeRuntime struct {
	sim *sim.SnowGlobe
}

func newSnowGlobeRuntime(w, h int, seed int64, cfg json.RawMessage) (Runtime, error) {
	var parsed sim.SnowGlobeConfig
	if len(cfg) > 0 {
		if err := json.Unmarshal(cfg, &parsed); err != nil {
			return nil, fmt.Errorf("decode snow-globe config: %w", err)
		}
	}
	return &snowGlobeRuntime{sim: sim.NewSnowGlobe(w, h, seed, parsed)}, nil
}

func (r *snowGlobeRuntime) Type() string { return "snow-globe" }

func (r *snowGlobeRuntime) Schema() sim.EffectSchema { return sim.SnowGlobeSchema() }

func (r *snowGlobeRuntime) Snapshot() (Envelope, error) {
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

func (r *snowGlobeRuntime) Restore(s Envelope) error {
	if len(s.Config) > 0 {
		if err := r.ApplyConfig(s.Config); err != nil {
			return err
		}
	}
	if len(s.State) == 0 {
		return nil
	}
	var state sim.SnowGlobeSnapshot
	if err := json.Unmarshal(s.State, &state); err != nil {
		return fmt.Errorf("decode snow-globe snapshot: %w", err)
	}
	if s.GridW > 0 && s.GridH > 0 && (r.sim.W != s.GridW || r.sim.H != s.GridH) {
		r.sim.Resize(s.GridW, s.GridH)
	}
	r.sim.RestoreSnapshot(state)
	return nil
}

func (r *snowGlobeRuntime) Persisted() (PersistedState, error) {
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

func (r *snowGlobeRuntime) RestorePersisted(s PersistedState) error {
	if len(s.Config) > 0 {
		if err := r.ApplyConfig(s.Config); err != nil {
			return err
		}
	}
	if len(s.State) == 0 {
		return nil
	}
	var state sim.SnowGlobePersistedState
	if err := json.Unmarshal(s.State, &state); err != nil {
		return fmt.Errorf("decode snow-globe persisted state: %w", err)
	}
	if s.GridW > 0 && s.GridH > 0 && (r.sim.W != s.GridW || r.sim.H != s.GridH) {
		r.sim.Resize(s.GridW, s.GridH)
	}
	r.sim.RestorePersistedState(state)
	return nil
}

func (r *snowGlobeRuntime) Trigger(name string) bool { return r.sim.TriggerEvent(name) }

func (r *snowGlobeRuntime) Frame() [][]sim.Pixel { return r.sim.GridCopy() }

func (r *snowGlobeRuntime) Step() { r.sim.Step() }

func (r *snowGlobeRuntime) CurrentTick() int { return r.sim.CurrentTick() }

func (r *snowGlobeRuntime) DrainLog() []sim.LogEntry { return r.sim.DrainLog() }

func (r *snowGlobeRuntime) ApplyConfig(data json.RawMessage) error {
	var cfg sim.SnowGlobeConfig
	if len(data) > 0 {
		if err := json.Unmarshal(data, &cfg); err != nil {
			return fmt.Errorf("decode snow-globe config: %w", err)
		}
	}
	r.sim.SetConfig(cfg)
	return nil
}

func (r *snowGlobeRuntime) AddEntropy(delta int64) { r.sim.PerturbRNG(delta) }

func (r *snowGlobeRuntime) Resize(width, height int) { r.sim.Resize(width, height) }
