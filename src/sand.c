// Sand: a pipe pouring sand into a container. Grains fall from the spout one by one, and those that
// land join a pile kept as a height per column, which slides toward its angle of repose. Surges
// and calms change the pour; the intro starts it from a trickle and the ending tapers it off and
// drains the pile toward a residue, then the pour comes back (the Go's sim/sand.go).
#include <string.h>

#include "ambience_internal.h"

struct sd_settings {
    int intro_dur;
    double intro_trickle, intro_pile;
    int ending_dur, ending_linger;
    double ending_residue;
    double pipe_x, pipe_y, pipe_width, stream_spread;
    double container_y, container_span, container_depth, wall_thick;
    double emit_rate, gravity, drag, spread, splatter_p;
    int grain_max;
    double repose;
    int settle;
    double hue, hue_sp, sat, lmin, lmax, pipe_hue, pipe_light;
    double surge_p, calm_p;
    int surge_dur;
    double surge_mult;
    int calm_dur;
    double calm_mult;
};

#define SD_KNOB(store, field, key, ...) AMBIENCE_KNOB_AS(store, struct sd_settings, field, key, __VA_ARGS__)

static const struct ambience_knob sd_knobs[] = {
    SD_KNOB(int, intro_dur, "intro_dur", "intro dur", spawn, "introduction", int, 10, 240, 5, 70, "intro",
            "Ticks spent ramping from a thin trickle into the full pour."),
    SD_KNOB(double, intro_trickle, "intro_trickle", "intro trickle", spawn, "introduction", float, 0.02, 0.6, 0.02, 0.18, "",
            "Initial emission fraction during the intro before the stream reaches full rate."),
    SD_KNOB(double, intro_pile, "intro_pile", "intro pile", spawn, "introduction", float, 0, 1, 0.02, 0.05, "",
            "How full the container starts when the intro fires (0 = empty, 1 = at the brim)."),
    SD_KNOB(int, ending_dur, "ending_dur", "ending dur", end, "ending", int, 10, 240, 5, 70, "ending",
            "Ticks spent tapering the pour back down to a final trickle."),
    SD_KNOB(int, ending_linger, "ending_linger", "ending linger", end, "ending", int, 0, 240, 5, 40, "",
            "Extra quiet ticks for final grains and slope sliding to settle after the source cuts off."),
    SD_KNOB(double, ending_residue, "ending_residue", "ending residue", end, "ending", float, 0, 1, 0.02, 0.4, "",
            "Fraction of pile that remains as the source dries up — 0 fully drains, 1 keeps the pile."),
    SD_KNOB(double, pipe_x, "pipe_x", "pipe x", lever, "pipe", float, 0.05, 0.95, 0.01, 0.5, "",
            "Horizontal position of the pipe spout as a fraction of the canvas."),
    SD_KNOB(double, pipe_y, "pipe_y", "pipe y", lever, "pipe", float, 0.05, 0.5, 0.01, 0.16, "",
            "Vertical position of the pipe lip as a fraction from the top of the canvas."),
    SD_KNOB(double, pipe_width, "pipe_width", "pipe width", lever, "pipe", float, 3, 16, 0.5, 6, "",
            "Outside diameter of the pipe spout in cells."),
    SD_KNOB(double, stream_spread, "stream_spread", "stream spread", lever, "pipe", float, 0.2, 4, 0.1, 1.4, "",
            "Lateral spread of grains as they leave the spout. Larger values widen the falling column."),
    SD_KNOB(double, container_y, "container_y", "container y", lever, "container", float, 0.4, 0.9, 0.01, 0.62, "",
            "Vertical position of the container's brim as a fraction from the top of the canvas."),
    SD_KNOB(double, container_span, "container_span", "container span", lever, "container", float, 0.15, 0.8, 0.01, 0.42, "",
            "Horizontal span of the container opening relative to canvas width."),
    SD_KNOB(double, container_depth, "container_depth", "depth", lever, "container", float, 4, 36, 1, 16, "",
            "Depth of the container in cells."),
    SD_KNOB(double, wall_thick, "wall_thick", "wall thick", lever, "container", float, 1, 4, 0.5, 1, "",
            "Thickness of the container walls in cells."),
    SD_KNOB(double, emit_rate, "emit_rate", "emit rate", lever, "flow", float, 0.1, 5, 0.05, 1.6, "",
            "Average number of grains emitted from the pipe per tick at baseline flow."),
    SD_KNOB(double, gravity, "gravity", "gravity", lever, "flow", float, 0.02, 0.25, 0.005, 0.085, "",
            "Acceleration applied to falling grains each tick. Higher values make grains fall faster."),
    SD_KNOB(double, drag, "drag", "drag", lever, "flow", float, 0, 0.4, 0.01, 0.04, "",
            "Air resistance damping on each grain's velocity. Smooths heavy spread."),
    SD_KNOB(double, spread, "spread", "side jitter", lever, "flow", float, 0, 0.5, 0.01, 0.06, "",
            "Per-tick lateral wobble applied to falling grains."),
    SD_KNOB(double, splatter_p, "splatter_p", "splatter", lever, "flow", float, 0, 1, 0.02, 0.18, "",
            "Per-tick chance of a stray grain bouncing off the impact zone."),
    SD_KNOB(int, grain_max, "grain_max", "max grains", lever, "flow", int, 8, 320, 4, 96, "",
            "Maximum live grains tumbling in the air at once."),
    SD_KNOB(double, repose, "repose", "repose", lever, "settle", float, 0.5, 4, 0.1, 1.6, "",
            "Maximum height step the pile tolerates between adjacent columns. Lower = flatter pile."),
    SD_KNOB(int, settle, "settle", "settle/tick", lever, "settle", int, 1, 16, 1, 6, "",
            "How many slope-sliding passes to apply per tick. Higher = pile flattens faster."),
    SD_KNOB(double, hue, "hue", "hue", lever, "color", float, 14, 56, 1, 38, "",
            "Base hue of the sand, kept inside a warm-earth band so randomized sessions still read as sand."),
    SD_KNOB(double, hue_sp, "hue_sp", "hue spread", lever, "color", float, 0, 30, 1, 12, "",
            "Variation in grain hue across the stream and pile."),
    SD_KNOB(double, sat, "sat", "saturation", lever, "color", float, 0.05, 1, 0.01, 0.6, "",
            "Overall color saturation of the sand."),
    SD_KNOB(double, lmin, "lmin", "light min", lever, "color", float, 0.05, 0.9, 0.01, 0.36, "",
            "Minimum lightness used for the deeper pile body."),
    SD_KNOB(double, lmax, "lmax", "light max", lever, "color", float, 0.05, 0.98, 0.01, 0.78, "",
            "Maximum lightness used for the brightest grains and surface ridge."),
    SD_KNOB(double, pipe_hue, "pipe_hue", "pipe hue", lever, "color", float, 0, 60, 1, 22, "",
            "Base hue used for the pipe and container walls."),
    SD_KNOB(double, pipe_light, "pipe_light", "pipe light", lever, "color", float, 0.1, 0.7, 0.01, 0.32, "",
            "Base lightness of the pipe and container walls."),
    SD_KNOB(double, surge_p, "surge_p", "surge", event, "", float, 0, 0.02, 0.0005, 0, "surge",
            "Per-tick chance of a temporary increase in emission rate."),
    SD_KNOB(double, calm_p, "calm_p", "calm", event, "", float, 0, 0.02, 0.0005, 0, "calm",
            "Per-tick chance of a temporary reduction in flow rate."),
    SD_KNOB(int, surge_dur, "surge_dur", "surge dur", event_mod, "surge", int, 10, 240, 5, 60, "",
            "Typical surge duration in ticks (jittered ±30%)."),
    SD_KNOB(double, surge_mult, "surge_mult", "surge x", event_mod, "surge", float, 1.05, 4, 0.05, 1.9, "",
            "Emission multiplier applied while a surge is active."),
    SD_KNOB(int, calm_dur, "calm_dur", "calm dur", event_mod, "calm", int, 10, 240, 5, 70, "",
            "Typical calm duration in ticks (jittered ±30%)."),
    SD_KNOB(double, calm_mult, "calm_mult", "calm x", event_mod, "calm", float, 0, 1, 0.05, 0.35, "",
            "Emission multiplier applied while a calm is active (0 = pipe shut)."),
};

