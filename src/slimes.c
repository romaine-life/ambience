// Slimes: a row of slime blobs sitting on a meadow's grass line under a sky, each hopping in a
// short arc, squashing as it lands and drifting back to its place, with waves of hops passing
// along the row, calms and big hops, an intro that grows them in and an ending that fades them and
// starts over (the Go's sim/slimes.go, painted as the Go's Slimes.GridCopy paints it).
#include <string.h>

#include "ambience_internal.h"

struct slime_settings {
    int intro_dur;
    double intro_growth;
    int ending_dur;
    int ending_linger;
    int slime_count;
    double slime_size;
    double size_jit;
    double baseline;
    double grass_h;
    double grass_dens;
    double hop_power;
    double hop_jit;
    double hop_fwd;
    double gravity;
    double hop_p;
    int squash_dur;
    double drift_home;
    double slime_hue;
    double hue_sp;
    double meadow_hue;
    double sky_hue;
    double sat;
    double lmin;
    double lmax;
    double wave_p;
    double calm_p;
    double big_hop_p;
    int wave_dur;
    int wave_spacing;
    int calm_dur;
    double calm_mult;
    int big_hop_dur;
    double big_hop_mult;
};

#define SLIME_KNOB(store, field, ...) AMBIENCE_KNOB_AS(store, struct slime_settings, field, #field, __VA_ARGS__)

static const struct ambience_knob slime_knobs[] = {
    SLIME_KNOB(int, intro_dur, "intro dur", spawn, "introduction", int, 10, 240, 5, 60, "intro",
            "Ticks the row of slimes spends fading in from sprouts before the meadow is settled."),
    SLIME_KNOB(double, intro_growth, "intro growth", spawn, "introduction", float, 0.05, 0.9, 0.05, 0.25, "",
            "Starting size fraction during the intro before each slime finishes growing in."),
    SLIME_KNOB(int, ending_dur, "ending dur", end, "ending", int, 10, 240, 5, 80, "ending",
            "Ticks spent shrinking the slimes back into the meadow."),
    SLIME_KNOB(int, ending_linger, "ending linger", end, "ending", int, 0, 160, 5, 25, "",
            "Extra quiet ticks after the slimes are gone so the meadow holds the frame."),
    SLIME_KNOB(int, slime_count, "slime count", lever, "meadow", int, 3, 24, 1, 7, "",
            "Number of slimes resting along the meadow. Lower reads as a clearing; higher as a colony."),
    SLIME_KNOB(double, slime_size, "slime size", lever, "meadow", float, 1.5, 6, 0.25, 3, "",
            "Base body radius for each slime, in pixels."),
    SLIME_KNOB(double, size_jit, "size jitter", lever, "meadow", float, 0, 0.6, 0.05, 0.25, "",
            "Per-slime size variation as a fraction of the base."),
    SLIME_KNOB(double, baseline, "baseline", lever, "meadow", float, 0.5, 0.95, 0.01, 0.78, "",
            "Vertical position of the grass line as a fraction of the frame height."),
    SLIME_KNOB(double, grass_h, "grass height", lever, "meadow", float, 1, 8, 0.5, 3, "",
            "How tall the grass tufts rise above the soil."),
    SLIME_KNOB(double, grass_dens, "grass density", lever, "meadow", float, 0, 1, 0.05, 0.45, "",
            "Fraction of horizontal cells with a grass tuft above the meadow line."),
    SLIME_KNOB(double, hop_power, "hop power", lever, "physics", float, 0.5, 4, 0.1, 1.6, "",
            "Initial upward velocity each slime gets when it starts a hop, in pixels per tick."),
    SLIME_KNOB(double, hop_jit, "hop jitter", lever, "physics", float, 0, 0.8, 0.05, 0.3, "",
            "Per-hop random variation in hop power as a fraction of base."),
    SLIME_KNOB(double, hop_fwd, "hop fwd", lever, "physics", float, 0, 1.5, 0.05, 0.5, "",
            "Sideways drift added per hop. 0 = hops straight up; higher = slimes wander along the row."),
    SLIME_KNOB(double, gravity, "gravity", lever, "physics", float, 0.05, 0.6, 0.01, 0.18, "",
            "Downward acceleration applied per tick to a hopping slime."),
    SLIME_KNOB(double, hop_p, "hop chance", lever, "physics", float, 0, 0.1, 0.002, 0.014, "hop",
            "Per-tick chance each sitting slime decides to start a new hop. Fire button hops a single random slime immediately."),
    SLIME_KNOB(int, squash_dur, "squash dur", lever, "physics", int, 2, 30, 1, 10, "",
            "Ticks a slime spends in the flattened landing pose before it can hop again."),
    SLIME_KNOB(double, drift_home, "drift home", lever, "physics", float, 0, 0.5, 0.01, 0.08, "",
            "How strongly a sitting slime nudges back toward its starting column each tick."),
    SLIME_KNOB(double, slime_hue, "slime hue", lever, "color", float, 60, 200, 1, 118, "",
            "Base slime body hue. Lower values lean yellow-green; higher lean blue-green."),
    SLIME_KNOB(double, hue_sp, "hue spread", lever, "color", float, 0, 60, 1, 18, "",
            "Per-slime hue variation in degrees so each slime reads as a slightly different color."),
    SLIME_KNOB(double, meadow_hue, "meadow hue", lever, "color", float, 60, 160, 1, 95, "",
            "Base hue of the meadow grass."),
    SLIME_KNOB(double, sky_hue, "sky hue", lever, "color", float, 160, 260, 1, 205, "",
            "Base hue of the sky above the meadow."),
    SLIME_KNOB(double, sat, "saturation", lever, "color", float, 0.2, 1, 0.02, 0.55, "",
            "Overall scene saturation."),
    SLIME_KNOB(double, lmin, "light min", lever, "color", float, 0.05, 0.5, 0.01, 0.18, "",
            "Minimum lightness used for the darkest shadow under each slime and the lowest soil."),
    SLIME_KNOB(double, lmax, "light max", lever, "color", float, 0.45, 1, 0.01, 0.78, "",
            "Maximum lightness used for slime highlights and the bright sky band."),
    SLIME_KNOB(double, wave_p, "wave", event, "", float, 0, 0.02, 0.0005, 0, "wave",
            "Per-tick chance of a coordinated hop wave rippling across the row."),
    SLIME_KNOB(double, calm_p, "calm", event, "", float, 0, 0.02, 0.0005, 0, "calm",
            "Per-tick chance of a quieter window where the slimes barely hop."),
    SLIME_KNOB(double, big_hop_p, "big hop", event, "", float, 0, 0.02, 0.0005, 0, "big-hop",
            "Per-tick chance of a brief window where every hop is unusually powerful."),
    SLIME_KNOB(int, wave_dur, "wave dur", event_mod, "wave", int, 10, 200, 5, 60, "",
            "Total ticks the hop wave takes to travel across the row."),
    SLIME_KNOB(int, wave_spacing, "wave spacing", event_mod, "wave", int, 1, 20, 1, 4, "",
            "Per-slime delay along the wave, in ticks. Higher = a slower, more readable ripple."),
    SLIME_KNOB(int, calm_dur, "calm dur", event_mod, "calm", int, 10, 240, 5, 90, "",
            "Duration of a quiet window in which the slimes settle, in ticks."),
    SLIME_KNOB(double, calm_mult, "calm x", event_mod, "calm", float, 0.05, 1, 0.05, 0.3, "",
            "Hop-chance multiplier applied while a calm is active."),
    SLIME_KNOB(int, big_hop_dur, "big hop dur", event_mod, "big-hop", int, 10, 200, 5, 50, "",
            "Duration of the big-hop window in ticks."),
    SLIME_KNOB(double, big_hop_mult, "big hop x", event_mod, "big-hop", float, 1.05, 3, 0.05, 1.8, "",
            "Hop-power multiplier applied to every hop while big-hop is active."),
};

