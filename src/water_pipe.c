// Water pipe: a pipe pouring a stream into a basin. The pool fills toward the brim and spills over
// it, the overflow running away along the floor; ripples beat out from where the stream lands and
// droplets splash off it. Surges and dry-ups change the pour; the intro starts it from a drip and
// the ending tapers it off and drains the pool toward a residue, then the pour comes back (the Go's
// sim/water_pipe.go).
#include <string.h>

#include "ambience_internal.h"

struct wp_settings {
    int intro_dur;
    double intro_drip, intro_fill;
    int ending_dur, ending_linger;
    double ending_residue;
    double pipe_x, pipe_y, pipe_width, stream_width;
    double basin_y, basin_span, basin_depth, wall_thick;
    double inflow, drain, overflow_speed, overflow_fade, splatter_p;
    int droplet_max, ripple_every, ripple_max;
    double hue, hue_sp, sat, lmin, lmax, pipe_hue, pipe_light;
    double surge_p, dry_p;
    int surge_dur;
    double surge_mult;
    int dry_dur;
    double dry_mult;
};

#define WP_KNOB(store, field, key, ...) AMBIENCE_KNOB_AS(store, struct wp_settings, field, key, __VA_ARGS__)

static const struct ambience_knob wp_knobs[] = {
    WP_KNOB(int, intro_dur, "intro_dur", "intro dur", spawn, "introduction", int, 10, 240, 5, 70, "intro",
            "Ticks spent ramping from a slow drip into the full pour."),
    WP_KNOB(double, intro_drip, "intro_drip", "intro drip", spawn, "introduction", float, 0.02, 0.6, 0.02, 0.12, "",
            "Initial pour fraction during the intro before the stream reaches full inflow."),
    WP_KNOB(double, intro_fill, "intro_fill", "intro fill", spawn, "introduction", float, 0, 1, 0.02, 0.05, "",
            "How full the basin starts when the intro fires (0 = empty, 1 = at the brim)."),
    WP_KNOB(int, ending_dur, "ending_dur", "ending dur", end, "ending", int, 10, 240, 5, 70, "ending",
            "Ticks spent tapering the pour back down to a final drip."),
    WP_KNOB(int, ending_linger, "ending_linger", "ending linger", end, "ending", int, 0, 180, 5, 30, "",
            "Extra quiet ticks for ripples and runoff to settle after the source cuts off."),
    WP_KNOB(double, ending_residue, "ending_residue", "ending residue", end, "ending", float, 0, 1, 0.02, 0.18, "",
            "Fraction of pool fill that lingers as the source dries up."),
    WP_KNOB(double, pipe_x, "pipe_x", "pipe x", lever, "pipe", float, 0.05, 0.95, 0.01, 0.32, "",
            "Horizontal position of the pipe spout as a fraction of the canvas."),
    WP_KNOB(double, pipe_y, "pipe_y", "pipe y", lever, "pipe", float, 0.05, 0.5, 0.01, 0.18, "",
            "Vertical position of the pipe lip as a fraction from the top of the canvas."),
    WP_KNOB(double, pipe_width, "pipe_width", "pipe width", lever, "pipe", float, 3, 16, 0.5, 6, "",
            "Outside diameter of the pipe spout in cells."),
    WP_KNOB(double, stream_width, "stream_width", "stream width", lever, "pipe", float, 1, 10, 0.25, 3, "",
            "Thickness of the falling stream coming out of the pipe."),
    WP_KNOB(double, basin_y, "basin_y", "basin y", lever, "basin", float, 0.45, 0.9, 0.01, 0.66, "",
            "Vertical position of the basin's brim as a fraction from the top of the canvas."),
    WP_KNOB(double, basin_span, "basin_span", "basin span", lever, "basin", float, 0.12, 0.7, 0.01, 0.34, "",
            "Horizontal span of the basin opening relative to canvas width."),
    WP_KNOB(double, basin_depth, "basin_depth", "basin depth", lever, "basin", float, 3, 24, 0.5, 8, "",
            "Depth of the basin in cells, including its walls."),
    WP_KNOB(double, wall_thick, "wall_thick", "wall thick", lever, "basin", float, 1, 4, 0.5, 1, "",
            "Thickness of the basin walls in cells."),
    WP_KNOB(double, inflow, "inflow", "inflow", lever, "flow", float, 0.1, 3, 0.05, 1, "",
            "How fast the pour adds water to the basin per tick."),
    WP_KNOB(double, drain, "drain", "drain", lever, "flow", float, 0, 0.5, 0.005, 0, "",
            "Passive drain rate — small values let a steady inflow stabilize below the brim."),
    WP_KNOB(double, overflow_speed, "overflow_speed", "overflow speed", lever, "flow", float, 0.1, 2, 0.05, 0.55, "",
            "How fast the overflow runs along the floor away from the basin."),
    WP_KNOB(double, overflow_fade, "overflow_fade", "overflow fade", lever, "flow", float, 0.005, 0.2, 0.005, 0.045, "",
            "How quickly the overflow tapers as it streams across the floor."),
    WP_KNOB(double, splatter_p, "splatter_p", "splatter", lever, "accents", float, 0, 1, 0.02, 0.42, "",
            "Per-tick chance of a stray droplet flying off the impact zone."),
    WP_KNOB(int, droplet_max, "droplet_max", "max droplets", lever, "accents", int, 4, 96, 1, 36, "",
            "Maximum live droplets bouncing around the pipe and basin."),
    WP_KNOB(int, ripple_every, "ripple_every", "ripple every", lever, "accents", int, 1, 30, 1, 7, "",
            "Typical cadence between basin ripple beats, in ticks."),
    WP_KNOB(int, ripple_max, "ripple_max", "max ripples", lever, "accents", int, 1, 16, 1, 8, "",
            "Maximum live ripple fronts expanding across the basin."),
    WP_KNOB(double, hue, "hue", "hue", lever, "color", float, 160, 240, 1, 198, "",
            "Base hue of the water and accents."),
    WP_KNOB(double, hue_sp, "hue_sp", "hue spread", lever, "color", float, 0, 40, 1, 14, "",
            "Variation in hue across the stream and surface highlights."),
    WP_KNOB(double, sat, "sat", "saturation", lever, "color", float, 0.05, 1, 0.01, 0.55, "",
            "Overall color saturation of the water."),
    WP_KNOB(double, lmin, "lmin", "light min", lever, "color", float, 0.05, 0.9, 0.01, 0.42, "",
            "Minimum lightness used for the basin body and shadowed water."),
    WP_KNOB(double, lmax, "lmax", "light max", lever, "color", float, 0.05, 0.98, 0.01, 0.84, "",
            "Maximum lightness used for highlights and froth."),
    WP_KNOB(double, pipe_hue, "pipe_hue", "pipe hue", lever, "color", float, 0, 359, 1, 28, "",
            "Base hue used for the pipe and basin walls."),
    WP_KNOB(double, pipe_light, "pipe_light", "pipe light", lever, "color", float, 0.1, 0.7, 0.01, 0.34, "",
            "Base lightness of the pipe and basin walls."),
    WP_KNOB(double, surge_p, "surge_p", "surge", event, "", float, 0, 0.02, 0.0005, 0, "surge",
            "Per-tick chance of a temporary increase in inflow rate."),
    WP_KNOB(double, dry_p, "dry_p", "dry-up", event, "", float, 0, 0.02, 0.0005, 0, "dry-up",
            "Per-tick chance of the pipe drying up to a near-pause."),
    WP_KNOB(int, surge_dur, "surge_dur", "surge dur", event_mod, "surge", int, 10, 240, 5, 60, "",
            "Typical surge duration in ticks (jittered ±30%)."),
    WP_KNOB(double, surge_mult, "surge_mult", "surge x", event_mod, "surge", float, 1.05, 4, 0.05, 1.8, "",
            "Inflow multiplier applied while a surge is active."),
    WP_KNOB(int, dry_dur, "dry_dur", "dry dur", event_mod, "dry-up", int, 10, 240, 5, 70, "",
            "Typical dry-up duration in ticks (jittered ±30%)."),
    WP_KNOB(double, dry_mult, "dry_mult", "dry x", event_mod, "dry-up", float, 0.0, 1, 0.05, 0.25, "",
            "Inflow multiplier applied while a dry-up is active (0 = pipe shut)."),
};