// The Go's withDefaults. An intro or ending left wholly unset takes all its defaults; one partly
// set keeps a 0 pile, linger or residue. A drag, spread or splatter of 0 stays 0.
static void sd_settle(void *settings) {
    struct sd_settings *s = settings;
    if (s->intro_dur == 0 && s->intro_trickle == 0 && s->intro_pile == 0) {
        s->intro_dur = 70;
        s->intro_trickle = 0.18;
        s->intro_pile = 0.05;
    } else {
        if (s->intro_dur <= 0) {
            s->intro_dur = 70;
        }
        if (s->intro_trickle <= 0) {
            s->intro_trickle = 0.18;
        }
    }
    s->intro_trickle = ambience_clamp01(s->intro_trickle);
    s->intro_pile = ambience_clamp01(s->intro_pile);
    if (s->ending_dur == 0 && s->ending_linger == 0 && s->ending_residue == 0) {
        s->ending_dur = 70;
        s->ending_linger = 40;
        s->ending_residue = 0.4;
    } else {
        if (s->ending_dur <= 0) {
            s->ending_dur = 70;
        }
        s->ending_linger = ambience_imax(0, s->ending_linger);
    }
    s->ending_residue = ambience_clamp01(s->ending_residue);
    s->pipe_x = ambience_clamp01(s->pipe_x <= 0 ? 0.5 : s->pipe_x);
    s->pipe_y = ambience_clamp01(s->pipe_y <= 0 ? 0.16 : s->pipe_y);
    if (s->pipe_width <= 0) {
        s->pipe_width = 6;
    }
    if (s->stream_spread <= 0) {
        s->stream_spread = 1.4;
    }
    s->container_y = ambience_clamp01(s->container_y <= 0 ? 0.62 : s->container_y);
    s->container_span = ambience_clamp01(s->container_span <= 0 ? 0.42 : s->container_span);
    if (s->container_depth <= 0) {
        s->container_depth = 16;
    }
    if (s->wall_thick <= 0) {
        s->wall_thick = 1;
    }
    if (s->emit_rate <= 0) {
        s->emit_rate = 1.6;
    }
    if (s->gravity <= 0) {
        s->gravity = 0.085;
    }
    s->drag = fmax(0, s->drag);
    s->spread = fmax(0, s->spread);
    s->splatter_p = fmax(0, s->splatter_p);
    if (s->grain_max <= 0) {
        s->grain_max = 96;
    }
    if (s->repose <= 0) {
        s->repose = 1.6;
    }
    if (s->settle <= 0) {
        s->settle = 6;
    }
    if (s->hue == 0) {
        s->hue = 38;
    }
    if (s->hue_sp <= 0) {
        s->hue_sp = 12;
    }
    if (s->sat <= 0) {
        s->sat = 0.6;
    }
    if (s->lmin <= 0) {
        s->lmin = 0.36;
    }
    if (s->lmax <= 0) {
        s->lmax = 0.78;
    }
    if (s->lmax < s->lmin) {
        double t = s->lmin;
        s->lmin = s->lmax;
        s->lmax = t;
    }
    if (s->pipe_hue == 0) {
        s->pipe_hue = 22;
    }
    s->pipe_light = ambience_clamp01(s->pipe_light <= 0 ? 0.32 : s->pipe_light);
    if (s->surge_dur <= 0) {
        s->surge_dur = 60;
    }
    if (s->surge_mult <= 0) {
        s->surge_mult = 1.9;
    }
    if (s->calm_dur <= 0) {
        s->calm_dur = 70;
    }
    if (s->calm_mult <= 0) {
        s->calm_mult = 0.35;
    }
}

