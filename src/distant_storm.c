// Distant storm: a cloud bank over a far sea horizon, with lightning forking through it and
// lighting the sea, afterglow, faster cloud drift, slow thunder pulses and quiet spells, an intro
// that brings the bank in and an ending that thins it away (the Go's sim/distant_storm.go and the
// distant-storm parts of sim/procedural_renderers.go).
#include <string.h>

#include "ambience_internal.h"

struct storm_settings {
    double intro_dur, intro_storm;
    double ending_dur, ending_linger, ending_storm;
    double horizon, cloud_height, cloud_density, cloud_drift, sea_swell, sea_speed, glow;
    double hue, hue_sp, sat, lmin, lmax;
    double lightning_p, afterglow_p, cloud_drift_p, distant_thunder_p, quiet_horizon_p;
    double lightning_dur, lightning_mult, afterglow_dur, afterglow_mult, cloud_drift_dur, cloud_drift_mult;
    double distant_thunder_dur, distant_thunder_mult, quiet_horizon_dur, quiet_horizon_mult;
};

#define STORM_KNOB(field, ...) AMBIENCE_KNOB(struct storm_settings, field, #field, __VA_ARGS__)

static const struct ambience_knob storm_knobs[] = {
    STORM_KNOB(intro_dur, "intro dur", spawn, "introduction", int, 10, 200, 5, 55, "intro",
               "Ticks spent bringing the cloud bank in from a near-clear horizon."),
    STORM_KNOB(intro_storm, "intro storm", spawn, "introduction", float, 0.05, 0.5, 0.01, 0.20, "",
               "Starting fraction of the full storm presence before the cloud bank settles in."),
    STORM_KNOB(ending_dur, "ending dur", end, "ending", int, 10, 220, 5, 70, "ending",
               "Ticks spent thinning the cloud bank and letting the last glow fade."),
    STORM_KNOB(ending_linger, "ending linger", end, "ending", int, 0, 160, 5, 20, "",
               "Extra quiet ticks after the storm has mostly cleared."),
    STORM_KNOB(ending_storm, "ending storm", end, "ending", float, 0.02, 0.35, 0.01, 0.10, "",
               "Residual cloud presence near the end of the outro."),
    STORM_KNOB(horizon, "horizon", lever, "scene", float, 0.55, 0.86, 0.01, 0.72, "",
               "Height of the sea horizon in the frame. Lower values give more sky, higher values more sea."),
    STORM_KNOB(cloud_height, "cloud height", lever, "sky", float, 0.12, 0.6, 0.01, 0.34, "",
               "Vertical thickness of the cloud bank above the horizon as a fraction of the frame."),
    STORM_KNOB(cloud_density, "cloud density", lever, "sky", float, 0.15, 1.0, 0.02, 0.62, "",
               "Opacity of the cloud bank; lower values let more sky show through."),
    STORM_KNOB(cloud_drift, "cloud drift", lever, "sky", float, 0.0, 0.4, 0.01, 0.06, "",
               "Horizontal drift speed of the cloud bank along the horizon."),
    STORM_KNOB(sea_swell, "sea swell", lever, "sea", float, 0.5, 8.0, 0.1, 2.6, "",
               "Vertical amplitude of the long sea swells rolling under the storm."),
    STORM_KNOB(sea_speed, "sea speed", lever, "sea", float, 0.02, 0.4, 0.01, 0.12, "",
               "How quickly the sea swells advance across the frame."),
    STORM_KNOB(glow, "glow", lever, "sky", float, 0.02, 0.5, 0.01, 0.16, "", "Residual horizon glow under the cloud bank."),
    STORM_KNOB(hue, "hue", lever, "color", float, 190, 250, 1, 220, "",
               "Base storm hue. Lower values lean teal-grey; higher values lean deep blue-violet."),
    STORM_KNOB(hue_sp, "hue spread", lever, "color", float, 0, 30, 1, 14, "",
               "Variation between cloud bank, horizon glow, and sea tones."),
    STORM_KNOB(sat, "saturation", lever, "color", float, 0.05, 0.7, 0.01, 0.32, "", "Overall scene saturation for sky and sea."),
    STORM_KNOB(lmin, "light min", lever, "color", float, 0.04, 0.4, 0.01, 0.10, "",
               "Minimum lightness used for the darkest clouds and deepest sea."),
    STORM_KNOB(lmax, "light max", lever, "color", float, 0.4, 0.95, 0.01, 0.78, "",
               "Maximum lightness used for horizon glow, foam, and lightning."),
    STORM_KNOB(lightning_p, "lightning", event, "", float, 0, 0.04, 0.0005, 0, "lightning-flash",
               "Per-tick chance of a brief lightning flash illuminating the cloud bank."),
    STORM_KNOB(afterglow_p, "afterglow", event, "", float, 0, 0.03, 0.0005, 0, "afterglow",
               "Per-tick chance of a soft residual glow inside the cloud bank."),
    STORM_KNOB(cloud_drift_p, "drift shift", event, "", float, 0, 0.02, 0.0005, 0, "cloud-drift",
               "Per-tick chance of the cloud edge stretching and drifting faster."),
    STORM_KNOB(distant_thunder_p, "thunder pulse", event, "", float, 0, 0.02, 0.0005, 0, "distant-thunder",
               "Per-tick chance of a slow, dim pulse through the cloud bank."),
    STORM_KNOB(quiet_horizon_p, "quiet horizon", event, "", float, 0, 0.02, 0.0005, 0, "quiet-horizon",
               "Per-tick chance of a quiet interval with no new flashes."),
    // The Go's schema says 6 and 2.4 for a flash, but its defaults, which the storm runs with,
    // are 5 and 2.5; these are what runs.
    STORM_KNOB(lightning_dur, "flash dur", event_mod, "lightning", int, 2, 30, 1, 5, "",
               "Duration in ticks of a single lightning flash."),
    STORM_KNOB(lightning_mult, "flash x", event_mod, "lightning", float, 1.2, 4, 0.1, 2.5, "",
               "Brightness multiplier applied to the cloud bank during a lightning flash."),
    STORM_KNOB(afterglow_dur, "afterglow dur", event_mod, "afterglow", int, 5, 120, 5, 34, "",
               "Duration of the soft glow tail after a flash."),
    STORM_KNOB(afterglow_mult, "afterglow x", event_mod, "afterglow", float, 1.05, 2.2, 0.05, 1.35, "",
               "Cloud-bank brightness multiplier for the glow tail."),
    STORM_KNOB(cloud_drift_dur, "drift dur", event_mod, "cloud drift", int, 15, 220, 5, 90, "",
               "Duration of a faster cloud-drift interval."),
    STORM_KNOB(cloud_drift_mult, "drift x", event_mod, "cloud drift", float, 1.05, 4, 0.05, 2.15, "",
               "Drift-speed multiplier while the cloud-drift event is active."),
    STORM_KNOB(distant_thunder_dur, "thunder dur", event_mod, "distant thunder", int, 10, 120, 5, 48, "",
               "Duration of the slow visual thunder pulse."),
    STORM_KNOB(distant_thunder_mult, "thunder x", event_mod, "distant thunder", float, 1.05, 2.5, 0.05, 1.45, "",
               "Cloud-bank pulse multiplier for distant thunder."),
    STORM_KNOB(quiet_horizon_dur, "quiet dur", event_mod, "quiet horizon", int, 20, 300, 5, 150, "",
               "Duration of the no-flash quiet interval."),
    STORM_KNOB(quiet_horizon_mult, "quiet x", event_mod, "quiet horizon", float, 0.1, 1, 0.05, 0.58, "",
               "Storm intensity multiplier while quiet horizon is active."),
};

