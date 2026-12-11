// Volcano: a dark cone on the horizon with a glowing crater, smoke rising and lava trickling down its
// throat, with eruptions throwing sparks in arcs, smoldering spells and crater flares, an intro that
// kindles the glow and an ending that lets it simmer down (the Go's sim/volcano.go and the volcano
// parts of sim/procedural_renderers.go).
#include <string.h>

#include "ambience_internal.h"

struct volcano_settings {
    double intro_dur, intro_glow;
    double ending_dur, ending_linger, ending_glow;
    double horizon, cone_height, cone_width, crater_width, slope_jitter;
    double glow, smoke, smoke_height;
    double hue, hue_sp, sat, lmin, lmax;
    double eruption_p, smolder_p, flare_p;
    double eruption_dur, eruption_height, eruption_mult, smolder_dur, smolder_mult, flare_dur, flare_mult;
};

#define VOLCANO_KNOB(field, ...) AMBIENCE_KNOB(struct volcano_settings, field, #field, __VA_ARGS__)

static const struct ambience_knob volcano_knobs[] = {
    VOLCANO_KNOB(intro_dur, "intro dur", spawn, "introduction", int, 10, 200, 5, 55, "intro",
                 "Ticks spent kindling crater glow and smoke hints before pressure builds."),
    VOLCANO_KNOB(intro_glow, "intro glow", spawn, "introduction", float, 0.05, 0.5, 0.01, 0.16, "",
                 "Starting fraction of the crater glow before the mountain settles into idle pressure."),
    VOLCANO_KNOB(ending_dur, "ending dur", end, "ending", int, 10, 220, 5, 70, "ending",
                 "Ticks spent tapering eruptions back toward a quiet simmer."),
    VOLCANO_KNOB(ending_linger, "ending linger", end, "ending", int, 0, 160, 5, 22, "",
                 "Extra quiet ticks for ash and embers to fall back to the cone."),
    VOLCANO_KNOB(ending_glow, "ending glow", end, "ending", float, 0.02, 0.4, 0.01, 0.10, "",
                 "Residual crater glow that remains near the end of the outro."),
    VOLCANO_KNOB(horizon, "horizon", lever, "mountain", float, 0.6, 0.95, 0.01, 0.86, "", "Where the mountain base sits in the frame."),
    VOLCANO_KNOB(cone_height, "cone height", lever, "mountain", float, 12, 44, 1, 28, "",
                 "Height of the volcano silhouette above the base."),
    VOLCANO_KNOB(cone_width, "cone width", lever, "mountain", float, 22, 70, 1, 46, "", "Base width of the cone silhouette."),
    VOLCANO_KNOB(crater_width, "crater", lever, "mountain", float, 4, 18, 0.5, 8, "",
                 "Width of the glowing crater notch at the cone's summit."),
    VOLCANO_KNOB(slope_jitter, "slope rough", lever, "mountain", float, 0, 4, 0.1, 1.6, "",
                 "Per-column jitter applied to the silhouette so the slopes read as rocky rather than perfect."),
    VOLCANO_KNOB(glow, "crater glow", lever, "vent", float, 0.05, 1, 0.01, 0.55, "",
                 "Strength of the warm glow rising out of the crater during idle."),
    VOLCANO_KNOB(smoke, "smoke", lever, "vent", float, 0, 0.9, 0.01, 0.32, "",
                 "How much smoke continually rises from the crater during idle."),
    VOLCANO_KNOB(smoke_height, "smoke height", lever, "vent", float, 6, 40, 1, 18, "",
                 "How far smoke trails rise above the crater before fading."),
    VOLCANO_KNOB(hue, "hue", lever, "color", float, 0, 60, 1, 18, "",
                 "Base lava and crater hue. Lower values warm toward red; higher values lean orange."),
    VOLCANO_KNOB(hue_sp, "hue spread", lever, "color", float, 0, 36, 1, 16, "",
                 "Variation across crater core, lava sparks, and smoke tinting."),
    VOLCANO_KNOB(sat, "saturation", lever, "color", float, 0.2, 1, 0.01, 0.78, "", "Overall saturation of the lava and crater glow."),
    VOLCANO_KNOB(lmin, "light min", lever, "color", float, 0.05, 0.6, 0.01, 0.18, "",
                 "Minimum lightness used for the cone silhouette and dim smoke."),
    VOLCANO_KNOB(lmax, "light max", lever, "color", float, 0.4, 1, 0.01, 0.92, "",
                 "Maximum lightness used for the brightest lava sparks at peak eruption."),
    VOLCANO_KNOB(eruption_p, "eruption", event, "", float, 0, 0.01, 0.0002, 0, "eruption",
                 "Per-tick chance of a full eruption blasting lava sparks and ash above the crater."),
    VOLCANO_KNOB(smolder_p, "smolder", event, "", float, 0, 0.02, 0.0005, 0, "smolder",
                 "Per-tick chance of the mountain settling into a quieter, dimmer simmer."),
    VOLCANO_KNOB(flare_p, "flare", event, "", float, 0, 0.02, 0.0005, 0, "flare",
                 "Per-tick chance of a brief crater flare without the full eruption arc."),
    VOLCANO_KNOB(eruption_dur, "eruption dur", event_mod, "eruption", int, 20, 220, 5, 80, "",
                 "Duration of an eruption in ticks (jittered by +/-30%)."),
    VOLCANO_KNOB(eruption_height, "eruption arc", event_mod, "eruption", float, 8, 60, 1, 28, "",
                 "How far above the crater lava sparks reach at peak eruption."),
    VOLCANO_KNOB(eruption_mult, "eruption x", event_mod, "eruption", float, 1.1, 4, 0.05, 2.4, "",
                 "Glow and spark multiplier applied while an eruption is active."),
    VOLCANO_KNOB(smolder_dur, "smolder dur", event_mod, "smolder", int, 20, 240, 5, 80, "", "Duration of the quieter smoldering window."),
    VOLCANO_KNOB(smolder_mult, "smolder x", event_mod, "smolder", float, 0.1, 1, 0.05, 0.55, "",
                 "Glow and smoke multiplier applied while smolder is active."),
    VOLCANO_KNOB(flare_dur, "flare dur", event_mod, "flare", int, 6, 80, 2, 24, "", "Duration of a brief crater flare."),
    VOLCANO_KNOB(flare_mult, "flare x", event_mod, "flare", float, 1.05, 3, 0.05, 1.85, "", "Glow multiplier applied during a flare."),
};

