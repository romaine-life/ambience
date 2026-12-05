package effects

import (
	"encoding/json"
	"fmt"

	"forgejo.romaine.life/ordos/ambience/sim"
)

// SpiderWeb is the spider-web effect's definition.
var SpiderWeb = Definition{
	Type:       "spider-web",
	Schema:     sim.SpiderWebSchema,
	NewRuntime: newSpiderWebRuntime,
}

type spiderWebRuntime struct {
	sim *sim.SpiderWeb
}

func newSpiderWebRuntime(w, h int, seed int64, cfg json.RawMessage) (Runtime, error) {
	var parsed sim.SpiderWebConfig
	if len(cfg) > 0 {
		if err := json.Unmarshal(cfg, &parsed); err != nil {
			return nil, fmt.Errorf("decode spider-web config: %w", err)
		}
	}
	return &spiderWebRuntime{sim: sim.NewSpiderWeb(w, h, seed, parsed)}, nil
}

func (r *spiderWebRuntime) Type() string { return "spider-web" }

func (r *spiderWebRuntime) Schema() sim.EffectSchema { return sim.SpiderWebSchema() }

func (r *spiderWebRuntime) Snapshot() (Envelope, error) {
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

func (r *spiderWebRuntime) Restore(s Envelope) error {
	if len(s.Config) > 0 {
		if err := r.ApplyConfig(s.Config); err != nil {
			return err
		}
	}
	if len(s.State) == 0 {
		return nil
	}
	var state sim.SpiderWebSnapshot
	if err := json.Unmarshal(s.State, &state); err != nil {
		return fmt.Errorf("decode spider-web snapshot: %w", err)
	}
	if s.GridW > 0 && s.GridH > 0 && (r.sim.W != s.GridW || r.sim.H != s.GridH) {
		r.sim.Resize(s.GridW, s.GridH)
	}
	r.sim.RestoreSnapshot(state)
	return nil
}

func (r *spiderWebRuntime) Persisted() (PersistedState, error) {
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

func (r *spiderWebRuntime) RestorePersisted(s PersistedState) error {
	if len(s.Config) > 0 {
		if err := r.ApplyConfig(s.Config); err != nil {
			return err
		}
	}
	if len(s.State) == 0 {
		return nil
	}
	var state sim.SpiderWebPersistedState
	if err := json.Unmarshal(s.State, &state); err != nil {
		return fmt.Errorf("decode spider-web persisted state: %w", err)
	}
	if s.GridW > 0 && s.GridH > 0 && (r.sim.W != s.GridW || r.sim.H != s.GridH) {
		r.sim.Resize(s.GridW, s.GridH)
	}
	r.sim.RestorePersistedState(state)
	return nil
}

func (r *spiderWebRuntime) Trigger(name string) bool { return r.sim.TriggerEvent(name) }

func (r *spiderWebRuntime) Frame() [][]sim.Pixel { return r.sim.GridCopy() }

func (r *spiderWebRuntime) Step() { r.sim.Step() }

func (r *spiderWebRuntime) CurrentTick() int { return r.sim.CurrentTick() }

func (r *spiderWebRuntime) DrainLog() []sim.LogEntry { return r.sim.DrainLog() }

func (r *spiderWebRuntime) ApplyConfig(data json.RawMessage) error {
	var cfg sim.SpiderWebConfig
	if len(data) > 0 {
		if err := json.Unmarshal(data, &cfg); err != nil {
			return fmt.Errorf("decode spider-web config: %w", err)
		}
	}
	r.sim.SetConfig(cfg)
	return nil
}

func (r *spiderWebRuntime) AddEntropy(delta int64) { r.sim.PerturbRNG(delta) }

func (r *spiderWebRuntime) Resize(width, height int) { r.sim.Resize(width, height) }
