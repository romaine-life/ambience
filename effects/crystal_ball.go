package effects

import (
	"encoding/json"
	"fmt"

	"forgejo.romaine.life/ordos/ambience/sim"
)

// CrystalBall is the crystal-ball effect's definition.
var CrystalBall = Definition{
	Type:       "crystal-ball",
	Schema:     sim.CrystalBallSchema,
	NewRuntime: newCrystalBallRuntime,
}

type crystalBallRuntime struct {
	sim *sim.CrystalBall
}

func newCrystalBallRuntime(w, h int, seed int64, cfg json.RawMessage) (Runtime, error) {
	var parsed sim.CrystalBallConfig
	if len(cfg) > 0 {
		if err := json.Unmarshal(cfg, &parsed); err != nil {
			return nil, fmt.Errorf("decode crystal-ball config: %w", err)
		}
	}
	return &crystalBallRuntime{sim: sim.NewCrystalBall(w, h, seed, parsed)}, nil
}

func (r *crystalBallRuntime) Type() string { return "crystal-ball" }

func (r *crystalBallRuntime) Schema() sim.EffectSchema { return sim.CrystalBallSchema() }

func (r *crystalBallRuntime) Snapshot() (Envelope, error) {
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

func (r *crystalBallRuntime) Restore(s Envelope) error {
	if len(s.Config) > 0 {
		if err := r.ApplyConfig(s.Config); err != nil {
			return err
		}
	}
	if len(s.State) == 0 {
		return nil
	}
	var state sim.CrystalBallSnapshot
	if err := json.Unmarshal(s.State, &state); err != nil {
		return fmt.Errorf("decode crystal-ball snapshot: %w", err)
	}
	if s.GridW > 0 && s.GridH > 0 && (r.sim.W != s.GridW || r.sim.H != s.GridH) {
		r.sim.Resize(s.GridW, s.GridH)
	}
	r.sim.RestoreSnapshot(state)
	return nil
}

func (r *crystalBallRuntime) Persisted() (PersistedState, error) {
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

func (r *crystalBallRuntime) RestorePersisted(s PersistedState) error {
	if len(s.Config) > 0 {
		if err := r.ApplyConfig(s.Config); err != nil {
			return err
		}
	}
	if len(s.State) == 0 {
		return nil
	}
	var state sim.CrystalBallPersistedState
	if err := json.Unmarshal(s.State, &state); err != nil {
		return fmt.Errorf("decode crystal-ball persisted state: %w", err)
	}
	if s.GridW > 0 && s.GridH > 0 && (r.sim.W != s.GridW || r.sim.H != s.GridH) {
		r.sim.Resize(s.GridW, s.GridH)
	}
	r.sim.RestorePersistedState(state)
	return nil
}

func (r *crystalBallRuntime) Trigger(name string) bool { return r.sim.TriggerEvent(name) }

func (r *crystalBallRuntime) Frame() [][]sim.Pixel { return r.sim.GridCopy() }

func (r *crystalBallRuntime) Step() { r.sim.Step() }

func (r *crystalBallRuntime) CurrentTick() int { return r.sim.CurrentTick() }

func (r *crystalBallRuntime) DrainLog() []sim.LogEntry { return r.sim.DrainLog() }

func (r *crystalBallRuntime) ApplyConfig(data json.RawMessage) error {
	var cfg sim.CrystalBallConfig
	if len(data) > 0 {
		if err := json.Unmarshal(data, &cfg); err != nil {
			return fmt.Errorf("decode crystal-ball config: %w", err)
		}
	}
	r.sim.SetConfig(cfg)
	return nil
}

func (r *crystalBallRuntime) AddEntropy(delta int64) { r.sim.PerturbRNG(delta) }

func (r *crystalBallRuntime) Resize(width, height int) { r.sim.Resize(width, height) }
