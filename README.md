# ambience

> A library of [ordos](https://forgejo.romaine.life/ix/ix): ordos is its first consumer,
> and what ordos needs decides a change here. Repositories outside ordos use it too, from
> `forgejo.romaine.life/ix/ambience`; what they need comes second.

ambience's painter: 38 ambient pixel-art effects (rain, the meadow, fireflies, a lighthouse, a
water pipe and the rest), simulated and painted on a thread of their own. The window draws them
as each tab's background (kb ambience-background-per-tmux-window), and text stays readable over
every one. It is a component of the ix world, in C
([ORD-963](https://openproject.home.romaine.life/wp/ORD-963), kb c-world-ambience-port).

The website, ambience.romaine.life (its server, browser client, chart and tofu), moved to
[romaine-life/ambience-site](https://forgejo.romaine.life/romaine-life/ambience-site)
([ORD-964](https://openproject.home.romaine.life/wp/ORD-964)). It keeps its Go copy of the
simulation until it is ported after birth. This repository's Go is in its history up to
`v0.1.197`.

## Using it

A world component builds it in through Ammon, beside ix/base and ix/platform:

```c
#include "ambience.h"

struct ambience_painter *p = nullptr;
struct error err;
if (ambience_painter_start(alloc_heap(), 0, wake_window, &win, &p, &err) != status_ok) {
    // err says why the thread could not start
}
ambience_painter_size(p, width_px, height_px);
ambience_painter_show(p, str_from("rain")); // false for a name no effect has

// on the window's thread, after wake_window:
struct ambience_frame f;
if (ambience_painter_take(p, &f)) {
    // f.width x f.height cells of RGBA8, each drawn as an f.scale x f.scale square
}

ambience_painter_hold(p);   // the tab is unfocused or covered
ambience_painter_resume(p);
ambience_painter_stop(p);
```

`ambience_effect_count` and `ambience_effect_name` list the effects, sorted, for the window to
offer a session. `ambience_effect_exists` checks a name.

What a later port relies on:

- **Its prefix is `ambience_`** (`AMBIENCE_` for macros), in the `prefix` file the house checker
  reads. Each effect's own names have a short prefix of their own (`rn_` for rain, `wp_` for the
  water pipe), since Ammon builds the sources as one unit.
- **The painter keeps the Go's rhythm.** It runs 60 simulation ticks a second and paints 12
  frames a second, and catches up at most a second after a stall. No pixel is brighter than a
  fifth of white's luminance. The art's height is calibrated to the meadow's. An effect shown
  once keeps its simulation for the painter's life, so showing it again resumes it.
- **Held means asleep.** While held, nothing steps and no clock runs. The thread waits until it
  is told something.
- **Frames go into a newest-wins slot.** `ready` is called on the painter's thread each time a
  frame lands. It must only wake the window, which then takes the frame. Frames painted between
  two takes are skipped.
- **One math result everywhere.** Besides the basic operations, the effects use sin, cos, tan,
  pow, exp, hypot, atan2 and fmod. They take musl 1.2.5's, pinned on the world's outside list
  (ix/ix `release/outside.pin`, named in `uses`), built with floating-point contraction off. So a
  seed replays bit for bit on every PC and C runtime. Where the Go converted an out-of-range
  float to an integer, the C reproduces amd64's answer (`0x8000000000000000`) instead of C's
  undefined one.
- **Settings are structs with field tables.** Each effect's settings are a struct, and a table
  of `struct ambience_knob` (`src/ambience_internal.h`) gives each field's name, type, range and
  default. The painter takes the defaults. The website will build its knobs and presets from the
  same table. Each effect's `settle` is the Go's `withDefaults`. A settled struct settles to
  itself, which a test checks for every knob of every effect.
- **Each effect is ported whole,** including the parts only the website uses: snapshot and
  restore, persisted state, entropy, the event log and the lifecycle (intro, running, ending).
  They are in `struct ambience_effect_def`. The wire format is the library's own little-endian
  binary (`src/wire.c`), not the Go's JSON. A restore checks every read and fails with an error
  naming what was cut short.
- **Memory is the caller's allocator's** (kb c-world-memory-model). Each effect's lists grow
  from it. Where the Go grew a list without bound, the C caps it at the most the Go ever held.

## Tests

`test/` has a test for every effect, the painter, the registry, the procedural renderers and the
generator, 299 in all. They port the Go's 43 test files and add snapshot and persisted round
trips for every effect. Each effect also has golden frames: five or more seeds, sizes, settings
and events, each hashed from the frame the Go painted for it. So the C matches the Go bit for
bit, as the Go stood at `v0.1.197`.

```sh
ammon . --name ix/ambience --with ix/base=<checkout> --with ix/platform=<checkout>     --with ix/logline=<checkout> --outside <ix/ix checkout>/release/outside.pin
```

CI runs them on Windows and Linux, under the address and undefined-behaviour sanitizers.
