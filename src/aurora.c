// Aurora: ribbons of light arching over a dark ridge and treeline, blooming, shifting and fading,
// with an intro from a faint horizon glow and an ending that dims to a dark sky (the Go's
// sim/aurora.go and the aurora parts of sim/procedural_renderers.go).
#include <string.h>

#include "ambience_internal.h"

struct aurora_settings {
    double intro_dur, intro_glow;
    double ending_dur, ending_linger, ending_glow;
    double intensity, speed, drift, bands, thickness, wave_amp, wave_freq, curtain_len;
    double hue, hue_sp, sat, lmin, lmax;
    double brighten_p, shift_p, fade_p;
    double brighten_dur, brighten_mult, shift_dur, shift_amt, fade_dur, fade_mult;
};

#define AURORA_KNOB(field, ...) AMBIENCE_KNOB(struct aurora_settings, field, #field, __VA_ARGS__)

static const struct ambience_knob aurora_knobs[] = {
    AURORA_KNOB(intro_dur, "intro dur", spawn, "introduction", int, 10, 260, 5, 70, "intro",
                "Ticks spent blooming from a faint horizon glow into the full aurora."),
    AURORA_KNOB(intro_glow, "intro glow", spawn, "introduction", float, 0.01, 0.6, 0.01, 0.18, "",
                "Starting brightness fraction before the ribbons fully form."),
    AURORA_KNOB(ending_dur, "ending dur", end, "ending", int, 10, 260, 5, 80, "ending",
                "Ticks spent dimming and narrowing back toward a dark sky."),
    AURORA_KNOB(ending_linger, "ending linger", end, "ending", int, 0, 160, 5, 20, "",
                "Extra quiet ticks for the last faint glow to hang over the horizon."),
    AURORA_KNOB(ending_glow, "ending glow", end, "ending", float, 0, 0.4, 0.01, 0.05, "",
                "Residual brightness fraction that remains near the end of the outro."),
    AURORA_KNOB(intensity, "intensity", lever, "sky", float, 0.05, 1.2, 0.01, 0.56, "",
                "Overall luminance of the aurora ribbons."),
    AURORA_KNOB(speed, "motion", lever, "sky", float, 0.02, 0.45, 0.01, 0.11, "",
                "How quickly the ribbons undulate across the sky."),
    AURORA_KNOB(drift, "drift", lever, "sky", float, -0.5, 0.5, 0.01, 0.08, "",
                "Baseline sideways drift for the whole veil field."),
    AURORA_KNOB(bands, "bands", lever, "sky", int, 1, 5, 1, 3, "", "Number of main aurora ribbons."),
    AURORA_KNOB(thickness, "thickness", lever, "sky", float, 2, 18, 0.5, 9, "",
                "Vertical thickness of each bright ribbon core."),
    AURORA_KNOB(wave_amp, "wave amp", lever, "sky", float, 1, 18, 0.5, 6, "", "How far each ribbon arches and sways."),
    AURORA_KNOB(wave_freq, "wave freq", lever, "sky", float, 0.04, 0.4, 0.01, 0.16, "",
                "Horizontal frequency of the ribbon arches."),
    AURORA_KNOB(curtain_len, "curtain", lever, "sky", float, 2, 28, 0.5, 15, "",
                "How far the glow trails downward from each ribbon."),
    AURORA_KNOB(hue, "hue", lever, "color", float, 100, 220, 1, 138, "",
                "Base aurora hue. Lower values lean green; higher values tip toward cyan-violet."),
    AURORA_KNOB(hue_sp, "hue spread", lever, "color", float, 0, 60, 1, 26, "",
                "Variation between the different bands and edge glow."),
    AURORA_KNOB(sat, "saturation", lever, "color", float, 0.05, 1, 0.01, 0.72, "",
                "Overall color saturation of the sky glow."),
    AURORA_KNOB(lmin, "light min", lever, "color", float, 0.05, 0.7, 0.01, 0.20, "",
                "Minimum lightness used for the faint outer glow."),
    AURORA_KNOB(lmax, "light max", lever, "color", float, 0.15, 0.95, 0.01, 0.74, "",
                "Maximum lightness used for the brightest ribbon centers."),
    AURORA_KNOB(brighten_p, "brighten", event, "", float, 0, 0.02, 0.0005, 0, "brighten",
                "Per-tick chance of the sky blooming into a brighter curtain."),
    AURORA_KNOB(shift_p, "shift", event, "", float, 0, 0.02, 0.0005, 0, "shift",
                "Per-tick chance of the aurora sliding into a new wave alignment."),
    AURORA_KNOB(fade_p, "fade", event, "", float, 0, 0.02, 0.0005, 0, "fade",
                "Per-tick chance of the ribbons briefly thinning into a dimmer phase."),
    AURORA_KNOB(brighten_dur, "bright dur", event_mod, "brighten", int, 10, 200, 5, 42, "",
                "How long a brighten bloom lasts."),
    AURORA_KNOB(brighten_mult, "bright x", event_mod, "brighten", float, 1.05, 3, 0.05, 1.45, "",
                "Brightness multiplier applied during a bloom."),
    AURORA_KNOB(shift_dur, "shift dur", event_mod, "shift", int, 10, 220, 5, 64, "",
                "How long the shifted alignment remains active."),
    AURORA_KNOB(shift_amt, "shift amt", event_mod, "shift", float, 0.1, 3, 0.05, 1.1, "",
                "How strongly a shift event pulls the ribbons into a new phase."),
    AURORA_KNOB(fade_dur, "fade dur", event_mod, "fade", int, 10, 220, 5, 58, "", "How long the dimmer phase lasts."),
    AURORA_KNOB(fade_mult, "fade x", event_mod, "fade", float, 0.05, 1, 0.05, 0.6, "",
                "Brightness multiplier applied during a fade event."),
};

