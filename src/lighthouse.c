// Lighthouse: a tower on a coastal bluff sweeping a beam across a night sea, with bright passes,
// thickening fog and calm spells, an intro that brings the first sweep up and an ending that fades
// it (the Go's sim/lighthouse.go and the lighthouse parts of sim/procedural_renderers.go).
#include <string.h>

#include "ambience_internal.h"

struct lighthouse_settings {
    double intro_dur, intro_beam;
    double ending_dur, ending_linger, ending_beam;
    double sweep_speed, beam_width, beam_softness, tower_height, tower_width, horizon, haze, glow;
    double hue, hue_sp, sat, lmin, lmax;
    double bright_pass_p, fog_thicken_p, calm_p;
    double bright_pass_dur, bright_pass_mult, fog_thicken_dur, fog_thicken_mult, calm_dur, calm_mult;
};

#define LIGHTHOUSE_KNOB(field, ...) AMBIENCE_KNOB(struct lighthouse_settings, field, #field, __VA_ARGS__)

static const struct ambience_knob lighthouse_knobs[] = {
    LIGHTHOUSE_KNOB(intro_dur, "intro dur", spawn, "introduction", int, 10, 180, 5, 50, "intro",
                    "Ticks spent bringing the first sweep up from a dim narrow beam."),
    LIGHTHOUSE_KNOB(intro_beam, "intro beam", spawn, "introduction", float, 0.05, 0.5, 0.01, 0.16, "",
                    "Starting fraction of the full beam presence before the lighthouse settles into rhythm."),
    LIGHTHOUSE_KNOB(ending_dur, "ending dur", end, "ending", int, 10, 220, 5, 65, "ending",
                    "Ticks spent fading the sweep down toward darkness."),
    LIGHTHOUSE_KNOB(ending_linger, "ending linger", end, "ending", int, 0, 160, 5, 18, "",
                    "Extra quiet ticks after the beam has mostly faded."),
    LIGHTHOUSE_KNOB(ending_beam, "ending beam", end, "ending", float, 0.02, 0.35, 0.01, 0.08, "",
                    "Residual beam presence near the end of the outro."),
    LIGHTHOUSE_KNOB(sweep_speed, "sweep speed", lever, "beam", float, 0.02, 0.2, 0.01, 0.08, "",
                    "How quickly the beam sweeps back across the scene."),
    LIGHTHOUSE_KNOB(beam_width, "beam width", lever, "beam", float, 0.06, 0.45, 0.01, 0.22, "",
                    "Angular width of the sweeping light wedge."),
    LIGHTHOUSE_KNOB(beam_softness, "beam soft", lever, "beam", float, 0.1, 1.2, 0.05, 0.42, "",
                    "Soft falloff from the beam core into surrounding haze."),
    LIGHTHOUSE_KNOB(tower_height, "tower height", lever, "tower", float, 10, 30, 0.5, 22, "",
                    "Height of the lighthouse silhouette above the horizon."),
    LIGHTHOUSE_KNOB(tower_width, "tower width", lever, "tower", float, 3, 10, 0.5, 6.5, "",
                    "Width of the lighthouse tower silhouette."),
    LIGHTHOUSE_KNOB(horizon, "horizon", lever, "tower", float, 0.56, 0.86, 0.01, 0.74, "",
                    "Height of the horizon and coastline in frame."),
    LIGHTHOUSE_KNOB(haze, "haze", lever, "beam", float, 0.02, 0.5, 0.01, 0.14, "",
                    "Base atmospheric haze around the beam and horizon."),
    LIGHTHOUSE_KNOB(glow, "glow", lever, "beam", float, 0.02, 0.5, 0.01, 0.22, "",
                    "Strength of the lamp glow near the tower head."),
    LIGHTHOUSE_KNOB(hue, "hue", lever, "color", float, 180, 240, 1, 214, "",
                    "Base night-sky hue. Lower values lean teal; higher values lean deeper blue."),
    LIGHTHOUSE_KNOB(hue_sp, "hue spread", lever, "color", float, 0, 30, 1, 18, "",
                    "Variation between upper sky, beam haze, and horizon glow."),
    LIGHTHOUSE_KNOB(sat, "saturation", lever, "color", float, 0.05, 0.7, 0.01, 0.34, "",
                    "Overall scene saturation for sky and beam haze."),
    LIGHTHOUSE_KNOB(lmin, "light min", lever, "color", float, 0.05, 0.5, 0.01, 0.12, "",
                    "Minimum lightness used for the darkest sky and sea areas."),
    LIGHTHOUSE_KNOB(lmax, "light max", lever, "color", float, 0.25, 0.95, 0.01, 0.84, "",
                    "Maximum lightness used for the beam and horizon glow."),
    LIGHTHOUSE_KNOB(bright_pass_p, "bright pass", event, "", float, 0, 0.02, 0.0005, 0, "bright-pass",
                    "Per-tick chance of a brighter beam pass cutting across the scene."),
    LIGHTHOUSE_KNOB(fog_thicken_p, "fog thicken", event, "", float, 0, 0.02, 0.0005, 0, "fog-thicken",
                    "Per-tick chance of the air thickening into a hazier softer sweep."),
    LIGHTHOUSE_KNOB(calm_p, "calm", event, "", float, 0, 0.02, 0.0005, 0, "calm",
                    "Per-tick chance of a quieter lower-intensity interval between brighter passes."),
    LIGHTHOUSE_KNOB(bright_pass_dur, "bright dur", event_mod, "bright-pass", int, 10, 180, 5, 42, "",
                    "Duration of a brighter beam pass."),
    LIGHTHOUSE_KNOB(bright_pass_mult, "bright x", event_mod, "bright-pass", float, 1.05, 3, 0.05, 1.75, "",
                    "Brightness multiplier applied during a bright pass."),
    LIGHTHOUSE_KNOB(fog_thicken_dur, "fog dur", event_mod, "fog-thicken", int, 10, 220, 5, 72, "",
                    "Duration of the thicker fog window."),
    LIGHTHOUSE_KNOB(fog_thicken_mult, "fog x", event_mod, "fog-thicken", float, 1.05, 3, 0.05, 1.85, "",
                    "Haze multiplier applied while fog thickening is active."),
    LIGHTHOUSE_KNOB(calm_dur, "calm dur", event_mod, "calm", int, 10, 220, 5, 64, "",
                    "Duration of the quieter lower-beam interval."),
    LIGHTHOUSE_KNOB(calm_mult, "calm x", event_mod, "calm", float, 0.1, 1, 0.05, 0.55, "",
                    "Beam intensity multiplier applied while calm is active."),
};

