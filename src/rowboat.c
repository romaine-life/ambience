// Rowboat: a small boat bobbing on a still lake under a hazy glow, with ripples and a reflection,
// a wake, a push to one side and calm spells, an intro that eases it in and an ending that stills
// it (the Go's sim/rowboat.go and the rowboat parts of sim/procedural_renderers.go).
#include <string.h>

#include "ambience_internal.h"

struct rowboat_settings {
    double intro_dur, intro_drift;
    double ending_dur, ending_linger, ending_ripple;
    double waterline, drift_speed, bob_amp, wave_amp, wave_freq, ripple, reflection, boat_len, boat_height;
    double hue, hue_sp, sat, lmin, lmax;
    double wake_p, drift_p, calm_p;
    double wake_dur, wake_mult, drift_dur, drift_push, calm_dur, calm_mult;
};

#define ROWBOAT_KNOB(field, ...) AMBIENCE_KNOB(struct rowboat_settings, field, #field, __VA_ARGS__)

static const struct ambience_knob rowboat_knobs[] = {
    ROWBOAT_KNOB(intro_dur, "intro dur", spawn, "introduction", int, 10, 180, 5, 50, "intro",
                 "Ticks spent easing the boat and its first ripples into view."),
    ROWBOAT_KNOB(intro_drift, "intro drift", spawn, "introduction", float, 0.05, 0.5, 0.01, 0.18, "",
                 "Starting fraction of the final drift and bob motion before the scene settles."),
    ROWBOAT_KNOB(ending_dur, "ending dur", end, "ending", int, 10, 220, 5, 65, "ending",
                 "Ticks spent flattening the ripples and easing the boat toward stillness."),
    ROWBOAT_KNOB(ending_linger, "ending linger", end, "ending", int, 0, 160, 5, 18, "",
                 "Extra quiet ticks after the visible motion has mostly faded."),
    ROWBOAT_KNOB(ending_ripple, "ending ripple", end, "ending", float, 0.02, 0.35, 0.01, 0.08, "",
                 "Residual motion and ripple presence near the end of the outro."),
    ROWBOAT_KNOB(waterline, "waterline", lever, "lake", float, 0.42, 0.76, 0.01, 0.58, "", "Height of the lake surface in the frame."),
    ROWBOAT_KNOB(drift_speed, "drift speed", lever, "lake", float, 0.02, 0.2, 0.01, 0.08, "",
                 "How quickly the boat drifts and the wave phase rolls underneath it."),
    ROWBOAT_KNOB(bob_amp, "bob amp", lever, "lake", float, 0.2, 3, 0.1, 1.2, "", "Vertical bobbing amplitude of the hull."),
    ROWBOAT_KNOB(wave_amp, "wave amp", lever, "lake", float, 0.2, 4, 0.1, 1.6, "",
                 "Amplitude of the wider surface undulation behind the boat."),
    ROWBOAT_KNOB(wave_freq, "wave freq", lever, "lake", float, 0.05, 0.35, 0.01, 0.16, "",
                 "Horizontal frequency of the lake surface wiggle."),
    ROWBOAT_KNOB(ripple, "ripple", lever, "lake", float, 0.05, 0.8, 0.01, 0.24, "",
                 "Strength and number of the local ripples around the boat."),
    ROWBOAT_KNOB(reflection, "reflection", lever, "lake", float, 0.05, 0.6, 0.01, 0.22, "",
                 "Visibility of the boat and ripple reflection in the water."),
    ROWBOAT_KNOB(boat_len, "boat len", lever, "boat", float, 6, 24, 0.5, 14, "", "Length of the rowboat hull."),
    ROWBOAT_KNOB(boat_height, "boat height", lever, "boat", float, 1, 8, 0.5, 3.5, "",
                 "Height of the rowboat silhouette above the waterline."),
    ROWBOAT_KNOB(hue, "hue", lever, "color", float, 180, 230, 1, 206, "",
                 "Base water and sky hue. Lower values lean teal; higher values lean deeper blue."),
    ROWBOAT_KNOB(hue_sp, "hue spread", lever, "color", float, 0, 24, 1, 16, "",
                 "Variation between the upper sky, water, and reflected highlights."),
    ROWBOAT_KNOB(sat, "saturation", lever, "color", float, 0.05, 0.7, 0.01, 0.36, "", "Overall scene saturation."),
    ROWBOAT_KNOB(lmin, "light min", lever, "color", float, 0.08, 0.5, 0.01, 0.16, "",
                 "Minimum lightness used for darker water and hull shadow."),
    ROWBOAT_KNOB(lmax, "light max", lever, "color", float, 0.35, 0.95, 0.01, 0.82, "",
                 "Maximum lightness used for sky glow and water highlights."),
    ROWBOAT_KNOB(wake_p, "wake", event, "", float, 0, 0.02, 0.0005, 0, "wake",
                 "Per-tick chance of a more pronounced wake rippling out behind the boat."),
    ROWBOAT_KNOB(drift_p, "drift", event, "", float, 0, 0.02, 0.0005, 0, "drift",
                 "Per-tick chance of the boat being pushed gently farther to one side."),
    ROWBOAT_KNOB(calm_p, "calm", event, "", float, 0, 0.02, 0.0005, 0, "calm",
                 "Per-tick chance of the lake briefly flattening into calmer motion."),
    ROWBOAT_KNOB(wake_dur, "wake dur", event_mod, "wake", int, 10, 180, 5, 40, "", "Duration of the more pronounced wake window."),
    ROWBOAT_KNOB(wake_mult, "wake x", event_mod, "wake", float, 1.05, 3, 0.05, 1.85, "", "Ripple multiplier applied while wake is active."),
    ROWBOAT_KNOB(drift_dur, "drift dur", event_mod, "drift", int, 10, 220, 5, 58, "", "Duration of the stronger side drift window."),
    ROWBOAT_KNOB(drift_push, "drift push", event_mod, "drift", float, 0.2, 3, 0.05, 1.3, "",
                 "Additional sideways push applied during a drift event."),
    ROWBOAT_KNOB(calm_dur, "calm dur", event_mod, "calm", int, 10, 220, 5, 72, "", "Duration of the calmer low-motion interval."),
    ROWBOAT_KNOB(calm_mult, "calm x", event_mod, "calm", float, 0.1, 1, 0.05, 0.5, "",
                 "Motion and ripple multiplier applied while calm is active."),
};