#define VOLCANO_DEF(field) \
    ambience_knob_default(volcano_knobs, sizeof volcano_knobs / sizeof volcano_knobs[0], offsetof(struct volcano_settings, field))
#define VOLCANO_POSITIVE(s, field)       \
    if ((s)->field <= 0) {               \
        (s)->field = VOLCANO_DEF(field); \
    }

// The Go's mergeVolcanoDefaults.
static void volcano_settle(void *settings) {
    struct volcano_settings *s = settings;
    VOLCANO_POSITIVE(s, intro_dur)
    s->intro_glow = ambience_clamp01(s->intro_glow);
    VOLCANO_POSITIVE(s, ending_dur)
    if (s->ending_linger < 0) {
        s->ending_linger = 0;
    }
    s->ending_glow = ambience_clamp01(s->ending_glow);
    VOLCANO_POSITIVE(s, horizon)
    VOLCANO_POSITIVE(s, cone_height)
    VOLCANO_POSITIVE(s, cone_width)
    VOLCANO_POSITIVE(s, crater_width)
    if (s->slope_jitter < 0) {
        s->slope_jitter = 0;
    }
    VOLCANO_POSITIVE(s, glow)
    if (s->smoke < 0) {
        s->smoke = 0;
    }
    VOLCANO_POSITIVE(s, smoke_height)
    if (s->hue < 0) {
        s->hue = VOLCANO_DEF(hue);
    }
    if (s->hue_sp < 0) {
        s->hue_sp = 0;
    }
    VOLCANO_POSITIVE(s, sat)
    VOLCANO_POSITIVE(s, lmin)
    VOLCANO_POSITIVE(s, lmax)
    if (s->lmax < s->lmin) {
        double t = s->lmin;
        s->lmin = s->lmax;
        s->lmax = t;
    }
    VOLCANO_POSITIVE(s, eruption_dur)
    VOLCANO_POSITIVE(s, eruption_height)
    VOLCANO_POSITIVE(s, eruption_mult)
    VOLCANO_POSITIVE(s, smolder_dur)
    VOLCANO_POSITIVE(s, smolder_mult)
    VOLCANO_POSITIVE(s, flare_dur)
    VOLCANO_POSITIVE(s, flare_mult)
}