// The Go's withDefaults. An intro or ending left wholly unset takes all its defaults; one partly
// set keeps a 0 fill, linger or residue. A drain or splatter of 0 stays 0.
static void wp_settle(void *settings) {
    struct wp_settings *s = settings;
    if (s->intro_dur == 0 && s->intro_drip == 0 && s->intro_fill == 0) {
        s->intro_dur = 70;
        s->intro_drip = 0.12;
        s->intro_fill = 0.05;
    } else {
        if (s->intro_dur <= 0) {
            s->intro_dur = 70;
        }
        if (s->intro_drip <= 0) {
            s->intro_drip = 0.12;
        }
    }
    s->intro_drip = ambience_clamp01(s->intro_drip);
    s->intro_fill = ambience_clamp01(s->intro_fill);
    if (s->ending_dur == 0 && s->ending_linger == 0 && s->ending_residue == 0) {
        s->ending_dur = 70;
        s->ending_linger = 30;
        s->ending_residue = 0.18;
    } else {
        if (s->ending_dur <= 0) {
            s->ending_dur = 70;
        }
        s->ending_linger = ambience_imax(0, s->ending_linger);
    }
    s->ending_residue = ambience_clamp01(s->ending_residue);
    s->pipe_x = ambience_clamp01(s->pipe_x <= 0 ? 0.32 : s->pipe_x);
    s->pipe_y = ambience_clamp01(s->pipe_y <= 0 ? 0.18 : s->pipe_y);
    if (s->pipe_width <= 0) {
        s->pipe_width = 6;
    }
    if (s->stream_width <= 0) {
        s->stream_width = 3;
    }
    s->basin_y = ambience_clamp01(s->basin_y <= 0 ? 0.66 : s->basin_y);
    s->basin_span = ambience_clamp01(s->basin_span <= 0 ? 0.34 : s->basin_span);
    if (s->basin_depth <= 0) {
        s->basin_depth = 8;
    }
    if (s->wall_thick <= 0) {
        s->wall_thick = 1;
    }
    if (s->inflow <= 0) {
        s->inflow = 1.0;
    }
    if (s->drain < 0) {
        s->drain = 0;
    }
    if (s->overflow_speed <= 0) {
        s->overflow_speed = 0.55;
    }
    if (s->overflow_fade <= 0) {
        s->overflow_fade = 0.045;
    }
    if (s->splatter_p < 0) {
        s->splatter_p = 0;
    }
    if (s->droplet_max <= 0) {
        s->droplet_max = 36;
    }
    if (s->ripple_every <= 0) {
        s->ripple_every = 7;
    }
    if (s->ripple_max <= 0) {
        s->ripple_max = 8;
    }
    if (s->hue == 0) {
        s->hue = 198;
    }
    if (s->hue_sp <= 0) {
        s->hue_sp = 14;
    }
    if (s->sat <= 0) {
        s->sat = 0.55;
    }
    if (s->lmin <= 0) {
        s->lmin = 0.42;
    }
    if (s->lmax <= 0) {
        s->lmax = 0.84;
    }
    if (s->lmax < s->lmin) {
        double t = s->lmin;
        s->lmin = s->lmax;
        s->lmax = t;
    }
    if (s->pipe_hue == 0) {
        s->pipe_hue = 28;
    }
    s->pipe_light = ambience_clamp01(s->pipe_light <= 0 ? 0.34 : s->pipe_light);
    if (s->surge_dur <= 0) {
        s->surge_dur = 60;
    }
    if (s->surge_mult <= 0) {
        s->surge_mult = 1.8;
    }
    if (s->dry_dur <= 0) {
        s->dry_dur = 70;
    }
    if (s->dry_mult <= 0) {
        s->dry_mult = 0.25;
    }
}

struct wp_droplet {
    double row, col, v_row, v_col;
    int life, max_life;
    struct ambience_rgba color;
};

struct wp_ripple {
    double col, radius, speed;
    int life, max_life;
    double strength;
};

struct wp_runoff {
    double col, vel;
    int life, max_life;
    double strength;
    int side; // -1 left, +1 right
};