// A slime's state: resting and free to hop, in the air, and flattened after landing.
enum slime_stage : uint8_t { slime_sitting, slime_hopping, slime_squashing };

struct slime {
    double col, row, v_col, v_row;
    uint8_t stage;
    int phase, phase_t;
    double size, hue, home_col;
};

// Its row and lifecycle counters first: the tests read them.
struct slimes {
    struct slime *list;
    size_t count;
    int intro_ticks, intro_total;
    int ending_ticks, ending_total, ending_fade;
    int wave_ticks, wave_total, calm_ticks, big_hop_ticks;
    struct allocator *a;
    int w, h;
    struct ambience_grid grid;
    struct ambience_rng rng;
    struct slime_settings settings;
    int64_t tick;
    struct ambience_log log;
};

static void slime_settle(void *settings) {
    struct slime_settings *s = settings;
    if (s->intro_dur <= 0) {
        s->intro_dur = 60;
    }
    if (s->intro_growth <= 0) {
        s->intro_growth = 0.25;
    }
    s->intro_growth = ambience_clamp01(s->intro_growth);
    if (s->ending_dur <= 0) {
        s->ending_dur = 80;
    }
    if (s->ending_linger < 0) {
        s->ending_linger = 0;
    }
    if (s->slime_count <= 0) {
        s->slime_count = 7;
    }
    if (s->slime_count > 24) {
        s->slime_count = 24;
    }
    if (s->slime_size <= 0) {
        s->slime_size = 3;
    }
    if (s->size_jit < 0) {
        s->size_jit = 0;
    }
    s->size_jit = ambience_clamp01(s->size_jit);
    if (s->baseline <= 0) {
        s->baseline = 0.78;
    }
    if (s->grass_h <= 0) {
        s->grass_h = 3;
    }
    if (s->grass_dens < 0) {
        s->grass_dens = 0;
    }
    s->grass_dens = ambience_clamp01(s->grass_dens);
    if (s->hop_power <= 0) {
        s->hop_power = 1.6;
    }
    if (s->hop_jit < 0) {
        s->hop_jit = 0;
    }
    if (s->hop_fwd < 0) {
        s->hop_fwd = 0;
    }
    if (s->gravity <= 0) {
        s->gravity = 0.18;
    }
    if (s->hop_p < 0) {
        s->hop_p = 0;
    }
    if (s->squash_dur <= 0) {
        s->squash_dur = 10;
    }
    if (s->drift_home < 0) {
        s->drift_home = 0;
    }
    if (s->slime_hue == 0) {
        s->slime_hue = 118;
    }
    if (s->hue_sp < 0) {
        s->hue_sp = 0;
    }
    if (s->meadow_hue == 0) {
        s->meadow_hue = 95;
    }
    if (s->sky_hue == 0) {
        s->sky_hue = 205;
    }
    if (s->sat <= 0) {
        s->sat = 0.55;
    }
    if (s->lmin <= 0) {
        s->lmin = 0.18;
    }
    if (s->lmax <= 0) {
        s->lmax = 0.78;
    }
    if (s->lmax < s->lmin) {
        double t = s->lmin;
        s->lmin = s->lmax;
        s->lmax = t;
    }
    if (s->wave_p < 0) {
        s->wave_p = 0;
    }
    if (s->calm_p < 0) {
        s->calm_p = 0;
    }
    if (s->big_hop_p < 0) {
        s->big_hop_p = 0;
    }
    if (s->wave_dur <= 0) {
        s->wave_dur = 60;
    }
    if (s->wave_spacing <= 0) {
        s->wave_spacing = 4;
    }
    if (s->calm_dur <= 0) {
        s->calm_dur = 90;
    }
    if (s->calm_mult <= 0 || s->calm_mult > 1) {
        s->calm_mult = 0.3;
    }
    if (s->big_hop_dur <= 0) {
        s->big_hop_dur = 50;
    }
    if (s->big_hop_mult <= 0) {
        s->big_hop_mult = 1.8;
    }
}