enum volcano_timer { volcano_intro, volcano_ending, volcano_eruption, volcano_smolder, volcano_flare };
enum volcano_value { volcano_eruption_gain, volcano_eruption_seed, volcano_flare_gain, volcano_intro_total, volcano_ending_total };

struct volcano {
    struct ambience_proc p;
    struct volcano_settings s;
};

static void volcano_init(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings) {
    struct volcano *v = self;
    ambience_proc_init(&v->p, a, w, h, seed);
    memcpy(&v->s, settings, sizeof v->s);
}

// An eruption ends a smolder, and a smolder ends an eruption.
static void volcano_start_eruption(struct volcano *v, const char *verb) {
    struct ambience_proc *p = &v->p;
    p->timers[volcano_eruption] = ambience_jitter_int(&p->rng, ambience_proc_int(v->s.eruption_dur), 0.3);
    p->timers[volcano_smolder] = 0;
    double gain = v->s.eruption_mult * (0.8 + (ambience_rng_float(&p->rng) * 0.45));
    ambience_proc_set(p, volcano_eruption_gain, gain);
    ambience_proc_set(p, volcano_eruption_seed, ambience_rng_float(&p->rng) * 1024);
    ambience_log_add(&p->log, p->tick, STR("eruption"), "%s (dur=%d, x%.2f)", verb, p->timers[volcano_eruption], gain);
}

static void volcano_start_smolder(struct volcano *v, const char *verb) {
    struct ambience_proc *p = &v->p;
    p->timers[volcano_smolder] = ambience_jitter_int(&p->rng, ambience_proc_int(v->s.smolder_dur), 0.3);
    p->timers[volcano_eruption] = 0;
    ambience_proc_set(p, volcano_eruption_gain, 1);
    ambience_log_add(&p->log, p->tick, STR("smolder"), "%s (dur=%d, x%.2f)", verb, p->timers[volcano_smolder], v->s.smolder_mult);
}

static void volcano_start_flare(struct volcano *v, const char *verb) {
    struct ambience_proc *p = &v->p;
    p->timers[volcano_flare] = ambience_jitter_int(&p->rng, ambience_proc_int(v->s.flare_dur), 0.3);
    double gain = v->s.flare_mult * (0.85 + (ambience_rng_float(&p->rng) * 0.3));
    ambience_proc_set(p, volcano_flare_gain, gain);
    ambience_log_add(&p->log, p->tick, STR("flare"), "%s (dur=%d, x%.2f)", verb, p->timers[volcano_flare], gain);
}

// An intro or an ending quiets the mountain: no eruption, smolder or flare.
static void volcano_quiet(struct ambience_proc *p) {
    p->timers[volcano_eruption] = 0;
    p->timers[volcano_smolder] = 0;
    p->timers[volcano_flare] = 0;
    ambience_proc_set(p, volcano_eruption_gain, 1);
    ambience_proc_set(p, volcano_flare_gain, 1);
}

