// Dust: motes drifting sideways across a faint haze band, each trailing a short fading streak,
// with gusts that sweep a band of rows faster, calms that thin the field, an intro that builds it
// from thin residue behind a first gust, and an ending that tapers it back (the Go's sim/dust.go).
#include <string.h>

#include "ambience_internal.h"

struct dust_settings {
    int intro_dur;
    double intro_haze, intro_push;
    int ending_dur, ending_linger;
    double ending_residue;
    double drift, wander;
    int spawn_every, spawn_burst, max_dust, trail;
    double fade, hue, hue_spread, saturation, lightness_min, lightness_max;
    int layers;
    double layer_balance;
    double gust_chance, calm_chance;
    int gust_dur;
    double gust_mult, gust_front;
    int calm_dur;
    double calm_mult;
};

#define DUST_KNOB(store, field, key, ...) AMBIENCE_KNOB_AS(store, struct dust_settings, field, key, __VA_ARGS__)

static const struct ambience_knob dust_knobs[] = {
    DUST_KNOB(int, intro_dur, "intro_dur", "intro dur", spawn, "introduction", int, 10, 240, 5, 60, "intro",
            "Ticks spent building from thin residue into a readable drifting dust field."),
    DUST_KNOB(double, intro_haze, "intro_haze", "intro haze", spawn, "introduction", float, 0.02, 0.9, 0.02, 0.12, "",
            "Starting dust-density fraction during the intro before the full field arrives."),
    DUST_KNOB(double, intro_push, "intro_push", "first-hit x", spawn, "introduction", float, 0.2, 3, 0.05, 1.5, "",
            "Strength of the first gust front that establishes motion when intro fires."),
    DUST_KNOB(int, ending_dur, "ending_dur", "ending dur", end, "ending", int, 10, 240, 5, 60, "ending",
            "Ticks spent tapering the dust field back toward thin residue."),
    DUST_KNOB(int, ending_linger, "ending_linger", "ending linger", end, "ending", int, 0, 120, 5, 20, "",
            "Extra quiet ticks after the taper so the last streaks can drift out."),
    DUST_KNOB(double, ending_residue, "ending_residue", "residue", end, "ending", float, 0, 0.8, 0.02, 0.08, "",
            "How much dust haze remains at the end of the outro instead of dropping to black."),
    DUST_KNOB(double, drift, "drift", "drift", lever, "motion", float, -2.5, 2.5, 0.05, 0.45, "",
            "Base horizontal carry. Positive drifts right, negative drifts left."),
    DUST_KNOB(double, wander, "wander", "wander", lever, "motion", float, 0.05, 1, 0.05, 0.35, "",
            "Random jitter in the dust motion. Higher values loosen the field into rougher air."),
    DUST_KNOB(int, spawn_every, "spawn", "spawn 1/", lever, "density", int, 1, 20, 1, 4, "",
            "One-in-N roll for a new dust burst each tick while under the particle cap."),
    DUST_KNOB(int, spawn_burst, "burst", "burst max", lever, "density", int, 1, 8, 1, 2, "",
            "Maximum motes emitted per successful spawn roll."),
    DUST_KNOB(int, max_dust, "max", "max motes", lever, "density", int, 4, 160, 1, 56, "",
            "Maximum number of live dust motes drifting across the field."),
    DUST_KNOB(int, trail, "trail", "trail", lever, "shape", int, 1, 8, 1, 3, "",
            "Pixels painted behind each mote along its current motion vector."),
    DUST_KNOB(double, fade, "fade", "fade", lever, "shape", float, 0.35, 1, 0.01, 0.72, "",
            "Brightness multiplier down each dust trail. Lower values give a softer tail."),
    DUST_KNOB(double, hue, "hue", "hue", lever, "color", float, 8, 80, 1, 32, "",
            "Base dust hue. Lower values warm toward rust; higher values lean pale straw."),
    DUST_KNOB(double, hue_spread, "hue_sp", "hue spread", lever, "color", float, 0, 40, 1, 10, "",
            "Variation in dust color across the field and haze."),
    DUST_KNOB(double, saturation, "sat", "saturation", lever, "color", float, 0.05, 1, 0.01, 0.35, "",
            "Overall color saturation of the dust."),
    DUST_KNOB(double, lightness_min, "lmin", "light min", lever, "color", float, 0.05, 0.8, 0.01, 0.32, "",
            "Minimum lightness used for the haze and dimmer motes."),
    DUST_KNOB(double, lightness_max, "lmax", "light max", lever, "color", float, 0.05, 0.95, 0.01, 0.72, "",
            "Maximum lightness used for the brightest dust streaks."),
    DUST_KNOB(int, layers, "layers", "layers", lever, "depth", int, 1, 2, 1, 2, "",
            "1 = single layer. 2 = adds a dimmer background layer for more atmospheric depth."),
    DUST_KNOB(double, layer_balance, "lbal", "bg balance", lever, "depth", float, 0.05, 0.95, 0.05, 0.45, "",
            "Fraction of dust motes assigned to the background layer when layers=2."),
    DUST_KNOB(double, gust_chance, "gust_p", "gust", event, "", float, 0, 0.02, 0.0005, 0, "gust",
            "Per-tick chance of a stronger gust front sweeping through the field."),
    DUST_KNOB(double, calm_chance, "calm_p", "calm", event, "", float, 0, 0.02, 0.0005, 0, "calm",
            "Per-tick chance of a quieter low-density stretch."),
    DUST_KNOB(int, gust_dur, "gust_dur", "gust dur", event_mod, "gust", int, 10, 240, 5, 50, "",
            "Typical gust duration in ticks (jittered by +/-30%)."),
    DUST_KNOB(double, gust_mult, "gust_mult", "gust x", event_mod, "gust", float, 1.05, 4, 0.05, 1.8, "",
            "Strength multiplier applied to the gust's lateral push."),
    DUST_KNOB(double, gust_front, "gust_front", "front width", event_mod, "gust", float, 4, 60, 1, 18, "",
            "Vertical thickness of the active gust front band."),
    DUST_KNOB(int, calm_dur, "calm_dur", "calm dur", event_mod, "calm", int, 10, 240, 5, 65, "",
            "Duration of the calmer low-density window."),
    DUST_KNOB(double, calm_mult, "calm_mult", "calm x", event_mod, "calm", float, 0.1, 1, 0.05, 0.4, "",
            "Density multiplier applied while calm is active."),
};

