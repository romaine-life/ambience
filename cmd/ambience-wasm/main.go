//go:build js && wasm

package main

import (
	"encoding/json"
	"fmt"
	"syscall/js"

	"forgejo.romaine.life/ordos/ambience/effects"
	"forgejo.romaine.life/ordos/ambience/sim"
)

type runtime struct {
	kind   string
	effect effects.Runtime
	// w and h are the bounds of the last frame() grid, so width() and height()
	// don't render a whole frame just to measure it. sized is false until a
	// frame has been rendered since the last restore.
	w, h  int
	sized bool
}

type effectEnvelope struct {
	Tick   int             `json:"tick"`
	Config json.RawMessage `json:"config"`
	State  json.RawMessage `json:"state"`
	Seed   int64           `json:"seed"`
	GridW  int             `json:"gridW"`
	GridH  int             `json:"gridH"`
}

var (
	nextID   = 1
	runtimes = map[int]*runtime{}
	registry = effects.Registry(definitions())
)

func main() {
	js.Global().Set("ambienceWasm", map[string]any{
		"supportedEffects": js.FuncOf(supportedEffects),
		"newRuntime":       js.FuncOf(newRuntime),
		"destroy":          js.FuncOf(destroy),
		"setConfig":        js.FuncOf(setConfig),
		"restoreSnapshot":  js.FuncOf(restoreSnapshot),
		"triggerEvent":     js.FuncOf(triggerEvent),
		"step":             js.FuncOf(step),
		"tick":             js.FuncOf(tick),
		"width":            js.FuncOf(width),
		"height":           js.FuncOf(height),
		"frame":            js.FuncOf(frame),
		"overlayFrame":     js.FuncOf(overlayFrame),
	})
	select {}
}

func supportedEffects(js.Value, []js.Value) any {
	defs := definitions()
	names := make([]any, 0, len(defs))
	for _, def := range defs {
		names = append(names, def.Type)
	}
	return js.ValueOf(names)
}

func makeRuntime(kind string, w, h int, seed int64, cfg json.RawMessage) (*runtime, error) {
	def, ok := registry[kind]
	if !ok {
		return nil, fmt.Errorf("unsupported effect %q", kind)
	}
	effect, err := def.NewRuntime(w, h, seed, cfg)
	if err != nil {
		return nil, err
	}
	return &runtime{kind: kind, effect: effect}, nil
}

func newRuntime(_ js.Value, args []js.Value) any {
	if len(args) < 3 {
		return fail("usage: newRuntime(kind, w, h, seed?, configJSON?)")
	}
	kind := args[0].String()
	w := args[1].Int()
	h := args[2].Int()
	seed := int64(1)
	if len(args) > 3 {
		seed = jsInt64(args[3])
		if seed == 0 {
			seed = 1
		}
	}
	configJSON := json.RawMessage("{}")
	if len(args) > 4 && args[4].Type() == js.TypeString {
		configJSON = json.RawMessage(args[4].String())
	}
	rt, err := makeRuntime(kind, w, h, seed, configJSON)
	if err != nil {
		return fail(err.Error())
	}
	id := nextID
	nextID++
	runtimes[id] = rt
	return id
}

// restore applies a snapshot envelope: its config, then its grid size, then
// its state, in that order whatever the effect.
func (rt *runtime) restore(env effectEnvelope) error {
	if len(env.Config) > 0 {
		if err := rt.effect.ApplyConfig(env.Config); err != nil {
			return err
		}
	}
	if env.GridW > 0 && env.GridH > 0 {
		rt.effect.Resize(env.GridW, env.GridH)
	}
	if len(env.State) == 0 {
		return nil
	}
	return rt.effect.Restore(effects.Envelope{State: env.State, GridW: env.GridW, GridH: env.GridH})
}

func destroy(_ js.Value, args []js.Value) any {
	if len(args) > 0 && args[0].Type() == js.TypeNumber {
		delete(runtimes, args[0].Int())
	}
	return true
}

func setConfig(_ js.Value, args []js.Value) any {
	rt := lookup(args)
	if rt == nil {
		return false
	}
	if len(args) < 2 || args[1].Type() != js.TypeString {
		return fail("setConfig requires config JSON")
	}
	if err := rt.effect.ApplyConfig(json.RawMessage(args[1].String())); err != nil {
		return fail(err.Error())
	}
	return true
}