static bool volcano_trigger(void *self, str name) {
    struct volcano *v = self;
    struct ambience_proc *p = &v->p;
    if (str_eq(name, STR("eruption"))) {
        volcano_start_eruption(v, "triggered");
    } else if (str_eq(name, STR("smolder"))) {
        volcano_start_smolder(v, "triggered");
    } else if (str_eq(name, STR("flare"))) {
        volcano_start_flare(v, "triggered");
    } else if (str_eq(name, STR("intro"))) {
        p->timers[volcano_ending] = 0;
        volcano_quiet(p);
        p->timers[volcano_intro] = ambience_proc_int(v->s.intro_dur);
        ambience_proc_set(p, volcano_intro_total, p->timers[volcano_intro]);
        ambience_log_add(&p->log, p->tick, STR("intro"), "started (dur=%d, glow=%.2f)", p->timers[volcano_intro], v->s.intro_glow);
    } else if (str_eq(name, STR("ending"))) {
        p->timers[volcano_intro] = 0;
        volcano_quiet(p);
        int total = ambience_proc_ending_total(v->s.ending_dur, v->s.ending_linger);
        p->timers[volcano_ending] = total;
        ambience_proc_set(p, volcano_ending_total, total);
        ambience_log_add(&p->log, p->tick, STR("ending"), "started (fade=%d, linger=%d)", ambience_proc_int(v->s.ending_dur),
                         ambience_proc_int(v->s.ending_linger));
    } else {
        return false;
    }
    return true;
}

static void volcano_step(void *self) {
    struct volcano *v = self;
    struct ambience_proc *p = &v->p;
    const struct volcano_settings *s = &v->s;
    ambience_proc_advance(p);
    if (p->timers[volcano_eruption] <= 0) {
        ambience_proc_set(p, volcano_eruption_gain, 1);
    }
    if (p->timers[volcano_flare] <= 0) {
        ambience_proc_set(p, volcano_flare_gain, 1);
    }
    if (p->timers[volcano_intro] <= 0) {
        ambience_proc_unset(p, volcano_intro_total);
    }
    if (p->timers[volcano_ending] <= 0) {
        ambience_proc_unset(p, volcano_ending_total);
    }
    if (p->timers[volcano_intro] > 0 || p->timers[volcano_ending] > 0) {
        return;
    }
    if (p->timers[volcano_eruption] <= 0 && p->timers[volcano_smolder] <= 0 && s->eruption_p > 0 &&
        ambience_rng_float(&p->rng) < s->eruption_p) {
        volcano_start_eruption(v, "started");
    }
    if (p->timers[volcano_smolder] <= 0 && p->timers[volcano_eruption] <= 0 && s->smolder_p > 0 &&
        ambience_rng_float(&p->rng) < s->smolder_p) {
        volcano_start_smolder(v, "started");
    }
    if (p->timers[volcano_flare] <= 0 && s->flare_p > 0 && ambience_rng_float(&p->rng) < s->flare_p) {
        volcano_start_flare(v, "started");
    }
}

static enum ambience_lifecycle volcano_lifecycle(void *self) {
    struct volcano *v = self;
    if (v->p.timers[volcano_intro] > 0) {
        return ambience_lifecycle_intro;
    }
    if (v->p.timers[volcano_ending] > 0) {
        return ambience_lifecycle_ending;
    }
    return ambience_lifecycle_running;
}

// ---- painting

// The mountain's pressure: eruptions and flares raise it, a smolder lowers it, and the intro and
// ending scale it.
static double volcano_pressure(const struct volcano *v) {
    const struct ambience_proc *p = &v->p;
    const struct volcano_settings *s = &v->s;
    double level = 1.0;
    if (p->timers[volcano_eruption] > 0) {
        level *= ambience_proc_value(p, volcano_eruption_gain, s->eruption_mult);
    }
    if (p->timers[volcano_smolder] > 0) {
        level *= s->smolder_mult;
    }
    if (p->timers[volcano_flare] > 0) {
        level *= 1 + ((ambience_proc_value(p, volcano_flare_gain, s->flare_mult) - 1) * 0.5);
    }
    if (p->timers[volcano_intro] > 0) {
        int total = (int)round(ambience_proc_value(p, volcano_intro_total, s->intro_dur));
        level *= s->intro_glow + ((1 - s->intro_glow) * ambience_phase_progress(total, p->timers[volcano_intro]));
    }
    if (p->timers[volcano_ending] > 0) {
        int total = (int)round(ambience_proc_value(p, volcano_ending_total, s->ending_dur + s->ending_linger));
        level *= 1 - ((1 - s->ending_glow) * ambience_phase_progress(total, p->timers[volcano_ending]));
    }
    return ambience_dmax(0.05, level);
}