struct dust_mote {
    double row, col, v_row, v_col;
    int life, max_life, trail;
    struct ambience_rgba color;
    bool background;
};

// Its counters and motes first: the tests read them.
struct dust {
    int64_t tick;
    int gust_ticks, calm_ticks;
    double gust_center, gust_push;
    int intro_ticks, intro_total;
    int ending_ticks, ending_total, ending_fade;
    struct dust_mote *motes;
    size_t motes_len, motes_cap;
    struct allocator *a;
    int w, h;
    struct ambience_grid grid;
    // The grid is stale: the next frame paints it from the state, so steps nobody looks at skip
    // the full-screen paint.
    bool dirty;
    struct ambience_rng rng;
    struct dust_settings settings;
    struct ambience_log log;
};

static void dust_settle(void *settings) {
    struct dust_settings *s = settings;
    if (s->intro_dur == 0 && s->intro_haze == 0 && s->intro_push == 0) {
        s->intro_dur = 60;
        s->intro_haze = 0.12;
        s->intro_push = 1.5;
    } else {
        if (s->intro_dur <= 0) {
            s->intro_dur = 60;
        }
        s->intro_haze = fmax(0, s->intro_haze);
        if (s->intro_push <= 0) {
            s->intro_push = 1.5;
        }
    }
    s->intro_haze = ambience_clamp01(s->intro_haze);
    if (s->ending_dur == 0 && s->ending_linger == 0 && s->ending_residue == 0) {
        s->ending_dur = 60;
        s->ending_linger = 20;
        s->ending_residue = 0.08;
    } else {
        if (s->ending_dur <= 0) {
            s->ending_dur = 60;
        }
        s->ending_linger = ambience_imax(0, s->ending_linger);
        s->ending_residue = fmax(0, s->ending_residue);
    }
    s->ending_residue = ambience_clamp01(s->ending_residue);
    if (s->drift == 0) {
        s->drift = 0.45;
    }
    if (s->wander <= 0) {
        s->wander = 0.35;
    }
    if (s->spawn_every <= 0) {
        s->spawn_every = 4;
    }
    if (s->spawn_burst <= 0) {
        s->spawn_burst = 2;
    }
    if (s->max_dust <= 0) {
        s->max_dust = 56;
    }
    if (s->trail <= 0) {
        s->trail = 3;
    }
    if (s->fade <= 0) {
        s->fade = 0.72;
    }
    if (s->hue == 0) {
        s->hue = 32;
    }
    if (s->hue_spread <= 0) {
        s->hue_spread = 10;
    }
    if (s->saturation <= 0) {
        s->saturation = 0.35;
    }
    if (s->lightness_min <= 0) {
        s->lightness_min = 0.32;
    }
    if (s->lightness_max <= 0) {
        s->lightness_max = 0.72;
    }
    if (s->lightness_max < s->lightness_min) {
        double t = s->lightness_min;
        s->lightness_min = s->lightness_max;
        s->lightness_max = t;
    }
    if (s->layers <= 0) {
        s->layers = 2;
    }
    if (s->layer_balance <= 0) {
        s->layer_balance = 0.45;
    }
    if (s->gust_dur <= 0) {
        s->gust_dur = 50;
    }
    if (s->gust_mult <= 0) {
        s->gust_mult = 1.8;
    }
    if (s->gust_front <= 0) {
        s->gust_front = 18;
    }
    if (s->calm_dur <= 0) {
        s->calm_dur = 65;
    }
    if (s->calm_mult <= 0) {
        s->calm_mult = 0.4;
    }
}