#define AURORA_DEF(field) \
    ambience_knob_default(aurora_knobs, sizeof aurora_knobs / sizeof aurora_knobs[0], offsetof(struct aurora_settings, field))
#define AURORA_POSITIVE(s, field) \
    if ((s)->field <= 0) {        \
        (s)->field = AURORA_DEF(field); \
    }

// The Go's mergeAuroraDefaults.
static void aurora_settle(void *settings) {
    struct aurora_settings *s = settings;
    AURORA_POSITIVE(s, intro_dur)
    s->intro_glow = ambience_clamp01(s->intro_glow);
    AURORA_POSITIVE(s, ending_dur)
    if (s->ending_linger < 0) {
        s->ending_linger = 0;
    }
    s->ending_glow = ambience_clamp01(s->ending_glow);
    AURORA_POSITIVE(s, intensity)
    AURORA_POSITIVE(s, speed)
    if (s->bands < 1) {
        s->bands = AURORA_DEF(bands);
    }
    AURORA_POSITIVE(s, thickness)
    AURORA_POSITIVE(s, wave_amp)
    AURORA_POSITIVE(s, wave_freq)
    AURORA_POSITIVE(s, curtain_len)
    if (s->hue == 0) {
        s->hue = AURORA_DEF(hue);
    }
    if (s->hue_sp < 0) {
        s->hue_sp = 0;
    }
    AURORA_POSITIVE(s, sat)
    AURORA_POSITIVE(s, lmin)
    AURORA_POSITIVE(s, lmax)
    if (s->lmax < s->lmin) {
        double t = s->lmin;
        s->lmin = s->lmax;
        s->lmax = t;
    }
    AURORA_POSITIVE(s, brighten_dur)
    AURORA_POSITIVE(s, brighten_mult)
    AURORA_POSITIVE(s, shift_dur)
    AURORA_POSITIVE(s, shift_amt)
    AURORA_POSITIVE(s, fade_dur)
    AURORA_POSITIVE(s, fade_mult)
}

enum aurora_timer { aurora_intro, aurora_ending, aurora_brighten, aurora_shift, aurora_fade };
enum aurora_value { aurora_brighten_gain, aurora_shift_push, aurora_shift_seed, aurora_intro_total, aurora_ending_total };

struct aurora {
    struct ambience_proc p;
    struct aurora_settings s;
};

static void aurora_init(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings) {
    struct aurora *au = self;
    ambience_proc_init(&au->p, a, w, h, seed);
    memcpy(&au->s, settings, sizeof au->s);
}

static void aurora_start_brighten(struct aurora *au, const char *verb) {
    struct ambience_proc *p = &au->p;
    p->timers[aurora_brighten] = ambience_jitter_int(&p->rng, ambience_proc_int(au->s.brighten_dur), 0.3);
    ambience_proc_set(p, aurora_brighten_gain, au->s.brighten_mult * (0.85 + (ambience_rng_float(&p->rng) * 0.35)));
    ambience_log_add(&p->log, p->tick, STR("brighten"), "%s (dur=%d, x%.2f)", verb, p->timers[aurora_brighten],
                     p->values[aurora_brighten_gain]);
}