// Its counters, fill and lists first: the tests read them.
struct water_pipe {
    int64_t tick;
    int surge_ticks, dry_ticks;
    int intro_ticks, intro_total;
    int ending_ticks, ending_total, ending_fade;
    int ripple_cooldown;
    // The pool's level: 1 at the brim, overflowing past it, up to 1.6.
    double fill;
    struct wp_droplet *droplets;
    size_t droplets_len, droplets_cap;
    struct wp_ripple *ripples;
    size_t ripples_len, ripples_cap;
    struct wp_runoff *runoff;
    size_t runoff_len, runoff_cap;
    struct allocator *a;
    int w, h;
    struct ambience_grid grid;
    struct ambience_rng rng;
    struct wp_settings s;
    struct ambience_log log;
};

// ---- geometry

struct wp_pipe {
    int lip, left, right, center;
};

struct wp_basin {
    int brim, bottom, left, right;
};

static struct wp_pipe wp_pipe_at(const struct water_pipe *e) {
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
    if (lip > e->h - 6) {
        lip = e->h - 6;
    }
    return (struct wp_pipe){lip, left, right, center};
}

// The basin under the pipe: its brim, its floor, and the columns inside its walls.
static struct wp_basin wp_basin_at(const struct water_pipe *e) {
    int brim = ambience_imax(6, (int)round(e->s.basin_y * (double)(e->h - 1)));
    if (brim > e->h - 3) {
        brim = e->h - 3;
    }
    int depth = ambience_imax(3, (int)round(e->s.basin_depth));
    if (depth > e->h - brim - 1) {
        depth = e->h - brim - 1;
    }
    depth = ambience_imax(2, depth);
    int half = ambience_imax(4, (int)round(e->s.basin_span * (double)e->w * 0.5));
    int center = e->w / 2;
    int pipe_center = wp_pipe_at(e).center;
    if (pipe_center > 0) {
        center = pipe_center;
    }
    int left = ambience_imax(1, center - half);
    int right = center + half;
    if (right >= e->w - 1) {
        right = e->w - 2;
    }
    return (struct wp_basin){brim, brim + depth, left, right};
}

static int wp_wall_thick(const struct water_pipe *e) {
    return ambience_imax(1, ambience_imin(4, (int)round(e->s.wall_thick)));
}

// The pool's surface row, from the floor up by the fill, not below the floor.
static int wp_surface(const struct water_pipe *e, struct wp_basin b) {
    int depth = b.bottom - b.brim;
    return b.bottom - (int)round(ambience_clamp01(e->fill) * (double)depth);
}

static int wp_surface_clamped(const struct water_pipe *e, struct wp_basin b) {
    int surface = wp_surface(e, b);
    if (surface < b.brim) {
        surface = b.brim;
    }
    if (surface > b.bottom) {
        surface = b.bottom;
    }
    return surface;
}

// ---- the pour

// The pour's strength now: 1 at rest, times the surge, dry-up, intro and ending.
static double wp_flow_level(const struct water_pipe *e) {
    double flow = 1.0;
    if (e->surge_ticks > 0) {
        flow *= e->s.surge_mult;
    }
    if (e->dry_ticks > 0) {
        flow *= e->s.dry_mult;
    }
    if (e->intro_ticks > 0) {
        double progress = ambience_phase_progress(e->intro_total, e->intro_ticks);
        flow *= e->s.intro_drip + (1 - e->s.intro_drip) * progress;
    }
    if (e->ending_ticks > 0) {
        int elapsed = e->ending_total - e->ending_ticks;
        if (elapsed < e->ending_fade) {
            double fade = ambience_clamp01((double)elapsed / (double)ambience_imax(1, e->ending_fade - 1));
            flow *= 1 - 0.94 * fade;
        } else {
            flow *= 0.06;
        }
    }
    return flow < 0 ? 0 : flow;
}

// The pour fills the pool, the drain empties it, and through the ending it settles toward its
// residue.
static void wp_update_fill(struct water_pipe *e) {
    double flow = wp_flow_level(e);
    e->fill += e->s.inflow * flow * 0.012;
    e->fill -= e->s.drain * 0.012;
    if (e->ending_ticks > 0) {
        double progress = ambience_phase_progress(e->ending_total, e->ending_ticks);
        e->fill = e->fill * (1 - 0.06 * progress) + e->s.ending_residue * 0.06 * progress;
    }
    if (e->fill < 0) {
        e->fill = 0;
    }
    if (e->fill > 1.6) {
        e->fill = 1.6;
    }
}

static void wp_step_droplets(struct water_pipe *e) {
    size_t kept = 0;
    for (size_t i = 0; i < e->droplets_len; i++) {
        struct wp_droplet d = e->droplets[i];
        d.v_row += 0.085;
        d.row += d.v_row;
        d.col += d.v_col;
        d.life--;
        if (d.life > 0 && d.row < (double)e->h + 1 && d.col >= -2 && d.col < (double)e->w + 2) {
            e->droplets[kept++] = d;
        }
    }
    e->droplets_len = kept;
}

static void wp_step_ripples(struct water_pipe *e) {
    size_t kept = 0;
    for (size_t i = 0; i < e->ripples_len; i++) {
        struct wp_ripple r = e->ripples[i];
        r.radius += r.speed;
        r.life--;
        if (r.life > 0 && r.radius < (double)e->w) {
            e->ripples[kept++] = r;
        }
    }
    e->ripples_len = kept;
}

static void wp_step_runoff(struct water_pipe *e) {
    size_t kept = 0;
    for (size_t i = 0; i < e->runoff_len; i++) {
        struct wp_runoff r = e->runoff[i];
        r.col += r.vel * (double)r.side;
        r.strength *= 1 - e->s.overflow_fade;
        r.life--;
        if (r.life > 0 && r.strength > 0.04 && r.col >= -1 && r.col <= (double)e->w + 1) {
            e->runoff[kept++] = r;
        }
    }
    e->runoff_len = kept;
}