static void dust_init(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings) {
    struct dust *d = self;
    d->a = a;
    d->w = w;
    d->h = h;
    ambience_grid_init(&d->grid, a, w, h);
    d->rng = ambience_rng_new(seed);
    memcpy(&d->settings, settings, sizeof d->settings);
    ambience_log_init(&d->log, a);
    d->gust_center = (double)h * 0.5;
}

static void dust_drop_motes(struct dust *d) {
    if (d->motes != nullptr) {
        ALLOC_DROP(d->a, d->motes, d->motes_cap);
    }
    d->motes = nullptr;
    d->motes_len = d->motes_cap = 0;
}

static void dust_drop(void *self) {
    struct dust *d = self;
    ambience_grid_drop(&d->grid);
    dust_drop_motes(d);
    ambience_log_drop(&d->log);
}

// A fresh empty grid, left as it is until the next step marks it stale (as the Go's Resize leaves
// it); a gust row off the new grid moves to its middle.
static void dust_resize(void *self, int w, int h) {
    struct dust *d = self;
    if (w <= 0 || h <= 0 || (w == d->w && h == d->h)) {
        return;
    }
    d->w = w;
    d->h = h;
    ambience_grid_resize(&d->grid, w, h);
    if (d->gust_center >= (double)h) {
        d->gust_center = (double)h * 0.5;
    }
}

// A changed drift carries the motes already in the air with it.
static void dust_configure(void *self, const void *settings) {
    struct dust *d = self;
    const struct dust_settings *next = settings;
    if (next->drift != d->settings.drift) {
        double delta = next->drift - d->settings.drift;
        for (size_t i = 0; i < d->motes_len; i++) {
            double scale = d->motes[i].background ? 0.72 : 1.0;
            d->motes[i].v_col += delta * scale;
        }
    }
    memcpy(&d->settings, settings, sizeof d->settings);
}

static void dust_start_gust(struct dust *d, double mult) {
    d->gust_ticks = ambience_jitter_int(&d->rng, d->settings.gust_dur, 0.3);
    d->gust_center = d->h > 1 ? ambience_rng_float(&d->rng) * (double)(d->h - 1) : 0;
    double dir = d->settings.drift;
    if (fabs(dir) < 0.05) {
        dir = 0.35;
        if (ambience_rng_float(&d->rng) < 0.5) {
            dir = -dir;
        }
    }
    double sign = dir < 0 ? -1.0 : 1.0;
    d->gust_push = sign * fmax(0.18, fabs(dir)) * mult * (0.7 + ambience_rng_float(&d->rng) * 0.6);
}

static void dust_start_intro(struct dust *d) {
    d->calm_ticks = 0;
    d->gust_ticks = 0;
    d->gust_push = 0;
    d->motes_len = 0;
    d->ending_ticks = 0;
    d->ending_total = 0;
    d->ending_fade = 0;
    d->intro_total = d->settings.intro_dur > 0 ? d->settings.intro_dur : 60;
    d->intro_ticks = d->intro_total;
    dust_start_gust(d, fmax(0.2, d->settings.intro_push));
}