static void aurora_start_shift(struct aurora *au, const char *verb) {
    struct ambience_proc *p = &au->p;
    p->timers[aurora_shift] = ambience_jitter_int(&p->rng, ambience_proc_int(au->s.shift_dur), 0.3);
    double sign = ambience_rng_float(&p->rng) < 0.5 ? -1.0 : 1.0;
    ambience_proc_set(p, aurora_shift_push, sign * au->s.shift_amt * (0.55 + (ambience_rng_float(&p->rng) * 0.55)));
    ambience_proc_set(p, aurora_shift_seed, ambience_rng_float(&p->rng) * AMBIENCE_PI * 2);
    ambience_log_add(&p->log, p->tick, STR("shift"), "%s (dur=%d, push=%+.2f)", verb, p->timers[aurora_shift],
                     p->values[aurora_shift_push]);
}

static void aurora_start_fade(struct aurora *au, const char *verb) {
    struct ambience_proc *p = &au->p;
    p->timers[aurora_fade] = ambience_jitter_int(&p->rng, ambience_proc_int(au->s.fade_dur), 0.3);
    ambience_log_add(&p->log, p->tick, STR("fade"), "%s (dur=%d, x%.2f)", verb, p->timers[aurora_fade], au->s.fade_mult);
}

// Every event stopped, as an intro or ending starts.
static void aurora_calm(struct ambience_proc *p) {
    p->timers[aurora_brighten] = 0;
    p->timers[aurora_shift] = 0;
    p->timers[aurora_fade] = 0;
    ambience_proc_set(p, aurora_brighten_gain, 0);
    ambience_proc_set(p, aurora_shift_push, 0);
    ambience_proc_set(p, aurora_shift_seed, 0);
}

static bool aurora_trigger(void *self, str name) {
    struct aurora *au = self;
    struct ambience_proc *p = &au->p;
    if (str_eq(name, STR("brighten"))) {
        aurora_start_brighten(au, "triggered");
    } else if (str_eq(name, STR("shift"))) {
        aurora_start_shift(au, "triggered");
    } else if (str_eq(name, STR("fade"))) {
        aurora_start_fade(au, "triggered");
    } else if (str_eq(name, STR("intro"))) {
        aurora_calm(p);
        p->timers[aurora_ending] = 0;
        p->timers[aurora_intro] = ambience_proc_int(au->s.intro_dur);
        ambience_proc_set(p, aurora_intro_total, p->timers[aurora_intro]);
        ambience_log_add(&p->log, p->tick, STR("intro"), "started (dur=%d, glow=%.2f)", p->timers[aurora_intro],
                         au->s.intro_glow);
    } else if (str_eq(name, STR("ending"))) {
        p->timers[aurora_intro] = 0;
        aurora_calm(p);
        int total = ambience_proc_ending_total(au->s.ending_dur, au->s.ending_linger);
        p->timers[aurora_ending] = total;
        ambience_proc_set(p, aurora_ending_total, total);
        ambience_log_add(&p->log, p->tick, STR("ending"), "started (fade=%d, linger=%d)",
                         ambience_proc_int(au->s.ending_dur), ambience_proc_int(au->s.ending_linger));
    } else {
        return false;
    }
    return true;
}

static void aurora_step(void *self) {
    struct aurora *au = self;
    struct ambience_proc *p = &au->p;
    ambience_proc_advance(p);
    if (p->timers[aurora_brighten] <= 0) {
        ambience_proc_set(p, aurora_brighten_gain, 0);
    }
    if (p->timers[aurora_shift] <= 0) {
        ambience_proc_set(p, aurora_shift_push, 0);
        ambience_proc_set(p, aurora_shift_seed, 0);
    }
    if (p->timers[aurora_intro] <= 0) {
        ambience_proc_unset(p, aurora_intro_total);
    }
    if (p->timers[aurora_ending] <= 0) {
        ambience_proc_unset(p, aurora_ending_total);
    }
    if (p->timers[aurora_intro] > 0 || p->timers[aurora_ending] > 0) {
        return;
    }
    if (p->timers[aurora_brighten] <= 0 && au->s.brighten_p > 0 && ambience_rng_float(&p->rng) < au->s.brighten_p) {
        aurora_start_brighten(au, "started");
    }
    if (p->timers[aurora_shift] <= 0 && au->s.shift_p > 0 && ambience_rng_float(&p->rng) < au->s.shift_p) {
        aurora_start_shift(au, "started");
    }
    if (p->timers[aurora_fade] <= 0 && au->s.fade_p > 0 && ambience_rng_float(&p->rng) < au->s.fade_p) {
        aurora_start_fade(au, "started");
    }
}

