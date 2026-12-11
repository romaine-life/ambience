// Mysterious man: a hatted silhouette in the dark lit only by his cigarette's ember, with smoke
// lifting off it, inhales, exhales, falling ash and the flick of a lighter, an intro that reveals
// him as the ember catches and an ending that fades him back (the Go's sim/mysterious_man.go and
// the mysterious-man parts of sim/procedural_renderers.go).
#include <stdlib.h>
#include <string.h>

#include "ambience_internal.h"

struct man_settings {
    double intro_dur, intro_glow;
    double ending_dur, ending_linger, ending_glow;
    double figure_x, figure_height, figure_width, silhouette, hat, shoulder;
    double ember_x, ember_y, ember_brightness, ember_pulse;
    double smoke_density, smoke_rise, smoke_drift, smoke_softness;
    double hue, hue_sp, sat, lmin, lmax;
    double inhale_p, exhale_p, ash_fall_p, lighter_flick_p;
    double inhale_dur, inhale_mult, exhale_dur, exhale_plume, ash_fall_dur, ash_fall_mult, lighter_flick_dur,
        lighter_flick_mult;
};

#define MAN_KNOB(field, ...) AMBIENCE_KNOB(struct man_settings, field, #field, __VA_ARGS__)

static const struct ambience_knob man_knobs[] = {
    MAN_KNOB(intro_dur, "intro dur", spawn, "introduction", int, 10, 220, 5, 70, "intro",
             "Ticks spent revealing the figure from full darkness as the first ember catches."),
    MAN_KNOB(intro_glow, "intro glow", spawn, "introduction", float, 0.02, 0.5, 0.01, 0.10, "",
             "Starting fraction of the final ember intensity before the silhouette resolves."),
    MAN_KNOB(ending_dur, "ending dur", end, "ending", int, 10, 240, 5, 85, "ending",
             "Ticks spent fading the ember and silhouette back toward darkness."),
    MAN_KNOB(ending_linger, "ending linger", end, "ending", int, 0, 160, 5, 24, "",
             "Extra quiet ticks after the ember has mostly faded so the last smoke plume can thin out."),
    MAN_KNOB(ending_glow, "ending glow", end, "ending", float, 0.02, 0.35, 0.01, 0.06, "",
             "Residual ember and silhouette presence near the end of the outro."),
    MAN_KNOB(figure_x, "figure x", lever, "figure", float, 0.2, 0.8, 0.01, 0.5, "",
             "Horizontal position of the figure as a fraction of the frame width."),
    MAN_KNOB(figure_height, "figure height", lever, "figure", float, 18, 48, 1, 30, "",
             "Vertical extent of the silhouette from shoulders to feet."),
    MAN_KNOB(figure_width, "figure width", lever, "figure", float, 6, 18, 1, 11, "",
             "Horizontal extent of the silhouette body and shoulders."),
    MAN_KNOB(silhouette, "silhouette", lever, "figure", float, 0.4, 1.0, 0.02, 0.92, "",
             "How dark the figure reads against the scene. Lower values let some shape detail show through."),
    MAN_KNOB(hat, "hat", lever, "figure", float, 0, 1, 0.05, 1.0, "",
             "Adds a brimmed hat to the silhouette outline. Set to 0 to drop the hat."),
    MAN_KNOB(shoulder, "shoulders", lever, "figure", float, 0, 1, 0.05, 1.0, "",
             "Adds a coat-shoulder bulge to the silhouette outline."),
    MAN_KNOB(ember_x, "ember x", lever, "cigarette", float, 0.3, 0.85, 0.01, 0.56, "",
             "Horizontal position of the cigarette ember as a fraction of the frame width."),
    MAN_KNOB(ember_y, "ember y", lever, "cigarette", float, 0.3, 0.85, 0.01, 0.62, "",
             "Vertical position of the cigarette ember as a fraction of the frame height."),
    MAN_KNOB(ember_brightness, "ember bright", lever, "cigarette", float, 0.2, 1.2, 0.02, 0.86, "",
             "Steady-state brightness of the cigarette ember."),
    MAN_KNOB(ember_pulse, "ember pulse", lever, "cigarette", float, 0, 0.9, 0.02, 0.34, "",
             "How much the ember breathes between dim and bright in the steady loop."),
    MAN_KNOB(smoke_density, "smoke", lever, "smoke", float, 0.05, 1.0, 0.02, 0.42, "",
             "Number of smoke puffs in the air at any one time."),
    MAN_KNOB(smoke_rise, "rise speed", lever, "smoke", float, 0.1, 1.2, 0.02, 0.46, "",
             "How quickly smoke puffs lift away from the ember."),
    MAN_KNOB(smoke_drift, "drift", lever, "smoke", float, -0.6, 0.6, 0.02, 0.18, "",
             "Sideways carry on the smoke. Positive drifts right, negative drifts left."),
    MAN_KNOB(smoke_softness, "softness", lever, "smoke", float, 0.2, 1.2, 0.02, 0.62, "",
             "How softly smoke puffs fade. Higher values blur the edges into the dark."),
    MAN_KNOB(hue, "hue", lever, "color", float, 0, 60, 1, 22, "",
             "Base ember hue. Lower values lean redder; higher values lean orange-warm."),
    MAN_KNOB(hue_sp, "hue spread", lever, "color", float, 0, 30, 1, 10, "",
             "Variation across ember core, halo, and reflected warmth on the figure."),
    MAN_KNOB(sat, "saturation", lever, "color", float, 0.1, 1, 0.01, 0.72, "",
             "Saturation of the ember and warm reflected accents."),
    MAN_KNOB(lmin, "light min", lever, "color", float, 0.0, 0.4, 0.01, 0.06, "",
             "Minimum lightness used for the dark scene and silhouette body."),
    MAN_KNOB(lmax, "light max", lever, "color", float, 0.4, 1, 0.01, 0.86, "",
             "Maximum lightness used for the brightest ember pixel."),
    MAN_KNOB(inhale_p, "inhale", event, "", float, 0, 0.02, 0.0005, 0, "inhale",
             "Per-tick chance of an inhale brightening the ember while smoke briefly compresses."),
    MAN_KNOB(exhale_p, "exhale", event, "", float, 0, 0.02, 0.0005, 0, "exhale",
             "Per-tick chance of an exhale releasing a visible smoke plume from the figure."),
    MAN_KNOB(ash_fall_p, "ash fall", event, "", float, 0, 0.02, 0.0005, 0, "ash-fall",
             "Per-tick chance of a small ash fleck breaking off the cigarette."),
    MAN_KNOB(lighter_flick_p, "lighter flick", event, "", float, 0, 0.01, 0.0002, 0, "lighter-flick",
             "Per-tick chance of a rare brighter ember catch like a lighter flicking on."),
    MAN_KNOB(inhale_dur, "inhale dur", event_mod, "inhale", int, 6, 80, 2, 32, "", "Duration of an inhale event in ticks."),
    MAN_KNOB(inhale_mult, "inhale x", event_mod, "inhale", float, 1.05, 3, 0.05, 1.85, "",
             "Ember brightness multiplier applied while an inhale is active."),
    MAN_KNOB(exhale_dur, "exhale dur", event_mod, "exhale", int, 10, 160, 2, 60, "", "Duration of an exhale plume in ticks."),
    MAN_KNOB(exhale_plume, "plume size", event_mod, "exhale", float, 1.05, 3, 0.05, 1.4, "",
             "Size and density multiplier of the exhaled smoke plume."),
    MAN_KNOB(ash_fall_dur, "ash dur", event_mod, "ash-fall", int, 6, 80, 2, 28, "",
             "How many ticks an ash fleck remains visible as it falls."),
    MAN_KNOB(ash_fall_mult, "ash x", event_mod, "ash-fall", float, 1.05, 2.5, 0.05, 1.3, "",
             "Brightness multiplier on the ash fleck while it falls."),
    MAN_KNOB(lighter_flick_dur, "flick dur", event_mod, "lighter-flick", int, 8, 60, 2, 20, "",
             "Duration of a lighter-flick brighter catch in ticks."),
    MAN_KNOB(lighter_flick_mult, "flick x", event_mod, "lighter-flick", float, 1.2, 4, 0.05, 2.4, "",
             "Ember brightness multiplier applied during a lighter flick."),
};

