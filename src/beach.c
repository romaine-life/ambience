// Beach: a warm sky over water that rolls in and out on a sloped shoreline of sand, with a foam
// edge, wet sand and shimmer, high and low tides and foam bursts, an intro that builds the tide's
// rhythm and an ending that eases it back out (the Go's sim/beach.go and the beach parts of
// sim/procedural_renderers.go).
#include <string.h>

#include "ambience_internal.h"

struct beach_settings {
    double intro_dur, intro_tide;
    double ending_dur, ending_linger, ending_wet;
    double shoreline, tide_amp, wave_amp, wave_freq, speed, slope, foam, shimmer;
    double hue, hue_sp, sat, lmin, lmax;
    double high_tide_p, low_tide_p, foam_burst_p;
    double high_tide_dur, high_tide_push, low_tide_dur, low_tide_pull, foam_burst_dur, foam_burst_mult;
};

#define BEACH_KNOB(field, ...) AMBIENCE_KNOB(struct beach_settings, field, #field, __VA_ARGS__)

static const struct ambience_knob beach_knobs[] = {
    BEACH_KNOB(intro_dur, "intro dur", spawn, "introduction", int, 10, 220, 5, 55, "intro",
               "Ticks spent establishing the first advancing tide rhythm from a calmer shoreline."),
    BEACH_KNOB(intro_tide, "intro tide", spawn, "introduction", float, 0.05, 0.5, 0.01, 0.18, "",
               "Starting fraction of the full tide motion before the shoreline settles into rhythm."),
    BEACH_KNOB(ending_dur, "ending dur", end, "ending", int, 10, 220, 5, 65, "ending",
               "Ticks spent easing the waterline back out toward a calmer shore."),
    BEACH_KNOB(ending_linger, "ending linger", end, "ending", int, 0, 140, 5, 18, "",
               "Extra quiet ticks for wet sand and foam remnants to fade after the retreat."),
    BEACH_KNOB(ending_wet, "ending wet", end, "ending", float, 0.02, 0.35, 0.01, 0.10, "",
               "Residual shoreline motion and wet-sand presence near the end of the outro."),
    BEACH_KNOB(shoreline, "shoreline", lever, "shore", float, 0.42, 0.76, 0.01, 0.58, "", "Base shoreline height in the frame."),
    BEACH_KNOB(tide_amp, "tide amp", lever, "shore", float, 1, 14, 0.5, 6, "", "How far the tide line advances and retreats."),
    BEACH_KNOB(wave_amp, "wave amp", lever, "shore", float, 0.5, 6, 0.1, 2.4, "",
               "Height of the small shoreline ripples layered on top of the tide."),
    BEACH_KNOB(wave_freq, "wave freq", lever, "shore", float, 0.05, 0.35, 0.01, 0.18, "",
               "Horizontal frequency of the shoreline wiggle."),
    BEACH_KNOB(speed, "tide speed", lever, "shore", float, 0.02, 0.3, 0.01, 0.10, "",
               "How quickly the tide rhythm moves in and out."),
    BEACH_KNOB(slope, "shore slope", lever, "shore", float, -0.35, 0.35, 0.01, 0.16, "",
               "Diagonal slant of the shoreline across the frame."),
    BEACH_KNOB(foam, "foam", lever, "shore", float, 0.05, 0.8, 0.01, 0.36, "",
               "Brightness and thickness of the foam edge at the waterline."),
    BEACH_KNOB(shimmer, "shimmer", lever, "shore", float, 0.02, 0.6, 0.01, 0.22, "",
               "Strength of the water-surface shimmer away from the foam line."),
    BEACH_KNOB(hue, "water hue", lever, "color", float, 180, 220, 1, 198, "",
               "Base water hue. Lower values lean teal; higher values lean deep blue."),
    BEACH_KNOB(hue_sp, "hue spread", lever, "color", float, 0, 28, 1, 16, "", "Variation across water and foam accents."),
    BEACH_KNOB(sat, "saturation", lever, "color", float, 0.1, 0.9, 0.01, 0.50, "", "Overall water color saturation."),
    BEACH_KNOB(lmin, "light min", lever, "color", float, 0.1, 0.6, 0.01, 0.28, "",
               "Minimum lightness used for deeper water and wet sand."),
    BEACH_KNOB(lmax, "light max", lever, "color", float, 0.4, 0.95, 0.01, 0.82, "",
               "Maximum lightness used for foam and bright shore reflections."),
    BEACH_KNOB(high_tide_p, "high tide", event, "", float, 0, 0.02, 0.0005, 0, "high-tide",
               "Per-tick chance of the shoreline pushing farther inland for a while."),
    BEACH_KNOB(low_tide_p, "low tide", event, "", float, 0, 0.02, 0.0005, 0, "low-tide",
               "Per-tick chance of the shoreline pulling farther back down the beach."),
    BEACH_KNOB(foam_burst_p, "foam burst", event, "", float, 0, 0.02, 0.0005, 0, "foam-burst",
               "Per-tick chance of a brighter foamy wash crossing the edge."),
    BEACH_KNOB(high_tide_dur, "high dur", event_mod, "high-tide", int, 10, 220, 5, 60, "",
               "Duration of the stronger high-tide push."),
    BEACH_KNOB(high_tide_push, "high push", event_mod, "high-tide", float, 0.2, 3, 0.05, 1.4, "",
               "Additional inward shoreline offset during high tide."),
    BEACH_KNOB(low_tide_dur, "low dur", event_mod, "low-tide", int, 10, 220, 5, 58, "", "Duration of the lower-tide retreat."),
    BEACH_KNOB(low_tide_pull, "low pull", event_mod, "low-tide", float, 0.2, 3, 0.05, 1.2, "",
               "Additional outward shoreline offset during low tide."),
    BEACH_KNOB(foam_burst_dur, "foam dur", event_mod, "foam-burst", int, 8, 120, 2, 34, "", "Duration of a brighter foamy edge."),
    BEACH_KNOB(foam_burst_mult, "foam x", event_mod, "foam-burst", float, 1.05, 3, 0.05, 1.9, "",
               "Brightness multiplier applied during a foam burst."),
};

