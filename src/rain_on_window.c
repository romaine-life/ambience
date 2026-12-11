// Rain on window: one pane of glass with a blurred light behind it and a dark frame, and drops
// that bead up, swell, merge and run down it, leaving wet tracks that fade. Gusts push the runs
// sideways and quiet spells thin the beading; the ending lets every drop run off and dims the pane,
// holding it dim (the Go's sim/rain_on_window.go).
#include <stdlib.h>
#include <string.h>

#include "ambience_internal.h"

struct rw_settings {
    int intro_dur;
    double intro_density;
    int ending_dur, track_life;
    double nucleation, grow, critical, merge;
    int max_drops;
    double fall_speed, wind, wind_jit;
    double glow_hue, glow_sat, glow_light, glass_tint, frame, drop_contrast;
    double form_p, merge_p, fall_p, gust_p, quiet_p;
    int gust_dur;
    double gust_strength;
    int quiet_dur;
};

#define RW_KNOB(store, field, key, ...) AMBIENCE_KNOB_AS(store, struct rw_settings, field, key, __VA_ARGS__)

static const struct ambience_knob rw_knobs[] = {
    RW_KNOB(int, intro_dur, "intro_dur", "intro dur", spawn, "introduction", int, 30, 600, 10, 150, "intro",
            "Ticks spent ramping from a nearly dry pane into the resting rain cadence."),
    RW_KNOB(double, intro_density, "intro_density", "intro drops", spawn, "introduction", float, 0.05, 1, 0.05, 0.42, "",
            "How quickly first droplets appear during the intro ramp."),
    RW_KNOB(int, ending_dur, "ending_dur", "ending dur", end, "ending", int, 60, 900, 20, 260, "ending",
            "Ticks spent stopping new drops, letting existing drops finish, and fading the glow."),
    RW_KNOB(int, track_life, "track_life", "track life", end, "ending", int, 40, 480, 10, 190, "",
            "How long residual wet tracks remain visible after drops slide past."),
    RW_KNOB(double, nucleation, "nucleation", "nucleation", spawn, "droplets", float, 0.01, 0.7, 0.01, 0.16, "",
            "Per-tick chance that fresh beads appear on the pane."),
    RW_KNOB(double, grow, "grow", "growth", lever, "droplets", float, 0.006, 0.12, 0.002, 0.034, "",
            "Condensation rate: small droplets swell until gravity wins."),
    RW_KNOB(double, critical, "critical", "fall mass", lever, "droplets", float, 0.65, 3.6, 0.05, 1.75, "",
            "Droplet mass threshold where beads begin running downward."),
    RW_KNOB(double, merge, "merge", "merge reach", lever, "droplets", float, 0.65, 1.8, 0.05, 1.08, "",
            "Touch radius multiplier for combining adjacent droplets."),
    RW_KNOB(int, max_drops, "max_drops", "max drops", lever, "droplets", int, 20, 260, 5, 120, "",
            "Upper bound for live droplets before old tiny beads are culled."),
    RW_KNOB(double, fall_speed, "fall_speed", "fall speed", lever, "motion", float, 0.12, 1.8, 0.02, 0.56, "",
            "Base downward speed once droplets exceed the fall threshold."),
    RW_KNOB(double, wind, "wind", "wind", lever, "motion", float, -1.5, 1.5, 0.05, 0, "",
            "Steady sideways skew applied to falling tracks."),
    RW_KNOB(double, wind_jit, "wind_jit", "wind jitter", lever, "motion", float, 0, 0.9, 0.05, 0.18, "",
            "Per-drop variation in sideways drift."),
    RW_KNOB(double, glow_hue, "glow_hue", "glow hue", lever, "background", float, 20, 320, 1, 42, "",
            "Scene palette knob: amber interior through blue city-street glow."),
    RW_KNOB(double, glow_sat, "glow_sat", "glow sat", lever, "background", float, 0.05, 0.95, 0.01, 0.56, "",
            "Saturation of the blurred light behind the glass."),
    RW_KNOB(double, glow_light, "glow_light", "glow light", lever, "background", float, 0.08, 0.78, 0.01, 0.36, "",
            "Brightness of the diffuse background light field."),
    RW_KNOB(double, glass_tint, "glass_tint", "glass tint", lever, "background", float, 0.05, 0.8, 0.01, 0.32, "",
            "Cool film over the pane; higher values feel wetter and dimmer."),
    RW_KNOB(double, frame, "frame", "frame", lever, "background", float, 0.2, 0.9, 0.01, 0.62, "",
            "Darkness of the subtle window-frame silhouette."),
    RW_KNOB(double, drop_contrast, "drop_contrast", "drop contrast", lever, "background", float, 0.25, 1, 0.01, 0.72, "",
            "Brightness and rim contrast of the water beads."),
    RW_KNOB(double, form_p, "form_p", "drop form", event, "", float, 0, 0.004, 0.0001, 0, "drop-form",
            "Per-tick chance of a visible fresh nucleation beat."),
    RW_KNOB(double, merge_p, "merge_p", "drop merge", event, "", float, 0, 0.003, 0.0001, 0, "drop-merge",
            "Per-tick chance of forcing nearby droplets to combine."),
    RW_KNOB(double, fall_p, "fall_p", "drop fall", event, "", float, 0, 0.003, 0.0001, 0, "drop-fall",
            "Per-tick chance of a droplet crossing the gravity threshold."),
    RW_KNOB(double, gust_p, "gust_p", "wind gust", event, "", float, 0, 0.002, 0.0001, 0, "wind-gust",
            "Per-tick chance of a short sideways skew and edge-biased spawns."),
    RW_KNOB(double, quiet_p, "quiet_p", "quiet pane", event, "", float, 0, 0.002, 0.0001, 0, "quiet-pane",
            "Per-tick chance of a long sparse interval with few new drops."),
    RW_KNOB(int, gust_dur, "gust_dur", "gust dur", event_mod, "wind gust", int, 30, 480, 10, 150, "",
            "Typical duration of a wind-gust skew."),
    RW_KNOB(double, gust_strength, "gust_strength", "gust strength", event_mod, "wind gust", float, 0.15, 2.2, 0.05, 0.85, "",
            "Sideways push added during a wind gust."),
    RW_KNOB(int, quiet_dur, "quiet_dur", "quiet dur", event_mod, "quiet pane", int, 90, 1200, 30, 420, "",
            "Typical length of a sparse quiet-pane interval."),
};