#define MAN_DEF(field) \
    ambience_knob_default(man_knobs, sizeof man_knobs / sizeof man_knobs[0], offsetof(struct man_settings, field))
#define MAN_POSITIVE(s, field)       \
    if ((s)->field <= 0) {           \
        (s)->field = MAN_DEF(field); \
    }

// The Go's mergeMysteriousManDefaults.
static void man_settle(void *settings) {
    struct man_settings *s = settings;
    MAN_POSITIVE(s, intro_dur)
    s->intro_glow = ambience_clamp01(s->intro_glow);
    MAN_POSITIVE(s, ending_dur)
    if (s->ending_linger < 0) {
        s->ending_linger = 0;
    }
    s->ending_glow = ambience_clamp01(s->ending_glow);
    MAN_POSITIVE(s, figure_x)
    MAN_POSITIVE(s, figure_height)
    MAN_POSITIVE(s, figure_width)
    s->silhouette = ambience_clamp01(s->silhouette);
    MAN_POSITIVE(s, silhouette)
    s->hat = ambience_clamp01(s->hat);
    s->shoulder = ambience_clamp01(s->shoulder);
    MAN_POSITIVE(s, ember_x)
    MAN_POSITIVE(s, ember_y)
    MAN_POSITIVE(s, ember_brightness)
    if (s->ember_pulse < 0) {
        s->ember_pulse = 0;
    }
    if (s->smoke_density < 0) {
        s->smoke_density = 0;
    }
    MAN_POSITIVE(s, smoke_rise)
    MAN_POSITIVE(s, smoke_softness)
    if (s->hue < 0) {
        s->hue = MAN_DEF(hue);
    }
    if (s->hue_sp < 0) {
        s->hue_sp = 0;
    }
    MAN_POSITIVE(s, sat)
    if (s->lmin < 0) {
        s->lmin = 0;
    }
    MAN_POSITIVE(s, lmax)
    if (s->lmax < s->lmin) {
        double t = s->lmin;
        s->lmin = s->lmax;
        s->lmax = t;
    }
    MAN_POSITIVE(s, inhale_dur)
    MAN_POSITIVE(s, inhale_mult)
    MAN_POSITIVE(s, exhale_dur)
    MAN_POSITIVE(s, exhale_plume)
    MAN_POSITIVE(s, ash_fall_dur)
    MAN_POSITIVE(s, ash_fall_mult)
    MAN_POSITIVE(s, lighter_flick_dur)
    MAN_POSITIVE(s, lighter_flick_mult)
}

