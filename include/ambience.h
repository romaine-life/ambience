// ambience's painter (kb c-world-ambience-port, ordos-ambience-out-for-now): ambience's effects,
// simulated and painted on a thread of their own, for the window to draw as a tab's background (kb
// ambience-background-per-tmux-window). The window calls it in its own process: it names the
// effects, starts a painter, tells it the window's size and which effect to show, holds it while
// the tab is unfocused or covered, and takes the newest frame when the painter says one is ready.
#ifndef AMBIENCE_H
#define AMBIENCE_H

#include <stddef.h>
#include <stdint.h>

#include "base.h"

// ---- the effects

// How many effects there are, and the name of each, sorted: what the window offers a session as
// its effects (the Go's effects.Names).
size_t ambience_effect_count(void);
str ambience_effect_name(size_t i);
// Whether an effect of that name exists.
bool ambience_effect_exists(str name);

// ---- the painter

// The simulation runs at 60 ticks a second and a shown effect is painted 12 frames a second. A
// stall (the PC asleep) catches up at most a second. No pixel is brighter than a fifth of white's
// luminance, so text reads over every effect. An effect shown once keeps its simulation for the
// painter's life, so showing it again resumes it where it left off. Held, nothing steps and no
// clock runs: the painter's thread sleeps until it is told something.
constexpr int AMBIENCE_TICK_RATE = 60;
constexpr int AMBIENCE_FPS = 12;

struct ambience_painter;

// A frame: width x height cells of RGBA8, rows top down, each cell drawn as a scale x scale square
// of screen pixels. A cell no layer filled is all zeros (transparent); a filled one is opaque.
struct ambience_frame {
    uint32_t width;
    uint32_t height;
    uint32_t scale;
    // Bumped by each frame painted, so a taker can tell a new frame from one it has.
    uint64_t number;
    const uint8_t *pixels; // width * height * 4 bytes
};

// Starts a painter on a thread of its own, its memory from a. seed seeds every effect's
// simulation (each effect its own, from the seed and its name); 0 picks one from the clock.
// ready(ctx) is called on the painter's thread each time a new frame is in the slot: it must
// only wake the window, which then takes it.
STATUS enum status ambience_painter_start(struct allocator *a, uint64_t seed, void (*ready)(void *ctx), void *ctx,
                                          struct ambience_painter **out, struct error *err);
// The window's size in screen pixels. With an effect shown, it is refitted and painted at once,
// even while held, and stays held.
void ambience_painter_size(struct ambience_painter *p, uint32_t width, uint32_t height);
// Shows the named effect, making its simulation the first time, and sets it moving; false when no
// effect has that name (and nothing changes). Until a size is known, it is shown once one is.
bool ambience_painter_show(struct ambience_painter *p, str name);
// Stops stepping and painting: the tab is unfocused or covered.
void ambience_painter_hold(struct ambience_painter *p);
// Moving again after a hold, from where it stood.
void ambience_painter_resume(struct ambience_painter *p);
// Ends the thread and frees the painter, every effect and every frame.
void ambience_painter_stop(struct ambience_painter *p);

// The newest frame, newest wins: true when one is newer than the last taken, and *out then points
// at it until the next take or the stop. Frames painted between two takes are skipped. Called from
// the window's thread.
bool ambience_painter_take(struct ambience_painter *p, struct ambience_frame *out);

#endif