static void dust_start_ending(struct dust *d) {
    d->intro_ticks = 0;
    d->intro_total = 0;
    d->calm_ticks = 0;
    d->gust_ticks = 0;
    d->gust_push = 0;
    d->ending_fade = d->settings.ending_dur > 0 ? d->settings.ending_dur : 60;
    int linger = ambience_imax(0, d->settings.ending_linger);
    d->ending_total = d->ending_fade + linger;
    if (d->ending_total < 1) {
        d->ending_total = d->ending_fade;
    }
    d->ending_ticks = d->ending_total;
}

// How thick the field runs: thicker in a gust, thinner in a calm, building through the intro and
// tapering through the ending, never below 0.05.
static double dust_density(const struct dust *d) {
    const struct dust_settings *s = &d->settings;
    double level = 1.0;
    if (d->gust_ticks > 0) {
        level *= 1.25;
    }
    if (d->calm_ticks > 0) {
        level *= s->calm_mult;
    }
    if (d->intro_ticks > 0) {
        double progress = ambience_phase_progress(d->intro_total, d->intro_ticks);
        level *= s->intro_haze + (1 - s->intro_haze) * progress;
    }
    if (d->ending_ticks > 0) {
        double progress = ambience_phase_progress(d->ending_total, d->ending_ticks);
        level *= 1 - (1 - s->ending_residue) * progress;
    }
    return fmax(0.05, level);
}

// How much the gust carries a row: 1 at its centre, falling to 0 at the edge of its front.
static double dust_gust_at(const struct dust *d, double row) {
    if (d->gust_ticks <= 0) {
        return 0;
    }
    double half = fmax(2, d->settings.gust_front * 0.5);
    double dist = fabs(row - d->gust_center);
    if (dist >= half) {
        return 0;
    }
    return 1 - dist / half;
}

static double dust_clamp_row(const struct dust *d, double row) {
    return fmin(fmax(row, 0), (double)(d->h - 1));
}

// A gust's front, or else a band a little below the middle that sways slowly.
static double dust_spawn_row(struct dust *d) {
    if (d->h <= 1) {
        return 0;
    }
    double h = (double)d->h;
    if (d->gust_ticks > 0) {
        double half = fmax(2, d->settings.gust_front * 0.5);
        return dust_clamp_row(d, d->gust_center + (ambience_rng_float(&d->rng) * 2 - 1) * half * 0.9);
    }
    double center = h * 0.58 + musl_sin((double)d->tick * 0.017) * h * 0.08;
    double spread = fmax(3, h * 0.28);
    return dust_clamp_row(d, center + (ambience_rng_float(&d->rng) * 2 - 1) * spread);
}

// The generator's draws are taken one statement at a time, in the Go's order.
static void dust_spawn_mote(struct dust *d) {
    const struct dust_settings *s = &d->settings;
    if (d->w <= 0 || d->h <= 0) {
        return;
    }
    bool bg = s->layers >= 2 && ambience_rng_float(&d->rng) < s->layer_balance;
    double row = dust_spawn_row(d);
    double gust = dust_gust_at(d, row);
    double drift = s->drift;
    if (bg) {
        drift *= 0.72;
    }
    double carry = drift * (0.7 + ambience_rng_float(&d->rng) * 0.6);
    double v_col = carry + d->gust_push * gust * (0.45 + ambience_rng_float(&d->rng) * 0.25);
    v_col += (ambience_rng_float(&d->rng) * 2 - 1) * s->wander * 0.05;
    double v_row = (ambience_rng_float(&d->rng) * 2 - 1) * (0.03 + s->wander * 0.12);
    if (bg) {
        v_row *= 0.7;
    }
    int trail = bg ? ambience_imax(1, s->trail - 1) : s->trail;
    double hue = musl_fmod(s->hue + (ambience_rng_float(&d->rng) * 2 - 1) * s->hue_spread + 360, 360);
    double light = s->lightness_min + ambience_rng_float(&d->rng) * (s->lightness_max - s->lightness_min);
    if (bg) {
        light *= 0.78;
    }
    struct ambience_rgba color = ambience_hsl_to_rgb(hue, s->saturation, light);
    double speed = fabs(v_col) + 0.15;
    int life_base = (int)round((double)ambience_imax(24, d->w) / fmax(0.12, speed));
    life_base = ambience_imin(ambience_imax(18, life_base), 260);
    int life = ambience_jitter_int(&d->rng, life_base, 0.3);
    double edge_pad = (double)(trail + 2);
    double col = ambience_rng_float(&d->rng) * (double)ambience_imax(1, d->w - 1);
    if (v_col > 0.08) {
        col = -edge_pad + ambience_rng_float(&d->rng) * edge_pad;
    } else if (v_col < -0.08) {
        col = (double)(d->w - 1) + ambience_rng_float(&d->rng) * edge_pad;
    }
    AMBIENCE_RESERVE(d->a, d->motes, d->motes_cap, d->motes_len + 1);
    d->motes[d->motes_len++] = (struct dust_mote){
        .row = row,
        .col = col,
        .v_row = v_row,
        .v_col = v_col,
        .life = life,
        .max_life = life,
        .trail = trail,
        .color = color,
        .background = bg,
    };
}