static int slime_baseline_row(const struct slimes *s) {
    int row = (int)round((double)(s->h - 1) * s->settings.baseline);
    if (row < 1) {
        row = 1;
    }
    if (row >= s->h) {
        row = s->h - 1;
    }
    return row;
}

static void slime_set_list(struct slimes *s, struct slime *list, size_t count) {
    if (s->list != nullptr) {
        ALLOC_DROP(s->a, s->list, s->count);
    }
    s->list = list;
    s->count = count;
}

// A fresh row spaced evenly across the meadow, each slime's size and hue drawn (the Go's
// resetSlimesLocked).
static void slime_reset(struct slimes *s) {
    const struct slime_settings *c = &s->settings;
    size_t n = (size_t)ambience_imax(c->slime_count, 1);
    struct slime *list = ALLOC(s->a, struct slime, n);
    double baseline = (double)slime_baseline_row(s);
    double step = (double)s->w / (double)(n + 1);
    for (size_t i = 0; i < n; i++) {
        double home = (double)(i + 1) * step;
        double size = c->slime_size;
        if (c->size_jit > 0) {
            size *= 1 + c->size_jit * (ambience_rng_float(&s->rng) * 2 - 1);
        }
        if (size < 1) {
            size = 1;
        }
        double hue = c->slime_hue;
        if (c->hue_sp > 0) {
            hue += c->hue_sp * (ambience_rng_float(&s->rng) * 2 - 1);
        }
        hue = musl_fmod(hue + 360, 360);
        list[i] = (struct slime){
            .col = home, .row = baseline, .stage = slime_sitting, .size = size, .hue = hue, .home_col = home};
    }
    slime_set_list(s, list, n);
}

static void slime_init(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings) {
    struct slimes *s = self;
    s->a = a;
    s->w = w;
    s->h = h;
    ambience_grid_init(&s->grid, a, w, h);
    s->rng = ambience_rng_new(seed);
    memcpy(&s->settings, settings, sizeof s->settings);
    ambience_log_init(&s->log, a);
    slime_reset(s);
}

static void slime_drop(void *self) {
    struct slimes *s = self;
    ambience_grid_drop(&s->grid);
    slime_set_list(s, nullptr, 0);
    ambience_log_drop(&s->log);
}