// A ripple where the stream lands, on a beat that quickens with the flow.
static void wp_spawn_ripple(struct water_pipe *e) {
    if (e->ripples_len >= (size_t)e->s.ripple_max || e->ripple_cooldown > 0) {
        return;
    }
    double flow = wp_flow_level(e);
    if (flow < 0.1) {
        return;
    }
    double cadence = fmax(1, (double)e->s.ripple_every / fmax(0.25, flow));
    struct wp_basin b = wp_basin_at(e);
    int pipe_center = wp_pipe_at(e).center;
    // (The Go draws a column about the basin's middle, then one about the pipe's.)
    int basin_center = (b.left + b.right) / 2;
    double col = (double)basin_center + (ambience_rng_float(&e->rng) * 2 - 1) * 1.2;
    if (pipe_center > 0) {
        col = (double)pipe_center + (ambience_rng_float(&e->rng) * 2 - 1) * 1.2;
    }
    int life = ambience_jitter_int(&e->rng, 22, 0.25);
    double speed = (0.45 + ambience_rng_float(&e->rng) * 0.45) * (0.85 + 0.2 * flow);
    double strength = ambience_clamp01(0.45 + 0.3 * flow + ambience_rng_float(&e->rng) * 0.2);
    AMBIENCE_RESERVE(e->a, e->ripples, e->ripples_cap, e->ripples_len + 1);
    e->ripples[e->ripples_len++] = (struct wp_ripple){col, 0, speed, life, life, strength};
    e->ripple_cooldown = ambience_jitter_int(&e->rng, (int)round(cadence), 0.25);
}

// An overflowing pool spills a stream off each side of the basin; sparingly through the linger.
static void wp_spawn_runoff(struct water_pipe *e) {
    double overflow = e->fill - 1.0;
    if (overflow <= 0) {
        return;
    }
    if (e->ending_ticks > 0 && e->ending_total - e->ending_ticks >= e->ending_fade &&
        ambience_rng_float(&e->rng) > 0.25) {
        return;
    }
    double flow = wp_flow_level(e);
    double intensity = fmin(1, overflow / 0.6);
    if (ambience_rng_float(&e->rng) > 0.55 + 0.4 * intensity) {
        return;
    }
    struct wp_basin b = wp_basin_at(e);
    static const int sides[] = {-1, 1};
    for (size_t i = 0; i < 2; i++) {
        int side = sides[i];
        double col = (double)(side > 0 ? b.right : b.left);
        double vel = e->s.overflow_speed * (0.85 + 0.4 * ambience_rng_float(&e->rng)) * (0.7 + 0.3 * flow);
        int life = ambience_jitter_int(&e->rng, 60, 0.3);
        double strength = ambience_clamp01(0.55 + 0.45 * intensity + ambience_rng_float(&e->rng) * 0.15);
        AMBIENCE_RESERVE(e->a, e->runoff, e->runoff_cap, e->runoff_len + 1);
        e->runoff[e->runoff_len++] = (struct wp_runoff){col, vel, life, life, strength, side};
    }
}

// A droplet flung up off the impact zone.
static void wp_spawn_splatter(struct water_pipe *e) {
    double flow = wp_flow_level(e);
    if (flow <= 0.05) {
        return;
    }
    double chance = e->s.splatter_p * (0.5 + 0.6 * flow);
    if (ambience_rng_float(&e->rng) > chance || e->droplets_len >= (size_t)e->s.droplet_max) {
        return;
    }
    const struct wp_settings *s = &e->s;
    int brim = wp_basin_at(e).brim;
    int pipe_center = wp_pipe_at(e).center;
    double col = (double)pipe_center + (ambience_rng_float(&e->rng) * 2 - 1) * s->stream_width * 0.7;
    double row = (double)brim - 1 + ambience_rng_float(&e->rng) * 1.5;
    double v_col = (ambience_rng_float(&e->rng) * 2 - 1) * (0.5 + 0.4 * flow);
    double v_row = -(0.6 + ambience_rng_float(&e->rng) * 0.5) * (0.7 + 0.3 * flow);
    int life = ambience_jitter_int(&e->rng, 18, 0.4);
    double hue = musl_fmod(s->hue + (ambience_rng_float(&e->rng) * 2 - 1) * s->hue_sp * 0.5 + 360, 360);
    double light = ambience_clamp01(s->lmax * (0.85 + ambience_rng_float(&e->rng) * 0.15));
    struct ambience_rgba color = ambience_hsl_to_rgb(hue, ambience_clamp01(s->sat * 0.85), light);
    AMBIENCE_RESERVE(e->a, e->droplets, e->droplets_cap, e->droplets_len + 1);
    e->droplets[e->droplets_len++] = (struct wp_droplet){row, col, v_row, v_col, life, life, color};
}

// ---- painting

static void wp_paint_basin(struct water_pipe *e) {
    struct wp_basin b = wp_basin_at(e);
    int wall = wp_wall_thick(e);
    double wall_hue = musl_fmod(e->s.pipe_hue + 360, 360);
    struct ambience_rgba wall_c = ambience_hsl_to_rgb(wall_hue, 0.45, e->s.pipe_light);
    struct ambience_rgba wall_c2 = ambience_hsl_to_rgb(wall_hue, 0.35, ambience_clamp01(e->s.pipe_light * 0.7));
    for (int y = b.bottom; y < b.bottom + wall && y < e->h; y++) {
        for (int x = b.left - wall; x <= b.right + wall && x < e->w; x++) {
            if (x >= 0) {
                ambience_paint_max(&e->grid, y, x, y > b.bottom ? wall_c2 : wall_c);
            }
        }
    }
    for (int y = b.brim; y <= b.bottom; y++) {
        for (int w = 0; w < wall; w++) {
            ambience_paint_max(&e->grid, y, b.left - 1 - w, wall_c);
            ambience_paint_max(&e->grid, y, b.right + 1 + w, wall_c);
        }
    }
    if (b.brim - 1 >= 0) {
        struct ambience_rgba highlight = ambience_hsl_to_rgb(wall_hue, 0.3, ambience_clamp01(e->s.pipe_light * 1.4));
        for (int w = 0; w < wall; w++) {
            ambience_paint_max(&e->grid, b.brim - 1, b.left - 1 - w, highlight);
            ambience_paint_max(&e->grid, b.brim - 1, b.right + 1 + w, highlight);
        }
    }
}

