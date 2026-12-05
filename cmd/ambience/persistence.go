package main

import (
	"context"
	"encoding/json"
	"fmt"
	"os"
	"time"

	"forgejo.romaine.life/ordos/ambience/rngutil"
	"forgejo.romaine.life/ordos/ambience/sim"
)

const defaultPersistInterval = 30 * time.Second

type persistenceStore interface {
	Load(context.Context) (*persistedAtmosphere, error)
	Save(context.Context, persistedAtmosphere) error
}

type persistedTransition struct {
	From  json.RawMessage `json:"from,omitempty"`
	To    json.RawMessage `json:"to,omitempty"`
	Start int             `json:"start"`
	Dur   int             `json:"dur"`
}

type persistedAtmosphere struct {
	Version       int                  `json:"version"`
	SavedAt       time.Time            `json:"savedAt"`
	Type          string               `json:"type"`
	Seed          int64                `json:"seed"`
	SceneRNGState uint64               `json:"sceneRngState"`
	Config        json.RawMessage      `json:"config,omitempty"`
	Effect        persistedEffectState `json:"effect"`
	CommandSeq    int64                `json:"commandSeq"`
	CurrentScene  Scene                `json:"currentScene"`
	NextScene     Scene                `json:"nextScene"`
	ScenePolicy   scenePolicy          `json:"scenePolicy"`
	EntropyBytes  int64                `json:"entropyBytes"`
	Transition    persistedTransition  `json:"transition"`
	// RotationStartTick is the tick on the active effect runtime at which
	// the current effect became current — preserved across restarts so
	// rotation cadence isn't reset by a pod restart. Old persisted blobs
	// without this field are detected during restore and anchored to the
	// restored effect's current tick, preserving the running effect instead
	// of immediately rotating away from it.
	RotationStartTick *int `json:"rotationStartTick,omitempty"`
	// TickBase is the world tick at the effect runtime's tick 0. Blobs saved
	// before the world tick existed restore as 0: the world tick then equals
	// the effect tick until the next rotation, which is what clients saw.
	TickBase int `json:"tickBase"`
}

func newPersistenceStoreFromEnv() (persistenceStore, time.Duration, error) {
	store, err := newCosmosStoreFromEnv()
	if err != nil {
		return nil, 0, err
	}
	if store == nil {
		return nil, 0, nil
	}
	interval := defaultPersistInterval
	if raw := os.Getenv("AMBIENCE_COSMOS_INTERVAL"); raw != "" {
		d, err := time.ParseDuration(raw)
		if err != nil {
			return nil, 0, fmt.Errorf("parse AMBIENCE_COSMOS_INTERVAL: %w", err)
		}
		if d <= 0 {
			return nil, 0, fmt.Errorf("AMBIENCE_COSMOS_INTERVAL must be > 0")
		}
		interval = d
	}
	return store, interval, nil
}

func persistLoop(ctx context.Context, interval time.Duration, store persistenceStore, a *atmosphere) {
	t := time.NewTicker(interval)
	defer t.Stop()

	for {
		select {
		case <-ctx.Done():
			savePersistedState(context.Background(), store, a)
			return
		case <-t.C:
			savePersistedState(ctx, store, a)
		}
	}
}

func savePersistedState(ctx context.Context, store persistenceStore, a *atmosphere) {
	if store == nil {
		return
	}
	if err := store.Save(ctx, a.persistedState()); err != nil {
		stdout.Warn("persisting the shared atmosphere failed", "error", errText(err))
	}
}

// clearRainGust returns a rain config JSON with gust_p forced to 0. Gusts are
// disabled for every world (see generateRainScene); this scrubs a leftover gust
// chance from a snapshot persisted before that change so a restored world is
// gust-free immediately rather than until its next scene rotation. It edits only
// the gust_p key (so every other field is preserved byte-for-byte) and returns
// the input unchanged when gust_p is absent, already zero, or unparseable.
func clearRainGust(data json.RawMessage) json.RawMessage {
	if len(data) == 0 {
		return data
	}
	var m map[string]json.RawMessage
	if err := json.Unmarshal(data, &m); err != nil {
		return data
	}
	raw, ok := m["gust_p"]
	if !ok || string(raw) == "0" {
		return data
	}
	m["gust_p"] = json.RawMessage("0")
	out, err := json.Marshal(m)
	if err != nil {
		return data
	}
	return out
}

func restoreSharedAtmosphere(ctx context.Context, store persistenceStore) *atmosphere {
	return restoreSharedAtmosphereWithPolicy(ctx, store, rotationPolicy{})
}