#define LIGHTHOUSE_DEF(field)                                                                  \
    ambience_knob_default(lighthouse_knobs, sizeof lighthouse_knobs / sizeof lighthouse_knobs[0], \
                          offsetof(struct lighthouse_settings, field))
#define LIGHTHOUSE_POSITIVE(s, field)       \
    if ((s)->field <= 0) {                  \
        (s)->field = LIGHTHOUSE_DEF(field); \
    }

// The Go's mergeLighthouseDefaults.
static void lighthouse_settle(void *settings) {
    struct lighthouse_settings *s = settings;
    LIGHTHOUSE_POSITIVE(s, intro_dur)
    s->intro_beam = ambience_clamp01(s->intro_beam);
    LIGHTHOUSE_POSITIVE(s, ending_dur)
    if (s->ending_linger < 0) {
        s->ending_linger = 0;
    }
    s->ending_beam = ambience_clamp01(s->ending_beam);
    LIGHTHOUSE_POSITIVE(s, sweep_speed)
    LIGHTHOUSE_POSITIVE(s, beam_width)
    LIGHTHOUSE_POSITIVE(s, beam_softness)
    LIGHTHOUSE_POSITIVE(s, tower_height)
    LIGHTHOUSE_POSITIVE(s, tower_width)
    LIGHTHOUSE_POSITIVE(s, horizon)
    LIGHTHOUSE_POSITIVE(s, haze)
    LIGHTHOUSE_POSITIVE(s, glow)
    if (s->hue == 0) {
        s->hue = LIGHTHOUSE_DEF(hue);
    }
    if (s->hue_sp < 0) {
        s->hue_sp = 0;
    }
    LIGHTHOUSE_POSITIVE(s, sat)
    LIGHTHOUSE_POSITIVE(s, lmin)
    LIGHTHOUSE_POSITIVE(s, lmax)
    if (s->lmax < s->lmin) {
        double t = s->lmin;
        s->lmin = s->lmax;
        s->lmax = t;
    }
    LIGHTHOUSE_POSITIVE(s, bright_pass_dur)
    LIGHTHOUSE_POSITIVE(s, bright_pass_mult)
    LIGHTHOUSE_POSITIVE(s, fog_thicken_dur)
    LIGHTHOUSE_POSITIVE(s, fog_thicken_mult)
    LIGHTHOUSE_POSITIVE(s, calm_dur)
    LIGHTHOUSE_POSITIVE(s, calm_mult)
}

