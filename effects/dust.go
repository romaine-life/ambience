package effects

import (
	"encoding/json"
	"fmt"

	"forgejo.romaine.life/ordos/ambience/sim"
)

// Dust is the dust effect's definition.
var Dust = Definition{
	Type:       "dust",
	Schema:     sim.DustSchema,
	NewRuntime: newDustRuntime,
}

type dustRuntime struct {
	sim *sim.Dust
}

func newDustRuntime(w, h int, seed int64, cfg json.RawMessage) (Runtime, error) {
	var parsed sim.DustConfig
	if len(cfg) > 0 {
		if err := json.Unmarshal(cfg, &parsed); err != nil {
			return nil, fmt.Errorf("decode dust config: %w", err)
		}
	}
	return &dustRuntime{sim: sim.NewDust(w, h, seed, parsed)}, nil
}

func (d *dustRuntime) Type() string { return "dust" }

func (d *dustRuntime) Schema() sim.EffectSchema { return sim.DustSchema() }

func (d *dustRuntime) Snapshot() (Envelope, error) {
	configData, err := json.Marshal(d.sim.EffectiveConfig())
	if err != nil {
		return Envelope{}, err
	}
	snap := d.sim.Snapshot()
	stateData, err := json.Marshal(snap)
	if err != nil {
		return Envelope{}, err
	}
	return Envelope{
		Tick:   snap.Tick,
		Config: configData,
		State:  stateData,
		GridW:  d.sim.W,
		GridH:  d.sim.H,
	}, nil
}

func (d *dustRuntime) Restore(s Envelope) error {
	if len(s.Config) > 0 {
		if err := d.ApplyConfig(s.Config); err != nil {
			return err
		}
	}
	if len(s.State) == 0 {
		return nil
	}
	var state sim.DustSnapshot
	if err := json.Unmarshal(s.State, &state); err != nil {
		return fmt.Errorf("decode dust snapshot: %w", err)
	}
	if s.GridW > 0 && s.GridH > 0 && (d.sim.W != s.GridW || d.sim.H != s.GridH) {
		d.sim.Resize(s.GridW, s.GridH)
	}
	d.sim.RestoreSnapshot(state)
	return nil
}

func (d *dustRuntime) Persisted() (PersistedState, error) {
	configData, err := json.Marshal(d.sim.EffectiveConfig())
	if err != nil {
		return PersistedState{}, err
	}
	stateData, err := json.Marshal(d.sim.SnapshotPersistedState())
	if err != nil {
		return PersistedState{}, err
	}
	return PersistedState{
		Config: configData,
		State:  stateData,
		GridW:  d.sim.W,
		GridH:  d.sim.H,
	}, nil
}

func (d *dustRuntime) RestorePersisted(s PersistedState) error {
	if len(s.Config) > 0 {
		if err := d.ApplyConfig(s.Config); err != nil {
			return err
		}
	}
	if len(s.State) == 0 {
		return nil
	}
	var state sim.DustPersistedState
	if err := json.Unmarshal(s.State, &state); err != nil {
		return fmt.Errorf("decode dust persisted state: %w", err)
	}
	if s.GridW > 0 && s.GridH > 0 && (d.sim.W != s.GridW || d.sim.H != s.GridH) {
		d.sim.Resize(s.GridW, s.GridH)
	}
	d.sim.RestorePersistedState(state)
	return nil
}

func (d *dustRuntime) Trigger(name string) bool { return d.sim.TriggerEvent(name) }

func (d *dustRuntime) Step() { d.sim.Step() }

func (d *dustRuntime) CurrentTick() int { return d.sim.CurrentTick() }

func (d *dustRuntime) DrainLog() []sim.LogEntry { return d.sim.DrainLog() }

func (d *dustRuntime) ApplyConfig(data json.RawMessage) error {
	var cfg sim.DustConfig
	if len(data) > 0 {
		if err := json.Unmarshal(data, &cfg); err != nil {
			return fmt.Errorf("decode dust config: %w", err)
		}
	}
	d.sim.SetConfig(cfg)
	return nil
}

func (d *dustRuntime) AddEntropy(delta int64) { d.sim.PerturbRNG(delta) }

func (d *dustRuntime) Frame() [][]sim.Pixel { return d.sim.GridCopy() }

func (d *dustRuntime) Resize(width, height int) { d.sim.Resize(width, height) }