static bool dust_full(const struct dust *d) {
    return d->motes_len >= (size_t)ambience_imax(0, d->settings.max_dust);
}

// Rolls for bursts of motes, more often as the field thickens, while under the cap.
static void dust_spawn(struct dust *d) {
    const struct dust_settings *s = &d->settings;
    if (dust_full(d)) {
        return;
    }
    double level = dust_density(d);
    int spawn_every = ambience_imax(1, (int)round((double)s->spawn_every / fmax(0.15, level)));
    int attempts = 1;
    if (level > 1) {
        attempts += (int)floor(level);
        if (ambience_rng_float(&d->rng) < level - floor(level)) {
            attempts++;
        }
    }
    for (int i = 0; i < attempts && !dust_full(d); i++) {
        if (ambience_rng_intn(&d->rng, spawn_every) != 0) {
            continue;
        }
        int burst = 1;
        if (s->spawn_burst > 1) {
            burst = 1 + ambience_rng_intn(&d->rng, s->spawn_burst);
        }
        if (d->gust_ticks > 0 && ambience_rng_float(&d->rng) < 0.35) {
            burst++;
        }
        for (int j = 0; j < burst && !dust_full(d); j++) {
            dust_spawn_mote(d);
        }
    }
}

// Each mote wanders, eases toward the drift (and the gust's push in its band), wraps top to
// bottom, and goes once its life runs out or it has left the field sideways.
static void dust_step_motes(struct dust *d) {
    const struct dust_settings *s = &d->settings;
    size_t kept = 0;
    for (size_t i = 0; i < d->motes_len; i++) {
        struct dust_mote m = d->motes[i];
        double wander = s->wander * 0.018;
        if (m.background) {
            wander *= 0.75;
        }
        m.v_col += (ambience_rng_float(&d->rng) * 2 - 1) * wander;
        m.v_row += (ambience_rng_float(&d->rng) * 2 - 1) * wander * 0.8;
        double target = s->drift;
        if (m.background) {
            target *= 0.72;
        }
        if (d->calm_ticks > 0) {
            target *= 0.88;
        }
        if (d->gust_ticks > 0) {
            double influence = dust_gust_at(d, m.row);
            target += d->gust_push * (0.55 + 0.45 * influence);
            m.v_row += (ambience_rng_float(&d->rng) * 2 - 1) * influence * s->wander * 0.03;
        }
        m.v_col += (target - m.v_col) * 0.18;
        m.v_row = fmin(fmax(m.v_row, -0.28), 0.28);
        double max_col = fmax(0.18, fabs(target) * 2.4 + 0.15);
        if (m.background) {
            max_col *= 0.8;
        }
        if (m.v_col > max_col) {
            m.v_col = max_col;
        }
        if (m.v_col < -max_col) {
            m.v_col = -max_col;
        }
        m.col += m.v_col;
        m.row += m.v_row;
        double wrap = (double)ambience_imax(1, d->h);
        while (m.row < 0) {
            m.row += wrap;
        }
        while (m.row >= (double)d->h) {
            m.row -= wrap;
        }
        m.life--;
        double pad = (double)m.trail + 2;
        if (m.life > 0 && m.col >= -pad && m.col < (double)d->w + pad) {
            d->motes[kept++] = m;
        }
    }
    d->motes_len = kept;
}