enum man_timer { man_intro, man_ending, man_inhale, man_exhale, man_ash_fall, man_flick };
enum man_value {
    man_inhale_gain,
    man_exhale_gain,
    man_exhale_seed,
    man_ash_gain,
    man_ash_seed,
    man_flick_gain,
    man_intro_total,
    man_ending_total,
};

struct man {
    struct ambience_proc p;
    struct man_settings s;
};

static void man_init(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings) {
    struct man *m = self;
    ambience_proc_init(&m->p, a, w, h, seed);
    memcpy(&m->s, settings, sizeof m->s);
}

static void man_start_inhale(struct man *m, const char *verb) {
    struct ambience_proc *p = &m->p;
    p->timers[man_inhale] = ambience_jitter_int(&p->rng, ambience_proc_int(m->s.inhale_dur), 0.25);
    ambience_proc_set(p, man_inhale_gain, m->s.inhale_mult * (0.8 + (ambience_rng_float(&p->rng) * 0.4)));
    ambience_log_add(&p->log, p->tick, STR("inhale"), "%s (dur=%d, x%.2f)", verb, p->timers[man_inhale],
                     p->values[man_inhale_gain]);
}

// An exhale's and a fall of ash's gains and seeds are kept, as the Go keeps them, though nothing
// paints them yet.
static void man_start_exhale(struct man *m, const char *verb) {
    struct ambience_proc *p = &m->p;
    p->timers[man_exhale] = ambience_jitter_int(&p->rng, ambience_proc_int(m->s.exhale_dur), 0.25);
    ambience_proc_set(p, man_exhale_gain, m->s.exhale_plume * (0.85 + (ambience_rng_float(&p->rng) * 0.35)));
    ambience_proc_set(p, man_exhale_seed, ambience_rng_float(&p->rng) * 1024);
    ambience_log_add(&p->log, p->tick, STR("exhale"), "%s (dur=%d, x%.2f)", verb, p->timers[man_exhale],
                     p->values[man_exhale_gain]);
}