#define ROWBOAT_DEF(field)                                                                \
    ambience_knob_default(rowboat_knobs, sizeof rowboat_knobs / sizeof rowboat_knobs[0], \
                          offsetof(struct rowboat_settings, field))
#define ROWBOAT_POSITIVE(s, field)       \
    if ((s)->field <= 0) {               \
        (s)->field = ROWBOAT_DEF(field); \
    }

// The Go's mergeRowboatDefaults.
static void rowboat_settle(void *settings) {
    struct rowboat_settings *s = settings;
    ROWBOAT_POSITIVE(s, intro_dur)
    s->intro_drift = ambience_clamp01(s->intro_drift);
    ROWBOAT_POSITIVE(s, ending_dur)
    if (s->ending_linger < 0) {
        s->ending_linger = 0;
    }
    s->ending_ripple = ambience_clamp01(s->ending_ripple);
    ROWBOAT_POSITIVE(s, waterline)
    ROWBOAT_POSITIVE(s, drift_speed)
    ROWBOAT_POSITIVE(s, bob_amp)
    ROWBOAT_POSITIVE(s, wave_amp)
    ROWBOAT_POSITIVE(s, wave_freq)
    ROWBOAT_POSITIVE(s, ripple)
    ROWBOAT_POSITIVE(s, reflection)
    ROWBOAT_POSITIVE(s, boat_len)
    ROWBOAT_POSITIVE(s, boat_height)
    if (s->hue == 0) {
        s->hue = ROWBOAT_DEF(hue);
    }
    if (s->hue_sp < 0) {
        s->hue_sp = 0;
    }
    ROWBOAT_POSITIVE(s, sat)
    ROWBOAT_POSITIVE(s, lmin)
    ROWBOAT_POSITIVE(s, lmax)
    if (s->lmax < s->lmin) {
        double t = s->lmin;
        s->lmin = s->lmax;
        s->lmax = t;
    }
    ROWBOAT_POSITIVE(s, wake_dur)
    ROWBOAT_POSITIVE(s, wake_mult)
    ROWBOAT_POSITIVE(s, drift_dur)
    ROWBOAT_POSITIVE(s, drift_push)
    ROWBOAT_POSITIVE(s, calm_dur)
    ROWBOAT_POSITIVE(s, calm_mult)
}