static void dust_step(void *self) {
    struct dust *d = self;
    const struct dust_settings *s = &d->settings;
    d->tick++;
    if (d->gust_ticks > 0) {
        d->gust_ticks--;
    } else {
        d->gust_push = 0;
    }
    if (d->calm_ticks > 0) {
        d->calm_ticks--;
    }
    bool intro = d->intro_ticks > 0;
    bool ending = d->ending_ticks > 0;
    if (!intro && !ending) {
        if (d->gust_ticks == 0 && ambience_rng_float(&d->rng) < s->gust_chance) {
            dust_start_gust(d, s->gust_mult);
            ambience_log_add(&d->log, d->tick, STR("gust"), "started (dur=%d, row=%.0f, push=%+.2f)", d->gust_ticks,
                             d->gust_center, d->gust_push);
        }
        if (d->calm_ticks == 0 && ambience_rng_float(&d->rng) < s->calm_chance) {
            d->calm_ticks = ambience_jitter_int(&d->rng, s->calm_dur, 0.3);
            ambience_log_add(&d->log, d->tick, STR("calm"), "started (dur=%d, x%.2f)", d->calm_ticks, s->calm_mult);
        }
    }
    dust_spawn(d);
    dust_step_motes(d);
    d->dirty = true;
    if (intro) {
        d->intro_ticks = ambience_imax(0, d->intro_ticks - 1);
    }
    if (ending) {
        d->ending_ticks = ambience_imax(0, d->ending_ticks - 1);
    }
}

// Lightens a cell to at least col, channel by channel; black paints nothing.
static void dust_paint_max(struct dust *d, int row, int col, struct ambience_rgba c) {
    if (row < 0 || row >= d->h || col < 0 || col >= d->w) {
        return;
    }
    if (c.r == 0 && c.g == 0 && c.b == 0) {
        return;
    }
    struct ambience_pixel *px = ambience_cell(&d->grid, col, row);
    if (!px->filled) {
        *px = (struct ambience_pixel){.filled = true, .c = c};
        return;
    }
    px->c.r = c.r > px->c.r ? c.r : px->c.r;
    px->c.g = c.g > px->c.g ? c.g : px->c.g;
    px->c.b = c.b > px->c.b ? c.b : px->c.b;
    px->c.a = 255;
}

// The faint band the motes ride in, rippling, and swept brighter in the gust's rows.
static void dust_paint_haze(struct dust *d) {
    const struct dust_settings *s = &d->settings;
    double level = dust_density(d);
    if (level <= 0 || d->w <= 0 || d->h <= 0) {
        return;
    }
    double h = (double)d->h;
    double tick = (double)d->tick;
    double center = h * 0.58 + musl_sin(tick * 0.013) * h * 0.04;
    double spread = fmax(4, h * 0.24);
    double sat = ambience_clamp01(s->saturation * 0.35);
    for (int y = 0; y < d->h; y++) {
        double row_influence = 1 - fabs((double)y - center) / spread;
        if (row_influence <= 0) {
            continue;
        }
        double gust_row = dust_gust_at(d, (double)y);
        for (int x = 0; x < d->w; x++) {
            double wave = 0.5 + 0.5 * musl_sin((double)x * 0.09 + (double)y * 0.17 + tick * 0.04);
            double strength = row_influence * level * (0.02 + 0.05 * wave);
            if (gust_row > 0) {
                double sweep = 0.6 + 0.4 * musl_sin((double)x * 0.12 - tick * 0.06);
                strength += gust_row * 0.04 * sweep;
            }
            if (strength < 0.028) {
                continue;
            }
            double hue = musl_fmod(s->hue - 6 + musl_sin((double)x * 0.03) * s->hue_spread * 0.2 + 360, 360);
            double light = ambience_clamp01(s->lightness_min * (0.18 + 0.6 * strength));
            dust_paint_max(d, y, x, ambience_hsl_to_rgb(hue, sat, light));
        }
    }
}

// A channel scaled by bright, cut to a byte as the Go's conversion does on its targets (through a
// 64-bit integer, keeping the low byte).
static uint8_t dust_scale(uint8_t v, double bright) {
    return (uint8_t)(int64_t)((double)v * bright);
}