#define STORM_DEF(field) \
    ambience_knob_default(storm_knobs, sizeof storm_knobs / sizeof storm_knobs[0], offsetof(struct storm_settings, field))
#define STORM_POSITIVE(s, field)       \
    if ((s)->field <= 0) {             \
        (s)->field = STORM_DEF(field); \
    }

// The Go's mergeDistantStormDefaults.
static void storm_settle(void *settings) {
    struct storm_settings *s = settings;
    STORM_POSITIVE(s, intro_dur)
    s->intro_storm = ambience_clamp01(s->intro_storm);
    STORM_POSITIVE(s, ending_dur)
    if (s->ending_linger < 0) {
        s->ending_linger = 0;
    }
    s->ending_storm = ambience_clamp01(s->ending_storm);
    STORM_POSITIVE(s, horizon)
    STORM_POSITIVE(s, cloud_height)
    STORM_POSITIVE(s, cloud_density)
    if (s->cloud_drift < 0) {
        s->cloud_drift = 0;
    }
    STORM_POSITIVE(s, sea_swell)
    STORM_POSITIVE(s, sea_speed)
    STORM_POSITIVE(s, glow)
    if (s->hue == 0) {
        s->hue = STORM_DEF(hue);
    }
    if (s->hue_sp < 0) {
        s->hue_sp = 0;
    }
    STORM_POSITIVE(s, sat)
    STORM_POSITIVE(s, lmin)
    STORM_POSITIVE(s, lmax)
    if (s->lmax < s->lmin) {
        double t = s->lmin;
        s->lmin = s->lmax;
        s->lmax = t;
    }
    STORM_POSITIVE(s, lightning_dur)
    STORM_POSITIVE(s, lightning_mult)
    STORM_POSITIVE(s, afterglow_dur)
    STORM_POSITIVE(s, cloud_drift_dur)
    STORM_POSITIVE(s, distant_thunder_dur)
    STORM_POSITIVE(s, quiet_horizon_dur)
    STORM_POSITIVE(s, afterglow_mult)
    STORM_POSITIVE(s, cloud_drift_mult)
    STORM_POSITIVE(s, distant_thunder_mult)
    STORM_POSITIVE(s, quiet_horizon_mult)
}