#define BEACH_DEF(field) \
    ambience_knob_default(beach_knobs, sizeof beach_knobs / sizeof beach_knobs[0], offsetof(struct beach_settings, field))
#define BEACH_POSITIVE(s, field)       \
    if ((s)->field <= 0) {             \
        (s)->field = BEACH_DEF(field); \
    }

// The Go's mergeBeachDefaults.
static void beach_settle(void *settings) {
    struct beach_settings *s = settings;
    BEACH_POSITIVE(s, intro_dur)
    s->intro_tide = ambience_clamp01(s->intro_tide);
    BEACH_POSITIVE(s, ending_dur)
    if (s->ending_linger < 0) {
        s->ending_linger = 0;
    }
    s->ending_wet = ambience_clamp01(s->ending_wet);
    BEACH_POSITIVE(s, shoreline)
    BEACH_POSITIVE(s, tide_amp)
    BEACH_POSITIVE(s, wave_amp)
    BEACH_POSITIVE(s, wave_freq)
    BEACH_POSITIVE(s, speed)
    BEACH_POSITIVE(s, foam)
    BEACH_POSITIVE(s, shimmer)
    if (s->hue == 0) {
        s->hue = BEACH_DEF(hue);
    }
    if (s->hue_sp < 0) {
        s->hue_sp = 0;
    }
    BEACH_POSITIVE(s, sat)
    BEACH_POSITIVE(s, lmin)
    BEACH_POSITIVE(s, lmax)
    if (s->lmax < s->lmin) {
        double t = s->lmin;
        s->lmin = s->lmax;
        s->lmax = t;
    }
    BEACH_POSITIVE(s, high_tide_dur)
    BEACH_POSITIVE(s, high_tide_push)
    BEACH_POSITIVE(s, low_tide_dur)
    BEACH_POSITIVE(s, low_tide_pull)
    BEACH_POSITIVE(s, foam_burst_dur)
    BEACH_POSITIVE(s, foam_burst_mult)
}

enum beach_timer { beach_intro, beach_ending, beach_high_tide, beach_low_tide, beach_foam_burst };
enum beach_value { beach_tide_bias, beach_foam_gain, beach_intro_total, beach_ending_total };

struct beach {
    struct ambience_proc p;
    struct beach_settings s;
};

static void beach_init(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings) {
    struct beach *b = self;
    ambience_proc_init(&b->p, a, w, h, seed);
    memcpy(&b->s, settings, sizeof b->s);
}

static void beach_start_high_tide(struct beach *b, const char *verb) {
    struct ambience_proc *p = &b->p;
    p->timers[beach_high_tide] = ambience_jitter_int(&p->rng, ambience_proc_int(b->s.high_tide_dur), 0.3);
    p->timers[beach_low_tide] = 0;
    ambience_proc_set(p, beach_tide_bias, b->s.high_tide_push * (0.65 + (ambience_rng_float(&p->rng) * 0.55)));
    ambience_log_add(&p->log, p->tick, STR("high-tide"), "%s (dur=%d, bias=+%.2f)", verb, p->timers[beach_high_tide],
                     p->values[beach_tide_bias]);
}