// Each mote and its trail back along its motion, dimming down the trail and as its life runs out.
static void dust_paint_motes(struct dust *d) {
    const struct dust_settings *s = &d->settings;
    for (size_t k = 0; k < d->motes_len; k++) {
        const struct dust_mote *m = &d->motes[k];
        double fade_life = ambience_clamp01((double)m->life / (double)ambience_imax(1, m->max_life));
        if (fade_life <= 0) {
            continue;
        }
        int tail = ambience_imax(1, m->trail);
        for (int i = 0; i < tail; i++) {
            double row = m->row - (double)i * m->v_row * 0.75;
            double col = m->col - (double)i * m->v_col * 0.75;
            double bright = musl_pow(s->fade, (double)i) * (0.35 + 0.65 * fade_life);
            if (m->background) {
                bright *= 0.78;
            }
            struct ambience_rgba c = m->color;
            c.r = dust_scale(c.r, bright);
            c.g = dust_scale(c.g, bright);
            c.b = dust_scale(c.b, bright);
            dust_paint_max(d, (int)round(row), (int)round(col), c);
        }
    }
}

// The grid, painted from the state first if a step or restore left it stale.
static const struct ambience_grid *dust_frame(void *self) {
    struct dust *d = self;
    if (d->dirty) {
        ambience_grid_clear(&d->grid);
        dust_paint_haze(d);
        dust_paint_motes(d);
        d->dirty = false;
    }
    return &d->grid;
}

static bool dust_trigger(void *self, str name) {
    struct dust *d = self;
    const struct dust_settings *s = &d->settings;
    if (str_eq(name, STR("gust"))) {
        dust_start_gust(d, s->gust_mult);
        ambience_log_add(&d->log, d->tick, STR("gust"), "triggered (dur=%d, row=%.0f, push=%+.2f)", d->gust_ticks,
                         d->gust_center, d->gust_push);
    } else if (str_eq(name, STR("calm"))) {
        d->calm_ticks = ambience_jitter_int(&d->rng, s->calm_dur, 0.3);
        ambience_log_add(&d->log, d->tick, STR("calm"), "triggered (dur=%d, x%.2f)", d->calm_ticks, s->calm_mult);
    } else if (str_eq(name, STR("intro"))) {
        dust_start_intro(d);
        ambience_log_add(&d->log, d->tick, STR("intro"), "started (dur=%d, haze=%.2f, push=%.2f)", d->intro_total,
                         s->intro_haze, s->intro_push);
    } else if (str_eq(name, STR("ending"))) {
        dust_start_ending(d);
        ambience_log_add(&d->log, d->tick, STR("ending"), "started (fade=%d, linger=%d, residue=%.2f)", d->ending_fade,
                         d->ending_total - d->ending_fade, s->ending_residue);
    } else {
        return false;
    }
    return true;
}

static const void *dust_get_settings(void *self) {
    struct dust *d = self;
    return &d->settings;
}

// The ending isn't terminal: once it runs out the field carries on as before.
static enum ambience_lifecycle dust_lifecycle(void *self) {
    struct dust *d = self;
    if (d->intro_ticks > 0) {
        return ambience_lifecycle_intro;
    }
    if (d->ending_ticks > 0) {
        return ambience_lifecycle_ending;
    }
    return ambience_lifecycle_running;
}

// The bytes a mote takes on the wire.
static constexpr size_t dust_mote_wire_bytes = sizeof(double[4]) + sizeof(int32_t[3]) + 4;

// The Go's DustState, generator and motes, as both the snapshot and the persisted state carry
// them.
static void dust_put(void *self, struct buf *out) {
    struct dust *d = self;
    ambience_put_i64(out, d->tick);
    ambience_put_i32(out, d->gust_ticks);
    ambience_put_i32(out, d->calm_ticks);
    ambience_put_f64(out, d->gust_center);
    ambience_put_f64(out, d->gust_push);
    ambience_put_i32(out, d->intro_ticks);
    ambience_put_i32(out, d->intro_total);
    ambience_put_i32(out, d->ending_ticks);
    ambience_put_i32(out, d->ending_total);
    ambience_put_i32(out, d->ending_fade);
    ambience_put_u8(out, dust_lifecycle(d));
    ambience_put_u64(out, d->rng.state);
    ambience_put_u32(out, (uint32_t)d->motes_len);
    for (size_t i = 0; i < d->motes_len; i++) {
        const struct dust_mote *m = &d->motes[i];
        ambience_put_f64(out, m->row);
        ambience_put_f64(out, m->col);
        ambience_put_f64(out, m->v_row);
        ambience_put_f64(out, m->v_col);
        ambience_put_i32(out, m->life);
        ambience_put_i32(out, m->max_life);
        ambience_put_i32(out, m->trail);
        ambience_put_u8(out, m->color.r);
        ambience_put_u8(out, m->color.g);
        ambience_put_u8(out, m->color.b);
        ambience_put_u8(out, m->background);
    }
}