enum storm_timer { storm_intro, storm_ending, storm_lightning, storm_afterglow, storm_cloud_drift, storm_thunder, storm_quiet };
enum storm_value {
    storm_lightning_gain,
    storm_lightning_seed,
    storm_afterglow_total,
    storm_afterglow_gain,
    storm_cloud_drift_total,
    storm_cloud_drift_bias,
    storm_thunder_total,
    storm_thunder_gain,
    storm_intro_total,
    storm_ending_total,
};

struct storm {
    struct ambience_proc p;
    struct storm_settings s;
};

static void storm_init(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings) {
    struct storm *st = self;
    ambience_proc_init(&st->p, a, w, h, seed);
    memcpy(&st->s, settings, sizeof st->s);
}

static void storm_start_afterglow(struct storm *st, const char *verb) {
    struct ambience_proc *p = &st->p;
    p->timers[storm_afterglow] =
        ambience_imax(p->timers[storm_afterglow], ambience_jitter_int(&p->rng, ambience_proc_int(st->s.afterglow_dur), 0.25));
    ambience_proc_set(p, storm_afterglow_total, p->timers[storm_afterglow]);
    ambience_proc_set(p, storm_afterglow_gain, st->s.afterglow_mult * (0.92 + (ambience_rng_float(&p->rng) * 0.18)));
    ambience_log_add(&p->log, p->tick, STR("afterglow"), "%s (dur=%d, x%.2f)", verb, p->timers[storm_afterglow],
                     p->values[storm_afterglow_gain]);
}

static void storm_start_lightning(struct storm *st, const char *verb) {
    struct ambience_proc *p = &st->p;
    p->timers[storm_lightning] = ambience_jitter_int(&p->rng, ambience_proc_int(st->s.lightning_dur), 0.4);
    ambience_proc_set(p, storm_lightning_gain, st->s.lightning_mult * (0.85 + (ambience_rng_float(&p->rng) * 0.45)));
    ambience_proc_set(p, storm_lightning_seed, (double)(ambience_rng_int63(&p->rng) & 0xffff));
    storm_start_afterglow(st, "tail");
    ambience_log_add(&p->log, p->tick, STR("lightning-flash"), "%s (dur=%d, x%.2f)", verb, p->timers[storm_lightning],
                     p->values[storm_lightning_gain]);
}

static void storm_start_cloud_drift(struct storm *st, const char *verb) {
    struct ambience_proc *p = &st->p;
    p->timers[storm_cloud_drift] = ambience_jitter_int(&p->rng, ambience_proc_int(st->s.cloud_drift_dur), 0.25);
    ambience_proc_set(p, storm_cloud_drift_total, p->timers[storm_cloud_drift]);
    ambience_proc_set(p, storm_cloud_drift_bias, ((ambience_rng_float(&p->rng) * 2) - 1) * 8);
    ambience_log_add(&p->log, p->tick, STR("cloud-drift"), "%s (dur=%d, x%.2f)", verb, p->timers[storm_cloud_drift],
                     st->s.cloud_drift_mult);
}