struct sd_grain {
    double row, col, v_row, v_col;
    int life, max_life;
    struct ambience_rgba color;
    double bright;
};

// Its counters, pile and grains first: the tests read them.
struct sand {
    int64_t tick;
    int surge_ticks, calm_ticks;
    int intro_ticks, intro_total;
    int ending_ticks, ending_total, ending_fade;
    // The pile's height in each column of the container, from column pile_left.
    double *pile;
    size_t pile_len, pile_cap;
    int pile_left;
    struct sd_grain *grains;
    size_t grains_len, grains_cap;
    struct allocator *a;
    int w, h;
    struct ambience_grid grid;
    struct ambience_rng rng;
    struct sd_settings s;
    struct ambience_log log;
};

// ---- geometry

struct sd_pipe {
    int lip, left, right, center;
};

struct sd_container {
    int brim, bottom, left, right;
};

static struct sd_pipe sd_pipe_at(const struct sand *e) {
    double width = fmax(3, e->s.pipe_width);
    int half = ambience_imax(2, (int)round(width * 0.5));
    int center = (int)round(e->s.pipe_x * (double)(e->w - 1));
    int left = ambience_imax(1, center - half);
    int right = center + half;
    if (right >= e->w - 1) {
        right = e->w - 2;
    }
    if (right < left) {
        right = left;
    }
    int lip = ambience_imax(2, (int)round(e->s.pipe_y * (double)(e->h - 1)));
    if (lip > e->h - 8) {
        lip = e->h - 8;
    }
    return (struct sd_pipe){lip, left, right, center};
}

// The container under the pipe: its brim, its floor, and the columns inside its walls.
static struct sd_container sd_container_at(const struct sand *e) {
    int brim = ambience_imax(8, (int)round(e->s.container_y * (double)(e->h - 1)));
    if (brim > e->h - 4) {
        brim = e->h - 4;
    }
    int depth = ambience_imax(3, (int)round(e->s.container_depth));
    if (depth > e->h - brim - 1) {
        depth = e->h - brim - 1;
    }
    depth = ambience_imax(2, depth);
    int half = ambience_imax(4, (int)round(e->s.container_span * (double)e->w * 0.5));
    int center = e->w / 2;
    int pipe_center = sd_pipe_at(e).center;
    if (pipe_center > 0) {
        center = pipe_center;
    }
    int left = ambience_imax(1, center - half);
    int right = center + half;
    if (right >= e->w - 1) {
        right = e->w - 2;
    }
    return (struct sd_container){brim, brim + depth, left, right};
}

static int sd_wall_thick(const struct sand *e) {
    return ambience_imax(1, ambience_imin(4, (int)round(e->s.wall_thick)));
}

// ---- the pile

// An empty pile of n columns from column left.
static void sd_pile_empty(struct sand *e, size_t n, int left) {
    AMBIENCE_RESERVE(e->a, e->pile, e->pile_cap, n);
    memset(e->pile, 0, n * sizeof e->pile[0]);
    e->pile_len = n;
    e->pile_left = left;
}

static void sd_reset_pile(struct sand *e) {
    struct sd_container c = sd_container_at(e);
    sd_pile_empty(e, (size_t)ambience_imax(1, c.right - c.left + 1), c.left);
}

// The pile filled to a fraction of the container's depth, mounded a little under the middle.
static void sd_seed_pile(struct sand *e, double fill) {
    struct sd_container c = sd_container_at(e);
    double depth = (double)(c.bottom - c.brim);
    if (depth <= 0) {
        return;
    }
    double level = ambience_clamp01(fill) * depth;
    int cols = c.right - c.left + 1;
    if (cols <= 0) {
        return;
    }
    if (e->pile_len != (size_t)cols || e->pile_left != c.left) {
        sd_pile_empty(e, (size_t)cols, c.left);
    }
    for (size_t i = 0; i < e->pile_len; i++) {
        double dist = fabs((double)i - (double)(cols - 1) * 0.5);
        double falloff = fmax(0, 1 - dist / ((double)cols * 0.5 + 0.001));
        e->pile[i] = level * (0.7 + 0.3 * falloff);
    }
}

