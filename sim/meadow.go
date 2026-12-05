package sim

import (
	"image/color"
	"sync"

	"forgejo.romaine.life/ordos/ambience/rngutil"
)

// Meadow is at-terminal's dusk meadow (ATT-33) as an ambience effect
// (ATT-43): a dithered sky, drifting clouds, hills with copses, a winding
// path, flower beds, grass swaying in gusts, butterflies, pollen and dark
// foreground grass, painted in code (meadow_paint.go). Its palette keeps every
// pixel under a fifth of white's luminance so light text reads over it.
//
// The scene is a pure function of time, so its state is the tick alone: it
// steps at the world's 60 ticks a second and moves in whole scene frames,
// meadowFPS of them a second by default, as scene.rs did. A grid taller than
// MeadowArtHeight draws each art pixel as a square of cells, scene.rs's
// scale_for, so the meadow keeps its 16-bit proportions on any grid.
type Meadow struct {
	mu sync.Mutex

	W, H int
	Grid [][]Pixel

	rng  *rngutil.RNG
	cfg  MeadowConfig
	tick int
	log  []LogEntry

	art        []uint8
	paintedAt  int64 // scene frame the grid shows; -1 when it must repaint
	paintedCfg MeadowConfig
}

// MeadowConfig tunes the meadow. The zero value is scene.rs's meadow.
type MeadowConfig struct {
	// FPS is how many scene frames a second the meadow moves in: slow, as a
	// 16-bit game's idle scenery moved.
	FPS int `json:"fps"`
	// Speed scales the scene's clock: clouds, gusts, butterflies and pollen.
	Speed float64 `json:"speed"`
}

func (c MeadowConfig) withDefaults() MeadowConfig {
	if c.FPS <= 0 {
		c.FPS = meadowFPS
	}
	if c.FPS > 60 {
		c.FPS = 60
	}
	if c.Speed <= 0 {
		c.Speed = 1
	}
	return c
}

// MeadowSnapshot is the server/client wire state for the meadow.
type MeadowSnapshot struct {
	Tick      int       `json:"tick"`
	Lifecycle Lifecycle `json:"lifecycle"`
	RNGState  uint64    `json:"rngState,omitempty"`
}

// MeadowPersistedState is the restart-safe state for the meadow.
type MeadowPersistedState struct {
	Tick     int    `json:"tick"`
	RNGState uint64 `json:"rngState"`
}

// MeadowSchema describes the meadow's knobs.
func MeadowSchema() EffectSchema {
	return EffectSchema{
		Name: "meadow",
		Knobs: []Knob{
			{Key: "fps", Label: "frame rate", Slot: SlotLever, Group: "motion", Type: KnobInt, Min: 4, Max: 15, Step: 1, Default: meadowFPS,
				Description: "Scene frames a second: the meadow moves in steps, as a 16-bit game's idle scenery did."},
			{Key: "speed", Label: "speed", Slot: SlotLever, Group: "motion", Type: KnobFloat, Min: 0.5, Max: 2, Step: 0.05, Default: 1,
				Description: "How fast the meadow's clock runs: clouds, gusts through the grass, butterflies and pollen."},
		},
	}
}

func NewMeadow(w, h int, seed int64, cfg MeadowConfig) *Meadow {
	m := &Meadow{
		rng:       rngutil.New(seed),
		cfg:       cfg.withDefaults(),
		paintedAt: -1,
	}
	m.Resize(w, h)
	return m
}

func (m *Meadow) Resize(w, h int) {
	m.mu.Lock()
	defer m.mu.Unlock()
	w, h = max(w, 1), max(h, 1)
	if w == m.W && h == m.H && m.Grid != nil {
		return
	}
	m.W, m.H = w, h
	m.Grid = make([][]Pixel, h)
	for y := range m.Grid {
		m.Grid[y] = make([]Pixel, w)
	}
	m.paintedAt = -1
}

func (m *Meadow) EffectiveConfig() MeadowConfig {
	m.mu.Lock()
	defer m.mu.Unlock()
	return m.cfg
}

func (m *Meadow) SetConfig(cfg MeadowConfig) {
	m.mu.Lock()
	defer m.mu.Unlock()
	m.cfg = cfg.withDefaults()
}

func (m *Meadow) Snapshot() MeadowSnapshot {
	m.mu.Lock()
	defer m.mu.Unlock()
	return MeadowSnapshot{Tick: m.tick, Lifecycle: LifecycleRunning, RNGState: m.rng.State()}
}

func (m *Meadow) RestoreSnapshot(snap MeadowSnapshot) {
	m.mu.Lock()
	defer m.mu.Unlock()
	m.tick = snap.Tick
	if snap.RNGState != 0 {
		m.rng.SetState(snap.RNGState)
	}
}

func (m *Meadow) SnapshotPersistedState() MeadowPersistedState {
	m.mu.Lock()
	defer m.mu.Unlock()
	return MeadowPersistedState{Tick: m.tick, RNGState: m.rng.State()}
}

func (m *Meadow) RestorePersistedState(state MeadowPersistedState) {
	m.mu.Lock()
	defer m.mu.Unlock()
	m.tick = state.Tick
	if state.RNGState != 0 {
		m.rng.SetState(state.RNGState)
	}
}

func (m *Meadow) CurrentTick() int {
	m.mu.Lock()
	defer m.mu.Unlock()
	return m.tick
}

// PerturbRNG folds entropy in. The meadow draws nothing from its RNG (the
// scene is a function of time); the RNG is carried so snapshots and replays
// work as every effect's do.
func (m *Meadow) PerturbRNG(delta int64) {
	m.mu.Lock()
	defer m.mu.Unlock()
	m.rng.Mix(delta)
}

func (m *Meadow) DrainLog() []LogEntry {
	m.mu.Lock()
	defer m.mu.Unlock()
	out := m.log
	m.log = nil
	return out
}

// TriggerEvent: the meadow has no events; it is the same quiet evening
// throughout.
func (m *Meadow) TriggerEvent(string) bool { return false }

func (m *Meadow) Step() {
	m.mu.Lock()
	defer m.mu.Unlock()
	m.tick++
}

// GridCopy paints the scene frame the tick falls in, if the grid doesn't
// already show it, and returns a copy.
func (m *Meadow) GridCopy() [][]Pixel {
	m.mu.Lock()
	defer m.mu.Unlock()
	frame := int64(m.tick) * int64(m.cfg.FPS) / 60
	if frame != m.paintedAt || m.cfg != m.paintedCfg {
		m.paintLocked(frame)
	}
	return copyPixelGrid(m.Grid)
}

func (m *Meadow) paintLocked(frame int64) {
	scale := meadowScaleFor(m.H)
	aw, ah := (m.W+scale-1)/scale, (m.H+scale-1)/scale
	if need := aw * ah * 4; cap(m.art) < need {
		m.art = make([]uint8, need)
	} else {
		m.art = m.art[:need]
	}
	t := float32(frame) / float32(m.cfg.FPS)
	if m.cfg.Speed != 1 {
		t *= float32(m.cfg.Speed)
	}
	paintMeadow(uint64(frame), t, aw, ah, m.art)
	for y := 0; y < m.H; y++ {
		row := m.Grid[y]
		src := m.art[(y/scale)*aw*4:]
		for x := range row {
			i := (x / scale) * 4
			row[x] = Pixel{Filled: true, C: color.RGBA{R: src[i], G: src[i+1], B: src[i+2], A: 0xff}}
		}
	}
	m.paintedAt = frame
	m.paintedCfg = m.cfg
}
