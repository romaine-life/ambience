// Underwater: a water column lit by shafts and caustic bands from the surface, seaweed swaying on the
// seabed, motes drifting and bubbles rising, with bubble bursts, current shifts and calms, an intro
// that brightens out of murk and an ending that dims back into it (the Go's sim/underwater.go and
// the underwater parts of sim/procedural_renderers.go).
#include <string.h>

#include "ambience_internal.h"

struct under_settings {
    double intro_dur, intro_reveal;
    double ending_dur, ending_linger, ending_murk;
    double density, rise_speed, drift;
    double sway, weed_height, weed_count;
    double caustics, depth;
    double hue, hue_sp, sat, lmin, lmax;
    double bubble_burst_p, current_shift_p, calm_p;
    double bubble_burst_dur, bubble_burst_mult, current_shift_dur, current_shift_push, calm_dur, calm_mult;
};

#define UNDER_KNOB(field, ...) AMBIENCE_KNOB(struct under_settings, field, #field, __VA_ARGS__)

static const struct ambience_knob under_knobs[] = {
    UNDER_KNOB(intro_dur, "intro dur", spawn, "introduction", int, 10, 200, 5, 55, "intro",
               "Ticks spent brightening out of murk before the full underwater scene settles in."),
    UNDER_KNOB(intro_reveal, "intro reveal", spawn, "introduction", float, 0.05, 0.5, 0.01, 0.14, "",
               "Starting fraction of the final bubble, caustic, and sway activity."),
    UNDER_KNOB(ending_dur, "ending dur", end, "ending", int, 10, 220, 5, 70, "ending",
               "Ticks spent dimming the water column back toward still murk."),
    UNDER_KNOB(ending_linger, "ending linger", end, "ending", int, 0, 160, 5, 22, "",
               "Extra quiet ticks after the main motion has mostly faded."),
    UNDER_KNOB(ending_murk, "ending murk", end, "ending", float, 0.02, 0.35, 0.01, 0.08, "",
               "Residual underwater activity and light left near the end of the outro."),
    UNDER_KNOB(density, "bubble density", lever, "water", float, 0.05, 0.8, 0.01, 0.28, "",
               "Base density of drifting bubbles across the scene."),
    UNDER_KNOB(rise_speed, "rise speed", lever, "water", float, 0.1, 1.2, 0.02, 0.42, "",
               "How quickly bubbles rise through the water column."),
    UNDER_KNOB(drift, "drift", lever, "water", float, -0.6, 0.6, 0.01, 0.10, "",
               "Baseline sideways carry applied to bubbles and suspended particles."),
    UNDER_KNOB(sway, "sway", lever, "seaweed", float, 0.05, 1.4, 0.02, 0.54, "",
               "How much the seaweed and finer particles sway with the water."),
    UNDER_KNOB(weed_height, "weed height", lever, "seaweed", float, 8, 30, 0.5, 20, "", "Height of the tallest seaweed fronds."),
    UNDER_KNOB(weed_count, "weed count", lever, "seaweed", int, 4, 18, 1, 11, "", "Number of seaweed clumps anchored along the bottom."),
    UNDER_KNOB(caustics, "caustics", lever, "light", float, 0.05, 0.8, 0.01, 0.30, "",
               "Strength of the shifting light bands and shafts near the surface."),
    UNDER_KNOB(depth, "depth", lever, "light", float, 0.15, 0.95, 0.01, 0.56, "", "How murky and deep the water feels overall."),
    UNDER_KNOB(hue, "hue", lever, "color", float, 160, 220, 1, 192, "",
               "Base water hue. Lower values lean greener; higher values lean bluer."),
    UNDER_KNOB(hue_sp, "hue spread", lever, "color", float, 0, 30, 1, 18, "",
               "Variation between the light shafts, water body, and seaweed glow."),
    UNDER_KNOB(sat, "saturation", lever, "color", float, 0.05, 0.8, 0.01, 0.42, "", "Overall underwater color saturation."),
    UNDER_KNOB(lmin, "light min", lever, "color", float, 0.04, 0.5, 0.01, 0.12, "",
               "Minimum lightness used for deep water and seabed shadows."),
    UNDER_KNOB(lmax, "light max", lever, "color", float, 0.25, 0.95, 0.01, 0.82, "",
               "Maximum lightness used for bubbles and surface caustics."),
    UNDER_KNOB(bubble_burst_p, "bubble burst", event, "", float, 0, 0.02, 0.0005, 0, "bubble-burst",
               "Per-tick chance of a denser burst of bubbles rising through the frame."),
    UNDER_KNOB(current_shift_p, "current shift", event, "", float, 0, 0.02, 0.0005, 0, "current-shift",
               "Per-tick chance of the water current leaning harder to one side."),
    UNDER_KNOB(calm_p, "calm", event, "", float, 0, 0.02, 0.0005, 0, "calm",
               "Per-tick chance of bubble activity and sway easing into a quieter interval."),
    UNDER_KNOB(bubble_burst_dur, "burst dur", event_mod, "bubble-burst", int, 10, 180, 5, 38, "", "Duration of a denser bubble burst."),
    UNDER_KNOB(bubble_burst_mult, "burst x", event_mod, "bubble-burst", float, 1.05, 3, 0.05, 1.9, "",
               "Bubble density multiplier applied during a bubble burst."),
    UNDER_KNOB(current_shift_dur, "shift dur", event_mod, "current-shift", int, 10, 220, 5, 62, "",
               "Duration of the stronger sideways current window."),
    UNDER_KNOB(current_shift_push, "shift push", event_mod, "current-shift", float, 0.2, 3, 0.05, 1.2, "",
               "Additional horizontal push applied during a current shift."),
    UNDER_KNOB(calm_dur, "calm dur", event_mod, "calm", int, 10, 220, 5, 74, "", "Duration of the calmer low-motion underwater interval."),
    UNDER_KNOB(calm_mult, "calm x", event_mod, "calm", float, 0.1, 1, 0.05, 0.55, "",
               "Bubble and sway multiplier applied while calm is active."),
};