enum lighthouse_timer { lighthouse_intro, lighthouse_ending, lighthouse_bright, lighthouse_fog, lighthouse_calm };
enum lighthouse_value { lighthouse_bright_gain, lighthouse_fog_gain, lighthouse_intro_total, lighthouse_ending_total };

// Each beam cell's angle from the lamp and its distance falloff (the Go's lighthouseBeamCache).
// Both follow from the grid's width and the lamp's place alone, so a cell's are worked out once,
// the first time the beam reaches it, until the lamp moves.
struct lighthouse_beam {
    bool fitted;
    int w, tower_x, lamp_y, rows;
    size_t n;
    double *angle;   // NaN until worked out
    double *falloff; // negative within 2 cells of the lamp
};

struct lighthouse {
    struct ambience_proc p;
    struct lighthouse_settings s;
    struct lighthouse_beam beam;
};

static void lighthouse_init(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings) {
    struct lighthouse *l = self;
    ambience_proc_init(&l->p, a, w, h, seed);
    memcpy(&l->s, settings, sizeof l->s);
    l->beam = (struct lighthouse_beam){0};
}

static void lighthouse_beam_drop(struct lighthouse *l) {
    struct lighthouse_beam *b = &l->beam;
    if (b->n > 0) {
        alloc_drop(l->p.a, b->angle, b->n, sizeof(double), alignof(double), ALLOC_SITE);
        alloc_drop(l->p.a, b->falloff, b->n, sizeof(double), alignof(double), ALLOC_SITE);
    }
    *b = (struct lighthouse_beam){0};
}

static void lighthouse_drop(void *self) {
    struct lighthouse *l = self;
    lighthouse_beam_drop(l);
    ambience_proc_drop(&l->p);
}

static void lighthouse_beam_fit(struct lighthouse *l, int w, int tower_x, int lamp_y, int rows) {
    struct lighthouse_beam *b = &l->beam;
    if (b->fitted && b->w == w && b->tower_x == tower_x && b->lamp_y == lamp_y && b->rows == rows) {
        return;
    }
    lighthouse_beam_drop(l);
    b->fitted = true;
    b->w = w;
    b->tower_x = tower_x;
    b->lamp_y = lamp_y;
    b->rows = rows;
    int cols = ambience_imax(0, w - tower_x - 1);
    b->n = rows > 0 ? (size_t)rows * (size_t)cols : 0;
    if (b->n == 0) {
        return;
    }
    b->angle = alloc_grab(l->p.a, b->n, sizeof(double), alignof(double), ALLOC_SITE);
    b->falloff = alloc_grab(l->p.a, b->n, sizeof(double), alignof(double), ALLOC_SITE);
    for (size_t i = 0; i < b->n; i++) {
        b->angle[i] = NAN;
    }
}

static void lighthouse_beam_at(struct lighthouse_beam *b, int x, int y, double dx, double dy, double reach,
                               double *angle, double *falloff) {
    size_t i = ((size_t)y * (size_t)(b->w - b->tower_x - 1)) + (size_t)(x - b->tower_x - 1);
    if (isnan(b->angle[i])) {
        b->angle[i] = musl_atan2(dy, dx);
        b->falloff[i] = -1;
        double dist = musl_hypot(dx, dy);
        if (dist >= 2) {
            b->falloff[i] = musl_pow(ambience_clamp01(1 - (dist / reach)), 0.72);
        }
    }
    *angle = b->angle[i];
    *falloff = b->falloff[i];
}