enum rowboat_timer { rowboat_intro, rowboat_ending, rowboat_wake, rowboat_drift, rowboat_calm };
enum rowboat_value { rowboat_wake_gain, rowboat_drift_push, rowboat_intro_total, rowboat_ending_total };

struct rowboat {
    struct ambience_proc p;
    struct rowboat_settings s;
};

static void rowboat_init(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings) {
    struct rowboat *r = self;
    ambience_proc_init(&r->p, a, w, h, seed);
    memcpy(&r->s, settings, sizeof r->s);
}

static void rowboat_start_wake(struct rowboat *r, const char *verb) {
    struct ambience_proc *p = &r->p;
    p->timers[rowboat_wake] = ambience_jitter_int(&p->rng, ambience_proc_int(r->s.wake_dur), 0.3);
    ambience_proc_set(p, rowboat_wake_gain, r->s.wake_mult * (0.8 + (ambience_rng_float(&p->rng) * 0.45)));
    ambience_log_add(&p->log, p->tick, STR("wake"), "%s (dur=%d, x%.2f)", verb, p->timers[rowboat_wake],
                     p->values[rowboat_wake_gain]);
}

static void rowboat_start_drift(struct rowboat *r, const char *verb) {
    struct ambience_proc *p = &r->p;
    p->timers[rowboat_drift] = ambience_jitter_int(&p->rng, ambience_proc_int(r->s.drift_dur), 0.3);
    double sign = ambience_rng_float(&p->rng) < 0.5 ? -1.0 : 1.0;
    ambience_proc_set(p, rowboat_drift_push, sign * r->s.drift_push * (0.65 + (ambience_rng_float(&p->rng) * 0.55)));
    ambience_log_add(&p->log, p->tick, STR("drift"), "%s (dur=%d, push=%+.2f)", verb, p->timers[rowboat_drift],
                     p->values[rowboat_drift_push]);
}

static void rowboat_start_calm(struct rowboat *r, const char *verb) {
    struct ambience_proc *p = &r->p;
    p->timers[rowboat_calm] = ambience_jitter_int(&p->rng, ambience_proc_int(r->s.calm_dur), 0.3);
    ambience_log_add(&p->log, p->tick, STR("calm"), "%s (dur=%d, x%.2f)", verb, p->timers[rowboat_calm], r->s.calm_mult);
}

