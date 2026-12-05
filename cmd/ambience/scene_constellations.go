package main

import (
	"encoding/json"
	"fmt"

	"forgejo.romaine.life/ordos/ambience/rngutil"
	"forgejo.romaine.life/ordos/ambience/sim"
)

func init() {
	registerScenes("constellations", sceneHooks{
		NewScene:     generateConstellationsScene,
		NewNearScene: generateConstellationsSceneNear,
	})
}

func generateConstellationsScene(rng *rngutil.RNG, startedAt int, durationTicks int) Scene {
	cfg := randomConstellationsConfig(rng, rng.Intn(len(constellationSceneNames)))
	configData, _ := json.Marshal(cfg)
	if durationTicks <= 0 {
		durationTicks = sceneDurationTicks(rng)
	}
	return Scene{
		Name:          nameForConstellationsConfig(cfg),
		Config:        configData,
		DurationTicks: durationTicks,
		StartedAtTick: startedAt,
	}
}

func generateConstellationsSceneNear(rng *rngutil.RNG, startedAt int, durationTicks int, previousConfig json.RawMessage, variation float64) Scene {
	random := generateConstellationsScene(rng, startedAt, durationTicks)
	var prev, target sim.ConstellationsConfig
	if err := json.Unmarshal(previousConfig, &prev); err != nil {
		return random
	}
	if err := json.Unmarshal(random.Config, &target); err != nil {
		return random
	}
	prev = sim.NormalizeConstellationsConfig(prev)
	target = sim.NormalizeConstellationsConfig(target)
	t := clampUnit(variation)
	cfg := sim.ConstellationsConfig{
		Twinkle:       lerpConstellationsFloat(prev.Twinkle, target.Twinkle, t),
		StarRate:      lerpConstellationsFloat(prev.StarRate, target.StarRate, t),
		DrawChance:    lerpConstellationsFloat(prev.DrawChance, target.DrawChance, t),
		FigureShimmer: lerpConstellationsFloat(prev.FigureShimmer, target.FigureShimmer, t),
		FigureSet:     nextConstellationsFigureSet(rng, prev.FigureSet),
	}
	cfg = sim.NormalizeConstellationsConfig(cfg)
	configData, _ := json.Marshal(cfg)
	return Scene{
		Name:          nameForConstellationsConfig(cfg),
		Config:        configData,
		DurationTicks: random.DurationTicks,
		StartedAtTick: startedAt,
	}
}

func randomConstellationsConfig(rng *rngutil.RNG, figureSet int) sim.ConstellationsConfig {
	return sim.ConstellationsConfig{
		Twinkle:       0.3 + rng.Float64()*0.65,
		StarRate:      0.32 + rng.Float64()*0.56,
		DrawChance:    0.00035 + rng.Float64()*0.00055,
		FigureShimmer: 0.35 + rng.Float64()*0.8,
		FigureSet:     figureSet,
	}
}

func nextConstellationsFigureSet(rng *rngutil.RNG, previous int) int {
	if len(constellationSceneNames) <= 1 {
		return 0
	}
	previous = sim.NormalizeConstellationsConfig(sim.ConstellationsConfig{FigureSet: previous}).FigureSet
	next := rng.Intn(len(constellationSceneNames) - 1)
	if next >= previous {
		next++
	}
	return next
}

func lerpConstellationsFloat(a, b, t float64) float64 {
	return a + (b-a)*t
}

func nameForConstellationsConfig(cfg sim.ConstellationsConfig) string {
	cfg = sim.NormalizeConstellationsConfig(cfg)
	set := cfg.FigureSet
	if set < 0 || set >= len(constellationSceneNames) {
		set = 0
	}
	pace := "slow"
	if cfg.DrawChance > 0.0007 {
		pace = "forming"
	} else if cfg.DrawChance < 0.00045 {
		pace = "quiet"
	}
	return fmt.Sprintf("%s-%s", constellationSceneNames[set], pace)
}

var constellationSceneNames = []string{
	"zodiac",
	"northern-winter",
	"summer-triangle",
	"mythic",
}