// The pool, darker down and shimmering, with a brighter wavy surface line.
static void wp_paint_pool(struct water_pipe *e) {
    struct wp_basin b = wp_basin_at(e);
    if (b.right <= b.left || b.bottom <= b.brim) {
        return;
    }
    const struct wp_settings *s = &e->s;
    int surface = wp_surface_clamped(e, b);
    double t = (double)e->tick;
    double hue = musl_fmod(s->hue + 360, 360);
    for (int y = surface; y < b.bottom; y++) {
        double dist = (double)(y - surface) / (double)ambience_imax(1, b.bottom - surface - 1);
        double shimmer = 0.7 + 0.3 * musl_sin((double)y * 0.31 + t * 0.08);
        double light = ambience_clamp01(s->lmin * (0.55 + 0.4 * dist) + (s->lmax - s->lmin) * 0.15 * shimmer);
        struct ambience_rgba c = ambience_hsl_to_rgb(musl_fmod(hue - 6 + 360, 360), ambience_clamp01(s->sat * 0.85), light);
        for (int x = b.left; x <= b.right; x++) {
            ambience_paint_max(&e->grid, y, x, c);
        }
    }
    struct ambience_rgba c =
        ambience_hsl_to_rgb(musl_fmod(hue + 2 + 360, 360), ambience_clamp01(s->sat * 0.7), ambience_clamp01(s->lmax * 0.85));
    for (int x = b.left; x <= b.right; x++) {
        double wave = musl_sin((double)x * 0.42 + t * 0.12) * 0.3;
        int row = surface + (int)round(wave);
        row = ambience_imin(b.bottom, ambience_imax(b.brim, row));
        ambience_paint_max(&e->grid, row, x, c);
    }
}

// The falling stream, swaying and pulsing from the lip down to the pool, and a bright drip at the
// spout.
static void wp_paint_stream(struct water_pipe *e) {
    double flow = wp_flow_level(e);
    if (flow <= 0.02) {
        return;
    }
    const struct wp_settings *s = &e->s;
    struct wp_pipe p = wp_pipe_at(e);
    struct wp_basin b = wp_basin_at(e);
    int surface = ambience_imax(b.brim + 1, wp_surface(e, b));
    int top = p.lip + 1;
    int bottom = surface;
    if (bottom <= top) {
        return;
    }
    double t = (double)e->tick;
    double width = fmax(1, s->stream_width * flow);
    double hue = musl_fmod(s->hue + 360, 360);
    for (int y = top; y < bottom; y++) {
        double progress = (double)(y - top) / (double)ambience_imax(1, bottom - top - 1);
        double sway = musl_sin((double)y * 0.55 - t * 0.18) * 0.6 * width * 0.18;
        double row_center = (double)p.center + sway;
        double half = fmax(0.6, width * 0.5);
        int start = ambience_imax(0, (int)floor(row_center - half));
        int end = ambience_imin(e->w - 1, (int)ceil(row_center + half));
        for (int x = start; x <= end; x++) {
            double dist = fabs(((double)x + 0.5) - row_center) / half;
            if (dist > 1.05) {
                continue;
            }
            double edge = ambience_clamp01(1 - dist * dist);
            double pulse = 0.7 + 0.3 * musl_sin(progress * 9 - t * 0.36 + (double)x * 0.4);
            double intensity = edge * pulse;
            if (intensity < 0.1) {
                continue;
            }
            double h = musl_fmod(hue + musl_sin(progress * 2 + (double)x * 0.1) * s->hue_sp * 0.5 + 360, 360);
            double light = ambience_clamp01(s->lmin + (s->lmax - s->lmin) * (0.35 + 0.6 * intensity));
            ambience_paint_max(&e->grid, y, x, ambience_hsl_to_rgb(h, s->sat, light));
        }
    }
    for (int x = p.left; x <= p.right; x++) {
        if (fabs((double)(x - p.center)) > s->stream_width * 0.55) {
            continue;
        }
        struct ambience_rgba c =
            ambience_hsl_to_rgb(hue, ambience_clamp01(s->sat * 0.6), ambience_clamp01(s->lmax * 0.95));
        ambience_paint_max(&e->grid, p.lip + 1, x, c);
    }
}

// Foam where the stream meets the pool.
static void wp_paint_impact(struct water_pipe *e) {
    double flow = wp_flow_level(e);
    if (flow <= 0.05) {
        return;
    }
    const struct wp_settings *s = &e->s;
    int surface = wp_surface_clamped(e, wp_basin_at(e));
    int pipe_center = wp_pipe_at(e).center;
    int radius = (int)round(fmax(2, s->stream_width * flow * 0.7));
    double hue = musl_fmod(s->hue + 360, 360);
    for (int dx = -radius; dx <= radius; dx++) {
        int x = pipe_center + dx;
        if (x < 0 || x >= e->w) {
            continue;
        }
        double dist = fabs((double)dx) / (double)(radius + 1);
        if (dist > 1) {
            continue;
        }
        double foam = ambience_clamp01((1 - dist * dist) * (0.65 + 0.25 * flow));
        double light = ambience_clamp01(s->lmin + (s->lmax - s->lmin) * (0.6 + 0.4 * foam));
        struct ambience_rgba c = ambience_hsl_to_rgb(musl_fmod(hue + 10 + 360, 360), ambience_clamp01(s->sat * 0.4), light);
        ambience_paint_max(&e->grid, surface, x, c);
        if (surface - 1 >= 0) {
            ambience_paint_max(&e->grid, surface - 1, x, c);
        }
    }
}

static void wp_paint_ripples(struct water_pipe *e) {
    if (e->ripples_len == 0) {
        return;
    }
    const struct wp_settings *s = &e->s;
    struct wp_basin b = wp_basin_at(e);
    int surface = wp_surface_clamped(e, b);
    double hue = musl_fmod(s->hue + 360, 360);
    for (size_t i = 0; i < e->ripples_len; i++) {
        const struct wp_ripple *r = &e->ripples[i];
        double fade = ambience_clamp01((double)r->life / (double)ambience_imax(1, r->max_life));
        if (fade <= 0) {
            continue;
        }
        for (int x = b.left; x <= b.right; x++) {
            double wave = fabs(fabs((double)x - r->col) - r->radius);
            if (wave > 0.85) {
                continue;
            }
            double bright = r->strength * fade * (1 - wave / 0.85);
            double light = ambience_clamp01(s->lmin * 0.85 + (s->lmax - s->lmin) * (0.25 + 0.6 * bright));
            struct ambience_rgba c = ambience_hsl_to_rgb(musl_fmod(hue - 6 + 360, 360), ambience_clamp01(s->sat * 0.7), light);
            ambience_paint_max(&e->grid, surface, x, c);
        }
    }
}

// A channel scaled down, cut to a byte as the Go's conversion does.
static uint8_t wp_scale(uint8_t v, double by) {
    return (uint8_t)((double)v * by);
}