static enum ambience_lifecycle aurora_lifecycle(void *self) {
    struct aurora *au = self;
    if (au->p.timers[aurora_intro] > 0) {
        return ambience_lifecycle_intro;
    }
    if (au->p.timers[aurora_ending] > 0) {
        return ambience_lifecycle_ending;
    }
    return ambience_lifecycle_running;
}

// ---- painting

static double aurora_intensity(const struct aurora *au) {
    const struct ambience_proc *p = &au->p;
    const struct aurora_settings *s = &au->s;
    double level = s->intensity;
    if (p->timers[aurora_brighten] > 0) {
        level *= ambience_proc_value(p, aurora_brighten_gain, s->brighten_mult);
    }
    if (p->timers[aurora_fade] > 0) {
        level *= s->fade_mult;
    }
    if (p->timers[aurora_intro] > 0) {
        int total = (int)round(ambience_proc_value(p, aurora_intro_total, s->intro_dur));
        level *= s->intro_glow + ((1 - s->intro_glow) * ambience_phase_progress(total, p->timers[aurora_intro]));
    }
    if (p->timers[aurora_ending] > 0) {
        int total = (int)round(ambience_proc_value(p, aurora_ending_total, s->ending_dur + s->ending_linger));
        level *= 1 - ((1 - s->ending_glow) * ambience_phase_progress(total, p->timers[aurora_ending]));
    }
    return ambience_dmax(0.02, level);
}

// One ribbon across the sky.
static void aurora_band(const struct aurora *au, struct ambience_canvas *c, int band, int bands, int ground,
                        double intensity) {
    const struct aurora_settings *s = &au->s;
    double shift_push = ambience_proc_value(&au->p, aurora_shift_push, 0);
    double shift_seed = ambience_proc_value(&au->p, aurora_shift_seed, 0);
    double tick = (double)c->tick;
    double drift = tick * s->drift * 0.04;
    double ratio = bands > 1 ? (double)band / (double)(bands - 1) : 0.5;
    double phase = (tick * s->speed * (0.18 + (ratio * 0.12))) + ((double)band * 1.6) + shift_seed;
    double amp = s->wave_amp * (0.8 + (ratio * 0.35));
    double freq = s->wave_freq * (0.82 + (ratio * 0.26));
    double thickness = s->thickness * (0.8 + (ratio * 0.28));
    double curtain = s->curtain_len * (0.8 + (ratio * 0.22));
    double core_den = ambience_dmax(1, thickness * thickness * 1.4);
    double tail_den = ambience_dmax(1, curtain);
    double base_y = ((double)c->h * (0.16 + (ratio * 0.08))) + (musl_sin((tick * 0.01) + ((double)band * 0.8)) * 1.1);
    double hue_base = s->hue + ((ratio - 0.5) * s->hue_sp * 1.15) + (shift_push * 5);
    for (int x = 0; x < c->w; x++) {
        double fx = (double)x;
        double nx = fx / ambience_dmax(1, (double)(c->w - 1));
        double arch = musl_sin((nx * AMBIENCE_PI * (1.08 + (ratio * 0.24))) + ((double)band * 0.75));
        double wave = musl_sin((fx * freq) + phase + drift);
        double sub = musl_sin((fx * freq * 0.47) - (phase * 0.62) + ((double)band * 2.1));
        double center = base_y + (arch * amp * 0.72) + (wave * amp * 0.52) + (sub * amp * 0.22) +
                        (shift_push * musl_sin((fx * 0.07) + phase) * 1.05);
        double shimmer = 0.76 + (0.24 * musl_sin((tick * 0.03) + (fx * 0.1) + ((double)band * 1.7)));
        double arch_gain = 0.58 + (0.42 * ambience_dmax(0.2, arch));
        int y_end = ambience_imin(ground - 2, (int)ceil(center + curtain));
        for (int y = ambience_imax(0, (int)floor(center - (thickness * 1.15))); y <= y_end; y++) {
            double fy = (double)y;
            double dy = fy - center;
            double core = musl_exp(-(dy * dy) / core_den);
            double tail = fy >= center ? musl_exp(-(fy - center) / tail_den) : 0.0;
            double strength = ((core * 0.9) + (tail * 0.7)) * intensity * shimmer * arch_gain;
            if (strength < 0.025) {
                continue;
            }
            double local_hue =
                hue_base + (musl_sin((fy * 0.18) + (fx * 0.06) + phase) * s->hue_sp * 0.32) + ((double)band * 6);
            double sat = ambience_clamp01(s->sat * (0.84 + (core * 0.28)));
            double light = ambience_clamp01(s->lmin + ((s->lmax - s->lmin) * ambience_dmin(1, 0.24 + strength)));
            double alpha = ambience_clamp01(strength * (0.34 + (core * 0.46)));
            ambience_paint_px_alpha(c, x, y, ambience_hsl(local_hue, sat, light), alpha);
        }
    }
}