static void man_start_ash_fall(struct man *m, const char *verb) {
    struct ambience_proc *p = &m->p;
    p->timers[man_ash_fall] = ambience_jitter_int(&p->rng, ambience_proc_int(m->s.ash_fall_dur), 0.3);
    ambience_proc_set(p, man_ash_gain, m->s.ash_fall_mult * (0.85 + (ambience_rng_float(&p->rng) * 0.3)));
    ambience_proc_set(p, man_ash_seed, ambience_rng_float(&p->rng) * 1024);
    ambience_log_add(&p->log, p->tick, STR("ash-fall"), "%s (dur=%d, x%.2f)", verb, p->timers[man_ash_fall],
                     p->values[man_ash_gain]);
}

static void man_start_flick(struct man *m, const char *verb) {
    struct ambience_proc *p = &m->p;
    p->timers[man_flick] = ambience_jitter_int(&p->rng, ambience_proc_int(m->s.lighter_flick_dur), 0.25);
    ambience_proc_set(p, man_flick_gain, m->s.lighter_flick_mult * (0.85 + (ambience_rng_float(&p->rng) * 0.3)));
    ambience_log_add(&p->log, p->tick, STR("lighter-flick"), "%s (dur=%d, x%.2f)", verb, p->timers[man_flick],
                     p->values[man_flick_gain]);
}

// Every event stopped and its gain back to 1, for an intro or an ending.
static void man_quiet_events(struct ambience_proc *p) {
    p->timers[man_inhale] = 0;
    p->timers[man_exhale] = 0;
    p->timers[man_ash_fall] = 0;
    p->timers[man_flick] = 0;
    ambience_proc_set(p, man_inhale_gain, 1);
    ambience_proc_set(p, man_exhale_gain, 1);
    ambience_proc_set(p, man_ash_gain, 1);
    ambience_proc_set(p, man_flick_gain, 1);
}

static bool man_trigger(void *self, str name) {
    struct man *m = self;
    struct ambience_proc *p = &m->p;
    if (str_eq(name, STR("inhale"))) {
        man_start_inhale(m, "triggered");
    } else if (str_eq(name, STR("exhale"))) {
        man_start_exhale(m, "triggered");
    } else if (str_eq(name, STR("ash-fall"))) {
        man_start_ash_fall(m, "triggered");
    } else if (str_eq(name, STR("lighter-flick"))) {
        man_start_flick(m, "triggered");
    } else if (str_eq(name, STR("intro"))) {
        man_quiet_events(p);
        p->timers[man_ending] = 0;
        p->timers[man_intro] = ambience_proc_int(m->s.intro_dur);
        ambience_proc_set(p, man_intro_total, p->timers[man_intro]);
        ambience_log_add(&p->log, p->tick, STR("intro"), "started (dur=%d, glow=%.2f)", p->timers[man_intro],
                         m->s.intro_glow);
    } else if (str_eq(name, STR("ending"))) {
        p->timers[man_intro] = 0;
        man_quiet_events(p);
        int total = ambience_proc_ending_total(m->s.ending_dur, m->s.ending_linger);
        p->timers[man_ending] = total;
        ambience_proc_set(p, man_ending_total, total);
        ambience_log_add(&p->log, p->tick, STR("ending"), "started (fade=%d, linger=%d)",
                         ambience_proc_int(m->s.ending_dur), ambience_proc_int(m->s.ending_linger));
    } else {
        return false;
    }
    return true;
}