static bool rowboat_trigger(void *self, str name) {
    struct rowboat *r = self;
    struct ambience_proc *p = &r->p;
    if (str_eq(name, STR("wake"))) {
        rowboat_start_wake(r, "triggered");
    } else if (str_eq(name, STR("drift"))) {
        rowboat_start_drift(r, "triggered");
    } else if (str_eq(name, STR("calm"))) {
        rowboat_start_calm(r, "triggered");
    } else if (str_eq(name, STR("intro"))) {
        p->timers[rowboat_wake] = 0;
        p->timers[rowboat_drift] = 0;
        p->timers[rowboat_calm] = 0;
        p->timers[rowboat_ending] = 0;
        ambience_proc_set(p, rowboat_wake_gain, 1);
        ambience_proc_set(p, rowboat_drift_push, 0);
        p->timers[rowboat_intro] = ambience_proc_int(r->s.intro_dur);
        ambience_proc_set(p, rowboat_intro_total, p->timers[rowboat_intro]);
        ambience_log_add(&p->log, p->tick, STR("intro"), "started (dur=%d, drift=%.2f)", p->timers[rowboat_intro],
                         r->s.intro_drift);
    } else if (str_eq(name, STR("ending"))) {
        p->timers[rowboat_intro] = 0;
        p->timers[rowboat_wake] = 0;
        p->timers[rowboat_drift] = 0;
        p->timers[rowboat_calm] = 0;
        ambience_proc_set(p, rowboat_wake_gain, 1);
        ambience_proc_set(p, rowboat_drift_push, 0);
        int total = ambience_proc_ending_total(r->s.ending_dur, r->s.ending_linger);
        p->timers[rowboat_ending] = total;
        ambience_proc_set(p, rowboat_ending_total, total);
        ambience_log_add(&p->log, p->tick, STR("ending"), "started (fade=%d, linger=%d)",
                         ambience_proc_int(r->s.ending_dur), ambience_proc_int(r->s.ending_linger));
    } else {
        return false;
    }
    return true;
}

static void rowboat_step(void *self) {
    struct rowboat *r = self;
    struct ambience_proc *p = &r->p;
    ambience_proc_advance(p);
    if (p->timers[rowboat_wake] <= 0) {
        ambience_proc_set(p, rowboat_wake_gain, 1);
    }
    if (p->timers[rowboat_drift] <= 0) {
        ambience_proc_set(p, rowboat_drift_push, 0);
    }
    if (p->timers[rowboat_intro] <= 0) {
        ambience_proc_unset(p, rowboat_intro_total);
    }
    if (p->timers[rowboat_ending] <= 0) {
        ambience_proc_unset(p, rowboat_ending_total);
    }
    if (p->timers[rowboat_intro] > 0 || p->timers[rowboat_ending] > 0) {
        return;
    }
    const struct rowboat_settings *s = &r->s;
    if (p->timers[rowboat_wake] <= 0 && s->wake_p > 0 && ambience_rng_float(&p->rng) < s->wake_p) {
        rowboat_start_wake(r, "started");
    }
    if (p->timers[rowboat_drift] <= 0 && s->drift_p > 0 && ambience_rng_float(&p->rng) < s->drift_p) {
        rowboat_start_drift(r, "started");
    }
    if (p->timers[rowboat_calm] <= 0 && s->calm_p > 0 && ambience_rng_float(&p->rng) < s->calm_p) {
        rowboat_start_calm(r, "started");
    }
}

static enum ambience_lifecycle rowboat_lifecycle(void *self) {
    struct rowboat *r = self;
    if (r->p.timers[rowboat_intro] > 0) {
        return ambience_lifecycle_intro;
    }
    if (r->p.timers[rowboat_ending] > 0) {
        return ambience_lifecycle_ending;
    }
    return ambience_lifecycle_running;
}

// ---- painting

static double rowboat_motion(const struct rowboat *r) {
    const struct ambience_proc *p = &r->p;
    const struct rowboat_settings *s = &r->s;
    double level = 1.0;
    if (p->timers[rowboat_wake] > 0) {
        level *= ambience_proc_value(p, rowboat_wake_gain, s->wake_mult);
    }
    if (p->timers[rowboat_calm] > 0) {
        level *= s->calm_mult;
    }
    if (p->timers[rowboat_intro] > 0) {
        int total = (int)round(ambience_proc_value(p, rowboat_intro_total, s->intro_dur));
        level *= s->intro_drift + ((1 - s->intro_drift) * ambience_phase_progress(total, p->timers[rowboat_intro]));
    }
    if (p->timers[rowboat_ending] > 0) {
        int total = (int)round(ambience_proc_value(p, rowboat_ending_total, s->ending_dur + s->ending_linger));
        level *= 1 - ((1 - s->ending_ripple) * ambience_phase_progress(total, p->timers[rowboat_ending]));
    }
    if (p->timers[rowboat_drift] > 0) {
        level *= 1 + (fabs(ambience_proc_value(p, rowboat_drift_push, s->drift_push)) * 0.22);
    }
    return ambience_dmax(0.04, level);
}