static void aurora_paint(const struct aurora *au, struct ambience_canvas *c) {
    ambience_vertical_gradient(c, (struct ambience_rgba){2, 6, 15, 255}, (struct ambience_rgba){10, 18, 32, 255});
    int ground = (int)((double)c->h * 0.82);
    double intensity = aurora_intensity(au);
    double shift_seed = ambience_proc_value(&au->p, aurora_shift_seed, 0);
    for (int y = ground - 8; y < c->h; y++) {
        double fade = (double)(y - (ground - 8)) / ambience_dmax(1, (double)(c->h - (ground - 8)));
        ambience_fill_rect_alpha(c, 0, y, c->w, 1, (struct ambience_rgba){48, 168, 140, 255},
                                 ambience_clamp01((0.04 + (intensity * 0.16)) * fade));
    }
    ambience_fill_rect(c, 0, ground - 1, c->w, c->h - ground + 1, ambience_hsl(212, 0.2, 0.04));
    ambience_star_speckles(c, 0.0022, ambience_hsl(210, 0.18, 0.82), ground - 10);
    for (int x = 0; x < c->w; x++) {
        int ridge = ground - 5 - (int)(ambience_canvas_hash(c, 19500 + (x % 8)) * 6) -
                    (int)((0.5 + (0.5 * musl_sin(((double)x * 0.04) + shift_seed))) * 4);
        ambience_fill_rect(c, x, ridge, 1, c->h - ridge, ambience_hsl(210, 0.24, 0.055));
    }
    for (int i = 0; i < 12; i++) {
        int center = (int)((((double)i + 0.5) * (double)c->w / 12) + ((ambience_canvas_hash(c, 19900 + i) - 0.5) * 5));
        int base_y = ground - 1 - (int)(ambience_canvas_hash(c, 20300 + i) * 4);
        int crown_h = 5 + (int)(ambience_canvas_hash(c, 20100 + i) * 5);
        int half = 1 + (int)(ambience_canvas_hash(c, 20200 + i) * 2);
        struct ambience_rgba col = ambience_hsl(210 + (ambience_canvas_hash(c, 20400 + i) * 10), 0.22,
                                                0.045 + (ambience_canvas_hash(c, 20500 + i) * 0.02));
        for (int row = 0; row < crown_h; row++) {
            int width = ambience_imax(1, half - (row / 2));
            ambience_fill_rect(c, center - width, base_y - crown_h + row, (width * 2) + 1, 1, col);
        }
        ambience_fill_rect(c, center, base_y - 1, 1, 2, col);
    }
    int bands = ambience_imax(2, (int)round(au->s.bands));
    for (int band = 0; band < bands; band++) {
        aurora_band(au, c, band, bands, ground, intensity);
    }
}

static const struct ambience_grid *aurora_frame(void *self) {
    struct aurora *au = self;
    struct ambience_canvas c = ambience_canvas_over(&au->p);
    aurora_paint(au, &c);
    return &au->p.grid;
}

// ---- the calls every effect answers

static const void *aurora_get_settings(void *self) {
    struct aurora *au = self;
    return &au->s;
}

static void aurora_configure(void *self, const void *settings) {
    struct aurora *au = self;
    memcpy(&au->s, settings, sizeof au->s);
}

static void aurora_put(void *self, struct buf *out) {
    struct aurora *au = self;
    ambience_proc_put(&au->p, aurora_lifecycle(self), out);
}

const struct ambience_effect_def ambience_aurora = {
    .name = AMBIENCE_S("aurora"),
    .knobs = aurora_knobs,
    .knob_count = sizeof aurora_knobs / sizeof aurora_knobs[0],
    .settings_size = sizeof(struct aurora_settings),
    .size = sizeof(struct aurora),
    .settle = aurora_settle,
    .init = aurora_init,
    .drop = ambience_proc_drop_self,
    .resize = ambience_proc_resize_self,
    .step = aurora_step,
    .frame = aurora_frame,
    .trigger = aurora_trigger,
    .settings = aurora_get_settings,
    .configure = aurora_configure,
    .snapshot = aurora_put,
    .restore = ambience_proc_get_self,
    .persist = aurora_put,
    .restore_persisted = ambience_proc_get_self,
    .entropy = ambience_proc_entropy_self,
    .tick = ambience_proc_tick_self,
    .lifecycle = aurora_lifecycle,
    .log = ambience_proc_log_self,
};