static void man_step(void *self) {
    struct man *m = self;
    struct ambience_proc *p = &m->p;
    ambience_proc_advance(p);
    if (p->timers[man_inhale] <= 0) {
        ambience_proc_set(p, man_inhale_gain, 1);
    }
    if (p->timers[man_exhale] <= 0) {
        ambience_proc_set(p, man_exhale_gain, 1);
    }
    if (p->timers[man_ash_fall] <= 0) {
        ambience_proc_set(p, man_ash_gain, 1);
    }
    if (p->timers[man_flick] <= 0) {
        ambience_proc_set(p, man_flick_gain, 1);
    }
    if (p->timers[man_intro] <= 0) {
        ambience_proc_unset(p, man_intro_total);
    }
    if (p->timers[man_ending] <= 0) {
        ambience_proc_unset(p, man_ending_total);
    }
    if (p->timers[man_intro] > 0 || p->timers[man_ending] > 0) {
        return;
    }
    const struct man_settings *s = &m->s;
    if (p->timers[man_inhale] <= 0 && s->inhale_p > 0 && ambience_rng_float(&p->rng) < s->inhale_p) {
        man_start_inhale(m, "started");
    }
    if (p->timers[man_exhale] <= 0 && s->exhale_p > 0 && ambience_rng_float(&p->rng) < s->exhale_p) {
        man_start_exhale(m, "started");
    }
    if (p->timers[man_ash_fall] <= 0 && s->ash_fall_p > 0 && ambience_rng_float(&p->rng) < s->ash_fall_p) {
        man_start_ash_fall(m, "started");
    }
    if (p->timers[man_flick] <= 0 && s->lighter_flick_p > 0 && ambience_rng_float(&p->rng) < s->lighter_flick_p) {
        man_start_flick(m, "started");
    }
}

static enum ambience_lifecycle man_lifecycle(void *self) {
    struct man *m = self;
    if (m->p.timers[man_intro] > 0) {
        return ambience_lifecycle_intro;
    }
    if (m->p.timers[man_ending] > 0) {
        return ambience_lifecycle_ending;
    }
    return ambience_lifecycle_running;
}

// ---- painting

static int man_intro_total_of(const struct man *m) {
    return (int)round(ambience_proc_value(&m->p, man_intro_total, m->s.intro_dur));
}

static int man_ending_total_of(const struct man *m) {
    return (int)round(ambience_proc_value(&m->p, man_ending_total, m->s.ending_dur + m->s.ending_linger));
}

static double man_ember_level(const struct man *m) {
    const struct ambience_proc *p = &m->p;
    const struct man_settings *s = &m->s;
    double level = 1.0;
    if (p->timers[man_inhale] > 0) {
        level *= ambience_proc_value(p, man_inhale_gain, s->inhale_mult);
    }
    if (p->timers[man_flick] > 0) {
        level *= ambience_proc_value(p, man_flick_gain, s->lighter_flick_mult);
    }
    if (p->timers[man_intro] > 0) {
        level *= s->intro_glow + ((1 - s->intro_glow) * ambience_phase_progress(man_intro_total_of(m), p->timers[man_intro]));
    }
    if (p->timers[man_ending] > 0) {
        level *= 1 - ((1 - s->ending_glow) * ambience_phase_progress(man_ending_total_of(m), p->timers[man_ending]));
    }
    return ambience_dmax(0, level);
}

// How much of the figure shows: rising through the intro, fading through the ending.
static double man_reveal_level(const struct man *m) {
    const struct ambience_proc *p = &m->p;
    double level = 1.0;
    if (p->timers[man_intro] > 0) {
        level *= musl_pow(ambience_phase_progress(man_intro_total_of(m), p->timers[man_intro]), 1.6);
    }
    if (p->timers[man_ending] > 0) {
        level *= 1 - (ambience_phase_progress(man_ending_total_of(m), p->timers[man_ending]) * 0.92);
    }
    return ambience_clamp01(level);
}