#define UNDER_DEF(field) \
    ambience_knob_default(under_knobs, sizeof under_knobs / sizeof under_knobs[0], offsetof(struct under_settings, field))
#define UNDER_POSITIVE(s, field)       \
    if ((s)->field <= 0) {             \
        (s)->field = UNDER_DEF(field); \
    }

// The Go's mergeUnderwaterDefaults.
static void under_settle(void *settings) {
    struct under_settings *s = settings;
    UNDER_POSITIVE(s, intro_dur)
    s->intro_reveal = ambience_clamp01(s->intro_reveal);
    UNDER_POSITIVE(s, ending_dur)
    if (s->ending_linger < 0) {
        s->ending_linger = 0;
    }
    s->ending_murk = ambience_clamp01(s->ending_murk);
    UNDER_POSITIVE(s, density)
    UNDER_POSITIVE(s, rise_speed)
    UNDER_POSITIVE(s, sway)
    UNDER_POSITIVE(s, weed_height)
    if (s->weed_count < 1) {
        s->weed_count = UNDER_DEF(weed_count);
    }
    UNDER_POSITIVE(s, caustics)
    UNDER_POSITIVE(s, depth)
    if (s->hue == 0) {
        s->hue = UNDER_DEF(hue);
    }
    if (s->hue_sp < 0) {
        s->hue_sp = 0;
    }
    UNDER_POSITIVE(s, sat)
    UNDER_POSITIVE(s, lmin)
    UNDER_POSITIVE(s, lmax)
    if (s->lmax < s->lmin) {
        double t = s->lmin;
        s->lmin = s->lmax;
        s->lmax = t;
    }
    UNDER_POSITIVE(s, bubble_burst_dur)
    UNDER_POSITIVE(s, bubble_burst_mult)
    UNDER_POSITIVE(s, current_shift_dur)
    UNDER_POSITIVE(s, current_shift_push)
    UNDER_POSITIVE(s, calm_dur)
    UNDER_POSITIVE(s, calm_mult)
}

enum under_timer { under_intro, under_ending, under_burst, under_shift, under_calm };
enum under_value { under_bubble_gain, under_current_push, under_intro_total, under_ending_total };

struct under {
    struct ambience_proc p;
    struct under_settings s;
};

static void under_init(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings) {
    struct under *u = self;
    ambience_proc_init(&u->p, a, w, h, seed);
    memcpy(&u->s, settings, sizeof u->s);
}

