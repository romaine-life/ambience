package effects

import (
	"encoding/json"
	"fmt"

	"forgejo.romaine.life/ordos/ambience/sim"
)

// WaterPipe is the water-pipe effect's definition.
var WaterPipe = Definition{
	Type:       "water-pipe",
	Schema:     sim.WaterPipeSchema,
	NewRuntime: newWaterPipeRuntime,
}

type waterPipeRuntime struct {
	sim *sim.WaterPipe
}

func newWaterPipeRuntime(w, h int, seed int64, cfg json.RawMessage) (Runtime, error) {
	var parsed sim.WaterPipeConfig
	if len(cfg) > 0 {
		if err := json.Unmarshal(cfg, &parsed); err != nil {
			return nil, fmt.Errorf("decode water-pipe config: %w", err)
		}
	}
	return &waterPipeRuntime{sim: sim.NewWaterPipe(w, h, seed, parsed)}, nil
}

func (p *waterPipeRuntime) Type() string { return "water-pipe" }

func (p *waterPipeRuntime) Schema() sim.EffectSchema { return sim.WaterPipeSchema() }

func (p *waterPipeRuntime) Snapshot() (Envelope, error) {
	configData, err := json.Marshal(p.sim.EffectiveConfig())
	if err != nil {
		return Envelope{}, err
	}
	snap := p.sim.Snapshot()
	stateData, err := json.Marshal(snap)
	if err != nil {
		return Envelope{}, err
	}
	return Envelope{
		Tick:   snap.Tick,
		Config: configData,
		State:  stateData,
		GridW:  p.sim.W,
		GridH:  p.sim.H,
	}, nil
}

func (p *waterPipeRuntime) Restore(s Envelope) error {
	if len(s.Config) > 0 {
		if err := p.ApplyConfig(s.Config); err != nil {
			return err
		}
	}
	if len(s.State) == 0 {
		return nil
	}
	var state sim.WaterPipeSnapshot
	if err := json.Unmarshal(s.State, &state); err != nil {
		return fmt.Errorf("decode water-pipe snapshot: %w", err)
	}
	if s.GridW > 0 && s.GridH > 0 && (p.sim.W != s.GridW || p.sim.H != s.GridH) {
		p.sim.Resize(s.GridW, s.GridH)
	}
	p.sim.RestoreSnapshot(state)
	return nil
}

func (p *waterPipeRuntime) Persisted() (PersistedState, error) {
	configData, err := json.Marshal(p.sim.EffectiveConfig())
	if err != nil {
		return PersistedState{}, err
	}
	stateData, err := json.Marshal(p.sim.SnapshotPersistedState())
	if err != nil {
		return PersistedState{}, err
	}
	return PersistedState{
		Config: configData,
		State:  stateData,
		GridW:  p.sim.W,
		GridH:  p.sim.H,
	}, nil
}

func (p *waterPipeRuntime) RestorePersisted(s PersistedState) error {
	if len(s.Config) > 0 {
		if err := p.ApplyConfig(s.Config); err != nil {
			return err
		}
	}
	if len(s.State) == 0 {
		return nil
	}
	var state sim.WaterPipePersistedState
	if err := json.Unmarshal(s.State, &state); err != nil {
		return fmt.Errorf("decode water-pipe persisted state: %w", err)
	}
	if s.GridW > 0 && s.GridH > 0 && (p.sim.W != s.GridW || p.sim.H != s.GridH) {
		p.sim.Resize(s.GridW, s.GridH)
	}
	p.sim.RestorePersistedState(state)
	return nil
}

func (p *waterPipeRuntime) Trigger(name string) bool { return p.sim.TriggerEvent(name) }

func (p *waterPipeRuntime) Step() { p.sim.Step() }

func (p *waterPipeRuntime) CurrentTick() int { return p.sim.CurrentTick() }

func (p *waterPipeRuntime) DrainLog() []sim.LogEntry { return p.sim.DrainLog() }

func (p *waterPipeRuntime) ApplyConfig(data json.RawMessage) error {
	var cfg sim.WaterPipeConfig
	if len(data) > 0 {
		if err := json.Unmarshal(data, &cfg); err != nil {
			return fmt.Errorf("decode water-pipe config: %w", err)
		}
	}
	p.sim.SetConfig(cfg)
	return nil
}

func (p *waterPipeRuntime) AddEntropy(delta int64) { p.sim.PerturbRNG(delta) }

func (p *waterPipeRuntime) Frame() [][]sim.Pixel { return p.sim.GridCopy() }

func (p *waterPipeRuntime) Resize(width, height int) { p.sim.Resize(width, height) }