static void lighthouse_start_bright(struct lighthouse *l, const char *verb) {
    struct ambience_proc *p = &l->p;
    p->timers[lighthouse_bright] = ambience_jitter_int(&p->rng, ambience_proc_int(l->s.bright_pass_dur), 0.3);
    ambience_proc_set(p, lighthouse_bright_gain, l->s.bright_pass_mult * (0.8 + (ambience_rng_float(&p->rng) * 0.4)));
    ambience_log_add(&p->log, p->tick, STR("bright-pass"), "%s (dur=%d, x%.2f)", verb, p->timers[lighthouse_bright],
                     p->values[lighthouse_bright_gain]);
}

static void lighthouse_start_fog(struct lighthouse *l, const char *verb) {
    struct ambience_proc *p = &l->p;
    p->timers[lighthouse_fog] = ambience_jitter_int(&p->rng, ambience_proc_int(l->s.fog_thicken_dur), 0.3);
    p->timers[lighthouse_calm] = 0;
    ambience_proc_set(p, lighthouse_fog_gain, l->s.fog_thicken_mult * (0.8 + (ambience_rng_float(&p->rng) * 0.45)));
    ambience_log_add(&p->log, p->tick, STR("fog-thicken"), "%s (dur=%d, x%.2f)", verb, p->timers[lighthouse_fog],
                     p->values[lighthouse_fog_gain]);
}

static void lighthouse_start_calm(struct lighthouse *l, const char *verb) {
    struct ambience_proc *p = &l->p;
    p->timers[lighthouse_calm] = ambience_jitter_int(&p->rng, ambience_proc_int(l->s.calm_dur), 0.3);
    p->timers[lighthouse_fog] = 0;
    ambience_proc_set(p, lighthouse_fog_gain, 1);
    ambience_log_add(&p->log, p->tick, STR("calm"), "%s (dur=%d, x%.2f)", verb, p->timers[lighthouse_calm],
                     l->s.calm_mult);
}

static bool lighthouse_trigger(void *self, str name) {
    struct lighthouse *l = self;
    struct ambience_proc *p = &l->p;
    if (str_eq(name, STR("bright-pass"))) {
        lighthouse_start_bright(l, "triggered");
    } else if (str_eq(name, STR("fog-thicken"))) {
        lighthouse_start_fog(l, "triggered");
    } else if (str_eq(name, STR("calm"))) {
        lighthouse_start_calm(l, "triggered");
    } else if (str_eq(name, STR("intro"))) {
        p->timers[lighthouse_bright] = 0;
        p->timers[lighthouse_fog] = 0;
        p->timers[lighthouse_calm] = 0;
        p->timers[lighthouse_ending] = 0;
        ambience_proc_set(p, lighthouse_bright_gain, 1);
        ambience_proc_set(p, lighthouse_fog_gain, 1);
        p->timers[lighthouse_intro] = ambience_proc_int(l->s.intro_dur);
        ambience_proc_set(p, lighthouse_intro_total, p->timers[lighthouse_intro]);
        ambience_log_add(&p->log, p->tick, STR("intro"), "started (dur=%d, beam=%.2f)", p->timers[lighthouse_intro],
                         l->s.intro_beam);
    } else if (str_eq(name, STR("ending"))) {
        p->timers[lighthouse_intro] = 0;
        p->timers[lighthouse_bright] = 0;
        p->timers[lighthouse_fog] = 0;
        p->timers[lighthouse_calm] = 0;
        ambience_proc_set(p, lighthouse_bright_gain, 1);
        ambience_proc_set(p, lighthouse_fog_gain, 1);
        int total = ambience_proc_ending_total(l->s.ending_dur, l->s.ending_linger);
        p->timers[lighthouse_ending] = total;
        ambience_proc_set(p, lighthouse_ending_total, total);
        ambience_log_add(&p->log, p->tick, STR("ending"), "started (fade=%d, linger=%d)",
                         ambience_proc_int(l->s.ending_dur), ambience_proc_int(l->s.ending_linger));
    } else {
        return false;
    }
    return true;
}