static void under_start_burst(struct under *u, const char *verb) {
    struct ambience_proc *p = &u->p;
    p->timers[under_burst] = ambience_jitter_int(&p->rng, ambience_proc_int(u->s.bubble_burst_dur), 0.3);
    double gain = u->s.bubble_burst_mult * (0.8 + (ambience_rng_float(&p->rng) * 0.45));
    ambience_proc_set(p, under_bubble_gain, gain);
    ambience_log_add(&p->log, p->tick, STR("bubble-burst"), "%s (dur=%d, x%.2f)", verb, p->timers[under_burst], gain);
}

// A current shift ends a calm, and a calm ends a current shift.
static void under_start_shift(struct under *u, const char *verb) {
    struct ambience_proc *p = &u->p;
    p->timers[under_shift] = ambience_jitter_int(&p->rng, ambience_proc_int(u->s.current_shift_dur), 0.3);
    p->timers[under_calm] = 0;
    double sign = ambience_rng_float(&p->rng) < 0.5 ? -1.0 : 1.0;
    double push = sign * u->s.current_shift_push * (0.55 + (ambience_rng_float(&p->rng) * 0.55));
    ambience_proc_set(p, under_current_push, push);
    ambience_log_add(&p->log, p->tick, STR("current-shift"), "%s (dur=%d, push=%+.2f)", verb, p->timers[under_shift], push);
}

static void under_start_calm(struct under *u, const char *verb) {
    struct ambience_proc *p = &u->p;
    p->timers[under_calm] = ambience_jitter_int(&p->rng, ambience_proc_int(u->s.calm_dur), 0.3);
    p->timers[under_shift] = 0;
    ambience_proc_set(p, under_current_push, 0);
    ambience_log_add(&p->log, p->tick, STR("calm"), "%s (dur=%d, x%.2f)", verb, p->timers[under_calm], u->s.calm_mult);
}

// An intro or an ending stills the water: no burst, shift or calm.
static void under_still(struct ambience_proc *p) {
    p->timers[under_burst] = 0;
    p->timers[under_shift] = 0;
    p->timers[under_calm] = 0;
    ambience_proc_set(p, under_bubble_gain, 1);
    ambience_proc_set(p, under_current_push, 0);
}

static bool under_trigger(void *self, str name) {
    struct under *u = self;
    struct ambience_proc *p = &u->p;
    if (str_eq(name, STR("bubble-burst"))) {
        under_start_burst(u, "triggered");
    } else if (str_eq(name, STR("current-shift"))) {
        under_start_shift(u, "triggered");
    } else if (str_eq(name, STR("calm"))) {
        under_start_calm(u, "triggered");
    } else if (str_eq(name, STR("intro"))) {
        p->timers[under_ending] = 0;
        under_still(p);
        p->timers[under_intro] = ambience_proc_int(u->s.intro_dur);
        ambience_proc_set(p, under_intro_total, p->timers[under_intro]);
        ambience_log_add(&p->log, p->tick, STR("intro"), "started (dur=%d, reveal=%.2f)", p->timers[under_intro], u->s.intro_reveal);
    } else if (str_eq(name, STR("ending"))) {
        p->timers[under_intro] = 0;
        under_still(p);
        int total = ambience_proc_ending_total(u->s.ending_dur, u->s.ending_linger);
        p->timers[under_ending] = total;
        ambience_proc_set(p, under_ending_total, total);
        ambience_log_add(&p->log, p->tick, STR("ending"), "started (fade=%d, linger=%d)", ambience_proc_int(u->s.ending_dur),
                         ambience_proc_int(u->s.ending_linger));
    } else {
        return false;
    }
    return true;
}

static void under_step(void *self) {
    struct under *u = self;
    struct ambience_proc *p = &u->p;
    const struct under_settings *s = &u->s;
    ambience_proc_advance(p);
    if (p->timers[under_burst] <= 0) {
        ambience_proc_set(p, under_bubble_gain, 1);
    }
    if (p->timers[under_shift] <= 0) {
        ambience_proc_set(p, under_current_push, 0);
    }
    if (p->timers[under_intro] <= 0) {
        ambience_proc_unset(p, under_intro_total);
    }
    if (p->timers[under_ending] <= 0) {
        ambience_proc_unset(p, under_ending_total);
    }
    if (p->timers[under_intro] > 0 || p->timers[under_ending] > 0) {
        return;
    }
    if (p->timers[under_burst] <= 0 && s->bubble_burst_p > 0 && ambience_rng_float(&p->rng) < s->bubble_burst_p) {
        under_start_burst(u, "started");
    }
    if (p->timers[under_shift] <= 0 && p->timers[under_calm] <= 0 && s->current_shift_p > 0 &&
        ambience_rng_float(&p->rng) < s->current_shift_p) {
        under_start_shift(u, "started");
    }
    if (p->timers[under_calm] <= 0 && p->timers[under_shift] <= 0 && s->calm_p > 0 && ambience_rng_float(&p->rng) < s->calm_p) {
        under_start_calm(u, "started");
    }
}