// The Go's withDefaults. A wind jitter of 0 stays 0: it has no default.
static void rw_settle(void *settings) {
    struct rw_settings *s = settings;
    if (s->intro_dur <= 0) {
        s->intro_dur = 150;
    }
    s->intro_density = ambience_clamp01(s->intro_density <= 0 ? 0.42 : s->intro_density);
    if (s->ending_dur <= 0) {
        s->ending_dur = 260;
    }
    if (s->track_life <= 0) {
        s->track_life = 190;
    }
    s->nucleation = ambience_clamp01(s->nucleation <= 0 ? 0.16 : s->nucleation);
    if (s->grow <= 0) {
        s->grow = 0.034;
    }
    if (s->critical <= 0) {
        s->critical = 1.75;
    }
    if (s->merge <= 0) {
        s->merge = 1.08;
    }
    s->max_drops = s->max_drops <= 0 ? 120 : ambience_imax(4, ambience_imin(320, s->max_drops));
    if (s->fall_speed <= 0) {
        s->fall_speed = 0.56;
    }
    s->wind_jit = fmax(0, s->wind_jit);
    if (s->glow_hue == 0) {
        s->glow_hue = 42;
    }
    if (s->glow_sat <= 0) {
        s->glow_sat = 0.56;
    }
    if (s->glow_light <= 0) {
        s->glow_light = 0.36;
    }
    if (s->glass_tint <= 0) {
        s->glass_tint = 0.32;
    }
    if (s->frame <= 0) {
        s->frame = 0.62;
    }
    if (s->drop_contrast <= 0) {
        s->drop_contrast = 0.72;
    }
    s->form_p = fmax(0, s->form_p);
    s->merge_p = fmax(0, s->merge_p);
    s->fall_p = fmax(0, s->fall_p);
    s->gust_p = fmax(0, s->gust_p);
    s->quiet_p = fmax(0, s->quiet_p);
    if (s->gust_dur <= 0) {
        s->gust_dur = 150;
    }
    if (s->gust_strength <= 0) {
        s->gust_strength = 0.85;
    }
    if (s->quiet_dur <= 0) {
        s->quiet_dur = 420;
    }
}

struct rw_drop {
    double x, y, mass, radius, vx, vy;
    bool falling;
    int age;
};

// A wet track down the pane, fading over its life.
struct rw_track {
    double x, y0, y1, width, skew;
    int life, max_life;
};

// The backdrop is cached, as in the Go: it changes only with these.
struct rw_bg_key {
    int w, h;
    double level, light, hue, sat, tint;
};

static constexpr size_t rw_max_tracks = 260;

// Its counters, drops and tracks first: the tests read them.
struct rain_on_window {
    int64_t tick;
    int intro_ticks, intro_total;
    int ending_ticks, ending_total;
    bool ended;
    int quiet_ticks, gust_ticks;
    double gust_wind;
    int gust_bias;
    struct rw_drop *drops;
    size_t drops_len, drops_cap;
    struct rw_track *tracks;
    size_t tracks_len, tracks_cap;
    // The grid is stale: the next frame repaints it, so steps nobody looks at skip the paint.
    bool dirty;
    struct ambience_rgba *bg;
    size_t bg_len;
    struct rw_bg_key bg_key;
    struct allocator *a;
    int w, h;
    struct ambience_grid grid;
    struct ambience_rng rng;
    struct rw_settings s;
    struct ambience_log log;
};

static double rw_radius(double mass) {
    return 0.42 + sqrt(fmax(0.05, mass)) * 0.38;
}

static double rw_smoothstep(double v) {
    v = ambience_clamp01(v);
    return v * v * (3 - 2 * v);
}

static uint8_t rw_round_u8(double v) {
    return (uint8_t)round(v);
}

static struct ambience_rgba rw_blend(struct ambience_rgba base, struct ambience_rgba over, double alpha) {
    alpha = ambience_clamp01(alpha);
    double inv = 1 - alpha;
    return (struct ambience_rgba){
        rw_round_u8((double)base.r * inv + (double)over.r * alpha),
        rw_round_u8((double)base.g * inv + (double)over.g * alpha),
        rw_round_u8((double)base.b * inv + (double)over.b * alpha),
        255,
    };
}

static struct ambience_rgba rw_darken(struct ambience_rgba c, double alpha) {
    double scale = 1 - ambience_clamp01(alpha);
    return (struct ambience_rgba){
        rw_round_u8((double)c.r * scale), rw_round_u8((double)c.g * scale), rw_round_u8((double)c.b * scale), 255};
}

// ---- drops and tracks

static double rw_fall_velocity(const struct rain_on_window *e, double mass) {
    return e->s.fall_speed * (0.72 + sqrt(fmax(0.1, mass)) * 0.34);
}

static void rw_push_drop(struct rain_on_window *e, struct rw_drop d) {
    AMBIENCE_RESERVE(e->a, e->drops, e->drops_cap, e->drops_len + 1);
    e->drops[e->drops_len++] = d;
}

static void rw_remove_drop(struct rain_on_window *e, size_t i) {
    memmove(&e->drops[i], &e->drops[i + 1], (e->drops_len - i - 1) * sizeof e->drops[0]);
    e->drops_len--;
}

static void rw_add_track(struct rain_on_window *e, double x, double y0, double y1, double width, double skew) {
    if (y1 < y0) {
        double t = y0;
        y0 = y1;
        y1 = t;
    }
    int life = e->s.track_life;
    if (e->ending_ticks > 0 && e->ending_total > 0) {
        life = ambience_imin(life, ambience_imax(12, e->ending_ticks));
    }
    AMBIENCE_RESERVE(e->a, e->tracks, e->tracks_cap, e->tracks_len + 1);
    e->tracks[e->tracks_len++] = (struct rw_track){x, y0, y1, width, skew, life, life};
    if (e->tracks_len > rw_max_tracks) {
        size_t drop = e->tracks_len - rw_max_tracks;
        memmove(e->tracks, &e->tracks[drop], rw_max_tracks * sizeof e->tracks[0]);
        e->tracks_len = rw_max_tracks;
    }
}