// Reads what dust_put wrote, applying it only when all of it was there; the grid is painted afresh
// on the next frame.
STATUS static enum status dust_restore(void *self, struct ambience_wire *in, struct error *err) {
    (void)err;
    struct dust *d = self;
    int64_t tick = ambience_get_i64(in);
    int gust_ticks = ambience_get_i32(in);
    int calm_ticks = ambience_get_i32(in);
    double gust_center = ambience_get_f64(in);
    double gust_push = ambience_get_f64(in);
    int intro_ticks = ambience_get_i32(in);
    int intro_total = ambience_get_i32(in);
    int ending_ticks = ambience_get_i32(in);
    int ending_total = ambience_get_i32(in);
    int ending_fade = ambience_get_i32(in);
    (void)ambience_get_u8(in); // the lifecycle: derived
    uint64_t state = ambience_get_u64(in);
    size_t n = ambience_get_count(in, dust_mote_wire_bytes);
    struct dust_mote *motes = n == 0 ? nullptr : ALLOC(d->a, struct dust_mote, n);
    for (size_t i = 0; i < n; i++) {
        struct dust_mote *m = &motes[i];
        m->row = ambience_get_f64(in);
        m->col = ambience_get_f64(in);
        m->v_row = ambience_get_f64(in);
        m->v_col = ambience_get_f64(in);
        m->life = ambience_get_i32(in);
        m->max_life = ambience_get_i32(in);
        m->trail = ambience_get_i32(in);
        m->color.r = ambience_get_u8(in);
        m->color.g = ambience_get_u8(in);
        m->color.b = ambience_get_u8(in);
        m->color.a = 255;
        m->background = ambience_get_u8(in) != 0;
    }
    if (in->bad) {
        if (motes != nullptr) {
            ALLOC_DROP(d->a, motes, n);
        }
        return status_ok; // the envelope's check says what was cut short
    }
    d->tick = tick;
    d->gust_ticks = gust_ticks;
    d->calm_ticks = calm_ticks;
    d->gust_center = gust_center;
    d->gust_push = gust_push;
    d->intro_ticks = intro_ticks;
    d->intro_total = intro_total;
    d->ending_ticks = ending_ticks;
    d->ending_total = ending_total;
    d->ending_fade = ending_fade;
    if (state != 0) {
        ambience_rng_set_state(&d->rng, state);
    }
    dust_drop_motes(d);
    d->motes = motes;
    d->motes_len = d->motes_cap = n;
    d->dirty = true;
    return status_ok;
}

static void dust_entropy(void *self, int64_t delta) {
    struct dust *d = self;
    ambience_rng_mix(&d->rng, delta);
}

static int64_t dust_tick(void *self) {
    struct dust *d = self;
    return d->tick;
}

static struct ambience_log *dust_log(void *self) {
    struct dust *d = self;
    return &d->log;
}

const struct ambience_effect_def ambience_dust = {
    .name = AMBIENCE_S("dust"),
    .bare_zero = true,
    .knobs = dust_knobs,
    .knob_count = sizeof dust_knobs / sizeof dust_knobs[0],
    .settings_size = sizeof(struct dust_settings),
    .size = sizeof(struct dust),
    .settle = dust_settle,
    .init = dust_init,
    .drop = dust_drop,
    .resize = dust_resize,
    .step = dust_step,
    .frame = dust_frame,
    .trigger = dust_trigger,
    .settings = dust_get_settings,
    .configure = dust_configure,
    .snapshot = dust_put,
    .restore = dust_restore,
    .persist = dust_put,
    .restore_persisted = dust_restore,
    .entropy = dust_entropy,
    .tick = dust_tick,
    .lifecycle = dust_lifecycle,
    .log = dust_log,
};
