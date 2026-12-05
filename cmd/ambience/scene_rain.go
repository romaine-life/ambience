package main

import (
	"encoding/json"
	"fmt"

	"forgejo.romaine.life/ordos/ambience/sim"
)

func init() {
	registerScenes("rain", sceneHooks{
		NewScene:     generateRainScene,
		NewNearScene: generateRainSceneNear,
		Transition:   &sceneTransition{Ticks: rainSceneTransitionTicks, Interpolate: rainInterpolateConfig},
	})
}

func rainSceneTransitionTicks(durationTicks int) int {
	return durationTicks / 2
}

func rainInterpolateConfig(fromData, toData json.RawMessage, progress float64) (json.RawMessage, error) {
	var from, to sim.Config
	if len(fromData) > 0 {
		if err := json.Unmarshal(fromData, &from); err != nil {
			return nil, fmt.Errorf("decode rain transition from config: %w", err)
		}
	}
	if len(toData) > 0 {
		if err := json.Unmarshal(toData, &to); err != nil {
			return nil, fmt.Errorf("decode rain transition to config: %w", err)
		}
	}
	data, err := json.Marshal(lerpConfig(sim.NormalizeConfig(from), sim.NormalizeConfig(to), progress))
	if err != nil {
		return nil, err
	}
	return data, nil
}