static void rw_start_drop_fall(struct rain_on_window *e, size_t i) {
    if (i >= e->drops_len) {
        return;
    }
    struct rw_drop *d = &e->drops[i];
    d->falling = true;
    d->vy = rw_fall_velocity(e, d->mass);
    if (d->vx == 0 && e->s.wind_jit > 0) {
        d->vx = (ambience_rng_float(&e->rng) * 2 - 1) * e->s.wind_jit * 0.04;
    }
}

// A fresh bead somewhere off the frame's edge, nearer the gust's side while one blows.
static bool rw_spawn_drop(struct rain_on_window *e, bool intro) {
    if (e->w <= 0 || e->h <= 0 || e->drops_len >= (size_t)e->s.max_drops) {
        return false;
    }
    double margin_x = fmin(3, fmax(0, (double)(e->w - 1) / 8));
    double margin_y = fmin(2, fmax(0, (double)(e->h - 1) / 10));
    double x_min = margin_x;
    double x_max = fmax(x_min, (double)(e->w - 1) - margin_x);
    double y_min = margin_y;
    double y_max = fmax(y_min, (double)(e->h - 1) - margin_y);
    double x = x_min + ambience_rng_float(&e->rng) * (x_max - x_min);
    if (e->gust_bias != 0 && ambience_rng_float(&e->rng) < 0.72) {
        double edge = fmax(2, (double)e->w * 0.22);
        if (e->gust_bias < 0) {
            x = x_min + ambience_rng_float(&e->rng) * fmin(edge, x_max - x_min);
        } else {
            x = x_max - ambience_rng_float(&e->rng) * fmin(edge, x_max - x_min);
        }
    }
    double y = y_min + ambience_rng_float(&e->rng) * (y_max - y_min);
    double mass = 0.18 + ambience_rng_float(&e->rng) * 0.42;
    if (intro) {
        mass *= 0.55;
    }
    double wind_jit = 0;
    if (e->s.wind_jit > 0) {
        wind_jit = (ambience_rng_float(&e->rng) * 2 - 1) * e->s.wind_jit * 0.035;
    }
    rw_push_drop(e, (struct rw_drop){.x = x, .y = y, .mass = mass, .radius = rw_radius(mass), .vx = wind_jit});
    return true;
}

// The pane as it is first seen: beads of all sizes, some already running.
static void rw_seed_initial_pane(struct rain_on_window *e) {
    int target = ambience_imax(6, ambience_imin(e->s.max_drops / 3, ambience_imax(1, e->w * e->h / 420)));
    for (int i = 0; i < target; i++) {
        if (!rw_spawn_drop(e, false)) {
            break;
        }
        size_t idx = e->drops_len - 1;
        e->drops[idx].age = ambience_rng_intn(&e->rng, 90);
        e->drops[idx].mass = 0.28 + ambience_rng_float(&e->rng) * e->s.critical * 0.95;
        e->drops[idx].radius = rw_radius(e->drops[idx].mass);
        if (ambience_rng_float(&e->rng) < 0.22) {
            rw_start_drop_fall(e, idx);
            double trail = 1 + ambience_rng_float(&e->rng) * fmax(2, (double)e->h * 0.18);
            const struct rw_drop *d = &e->drops[idx];
            rw_add_track(e, d->x, d->y - trail, d->y, d->radius * 0.75, d->vx * 8);
        }
    }
}

// Two beads just touching, for a merge to have something to join.
static void rw_seed_touching_pair(struct rain_on_window *e) {
    if (e->drops_len + 2 > (size_t)e->s.max_drops) {
        return;
    }
    double x = 2 + ambience_rng_float(&e->rng) * fmax(1, (double)(e->w - 4));
    double y = 2 + ambience_rng_float(&e->rng) * fmax(1, (double)(e->h - 8));
    double mass = e->s.critical * 0.38;
    rw_push_drop(e, (struct rw_drop){.x = x, .y = y, .mass = mass, .radius = rw_radius(mass), .age = 8});
    rw_push_drop(e, (struct rw_drop){
                        .x = x + 0.7, .y = y + 0.15, .mass = mass * 0.9, .radius = rw_radius(mass * 0.9), .age = 6});
}

// The two as one: their mass summed, at their centre of mass.
static struct rw_drop rw_merged(struct rw_drop a, struct rw_drop b) {
    double mass = a.mass + b.mass;
    if (mass <= 0) {
        mass = 0.1;
    }
    return (struct rw_drop){
        .x = (a.x * a.mass + b.x * b.mass) / mass,
        .y = (a.y * a.mass + b.y * b.mass) / mass,
        .mass = mass,
        .radius = rw_radius(mass),
        .vx = (a.vx * a.mass + b.vx * b.mass) / mass,
        .vy = fmax(a.vy, b.vy),
        .falling = a.falling || b.falling,
        .age = ambience_imax(a.age, b.age),
    };
}

// Running drops slide and leave a track, those off the pane gone; beading ones swell, creep, and
// start to run once heavy enough.
static void rw_advance_drops(struct rain_on_window *e) {
    size_t kept = 0;
    for (size_t i = 0; i < e->drops_len; i++) {
        struct rw_drop d = e->drops[i];
        d.age++;
        if (d.falling) {
            double prev_y = d.y;
            double wind = (e->s.wind + e->gust_wind) * 0.055;
            d.x += wind + d.vx;
            d.y += d.vy;
            d.mass += e->s.grow * 0.18;
            d.radius = rw_radius(d.mass);
            rw_add_track(e, d.x, prev_y, d.y, fmax(0.65, d.radius * 0.82), wind * 8);
            if (d.y - d.radius <= (double)e->h + 2 && d.x >= -3 && d.x <= (double)e->w + 3) {
                e->drops[kept++] = d;
            }
            continue;
        }
        double grow_wave = 0.82 + 0.18 * musl_sin((double)d.age * 0.23 + d.x * 0.17 + d.y * 0.11);
        d.mass += e->s.grow * grow_wave;
        d.radius = rw_radius(d.mass);
        if (d.mass > e->s.critical * 0.72) {
            d.y += 0.012 + 0.018 * (d.mass / e->s.critical);
        }
        if (d.mass >= e->s.critical) {
            d.falling = true;
            d.vy = rw_fall_velocity(e, d.mass);
            ambience_log_add(&e->log, e->tick, STR("drop-fall"), "mass %.2f", d.mass);
        }
        e->drops[kept++] = d;
    }
    e->drops_len = kept;
}