static void man_paint(const struct man *m, struct ambience_canvas *c) {
    const struct man_settings *s = &m->s;
    double hue = s->hue;
    ambience_vertical_gradient(c, ambience_hsl(hue + 220, s->sat * 0.18, s->lmin + 0.02),
                               ambience_hsl(hue + 6, s->sat * 0.32, s->lmin + 0.06));
    int cx = (int)((double)c->w * s->figure_x);
    int fig_h = ambience_imax(12, (int)round(s->figure_height));
    int fig_w = ambience_imax(4, (int)round(s->figure_width));
    int half_body = ambience_imax(2, (int)round((double)fig_w * 0.5));
    int ground = ambience_imin(c->h - 1, (int)floor((double)c->h * 0.94));
    int head_r = ambience_imax(2, (int)round((double)fig_w * 0.32));
    int head_top = ambience_imax(2, ground - fig_h);
    int head_cy = head_top + head_r;
    int shoulder_row = head_cy + head_r + 1;
    double reveal = man_reveal_level(m);
    double ember = man_ember_level(m);
    int ember_x = (int)((double)c->w * s->ember_x);
    int ember_y = (int)((double)c->h * s->ember_y);
    double pulse =
        ambience_clamp01(s->ember_brightness * (1 + (musl_sin((double)c->tick * 0.05) * s->ember_pulse * 0.45)) * ember);

    // The ember's halo.
    struct ambience_rgba halo = ambience_hsl(hue + 4, s->sat * 0.95, s->lmax * 0.9);
    for (int y = ember_y - 12; y <= ember_y + 12; y++) {
        for (int x = ember_x - 18; x <= ember_x + 18; x++) {
            double d = musl_hypot((double)(x - ember_x), (double)(y - ember_y));
            ambience_paint_px_alpha(c, x, y, halo, ambience_clamp01((0.32 + (pulse * 0.4)) * (1 - (d / 18))));
        }
    }

    // The silhouette: body, shoulders, head, and hat.
    double sil_alpha = ambience_clamp01(s->silhouette * reveal);
    struct ambience_rgba sil = ambience_hsl(hue + 220, s->sat * 0.1, s->lmin * 0.4);
    for (int y = shoulder_row; y <= ground; y++) {
        double t = (double)(y - shoulder_row) / ambience_dmax(1, (double)(ground - shoulder_row));
        int half = ambience_imax(2, (int)round((double)half_body * (0.78 + (t * 0.34))));
        ambience_fill_rect_alpha(c, cx - half, y, (half * 2) + 1, 1, sil, sil_alpha);
    }
    for (int dx = -(half_body + 2); dx <= half_body + 2; dx++) {
        double nx = fabs((double)dx) / ambience_dmax(1, (double)(half_body + 2));
        int top = shoulder_row - (int)round(s->shoulder * 1.4 * musl_pow(1 - nx, 1.6));
        ambience_fill_rect_alpha(c, cx + dx, top, 1, shoulder_row + 2 - top, sil, sil_alpha);
    }
    for (int dy = -head_r; dy <= head_r; dy++) {
        int span = (int)round(sqrt(ambience_dmax(0, (double)((head_r * head_r) - (dy * dy)))));
        ambience_fill_rect_alpha(c, cx - span, head_cy + dy, (span * 2) + 1, 1, sil, sil_alpha);
    }
    int hat = ambience_imax(1, (int)round(s->hat * 2));
    int brim_half = head_r + hat;
    int brim_y = ambience_imax(0, head_cy - head_r);
    ambience_fill_rect_alpha(c, cx - brim_half, brim_y, (brim_half * 2) + 1, 1, sil, sil_alpha);
    for (int dy = 1; dy <= hat; dy++) {
        int crown_half = ambience_imax(1, head_r - (int)round((double)dy * 0.4));
        ambience_fill_rect_alpha(c, cx - crown_half, brim_y - dy, (crown_half * 2) + 1, 1, sil, sil_alpha);
    }

    // The ember's warmth on the near edge of his coat.
    int rim_dir = ember_x < cx ? -1 : 1;
    int rim_x = cx + (half_body * rim_dir);
    struct ambience_rgba rim = ambience_hsl(hue, s->sat * 0.6, s->lmin + ((s->lmax - s->lmin) * 0.32));
    for (int y = shoulder_row; y <= ground; y++) {
        double dist = musl_hypot((double)(rim_x - ember_x), (double)(y - ember_y));
        ambience_paint_px_alpha(c, rim_x, y, rim,
                                ambience_clamp01(musl_exp(-dist / ambience_dmax(4, (double)fig_h * 0.6)) * (0.18 + (pulse * 0.32))));
    }

    // The cigarette, from his mouth to the ember.
    int mouth_x = cx + ((int)round((double)head_r * 0.6) * rim_dir);
    int mouth_y = head_cy + ambience_imax(1, (int)round((double)head_r * 0.5));
    int steps = ambience_imax(1, abs(ember_x - mouth_x));
    struct ambience_rgba paper = ambience_hsl(0, 0, 0.55);
    for (int i = 1; i < steps; i++) {
        double t = (double)i / ambience_dmax(1, (double)steps);
        int y = (int)round((double)mouth_y + ((double)(ember_y - mouth_y) * t));
        ambience_paint_px_alpha(c, mouth_x + (rim_dir * i), y, paper, 0.22 * sil_alpha);
    }
    ambience_paint_px_alpha(c, ember_x, ember_y, ambience_hsl(hue + 6, s->sat * 0.95, s->lmax * (0.86 + (pulse * 0.14))),
                            0.6 + (pulse * 0.4));
    ambience_fill_rect_alpha(c, ember_x - 1, ember_y, 3, 1, ambience_hsl(hue + 350, s->sat, s->lmin + ((s->lmax - s->lmin) * 0.7)),
                             0.32 + (pulse * 0.32));

    // Smoke lifting off the ember.
    int smoke = ambience_imax(2, (int)round(s->smoke_density * 22 * reveal));
    struct ambience_rgba puff = ambience_hsl(hue + 220, 0.06, 0.62 + (s->lmin * 0.4));
    for (int i = 0; i < smoke; i++) {
        int max_rise = ambience_imax(8, (int)round(((double)c->h * 0.42) + (s->smoke_rise * 14)));
        double cycle = (double)(max_rise + 12);
        double progress = ambience_positive_mod(((double)c->tick * s->smoke_rise * (0.5 + (ambience_canvas_hash(c, 28100 + i) * 0.9))) +
                                                    (ambience_canvas_hash(c, 28200 + i) * cycle),
                                                cycle);
        if (progress > (double)max_rise) {
            continue;
        }
        double fade = 1 - (progress / ambience_dmax(1, (double)max_rise));
        int col = ember_x + (int)round((((ambience_canvas_hash(c, 28300 + i) * 2) - 1) * 0.6) +
                                       (s->smoke_drift * (0.3 + (progress * 0.06))) +
                                       (musl_sin(((double)c->tick * 0.03) + ((double)i * 0.7)) * 0.4));
        int row = ember_y - 1 - (int)round(progress);
        int size = fade > 0.6 ? 2 : 1;
        ambience_fill_rect_alpha(c, col, row, size, size, puff,
                                 ambience_clamp01((0.08 + (fade * 0.42)) * (0.6 + (s->smoke_softness * 0.5)) * reveal));
    }
}