// The slimes keep their places in proportion to the new size.
static void slime_resize(void *self, int w, int h) {
    struct slimes *s = self;
    if (w == s->w && h == s->h) {
        return;
    }
    double x_scale = (double)w / (double)s->w;
    double y_scale = (double)h / (double)s->h;
    s->w = w;
    s->h = h;
    for (size_t i = 0; i < s->count; i++) {
        s->list[i].col *= x_scale;
        s->list[i].row *= y_scale;
        s->list[i].home_col *= x_scale;
    }
}

// A sitting slime at random; false when none is.
static bool slime_pick_sitting(struct slimes *s, size_t *out) {
    int sitters = 0;
    for (size_t i = 0; i < s->count; i++) {
        sitters += s->list[i].stage == slime_sitting;
    }
    if (sitters == 0) {
        return false;
    }
    int pick = ambience_rng_intn(&s->rng, sitters);
    for (size_t i = 0; i < s->count; i++) {
        if (s->list[i].stage == slime_sitting && pick-- == 0) {
            *out = i;
            return true;
        }
    }
    return false;
}

// A sitting slime leaps with its power jittered; signed, it may leap either way (a manual hop),
// else forward (a wave).
static void slime_start_hop(struct slimes *s, size_t i, double power, bool signed_dir) {
    const struct slime_settings *c = &s->settings;
    if (i >= s->count || s->list[i].stage != slime_sitting) {
        return;
    }
    struct slime *sl = &s->list[i];
    double jitter = 1.0;
    if (c->hop_jit > 0) {
        jitter = 1 + c->hop_jit * (ambience_rng_float(&s->rng) * 2 - 1);
    }
    if (jitter < 0.2) {
        jitter = 0.2;
    }
    power *= jitter;
    if (s->big_hop_ticks > 0) {
        power *= c->big_hop_mult;
    }
    double v_row = -c->hop_power * power;
    double v_col = 0.0;
    if (c->hop_fwd > 0) {
        double dir = 1.0;
        if (signed_dir && ambience_rng_float(&s->rng) < 0.5) {
            dir = -1.0;
        }
        v_col = dir * c->hop_fwd * power;
    }
    sl->v_row = v_row;
    sl->v_col = v_col;
    sl->stage = slime_hopping;
    sl->phase = 0;
    sl->phase_t = 0;
}

static void slime_start_wave(struct slimes *s, const char *verb) {
    int dur = ambience_jitter_int(&s->rng, s->settings.wave_dur, 0.25);
    s->wave_ticks = dur;
    s->wave_total = dur;
    ambience_log_add(&s->log, s->tick, STR("wave"), "%s (dur=%d, spacing=%d)", verb, dur, s->settings.wave_spacing);
}

static void slime_start_calm(struct slimes *s, const char *verb) {
    int dur = ambience_jitter_int(&s->rng, s->settings.calm_dur, 0.3);
    s->calm_ticks = dur;
    ambience_log_add(&s->log, s->tick, STR("calm"), "%s (dur=%d, x%.2f)", verb, dur, s->settings.calm_mult);
}

static void slime_start_big_hop(struct slimes *s, const char *verb) {
    int dur = ambience_jitter_int(&s->rng, s->settings.big_hop_dur, 0.3);
    s->big_hop_ticks = dur;
    ambience_log_add(&s->log, s->tick, STR("big-hop"), "%s (dur=%d, x%.2f)", verb, dur, s->settings.big_hop_mult);
}

static void slime_start_intro(struct slimes *s) {
    slime_reset(s);
    s->intro_total = s->settings.intro_dur;
    if (s->intro_total <= 0) {
        s->intro_total = 60;
    }
    s->intro_ticks = s->intro_total;
    s->ending_ticks = 0;
    s->ending_total = 0;
    s->ending_fade = 0;
    s->wave_ticks = 0;
    s->wave_total = 0;
    s->calm_ticks = 0;
    s->big_hop_ticks = 0;
}

static void slime_start_ending(struct slimes *s) {
    s->intro_ticks = 0;
    s->intro_total = 0;
    s->wave_ticks = 0;
    s->calm_ticks = 0;
    s->big_hop_ticks = 0;
    s->ending_fade = s->settings.ending_dur;
    if (s->ending_fade <= 0) {
        s->ending_fade = 80;
    }
    int linger = ambience_imax(s->settings.ending_linger, 0);
    s->ending_total = s->ending_fade + linger;
    if (s->ending_total < 1) {
        s->ending_total = s->ending_fade;
    }
    s->ending_ticks = s->ending_total;
}