static enum ambience_lifecycle under_lifecycle(void *self) {
    struct under *u = self;
    if (u->p.timers[under_intro] > 0) {
        return ambience_lifecycle_intro;
    }
    if (u->p.timers[under_ending] > 0) {
        return ambience_lifecycle_ending;
    }
    return ambience_lifecycle_running;
}

// ---- painting

// How lively the water is: a burst, a shift and the intro's reveal raise it; a calm and the ending's
// murk lower it.
static double under_level(const struct under *u) {
    const struct ambience_proc *p = &u->p;
    const struct under_settings *s = &u->s;
    double level = 1.0;
    if (p->timers[under_burst] > 0) {
        level *= ambience_proc_value(p, under_bubble_gain, s->bubble_burst_mult);
    }
    if (p->timers[under_calm] > 0) {
        level *= s->calm_mult;
    }
    if (p->timers[under_intro] > 0) {
        int total = (int)round(ambience_proc_value(p, under_intro_total, s->intro_dur));
        level *= s->intro_reveal + ((1 - s->intro_reveal) * ambience_phase_progress(total, p->timers[under_intro]));
    }
    if (p->timers[under_ending] > 0) {
        int total = (int)round(ambience_proc_value(p, under_ending_total, s->ending_dur + s->ending_linger));
        level *= 1 - ((1 - s->ending_murk) * ambience_phase_progress(total, p->timers[under_ending]));
    }
    if (p->timers[under_shift] > 0) {
        level *= 1 + (fabs(ambience_proc_value(p, under_current_push, s->current_shift_push)) * 0.18);
    }
    return ambience_dmax(0.04, level);
}

static void under_light(const struct under *u, struct ambience_canvas *c, double level, double current) {
    const struct under_settings *s = &u->s;
    double phase = (double)c->tick * s->rise_speed * 0.04;
    struct ambience_rgba shaft = {210, 248, 242, 255};
    for (int i = 0; i < 4; i++) {
        int source = (int)((double)c->w * (0.08 + ((double)i * 0.24) + (ambience_canvas_hash(c, 30100 + i) * 0.08)));
        int spread = (int)((double)c->w * (0.08 + (ambience_canvas_hash(c, 30200 + i) * 0.08)));
        int bend = (int)(((current * 3) + (musl_sin(((double)c->tick * 0.02) + (double)i) * 3)) * s->caustics);
        int rows = (int)((double)c->h * 0.70);
        for (int y = 0; y < rows; y++) {
            double t = (double)y / ambience_dmax(1, (double)c->h * 0.70);
            double left = (double)source - ((double)spread * 0.2) + (((double)spread + (double)bend - ((double)spread * 0.45)) * t);
            double right = (double)source + ((double)spread * 0.22) + (((double)spread + (double)bend - ((double)spread * 0.22)) * t);
            ambience_fill_rect_alpha(c, (int)round(left), y, ambience_imax(1, (int)round(right - left)), 1, shaft,
                                     ambience_clamp01(0.025 + (s->caustics * 0.09 * level)));
        }
    }
    struct ambience_rgba caustic = ambience_hsl(s->hue - 10, s->sat * 0.24, s->lmax * 0.96);
    for (int band = 0; band < 5; band++) {
        int base_y = (int)((double)c->h * (0.16 + ((double)band * 0.09)));
        double b = (double)band;
        double alpha = ambience_clamp01((0.03 + (s->caustics * 0.18 * level)) * (0.82 - (b * 0.12)));
        for (int x = 0; x < c->w; x++) {
            if ((x + band) % 2 != 0) {
                continue;
            }
            double wave = musl_sin(((double)x * 0.16) + (phase * (1.2 + (b * 0.18))) + b) +
                          musl_sin(((double)x * 0.07) - (phase * 1.4) + (b * 1.7));
            int row = base_y + (int)round(wave * s->caustics * level * 1.3);
            ambience_paint_px_alpha(c, x, row, caustic, alpha);
        }
    }
}