// One row of the hull, from its keel row up.
struct rowboat_hull_row {
    int start, width, y;
};

struct rowboat_hull {
    int len, height, x, base_y;
    double tilt;
};

static struct rowboat_hull_row rowboat_hull_row_at(const struct rowboat_hull *b, int row) {
    double t = b->height > 1 ? (double)row / (double)(b->height - 1) : 0.5;
    double arch = 1 - fabs((t * 2) - 1);
    int width = ambience_imax(4, (int)round((double)b->len * (0.54 + (arch * 0.42))));
    return (struct rowboat_hull_row){
        .start = (int)round((double)b->x - ((double)width / 2) + ((t - 0.5) * b->tilt * 1.8)),
        .width = width,
        .y = b->base_y - (b->height - 1 - row),
    };
}

static void rowboat_scenery(const struct rowboat *r, struct ambience_canvas *c, int waterline) {
    const struct rowboat_settings *s = &r->s;
    double hue = s->hue;
    double sat = s->sat;
    double lmin = s->lmin;
    double lmax = s->lmax;
    ambience_vertical_gradient(c, ambience_hsl(hue - 12, sat * 0.45, lmin + 0.02),
                               ambience_hsl(hue + (s->hue_sp * 0.18), sat * 0.72, lmin + ((lmax - lmin) * 0.62)));
    int glow_x = (int)((double)c->w * 0.74);
    int glow_y = (int)((double)c->h * 0.24);
    double glow_r = (double)ambience_imin(c->w, c->h) * 0.20;
    for (int y = 0; y < waterline; y++) {
        for (int x = 0; x < c->w; x++) {
            double d = musl_hypot((double)(x - glow_x), (double)(y - glow_y));
            ambience_paint_px_alpha(c, x, y, (struct ambience_rgba){255, 223, 174, 255}, ambience_clamp01(0.16 * (1 - (d / glow_r))));
        }
    }
    int ridge_base = waterline - ambience_imax(5, (int)round((double)c->h * 0.12));
    int shoreline = ambience_imax(ridge_base + 2, waterline - ambience_imax(2, (int)round((double)c->h * 0.04)));
    struct ambience_rgba hills = ambience_hsl(hue + 54, sat * 0.24, lmin * 0.7);
    for (int x = 0; x < c->w; x++) {
        double wobble = (fabs(musl_sin(((double)x * 0.055) + (ambience_canvas_hash(c, 25100 + (x % 8)) * 2.4))) * 3) +
                        (ambience_canvas_hash(c, 25200 + (x % 8)) * 3);
        int ridge = ridge_base - (int)wobble;
        ambience_fill_rect(c, x, ridge, 1, shoreline - ridge, hills);
    }
    struct ambience_rgba trees = ambience_hsl(hue + 72, sat * 0.2, lmin * 0.52);
    for (int i = 0; i < 11; i++) {
        int col = (int)((((double)i + 0.4) * (double)c->w / 11) + ((ambience_canvas_hash(c, 25300 + i) - 0.5) * 6));
        int top = ridge_base - 1 - (int)(ambience_canvas_hash(c, 25400 + i) * 4);
        ambience_fill_rect_alpha(c, col, top, 1, 2 + (int)(ambience_canvas_hash(c, 25500 + i) * 3), trees, 0.92);
    }
    for (int y = waterline; y < c->h; y++) {
        double depth = (double)(y - waterline) / ambience_dmax(1, (double)(c->h - waterline));
        ambience_fill_rect(c, 0, y, c->w, 1,
                           ambience_hsl(hue + (depth * s->hue_sp * 0.22), sat * (0.8 - (depth * 0.22)),
                                        lmin + ((lmax - lmin) * (0.36 - (depth * 0.18)))));
    }
    ambience_fill_rect_alpha(c, 0, shoreline - 3, c->w, waterline - shoreline + 11, (struct ambience_rgba){255, 240, 220, 255}, 0.08);
}