// The overflow along the floor beside the basin, each stream with a soft trail behind it.
static void wp_paint_runoff(struct water_pipe *e) {
    if (e->runoff_len == 0) {
        return;
    }
    const struct wp_settings *s = &e->s;
    struct wp_basin b = wp_basin_at(e);
    int floor_row = ambience_imin(e->h - 1, b.bottom + wp_wall_thick(e));
    double hue = musl_fmod(s->hue + 360, 360);
    for (size_t i = 0; i < e->runoff_len; i++) {
        const struct wp_runoff *r = &e->runoff[i];
        double fade = ambience_clamp01((double)r->life / (double)ambience_imax(1, r->max_life));
        double intensity = r->strength * fade;
        if (intensity <= 0.02) {
            continue;
        }
        int col = (int)round(r->col);
        if (r->side > 0 && col < b.right) {
            col = b.right + 1;
        }
        if (r->side < 0 && col > b.left) {
            col = b.left - 1;
        }
        if (col < 0 || col >= e->w) {
            continue;
        }
        double light = ambience_clamp01(s->lmin * 0.85 + (s->lmax - s->lmin) * (0.3 + 0.6 * intensity));
        struct ambience_rgba c = ambience_hsl_to_rgb(musl_fmod(hue - 4 + 360, 360), ambience_clamp01(s->sat * 0.75), light);
        ambience_paint_max(&e->grid, floor_row, col, c);
        if (floor_row + 1 < e->h && intensity > 0.3) {
            struct ambience_rgba dim = {wp_scale(c.r, 0.75), wp_scale(c.g, 0.75), wp_scale(c.b, 0.75), c.a};
            ambience_paint_max(&e->grid, floor_row + 1, col, dim);
        }
        int trail = (int)round(2 + 3 * intensity);
        for (int t = 1; t <= trail; t++) {
            int tcol = col - r->side * t;
            if (tcol < 0 || tcol >= e->w) {
                continue;
            }
            double tfade = intensity * (1 - (double)t / (double)(trail + 1));
            if (tfade <= 0.05) {
                continue;
            }
            double tlight = ambience_clamp01(s->lmin + (s->lmax - s->lmin) * (0.2 + 0.5 * tfade));
            struct ambience_rgba tc =
                ambience_hsl_to_rgb(musl_fmod(hue - 8 + 360, 360), ambience_clamp01(s->sat * 0.65), tlight);
            ambience_paint_max(&e->grid, floor_row, tcol, tc);
        }
    }
}

static void wp_paint_pipe(struct water_pipe *e) {
    struct wp_pipe p = wp_pipe_at(e);
    double wall_hue = musl_fmod(e->s.pipe_hue + 360, 360);
    struct ambience_rgba body = ambience_hsl_to_rgb(wall_hue, 0.55, e->s.pipe_light);
    struct ambience_rgba rim = ambience_hsl_to_rgb(wall_hue, 0.45, ambience_clamp01(e->s.pipe_light * 1.5));
    struct ambience_rgba shade = ambience_hsl_to_rgb(wall_hue, 0.45, ambience_clamp01(e->s.pipe_light * 0.65));
    for (int y = 0; y <= p.lip; y++) {
        for (int x = p.left; x <= p.right; x++) {
            ambience_paint_max(&e->grid, y, x, x == p.left || x == p.right ? shade : body);
        }
    }
    for (int x = p.left; x <= p.right; x++) {
        ambience_paint_max(&e->grid, p.lip, x, rim);
    }
    if (p.lip + 1 < e->h) {
        for (int x = p.left - 1; x <= p.right + 1; x++) {
            ambience_paint_max(&e->grid, p.lip, x, rim);
        }
    }
}

static void wp_paint_droplets(struct water_pipe *e) {
    for (size_t i = 0; i < e->droplets_len; i++) {
        const struct wp_droplet *d = &e->droplets[i];
        double fade = ambience_clamp01((double)d->life / (double)ambience_imax(1, d->max_life));
        if (fade <= 0) {
            continue;
        }
        double scale = 0.3 + 0.7 * fade;
        struct ambience_rgba c = {
            wp_scale(d->color.r, scale), wp_scale(d->color.g, scale), wp_scale(d->color.b, scale), d->color.a};
        ambience_paint_max(&e->grid, (int)round(d->row), (int)round(d->col), c);
    }
}

static void wp_paint(struct water_pipe *e) {
    ambience_grid_clear(&e->grid);
    wp_paint_basin(e);
    wp_paint_pool(e);
    wp_paint_stream(e);
    wp_paint_impact(e);
    wp_paint_ripples(e);
    wp_paint_runoff(e);
    wp_paint_pipe(e);
    wp_paint_droplets(e);
}

// ---- lifetime

static void wp_init(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings) {
    struct water_pipe *e = self;
    e->a = a;
    e->w = w;
    e->h = h;
    ambience_grid_init(&e->grid, a, w, h);
    e->rng = ambience_rng_new(seed);
    memcpy(&e->s, settings, sizeof e->s);
    ambience_log_init(&e->log, a);
}

static void wp_drop_lists(struct water_pipe *e) {
    if (e->droplets != nullptr) {
        ALLOC_DROP(e->a, e->droplets, e->droplets_cap);
    }
    if (e->ripples != nullptr) {
        ALLOC_DROP(e->a, e->ripples, e->ripples_cap);
    }
    if (e->runoff != nullptr) {
        ALLOC_DROP(e->a, e->runoff, e->runoff_cap);
    }
    e->droplets = nullptr;
    e->ripples = nullptr;
    e->runoff = nullptr;
    e->droplets_len = e->droplets_cap = e->ripples_len = e->ripples_cap = e->runoff_len = e->runoff_cap = 0;
}

static void wp_free(void *self) {
    struct water_pipe *e = self;
    ambience_grid_drop(&e->grid);
    wp_drop_lists(e);
    ambience_log_drop(&e->log);
}

// A new size empties the grid until the next step; the same size changes nothing.
static void wp_resize(void *self, int w, int h) {
    struct water_pipe *e = self;
    if (w == e->w && h == e->h) {
        return;
    }
    e->w = w;
    e->h = h;
    ambience_grid_resize(&e->grid, w, h);
}