static void storm_start_thunder(struct storm *st, const char *verb) {
    struct ambience_proc *p = &st->p;
    p->timers[storm_thunder] = ambience_jitter_int(&p->rng, ambience_proc_int(st->s.distant_thunder_dur), 0.25);
    ambience_proc_set(p, storm_thunder_total, p->timers[storm_thunder]);
    ambience_proc_set(p, storm_thunder_gain, st->s.distant_thunder_mult * (0.9 + (ambience_rng_float(&p->rng) * 0.2)));
    ambience_log_add(&p->log, p->tick, STR("distant-thunder"), "%s (dur=%d, x%.2f)", verb, p->timers[storm_thunder],
                     p->values[storm_thunder_gain]);
}

static void storm_start_quiet(struct storm *st, const char *verb) {
    struct ambience_proc *p = &st->p;
    p->timers[storm_quiet] = ambience_jitter_int(&p->rng, ambience_proc_int(st->s.quiet_horizon_dur), 0.25);
    p->timers[storm_lightning] = 0;
    ambience_proc_set(p, storm_lightning_gain, 1);
    ambience_proc_unset(p, storm_lightning_seed);
    ambience_log_add(&p->log, p->tick, STR("quiet-horizon"), "%s (dur=%d, x%.2f)", verb, p->timers[storm_quiet],
                     st->s.quiet_horizon_mult);
}

static bool storm_trigger(void *self, str name) {
    struct storm *st = self;
    struct ambience_proc *p = &st->p;
    if (str_eq(name, STR("lightning-flash"))) {
        storm_start_lightning(st, "triggered");
    } else if (str_eq(name, STR("afterglow"))) {
        storm_start_afterglow(st, "triggered");
    } else if (str_eq(name, STR("cloud-drift"))) {
        storm_start_cloud_drift(st, "triggered");
    } else if (str_eq(name, STR("distant-thunder"))) {
        storm_start_thunder(st, "triggered");
    } else if (str_eq(name, STR("quiet-horizon"))) {
        storm_start_quiet(st, "triggered");
    } else if (str_eq(name, STR("intro"))) {
        p->timers[storm_lightning] = 0;
        p->timers[storm_afterglow] = 0;
        p->timers[storm_cloud_drift] = 0;
        p->timers[storm_thunder] = 0;
        p->timers[storm_quiet] = 0;
        p->timers[storm_ending] = 0;
        ambience_proc_set(p, storm_lightning_gain, 1);
        ambience_proc_set(p, storm_afterglow_gain, 1);
        ambience_proc_set(p, storm_thunder_gain, 1);
        ambience_proc_set(p, storm_cloud_drift_bias, 0);
        p->timers[storm_intro] = ambience_proc_int(st->s.intro_dur);
        ambience_proc_set(p, storm_intro_total, p->timers[storm_intro]);
        ambience_log_add(&p->log, p->tick, STR("intro"), "started (dur=%d, storm=%.2f)", p->timers[storm_intro],
                         st->s.intro_storm);
    } else if (str_eq(name, STR("ending"))) {
        // The afterglow fades out on its own.
        p->timers[storm_intro] = 0;
        p->timers[storm_lightning] = 0;
        p->timers[storm_cloud_drift] = 0;
        p->timers[storm_thunder] = 0;
        p->timers[storm_quiet] = 0;
        ambience_proc_set(p, storm_lightning_gain, 1);
        ambience_proc_set(p, storm_thunder_gain, 1);
        ambience_proc_set(p, storm_cloud_drift_bias, 0);
        int total = ambience_proc_ending_total(st->s.ending_dur, st->s.ending_linger);
        p->timers[storm_ending] = total;
        ambience_proc_set(p, storm_ending_total, total);
        ambience_log_add(&p->log, p->tick, STR("ending"), "started (fade=%d, linger=%d)",
                         ambience_proc_int(st->s.ending_dur), ambience_proc_int(st->s.ending_linger));
    } else {
        return false;
    }
    return true;
}