static void lighthouse_step(void *self) {
    struct lighthouse *l = self;
    struct ambience_proc *p = &l->p;
    ambience_proc_advance(p);
    if (p->timers[lighthouse_bright] <= 0) {
        ambience_proc_set(p, lighthouse_bright_gain, 1);
    }
    if (p->timers[lighthouse_fog] <= 0) {
        ambience_proc_set(p, lighthouse_fog_gain, 1);
    }
    if (p->timers[lighthouse_intro] <= 0) {
        ambience_proc_unset(p, lighthouse_intro_total);
    }
    if (p->timers[lighthouse_ending] <= 0) {
        ambience_proc_unset(p, lighthouse_ending_total);
    }
    if (p->timers[lighthouse_intro] > 0 || p->timers[lighthouse_ending] > 0) {
        return;
    }
    const struct lighthouse_settings *s = &l->s;
    if (p->timers[lighthouse_bright] <= 0 && s->bright_pass_p > 0 && ambience_rng_float(&p->rng) < s->bright_pass_p) {
        lighthouse_start_bright(l, "started");
    }
    if (p->timers[lighthouse_fog] <= 0 && p->timers[lighthouse_calm] <= 0 && s->fog_thicken_p > 0 &&
        ambience_rng_float(&p->rng) < s->fog_thicken_p) {
        lighthouse_start_fog(l, "started");
    }
    if (p->timers[lighthouse_calm] <= 0 && p->timers[lighthouse_fog] <= 0 && s->calm_p > 0 &&
        ambience_rng_float(&p->rng) < s->calm_p) {
        lighthouse_start_calm(l, "started");
    }
}

static enum ambience_lifecycle lighthouse_lifecycle(void *self) {
    struct lighthouse *l = self;
    if (l->p.timers[lighthouse_intro] > 0) {
        return ambience_lifecycle_intro;
    }
    if (l->p.timers[lighthouse_ending] > 0) {
        return ambience_lifecycle_ending;
    }
    return ambience_lifecycle_running;
}

// ---- painting

static double lighthouse_beam_level(const struct lighthouse *l) {
    const struct ambience_proc *p = &l->p;
    const struct lighthouse_settings *s = &l->s;
    double level = 1.0;
    if (p->timers[lighthouse_bright] > 0) {
        level *= ambience_proc_value(p, lighthouse_bright_gain, s->bright_pass_mult);
    }
    if (p->timers[lighthouse_calm] > 0) {
        level *= s->calm_mult;
    }
    if (p->timers[lighthouse_intro] > 0) {
        int total = (int)round(ambience_proc_value(p, lighthouse_intro_total, s->intro_dur));
        level *= s->intro_beam + ((1 - s->intro_beam) * ambience_phase_progress(total, p->timers[lighthouse_intro]));
    }
    if (p->timers[lighthouse_ending] > 0) {
        int total = (int)round(ambience_proc_value(p, lighthouse_ending_total, s->ending_dur + s->ending_linger));
        level *= 1 - ((1 - s->ending_beam) * ambience_phase_progress(total, p->timers[lighthouse_ending]));
    }
    return ambience_dmax(0.05, level);
}

// The beam: a wedge from the lamp at angle, width either side, fading with distance.
static void lighthouse_paint_beam(struct lighthouse *l, struct ambience_canvas *c, int horizon, int tower_x, int lamp_y,
                                  double fog_level) {
    const struct lighthouse_settings *s = &l->s;
    double angle0 = -0.26 + (musl_sin((double)c->tick * s->sweep_speed * 0.06) * 0.78);
    double width = s->beam_width * (1 + (fog_level * 0.9));
    double soft = ambience_clamp01(s->beam_softness * (1 + (fog_level * 0.35)));
    struct ambience_rgba base = ambience_hsl(s->hue - 18, s->sat * 0.18, s->lmax * 0.98);
    struct ambience_rgba core = ambience_hsl(44, 0.42, s->lmax * 1.02);
    // Every lit cell is right of the lamp (dx > 0), so its angle lies in (-pi/2, pi/2) and the beam
    // sits at angle0 +- width with no wrap. The slope bounds reject cells well outside that cone with
    // two multiplies, leaving the exact angle for the cone itself.
    constexpr double cone_margin = 1e-6;
    double lo_slope = -INFINITY;
    double hi_slope = INFINITY;
    double lo = angle0 - width - cone_margin;
    if (lo > -AMBIENCE_PI / 2) {
        lo_slope = musl_tan(lo);
    }
    double hi = angle0 + width + cone_margin;
    if (hi < AMBIENCE_PI / 2) {
        hi_slope = musl_tan(hi);
    }
    double cone_exp = ambience_dmax(0.6, 1.8 - soft);
    double level = lighthouse_beam_level(l);
    int rows = horizon + 6;
    lighthouse_beam_fit(l, c->w, tower_x, lamp_y, rows);
    if (l->beam.n == 0) {
        return; // no cell right of the lamp
    }
    double reach = (double)c->w * 0.92;
    for (int y = 0; y < rows; y++) {
        double dy = (double)(y - lamp_y);
        for (int x = tower_x + 1; x < c->w; x++) {
            double dx = (double)(x - tower_x);
            if (dy < lo_slope * dx || dy > hi_slope * dx) {
                continue;
            }
            double angle = 0;
            double falloff = 0;
            lighthouse_beam_at(&l->beam, x, y, dx, dy, reach, &angle, &falloff);
            if (falloff < 0) {
                continue;
            }
            double diff = fabs(musl_atan2(musl_sin(angle - angle0), musl_cos(angle - angle0)));
            if (diff > width) {
                continue;
            }
            double cone = 1 - (diff / width);
            double strength = musl_pow(cone, cone_exp) * falloff * level;
            if (strength < 0.02) {
                continue;
            }
            ambience_paint_px_alpha(c, x, y, base, strength * (0.42 + (fog_level * 0.16)));
            if (diff < width * 0.34 && strength > 0.08) {
                ambience_paint_px_alpha(c, x, y, core, strength * 0.34);
            }
        }
    }
}

