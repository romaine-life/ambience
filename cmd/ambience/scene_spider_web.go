package main

import (
	"encoding/json"
	"fmt"
	"math"

	"forgejo.romaine.life/ordos/ambience/rngutil"
	"forgejo.romaine.life/ordos/ambience/sim"
)

func init() {
	registerScenes("spider-web", sceneHooks{
		NewScene:     generateSpiderWebScene,
		NewNearScene: generateSpiderWebSceneNear,
		Transition:   &sceneTransition{Ticks: spiderWebSceneTransitionTicks, Interpolate: spiderWebInterpolateConfig},
	})
}

func spiderWebSceneTransitionTicks(durationTicks int) int {
	if durationTicks <= 0 {
		return 0
	}
	return durationTicks / 10
}

func spiderWebInterpolateConfig(fromData, toData json.RawMessage, progress float64) (json.RawMessage, error) {
	var from, to sim.SpiderWebConfig
	if len(fromData) > 0 {
		if err := json.Unmarshal(fromData, &from); err != nil {
			return nil, fmt.Errorf("decode spider-web transition from config: %w", err)
		}
	}
	if len(toData) > 0 {
		if err := json.Unmarshal(toData, &to); err != nil {
			return nil, fmt.Errorf("decode spider-web transition to config: %w", err)
		}
	}
	data, err := json.Marshal(lerpSpiderWebConfig(sim.NormalizeSpiderWebConfig(from), sim.NormalizeSpiderWebConfig(to), progress))
	if err != nil {
		return nil, err
	}
	return data, nil
}

func generateSpiderWebScene(rng *rngutil.RNG, startedAt int, durationTicks int) Scene {
	palette := rng.Intn(4)
	cfg := sim.SpiderWebConfig{
		Palette:   palette,
		IntroDur:  120,
		EndingDur: 240,
	}
	switch palette {
	case 1:
		cfg.DropletShimmer = 0.70 + rng.Float64()*0.45
		cfg.GlintRate = 0.42 + rng.Float64()*0.42
		cfg.MoveChance = 0.014 + rng.Float64()*0.024
		cfg.WebSway = 0.18 + rng.Float64()*0.42
	case 2:
		cfg.DropletShimmer = 0.82 + rng.Float64()*0.62
		cfg.GlintRate = 0.56 + rng.Float64()*0.58
		cfg.MoveChance = 0.020 + rng.Float64()*0.038
		cfg.WebSway = 0.42 + rng.Float64()*0.62
	case 3:
		cfg.DropletShimmer = 0.34 + rng.Float64()*0.54
		cfg.GlintRate = 0.30 + rng.Float64()*0.48
		cfg.MoveChance = 0.010 + rng.Float64()*0.026
		cfg.WebSway = 0.12 + rng.Float64()*0.36
	default:
		cfg.DropletShimmer = 1.02 + rng.Float64()*0.62
		cfg.GlintRate = 0.76 + rng.Float64()*0.62
		cfg.MoveChance = 0.020 + rng.Float64()*0.034
		cfg.WebSway = 0.32 + rng.Float64()*0.56
	}
	cfg = sim.NormalizeSpiderWebConfig(cfg)
	configData, _ := json.Marshal(cfg)
	if durationTicks <= 0 {
		durationTicks = sceneDurationTicks(rng)
	}
	return Scene{
		Name:          nameForSpiderWebConfig(cfg),
		Config:        configData,
		DurationTicks: durationTicks,
		StartedAtTick: startedAt,
	}
}

func generateSpiderWebSceneNear(rng *rngutil.RNG, startedAt int, durationTicks int, previousConfig json.RawMessage, variation float64) Scene {
	random := generateSpiderWebScene(rng, startedAt, durationTicks)
	var prev, target sim.SpiderWebConfig
	if err := json.Unmarshal(previousConfig, &prev); err != nil {
		return random
	}
	if err := json.Unmarshal(random.Config, &target); err != nil {
		return random
	}
	prev = sim.NormalizeSpiderWebConfig(prev)
	target = sim.NormalizeSpiderWebConfig(target)
	if target.Palette == prev.Palette && rng.Float64() < 0.55 {
		target.Palette = (prev.Palette + 1 + rng.Intn(3)) % 4
	}
	t := math.Max(0.25, clampUnit(variation))
	cfg := lerpSpiderWebConfig(prev, target, t)
	if rng.Float64() < 0.30+0.50*t {
		cfg.Palette = target.Palette
	} else {
		cfg.Palette = prev.Palette
	}
	configData, _ := json.Marshal(cfg)
	return Scene{
		Name:          nameForSpiderWebConfig(cfg),
		Config:        configData,
		DurationTicks: random.DurationTicks,
		StartedAtTick: startedAt,
	}
}

func lerpSpiderWebConfig(a, b sim.SpiderWebConfig, t float64) sim.SpiderWebConfig {
	t = clampUnit(t)
	lf := func(x, y float64) float64 { return x + (y-x)*t }
	li := func(x, y int) int { return x + int(math.Round(float64(y-x)*t)) }
	palette := a.Palette
	if t >= 0.5 {
		palette = b.Palette
	}
	return sim.NormalizeSpiderWebConfig(sim.SpiderWebConfig{
		DropletShimmer: lf(a.DropletShimmer, b.DropletShimmer),
		GlintRate:      lf(a.GlintRate, b.GlintRate),
		MoveChance:     lf(a.MoveChance, b.MoveChance),
		WebSway:        lf(a.WebSway, b.WebSway),
		Palette:        palette,
		IntroDur:       li(a.IntroDur, b.IntroDur),
		EndingDur:      li(a.EndingDur, b.EndingDur),
	})
}

func nameForSpiderWebConfig(cfg sim.SpiderWebConfig) string {
	cfg = sim.NormalizeSpiderWebConfig(cfg)
	base := []string{"dawn-dew", "moonlit-silver", "autumn-gold", "misty"}
	palette := cfg.Palette
	if palette < 0 || palette >= len(base) {
		palette = 0
	}
	switch {
	case cfg.GlintRate >= 1.15:
		return "jeweled-" + base[palette]
	case cfg.WebSway >= 0.95:
		return "breezy-" + base[palette]
	default:
		return base[palette]
	}
}