func restoreSnapshot(_ js.Value, args []js.Value) any {
	rt := lookup(args)
	if rt == nil {
		return false
	}
	if len(args) < 2 || args[1].Type() != js.TypeString {
		return fail("restoreSnapshot requires snapshot JSON")
	}
	var env effectEnvelope
	if err := json.Unmarshal([]byte(args[1].String()), &env); err != nil {
		return fail(fmt.Sprintf("decode snapshot envelope: %v", err))
	}
	if err := rt.restore(env); err != nil {
		return fail(err.Error())
	}
	rt.sized = false
	return true
}

func triggerEvent(_ js.Value, args []js.Value) any {
	rt := lookup(args)
	if rt == nil || len(args) < 2 {
		return false
	}
	return rt.effect.Trigger(args[1].String())
}

func step(_ js.Value, args []js.Value) any {
	rt := lookup(args)
	if rt == nil {
		return false
	}
	steps := 1
	if len(args) > 1 && args[1].Type() == js.TypeNumber {
		steps = max(1, args[1].Int())
	}
	for range steps {
		rt.effect.Step()
	}
	return true
}

func tick(_ js.Value, args []js.Value) any {
	rt := lookup(args)
	if rt == nil {
		return 0
	}
	return rt.effect.CurrentTick()
}

func width(_ js.Value, args []js.Value) any {
	rt := lookup(args)
	if rt == nil {
		return 0
	}
	rt.measure()
	return rt.w
}

func height(_ js.Value, args []js.Value) any {
	rt := lookup(args)
	if rt == nil {
		return 0
	}
	rt.measure()
	return rt.h
}

func (rt *runtime) measure() {
	if !rt.sized {
		rt.h, rt.w = gridBounds(rt.effect.Frame())
		rt.sized = true
	}
}

func frame(_ js.Value, args []js.Value) any {
	rt := lookup(args)
	if rt == nil {
		return js.Global().Get("Uint8ClampedArray").New(0)
	}
	grid := rt.effect.Frame()
	rt.h, rt.w = gridBounds(grid)
	rt.sized = true
	buf := flattenGrid(grid)
	out := js.Global().Get("Uint8ClampedArray").New(len(buf))
	js.CopyBytesToJS(out, buf)
	return out
}

func overlayFrame(_ js.Value, args []js.Value) any {
	rt := lookup(args)
	if rt == nil {
		return js.Global().Get("Uint8ClampedArray").New(0)
	}
	oe, ok := rt.effect.(effects.Overlayer)
	if !ok {
		return js.Global().Get("Uint8ClampedArray").New(0)
	}
	buf := flattenGrid(oe.OverlayFrame())
	out := js.Global().Get("Uint8ClampedArray").New(len(buf))
	js.CopyBytesToJS(out, buf)
	return out
}

func flattenGrid(grid [][]sim.Pixel) []byte {
	h, w := gridBounds(grid)
	buf := make([]byte, h*w*3)
	for y, row := range grid {
		for x, p := range row {
			if !p.Filled {
				continue
			}
			i := (y*w + x) * 3
			buf[i] = p.C.R
			buf[i+1] = p.C.G
			buf[i+2] = p.C.B
		}
	}
	return buf
}

func gridBounds(grid [][]sim.Pixel) (int, int) {
	w := 0
	for _, row := range grid {
		if len(row) > w {
			w = len(row)
		}
	}
	return len(grid), w
}

func lookup(args []js.Value) *runtime {
	if len(args) == 0 || args[0].Type() != js.TypeNumber {
		return nil
	}
	return runtimes[args[0].Int()]
}

func jsInt64(v js.Value) int64 {
	switch v.Type() {
	case js.TypeString:
		var out int64
		if err := json.Unmarshal([]byte(v.String()), &out); err == nil {
			return out
		}
		return 0
	case js.TypeNumber:
		return int64(v.Float())
	default:
		return 0
	}
}

func fail(message string) any {
	js.Global().Get("console").Call("error", "ambience wasm:", message)
	return -1
}