static void beach_start_low_tide(struct beach *b, const char *verb) {
    struct ambience_proc *p = &b->p;
    p->timers[beach_low_tide] = ambience_jitter_int(&p->rng, ambience_proc_int(b->s.low_tide_dur), 0.3);
    p->timers[beach_high_tide] = 0;
    ambience_proc_set(p, beach_tide_bias, -b->s.low_tide_pull * (0.65 + (ambience_rng_float(&p->rng) * 0.55)));
    ambience_log_add(&p->log, p->tick, STR("low-tide"), "%s (dur=%d, bias=%.2f)", verb, p->timers[beach_low_tide],
                     p->values[beach_tide_bias]);
}

static void beach_start_foam_burst(struct beach *b, const char *verb) {
    struct ambience_proc *p = &b->p;
    p->timers[beach_foam_burst] = ambience_jitter_int(&p->rng, ambience_proc_int(b->s.foam_burst_dur), 0.3);
    ambience_proc_set(p, beach_foam_gain, b->s.foam_burst_mult * (0.85 + (ambience_rng_float(&p->rng) * 0.35)));
    ambience_log_add(&p->log, p->tick, STR("foam-burst"), "%s (dur=%d, x%.2f)", verb, p->timers[beach_foam_burst],
                     p->values[beach_foam_gain]);
}

// Every event stopped, as an intro or ending starts.
static void beach_calm(struct ambience_proc *p) {
    p->timers[beach_high_tide] = 0;
    p->timers[beach_low_tide] = 0;
    p->timers[beach_foam_burst] = 0;
    ambience_proc_set(p, beach_tide_bias, 0);
    ambience_proc_set(p, beach_foam_gain, 1);
}

static bool beach_trigger(void *self, str name) {
    struct beach *b = self;
    struct ambience_proc *p = &b->p;
    if (str_eq(name, STR("high-tide"))) {
        beach_start_high_tide(b, "triggered");
    } else if (str_eq(name, STR("low-tide"))) {
        beach_start_low_tide(b, "triggered");
    } else if (str_eq(name, STR("foam-burst"))) {
        beach_start_foam_burst(b, "triggered");
    } else if (str_eq(name, STR("intro"))) {
        beach_calm(p);
        p->timers[beach_ending] = 0;
        p->timers[beach_intro] = ambience_proc_int(b->s.intro_dur);
        ambience_proc_set(p, beach_intro_total, p->timers[beach_intro]);
        ambience_log_add(&p->log, p->tick, STR("intro"), "started (dur=%d, tide=%.2f)", p->timers[beach_intro],
                         b->s.intro_tide);
    } else if (str_eq(name, STR("ending"))) {
        p->timers[beach_intro] = 0;
        beach_calm(p);
        int total = ambience_proc_ending_total(b->s.ending_dur, b->s.ending_linger);
        p->timers[beach_ending] = total;
        ambience_proc_set(p, beach_ending_total, total);
        ambience_log_add(&p->log, p->tick, STR("ending"), "started (fade=%d, linger=%d)",
                         ambience_proc_int(b->s.ending_dur), ambience_proc_int(b->s.ending_linger));
    } else {
        return false;
    }
    return true;
}

static void beach_step(void *self) {
    struct beach *b = self;
    struct ambience_proc *p = &b->p;
    ambience_proc_advance(p);
    bool tide_out = p->timers[beach_high_tide] <= 0 && p->timers[beach_low_tide] <= 0;
    if (tide_out) {
        ambience_proc_set(p, beach_tide_bias, 0);
    }
    if (p->timers[beach_foam_burst] <= 0) {
        ambience_proc_set(p, beach_foam_gain, 1);
    }
    if (p->timers[beach_intro] <= 0) {
        ambience_proc_unset(p, beach_intro_total);
    }
    if (p->timers[beach_ending] <= 0) {
        ambience_proc_unset(p, beach_ending_total);
    }
    if (p->timers[beach_intro] > 0 || p->timers[beach_ending] > 0) {
        return;
    }
    if (p->timers[beach_high_tide] <= 0 && p->timers[beach_low_tide] <= 0 && b->s.high_tide_p > 0 &&
        ambience_rng_float(&p->rng) < b->s.high_tide_p) {
        beach_start_high_tide(b, "started");
    }
    if (p->timers[beach_low_tide] <= 0 && p->timers[beach_high_tide] <= 0 && b->s.low_tide_p > 0 &&
        ambience_rng_float(&p->rng) < b->s.low_tide_p) {
        beach_start_low_tide(b, "started");
    }
    if (p->timers[beach_foam_burst] <= 0 && b->s.foam_burst_p > 0 && ambience_rng_float(&p->rng) < b->s.foam_burst_p) {
        beach_start_foam_burst(b, "started");
    }
}