static void storm_step(void *self) {
    struct storm *st = self;
    struct ambience_proc *p = &st->p;
    ambience_proc_advance(p);
    if (p->timers[storm_lightning] <= 0) {
        ambience_proc_set(p, storm_lightning_gain, 1);
        ambience_proc_unset(p, storm_lightning_seed);
    }
    if (p->timers[storm_afterglow] <= 0) {
        ambience_proc_set(p, storm_afterglow_gain, 1);
        ambience_proc_unset(p, storm_afterglow_total);
    }
    if (p->timers[storm_cloud_drift] <= 0) {
        ambience_proc_set(p, storm_cloud_drift_bias, 0);
        ambience_proc_unset(p, storm_cloud_drift_total);
    }
    if (p->timers[storm_thunder] <= 0) {
        ambience_proc_set(p, storm_thunder_gain, 1);
        ambience_proc_unset(p, storm_thunder_total);
    }
    if (p->timers[storm_intro] <= 0) {
        ambience_proc_unset(p, storm_intro_total);
    }
    if (p->timers[storm_ending] <= 0) {
        ambience_proc_unset(p, storm_ending_total);
    }
    if (p->timers[storm_intro] > 0 || p->timers[storm_ending] > 0) {
        return;
    }
    const struct storm_settings *s = &st->s;
    if (p->timers[storm_lightning] <= 0 && p->timers[storm_quiet] <= 0 && s->lightning_p > 0 &&
        ambience_rng_float(&p->rng) < s->lightning_p) {
        storm_start_lightning(st, "started");
    }
    if (p->timers[storm_afterglow] <= 0 && s->afterglow_p > 0 && ambience_rng_float(&p->rng) < s->afterglow_p) {
        storm_start_afterglow(st, "started");
    }
    if (p->timers[storm_cloud_drift] <= 0 && s->cloud_drift_p > 0 && ambience_rng_float(&p->rng) < s->cloud_drift_p) {
        storm_start_cloud_drift(st, "started");
    }
    if (p->timers[storm_thunder] <= 0 && s->distant_thunder_p > 0 && ambience_rng_float(&p->rng) < s->distant_thunder_p) {
        storm_start_thunder(st, "started");
    }
    if (p->timers[storm_quiet] <= 0 && s->quiet_horizon_p > 0 && ambience_rng_float(&p->rng) < s->quiet_horizon_p) {
        storm_start_quiet(st, "started");
    }
}

static enum ambience_lifecycle storm_lifecycle(void *self) {
    struct storm *st = self;
    if (st->p.timers[storm_intro] > 0) {
        return ambience_lifecycle_intro;
    }
    if (st->p.timers[storm_ending] > 0) {
        return ambience_lifecycle_ending;
    }
    return ambience_lifecycle_running;
}

// ---- painting

static double storm_level(const struct storm *st) {
    const struct ambience_proc *p = &st->p;
    const struct storm_settings *s = &st->s;
    double level = 1.0;
    if (p->timers[storm_thunder] > 0) {
        level *= ambience_proc_value(p, storm_thunder_gain, s->distant_thunder_mult);
    }
    if (p->timers[storm_quiet] > 0) {
        level *= s->quiet_horizon_mult;
    }
    if (p->timers[storm_intro] > 0) {
        int total = (int)round(ambience_proc_value(p, storm_intro_total, s->intro_dur));
        level *= s->intro_storm + ((1 - s->intro_storm) * ambience_phase_progress(total, p->timers[storm_intro]));
    }
    if (p->timers[storm_ending] > 0) {
        int total = (int)round(ambience_proc_value(p, storm_ending_total, s->ending_dur + s->ending_linger));
        level *= 1 - ((1 - s->ending_storm) * ambience_phase_progress(total, p->timers[storm_ending]));
    }
    return ambience_dmax(0.04, level);
}

// What a frame paints with, worked out once.
struct storm_view {
    double level, flash_gain, afterglow_gain, thunder_pulse, density, drift;
    int horizon, cloud_h, cloud_top;
};

