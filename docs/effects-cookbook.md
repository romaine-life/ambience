# Effects cookbook

Pattern for adding a new ambient effect to ambience. The current
canonical example is `burning-trees`.

## Canonical file pattern

Every effect lands as a small, self-contained Go simulation plus the
registry edits needed to expose that simulation to server and browser
clients. Browser rendering is Go/WASM-backed; do not add legacy
`cmd/ambience/web/effects/*.js` files for new effects.

### New files

For a new effect, start with:

```bash
scripts/agent/scaffold-effect.sh <effect-slug>
```

The scaffold writes the three canonical starter files below and refuses
to overwrite existing files. Treat the generated rendering, knobs,
triggers, and tests as a compiling starting point, not as implementation
evidence; replace them with the issue-owned behavior before publishing.

- `sim/<effect>.go` — pure-Go simulation type. Owns the pixel grid,
  the per-tick step, snapshot/restore, and `TriggerEvent`. No I/O.
  Compare to `sim/burning_trees.go`.
- `sim/<effect>_test.go` — schema test plus a couple of behavior
  tests (event flow, snapshot round-trip). Compare to
  `sim/burning_trees_test.go`.
- `effects/<effect>.go` — small runtime adapter declaring the effect's
  `Definition` (`var <Effect> = Definition{...}`). Compare to
  `effects/burning_trees.go`. Scene generation, when the effect has its own,
  is the authority's: `cmd/ambience/scene_<effect>.go` registers it with
  `registerScenes`; without one the server rolls schema-randomized scenes.

### Touchpoint edits

Every new effect must edit each of these:

- `effects/effects.go` — add the definition to `All()`, in order by effect
  name. That one list is the server's registry, the browser WASM bundle's
  supported effects (`AmbienceSim.effects`) and `ambience-paint list`; the
  scaffold prints the line to add but does not edit the list for you. Leave
  `cmd/ambience-wasm/effects_rainonly.go` alone: it is the rain-only
  client bundle that single-effect consumers vendor.
- `cmd/ambience/web/sim.js` — add browser presets only when the effect
  has named presets.

Paint the grid in `GridCopy()`, not in `Step()`. Browsers step the sim at
60 Hz but only ask for a frame when they draw, and they step several ticks
without drawing to close a gap; the authority never draws. Mark the grid
stale in `Step()` (and in anything else that changes what is visible) and
repaint it in `GridCopy()` when stale. A full-screen paint must also fit
the browser's frame budget: WASM runs about 3× slower than native, so keep
`Step()` plus `GridCopy()` well under 5 ms natively at 640×360.

Prefer keeping effect-specific methods such as `Frame()` and `GridCopy()`
next to the effect type or runtime adapter when possible. If an older
effect requires a shared registry file, keep that edit mechanical and
one-line.

That is the full browser path. If you find yourself adding a standalone
JavaScript effect under `cmd/ambience/web/effects/`, editing
`procedural_renderers.go`, or wiring effect-specific scripts into HTML,
you are doing the *legacy* shape. `cmd/ambience/web_contract_test.go`
enforces that browser effects come from the Go/WASM runtime.

## Helpers available

`scripts/agent/scaffold-effect.sh <effect-slug>` creates a compiling
starter simulation, schema test, lifecycle test, and runtime adapter for
the current Go/WASM path. Use it only for new effects whose canonical
files do not exist yet.

The shared helpers live in `sim/rain.go` and `sim/proc_helpers.go`
(despite the names — these are not rain-specific):

- `hslToRGB(h, s, l)` — color conversion
- `clamp01(v)` — value clamping
- `phaseProgress(total, left)` — eased phase progress
- `jitterInt(rng, base, spread)` — randomized int

`rngutil.RNG` is the seeded RNG. `rngutil.New(seed int64)` for
construction; `Uint64`, `Int63`, `Intn`, `Float64` are the methods.

## Schema

