// Fireflies: points of glow drifting over the dark, each blinking at its own rate, with bursts that
// brighten the whole field, shifts that gather it toward a focus and calms that quiet it (the Go's
// sim/fireflies.go). It has no intro or ending: it is the same field throughout.
#include <string.h>

#include "ambience_internal.h"

struct fly_settings {
    double drift, wander;
    int spawn, max;
    double hue, hue_sp, sat, lmin, lmax;
    int layers;
    double lbal;
    double blink_burst_p, cluster_shift_p, calm_p;
    int blink_burst_dur;
    double blink_burst_mult;
    int cluster_shift_dur;
    double cluster_pull;
    int calm_dur;
};

#define FLY_KNOB(store, field, ...) AMBIENCE_KNOB_AS(store, struct fly_settings, field, #field, __VA_ARGS__)

static const struct ambience_knob fly_knobs[] = {
    FLY_KNOB(double, drift, "drift", lever, "motion", float, 0.05, 0.6, 0.01, 0.18, "",
             "Base movement speed for drifting fireflies. Higher values make the field feel more active."),
    FLY_KNOB(double, wander, "wander", lever, "motion", float, 0.05, 1.0, 0.05, 0.4, "",
             "Per-step randomness in the movement vector. Higher values produce looser drifting paths."),
    FLY_KNOB(int, spawn, "spawn 1/", lever, "density", int, 1, 20, 1, 3, "",
             "One-in-N chance of adding a new firefly each tick while under the cap."),
    FLY_KNOB(int, max, "max lights", lever, "density", int, 4, 120, 1, 44, "",
             "Maximum number of active fireflies in the field."),
    FLY_KNOB(double, hue, "hue", lever, "color", float, 20, 140, 1, 72, "",
             "Base hue of the glow. Lower values warm toward yellow; higher values lean green."),
    FLY_KNOB(double, hue_sp, "hue spread", lever, "color", float, 0, 60, 1, 18, "",
             "Variation in glow hue across the firefly field."),
    FLY_KNOB(double, sat, "saturation", lever, "color", float, 0.05, 1, 0.01, 0.55, "",
             "Glow saturation. Lower values soften the lights toward pale lantern tones."),
    FLY_KNOB(double, lmin, "light min", lever, "color", float, 0.05, 0.9, 0.01, 0.45, "", "Minimum firefly lightness."),
    FLY_KNOB(double, lmax, "light max", lever, "color", float, 0.05, 0.98, 0.01, 0.9, "", "Maximum firefly lightness."),
    FLY_KNOB(int, layers, "layers", lever, "depth", int, 1, 2, 1, 2, "",
             "1 = single layer. 2 = brighter foreground and dimmer background drift."),
    FLY_KNOB(double, lbal, "bg balance", lever, "depth", float, 0.05, 0.95, 0.05, 0.45, "",
             "Fraction of lights assigned to the background layer."),
    FLY_KNOB(double, blink_burst_p, "blink burst", event, "", float, 0, 0.02, 0.0005, 0, "blink-burst",
             "Per-tick chance of a brief field-wide brightness surge."),
    FLY_KNOB(double, cluster_shift_p, "cluster shift", event, "", float, 0, 0.02, 0.0005, 0, "cluster-shift",
             "Per-tick chance of the field gathering toward a new focus point."),
    FLY_KNOB(double, calm_p, "calm", event, "", float, 0, 0.02, 0.0005, 0, "calm",
             "Per-tick chance of a quieter low-activity period."),
    FLY_KNOB(int, blink_burst_dur, "burst dur", event_mod, "blink-burst", int, 10, 200, 5, 55, "",
             "Typical blink-burst duration in ticks (jittered by +/-30%)."),
    FLY_KNOB(double, blink_burst_mult, "burst x", event_mod, "blink-burst", float, 1.05, 3, 0.05, 1.6, "",
             "Brightness multiplier during a blink burst."),
    FLY_KNOB(int, cluster_shift_dur, "cluster dur", event_mod, "cluster-shift", int, 10, 240, 5, 75, "",
             "How long the current cluster focus stays active."),
    FLY_KNOB(double, cluster_pull, "cluster pull", event_mod, "cluster-shift", float, 0.05, 2, 0.05, 0.65, "",
             "Strength of the pull toward the active cluster focus."),
    FLY_KNOB(int, calm_dur, "calm dur", event_mod, "calm", int, 10, 240, 5, 60, "",
             "Duration of the quieter low-activity window."),
};