static enum ambience_lifecycle beach_lifecycle(void *self) {
    struct beach *b = self;
    if (b->p.timers[beach_intro] > 0) {
        return ambience_lifecycle_intro;
    }
    if (b->p.timers[beach_ending] > 0) {
        return ambience_lifecycle_ending;
    }
    return ambience_lifecycle_running;
}

// ---- painting

static double beach_tide_level(const struct beach *b) {
    const struct ambience_proc *p = &b->p;
    const struct beach_settings *s = &b->s;
    double level = 1.0;
    if (p->timers[beach_intro] > 0) {
        int total = (int)round(ambience_proc_value(p, beach_intro_total, s->intro_dur));
        level *= s->intro_tide + ((1 - s->intro_tide) * ambience_phase_progress(total, p->timers[beach_intro]));
    }
    if (p->timers[beach_ending] > 0) {
        int total = (int)round(ambience_proc_value(p, beach_ending_total, s->ending_dur + s->ending_linger));
        level *= 1 - ((1 - s->ending_wet) * ambience_phase_progress(total, p->timers[beach_ending]));
    }
    return ambience_dmax(0.05, level);
}

// The shoreline's row at each column, smoothed twice.
static void beach_shore_rows(const struct beach *b, const struct ambience_canvas *c, double *rows, int horizon,
                             double tide_level, double tide_phase) {
    const struct beach_settings *s = &b->s;
    double base = ((double)c->h * s->shoreline) + (musl_sin(tide_phase) * s->tide_amp * tide_level * 0.34) +
                  (ambience_proc_value(&b->p, beach_tide_bias, 0) * 1.6);
    for (int x = 0; x < c->w; x++) {
        double fx = (double)x;
        double nx = fx / ambience_dmax(1, (double)(c->w - 1));
        double slope = (nx - 0.5) * s->slope * (double)c->h * 0.34;
        double wave = musl_sin((fx * s->wave_freq) + (tide_phase * 2.2));
        double backwash = musl_sin((fx * s->wave_freq * 0.46) - (tide_phase * 1.6) + 0.8);
        double chop = musl_sin((fx * s->wave_freq * 1.85) + (tide_phase * 3.1) + (ambience_canvas_hash(c, 24100 + x) * 3));
        double shore = base + slope + (wave * s->wave_amp * (0.14 + (tide_level * 0.1))) + (backwash * s->wave_amp * 0.08) +
                       (chop * s->wave_amp * 0.03);
        rows[x] = ambience_dmax((double)(horizon + 3), ambience_dmin((double)(c->h - 4), shore));
    }
    for (int pass = 0; pass < 2; pass++) {
        for (int x = 1; x < c->w - 1; x++) {
            rows[x] = (rows[x - 1] + (rows[x] * 2) + rows[x + 1]) / 4;
        }
    }
}