static void lighthouse_paint(struct lighthouse *l, struct ambience_canvas *c, int *coast) {
    const struct ambience_proc *p = &l->p;
    const struct lighthouse_settings *s = &l->s;
    double hue = s->hue;
    double sat = s->sat;
    double lmin = s->lmin;
    double lmax = s->lmax;
    struct ambience_rgba top = ambience_hsl(hue + 358, sat * 0.5, lmin * 0.92);
    struct ambience_rgba mid = ambience_hsl(hue, sat, lmin + ((lmax - lmin) * 0.18));
    struct ambience_rgba low = ambience_hsl(hue - (s->hue_sp * 0.6), sat * 0.82, lmin + ((lmax - lmin) * 0.46));
    for (int y = 0; y < c->h; y++) {
        double t = (double)y / ambience_dmax(1, (double)(c->h - 1));
        if (t < 0.62) {
            ambience_fill_rect(c, 0, y, c->w, 1, ambience_mix(top, mid, t / 0.62));
        } else {
            ambience_fill_rect(c, 0, y, c->w, 1, ambience_mix(mid, low, (t - 0.62) / 0.38));
        }
    }
    int horizon = ambience_imax(8, ambience_imin(c->h - 10, (int)floor((double)c->h * s->horizon)));
    int tower_x = (int)((double)c->w * 0.18);
    int tower_h = ambience_imax(10, (int)round(s->tower_height));
    int tower_w = ambience_imax(3, (int)round(s->tower_width));
    double fog_level = ambience_clamp01(s->haze);
    if (p->timers[lighthouse_fog] > 0) {
        fog_level = ambience_clamp01(fog_level * ambience_proc_value(p, lighthouse_fog_gain, s->fog_thicken_mult));
    }
    struct ambience_rgba sea_top = ambience_hsl(hue, sat * 0.55, lmin + ((lmax - lmin) * 0.12));
    struct ambience_rgba sea_low = ambience_hsl(hue + 8, sat * 0.42, lmin * 0.8);
    for (int y = horizon; y < c->h; y++) {
        ambience_fill_rect(c, 0, y, c->w, 1,
                           ambience_mix(sea_top, sea_low, (double)(y - horizon) / ambience_dmax(1, (double)(c->h - horizon))));
    }
    struct ambience_rgba land = ambience_hsl(hue + 214, sat * 0.12, 0.08);
    for (int x = 0; x < c->w; x++) {
        double u = (double)(x - tower_x) / 18;
        double bluff = musl_exp(-(u * u)) * 7.5;
        double swell = (musl_sin(((double)x * 0.032) + 0.5) * 1.3) + (musl_sin(((double)x * 0.013) + 2.1) * 1.1);
        coast[x] = (int)round((double)horizon + swell - bluff);
        ambience_fill_rect(c, x, coast[x], 1, c->h - coast[x], land);
    }
    struct ambience_rgba glint = ambience_hsl(hue, sat * 0.35, lmin + ((lmax - lmin) * 0.3));
    for (int x = 0; x < c->w; x += 2) {
        if ((x + c->tick) % 5 == 0) {
            int row = horizon + 1 + (int)round(musl_sin(((double)x * 0.07) + ((double)c->tick * 0.02)));
            ambience_fill_rect_alpha(c, x, row, 2, 1, glint, 0.18);
        }
    }
    int tower_base = coast[ambience_imax(0, ambience_imin(c->w - 1, tower_x))];
    int lamp_y = tower_base - tower_h + 2;
    struct ambience_rgba tower = ambience_hsl(hue + 212, sat * 0.08, 0.1);
    for (int y = lamp_y; y <= tower_base; y++) {
        double ratio = (double)(y - lamp_y) / ambience_dmax(1, (double)(tower_base - lamp_y));
        int half = ambience_imax(1, (int)round(((double)tower_w * (0.32 + (ratio * 0.68))) * 0.5));
        ambience_fill_rect(c, tower_x - half, y, (half * 2) + 1, 1, tower);
    }
    ambience_fill_rect(c, tower_x - ambience_imax(2, (int)round((double)tower_w * 0.6)), lamp_y - 1,
                       ambience_imax(4, (int)round((double)tower_w * 1.2)), 1, tower);
    struct ambience_rgba lamp = ambience_hsl(48, 0.68, ambience_clamp01(0.42 + (s->glow * 0.34)));
    ambience_fill_rect_alpha(c, tower_x, lamp_y, 1, 1, lamp, ambience_clamp01(0.3 + (s->glow * 0.7)));
    lighthouse_paint_beam(l, c, horizon, tower_x, lamp_y, fog_level);
    for (int y = horizon - 8; y < horizon + 10; y++) {
        ambience_fill_rect_alpha(c, 0, y, c->w, 1, (struct ambience_rgba){201, 214, 226, 255},
                                 ambience_clamp01((0.02 + (fog_level * 0.08)) * (1 - ((double)(y - (horizon - 8)) / 18))));
    }
}