static struct storm_view storm_view_over(const struct storm *st, const struct ambience_canvas *c) {
    const struct ambience_proc *p = &st->p;
    const struct storm_settings *s = &st->s;
    struct storm_view f = {.level = storm_level(st), .flash_gain = 1.0, .afterglow_gain = 1.0};
    if (p->timers[storm_lightning] > 0) {
        f.flash_gain = ambience_proc_value(p, storm_lightning_gain, s->lightning_mult);
    }
    if (p->timers[storm_afterglow] > 0) {
        int total = (int)round(ambience_proc_value(p, storm_afterglow_total, s->afterglow_dur));
        double fade = 1 - ambience_phase_progress(total, p->timers[storm_afterglow]);
        f.afterglow_gain = 1 + ((ambience_proc_value(p, storm_afterglow_gain, s->afterglow_mult) - 1) * ambience_clamp01(fade));
    }
    if (p->timers[storm_thunder] > 0) {
        int total = (int)round(ambience_proc_value(p, storm_thunder_total, s->distant_thunder_dur));
        double progress = ambience_phase_progress(total, p->timers[storm_thunder]);
        f.thunder_pulse = musl_sin(progress * AMBIENCE_PI) * (ambience_proc_value(p, storm_thunder_gain, s->distant_thunder_mult) - 1);
    }
    f.horizon = ambience_imax(8, ambience_imin(c->h - 8, (int)floor((double)c->h * s->horizon)));
    f.cloud_h = ambience_imax(4, (int)round((double)c->h * s->cloud_height));
    f.cloud_top = ambience_imax(0, f.horizon - f.cloud_h);
    double drift_mult = 1.0;
    if (p->timers[storm_cloud_drift] > 0) {
        int total = (int)round(ambience_proc_value(p, storm_cloud_drift_total, s->cloud_drift_dur));
        double progress = ambience_phase_progress(total, p->timers[storm_cloud_drift]);
        drift_mult = 1 + ((s->cloud_drift_mult - 1) * musl_sin(progress * AMBIENCE_PI));
    }
    f.drift = (s->cloud_drift * drift_mult * (double)c->tick) + ambience_proc_value(p, storm_cloud_drift_bias, 0);
    f.density = ambience_clamp01(s->cloud_density) * f.level;
    return f;
}

// How far down the cloud bank a row is, 0 at its top and 1 at the horizon.
static double storm_cloud_depth(const struct storm_view *f, int y) {
    return (double)(y - f->cloud_top) / ambience_dmax(1, (double)(f->horizon - 1 - f->cloud_top));
}

static void storm_sky(const struct storm *st, struct ambience_canvas *c, const struct storm_view *f) {
    const struct storm_settings *s = &st->s;
    struct ambience_rgba top = ambience_hsl(s->hue + 10, s->sat * 0.4, s->lmin + ((s->lmax - s->lmin) * 0.32));
    struct ambience_rgba mid = ambience_hsl(s->hue, s->sat * 0.55, s->lmin + ((s->lmax - s->lmin) * 0.18));
    for (int y = 0; y < f->horizon; y++) {
        double t = (double)y / ambience_dmax(1, (double)(f->horizon - 1));
        ambience_fill_rect(c, 0, y, c->w, 1, ambience_mix(top, mid, t));
    }
    double glow = ambience_clamp01(s->glow);
    int band = ambience_imax(3, (int)round((double)c->h * 0.06));
    struct ambience_rgba glow_col = ambience_hsl(s->hue - (s->hue_sp * 0.6), s->sat * 0.6, s->lmax * 0.94);
    for (int i = 0; i < band; i++) {
        int row = f->horizon - band + i;
        if (row < 0 || row >= c->h) {
            continue;
        }
        double fade = (double)i / ambience_dmax(1, (double)(band - 1));
        ambience_fill_rect_alpha(c, 0, row, c->w, 1, glow_col, ambience_clamp01(glow * 0.6 * fade));
    }
}