// Half the excess over the angle of repose slides from src to dst; whether any did.
static bool sd_try_flow(struct sand *e, size_t src, size_t dst, double repose) {
    double delta = e->pile[src] - e->pile[dst];
    if (delta <= repose) {
        return false;
    }
    double move = (delta - repose) * 0.5;
    if (move < 0.05) {
        return false;
    }
    e->pile[src] -= move;
    e->pile[dst] += move;
    return true;
}

static bool sd_sweep_right(struct sand *e, double repose) {
    bool moved = false;
    for (size_t i = 0; i + 1 < e->pile_len; i++) {
        moved = sd_try_flow(e, i, i + 1, repose) || moved;
    }
    return moved;
}

static bool sd_sweep_left(struct sand *e, double repose) {
    bool moved = false;
    for (size_t i = e->pile_len - 1; i > 0; i--) {
        moved = sd_try_flow(e, i, i - 1, repose) || moved;
    }
    return moved;
}

// Passes of sliding, alternating in direction so the pile leans neither way, until one moves
// nothing.
static void sd_settle_pile(struct sand *e) {
    if (e->pile_len <= 1) {
        return;
    }
    double repose = fmax(0.5, e->s.repose);
    int passes = ambience_imax(1, e->s.settle);
    for (int p = 0; p < passes; p++) {
        bool moved;
        if (((int64_t)p + e->tick) % 2 == 0) {
            moved = sd_sweep_right(e, repose);
            moved = sd_sweep_left(e, repose) || moved;
        } else {
            moved = sd_sweep_left(e, repose);
            moved = sd_sweep_right(e, repose) || moved;
        }
        if (!moved) {
            break;
        }
    }
}

// ---- the pour

// The pour's strength now: 1 at rest, times the surge, calm, intro and ending.
static double sd_flow_level(const struct sand *e) {
    double flow = 1;
    if (e->surge_ticks > 0) {
        flow *= e->s.surge_mult;
    }
    if (e->calm_ticks > 0) {
        flow *= e->s.calm_mult;
    }
    if (e->intro_ticks > 0) {
        double progress = ambience_phase_progress(e->intro_total, e->intro_ticks);
        flow *= e->s.intro_trickle + (1 - e->s.intro_trickle) * progress;
    }
    if (e->ending_ticks > 0) {
        int elapsed = e->ending_total - e->ending_ticks;
        if (elapsed < e->ending_fade) {
            double fade = ambience_clamp01((double)elapsed / (double)ambience_imax(1, e->ending_fade - 1));
            flow *= 1 - 0.94 * fade;
        } else {
            flow *= 0.0;
        }
    }
    return flow < 0 ? 0 : flow;
}

static void sd_push_grain(struct sand *e, struct sd_grain g) {
    AMBIENCE_RESERVE(e->a, e->grains, e->grains_cap, e->grains_len + 1);
    e->grains[e->grains_len++] = g;
}

static void sd_spawn_one_grain(struct sand *e, int lip, int pipe_center) {
    const struct sd_settings *s = &e->s;
    double col = (double)pipe_center + (ambience_rng_float(&e->rng) * 2 - 1) * fmax(0.4, s->stream_spread * 0.5);
    double row = (double)(lip + 1);
    double v_col = (ambience_rng_float(&e->rng) * 2 - 1) * 0.18 * s->stream_spread;
    double v_row = 0.35 + ambience_rng_float(&e->rng) * 0.25;
    double hue = musl_fmod(s->hue + (ambience_rng_float(&e->rng) * 2 - 1) * s->hue_sp + 360, 360);
    double light = s->lmin + ambience_rng_float(&e->rng) * (s->lmax - s->lmin);
    struct ambience_rgba c = ambience_hsl_to_rgb(hue, s->sat, light);
    double bright = 0.75 + ambience_rng_float(&e->rng) * 0.25;
    int max_life = ambience_jitter_int(&e->rng, ambience_imax(40, e->h * 2), 0.25);
    sd_push_grain(e, (struct sd_grain){row, col, v_row, v_col, max_life, max_life, c, bright});
}

static void sd_spawn_grains(struct sand *e) {
    double flow = sd_flow_level(e);
    if (flow <= 0.001 || e->grains_len >= (size_t)e->s.grain_max) {
        return;
    }
    double rate = e->s.emit_rate * flow;
    if (rate <= 0) {
        return;
    }
    int whole = (int)floor(rate);
    double frac = rate - (double)whole;
    int count = whole;
    if (ambience_rng_float(&e->rng) < frac) {
        count++;
    }
    if (count <= 0) {
        return;
    }
    struct sd_pipe p = sd_pipe_at(e);
    for (int i = 0; i < count && e->grains_len < (size_t)e->s.grain_max; i++) {
        sd_spawn_one_grain(e, p.lip, p.center);
    }
}