Every effect exposes an `EffectSchema` (used by the dev-knob page).
Compare to `sim.BurningTreesSchema()`. Keys are knob names; types
use the standard `KnobType` set in `sim/schema.go`.

## Lifecycle states vs transient events

Every `TriggerEvent` your sim handles is one of two kinds, and the
distinction is load-bearing — get it wrong and the effect looks correct
at a glance but fails verification:

- **Transient event** (e.g. `pulse`, `power-surge`, `ember-burst`):
  fires, peaks, then **decays back to the prior resting state**. The
  world returns to exactly what it was before. Implement as a bounded
  envelope — a timer that expires and leaves no lasting change.

- **Terminal lifecycle state** (e.g. `intro`, `ending`): changes the
  world's **resting state** and *holds it* until another lifecycle
  trigger moves it. `intro` ignites from dark to the normal resting
  look; `ending` resolves to its terminal look — for a portal, "the gate
  goes dark" — **and stays there.** It must not revert to normal
  breathing once the outro animation finishes.

**Invariant: after a terminal lifecycle trigger completes, the resting
frame is its terminal state.** The classic bug is implementing `ending`
as a transient envelope (dim, then snap back to full brightness when the
timer expires) — that reverts the world instead of ending it, and a
verifier inspecting the final frame reports the claimed end state was
not observed. Drive the resting look from a **persisted lifecycle state**
(carried through snapshot/restore so it survives an authority restart),
not only from a soon-to-expire timer.

Wire lifecycle triggers as named events your sim's `TriggerEvent` knows
about. The authority server fires them at scene boundaries; the dev page
exposes manual triggers via `/dev/trigger/<session>/<event>` (see
`docs/dev-endpoints.md`). The implementation declares and classifies each trigger as
transient or terminal and names the terminal resting state — treat that
classification as binding, and verify your terminal states actually hold
(see "Self-checking visual behavior" below).

**Publish the lifecycle contract.** Every effect that registers `intro`
or `ending` triggers MUST surface a `lifecycle` field
(`sim.Lifecycle`: `intro | running | ending | ended`) in the snapshot
state struct its runtime adapter marshals, computed from the effect's
own internals at snapshot time (derived — never restored). If the
`ending` resolves to a held terminal look, also set
`EndingTerminal: true` in the effect's `Schema()`; if the outro resolves
back to steady state, leave it unset and report `running` after the
outro. Verification asserts lifecycle values — never your internal
counter names — and
`cmd/ambience/effects_lifecycle_test.go` enforces the transitions for
every registered effect, so a new effect cannot land without honoring
this. See `sim/lifecycle.go` for semantics and `sim/rain.go`
(`lifecycleLocked`) for the reference implementation.

## Self-checking visual behavior

`go build` and `go test` cannot see pixels, so a visual or temporal
claim ("the gate goes dark", "the surge brightens then fades") is not
proven by a green Go build. Prove it two ways before claiming pass:

1. **Deterministic end-state assertion (Go).** Step the sim through a
   trigger and *past* the outro/envelope expiry, then assert the resting
   state via `GridCopy()` — a terminal `ending` leaves the gate at/below
   its terminal brightness and stays there; a transient event returns to
   baseline. This makes "the world reverted" a failing test.
2. **Visual self-check (localhost).** Build and run your in-progress
   code locally, screenshot it with `scripts/shot.mjs`, and prove
   lifecycle claims with `scripts/agent/selfcheck-effect.sh`. The
   recipe is in `docs/dev-endpoints.md`, "Verification recipe".

## Validation flow

For each new effect, verify by hand before merging:

1. Run `go test ./sim/ -run <Effect>` and `go test ./cmd/ambience/`.
2. Load `/dev/<effect>` on a local server with the session pinned to
   schema defaults, and screenshot it.
3. POST `/dev/trigger/<session>/<event>` for each lifecycle event of
   interest and check the result, using `/dev/observe` (through
   `scripts/agent/selfcheck-effect.sh`) for terminal lifecycle claims.

The step-by-step commands are in `docs/dev-endpoints.md`.