static void wp_configure(void *self, const void *settings) {
    struct water_pipe *e = self;
    memcpy(&e->s, settings, sizeof e->s);
}

static const void *wp_get_settings(void *self) {
    struct water_pipe *e = self;
    return &e->s;
}

static void wp_step(void *self) {
    struct water_pipe *e = self;
    e->tick++;
    int *counters[] = {&e->surge_ticks, &e->dry_ticks, &e->intro_ticks, &e->ending_ticks, &e->ripple_cooldown};
    for (size_t i = 0; i < sizeof counters / sizeof counters[0]; i++) {
        if (*counters[i] > 0) {
            (*counters[i])--;
        }
    }
    if (e->surge_ticks == 0 && ambience_rng_float(&e->rng) < e->s.surge_p) {
        e->surge_ticks = ambience_jitter_int(&e->rng, e->s.surge_dur, 0.3);
        ambience_log_add(&e->log, e->tick, STR("surge"), "started (dur=%d, x%.2f)", e->surge_ticks, e->s.surge_mult);
    }
    if (e->dry_ticks == 0 && ambience_rng_float(&e->rng) < e->s.dry_p) {
        e->dry_ticks = ambience_jitter_int(&e->rng, e->s.dry_dur, 0.3);
        ambience_log_add(&e->log, e->tick, STR("dry-up"), "started (dur=%d, x%.2f)", e->dry_ticks, e->s.dry_mult);
    }
    wp_update_fill(e);
    wp_step_droplets(e);
    wp_step_ripples(e);
    wp_step_runoff(e);
    wp_spawn_ripple(e);
    wp_spawn_runoff(e);
    wp_spawn_splatter(e);
    wp_paint(e);
}

static const struct ambience_grid *wp_frame(void *self) {
    struct water_pipe *e = self;
    return &e->grid;
}

// A fresh pour from a drip into a basin filled to intro_fill.
static void wp_start_intro(struct water_pipe *e) {
    e->ending_ticks = 0;
    e->ending_total = 0;
    e->ending_fade = 0;
    e->intro_total = e->s.intro_dur <= 0 ? 70 : e->s.intro_dur;
    e->intro_ticks = e->intro_total;
    e->fill = ambience_clamp01(e->s.intro_fill);
    e->ripple_cooldown = 1;
}

// The pour tapers over the fade, then the pool settles through the linger.
static void wp_start_ending(struct water_pipe *e) {
    e->intro_ticks = 0;
    e->intro_total = 0;
    e->ending_fade = e->s.ending_dur <= 0 ? 70 : e->s.ending_dur;
    e->ending_total = e->ending_fade + ambience_imax(0, e->s.ending_linger);
    if (e->ending_total < 1) {
        e->ending_total = e->ending_fade;
    }
    e->ending_ticks = e->ending_total;
}

static bool wp_trigger(void *self, str name) {
    struct water_pipe *e = self;
    if (str_eq(name, STR("surge"))) {
        e->surge_ticks = ambience_jitter_int(&e->rng, e->s.surge_dur, 0.3);
        ambience_log_add(&e->log, e->tick, STR("surge"), "triggered (dur=%d, x%.2f)", e->surge_ticks, e->s.surge_mult);
    } else if (str_eq(name, STR("dry-up"))) {
        e->dry_ticks = ambience_jitter_int(&e->rng, e->s.dry_dur, 0.3);
        ambience_log_add(&e->log, e->tick, STR("dry-up"), "triggered (dur=%d, x%.2f)", e->dry_ticks, e->s.dry_mult);
    } else if (str_eq(name, STR("intro"))) {
        wp_start_intro(e);
        ambience_log_add(&e->log, e->tick, STR("intro"), "started (dur=%d, drip=%.2f)", e->intro_total, e->s.intro_drip);
    } else if (str_eq(name, STR("ending"))) {
        wp_start_ending(e);
        ambience_log_add(&e->log, e->tick, STR("ending"), "started (fade=%d, linger=%d)", e->ending_fade,
                         e->ending_total - e->ending_fade);
    } else {
        return false;
    }
    return true;
}

// Not terminal: once the ending runs out the pour comes back.
static enum ambience_lifecycle wp_lifecycle(void *self) {
    struct water_pipe *e = self;
    if (e->intro_ticks > 0) {
        return ambience_lifecycle_intro;
    }
    if (e->ending_ticks > 0) {
        return ambience_lifecycle_ending;
    }
    return ambience_lifecycle_running;
}

// ---- the wire

static constexpr size_t wp_droplet_wire_bytes = sizeof(double[4]) + sizeof(int32_t[2]) + 3;
static constexpr size_t wp_ripple_wire_bytes = sizeof(double[3]) + sizeof(int32_t[2]) + sizeof(double);
static constexpr size_t wp_runoff_wire_bytes = sizeof(double[2]) + sizeof(int32_t[2]) + sizeof(double) + sizeof(int32_t);

// The Go's WaterPipeSnapshot, as both the snapshot and the persisted state carry it.
static void wp_put(void *self, struct buf *out) {
    struct water_pipe *e = self;
    ambience_put_i64(out, e->tick);
    ambience_put_i32(out, e->surge_ticks);
    ambience_put_i32(out, e->dry_ticks);
    ambience_put_i32(out, e->intro_ticks);
    ambience_put_i32(out, e->intro_total);
    ambience_put_i32(out, e->ending_ticks);
    ambience_put_i32(out, e->ending_total);
    ambience_put_i32(out, e->ending_fade);
    ambience_put_u8(out, wp_lifecycle(e));
    ambience_put_i32(out, e->ripple_cooldown);
    ambience_put_f64(out, e->fill);
    ambience_put_u64(out, e->rng.state);
    ambience_put_u32(out, (uint32_t)e->droplets_len);
    for (size_t i = 0; i < e->droplets_len; i++) {
        const struct wp_droplet *d = &e->droplets[i];
        ambience_put_f64(out, d->row);
        ambience_put_f64(out, d->col);
        ambience_put_f64(out, d->v_row);
        ambience_put_f64(out, d->v_col);
        ambience_put_i32(out, d->life);
        ambience_put_i32(out, d->max_life);
        ambience_put_u8(out, d->color.r);
        ambience_put_u8(out, d->color.g);
        ambience_put_u8(out, d->color.b);
    }
    ambience_put_u32(out, (uint32_t)e->ripples_len);
    for (size_t i = 0; i < e->ripples_len; i++) {
        const struct wp_ripple *r = &e->ripples[i];
        ambience_put_f64(out, r->col);
        ambience_put_f64(out, r->radius);
        ambience_put_f64(out, r->speed);
        ambience_put_i32(out, r->life);
        ambience_put_i32(out, r->max_life);
        ambience_put_f64(out, r->strength);
    }
    ambience_put_u32(out, (uint32_t)e->runoff_len);
    for (size_t i = 0; i < e->runoff_len; i++) {
        const struct wp_runoff *r = &e->runoff[i];
        ambience_put_f64(out, r->col);
        ambience_put_f64(out, r->vel);
        ambience_put_i32(out, r->life);
        ambience_put_i32(out, r->max_life);
        ambience_put_f64(out, r->strength);
        ambience_put_i32(out, r->side);
    }
}