static void rw_advance_tracks(struct rain_on_window *e) {
    size_t kept = 0;
    for (size_t i = 0; i < e->tracks_len; i++) {
        struct rw_track t = e->tracks[i];
        t.life--;
        if (t.life > 0) {
            e->tracks[kept++] = t;
        }
    }
    e->tracks_len = kept;
}

// Every pair close enough joins, the later into the earlier; a merge heavy enough runs.
static int rw_merge_touching(struct rain_on_window *e, bool log_events) {
    int merged = 0;
    for (size_t i = 0; i < e->drops_len; i++) {
        for (size_t j = i + 1; j < e->drops_len; j++) {
            struct rw_drop a = e->drops[i];
            struct rw_drop b = e->drops[j];
            double dx = a.x - b.x;
            double dy = a.y - b.y;
            double limit = (a.radius + b.radius) * e->s.merge;
            if (dx * dx + dy * dy > limit * limit) {
                continue;
            }
            e->drops[i] = rw_merged(a, b);
            if (e->drops[i].mass >= e->s.critical) {
                rw_start_drop_fall(e, i);
            }
            rw_remove_drop(e, j);
            merged++;
            j--;
        }
    }
    if (merged > 0 && log_events) {
        ambience_log_add(&e->log, e->tick, STR("drop-merge"), "%d contact%s", merged, merged == 1 ? "" : "s");
    }
    return merged;
}

// The closest two join, however far apart.
static bool rw_force_merge(struct rain_on_window *e) {
    if (e->drops_len < 2) {
        return false;
    }
    size_t best_i = 0;
    size_t best_j = 1;
    double best_d = INFINITY;
    for (size_t i = 0; i < e->drops_len; i++) {
        for (size_t j = i + 1; j < e->drops_len; j++) {
            double dx = e->drops[i].x - e->drops[j].x;
            double dy = e->drops[i].y - e->drops[j].y;
            double d = dx * dx + dy * dy;
            if (d < best_d) {
                best_d = d;
                best_i = i;
                best_j = j;
            }
        }
    }
    e->drops[best_i] = rw_merged(e->drops[best_i], e->drops[best_j]);
    if (e->drops[best_i].mass >= e->s.critical) {
        rw_start_drop_fall(e, best_i);
    }
    rw_remove_drop(e, best_j);
    ambience_log_add(&e->log, e->tick, STR("drop-merge"), "forced contact");
    return true;
}

// The heaviest bead, made heavy enough if it isn't, starts to run.
static void rw_force_fall(struct rain_on_window *e, const char *verb) {
    if (e->drops_len == 0) {
        (void)rw_spawn_drop(e, false);
    }
    if (e->drops_len == 0) {
        ambience_log_add(&e->log, e->tick, STR("drop-fall"), "skipped (full pane)");
        return;
    }
    size_t best = 0;
    for (size_t i = 0; i < e->drops_len; i++) {
        if (e->drops[i].mass > e->drops[best].mass) {
            best = i;
        }
    }
    if (e->drops[best].mass < e->s.critical) {
        e->drops[best].mass = e->s.critical * (1.02 + ambience_rng_float(&e->rng) * 0.18);
        e->drops[best].radius = rw_radius(e->drops[best].mass);
    }
    rw_start_drop_fall(e, best);
    ambience_log_add(&e->log, e->tick, STR("drop-fall"), "%s (mass %.2f)", verb, e->drops[best].mass);
}

static void rw_start_gust(struct rain_on_window *e, const char *verb) {
    int dur = ambience_jitter_int(&e->rng, e->s.gust_dur, 0.32);
    double sign = 1;
    if (ambience_rng_float(&e->rng) < 0.5) {
        sign = -1;
    }
    e->gust_ticks = dur;
    e->gust_wind = sign * e->s.gust_strength * (0.8 + ambience_rng_float(&e->rng) * 0.45);
    e->gust_bias = e->gust_wind < 0 ? -1 : 1;
    ambience_log_add(&e->log, e->tick, STR("wind-gust"), "%s (dur=%d, skew=%.2f)", verb, dur, e->gust_wind);
}

static void rw_start_quiet(struct rain_on_window *e, const char *verb) {
    int dur = ambience_jitter_int(&e->rng, e->s.quiet_dur, 0.28);
    e->quiet_ticks = dur;
    ambience_log_add(&e->log, e->tick, STR("quiet-pane"), "%s (dur=%d)", verb, dur);
}

// A dry pane, a few small beads on it, the rain coming on.
static void rw_start_intro(struct rain_on_window *e) {
    e->ended = false;
    e->ending_ticks = 0;
    e->ending_total = 0;
    e->quiet_ticks = 0;
    e->gust_ticks = 0;
    e->gust_wind = 0;
    e->gust_bias = 0;
    e->drops_len = 0;
    e->tracks_len = 0;
    e->intro_total = e->s.intro_dur;
    e->intro_ticks = e->intro_total;
    int seed = 1 + (int)round(e->s.intro_density * 6);
    for (int i = 0; i < seed; i++) {
        (void)rw_spawn_drop(e, true);
    }
}

// No new beads, and every drop sent running.
static void rw_start_ending(struct rain_on_window *e) {
    e->intro_ticks = 0;
    e->intro_total = 0;
    e->ending_total = e->s.ending_dur;
    e->ending_ticks = e->ending_total;
    e->quiet_ticks = e->ending_total;
    for (size_t i = 0; i < e->drops_len; i++) {
        rw_start_drop_fall(e, i);
    }
}