static void under_weed(const struct under *u, struct ambience_canvas *c, int floor_base, double level, double current) {
    const struct under_settings *s = &u->s;
    int count = ambience_imax(1, (int)round(s->weed_count));
    struct ambience_rgba stem = ambience_hsl(s->hue - 36, s->sat * 0.6, s->lmin + ((s->lmax - s->lmin) * 0.28));
    struct ambience_rgba leaf = ambience_hsl(s->hue - 18, s->sat * 0.48, s->lmin + ((s->lmax - s->lmin) * 0.4));
    for (int i = 0; i < count; i++) {
        int base_x = (int)((((double)i + 0.35) * (double)c->w / (double)count) + ((ambience_canvas_hash(c, 30700 + i) - 0.5) * 5));
        int root_y = floor_base - 1 - (int)(ambience_canvas_hash(c, 30800 + i) * 3);
        int fronds = 2 + (int)(ambience_canvas_hash(c, 30900 + i) * 2);
        for (int f = 0; f < fronds; f++) {
            int height = ambience_imax(7, (int)round(s->weed_height * (0.58 + (ambience_canvas_hash(c, 31000 + (i * 5) + f) * 0.5))));
            double offset = ((double)f - ((double)(fronds - 1) / 2)) * 1.2;
            double local_phase = ((double)c->tick * 0.035 * (0.8 + (ambience_canvas_hash(c, 31100 + (i * 5) + f) * 0.4))) +
                                 ((double)i * 0.7) + ((double)f * 0.4);
            for (int seg = 0; seg < height; seg++) {
                double t = (double)seg / ambience_dmax(1, (double)(height - 1));
                double sway = (musl_sin(local_phase + (t * 2.6)) * s->sway * level * (1.1 + (fabs(current) * 0.55))) + (current * t * 1.4);
                int x = (int)round((double)base_x + offset + (sway * t * 1.2));
                struct ambience_rgba col = (double)seg >= (double)height * 0.28 ? leaf : stem;
                ambience_fill_rect_alpha(c, x, root_y - seg, 1, 1, col, ambience_clamp01(0.3 + (t * 0.42)));
            }
        }
    }
}

static void under_bubbles(const struct under *u, struct ambience_canvas *c, int floor_base, double level, double current) {
    const struct ambience_proc *p = &u->p;
    const struct under_settings *s = &u->s;
    double gain = p->timers[under_burst] > 0 ? ambience_proc_value(p, under_bubble_gain, s->bubble_burst_mult) : 1.0;
    double extra = ambience_dmax(0, gain - 1);
    int count = ambience_imax(12, (int)round((double)c->w * ambience_dmax(0.04, s->density * level) * (0.44 + (extra * 0.18))));
    struct ambience_rgba bubble = ambience_hsl(s->hue - 4, s->sat * 0.18, s->lmax * 0.98);
    struct ambience_rgba shine = {235, 248, 246, 255};
    for (int i = 0; i < count; i++) {
        double base_x = ambience_canvas_hash(c, 31200 + i) * (double)c->w;
        double base_y = ambience_canvas_hash(c, 31300 + i) * ambience_dmax(6, (double)(floor_base - 6));
        double row = 1 + ambience_positive_mod(base_y - ((double)c->tick * s->rise_speed * (0.55 + (ambience_canvas_hash(c, 31400 + i) * 0.7))),
                                               ambience_dmax(1, (double)(floor_base - 5)));
        double drift = (s->drift * (0.4 + (ambience_canvas_hash(c, 31500 + i) * 0.9))) +
                       (current * 0.05 * (0.45 + (ambience_canvas_hash(c, 31600 + i) * 0.55)));
        double wobble = musl_sin(((double)c->tick * 0.03) + ((double)i * 0.72)) * s->sway * (0.6 + (ambience_canvas_hash(c, 31700 + i) * 0.5));
        double col = ambience_positive_mod(base_x + ((double)c->tick * drift) + wobble, (double)c->w);
        int size = ambience_canvas_hash(c, 31800 + i) > 0.82 ? 2 : 1;
        double alpha = ambience_clamp01((0.22 + (ambience_canvas_hash(c, 31900 + i) * 0.28)) * (0.8 + (extra * 0.14)));
        int x = (int)round(col);
        int y = (int)round(row);
        ambience_fill_rect_alpha(c, x, y, size, size, bubble, alpha);
        ambience_paint_px_alpha(c, x, y, shine, alpha * 0.62);
    }
}