// A wave sets each sitting slime hopping as it reaches it, so it reads as travelling left to
// right.
static void slime_advance_wave(struct slimes *s) {
    if (s->count == 0 || s->wave_total <= 0) {
        return;
    }
    int spacing = ambience_imax(s->settings.wave_spacing, 1);
    int elapsed = s->wave_total - s->wave_ticks;
    for (size_t i = 0; i < s->count; i++) {
        if (s->list[i].stage == slime_sitting && elapsed == (int)i * spacing) {
            slime_start_hop(s, i, 1.0, false);
        }
    }
}

static void slime_advance(struct slimes *s) {
    const struct slime_settings *c = &s->settings;
    double baseline = (double)slime_baseline_row(s);
    for (size_t i = 0; i < s->count; i++) {
        struct slime *sl = &s->list[i];
        switch (sl->stage) {
        case slime_hopping:
            sl->v_row += c->gravity;
            sl->row += sl->v_row;
            sl->col += sl->v_col;
            if (sl->col < 1) {
                sl->col = 1;
                sl->v_col = -sl->v_col * 0.5;
            }
            if (sl->col >= (double)(s->w - 1)) {
                sl->col = (double)(s->w - 1);
                sl->v_col = -sl->v_col * 0.5;
            }
            if (sl->row >= baseline) {
                sl->row = baseline;
                sl->stage = slime_squashing;
                sl->phase_t = c->squash_dur;
                sl->phase = sl->phase_t;
                sl->v_row = 0;
                sl->v_col *= 0.4;
            }
            break;
        case slime_squashing:
            if (sl->phase > 0) {
                sl->phase--;
            }
            if (sl->phase == 0) {
                sl->stage = slime_sitting;
                sl->phase_t = 0;
                sl->v_row = 0;
                sl->v_col = 0;
                sl->row = baseline;
            }
            break;
        default:
            if (c->drift_home > 0) {
                sl->col += (sl->home_col - sl->col) * c->drift_home;
            }
            sl->row = baseline;
            break;
        }
    }
}

static void slime_step(void *self) {
    struct slimes *s = self;
    const struct slime_settings *c = &s->settings;
    s->tick++;
    if (s->count != (size_t)c->slime_count) {
        slime_reset(s);
    }
    if (s->ending_ticks > 0) {
        s->ending_ticks--;
        if (s->ending_ticks == 0) {
            slime_start_intro(s);
            ambience_log_add(&s->log, s->tick, STR("intro"), "auto-restart (dur=%d, growth=%.2f)", s->intro_total,
                             c->intro_growth);
        }
    } else if (s->intro_ticks > 0) {
        s->intro_ticks--;
    }
    if (s->wave_ticks > 0) {
        slime_advance_wave(s);
        s->wave_ticks--;
    }
    if (s->calm_ticks > 0) {
        s->calm_ticks--;
    }
    if (s->big_hop_ticks > 0) {
        s->big_hop_ticks--;
    }
    slime_advance(s);
    if (s->ending_ticks > 0 || s->intro_ticks > 0) {
        return;
    }
    double hop_chance = c->hop_p;
    if (s->calm_ticks > 0) {
        hop_chance *= c->calm_mult;
    }
    if (hop_chance > 0) {
        for (size_t i = 0; i < s->count; i++) {
            if (s->list[i].stage == slime_sitting && ambience_rng_float(&s->rng) < hop_chance) {
                slime_start_hop(s, i, 1.0, true);
            }
        }
    }
    if (c->wave_p > 0 && s->wave_ticks == 0 && ambience_rng_float(&s->rng) < c->wave_p) {
        slime_start_wave(s, "started");
    }
    if (c->calm_p > 0 && s->calm_ticks == 0 && ambience_rng_float(&s->rng) < c->calm_p) {
        slime_start_calm(s, "started");
    }
    if (c->big_hop_p > 0 && s->big_hop_ticks == 0 && ambience_rng_float(&s->rng) < c->big_hop_p) {
        slime_start_big_hop(s, "started");
    }
}

static void slime_put_pixel(struct ambience_grid *g, int x, int y, struct ambience_rgba c) {
    if (x < 0 || x >= g->w || y < 0 || y >= g->h) {
        return;
    }
    *ambience_cell(g, x, y) = (struct ambience_pixel){.filled = true, .c = c};
}