struct fly {
    double row, col, v_row, v_col;
    struct ambience_rgba color;
    double phase, blink_rate;
    bool background;
};

struct fireflies {
    struct allocator *a;
    int w, h;
    struct ambience_grid grid;
    struct fly *flies;
    size_t len, cap;
    struct ambience_rng rng;
    struct fly_settings settings;
    int64_t tick;
    int blink_burst_ticks, calm_ticks, cluster_shift_ticks;
    double cluster_row, cluster_col;
    struct ambience_log log;
};

// The Go's withDefaults: a field at zero or below takes its default, and the lightness range is
// put in order.
static void fly_settle(void *settings) {
    struct fly_settings *s = settings;
    if (s->drift <= 0) {
        s->drift = 0.18;
    }
    if (s->wander <= 0) {
        s->wander = 0.4;
    }
    if (s->spawn <= 0) {
        s->spawn = 3;
    }
    if (s->max <= 0) {
        s->max = 44;
    }
    if (s->hue == 0) {
        s->hue = 72;
    }
    if (s->hue_sp <= 0) {
        s->hue_sp = 18;
    }
    if (s->sat <= 0) {
        s->sat = 0.55;
    }
    if (s->lmin <= 0) {
        s->lmin = 0.45;
    }
    if (s->lmax <= 0) {
        s->lmax = 0.9;
    }
    if (s->lmax < s->lmin) {
        double t = s->lmin;
        s->lmin = s->lmax;
        s->lmax = t;
    }
    if (s->layers <= 0) {
        s->layers = 2;
    }
    if (s->lbal <= 0) {
        s->lbal = 0.45;
    }
    if (s->blink_burst_dur <= 0) {
        s->blink_burst_dur = 55;
    }
    if (s->blink_burst_mult <= 0) {
        s->blink_burst_mult = 1.6;
    }
    if (s->cluster_shift_dur <= 0) {
        s->cluster_shift_dur = 75;
    }
    if (s->cluster_pull <= 0) {
        s->cluster_pull = 0.65;
    }
    if (s->calm_dur <= 0) {
        s->calm_dur = 60;
    }
}

static void fly_init(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings) {
    struct fireflies *f = self;
    f->a = a;
    f->w = w;
    f->h = h;
    ambience_grid_init(&f->grid, a, w, h);
    f->rng = ambience_rng_new(seed);
    memcpy(&f->settings, settings, sizeof f->settings);
    f->cluster_row = (double)h * 0.5;
    f->cluster_col = (double)w * 0.5;
    ambience_log_init(&f->log, a);
}

static void fly_drop(void *self) {
    struct fireflies *f = self;
    ambience_grid_drop(&f->grid);
    if (f->flies != nullptr) {
        ALLOC_DROP(f->a, f->flies, f->cap);
    }
    ambience_log_drop(&f->log);
}

// A fresh empty grid, painted again only by the next step (as the Go's Resize leaves it).
static void fly_resize(void *self, int w, int h) {
    struct fireflies *f = self;
    if (w == f->w && h == f->h) {
        return;
    }
    f->w = w;
    f->h = h;
    ambience_grid_resize(&f->grid, w, h);
    if (f->cluster_row > (double)h) {
        f->cluster_row = (double)h * 0.5;
    }
    if (f->cluster_col > (double)w) {
        f->cluster_col = (double)w * 0.5;
    }
}

static void fly_paint(struct fireflies *f, const struct fly *ff) {
    int gr = (int)round(ff->row);
    int gc = (int)round(ff->col);
    if (gr < 0 || gr >= f->h || gc < 0 || gc >= f->w) {
        return;
    }
    double base = (musl_sin(ff->phase) + 1) * 0.5;
    double glow = 0.15 + 0.85 * base * base;
    if (f->blink_burst_ticks > 0) {
        glow *= f->settings.blink_burst_mult;
    }
    if (f->calm_ticks > 0) {
        glow *= 0.7;
    }
    if (ff->background) {
        glow *= 0.75;
    }
    glow = ambience_clamp01(glow);
    struct ambience_rgba c = ff->color;
    c.r = (uint8_t)((double)c.r * glow);
    c.g = (uint8_t)((double)c.g * glow);
    c.b = (uint8_t)((double)c.b * glow);
    *ambience_cell(&f->grid, gc, gr) = (struct ambience_pixel){.filled = true, .c = c};
}