// Where the mountain stands on the grid.
struct volcano_shape {
    int base_y, cx, half_w, cone_h, crater_half, peak_row;
};

// The crater floor's row at dx, t of the way from its rim to its middle.
static int volcano_crater_row(const struct volcano_shape *m, double t) {
    return m->peak_row + ambience_imax(1, (int)round(2 + ((double)m->crater_half * 0.4 * t)));
}

static void volcano_cone(const struct volcano *v, struct ambience_canvas *c, const struct volcano_shape *m) {
    const struct volcano_settings *s = &v->s;
    struct ambience_rgba cone = ambience_hsl(s->hue + 350, s->sat * 0.18, s->lmin * 0.55);
    struct ambience_rgba edge = ambience_hsl(s->hue + 348, s->sat * 0.24, s->lmin * 0.78);
    for (int dx = -m->half_w; dx <= m->half_w; dx++) {
        double adx = fabs((double)dx);
        double nx = adx / ambience_dmax(1, (double)m->half_w);
        double slope = musl_pow(1 - nx, 1.3);
        int top_y = m->base_y - (int)round(((double)m->cone_h * slope) + (((ambience_canvas_hash(c, 31000 + dx) * 2) - 1) * s->slope_jitter));
        if ((int)adx < m->crater_half) {
            top_y = volcano_crater_row(m, 1 - (adx / ambience_dmax(1, (double)m->crater_half)));
        }
        int col = m->cx + dx;
        for (int y = ambience_imax(0, top_y); y <= m->base_y; y++) {
            ambience_paint_px(c, col, y, y == top_y || y == top_y + 1 ? edge : cone);
        }
    }
}

static void volcano_crater(const struct volcano *v, struct ambience_canvas *c, const struct volcano_shape *m, double glow) {
    const struct volcano_settings *s = &v->s;
    struct ambience_rgba halo = ambience_hsl(s->hue + 4, s->sat * 0.95, s->lmax * (0.7 + (glow * 0.25)));
    for (int y = m->peak_row - 12; y < m->peak_row + 14; y++) {
        for (int x = m->cx - 22; x <= m->cx + 22; x++) {
            double d = musl_hypot((double)(x - m->cx), (double)(y - m->peak_row));
            ambience_paint_px_alpha(c, x, y, halo, ambience_clamp01((0.35 + (glow * 0.45)) * (1 - (d / 24))));
        }
    }
    for (int dx = -m->crater_half; dx <= m->crater_half; dx++) {
        double t = 1 - (fabs((double)dx) / ambience_dmax(1, (double)m->crater_half));
        int row = volcano_crater_row(m, t);
        struct ambience_rgba lava = ambience_hsl(s->hue + (ambience_canvas_hash(c, 31300 + dx) * s->hue_sp * 0.4), s->sat,
                                                 s->lmin + ((s->lmax - s->lmin) * (0.4 + (t * 0.5) + (glow * 0.2))));
        ambience_paint_px_alpha(c, m->cx + dx, row, lava, 0.35 + (t * 0.5) + (glow * 0.25));
    }
}