// A stray grain kicked up off the pile where the stream lands.
static void sd_spawn_splatter(struct sand *e) {
    if (e->grains_len >= (size_t)e->s.grain_max) {
        return;
    }
    struct sd_container c = sd_container_at(e);
    if (c.right <= c.left) {
        return;
    }
    int pipe_center = sd_pipe_at(e).center;
    int idx = pipe_center - e->pile_left;
    if (idx < 0 || (size_t)idx >= e->pile_len) {
        return;
    }
    const struct sd_settings *s = &e->s;
    double row = (double)c.bottom - e->pile[idx];
    double col = (double)pipe_center + (ambience_rng_float(&e->rng) * 2 - 1) * s->stream_spread * 1.4;
    double v_row = -(0.35 + ambience_rng_float(&e->rng) * 0.3);
    double v_col = (ambience_rng_float(&e->rng) * 2 - 1) * 0.55;
    double hue = musl_fmod(s->hue + (ambience_rng_float(&e->rng) * 2 - 1) * s->hue_sp * 0.7 + 360, 360);
    double light = ambience_clamp01(s->lmax * (0.85 + ambience_rng_float(&e->rng) * 0.15));
    struct ambience_rgba color = ambience_hsl_to_rgb(hue, ambience_clamp01(s->sat * 0.85), light);
    int max_life = ambience_jitter_int(&e->rng, 22, 0.3);
    sd_push_grain(e, (struct sd_grain){row, col, v_row, v_col, max_life, max_life, color, 0.95});
}

// A landed grain raises its column by a cell, up to a little over the container's depth.
static void sd_deposit(struct sand *e, size_t idx) {
    e->pile[idx] += 1.0;
    struct sd_container c = sd_container_at(e);
    double max_h = (double)(c.bottom - c.brim) + 2;
    if (e->pile[idx] > max_h) {
        e->pile[idx] = max_h;
    }
}

// Grains fall, drift and wobble; one over the pile's surface inside the container joins it, and
// one spent or off the bottom is gone.
static void sd_step_grains(struct sand *e) {
    if (e->grains_len == 0) {
        return;
    }
    double gravity = e->s.gravity;
    double drag = e->s.drag;
    double jitter = e->s.spread * 0.18;
    struct sd_container c = sd_container_at(e);
    size_t kept = 0;
    for (size_t i = 0; i < e->grains_len; i++) {
        struct sd_grain g = e->grains[i];
        g.v_row += gravity;
        if (drag > 0) {
            g.v_col *= 1 - drag * 0.4;
        }
        if (jitter > 0) {
            g.v_col += (ambience_rng_float(&e->rng) * 2 - 1) * jitter;
        }
        g.row += g.v_row;
        g.col += g.v_col;
        g.life--;
        int grid_col = (int)round(g.col);
        // (The Go then bounces a grain off a side wall, on a test inside the span that never holds.)
        if (grid_col >= c.left && grid_col <= c.right) {
            int idx = grid_col - e->pile_left;
            if (idx >= 0 && (size_t)idx < e->pile_len && g.row >= (double)c.bottom - e->pile[idx]) {
                sd_deposit(e, (size_t)idx);
                continue;
            }
        }
        if (g.life <= 0 || g.row >= (double)(e->h + 2)) {
            continue;
        }
        e->grains[kept++] = g;
    }
    e->grains_len = kept;
    if (e->s.splatter_p > 0 && sd_flow_level(e) > 0.05 && e->grains_len < (size_t)e->s.grain_max &&
        ambience_rng_float(&e->rng) < e->s.splatter_p * 0.15) {
        sd_spawn_splatter(e);
    }
}

// Through the ending the pile drains toward its residue, faster as the ending goes on.
static void sd_apply_ending_drain(struct sand *e) {
    if (e->ending_ticks <= 0) {
        return;
    }
    double progress = ambience_phase_progress(e->ending_total, e->ending_ticks);
    double target = ambience_clamp01(e->s.ending_residue);
    for (size_t i = 0; i < e->pile_len; i++) {
        e->pile[i] = e->pile[i] * (1 - 0.04 * progress) + target * e->pile[i] * 0.04 * progress;
    }
}

// ---- painting

static void sd_paint_container(struct sand *e) {
    struct sd_container c = sd_container_at(e);
    int wall = sd_wall_thick(e);
    double wall_hue = musl_fmod(e->s.pipe_hue + 360, 360);
    struct ambience_rgba wall_c = ambience_hsl_to_rgb(wall_hue, 0.4, e->s.pipe_light);
    struct ambience_rgba wall_c2 = ambience_hsl_to_rgb(wall_hue, 0.32, ambience_clamp01(e->s.pipe_light * 0.7));
    for (int y = c.bottom; y < c.bottom + wall && y < e->h; y++) {
        for (int x = c.left - wall; x <= c.right + wall && x < e->w; x++) {
            if (x >= 0) {
                ambience_paint_max(&e->grid, y, x, y > c.bottom ? wall_c2 : wall_c);
            }
        }
    }
    for (int y = c.brim; y <= c.bottom; y++) {
        for (int w = 0; w < wall; w++) {
            ambience_paint_max(&e->grid, y, c.left - 1 - w, wall_c);
            ambience_paint_max(&e->grid, y, c.right + 1 + w, wall_c);
        }
    }
    if (c.brim - 1 >= 0) {
        struct ambience_rgba highlight = ambience_hsl_to_rgb(wall_hue, 0.3, ambience_clamp01(e->s.pipe_light * 1.4));
        for (int w = 0; w < wall; w++) {
            ambience_paint_max(&e->grid, c.brim - 1, c.left - 1 - w, highlight);
            ambience_paint_max(&e->grid, c.brim - 1, c.right + 1 + w, highlight);
        }
    }
}