static const struct ambience_grid *lighthouse_frame(void *self) {
    struct lighthouse *l = self;
    struct ambience_canvas c = ambience_canvas_over(&l->p);
    if (c.w <= 0 || c.h <= 0) {
        return &l->p.grid;
    }
    size_t n = (size_t)c.w;
    int *coast = alloc_grab_zeroed(l->p.a, n, sizeof(int), alignof(int), ALLOC_SITE);
    lighthouse_paint(l, &c, coast);
    alloc_drop(l->p.a, coast, n, sizeof(int), alignof(int), ALLOC_SITE);
    return &l->p.grid;
}

// ---- the calls every effect answers

static const void *lighthouse_get_settings(void *self) {
    struct lighthouse *l = self;
    return &l->s;
}

static void lighthouse_configure(void *self, const void *settings) {
    struct lighthouse *l = self;
    memcpy(&l->s, settings, sizeof l->s);
}

static void lighthouse_put(void *self, struct buf *out) {
    struct lighthouse *l = self;
    ambience_proc_put(&l->p, lighthouse_lifecycle(self), out);
}

const struct ambience_effect_def ambience_lighthouse = {
    .name = AMBIENCE_S("lighthouse"),
    .knobs = lighthouse_knobs,
    .knob_count = sizeof lighthouse_knobs / sizeof lighthouse_knobs[0],
    .settings_size = sizeof(struct lighthouse_settings),
    .size = sizeof(struct lighthouse),
    .settle = lighthouse_settle,
    .init = lighthouse_init,
    .drop = lighthouse_drop,
    .resize = ambience_proc_resize_self,
    .step = lighthouse_step,
    .frame = lighthouse_frame,
    .trigger = lighthouse_trigger,
    .settings = lighthouse_get_settings,
    .configure = lighthouse_configure,
    .snapshot = lighthouse_put,
    .restore = ambience_proc_get_self,
    .persist = lighthouse_put,
    .restore_persisted = ambience_proc_get_self,
    .entropy = ambience_proc_entropy_self,
    .tick = ambience_proc_tick_self,
    .lifecycle = lighthouse_lifecycle,
    .log = ambience_proc_log_self,
};