static void volcano_smoke(const struct volcano *v, struct ambience_canvas *c, const struct volcano_shape *m) {
    const struct volcano_settings *s = &v->s;
    double strength = ambience_clamp01(s->smoke);
    if (v->p.timers[volcano_smolder] > 0) {
        strength *= s->smolder_mult;
    }
    int puffs = ambience_imax(4, (int)round(8 + (strength * 14)));
    int max_rise = ambience_imax(8, (int)round(s->smoke_height));
    double cycle = (double)(max_rise + 10);
    for (int i = 0; i < puffs; i++) {
        double progress =
            ambience_positive_mod(((double)c->tick * 0.12 * (0.7 + (ambience_canvas_hash(c, 31700 + i) * 0.6))) + (ambience_canvas_hash(c, 31800 + i) * cycle),
                                  cycle);
        if (progress > (double)max_rise) {
            continue;
        }
        double fade = 1 - (progress / ambience_dmax(1, (double)max_rise));
        int col = m->cx + (int)round((musl_sin(((double)c->tick * 0.04) + ((double)i * 0.7)) * (1.4 + (progress * 0.12))) +
                                     (((ambience_canvas_hash(c, 31900 + i) * 2) - 1) * 1.6));
        int row = m->peak_row - 1 - (int)round(progress);
        struct ambience_rgba puff = ambience_hsl(s->hue + 12 + (ambience_canvas_hash(c, 32000 + i) * s->hue_sp * 0.4), s->sat * 0.32,
                                                 s->lmin + ((s->lmax - s->lmin) * (0.36 + (fade * 0.34))));
        ambience_paint_px_alpha(c, col, row, puff, 0.18 + (fade * strength * 0.7));
    }
}

static void volcano_sparks(const struct volcano *v, struct ambience_canvas *c, const struct volcano_shape *m) {
    const struct ambience_proc *p = &v->p;
    const struct volcano_settings *s = &v->s;
    int left = p->timers[volcano_eruption];
    int total = (int)round(s->eruption_dur);
    double env = musl_sin(AMBIENCE_PI * ambience_phase_progress(ambience_imax(total, left), left));
    int arch = ambience_imax(6, (int)round(s->eruption_height * (0.65 + (env * 0.5)) * ambience_proc_value(p, volcano_eruption_gain, 1) * 0.55));
    int count = ambience_imax(8, (int)round((s->crater_width * 1.6) + ((double)arch * 0.8)));
    int seed = (int)ambience_proc_value(p, volcano_eruption_seed, 0);
    int cycle = ambience_imax(14, (int)round(((double)arch * 1.2) + 14));
    for (int i = 0; i < count; i++) {
        int k = i + seed;
        double t = ambience_positive_mod(((double)c->tick * 0.4 * (0.7 + (ambience_canvas_hash(c, 32200 + k) * 0.6))) +
                                             (ambience_canvas_hash(c, 32300 + k) * (double)cycle),
                                         (double)cycle) /
                   (double)cycle;
        double angle = ((ambience_canvas_hash(c, 32400 + k) * 2) - 1) * AMBIENCE_PI * 0.42;
        double v0 = (double)arch * (0.7 + (ambience_canvas_hash(c, 32500 + k) * 0.6));
        int col = m->cx + (int)round((musl_sin(angle) * (1.2 + ((double)m->crater_half * 0.6))) +
                                     (((ambience_canvas_hash(c, 32600 + k) * 2) - 1) * v0 * 0.18 * t));
        int row = m->peak_row + 1 + (int)round(-v0 * musl_sin(AMBIENCE_PI * t));
        double fade = 1 - musl_pow(t, 1.6);
        int size = fade > 0.7 ? 2 : 1;
        struct ambience_rgba spark = ambience_hsl(s->hue + (((ambience_canvas_hash(c, 32700 + k) * 2) - 1) * s->hue_sp * 0.5), s->sat,
                                                  s->lmin + ((s->lmax - s->lmin) * (0.55 + (fade * 0.45))));
        ambience_fill_rect_alpha(c, col, row, size, 1, spark, 0.45 + (fade * 0.5));
    }
}