static void rw_roll_spawn(struct rain_on_window *e) {
    if (e->ending_ticks > 0 || e->ended) {
        return;
    }
    double prob = e->s.nucleation;
    if (e->intro_ticks > 0 && e->intro_total > 0) {
        double progress = 1 - (double)e->intro_ticks / (double)e->intro_total;
        prob *= 1.4 + e->s.intro_density * 3.0 * (1 - progress * 0.45);
    }
    if (e->quiet_ticks > 0) {
        prob *= 0.08;
    }
    if (prob > 0.95) {
        prob = 0.95;
    }
    if (ambience_rng_float(&e->rng) >= prob) {
        return;
    }
    int count = 1;
    if (prob > 0.32 && ambience_rng_float(&e->rng) < prob) {
        count++;
    }
    for (int i = 0; i < count; i++) {
        (void)rw_spawn_drop(e, false);
    }
}

static void rw_roll_events(struct rain_on_window *e) {
    if (e->ending_ticks > 0 || e->ended || e->intro_ticks > 0) {
        return;
    }
    const struct rw_settings *s = &e->s;
    if (s->form_p > 0 && ambience_rng_float(&e->rng) < s->form_p && rw_spawn_drop(e, false)) {
        ambience_log_add(&e->log, e->tick, STR("drop-form"), "rolled fresh bead");
    }
    if (s->merge_p > 0 && ambience_rng_float(&e->rng) < s->merge_p && rw_force_merge(e)) {
        ambience_log_add(&e->log, e->tick, STR("drop-merge"), "rolled contact");
    }
    if (s->fall_p > 0 && ambience_rng_float(&e->rng) < s->fall_p) {
        rw_force_fall(e, "rolled");
    }
    if (s->gust_p > 0 && ambience_rng_float(&e->rng) < s->gust_p) {
        rw_start_gust(e, "rolled");
    }
    if (s->quiet_p > 0 && ambience_rng_float(&e->rng) < s->quiet_p) {
        rw_start_quiet(e, "rolled");
    }
}

// Over the cap, the lightest beading drop goes first (the first drop if all are running).
static void rw_trim_drops(struct rain_on_window *e) {
    while (e->drops_len > (size_t)e->s.max_drops) {
        size_t worst = 0;
        for (size_t i = 0; i < e->drops_len; i++) {
            if (e->drops[i].falling) {
                continue;
            }
            if (e->drops[i].mass < e->drops[worst].mass || e->drops[worst].falling) {
                worst = i;
            }
        }
        rw_remove_drop(e, worst);
    }
}

// ---- painting

static double rw_background_level(const struct rain_on_window *e) {
    if (e->ended) {
        return 0.05;
    }
    double level = 1;
    if (e->intro_ticks > 0 && e->intro_total > 0) {
        double progress = 1 - (double)e->intro_ticks / (double)e->intro_total;
        level = 0.18 + 0.82 * rw_smoothstep(progress);
    }
    if (e->ending_ticks > 0 && e->ending_total > 0) {
        double progress = (double)e->ending_ticks / (double)e->ending_total;
        level = fmin(level, 0.06 + 0.94 * rw_smoothstep(progress));
    }
    return ambience_clamp01(level);
}

static double rw_blob_axis(double v, double c, double s) {
    double d = (v - c) / fmax(0.001, s);
    return musl_exp(-d * d * 2.4);
}

// The backdrop's three glow blobs, each split into its column and row factors (a Gaussian blob is
// the product of the two), so a w x h backdrop takes w + h exponentials per blob.
enum : uint8_t { rw_nx, rw_center_x, rw_side_x, rw_low_x, rw_axes };

static struct ambience_rgba rw_background_color(const struct rain_on_window *e, const double *col, const double *row,
                                                double level) {
    const struct rw_settings *s = &e->s;
    double nx = col[rw_nx];
    double ny = row[rw_nx];
    double center = col[rw_center_x] * row[rw_center_x];
    double side = col[rw_side_x] * row[rw_side_x];
    double low = col[rw_low_x] * row[rw_low_x];
    double vignette = 0.65 + 0.35 * (1 - musl_hypot(nx - 0.5, ny - 0.5) / 0.72);
    if (vignette < 0.45) {
        vignette = 0.45;
    }
    double light = s->glow_light * level * ambience_clamp01(0.16 + 0.72 * center + 0.42 * side + 0.26 * low) * vignette;
    double hue = s->glow_hue + 14 * side - 10 * ny + 6 * musl_sin(nx * AMBIENCE_PI);
    double sat = ambience_clamp01(s->glow_sat * (0.72 + 0.24 * center + 0.12 * side));
    struct ambience_rgba c = ambience_hsl_to_rgb(hue, sat, ambience_clamp01(light));
    struct ambience_rgba tint = ambience_hsl_to_rgb(210, 0.18, ambience_clamp01(0.035 + 0.095 * s->glass_tint * level));
    return rw_blend(c, tint, 0.18 + 0.25 * s->glass_tint);
}