// The sky darkening upward and the meadow dimming with depth, either side of the grass line.
static void slime_paint_ground(struct slimes *s, int baseline) {
    const struct slime_settings *c = &s->settings;
    double sky_hue = musl_fmod(c->sky_hue + 360, 360);
    double sky_sat = ambience_clamp01(c->sat * 0.6);
    for (int y = 0; y < baseline && y < s->h; y++) {
        double t = baseline > 1 ? (double)y / (double)(baseline - 1) : 1.0;
        double light = ambience_clamp01(c->lmax * 0.95 - (c->lmax - c->lmin) * 0.35 * (1 - t));
        struct ambience_rgba col = ambience_hsl_to_rgb(sky_hue, sky_sat, light);
        for (int x = 0; x < s->w; x++) {
            slime_put_pixel(&s->grid, x, y, col);
        }
    }
    double meadow_hue = musl_fmod(c->meadow_hue + 360, 360);
    double meadow_sat = ambience_clamp01(c->sat);
    double depth = fmax(1, (double)(s->h - 1 - baseline));
    for (int y = baseline; y < s->h; y++) {
        double d = (double)(y - baseline) / depth;
        double light = ambience_clamp01(c->lmin + (c->lmax - c->lmin) * 0.45 * (1 - d));
        struct ambience_rgba col = ambience_hsl_to_rgb(musl_fmod(meadow_hue + 12 * d + 360, 360), meadow_sat, light);
        for (int x = 0; x < s->w; x++) {
            slime_put_pixel(&s->grid, x, y, col);
        }
    }
}

// Tufts of a height fixed per column, so the grass stands still rather than flickering.
static void slime_paint_grass(struct slimes *s, int baseline) {
    const struct slime_settings *c = &s->settings;
    double grass_hue = musl_fmod(c->meadow_hue + 8 + 360, 360);
    double grass_sat = ambience_clamp01(c->sat * 0.85);
    struct ambience_rgba tip = ambience_hsl_to_rgb(grass_hue, grass_sat, ambience_clamp01(c->lmax * 0.92));
    struct ambience_rgba blade =
        ambience_hsl_to_rgb(grass_hue, grass_sat, ambience_clamp01(c->lmin + (c->lmax - c->lmin) * 0.55));
    int max_h = ambience_imax((int)round(c->grass_h), 1);
    for (int x = 0; x < s->w; x++) {
        uint32_t seed = ((uint32_t)x * 2654435761U) + 0x9e3779b1U;
        if ((double)(seed % 1000) / 1000.0 > c->grass_dens) {
            continue;
        }
        int h = 1 + (int)(seed % (uint32_t)max_h);
        for (int k = 0; k < h; k++) {
            int y = baseline - 1 - k;
            if (y < 0 || y >= s->h) {
                break;
            }
            slime_put_pixel(&s->grid, x, y, k == h - 1 ? tip : blade);
        }
    }
}

// One slime: squashed or stretched by its stage, grown in by the intro and faded by the ending,
// with a shadow at its perch while it is in the air.
static void slime_paint_one(struct slimes *s, const struct slime *sl, int baseline) {
    const struct slime_settings *c = &s->settings;
    double scale = 1.0;
    if (s->intro_ticks > 0 && s->intro_total > 0) {
        double progress = 1 - (double)s->intro_ticks / (double)s->intro_total;
        scale = c->intro_growth + (1 - c->intro_growth) * progress;
    }
    if (s->ending_ticks > 0 && s->ending_fade > 0) {
        int fade_left = s->ending_ticks - (s->ending_total - s->ending_fade);
        if (fade_left <= 0) {
            return;
        }
        scale = fmin(scale, (double)fade_left / (double)s->ending_fade);
    }
    if (scale <= 0) {
        return;
    }
    double size = fmax(sl->size * scale, 1);
    double half_w = size;
    double half_h = size * 0.7;
    if (sl->stage == slime_squashing && sl->phase_t > 0) {
        // 0 just landed and flat, 1 about to sit and full
        double squash = 0.5 + 0.5 * ambience_phase_progress(sl->phase_t, sl->phase);
        half_h *= squash;
        half_w *= 2 - squash;
    }
    if (sl->stage == slime_hopping) {
        half_h *= 1.15;
        half_w *= 0.9;
    }
    half_h = fmax(half_h, 0.5);
    half_w = fmax(half_w, 0.5);
    double center_x = sl->col;
    double center_y = sl->row - half_h;
    double body_hue = musl_fmod(sl->hue + 360, 360);
    struct ambience_rgba body =
        ambience_hsl_to_rgb(body_hue, ambience_clamp01(c->sat), ambience_clamp01(c->lmin + (c->lmax - c->lmin) * 0.5));
    struct ambience_rgba rim = ambience_hsl_to_rgb(body_hue, ambience_clamp01(c->sat * 0.7), ambience_clamp01(c->lmax * 0.92));
    if (sl->stage == slime_hopping) {
        struct ambience_rgba shadow = ambience_hsl_to_rgb(musl_fmod(c->meadow_hue + 360, 360),
                                                          ambience_clamp01(c->sat * 0.6), ambience_clamp01(c->lmin * 0.85));
        int shadow_r = (int)fmax(1, round(half_w * 0.7));
        int shadow_col = (int)round(sl->home_col);
        for (int dx = -shadow_r; dx <= shadow_r; dx++) {
            int x = shadow_col + dx;
            if (x >= 0 && x < s->w && baseline >= 0 && baseline < s->h) {
                slime_put_pixel(&s->grid, x, baseline, shadow);
            }
        }
    }
    int min_x = (int)floor(center_x - half_w);
    int max_x = (int)ceil(center_x + half_w);
    int min_y = (int)floor(center_y - half_h);
    int max_y = (int)ceil(center_y + half_h);
    int shine_from = (int)round(center_x - half_w * 0.55);
    int shine_to = (int)round(center_x - half_w * 0.1);
    for (int y = min_y; y <= max_y; y++) {
        if (y < 0 || y >= s->h) {
            continue;
        }
        for (int x = min_x; x <= max_x; x++) {
            if (x < 0 || x >= s->w) {
                continue;
            }
            double nx = ((double)x - center_x) / half_w;
            double ny = ((double)y - center_y) / half_h;
            double d2 = nx * nx + ny * ny;
            if (d2 > 1.05) {
                continue;
            }
            bool on_rim = d2 > 0.78 || (y == min_y && x >= shine_from && x <= shine_to);
            slime_put_pixel(&s->grid, x, y, on_rim ? rim : body);
        }
    }
}