static void rowboat_paint(const struct rowboat *r, struct ambience_canvas *c) {
    const struct rowboat_settings *s = &r->s;
    double hue = s->hue;
    double sat = s->sat;
    double lmin = s->lmin;
    double lmax = s->lmax;
    int waterline = ambience_imax(12, ambience_imin(c->h - 10, (int)floor((double)c->h * s->waterline)));
    double motion = rowboat_motion(r);
    double push = ambience_proc_value(&r->p, rowboat_drift_push, 0);
    double phase = (double)c->tick * s->drift_speed * 0.08;
    rowboat_scenery(r, c, waterline);

    struct ambience_rgba surface = ambience_hsl(hue - 6, sat * 0.34, lmax * 0.92);
    for (int x = 0; x < c->w; x++) {
        double wave = (musl_sin(((double)x * s->wave_freq) + phase) * s->wave_amp) +
                      (musl_sin(((double)x * s->wave_freq * 0.42) - (phase * 1.7)) * s->wave_amp * 0.36);
        int row = waterline + (int)round(wave * motion * 0.22);
        double v = 0.5 + (0.5 * musl_sin(((double)c->tick * 0.03) + ((double)x * 0.11)));
        double twinkle = 0.45 + (0.55 * (v * v));
        ambience_paint_px_alpha(c, x, row, surface, ambience_clamp01((0.05 + (s->reflection * 0.16)) * twinkle));
    }

    struct rowboat_hull b = {
        .len = ambience_imax(7, (int)round(s->boat_len)),
        .height = ambience_imax(2, (int)round(s->boat_height)),
    };
    b.x = ambience_imax((int)floor((double)b.len * 0.6),
                        ambience_imin(c->w - (int)ceil((double)b.len * 0.6),
                                      (int)round(((double)c->w * 0.34) + (musl_sin((phase * 1.6) + 0.8) * (2.4 + (motion * 1.6))) +
                                                 (push * 1.8))));
    double bob = (musl_sin((phase * 2.4) + 0.6) * s->bob_amp * motion * 0.52) + (musl_sin((phase * 0.95) + 1.3) * 0.35);
    b.base_y = waterline - (int)round(bob * 0.55);
    b.tilt = (musl_sin((phase * 1.9) + 0.4) * motion * 0.9) + (push * 0.2);
    struct ambience_rgba hull = ambience_hsl(24, 0.34, 0.22);
    for (int row = 0; row < b.height; row++) {
        struct rowboat_hull_row hr = rowboat_hull_row_at(&b, row);
        double t = b.height > 1 ? (double)row / (double)(b.height - 1) : 0.5;
        ambience_fill_rect_alpha(c, hr.start, hr.y, hr.width, 1, hull, 0.78 + (t * 0.2));
    }
    struct rowboat_hull_row keel = rowboat_hull_row_at(&b, 0);
    ambience_fill_rect_alpha(c, keel.start + 1, keel.y, keel.width - 2, 1, ambience_hsl(31, 0.26, 0.36), 0.72);
    ambience_fill_rect_alpha(c, b.x - (b.len / 2), waterline, b.len, 1, ambience_hsl(hue + 10, sat * 0.28, lmin * 0.9), 0.26);
    struct ambience_rgba refl = ambience_hsl(hue + 8, sat * 0.28, lmax * 0.58);
    for (int i = 0; i < b.height; i++) {
        struct rowboat_hull_row hr = rowboat_hull_row_at(&b, i);
        int distance = b.base_y - hr.y + 1;
        double alpha = ambience_clamp01(s->reflection * (0.3 + (motion * 0.22)) * (0.4 - ((double)distance * 0.045)));
        int shift = (int)round(musl_sin(((double)c->tick * 0.08) + ((double)i * 0.8) + ((double)hr.start * 0.03)) *
                               (0.5 + (motion * 0.45)));
        ambience_fill_rect_alpha(c, hr.start + shift, b.base_y + distance, ambience_imax(2, hr.width - 1 - (distance / 2)), 1, refl,
                                 alpha);
    }

    struct ambience_rgba ripple = ambience_hsl(hue - 10, sat * 0.32, lmax * 0.98);
    double wake = 1.0;
    if (r->p.timers[rowboat_wake] > 0) {
        wake = ambience_proc_value(&r->p, rowboat_wake_gain, s->wake_mult);
    }
    int bands = 4 + (int)round(s->ripple * 7);
    for (int band = 0; band < bands; band++) {
        int center_x = (int)round((double)b.x + ((double)b.len * 0.18) + ((double)band * (1.2 + (wake * 0.28))));
        int half = ambience_imax(3, (int)round((double)b.len * (0.24 + ((double)band * 0.14) + (wake * 0.03))));
        int center_y =
            waterline + (int)round(0.8 + ((double)band * 0.75) + (fabs(musl_sin((phase * 4.2) + ((double)band * 0.9))) * 1.1));
        for (int dx = -half; dx <= half; dx++) {
            if ((dx + band + c->tick) % 2 != 0) {
                continue;
            }
            double edge = 1 - (fabs((double)dx) / ambience_dmax(1, (double)half));
            int lift = (int)round(musl_sin(((double)dx * 0.22) + ((double)c->tick * 0.08) + ((double)band * 0.7)) * 0.7);
            ambience_paint_px_alpha(c, center_x + dx, center_y + lift, ripple,
                                    ambience_clamp01((0.08 + (s->ripple * 0.24 * motion)) * musl_pow(edge, 0.45)));
        }
    }
}