static const struct ambience_grid *man_frame(void *self) {
    struct man *m = self;
    struct ambience_canvas c = ambience_canvas_over(&m->p);
    if (c.w > 0 && c.h > 0) {
        man_paint(m, &c);
    }
    return &m->p.grid;
}

// ---- the calls every effect answers

static const void *man_get_settings(void *self) {
    struct man *m = self;
    return &m->s;
}

static void man_configure(void *self, const void *settings) {
    struct man *m = self;
    memcpy(&m->s, settings, sizeof m->s);
}

static void man_put(void *self, struct buf *out) {
    struct man *m = self;
    ambience_proc_put(&m->p, man_lifecycle(self), out);
}

const struct ambience_effect_def ambience_mysterious_man = {
    .name = AMBIENCE_S("mysterious-man"),
    .knobs = man_knobs,
    .knob_count = sizeof man_knobs / sizeof man_knobs[0],
    .settings_size = sizeof(struct man_settings),
    .size = sizeof(struct man),
    .settle = man_settle,
    .init = man_init,
    .drop = ambience_proc_drop_self,
    .resize = ambience_proc_resize_self,
    .step = man_step,
    .frame = man_frame,
    .trigger = man_trigger,
    .settings = man_get_settings,
    .configure = man_configure,
    .snapshot = man_put,
    .restore = ambience_proc_get_self,
    .persist = man_put,
    .restore_persisted = ambience_proc_get_self,
    .entropy = ambience_proc_entropy_self,
    .tick = ambience_proc_tick_self,
    .lifecycle = man_lifecycle,
    .log = ambience_proc_log_self,
};