static const struct ambience_grid *slime_frame(void *self) {
    struct slimes *s = self;
    if (s->grid.w != s->w || s->grid.h != s->h) {
        ambience_grid_resize(&s->grid, s->w, s->h);
    } else {
        ambience_grid_clear(&s->grid);
    }
    int baseline = slime_baseline_row(s);
    slime_paint_ground(s, baseline);
    slime_paint_grass(s, baseline);
    for (size_t i = 0; i < s->count; i++) {
        slime_paint_one(s, &s->list[i], baseline);
    }
    return &s->grid;
}

static bool slime_trigger(void *self, str name) {
    struct slimes *s = self;
    if (str_eq(name, STR("hop"))) {
        size_t i;
        if (!slime_pick_sitting(s, &i)) {
            ambience_log_add(&s->log, s->tick, STR("hop"), "skipped (no sitting slimes)");
            return true;
        }
        slime_start_hop(s, i, 1.0, true);
        ambience_log_add(&s->log, s->tick, STR("hop"), "slime %d (of %d)", (int)i + 1, (int)s->count);
    } else if (str_eq(name, STR("wave"))) {
        slime_start_wave(s, "triggered");
    } else if (str_eq(name, STR("calm"))) {
        slime_start_calm(s, "triggered");
    } else if (str_eq(name, STR("big-hop"))) {
        slime_start_big_hop(s, "triggered");
    } else if (str_eq(name, STR("intro"))) {
        slime_start_intro(s);
        ambience_log_add(&s->log, s->tick, STR("intro"), "started (dur=%d, growth=%.2f)", s->intro_total,
                         s->settings.intro_growth);
    } else if (str_eq(name, STR("ending"))) {
        slime_start_ending(s);
        ambience_log_add(&s->log, s->tick, STR("ending"), "started (fade=%d, linger=%d)", s->ending_fade,
                         s->ending_total - s->ending_fade);
    } else {
        return false;
    }
    return true;
}

static const void *slime_get_settings(void *self) {
    struct slimes *s = self;
    return &s->settings;
}

// New settings; a new count of slimes starts the row over.
static void slime_configure(void *self, const void *settings) {
    struct slimes *s = self;
    const struct slime_settings *next = settings;
    bool regrow = next->slime_count != s->settings.slime_count || s->count != (size_t)next->slime_count;
    memcpy(&s->settings, next, sizeof s->settings);
    if (regrow) {
        slime_reset(s);
    }
}

static enum ambience_lifecycle slime_lifecycle(void *self) {
    struct slimes *s = self;
    if (s->intro_ticks > 0) {
        return ambience_lifecycle_intro;
    }
    if (s->ending_ticks > 0) {
        return ambience_lifecycle_ending;
    }
    return ambience_lifecycle_running;
}

// The bytes a slime takes on the wire.
static constexpr size_t slime_wire_bytes = sizeof(double[7]) + 1 + sizeof(int32_t[2]);