static void fly_paint_frame(struct fireflies *f) {
    ambience_grid_clear(&f->grid);
    for (size_t i = 0; i < f->len; i++) {
        fly_paint(f, &f->flies[i]);
    }
}

static void fly_spawn(struct fireflies *f) {
    const struct fly_settings *s = &f->settings;
    bool bg = s->layers >= 2 && ambience_rng_float(&f->rng) < s->lbal;
    double speed = s->drift * (0.55 + ambience_rng_float(&f->rng) * 0.9);
    if (bg) {
        speed *= 0.6;
    }
    double hue = musl_fmod(s->hue + (ambience_rng_float(&f->rng) * 2 - 1) * s->hue_sp + 360, 360);
    double lightness = s->lmin + ambience_rng_float(&f->rng) * (s->lmax - s->lmin);
    if (bg) {
        lightness *= 0.82;
    }
    struct ambience_rgba col = ambience_hsl_to_rgb(hue, s->sat, lightness);
    // The fields in the Go's order of drawing them.
    double row = ambience_rng_float(&f->rng) * (double)f->h;
    double c = ambience_rng_float(&f->rng) * (double)f->w;
    double v_row = (ambience_rng_float(&f->rng) * 2 - 1) * speed * 0.5;
    double v_col = (ambience_rng_float(&f->rng) * 2 - 1) * speed;
    double phase = ambience_rng_float(&f->rng) * 2 * AMBIENCE_PI;
    double rate = 0.04 + ambience_rng_float(&f->rng) * 0.07;
    AMBIENCE_RESERVE(f->a, f->flies, f->cap, f->len + 1);
    f->flies[f->len++] = (struct fly){
        .row = row,
        .col = c,
        .v_row = v_row,
        .v_col = v_col,
        .color = col,
        .phase = phase,
        .blink_rate = rate,
        .background = bg,
    };
}

static double fly_clamp(double v, double limit) {
    if (v > limit) {
        return limit;
    }
    if (v < -limit) {
        return -limit;
    }
    return v;
}

static void fly_move(struct fireflies *f, struct fly *ff) {
    const struct fly_settings *s = &f->settings;
    double wander = s->wander * 0.02;
    ff->v_col += (ambience_rng_float(&f->rng) * 2 - 1) * wander;
    ff->v_row += (ambience_rng_float(&f->rng) * 2 - 1) * wander * 0.7;
    double max_speed = s->drift * 2.2;
    if (ff->background) {
        max_speed *= 0.7;
    }
    ff->v_col = fly_clamp(ff->v_col, max_speed);
    ff->v_row = fly_clamp(ff->v_row, max_speed);
    if (f->cluster_shift_ticks > 0 && s->cluster_pull > 0) {
        ff->v_col += (f->cluster_col - ff->col) * s->cluster_pull * 0.0008;
        ff->v_row += (f->cluster_row - ff->row) * s->cluster_pull * 0.0005;
    }
    ff->col += ff->v_col;
    ff->row += ff->v_row;
    while (ff->col < 0) {
        ff->col += (double)f->w;
    }
    while (ff->col >= (double)f->w) {
        ff->col -= (double)f->w;
    }
    while (ff->row < 0) {
        ff->row += (double)f->h;
    }
    while (ff->row >= (double)f->h) {
        ff->row -= (double)f->h;
    }
    ff->phase += ff->blink_rate;
}

static void fly_start_burst(struct fireflies *f, const char *how) {
    f->blink_burst_ticks = ambience_jitter_int(&f->rng, f->settings.blink_burst_dur, 0.3);
    ambience_log_add(&f->log, f->tick, STR("blink-burst"), "%s (dur=%d, x%.2f)", how, f->blink_burst_ticks,
                     f->settings.blink_burst_mult);
}