static void rw_build_background(struct rain_on_window *e, double level) {
    size_t n = (size_t)e->w * (size_t)e->h;
    if (e->bg_len != n) {
        if (e->bg != nullptr) {
            ALLOC_DROP(e->a, e->bg, e->bg_len);
        }
        e->bg = ALLOC(e->a, struct ambience_rgba, n);
        e->bg_len = n;
    }
    double *cols = ALLOC(e->a, double, (size_t)e->w * rw_axes);
    double *rows = ALLOC(e->a, double, (size_t)e->h * rw_axes);
    for (int x = 0; x < e->w; x++) {
        double *c = &cols[(size_t)x * rw_axes];
        c[rw_nx] = e->w > 1 ? (double)x / (double)(e->w - 1) : 0;
        c[rw_center_x] = rw_blob_axis(c[rw_nx], 0.38, 0.42);
        c[rw_side_x] = rw_blob_axis(c[rw_nx], 0.77, 0.24);
        c[rw_low_x] = rw_blob_axis(c[rw_nx], 0.58, 0.52);
    }
    for (int y = 0; y < e->h; y++) {
        double *r = &rows[(size_t)y * rw_axes];
        r[rw_nx] = e->h > 1 ? (double)y / (double)(e->h - 1) : 0;
        r[rw_center_x] = rw_blob_axis(r[rw_nx], 0.46, 0.34);
        r[rw_side_x] = rw_blob_axis(r[rw_nx], 0.28, 0.18);
        r[rw_low_x] = rw_blob_axis(r[rw_nx], 0.76, 0.22);
    }
    for (int y = 0; y < e->h; y++) {
        for (int x = 0; x < e->w; x++) {
            e->bg[(size_t)y * (size_t)e->w + (size_t)x] =
                rw_background_color(e, &cols[(size_t)x * rw_axes], &rows[(size_t)y * rw_axes], level);
        }
    }
    ALLOC_DROP(e->a, cols, (size_t)e->w * rw_axes);
    ALLOC_DROP(e->a, rows, (size_t)e->h * rw_axes);
}

// The frame's border, its mullion, and on a tall enough pane its rail, darkened.
static void rw_paint_frame(struct rain_on_window *e) {
    int thick = ambience_imax(1, ambience_imin(e->w, e->h) / 28);
    int mid_x = e->w / 2;
    int mid_y = (int)round((double)e->h * 0.56);
    double alpha = ambience_clamp01(e->s.frame);
    for (int y = 0; y < e->h; y++) {
        for (int x = 0; x < e->w; x++) {
            bool on_border = x < thick || y < thick || x >= e->w - thick || y >= e->h - thick;
            bool on_mullion = abs(x - mid_x) <= thick / 2;
            bool on_rail = e->h >= 36 && abs(y - mid_y) <= thick / 2;
            if (!on_border && !on_mullion && !on_rail) {
                continue;
            }
            struct ambience_pixel *p = ambience_cell(&e->grid, x, y);
            p->c = rw_darken(p->c, alpha);
        }
    }
}

static void rw_paint_track(struct rain_on_window *e, const struct rw_track *t, double level) {
    if (t->max_life <= 0 || t->life <= 0) {
        return;
    }
    int y0 = ambience_imax(0, (int)floor(fmin(t->y0, t->y1)) - 1);
    int y1 = ambience_imin(e->h - 1, (int)ceil(fmax(t->y0, t->y1)) + 1);
    double span = fmax(1, t->y1 - t->y0);
    double life = (double)t->life / (double)t->max_life;
    double base_alpha = ambience_clamp01(0.28 * life * (0.4 + 0.6 * level));
    struct ambience_rgba col = ambience_hsl_to_rgb(205, 0.18, 0.72);
    double radius = fmax(0.55, t->width);
    for (int y = y0; y <= y1; y++) {
        double x = t->x + t->skew * (((double)y - t->y0) / span);
        int ix1 = (int)ceil(x + radius + 1);
        for (int ix = (int)floor(x - radius - 1); ix <= ix1; ix++) {
            if (ix < 0 || ix >= e->w) {
                continue;
            }
            double dist = fabs((double)ix - x);
            if (dist > radius + 0.8) {
                continue;
            }
            struct ambience_pixel *p = ambience_cell(&e->grid, ix, y);
            p->c = rw_blend(p->c, col, base_alpha * ambience_clamp01(1 - dist / (radius + 0.8)));
        }
    }
}

// A bead: a bright body, brighter at its upper left, with a dark rim below and about its edge.
static void rw_paint_drop(struct rain_on_window *e, const struct rw_drop *d, double level) {
    if (d->radius <= 0) {
        return;
    }
    double radius = fmax(0.65, d->radius);
    int x0 = (int)floor(d->x - radius - 1);
    int x1 = (int)ceil(d->x + radius + 1);
    int y0 = (int)floor(d->y - radius - 1);
    int y1 = (int)ceil(d->y + radius + 1);
    struct ambience_rgba shine = ambience_hsl_to_rgb(205, 0.22, 0.86);
    struct ambience_rgba rim = ambience_hsl_to_rgb(212, 0.28, 0.16);
    double contrast = e->s.drop_contrast;
    for (int y = y0; y <= y1; y++) {
        if (y < 0 || y >= e->h) {
            continue;
        }
        for (int x = x0; x <= x1; x++) {
            if (x < 0 || x >= e->w) {
                continue;
            }
            double dx = (double)x - d->x;
            double dy = (double)y - d->y;
            double dist = musl_hypot(dx, dy);
            if (dist > radius + 0.85) {
                continue;
            }
            double core = ambience_clamp01(1 - dist / (radius + 0.85));
            double alpha = core * (0.26 + 0.46 * contrast) * (0.55 + 0.45 * level);
            if (dx < 0 && dy < 0) {
                alpha += 0.20 * core * contrast;
            }
            struct ambience_pixel *p = ambience_cell(&e->grid, x, y);
            p->c = rw_blend(p->c, shine, ambience_clamp01(alpha));
            if (dist > radius * 0.58 || dy > radius * 0.22) {
                p->c = rw_blend(p->c, rim, ambience_clamp01(0.16 * core * contrast));
            }
        }
    }
}

static void rw_render(struct rain_on_window *e) {
    double level = rw_background_level(e);
    struct rw_bg_key key = {
        e->w, e->h, level, e->s.glow_light, e->s.glow_hue, e->s.glow_sat, e->s.glass_tint,
    };
    const struct rw_bg_key *k = &e->bg_key;
    bool same = k->w == key.w && k->h == key.h && k->level == key.level && k->light == key.light &&
                k->hue == key.hue && k->sat == key.sat && k->tint == key.tint;
    if (!same || e->bg_len != (size_t)e->w * (size_t)e->h) {
        rw_build_background(e, level);
        e->bg_key = key;
    }
    for (int y = 0; y < e->h; y++) {
        for (int x = 0; x < e->w; x++) {
            *ambience_cell(&e->grid, x, y) =
                (struct ambience_pixel){.filled = true, .c = e->bg[(size_t)y * (size_t)e->w + (size_t)x]};
        }
    }
    rw_paint_frame(e);
    for (size_t i = 0; i < e->tracks_len; i++) {
        rw_paint_track(e, &e->tracks[i], level);
    }
    for (size_t i = 0; i < e->drops_len; i++) {
        rw_paint_drop(e, &e->drops[i], level);
    }
}