// Each column of the pile, bright at its surface and darker down, with a fixed grainy ripple.
static void sd_paint_pile(struct sand *e) {
    if (e->pile_len == 0) {
        return;
    }
    struct sd_container c = sd_container_at(e);
    if (c.right <= c.left) {
        return;
    }
    const struct sd_settings *s = &e->s;
    double hue = musl_fmod(s->hue + 360, 360);
    for (size_t i = 0; i < e->pile_len; i++) {
        double h = e->pile[i];
        int col = e->pile_left + (int)i;
        if (col < c.left || col > c.right || h <= 0) {
            continue;
        }
        int top = ambience_imax(0, c.bottom - (int)round(h));
        for (int y = top; y <= c.bottom; y++) {
            double depth = (double)(c.bottom - y);
            double ridge = 1.0 - ambience_clamp01(depth / h);
            // (The Go adds the tick times 0 to the phase.)
            double grain = 0.5 + 0.5 * musl_sin((double)col * 0.81 + depth * 0.37);
            double local_hue = musl_fmod(hue + (grain - 0.5) * s->hue_sp * 0.6 + 360, 360);
            double light = ambience_clamp01(s->lmin + (s->lmax - s->lmin) * (0.25 + 0.55 * ridge + 0.18 * grain));
            ambience_paint_max(&e->grid, y, col, ambience_hsl_to_rgb(local_hue, ambience_clamp01(s->sat * 0.92), light));
        }
    }
}

static void sd_paint_pipe(struct sand *e) {
    struct sd_pipe p = sd_pipe_at(e);
    double wall_hue = musl_fmod(e->s.pipe_hue + 360, 360);
    struct ambience_rgba body = ambience_hsl_to_rgb(wall_hue, 0.55, e->s.pipe_light);
    struct ambience_rgba rim = ambience_hsl_to_rgb(wall_hue, 0.45, ambience_clamp01(e->s.pipe_light * 1.5));
    struct ambience_rgba shade = ambience_hsl_to_rgb(wall_hue, 0.45, ambience_clamp01(e->s.pipe_light * 0.65));
    for (int y = 0; y <= p.lip; y++) {
        for (int x = p.left; x <= p.right; x++) {
            ambience_paint_max(&e->grid, y, x, x == p.left || x == p.right ? shade : body);
        }
    }
    for (int x = p.left - 1; x <= p.right + 1; x++) {
        ambience_paint_max(&e->grid, p.lip, x, rim);
    }
}

// A channel scaled by bright, cut to a byte as the Go's conversion does (through a 64-bit integer,
// keeping the low byte).
static uint8_t sd_scale(uint8_t v, double bright) {
    return (uint8_t)(int64_t)((double)v * bright);
}

static void sd_paint_grains(struct sand *e) {
    for (size_t i = 0; i < e->grains_len; i++) {
        const struct sd_grain *g = &e->grains[i];
        double fade = ambience_clamp01((double)g->life / (double)ambience_imax(1, g->max_life));
        if (fade <= 0) {
            continue;
        }
        double bright = g->bright * (0.5 + 0.5 * fade);
        struct ambience_rgba c = {
            sd_scale(g->color.r, bright), sd_scale(g->color.g, bright), sd_scale(g->color.b, bright), g->color.a};
        ambience_paint_max(&e->grid, (int)round(g->row), (int)round(g->col), c);
    }
}

static void sd_paint(struct sand *e) {
    ambience_grid_clear(&e->grid);
    sd_paint_container(e);
    sd_paint_pile(e);
    sd_paint_pipe(e);
    sd_paint_grains(e);
}

// ---- lifetime

static void sd_init(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings) {
    struct sand *e = self;
    e->a = a;
    e->w = w;
    e->h = h;
    ambience_grid_init(&e->grid, a, w, h);
    e->rng = ambience_rng_new(seed);
    memcpy(&e->s, settings, sizeof e->s);
    ambience_log_init(&e->log, a);
    sd_reset_pile(e);
}

static void sd_drop_lists(struct sand *e) {
    if (e->pile != nullptr) {
        ALLOC_DROP(e->a, e->pile, e->pile_cap);
    }
    if (e->grains != nullptr) {
        ALLOC_DROP(e->a, e->grains, e->grains_cap);
    }
    e->pile = nullptr;
    e->grains = nullptr;
    e->pile_len = e->pile_cap = e->grains_len = e->grains_cap = 0;
}

static void sd_free(void *self) {
    struct sand *e = self;
    ambience_grid_drop(&e->grid);
    sd_drop_lists(e);
    ambience_log_drop(&e->log);
}

// A new size empties the grid until the next step and the pile with it; the same size changes
// nothing.
static void sd_resize(void *self, int w, int h) {
    struct sand *e = self;
    if (w == e->w && h == e->h) {
        return;
    }
    e->w = w;
    e->h = h;
    ambience_grid_resize(&e->grid, w, h);
    sd_reset_pile(e);
}