static void fly_start_shift(struct fireflies *f, const char *how) {
    f->cluster_shift_ticks = ambience_jitter_int(&f->rng, f->settings.cluster_shift_dur, 0.3);
    f->cluster_row = ambience_rng_float(&f->rng) * (double)f->h;
    f->cluster_col = ambience_rng_float(&f->rng) * (double)f->w;
    ambience_log_add(&f->log, f->tick, STR("cluster-shift"), "%s (dur=%d, row=%.0f col=%.0f)", how,
                     f->cluster_shift_ticks, f->cluster_row, f->cluster_col);
}

static void fly_start_calm(struct fireflies *f, const char *how) {
    f->calm_ticks = ambience_jitter_int(&f->rng, f->settings.calm_dur, 0.3);
    ambience_log_add(&f->log, f->tick, STR("calm"), "%s (dur=%d)", how, f->calm_ticks);
}

static void fly_step(void *self) {
    struct fireflies *f = self;
    const struct fly_settings *s = &f->settings;
    f->tick++;
    if (f->blink_burst_ticks > 0) {
        f->blink_burst_ticks--;
    }
    if (f->calm_ticks > 0) {
        f->calm_ticks--;
    }
    if (f->cluster_shift_ticks > 0) {
        f->cluster_shift_ticks--;
    }
    if (f->blink_burst_ticks == 0 && ambience_rng_float(&f->rng) < s->blink_burst_p) {
        fly_start_burst(f, "started");
    }
    if (f->cluster_shift_ticks == 0 && ambience_rng_float(&f->rng) < s->cluster_shift_p) {
        fly_start_shift(f, "started");
    }
    if (f->calm_ticks == 0 && ambience_rng_float(&f->rng) < s->calm_p) {
        fly_start_calm(f, "started");
    }
    int spawn_every = s->spawn;
    if (f->calm_ticks > 0) {
        spawn_every *= 2;
    }
    if (spawn_every < 1) {
        spawn_every = 1;
    }
    if (f->len < (size_t)ambience_imax(s->max, 0) && ambience_rng_intn(&f->rng, spawn_every) == 0) {
        fly_spawn(f);
    }
    for (size_t i = 0; i < f->len; i++) {
        fly_move(f, &f->flies[i]);
    }
    fly_paint_frame(f);
}

// The grid as the last step (or snapshot restore) painted it.
static const struct ambience_grid *fly_frame(void *self) {
    struct fireflies *f = self;
    return &f->grid;
}

static bool fly_trigger(void *self, str name) {
    struct fireflies *f = self;
    if (str_eq(name, STR("blink-burst"))) {
        fly_start_burst(f, "triggered");
    } else if (str_eq(name, STR("cluster-shift"))) {
        fly_start_shift(f, "triggered");
    } else if (str_eq(name, STR("calm"))) {
        fly_start_calm(f, "triggered");
    } else {
        return false;
    }
    return true;
}

static const void *fly_get_settings(void *self) {
    struct fireflies *f = self;
    return &f->settings;
}

// New settings; a new drift scales every firefly's motion by the change, as the Go's SetConfig does.
static void fly_configure(void *self, const void *settings) {
    struct fireflies *f = self;
    const struct fly_settings *s = settings;
    if (f->settings.drift > 0 && s->drift != f->settings.drift) {
        double ratio = s->drift / f->settings.drift;
        for (size_t i = 0; i < f->len; i++) {
            f->flies[i].v_row *= ratio;
            f->flies[i].v_col *= ratio;
        }
    }
    memcpy(&f->settings, s, sizeof f->settings);
}

// The bytes a firefly takes on the wire.
static constexpr size_t fly_wire_bytes = 6 * 8 + 3 + 1;

// Its state (the Go's FirefliesState), generator and fireflies, as both the snapshot and the
// persisted state carry them.
static void fly_put(void *self, struct buf *out) {
    struct fireflies *f = self;
    ambience_put_i64(out, f->tick);
    ambience_put_i32(out, f->blink_burst_ticks);
    ambience_put_i32(out, f->calm_ticks);
    ambience_put_i32(out, f->cluster_shift_ticks);
    ambience_put_f64(out, f->cluster_row);
    ambience_put_f64(out, f->cluster_col);
    ambience_put_u64(out, f->rng.state);
    ambience_put_u32(out, (uint32_t)f->len);
    for (size_t i = 0; i < f->len; i++) {
        const struct fly *ff = &f->flies[i];
        ambience_put_f64(out, ff->row);
        ambience_put_f64(out, ff->col);
        ambience_put_f64(out, ff->v_row);
        ambience_put_f64(out, ff->v_col);
        ambience_put_u8(out, ff->color.r);
        ambience_put_u8(out, ff->color.g);
        ambience_put_u8(out, ff->color.b);
        ambience_put_f64(out, ff->phase);
        ambience_put_f64(out, ff->blink_rate);
        ambience_put_bool(out, ff->background);
    }
}