// ---- lifetime

static void rw_init(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings) {
    struct rain_on_window *e = self;
    e->a = a;
    e->w = ambience_imax(1, w);
    e->h = ambience_imax(1, h);
    ambience_grid_init(&e->grid, a, e->w, e->h);
    e->rng = ambience_rng_new(seed);
    memcpy(&e->s, settings, sizeof e->s);
    ambience_log_init(&e->log, a);
    rw_seed_initial_pane(e);
    e->dirty = true;
}

static void rw_drop_lists(struct rain_on_window *e) {
    if (e->drops != nullptr) {
        ALLOC_DROP(e->a, e->drops, e->drops_cap);
    }
    if (e->tracks != nullptr) {
        ALLOC_DROP(e->a, e->tracks, e->tracks_cap);
    }
    e->drops = nullptr;
    e->tracks = nullptr;
    e->drops_len = e->drops_cap = e->tracks_len = e->tracks_cap = 0;
}

static void rw_free(void *self) {
    struct rain_on_window *e = self;
    ambience_grid_drop(&e->grid);
    rw_drop_lists(e);
    if (e->bg != nullptr) {
        ALLOC_DROP(e->a, e->bg, e->bg_len);
    }
    ambience_log_drop(&e->log);
}

static void rw_resize(void *self, int w, int h) {
    struct rain_on_window *e = self;
    e->w = ambience_imax(1, w);
    e->h = ambience_imax(1, h);
    ambience_grid_resize(&e->grid, e->w, e->h);
    e->dirty = true;
}

// New settings carry to the drops: their size, and a running drop's speed.
static void rw_configure(void *self, const void *settings) {
    struct rain_on_window *e = self;
    memcpy(&e->s, settings, sizeof e->s);
    for (size_t i = 0; i < e->drops_len; i++) {
        struct rw_drop *d = &e->drops[i];
        d->radius = rw_radius(d->mass);
        if (d->falling) {
            d->vy = rw_fall_velocity(e, d->mass);
        }
    }
    e->dirty = true;
}

static const void *rw_get_settings(void *self) {
    struct rain_on_window *e = self;
    return &e->s;
}

static void rw_step(void *self) {
    struct rain_on_window *e = self;
    e->tick++;
    e->dirty = true;
    if (e->ended) {
        return;
    }
    if (e->intro_ticks > 0) {
        e->intro_ticks--;
    }
    if (e->ending_ticks > 0) {
        e->ending_ticks--;
        if (e->ending_ticks == 0) {
            e->ended = true;
            e->drops_len = 0;
            e->tracks_len = 0;
            e->quiet_ticks = 0;
            e->gust_ticks = 0;
            e->gust_wind = 0;
            e->gust_bias = 0;
            ambience_log_add(&e->log, e->tick, STR("ending"), "terminal dim pane");
            return;
        }
    }
    if (e->quiet_ticks > 0) {
        e->quiet_ticks--;
    }
    if (e->gust_ticks > 0) {
        e->gust_ticks--;
        if (e->gust_ticks == 0) {
            e->gust_wind = 0;
            e->gust_bias = 0;
        }
    }
    rw_advance_tracks(e);
    rw_advance_drops(e);
    (void)rw_merge_touching(e, true);
    rw_roll_spawn(e);
    rw_roll_events(e);
    rw_trim_drops(e);
}

static const struct ambience_grid *rw_frame(void *self) {
    struct rain_on_window *e = self;
    if (e->dirty) {
        rw_render(e);
        e->dirty = false;
    }
    return &e->grid;
}

static bool rw_trigger(void *self, str name) {
    struct rain_on_window *e = self;
    if (str_eq(name, STR("drop-form"))) {
        int n = 2 + ambience_rng_intn(&e->rng, 3);
        int made = 0;
        for (int i = 0; i < n; i++) {
            made += rw_spawn_drop(e, false) ? 1 : 0;
        }
        ambience_log_add(&e->log, e->tick, STR("drop-form"), "%d new droplets", made);
    } else if (str_eq(name, STR("drop-merge"))) {
        if (!rw_force_merge(e)) {
            rw_seed_touching_pair(e);
            (void)rw_force_merge(e);
        }
    } else if (str_eq(name, STR("drop-fall"))) {
        rw_force_fall(e, "triggered");
    } else if (str_eq(name, STR("wind-gust"))) {
        rw_start_gust(e, "triggered");
    } else if (str_eq(name, STR("quiet-pane"))) {
        rw_start_quiet(e, "triggered");
    } else if (str_eq(name, STR("intro"))) {
        rw_start_intro(e);
        ambience_log_add(&e->log, e->tick, STR("intro"), "dry pane ramp (dur=%d)", e->intro_total);
    } else if (str_eq(name, STR("ending"))) {
        rw_start_ending(e);
        ambience_log_add(&e->log, e->tick, STR("ending"), "fade and drain (dur=%d)", e->ending_total);
    } else {
        return false;
    }
    e->dirty = true;
    return true;
}

static enum ambience_lifecycle rw_lifecycle(void *self) {
    struct rain_on_window *e = self;
    if (e->intro_ticks > 0) {
        return ambience_lifecycle_intro;
    }
    if (e->ending_ticks > 0) {
        return ambience_lifecycle_ending;
    }
    if (e->ended) {
        return ambience_lifecycle_ended;
    }
    return ambience_lifecycle_running;
}

// ---- the wire

static constexpr size_t rw_drop_wire_bytes = sizeof(double[6]) + 1 + 4;
static constexpr size_t rw_track_wire_bytes = sizeof(double[5]) + sizeof(int32_t[2]);