// Moving the pipe or reshaping the container empties the pile.
static void sd_configure(void *self, const void *settings) {
    struct sand *e = self;
    struct sd_settings prev = e->s;
    memcpy(&e->s, settings, sizeof e->s);
    if (prev.container_y != e->s.container_y || prev.container_span != e->s.container_span ||
        prev.container_depth != e->s.container_depth || prev.pipe_x != e->s.pipe_x ||
        prev.pipe_width != e->s.pipe_width) {
        sd_reset_pile(e);
    }
}

static const void *sd_get_settings(void *self) {
    struct sand *e = self;
    return &e->s;
}

static void sd_step(void *self) {
    struct sand *e = self;
    e->tick++;
    if (e->surge_ticks > 0) {
        e->surge_ticks--;
    }
    if (e->calm_ticks > 0) {
        e->calm_ticks--;
    }
    if (e->intro_ticks > 0) {
        e->intro_ticks--;
    }
    if (e->ending_ticks > 0) {
        e->ending_ticks--;
    }
    if (e->surge_ticks == 0 && ambience_rng_float(&e->rng) < e->s.surge_p) {
        e->surge_ticks = ambience_jitter_int(&e->rng, e->s.surge_dur, 0.3);
        ambience_log_add(&e->log, e->tick, STR("surge"), "started (dur=%d, x%.2f)", e->surge_ticks, e->s.surge_mult);
    }
    if (e->calm_ticks == 0 && ambience_rng_float(&e->rng) < e->s.calm_p) {
        e->calm_ticks = ambience_jitter_int(&e->rng, e->s.calm_dur, 0.3);
        ambience_log_add(&e->log, e->tick, STR("calm"), "started (dur=%d, x%.2f)", e->calm_ticks, e->s.calm_mult);
    }
    sd_spawn_grains(e);
    sd_step_grains(e);
    sd_settle_pile(e);
    sd_apply_ending_drain(e);
    sd_paint(e);
}

static const struct ambience_grid *sd_frame(void *self) {
    struct sand *e = self;
    return &e->grid;
}

// A fresh pour from a trickle into an empty or lightly seeded container.
static void sd_start_intro(struct sand *e) {
    e->ending_ticks = 0;
    e->ending_total = 0;
    e->ending_fade = 0;
    e->intro_total = e->s.intro_dur <= 0 ? 70 : e->s.intro_dur;
    e->intro_ticks = e->intro_total;
    e->grains_len = 0;
    sd_reset_pile(e);
    if (e->s.intro_pile > 0) {
        sd_seed_pile(e, e->s.intro_pile);
    }
}

// The pour tapers over the fade, then the pile settles through the linger.
static void sd_start_ending(struct sand *e) {
    e->intro_ticks = 0;
    e->intro_total = 0;
    e->ending_fade = e->s.ending_dur <= 0 ? 70 : e->s.ending_dur;
    e->ending_total = e->ending_fade + ambience_imax(0, e->s.ending_linger);
    if (e->ending_total < 1) {
        e->ending_total = e->ending_fade;
    }
    e->ending_ticks = e->ending_total;
}

static bool sd_trigger(void *self, str name) {
    struct sand *e = self;
    if (str_eq(name, STR("surge"))) {
        e->surge_ticks = ambience_jitter_int(&e->rng, e->s.surge_dur, 0.3);
        ambience_log_add(&e->log, e->tick, STR("surge"), "triggered (dur=%d, x%.2f)", e->surge_ticks, e->s.surge_mult);
    } else if (str_eq(name, STR("calm"))) {
        e->calm_ticks = ambience_jitter_int(&e->rng, e->s.calm_dur, 0.3);
        ambience_log_add(&e->log, e->tick, STR("calm"), "triggered (dur=%d, x%.2f)", e->calm_ticks, e->s.calm_mult);
    } else if (str_eq(name, STR("intro"))) {
        sd_start_intro(e);
        ambience_log_add(&e->log, e->tick, STR("intro"), "started (dur=%d, trickle=%.2f)", e->intro_total,
                         e->s.intro_trickle);
    } else if (str_eq(name, STR("ending"))) {
        sd_start_ending(e);
        ambience_log_add(&e->log, e->tick, STR("ending"), "started (fade=%d, linger=%d)", e->ending_fade,
                         e->ending_total - e->ending_fade);
    } else {
        return false;
    }
    return true;
}

// Not terminal: once the ending runs out the pour comes back.
static enum ambience_lifecycle sd_lifecycle(void *self) {
    struct sand *e = self;
    if (e->intro_ticks > 0) {
        return ambience_lifecycle_intro;
    }
    if (e->ending_ticks > 0) {
        return ambience_lifecycle_ending;
    }
    return ambience_lifecycle_running;
}

// ---- the wire

static constexpr size_t sd_grain_wire_bytes = sizeof(double[4]) + sizeof(int32_t[2]) + 3 + sizeof(double);