static void beach_paint(const struct beach *b, struct ambience_canvas *c, double *rows) {
    const struct beach_settings *s = &b->s;
    ambience_vertical_gradient(c, (struct ambience_rgba){244, 177, 122, 255}, (struct ambience_rgba){139, 180, 196, 255});
    int horizon = ambience_imax(8, (int)floor((double)c->h * 0.34));
    double tide_level = beach_tide_level(b);
    double foam_gain = ambience_proc_value(&b->p, beach_foam_gain, 1);
    double tide_phase = (double)c->tick * s->speed * 0.08;
    struct ambience_rgba shallow = ambience_hsl(s->hue - 12, s->sat * 0.72, s->lmax * 0.74);
    struct ambience_rgba mid = ambience_hsl(s->hue, s->sat, s->lmin + ((s->lmax - s->lmin) * 0.44));
    struct ambience_rgba deep = ambience_hsl(s->hue + 6, s->sat * 1.06, s->lmin * 0.8);
    for (int y = horizon; y < c->h; y++) {
        double depth = (double)(y - horizon) / ambience_dmax(1, (double)(c->h - horizon));
        struct ambience_rgba col = depth < 0.46 ? ambience_mix(shallow, mid, depth / 0.46)
                                                : ambience_mix(mid, deep, (depth - 0.46) / 0.54);
        ambience_fill_rect(c, 0, y, c->w, 1, col);
    }
    beach_shore_rows(b, c, rows, horizon, tide_level, tide_phase);

    struct ambience_rgba sand_top = ambience_hsl(39, 0.54, 0.8);
    struct ambience_rgba sand_low = ambience_hsl(33, 0.42, 0.54);
    double surge = ambience_dmax(0, foam_gain - 1) * 1.4;
    int wet_band = ambience_imax(2, (int)round(2 + (tide_level * 3) + surge));
    int foam_band = ambience_imax(1, (int)round(1 + (s->foam * 2.8) + surge));
    struct ambience_rgba wet = ambience_hsl(34, 0.34, 0.34 + (ambience_clamp01(0.22 + (tide_level * 0.36)) * 0.12));
    struct ambience_rgba foam = ambience_hsl(s->hue - 8, s->sat * 0.18, s->lmax * 1.02);
    struct ambience_rgba shimmer = ambience_hsl(s->hue - 12, s->sat * 0.5, s->lmax * 0.96);
    double tick = (double)c->tick;
    for (int x = 0; x < c->w; x++) {
        double fx = (double)x;
        double shore = rows[x];
        int shore_int = (int)shore;
        int surf = (int)round(shore);
        for (int y = surf; y < c->h; y++) {
            double depth = (double)(y - shore_int) / ambience_dmax(1, (double)(c->h - shore_int));
            ambience_paint_px(c, x, y, ambience_mix(sand_top, sand_low, depth));
        }
        for (int row = surf; row < ambience_imin(c->h, surf + wet_band); row++) {
            double fade = 1 - ((double)(row - shore_int) / ambience_dmax(1, (double)wet_band));
            ambience_paint_px_alpha(c, x, row, wet, ambience_clamp01(0.14 + (fade * 0.32)));
        }
        for (int i = 0; i < foam_band; i++) {
            double pulse = 0.55 + (0.45 * musl_sin((tick * 0.05) + (fx * 0.18) + ((double)i * 0.9)));
            double alpha = ambience_clamp01((0.12 + (s->foam * 0.42)) * foam_gain * (0.5 + (0.5 * pulse)));
            ambience_paint_px_alpha(c, x, surf - i, foam, alpha);
        }
        if ((x + c->tick) % 2 == 0) {
            double depth = 0.18 + (ambience_canvas_hash(c, 24400 + x) * 0.56);
            int row = ambience_imax(horizon + 1, (int)floor((double)horizon + ((shore - (double)horizon) * depth)));
            int width = 1 + (int)floor(ambience_canvas_hash(c, 24500 + x) * 3);
            // The Go's math.Pow(v, 2), which is v*v rounded once.
            double wave = 0.5 + (0.5 * musl_sin((tick * 0.03) + (fx * 0.12)));
            double blink = 0.35 + (0.65 * (wave * wave));
            ambience_fill_rect_alpha(c, x, row, width, 1, shimmer, ambience_clamp01((0.08 + (s->shimmer * 0.34)) * blink));
        }
    }
}

static const struct ambience_grid *beach_frame(void *self) {
    struct beach *b = self;
    struct ambience_canvas c = ambience_canvas_over(&b->p);
    size_t n = (size_t)ambience_imax(1, c.w);
    double *rows = alloc_grab_zeroed(b->p.a, n, sizeof(double), alignof(double), ALLOC_SITE);
    beach_paint(b, &c, rows);
    alloc_drop(b->p.a, rows, n, sizeof(double), alignof(double), ALLOC_SITE);
    return &b->p.grid;
}

// ---- the calls every effect answers

static const void *beach_get_settings(void *self) {
    struct beach *b = self;
    return &b->s;
}

static void beach_configure(void *self, const void *settings) {
    struct beach *b = self;
    memcpy(&b->s, settings, sizeof b->s);
}

static void beach_put(void *self, struct buf *out) {
    struct beach *b = self;
    ambience_proc_put(&b->p, beach_lifecycle(self), out);
}

const struct ambience_effect_def ambience_beach = {
    .name = AMBIENCE_S("beach"),
    .knobs = beach_knobs,
    .knob_count = sizeof beach_knobs / sizeof beach_knobs[0],
    .settings_size = sizeof(struct beach_settings),
    .size = sizeof(struct beach),
    .settle = beach_settle,
    .init = beach_init,
    .drop = ambience_proc_drop_self,
    .resize = ambience_proc_resize_self,
    .step = beach_step,
    .frame = beach_frame,
    .trigger = beach_trigger,
    .settings = beach_get_settings,
    .configure = beach_configure,
    .snapshot = beach_put,
    .restore = ambience_proc_get_self,
    .persist = beach_put,
    .restore_persisted = ambience_proc_get_self,
    .entropy = ambience_proc_entropy_self,
    .tick = ambience_proc_tick_self,
    .lifecycle = beach_lifecycle,
    .log = ambience_proc_log_self,
};