// Reads what wp_put wrote, applying it only when all of it was there.
static bool wp_restore_state(struct water_pipe *e, struct ambience_wire *in) {
    struct water_pipe next = *e;
    next.tick = ambience_get_i64(in);
    next.surge_ticks = ambience_get_i32(in);
    next.dry_ticks = ambience_get_i32(in);
    next.intro_ticks = ambience_get_i32(in);
    next.intro_total = ambience_get_i32(in);
    next.ending_ticks = ambience_get_i32(in);
    next.ending_total = ambience_get_i32(in);
    next.ending_fade = ambience_get_i32(in);
    (void)ambience_get_u8(in); // the lifecycle, which the counters say
    next.ripple_cooldown = ambience_get_i32(in);
    next.fill = ambience_get_f64(in);
    uint64_t state = ambience_get_u64(in);
    size_t drops_n = ambience_get_count(in, wp_droplet_wire_bytes);
    struct wp_droplet *drops = drops_n == 0 ? nullptr : ALLOC(e->a, struct wp_droplet, drops_n);
    for (size_t i = 0; i < drops_n; i++) {
        struct wp_droplet *d = &drops[i];
        d->row = ambience_get_f64(in);
        d->col = ambience_get_f64(in);
        d->v_row = ambience_get_f64(in);
        d->v_col = ambience_get_f64(in);
        d->life = ambience_get_i32(in);
        d->max_life = ambience_get_i32(in);
        d->color.r = ambience_get_u8(in);
        d->color.g = ambience_get_u8(in);
        d->color.b = ambience_get_u8(in);
        d->color.a = 255;
    }
    size_t ripples_n = ambience_get_count(in, wp_ripple_wire_bytes);
    struct wp_ripple *ripples = ripples_n == 0 ? nullptr : ALLOC(e->a, struct wp_ripple, ripples_n);
    for (size_t i = 0; i < ripples_n; i++) {
        struct wp_ripple *r = &ripples[i];
        r->col = ambience_get_f64(in);
        r->radius = ambience_get_f64(in);
        r->speed = ambience_get_f64(in);
        r->life = ambience_get_i32(in);
        r->max_life = ambience_get_i32(in);
        r->strength = ambience_get_f64(in);
    }
    size_t runoff_n = ambience_get_count(in, wp_runoff_wire_bytes);
    struct wp_runoff *runoff = runoff_n == 0 ? nullptr : ALLOC(e->a, struct wp_runoff, runoff_n);
    for (size_t i = 0; i < runoff_n; i++) {
        struct wp_runoff *r = &runoff[i];
        r->col = ambience_get_f64(in);
        r->vel = ambience_get_f64(in);
        r->life = ambience_get_i32(in);
        r->max_life = ambience_get_i32(in);
        r->strength = ambience_get_f64(in);
        r->side = ambience_get_i32(in);
    }
    if (in->bad) {
        if (drops != nullptr) {
            ALLOC_DROP(e->a, drops, drops_n);
        }
        if (ripples != nullptr) {
            ALLOC_DROP(e->a, ripples, ripples_n);
        }
        if (runoff != nullptr) {
            ALLOC_DROP(e->a, runoff, runoff_n);
        }
        return false;
    }
    *e = next;
    wp_drop_lists(e);
    e->droplets = drops;
    e->droplets_len = e->droplets_cap = drops_n;
    e->ripples = ripples;
    e->ripples_len = e->ripples_cap = ripples_n;
    e->runoff = runoff;
    e->runoff_len = e->runoff_cap = runoff_n;
    if (state != 0) {
        ambience_rng_set_state(&e->rng, state);
    }
    return true;
}

// A snapshot restored is painted at once, as in the Go.
STATUS static enum status wp_restore_snapshot(void *self, struct ambience_wire *in, struct error *err) {
    (void)err;
    struct water_pipe *e = self;
    if (wp_restore_state(e, in)) {
        wp_paint(e);
    }
    return status_ok; // the envelope's check says what was cut short
}

// A persisted state restored is painted at the next step, as in the Go.
STATUS static enum status wp_restore_persisted(void *self, struct ambience_wire *in, struct error *err) {
    (void)err;
    (void)wp_restore_state(self, in);
    return status_ok;
}

static void wp_entropy(void *self, int64_t delta) {
    struct water_pipe *e = self;
    ambience_rng_mix(&e->rng, delta);
}

static int64_t wp_tick(void *self) {
    struct water_pipe *e = self;
    return e->tick;
}

static struct ambience_log *wp_log(void *self) {
    struct water_pipe *e = self;
    return &e->log;
}

const struct ambience_effect_def ambience_water_pipe = {
    .name = AMBIENCE_S("water-pipe"),
    .bare_zero = true,
    .knobs = wp_knobs,
    .knob_count = sizeof wp_knobs / sizeof wp_knobs[0],
    .settings_size = sizeof(struct wp_settings),
    .size = sizeof(struct water_pipe),
    .settle = wp_settle,
    .init = wp_init,
    .drop = wp_free,
    .resize = wp_resize,
    .step = wp_step,
    .frame = wp_frame,
    .trigger = wp_trigger,
    .settings = wp_get_settings,
    .configure = wp_configure,
    .snapshot = wp_put,
    .restore = wp_restore_snapshot,
    .persist = wp_put,
    .restore_persisted = wp_restore_persisted,
    .entropy = wp_entropy,
    .tick = wp_tick,
    .lifecycle = wp_lifecycle,
    .log = wp_log,
};