// The Go's SlimesState, generator and slimes, as both the snapshot and the persisted state carry
// them.
static void slime_put(void *self, struct buf *out) {
    struct slimes *s = self;
    ambience_put_i64(out, s->tick);
    ambience_put_i32(out, s->intro_ticks);
    ambience_put_i32(out, s->intro_total);
    ambience_put_i32(out, s->ending_ticks);
    ambience_put_i32(out, s->ending_total);
    ambience_put_u8(out, slime_lifecycle(s));
    ambience_put_i32(out, s->ending_fade);
    ambience_put_i32(out, s->wave_ticks);
    ambience_put_i32(out, s->wave_total);
    ambience_put_i32(out, s->calm_ticks);
    ambience_put_i32(out, s->big_hop_ticks);
    ambience_put_u64(out, s->rng.state);
    ambience_put_u32(out, (uint32_t)s->count);
    for (size_t i = 0; i < s->count; i++) {
        const struct slime *sl = &s->list[i];
        ambience_put_f64(out, sl->col);
        ambience_put_f64(out, sl->row);
        ambience_put_f64(out, sl->v_col);
        ambience_put_f64(out, sl->v_row);
        ambience_put_u8(out, sl->stage);
        ambience_put_i32(out, sl->phase);
        ambience_put_i32(out, sl->phase_t);
        ambience_put_f64(out, sl->size);
        ambience_put_f64(out, sl->hue);
        ambience_put_f64(out, sl->home_col);
    }
}

// Reads what slime_put wrote, applying it only when all of it was there; no slimes is a fresh row,
// drawn from the restored generator as in the Go.
STATUS static enum status slime_restore(void *self, struct ambience_wire *in, struct error *err) {
    (void)err;
    struct slimes *s = self;
    int64_t tick = ambience_get_i64(in);
    int intro_ticks = ambience_get_i32(in);
    int intro_total = ambience_get_i32(in);
    int ending_ticks = ambience_get_i32(in);
    int ending_total = ambience_get_i32(in);
    (void)ambience_get_u8(in); // the lifecycle: derived
    int ending_fade = ambience_get_i32(in);
    int wave_ticks = ambience_get_i32(in);
    int wave_total = ambience_get_i32(in);
    int calm_ticks = ambience_get_i32(in);
    int big_hop_ticks = ambience_get_i32(in);
    uint64_t state = ambience_get_u64(in);
    size_t n = ambience_get_count(in, slime_wire_bytes);
    struct slime *list = n == 0 ? nullptr : ALLOC(s->a, struct slime, n);
    for (size_t i = 0; i < n; i++) {
        struct slime *sl = &list[i];
        sl->col = ambience_get_f64(in);
        sl->row = ambience_get_f64(in);
        sl->v_col = ambience_get_f64(in);
        sl->v_row = ambience_get_f64(in);
        sl->stage = ambience_get_u8(in);
        sl->phase = ambience_get_i32(in);
        sl->phase_t = ambience_get_i32(in);
        sl->size = ambience_get_f64(in);
        sl->hue = ambience_get_f64(in);
        sl->home_col = ambience_get_f64(in);
    }
    if (in->bad) {
        if (list != nullptr) {
            ALLOC_DROP(s->a, list, n);
        }
        return status_ok; // the envelope's check says what was cut short
    }
    s->tick = tick;
    s->intro_ticks = intro_ticks;
    s->intro_total = intro_total;
    s->ending_ticks = ending_ticks;
    s->ending_total = ending_total;
    s->ending_fade = ending_fade;
    s->wave_ticks = wave_ticks;
    s->wave_total = wave_total;
    s->calm_ticks = calm_ticks;
    s->big_hop_ticks = big_hop_ticks;
    if (state != 0) {
        ambience_rng_set_state(&s->rng, state);
    }
    if (n > 0) {
        slime_set_list(s, list, n);
    } else {
        slime_reset(s);
    }
    return status_ok;
}

static void slime_entropy(void *self, int64_t delta) {
    struct slimes *s = self;
    ambience_rng_mix(&s->rng, delta);
}

static int64_t slime_tick(void *self) {
    struct slimes *s = self;
    return s->tick;
}

static struct ambience_log *slime_log(void *self) {
    struct slimes *s = self;
    return &s->log;
}

const struct ambience_effect_def ambience_slimes = {
    .name = AMBIENCE_S("slimes"),
    .bare_zero = true,
    .knobs = slime_knobs,
    .knob_count = sizeof slime_knobs / sizeof slime_knobs[0],
    .settings_size = sizeof(struct slime_settings),
    .size = sizeof(struct slimes),
    .settle = slime_settle,
    .init = slime_init,
    .drop = slime_drop,
    .resize = slime_resize,
    .step = slime_step,
    .frame = slime_frame,
    .trigger = slime_trigger,
    .settings = slime_get_settings,
    .configure = slime_configure,
    .snapshot = slime_put,
    .restore = slime_restore,
    .persist = slime_put,
    .restore_persisted = slime_restore,
    .entropy = slime_entropy,
    .tick = slime_tick,
    .lifecycle = slime_lifecycle,
    .log = slime_log,
};