static void under_paint(const struct under *u, struct ambience_canvas *c) {
    const struct ambience_proc *p = &u->p;
    const struct under_settings *s = &u->s;
    double span = s->lmax - s->lmin;
    struct ambience_rgba top = ambience_hsl(s->hue - 8, s->sat * 0.58, s->lmin + (span * 0.54));
    struct ambience_rgba mid = ambience_hsl(s->hue, s->sat * 0.82, s->lmin + (span * 0.28));
    struct ambience_rgba deep = ambience_hsl(s->hue + 10, s->sat * 0.72, s->lmin * (0.72 - (s->depth * 0.18)));
    for (int y = 0; y < c->h; y++) {
        double t = (double)y / ambience_dmax(1, (double)(c->h - 1));
        struct ambience_rgba col = t < 0.46 ? ambience_mix(top, mid, t / 0.46) : ambience_mix(mid, deep, (t - 0.46) / 0.54);
        ambience_fill_rect(c, 0, y, c->w, 1, col);
    }
    double level = under_level(u);
    double current = p->timers[under_shift] > 0 ? ambience_proc_value(p, under_current_push, s->current_shift_push) : 0.0;
    int floor_base = ambience_imax((int)floor((double)c->h * 0.78),
                                   ambience_imin(c->h - 4, (int)floor((double)c->h * (0.84 + (s->depth * 0.08)))));
    under_light(u, c, level, current);
    struct ambience_rgba seabed = ambience_hsl(s->hue + 36, s->sat * 0.22, s->lmin * 0.85);
    for (int x = 0; x < c->w; x++) {
        int row = floor_base - (int)((fabs(musl_sin(((double)x * 0.08) + (ambience_canvas_hash(c, 30500 + x) * 2.4))) * 2) +
                                     (ambience_canvas_hash(c, 30600 + x) * 2));
        ambience_fill_rect(c, x, row, 1, c->h - row, seabed);
    }
    under_weed(u, c, floor_base, level, current);
    int motes = ambience_imax(18, (int)round((double)c->w * 0.14));
    struct ambience_rgba mote = ambience_hsl(s->hue + 8, s->sat * 0.16, s->lmax * 0.8);
    for (int i = 0; i < motes; i++) {
        int x = (int)(ambience_canvas_hash(c, 30300 + i) * (double)c->w);
        int y = (int)(ambience_canvas_hash(c, 30400 + i) * (double)ambience_imax(1, floor_base - 6));
        double v = 0.5 + (0.5 * musl_sin(((double)c->tick * 0.018) + ((double)i * 0.6)));
        double blink = 0.35 + (0.65 * (v * v));
        ambience_paint_px_alpha(c, x, y, mote, ambience_clamp01((0.04 + (s->depth * 0.08)) * blink));
    }
    under_bubbles(u, c, floor_base, level, current);
}

static const struct ambience_grid *under_frame(void *self) {
    struct under *u = self;
    struct ambience_canvas c = ambience_canvas_over(&u->p);
    if (c.w > 0 && c.h > 0) {
        under_paint(u, &c);
    }
    return &u->p.grid;
}

// ---- the calls every effect answers

static const void *under_get_settings(void *self) {
    struct under *u = self;
    return &u->s;
}

static void under_configure(void *self, const void *settings) {
    struct under *u = self;
    memcpy(&u->s, settings, sizeof u->s);
}

static void under_put(void *self, struct buf *out) {
    struct under *u = self;
    ambience_proc_put(&u->p, under_lifecycle(self), out);
}

const struct ambience_effect_def ambience_underwater = {
    .name = AMBIENCE_S("underwater"),
    .knobs = under_knobs,
    .knob_count = sizeof under_knobs / sizeof under_knobs[0],
    .settings_size = sizeof(struct under_settings),
    .size = sizeof(struct under),
    .settle = under_settle,
    .init = under_init,
    .drop = ambience_proc_drop_self,
    .resize = ambience_proc_resize_self,
    .step = under_step,
    .frame = under_frame,
    .trigger = under_trigger,
    .settings = under_get_settings,
    .configure = under_configure,
    .snapshot = under_put,
    .restore = ambience_proc_get_self,
    .persist = under_put,
    .restore_persisted = ambience_proc_get_self,
    .entropy = ambience_proc_entropy_self,
    .tick = ambience_proc_tick_self,
    .lifecycle = under_lifecycle,
    .log = ambience_proc_log_self,
};
