package effects

import (
	"encoding/json"
	"fmt"

	"forgejo.romaine.life/ordos/ambience/sim"
)

// Meadow is the meadow effect's definition.
var Meadow = Definition{
	Type:       "meadow",
	Schema:     sim.MeadowSchema,
	NewRuntime: newMeadowRuntime,
	// sim.MeadowArtHeight: its sizes and speeds are art pixels at 216 rows.
	GridHeight: sim.MeadowArtHeight,
}

type meadowRuntime struct {
	sim *sim.Meadow
}

func newMeadowRuntime(w, h int, seed int64, cfg json.RawMessage) (Runtime, error) {
	var parsed sim.MeadowConfig
	if len(cfg) > 0 {
		if err := json.Unmarshal(cfg, &parsed); err != nil {
			return nil, fmt.Errorf("decode meadow config: %w", err)
		}
	}
	return &meadowRuntime{sim: sim.NewMeadow(w, h, seed, parsed)}, nil
}

func (m *meadowRuntime) Type() string { return "meadow" }

func (m *meadowRuntime) Schema() sim.EffectSchema { return sim.MeadowSchema() }

func (m *meadowRuntime) Snapshot() (Envelope, error) {
	configData, err := json.Marshal(m.sim.EffectiveConfig())
	if err != nil {
		return Envelope{}, err
	}
	snap := m.sim.Snapshot()
	stateData, err := json.Marshal(snap)
	if err != nil {
		return Envelope{}, err
	}
	return Envelope{
		Tick:   snap.Tick,
		Config: configData,
		State:  stateData,
		GridW:  m.sim.W,
		GridH:  m.sim.H,
	}, nil
}

func (m *meadowRuntime) Restore(s Envelope) error {
	if len(s.Config) > 0 {
		if err := m.ApplyConfig(s.Config); err != nil {
			return err
		}
	}
	if len(s.State) == 0 {
		return nil
	}
	var state sim.MeadowSnapshot
	if err := json.Unmarshal(s.State, &state); err != nil {
		return fmt.Errorf("decode meadow snapshot: %w", err)
	}
	if s.GridW > 0 && s.GridH > 0 && (m.sim.W != s.GridW || m.sim.H != s.GridH) {
		m.sim.Resize(s.GridW, s.GridH)
	}
	m.sim.RestoreSnapshot(state)
	return nil
}

func (m *meadowRuntime) Persisted() (PersistedState, error) {
	configData, err := json.Marshal(m.sim.EffectiveConfig())
	if err != nil {
		return PersistedState{}, err
	}
	stateData, err := json.Marshal(m.sim.SnapshotPersistedState())
	if err != nil {
		return PersistedState{}, err
	}
	return PersistedState{
		Config: configData,
		State:  stateData,
		GridW:  m.sim.W,
		GridH:  m.sim.H,
	}, nil
}

func (m *meadowRuntime) RestorePersisted(s PersistedState) error {
	if len(s.Config) > 0 {
		if err := m.ApplyConfig(s.Config); err != nil {
			return err
		}
	}
	if len(s.State) == 0 {
		return nil
	}
	var state sim.MeadowPersistedState
	if err := json.Unmarshal(s.State, &state); err != nil {
		return fmt.Errorf("decode meadow persisted state: %w", err)
	}
	if s.GridW > 0 && s.GridH > 0 && (m.sim.W != s.GridW || m.sim.H != s.GridH) {
		m.sim.Resize(s.GridW, s.GridH)
	}
	m.sim.RestorePersistedState(state)
	return nil
}

func (m *meadowRuntime) Trigger(name string) bool { return m.sim.TriggerEvent(name) }

func (m *meadowRuntime) Step() { m.sim.Step() }

func (m *meadowRuntime) CurrentTick() int { return m.sim.CurrentTick() }

func (m *meadowRuntime) DrainLog() []sim.LogEntry { return m.sim.DrainLog() }

func (m *meadowRuntime) ApplyConfig(data json.RawMessage) error {
	var cfg sim.MeadowConfig
	if len(data) > 0 {
		if err := json.Unmarshal(data, &cfg); err != nil {
			return fmt.Errorf("decode meadow config: %w", err)
		}
	}
	m.sim.SetConfig(cfg)
	return nil
}

func (m *meadowRuntime) AddEntropy(delta int64) { m.sim.PerturbRNG(delta) }

func (m *meadowRuntime) Frame() [][]sim.Pixel { return m.sim.GridCopy() }

func (m *meadowRuntime) Resize(width, height int) { m.sim.Resize(width, height) }