static const struct ambience_grid *rowboat_frame(void *self) {
    struct rowboat *r = self;
    struct ambience_canvas c = ambience_canvas_over(&r->p);
    if (c.w > 0 && c.h > 0) {
        rowboat_paint(r, &c);
    }
    return &r->p.grid;
}

// ---- the calls every effect answers

static const void *rowboat_get_settings(void *self) {
    struct rowboat *r = self;
    return &r->s;
}

static void rowboat_configure(void *self, const void *settings) {
    struct rowboat *r = self;
    memcpy(&r->s, settings, sizeof r->s);
}

static void rowboat_put(void *self, struct buf *out) {
    struct rowboat *r = self;
    ambience_proc_put(&r->p, rowboat_lifecycle(self), out);
}

const struct ambience_effect_def ambience_rowboat = {
    .name = AMBIENCE_S("rowboat"),
    .knobs = rowboat_knobs,
    .knob_count = sizeof rowboat_knobs / sizeof rowboat_knobs[0],
    .settings_size = sizeof(struct rowboat_settings),
    .size = sizeof(struct rowboat),
    .settle = rowboat_settle,
    .init = rowboat_init,
    .drop = ambience_proc_drop_self,
    .resize = ambience_proc_resize_self,
    .step = rowboat_step,
    .frame = rowboat_frame,
    .trigger = rowboat_trigger,
    .settings = rowboat_get_settings,
    .configure = rowboat_configure,
    .snapshot = rowboat_put,
    .restore = ambience_proc_get_self,
    .persist = rowboat_put,
    .restore_persisted = ambience_proc_get_self,
    .entropy = ambience_proc_entropy_self,
    .tick = ambience_proc_tick_self,
    .lifecycle = rowboat_lifecycle,
    .log = ambience_proc_log_self,
};
