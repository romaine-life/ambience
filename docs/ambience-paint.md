# ambience-paint

`cmd/ambience-paint` runs ambience's effects locally and writes their frames to
stdout, for at-terminal to draw as each tab's background (ATT-43). It talks to
no server: every effect is a local sim from the shared registry
(`effects.All`), not the shared world. at-terminal starts it directly as a
child process, with no shell.

## Commands

`ambience-paint list` prints every effect's name, one per line, and exits.
`ambience-paint version` prints the release the build is (`unreleased` for a build of a checkout), and exits.

`ambience-paint [-fps 12] [-seed N]` paints, driven by line commands on stdin:

| Command | What it does |
| --- | --- |
| `size <W> <H>` | The window is `W` x `H` screen pixels. The shown effect is fitted to it and a frame is written at once, even while held (it still doesn't move). |
| `show <effect>` | Show that effect and animate it, writing its frame at once. Its sim is created the first time it is shown and kept: showing it again resumes where it stood, with no restart and no replayed intro. A fresh-join effect (rain) starts from its intro when first created, as a browser joining it does. |
| `hold` | Stop stepping and writing. The last frame stands; with no timer running, the process costs nothing until the next command. `show` resumes. |

The first frame after `size` or `show` comes as soon as the command is read.
Only the shown effect steps; every other effect created so far is frozen. A
`show` before any `size` waits for the size. A bad line is reported on stderr
and ignored. stdin's end exits cleanly.

While an effect is shown and not held, its sim steps at its own 60 ticks a
second and a frame is written `-fps` times a second (12 by default). A stall
steps at most one second's ticks on the next frame rather than replaying the
whole gap.

`-seed` seeds every effect's sim (each effect mixes in its name); 0, the
default, takes a fresh one each run.

## Frames

stdout carries frames and nothing else. Each frame is a 16-byte header, then
its pixels:

| Bytes | Field |
| --- | --- |
| 0-3 | ASCII `AMBF` |
| 4-7 | width, uint32 little-endian, in art pixels |
| 8-11 | height, uint32 little-endian, in art pixels |
| 12-15 | scale, uint32 little-endian: each art pixel is drawn as a scale x scale square of screen pixels |
| 16- | width x height x 4 bytes, RGBA8, rows top down |

`width x scale` and `height x scale` cover the window and may overrun it by up
to `scale - 1` pixels; cut the overrun at the right and bottom edges.

A cell the effect leaves empty is `0,0,0,0`, transparent, so the terminal's
own background shows through; every other pixel is opaque.

## Grid

An effect is drawn on a grid sized to cover the window at a whole-number
scale: `scale = max(1, round(H / target))`, then `ceil(W / scale)` x
`ceil(H / scale)` cells. `target` is the grid height the effect is calibrated
to (`effects.Definition.GridHeight`: rain's 180, its `refGridH`), else 216,
about a 16-bit game's screen and the meadow's own target, so a 1080-line window
draws each cell 5x5.

## Brightness

Every pixel's relative luminance is held under a fifth of white's (0.2), the
meadow's bound, so light terminal text reads over any effect: a pixel at or over
it has its linear RGB scaled down together, which keeps its hue, and a pixel
under it is written exactly as the effect painted it.