// The Go's SandSnapshot, as both the snapshot and the persisted state carry it.
static void sd_put(void *self, struct buf *out) {
    struct sand *e = self;
    ambience_put_i64(out, e->tick);
    ambience_put_i32(out, e->surge_ticks);
    ambience_put_i32(out, e->calm_ticks);
    ambience_put_i32(out, e->intro_ticks);
    ambience_put_i32(out, e->intro_total);
    ambience_put_i32(out, e->ending_ticks);
    ambience_put_i32(out, e->ending_total);
    ambience_put_u8(out, sd_lifecycle(e));
    ambience_put_i32(out, e->ending_fade);
    ambience_put_i32(out, e->pile_left);
    ambience_put_u32(out, (uint32_t)e->pile_len);
    for (size_t i = 0; i < e->pile_len; i++) {
        ambience_put_f64(out, e->pile[i]);
    }
    ambience_put_u64(out, e->rng.state);
    ambience_put_u32(out, (uint32_t)e->grains_len);
    for (size_t i = 0; i < e->grains_len; i++) {
        const struct sd_grain *g = &e->grains[i];
        ambience_put_f64(out, g->row);
        ambience_put_f64(out, g->col);
        ambience_put_f64(out, g->v_row);
        ambience_put_f64(out, g->v_col);
        ambience_put_i32(out, g->life);
        ambience_put_i32(out, g->max_life);
        ambience_put_u8(out, g->color.r);
        ambience_put_u8(out, g->color.g);
        ambience_put_u8(out, g->color.b);
        ambience_put_f64(out, g->bright);
    }
}

// Reads what sd_put wrote, applying it only when all of it was there. An empty pile is a fresh one
// for the container as it is.
static bool sd_restore_state(struct sand *e, struct ambience_wire *in) {
    struct sand next = *e;
    next.tick = ambience_get_i64(in);
    next.surge_ticks = ambience_get_i32(in);
    next.calm_ticks = ambience_get_i32(in);
    next.intro_ticks = ambience_get_i32(in);
    next.intro_total = ambience_get_i32(in);
    next.ending_ticks = ambience_get_i32(in);
    next.ending_total = ambience_get_i32(in);
    (void)ambience_get_u8(in); // the lifecycle, which the counters say
    next.ending_fade = ambience_get_i32(in);
    int pile_left = ambience_get_i32(in);
    size_t pile_n = ambience_get_count(in, sizeof(double));
    double *pile = pile_n == 0 ? nullptr : ALLOC(e->a, double, pile_n);
    for (size_t i = 0; i < pile_n; i++) {
        pile[i] = ambience_get_f64(in);
    }
    uint64_t state = ambience_get_u64(in);
    size_t grains_n = ambience_get_count(in, sd_grain_wire_bytes);
    struct sd_grain *grains = grains_n == 0 ? nullptr : ALLOC(e->a, struct sd_grain, grains_n);
    for (size_t i = 0; i < grains_n; i++) {
        struct sd_grain *g = &grains[i];
        g->row = ambience_get_f64(in);
        g->col = ambience_get_f64(in);
        g->v_row = ambience_get_f64(in);
        g->v_col = ambience_get_f64(in);
        g->life = ambience_get_i32(in);
        g->max_life = ambience_get_i32(in);
        g->color.r = ambience_get_u8(in);
        g->color.g = ambience_get_u8(in);
        g->color.b = ambience_get_u8(in);
        g->color.a = 255;
        g->bright = ambience_get_f64(in);
    }
    if (in->bad) {
        if (pile != nullptr) {
            ALLOC_DROP(e->a, pile, pile_n);
        }
        if (grains != nullptr) {
            ALLOC_DROP(e->a, grains, grains_n);
        }
        return false;
    }
    *e = next;
    sd_drop_lists(e);
    e->grains = grains;
    e->grains_len = e->grains_cap = grains_n;
    if (pile_n > 0) {
        e->pile = pile;
        e->pile_len = e->pile_cap = pile_n;
        e->pile_left = pile_left;
    } else {
        sd_reset_pile(e);
    }
    if (state != 0) {
        ambience_rng_set_state(&e->rng, state);
    }
    return true;
}

// A snapshot restored is painted at once, as in the Go.
STATUS static enum status sd_restore_snapshot(void *self, struct ambience_wire *in, struct error *err) {
    (void)err;
    struct sand *e = self;
    if (sd_restore_state(e, in)) {
        sd_paint(e);
    }
    return status_ok; // the envelope's check says what was cut short
}

// A persisted state restored is painted at the next step, as in the Go.
STATUS static enum status sd_restore_persisted(void *self, struct ambience_wire *in, struct error *err) {
    (void)err;
    (void)sd_restore_state(self, in);
    return status_ok;
}

static void sd_entropy(void *self, int64_t delta) {
    struct sand *e = self;
    ambience_rng_mix(&e->rng, delta);
}

static int64_t sd_tick(void *self) {
    struct sand *e = self;
    return e->tick;
}

static struct ambience_log *sd_log(void *self) {
    struct sand *e = self;
    return &e->log;
}

const struct ambience_effect_def ambience_sand = {
    .name = AMBIENCE_S("sand"),
    .bare_zero = true,
    .knobs = sd_knobs,
    .knob_count = sizeof sd_knobs / sizeof sd_knobs[0],
    .settings_size = sizeof(struct sd_settings),
    .size = sizeof(struct sand),
    .settle = sd_settle,
    .init = sd_init,
    .drop = sd_free,
    .resize = sd_resize,
    .step = sd_step,
    .frame = sd_frame,
    .trigger = sd_trigger,
    .settings = sd_get_settings,
    .configure = sd_configure,
    .snapshot = sd_put,
    .restore = sd_restore_snapshot,
    .persist = sd_put,
    .restore_persisted = sd_restore_persisted,
    .entropy = sd_entropy,
    .tick = sd_tick,
    .lifecycle = sd_lifecycle,
    .log = sd_log,
};