// Reads what fly_put wrote, applying it only when all of it was there.
static void fly_get(struct fireflies *f, struct ambience_wire *in) {
    int64_t tick = ambience_get_i64(in);
    int burst = ambience_get_i32(in);
    int calm = ambience_get_i32(in);
    int shift = ambience_get_i32(in);
    double row = ambience_get_f64(in);
    double col = ambience_get_f64(in);
    uint64_t state = ambience_get_u64(in);
    size_t n = ambience_get_count(in, fly_wire_bytes);
    struct fly *flies = n == 0 ? nullptr : ALLOC(f->a, struct fly, n);
    for (size_t i = 0; i < n; i++) {
        struct fly *ff = &flies[i];
        ff->row = ambience_get_f64(in);
        ff->col = ambience_get_f64(in);
        ff->v_row = ambience_get_f64(in);
        ff->v_col = ambience_get_f64(in);
        ff->color.r = ambience_get_u8(in);
        ff->color.g = ambience_get_u8(in);
        ff->color.b = ambience_get_u8(in);
        ff->color.a = 0xff;
        ff->phase = ambience_get_f64(in);
        ff->blink_rate = ambience_get_f64(in);
        ff->background = ambience_get_bool(in);
    }
    if (in->bad) {
        if (flies != nullptr) {
            ALLOC_DROP(f->a, flies, n);
        }
        return; // the envelope's check says what was cut short
    }
    f->tick = tick;
    f->blink_burst_ticks = burst;
    f->calm_ticks = calm;
    f->cluster_shift_ticks = shift;
    f->cluster_row = row;
    f->cluster_col = col;
    if (state != 0) {
        ambience_rng_set_state(&f->rng, state);
    }
    if (f->flies != nullptr) {
        ALLOC_DROP(f->a, f->flies, f->cap);
    }
    f->flies = flies;
    f->len = n;
    f->cap = n;
}

// A snapshot restored is painted at once; a persisted state waits for the next step, as in the Go.
STATUS static enum status fly_restore(void *self, struct ambience_wire *in, struct error *err) {
    (void)err;
    struct fireflies *f = self;
    fly_get(f, in);
    if (!in->bad) {
        fly_paint_frame(f);
    }
    return status_ok;
}

STATUS static enum status fly_restore_persisted(void *self, struct ambience_wire *in, struct error *err) {
    (void)err;
    fly_get(self, in);
    return status_ok;
}

static void fly_entropy(void *self, int64_t delta) {
    struct fireflies *f = self;
    ambience_rng_mix(&f->rng, delta);
}

static int64_t fly_tick(void *self) {
    struct fireflies *f = self;
    return f->tick;
}

static enum ambience_lifecycle fly_lifecycle(void *self) {
    (void)self;
    return ambience_lifecycle_running;
}

static struct ambience_log *fly_log(void *self) {
    struct fireflies *f = self;
    return &f->log;
}

const struct ambience_effect_def ambience_fireflies = {
    .name = AMBIENCE_S("fireflies"),
    .bare_zero = true,
    .knobs = fly_knobs,
    .knob_count = sizeof fly_knobs / sizeof fly_knobs[0],
    .settings_size = sizeof(struct fly_settings),
    .size = sizeof(struct fireflies),
    .settle = fly_settle,
    .init = fly_init,
    .drop = fly_drop,
    .resize = fly_resize,
    .step = fly_step,
    .frame = fly_frame,
    .trigger = fly_trigger,
    .settings = fly_get_settings,
    .configure = fly_configure,
    .snapshot = fly_put,
    .restore = fly_restore,
    .persist = fly_put,
    .restore_persisted = fly_restore_persisted,
    .entropy = fly_entropy,
    .tick = fly_tick,
    .lifecycle = fly_lifecycle,
    .log = fly_log,
};