// The Go's RainOnWindowSnapshot, as both the snapshot and the persisted state carry it.
static void rw_put(void *self, struct buf *out) {
    struct rain_on_window *e = self;
    ambience_put_i64(out, e->tick);
    ambience_put_u8(out, rw_lifecycle(e));
    ambience_put_i32(out, e->intro_ticks);
    ambience_put_i32(out, e->intro_total);
    ambience_put_i32(out, e->ending_ticks);
    ambience_put_i32(out, e->ending_total);
    ambience_put_u8(out, e->ended);
    ambience_put_i32(out, e->quiet_ticks);
    ambience_put_i32(out, e->gust_ticks);
    ambience_put_f64(out, e->gust_wind);
    ambience_put_i32(out, e->gust_bias);
    ambience_put_u64(out, e->rng.state);
    ambience_put_u32(out, (uint32_t)e->drops_len);
    for (size_t i = 0; i < e->drops_len; i++) {
        const struct rw_drop *d = &e->drops[i];
        ambience_put_f64(out, d->x);
        ambience_put_f64(out, d->y);
        ambience_put_f64(out, d->mass);
        ambience_put_f64(out, d->radius);
        ambience_put_f64(out, d->vx);
        ambience_put_f64(out, d->vy);
        ambience_put_u8(out, d->falling);
        ambience_put_i32(out, d->age);
    }
    ambience_put_u32(out, (uint32_t)e->tracks_len);
    for (size_t i = 0; i < e->tracks_len; i++) {
        const struct rw_track *t = &e->tracks[i];
        ambience_put_f64(out, t->x);
        ambience_put_f64(out, t->y0);
        ambience_put_f64(out, t->y1);
        ambience_put_f64(out, t->width);
        ambience_put_f64(out, t->skew);
        ambience_put_i32(out, t->life);
        ambience_put_i32(out, t->max_life);
    }
}

// Reads what rw_put wrote, applying it only when all of it was there.
STATUS static enum status rw_restore(void *self, struct ambience_wire *in, struct error *err) {
    (void)err;
    struct rain_on_window *e = self;
    struct rain_on_window next = *e;
    next.tick = ambience_get_i64(in);
    bool ended_phase = ambience_get_u8(in) == ambience_lifecycle_ended;
    next.intro_ticks = ambience_get_i32(in);
    next.intro_total = ambience_get_i32(in);
    next.ending_ticks = ambience_get_i32(in);
    next.ending_total = ambience_get_i32(in);
    next.ended = ambience_get_u8(in) != 0 || ended_phase;
    next.quiet_ticks = ambience_get_i32(in);
    next.gust_ticks = ambience_get_i32(in);
    next.gust_wind = ambience_get_f64(in);
    next.gust_bias = ambience_get_i32(in);
    uint64_t state = ambience_get_u64(in);
    size_t drops_n = ambience_get_count(in, rw_drop_wire_bytes);
    struct rw_drop *drops = drops_n == 0 ? nullptr : ALLOC(e->a, struct rw_drop, drops_n);
    for (size_t i = 0; i < drops_n; i++) {
        struct rw_drop *d = &drops[i];
        d->x = ambience_get_f64(in);
        d->y = ambience_get_f64(in);
        d->mass = ambience_get_f64(in);
        d->radius = ambience_get_f64(in);
        d->vx = ambience_get_f64(in);
        d->vy = ambience_get_f64(in);
        d->falling = ambience_get_u8(in) != 0;
        d->age = ambience_get_i32(in);
        if (d->radius <= 0) {
            d->radius = rw_radius(d->mass);
        }
    }
    size_t tracks_n = ambience_get_count(in, rw_track_wire_bytes);
    struct rw_track *tracks = tracks_n == 0 ? nullptr : ALLOC(e->a, struct rw_track, tracks_n);
    for (size_t i = 0; i < tracks_n; i++) {
        struct rw_track *t = &tracks[i];
        t->x = ambience_get_f64(in);
        t->y0 = ambience_get_f64(in);
        t->y1 = ambience_get_f64(in);
        t->width = ambience_get_f64(in);
        t->skew = ambience_get_f64(in);
        t->life = ambience_get_i32(in);
        t->max_life = ambience_get_i32(in);
    }
    if (in->bad) {
        if (drops != nullptr) {
            ALLOC_DROP(e->a, drops, drops_n);
        }
        if (tracks != nullptr) {
            ALLOC_DROP(e->a, tracks, tracks_n);
        }
        return status_ok; // the envelope's check says what was cut short
    }
    *e = next;
    rw_drop_lists(e);
    e->drops = drops;
    e->drops_len = e->drops_cap = drops_n;
    e->tracks = tracks;
    e->tracks_len = e->tracks_cap = tracks_n;
    if (state != 0) {
        ambience_rng_set_state(&e->rng, state);
    }
    e->dirty = true;
    return status_ok;
}

static void rw_entropy(void *self, int64_t delta) {
    struct rain_on_window *e = self;
    ambience_rng_mix(&e->rng, delta);
}

static int64_t rw_tick(void *self) {
    struct rain_on_window *e = self;
    return e->tick;
}

static struct ambience_log *rw_log(void *self) {
    struct rain_on_window *e = self;
    return &e->log;
}

const struct ambience_effect_def ambience_rain_on_window = {
    .name = AMBIENCE_S("rain-on-window"),
    .ending_terminal = true,
    .bare_zero = true,
    .knobs = rw_knobs,
    .knob_count = sizeof rw_knobs / sizeof rw_knobs[0],
    .settings_size = sizeof(struct rw_settings),
    .size = sizeof(struct rain_on_window),
    .settle = rw_settle,
    .init = rw_init,
    .drop = rw_free,
    .resize = rw_resize,
    .step = rw_step,
    .frame = rw_frame,
    .trigger = rw_trigger,
    .settings = rw_get_settings,
    .configure = rw_configure,
    .snapshot = rw_put,
    .restore = rw_restore,
    .persist = rw_put,
    .restore_persisted = rw_restore,
    .entropy = rw_entropy,
    .tick = rw_tick,
    .lifecycle = rw_lifecycle,
    .log = rw_log,
};