static void storm_clouds(const struct storm *st, struct ambience_canvas *c, const struct storm_view *f) {
    const struct storm_settings *s = &st->s;
    struct ambience_rgba base = ambience_hsl(s->hue + (s->hue_sp * 0.3), s->sat * 0.5, s->lmin + ((s->lmax - s->lmin) * 0.08));
    struct ambience_rgba core = ambience_hsl(s->hue + (s->hue_sp * 0.5), s->sat * 0.7, s->lmin * 0.85);
    for (int y = f->cloud_top; y < f->horizon; y++) {
        double depth = storm_cloud_depth(f, y);
        ambience_fill_rect_alpha(c, 0, y, c->w, 1, ambience_mix(core, base, 1 - depth),
                                 ambience_clamp01((0.18 + (depth * 0.62)) * f->density));
    }
    int bumps = ambience_imax(6, (int)round((double)c->w * 0.08));
    for (int i = 0; i < bumps; i++) {
        double base_x = ambience_positive_mod(((double)i * (double)c->w / (double)bumps) - f->drift +
                                                  (ambience_canvas_hash(c, 40100 + i) * 4),
                                              (double)c->w);
        int size = 2 + (int)round(ambience_canvas_hash(c, 40200 + i) * (double)f->cloud_h * 0.45);
        double hue = s->hue + (s->hue_sp * (ambience_canvas_hash(c, 40300 + i) - 0.5) * 0.6);
        struct ambience_rgba lump = ambience_hsl(
            hue, s->sat * 0.55, s->lmin + ((s->lmax - s->lmin) * 0.1) + (ambience_canvas_hash(c, 40400 + i) * 0.04));
        int bx = (int)round(base_x);
        int lift = (int)round(musl_sin((base_x * 0.04) + (double)i) * 1.2);
        for (int dx = -size; dx <= size; dx++) {
            for (int dy = 0; dy < size; dy++) {
                double edge = 1 - (musl_hypot((double)dx, (double)dy * 1.4) / ambience_dmax(1, (double)size));
                if (edge <= 0) {
                    continue;
                }
                ambience_paint_px_alpha(c, bx + dx, f->cloud_top + dy + lift, lump, ambience_clamp01(edge * 0.55 * f->density));
            }
        }
    }
    if (f->afterglow_gain > 1 || f->thunder_pulse > 0) {
        struct ambience_rgba glow = ambience_hsl(s->hue - (s->hue_sp * 0.5), s->sat * 0.22, s->lmax * 0.86);
        double alpha = ambience_clamp01(((f->afterglow_gain - 1) * 0.42) + (f->thunder_pulse * 0.22));
        for (int y = f->cloud_top; y < f->horizon; y++) {
            ambience_fill_rect_alpha(c, 0, y, c->w, 1, glow, alpha * (0.18 + (storm_cloud_depth(f, y) * 0.44)));
        }
    }
}

// A flash washes the cloud bank and forks a bolt through it at the flash's own column.
static void storm_flash(const struct storm *st, struct ambience_canvas *c, const struct storm_view *f) {
    const struct storm_settings *s = &st->s;
    double alpha = ambience_clamp01(ambience_dmin(0.9, (f->flash_gain - 1) * 0.45));
    struct ambience_rgba wash = ambience_hsl(s->hue - (s->hue_sp * 0.5), s->sat * 0.18, s->lmax * 1.02);
    for (int y = f->cloud_top; y < f->horizon; y++) {
        ambience_fill_rect_alpha(c, 0, y, c->w, 1, wash, ambience_clamp01(alpha * (0.35 + (storm_cloud_depth(f, y) * 0.55))));
    }
    double seed_x = ambience_positive_mod(ambience_proc_value(&st->p, storm_lightning_seed, 0) * 7.31, (double)c->w);
    struct ambience_rgba bolt = ambience_hsl(s->hue - s->hue_sp, s->sat * 0.1, s->lmax * 1.04);
    int x = (int)round(seed_x);
    for (int y = f->cloud_top + 1; y < f->horizon - 1; y++) {
        ambience_paint_px(c, x, y, bolt);
        ambience_paint_px_alpha(c, x - 1, y, bolt, 0.5);
        ambience_paint_px_alpha(c, x + 1, y, bolt, 0.5);
        double h = ambience_canvas_hash(c, 40500 + (y * 7));
        if (h > 0.66) {
            x++;
        } else if (h < 0.33) {
            x--;
        }
    }
}