func restoreSharedAtmosphereWithPolicy(ctx context.Context, store persistenceStore, policy rotationPolicy) *atmosphere {
	fresh := newAtmosphere(sim.Config{})
	if store == nil {
		return fresh
	}

	state, err := store.Load(ctx)
	if err != nil {
		stdout.Warn("restoring the shared atmosphere failed; starting fresh", "error", errText(err))
		return fresh
	}
	if state == nil {
		stdout.Info("shared atmosphere persistence enabled, no prior snapshot found")
		return fresh
	}

	if state.Effect.GridW <= 0 {
		state.Effect.GridW = gridW
	}
	if state.Effect.GridH <= 0 {
		state.Effect.GridH = gridH
	}

	// Gusts are off for every world now (generateRainScene). A snapshot persisted
	// before that change can still carry a nonzero gust_p, which would let the
	// restored default world gust until its next scene rotation. Scrub it from
	// every restored rain config so gusts are off the instant the authority
	// resumes, not hours later.
	if state.Type == "rain" {
		state.Config = clearRainGust(state.Config)
		state.Effect.Config = clearRainGust(state.Effect.Config)
		state.CurrentScene.Config = clearRainGust(state.CurrentScene.Config)
		state.NextScene.Config = clearRainGust(state.NextScene.Config)
		state.Transition.From = clearRainGust(state.Transition.From)
		state.Transition.To = clearRainGust(state.Transition.To)
	}

	sceneRNGState := state.SceneRNGState
	if sceneRNGState == 0 {
		sceneRNGState = uint64(state.Seed ^ 0x6d0f27bd0b5a3c11)
	}

	rt, err := newEffectRuntime(state.Type, state.Effect.GridW, state.Effect.GridH, state.Seed, state.Effect.Config)
	if err != nil {
		stdout.Warn("restoring the shared atmosphere failed; starting fresh", "error", errText(err))
		return fresh
	}

	a := &atmosphere{
		effect:      rt,
		cfg:         cloneRaw(state.Config),
		seed:        state.Seed,
		sceneRNG:    rngutil.NewFromState(sceneRNGState),
		commandSeq:  state.CommandSeq,
		current:     state.CurrentScene,
		next:        state.NextScene,
		scenePolicy: state.ScenePolicy.normalized(),
		listeners:   make(map[chan Command]struct{}),
		lastSeen:    time.Now(),
	}
	if len(a.cfg) == 0 {
		a.cfg = cloneRaw(state.Effect.Config)
	}
	a.normalizeRestoredSceneLabels(state.Type)
	a.normalizeRestoredSceneConfigs(state.Type)
	if err := a.effect.RestorePersisted(state.Effect); err != nil {
		stdout.Warn("restoring the effect state failed; starting fresh", "effect", state.Type, "error", errText(err))
		return fresh
	}
	a.entropyBytes = state.EntropyBytes
	a.tickBase = state.TickBase
	a.transitionFrom = cloneRaw(state.Transition.From)
	a.transitionTo = cloneRaw(state.Transition.To)
	a.transitionStart = state.Transition.Start
	a.transitionDur = state.Transition.Dur
	if state.RotationStartTick != nil {
		a.rotationStartTick = *state.RotationStartTick
	} else if policy.Enabled {
		a.rotationStartTick = a.effect.CurrentTick()
	}
	if a.transitionDur > 0 {
		a.cfg = cloneRaw(state.Transition.From)
	}

	stdout.Info("restored the shared atmosphere", "saved_at", state.SavedAt.Format(time.RFC3339), "tick", a.effect.CurrentTick())
	return a
}

func (a *atmosphere) normalizeRestoredSceneLabels(effectType string) {
	currentDur := a.current.DurationTicks
	if currentDur <= 0 {
		currentDur = defaultRotationCadenceTicks
	}
	if a.current.Name == "" || a.current.Name == effectType {
		a.current = generateEffectScene(effectType, a.sceneRNG, a.current.StartedAtTick, currentDur)
	} else {
		a.current.DurationTicks = currentDur
	}

	nextDur := a.next.DurationTicks
	if nextDur <= 0 {
		nextDur = currentDur
	}
	if a.next.Name == "" || a.next.Name == effectType {
		a.next = generateEffectScene(effectType, a.sceneRNG, a.next.StartedAtTick, nextDur)
	} else {
		a.next.DurationTicks = nextDur
	}
}

func (a *atmosphere) normalizeRestoredSceneConfigs(effectType string) {
	if len(a.current.Config) == 0 {
		if len(a.cfg) > 0 {
			a.current.Config = cloneRaw(a.cfg)
		}
	}
	if len(a.next.Config) == 0 {
		a.next = generateEffectScene(effectType, a.sceneRNG, a.next.StartedAtTick, a.next.DurationTicks)
	}
}

func (a *atmosphere) persistedState() persistedAtmosphere {
	a.mu.Lock()
	seed := a.seed
	sceneRNGState := a.sceneRNG.State()
	current := a.current
	next := a.next
	scenePolicy := a.scenePolicy
	entropyBytes := a.entropyBytes
	commandSeq := a.commandSeq
	transition := persistedTransition{
		From:  cloneRaw(a.transitionFrom),
		To:    cloneRaw(a.transitionTo),
		Start: a.transitionStart,
		Dur:   a.transitionDur,
	}
	rotationStartTick := a.rotationStartTick
	rotationStartTickPtr := &rotationStartTick
	tickBase := a.tickBase
	a.mu.Unlock()

	effectState, err := a.effect.Persisted()
	if err != nil {
		stdout.Warn("snapshotting the effect state failed", "effect", a.effect.Type(), "error", errText(err))
		effectState = persistedEffectState{}
	}
	return persistedAtmosphere{
		Version:           1,
		SavedAt:           time.Now().UTC(),
		Type:              a.effect.Type(),
		Seed:              seed,
		SceneRNGState:     sceneRNGState,
		Config:            cloneRaw(a.cfg),
		Effect:            effectState,
		CommandSeq:        commandSeq,
		CurrentScene:      current,
		NextScene:         next,
		ScenePolicy:       scenePolicy,
		EntropyBytes:      entropyBytes,
		Transition:        transition,
		RotationStartTick: rotationStartTickPtr,
		TickBase:          tickBase,
	}
}