static void volcano_paint(const struct volcano *v, struct ambience_canvas *c) {
    const struct volcano_settings *s = &v->s;
    ambience_vertical_gradient(c, (struct ambience_rgba){18, 10, 18, 255}, (struct ambience_rgba){44, 20, 16, 255});
    struct volcano_shape m = {
        .base_y = ambience_imax(8, ambience_imin(c->h - 4, (int)floor((double)c->h * s->horizon))),
        .cx = c->w / 2,
        .half_w = ambience_imax(4, (int)round(s->cone_width * 0.5)),
        .cone_h = ambience_imax(6, (int)round(s->cone_height)),
        .crater_half = ambience_imax(2, (int)round(s->crater_width * 0.5)),
    };
    m.peak_row = m.base_y - m.cone_h;
    double pressure = volcano_pressure(v);
    struct ambience_rgba haze = ambience_hsl(s->hue, s->sat * 0.6, s->lmin + ((s->lmax - s->lmin) * 0.18));
    double haze_alpha = ambience_clamp01(0.18 + (s->glow * 0.18) + (pressure * 0.08));
    for (int y = m.base_y - 4; y < m.base_y + 8; y++) {
        ambience_fill_rect_alpha(c, 0, y, c->w, 1, haze, haze_alpha);
    }
    for (int y = m.base_y; y < c->h; y++) {
        double ratio = (double)(y - m.base_y) / ambience_dmax(1, (double)(c->h - m.base_y));
        ambience_fill_rect(c, 0, y, c->w, 1, ambience_hsl(s->hue + 352, s->sat * 0.16, s->lmin * (0.4 + (ratio * 0.45))));
    }
    volcano_cone(v, c, &m);
    volcano_crater(v, c, &m, ambience_clamp01(s->glow * pressure));
    volcano_smoke(v, c, &m);
    if (v->p.timers[volcano_eruption] > 0) {
        volcano_sparks(v, c, &m);
    }
    struct ambience_rgba lava = ambience_hsl(s->hue, s->sat, 0.45);
    for (int y = m.peak_row + 2; y < m.base_y; y++) {
        int w = ambience_imax(1, (int)(2 + (musl_sin(((double)y * 0.2) + ((double)c->tick * 0.05)) * 1.5)));
        ambience_fill_rect_alpha(c, m.cx - (w / 2), y, w, 1, lava, 0.45);
    }
}

static const struct ambience_grid *volcano_frame(void *self) {
    struct volcano *v = self;
    struct ambience_canvas c = ambience_canvas_over(&v->p);
    if (c.w > 0 && c.h > 0) {
        volcano_paint(v, &c);
    }
    return &v->p.grid;
}

// ---- the calls every effect answers

static const void *volcano_get_settings(void *self) {
    struct volcano *v = self;
    return &v->s;
}

static void volcano_configure(void *self, const void *settings) {
    struct volcano *v = self;
    memcpy(&v->s, settings, sizeof v->s);
}

static void volcano_put(void *self, struct buf *out) {
    struct volcano *v = self;
    ambience_proc_put(&v->p, volcano_lifecycle(self), out);
}

const struct ambience_effect_def ambience_volcano = {
    .name = AMBIENCE_S("volcano"),
    .knobs = volcano_knobs,
    .knob_count = sizeof volcano_knobs / sizeof volcano_knobs[0],
    .settings_size = sizeof(struct volcano_settings),
    .size = sizeof(struct volcano),
    .settle = volcano_settle,
    .init = volcano_init,
    .drop = ambience_proc_drop_self,
    .resize = ambience_proc_resize_self,
    .step = volcano_step,
    .frame = volcano_frame,
    .trigger = volcano_trigger,
    .settings = volcano_get_settings,
    .configure = volcano_configure,
    .snapshot = volcano_put,
    .restore = ambience_proc_get_self,
    .persist = volcano_put,
    .restore_persisted = ambience_proc_get_self,
    .entropy = ambience_proc_entropy_self,
    .tick = ambience_proc_tick_self,
    .lifecycle = volcano_lifecycle,
    .log = ambience_proc_log_self,
};