static void storm_sea(const struct storm *st, struct ambience_canvas *c, const struct storm_view *f, int *surface) {
    const struct storm_settings *s = &st->s;
    struct ambience_rgba top = ambience_hsl(s->hue + (s->hue_sp * 0.2), s->sat * 0.7, s->lmin + ((s->lmax - s->lmin) * 0.18));
    struct ambience_rgba low = ambience_hsl(s->hue + (s->hue_sp * 0.5), s->sat * 0.6, s->lmin * 0.9);
    for (int y = f->horizon; y < c->h; y++) {
        double depth = (double)(y - f->horizon) / ambience_dmax(1, (double)(c->h - f->horizon));
        ambience_fill_rect(c, 0, y, c->w, 1, ambience_mix(top, low, depth));
    }
    double phase = (double)c->tick * s->sea_speed * 0.1;
    struct ambience_rgba swell = ambience_hsl(s->hue + (s->hue_sp * 0.1), s->sat * 0.5, s->lmin + ((s->lmax - s->lmin) * 0.32));
    struct ambience_rgba crest = ambience_hsl(s->hue - (s->hue_sp * 0.4), s->sat * 0.32, s->lmax * 0.92);
    for (int x = 0; x < c->w; x++) {
        double w1 = musl_sin(((double)x * 0.08) + phase) * s->sea_swell;
        double w2 = musl_sin(((double)x * 0.04) - (phase * 0.7) + 1.3) * s->sea_swell * 0.4;
        surface[x] = f->horizon + (int)round((w1 + w2) * f->level * 0.35);
    }
    for (int x = 0; x < c->w; x++) {
        int row = surface[x];
        if (row >= 0 && row < c->h) {
            ambience_paint_px_alpha(c, x, row, swell, 0.5);
        }
        // A crest sparkles where the swell rises.
        if (surface[x] < surface[(x + 1) % c->w] && (x + c->tick) % 3 == 0) {
            ambience_paint_px_alpha(c, x, row, crest, ambience_clamp01(0.22 + (f->level * 0.1)));
        }
    }
    for (int band = 1; band <= 3; band++) {
        int offset = band * ambience_imax(2, (c->h - f->horizon) / 6);
        for (int x = 0; x < c->w; x++) {
            if ((x + band + c->tick) % 4 != 0) {
                continue;
            }
            int row = surface[x] + offset + (int)round(musl_sin(((double)x * 0.07) - (phase * 1.1) + (double)band) * 1.2);
            if (row >= f->horizon && row < c->h) {
                ambience_paint_px_alpha(c, x, row, swell, 0.16);
            }
        }
    }
}

static void storm_paint(const struct storm *st, struct ambience_canvas *c, int *surface) {
    const struct storm_settings *s = &st->s;
    struct storm_view f = storm_view_over(st, c);
    bool flashing = f.flash_gain > 1 && st->p.timers[storm_lightning] > 0;
    storm_sky(st, c, &f);
    storm_clouds(st, c, &f);
    if (flashing) {
        storm_flash(st, c, &f);
    }
    storm_sea(st, c, &f, surface);
    if (flashing) {
        // The flash's reflection on the sea near the horizon.
        struct ambience_rgba reflect = ambience_hsl(s->hue - (s->hue_sp * 0.5), s->sat * 0.18, s->lmax);
        int band = ambience_imax(2, (c->h - f.horizon) / 6);
        for (int y = f.horizon; y < f.horizon + band && y < c->h; y++) {
            double fade = 1 - ((double)(y - f.horizon) / ambience_dmax(1, (double)band));
            ambience_fill_rect_alpha(c, 0, y, c->w, 1, reflect, ambience_clamp01((f.flash_gain - 1) * 0.16 * fade));
        }
    }
}

static const struct ambience_grid *storm_frame(void *self) {
    struct storm *st = self;
    struct ambience_canvas c = ambience_canvas_over(&st->p);
    size_t n = (size_t)ambience_imax(1, c.w);
    int *surface = alloc_grab_zeroed(st->p.a, n, sizeof(int), alignof(int), ALLOC_SITE);
    storm_paint(st, &c, surface);
    alloc_drop(st->p.a, surface, n, sizeof(int), alignof(int), ALLOC_SITE);
    return &st->p.grid;
}

// ---- the calls every effect answers

static const void *storm_get_settings(void *self) {
    struct storm *st = self;
    return &st->s;
}

static void storm_configure(void *self, const void *settings) {
    struct storm *st = self;
    memcpy(&st->s, settings, sizeof st->s);
}

static void storm_put(void *self, struct buf *out) {
    struct storm *st = self;
    ambience_proc_put(&st->p, storm_lifecycle(self), out);
}

const struct ambience_effect_def ambience_distant_storm = {
    .name = AMBIENCE_S("distant-storm"),
    .knobs = storm_knobs,
    .knob_count = sizeof storm_knobs / sizeof storm_knobs[0],
    .settings_size = sizeof(struct storm_settings),
    .size = sizeof(struct storm),
    .settle = storm_settle,
    .init = storm_init,
    .drop = ambience_proc_drop_self,
    .resize = ambience_proc_resize_self,
    .step = storm_step,
    .frame = storm_frame,
    .trigger = storm_trigger,
    .settings = storm_get_settings,
    .configure = storm_configure,
    .snapshot = storm_put,
    .restore = ambience_proc_get_self,
    .persist = storm_put,
    .restore_persisted = ambience_proc_get_self,
    .entropy = ambience_proc_entropy_self,
    .tick = ambience_proc_tick_self,
    .lifecycle = storm_lifecycle,
    .log = ambience_proc_log_self,
};
