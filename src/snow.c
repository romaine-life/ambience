// Snow: a moonlit treeline under layered snowfall, with gusts, calms, an intro that thickens from a
// few first flakes and an ending that tapers to still air (the Go's sim/snow.go and the snow parts
// of sim/procedural_renderers.go).
#include <string.h>

#include "ambience_internal.h"

struct snow_settings {
    double intro_dur, intro_density;
    double ending_dur, ending_linger, ending_density;
    double density, speed, drift, sway, layers, size;
    double hue, hue_sp, sat, lmin, lmax;
    double gust_p, calm_p, gust_dur, gust_mult, calm_dur, calm_mult;
};

#define SNOW_KNOB(field, ...) AMBIENCE_KNOB(struct snow_settings, field, #field, __VA_ARGS__)

static const struct ambience_knob snow_knobs[] = {
    SNOW_KNOB(intro_dur, "intro dur", spawn, "introduction", int, 10, 240, 5, 60, "intro",
              "Ticks spent ramping from a few first flakes into the full snowfall."),
    SNOW_KNOB(intro_density, "intro density", spawn, "introduction", float, 0.02, 0.6, 0.02, 0.16, "",
              "Starting snowfall fraction before the full field settles in."),
    SNOW_KNOB(ending_dur, "ending dur", end, "ending", int, 10, 240, 5, 70, "ending",
              "Ticks spent tapering the snowfall down toward still air."),
    SNOW_KNOB(ending_linger, "ending linger", end, "ending", int, 0, 160, 5, 22, "",
              "Extra quiet ticks after the taper so the last flakes can drift out."),
    SNOW_KNOB(ending_density, "ending residue", end, "ending", float, 0, 0.5, 0.02, 0.08, "",
              "How much low-level snowfall remains near the end of the outro."),
    SNOW_KNOB(density, "density", lever, "fall", float, 0.05, 0.9, 0.01, 0.32, "",
              "Base snowfall density across all layers."),
    SNOW_KNOB(speed, "fall speed", lever, "fall", float, 0.1, 1.5, 0.02, 0.48, "",
              "How quickly flakes descend through the field."),
    SNOW_KNOB(drift, "drift", lever, "fall", float, -0.5, 0.5, 0.01, 0.08, "",
              "Baseline sideways carry. Positive drifts right, negative drifts left."),
    SNOW_KNOB(sway, "sway", lever, "fall", float, 0, 1.2, 0.02, 0.42, "", "Side-to-side meander in each flake's path."),
    SNOW_KNOB(layers, "layers", lever, "fall", int, 1, 4, 1, 3, "", "Number of snowfall depth layers."),
    SNOW_KNOB(size, "flake size", lever, "fall", float, 0.5, 2.5, 0.1, 1, "",
              "Pixel size of the brightest foreground flakes."),
    SNOW_KNOB(hue, "hue", lever, "color", float, 180, 240, 1, 210, "",
              "Base snow tint. Lower values warm toward dusk; higher values cool toward ice."),
    SNOW_KNOB(hue_sp, "hue spread", lever, "color", float, 0, 30, 1, 12, "",
              "Variation in the flake tint and sky reflection."),
    SNOW_KNOB(sat, "saturation", lever, "color", float, 0.01, 0.45, 0.01, 0.16, "",
              "Overall color saturation of the snow scene."),
    SNOW_KNOB(lmin, "light min", lever, "color", float, 0.2, 0.9, 0.01, 0.74, "",
              "Minimum lightness used for dim flakes and distant haze."),
    SNOW_KNOB(lmax, "light max", lever, "color", float, 0.3, 1.0, 0.01, 0.98, "",
              "Maximum lightness used for the brightest near flakes."),
    SNOW_KNOB(gust_p, "gust", event, "", float, 0, 0.02, 0.0005, 0, "gust",
              "Per-tick chance of a crosswind kicking the snowfall sideways."),
    SNOW_KNOB(calm_p, "calm", event, "", float, 0, 0.02, 0.0005, 0, "calm",
              "Per-tick chance of the snowfall briefly thinning into stillness."),
    SNOW_KNOB(gust_dur, "gust dur", event_mod, "gust", int, 10, 220, 5, 55, "",
              "Typical gust duration in ticks (jittered by +/-30%)."),
    SNOW_KNOB(gust_mult, "gust x", event_mod, "gust", float, 1.05, 4, 0.05, 1.85, "",
              "How strongly a gust bends the snowfall sideways."),
    SNOW_KNOB(calm_dur, "calm dur", event_mod, "calm", int, 10, 220, 5, 80, "",
              "Duration of the quieter low-density window."),
    SNOW_KNOB(calm_mult, "calm x", event_mod, "calm", float, 0.05, 1, 0.05, 0.42, "",
              "Density multiplier applied while calm is active."),
};

#define SNOW_DEF(field) \
    ambience_knob_default(snow_knobs, sizeof snow_knobs / sizeof snow_knobs[0], offsetof(struct snow_settings, field))

// The Go's mergeSnowDefaults: a setting out of range falls back to its default.
static void snow_settle(void *settings) {
    struct snow_settings *s = settings;
    if (s->intro_dur <= 0) {
        s->intro_dur = SNOW_DEF(intro_dur);
    }
    s->intro_density = ambience_clamp01(s->intro_density);
    if (s->ending_dur <= 0) {
        s->ending_dur = SNOW_DEF(ending_dur);
    }
    if (s->ending_linger < 0) {
        s->ending_linger = 0;
    }
    s->ending_density = ambience_clamp01(s->ending_density);
    if (s->density <= 0) {
        s->density = SNOW_DEF(density);
    }
    if (s->speed <= 0) {
        s->speed = SNOW_DEF(speed);
    }
    if (s->layers < 1) {
        s->layers = SNOW_DEF(layers);
    }
    if (s->size <= 0) {
        s->size = SNOW_DEF(size);
    }
    if (s->hue == 0) {
        s->hue = SNOW_DEF(hue);
    }
    if (s->hue_sp < 0) {
        s->hue_sp = 0;
    }
    if (s->sat <= 0) {
        s->sat = SNOW_DEF(sat);
    }
    if (s->lmin <= 0) {
        s->lmin = SNOW_DEF(lmin);
    }
    if (s->lmax <= 0) {
        s->lmax = SNOW_DEF(lmax);
    }
    if (s->lmax < s->lmin) {
        double t = s->lmin;
        s->lmin = s->lmax;
        s->lmax = t;
    }
    if (s->gust_dur <= 0) {
        s->gust_dur = SNOW_DEF(gust_dur);
    }
    if (s->gust_mult <= 0) {
        s->gust_mult = SNOW_DEF(gust_mult);
    }
    if (s->calm_dur <= 0) {
        s->calm_dur = SNOW_DEF(calm_dur);
    }
    if (s->calm_mult <= 0) {
        s->calm_mult = SNOW_DEF(calm_mult);
    }
}

enum snow_timer { snow_intro, snow_ending, snow_gust, snow_calm };
enum snow_value { snow_gust_push, snow_intro_total, snow_ending_total };

struct snow {
    struct ambience_proc p;
    struct snow_settings s;
};

static void snow_init(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings) {
    struct snow *sn = self;
    ambience_proc_init(&sn->p, a, w, h, seed);
    memcpy(&sn->s, settings, sizeof sn->s);
}



static void snow_start_gust(struct snow *sn, const char *verb) {
    struct ambience_proc *p = &sn->p;
    p->timers[snow_gust] = ambience_jitter_int(&p->rng, ambience_proc_int(sn->s.gust_dur), 0.3);
    double sign = ambience_rng_float(&p->rng) < 0.5 ? -1.0 : 1.0;
    ambience_proc_set(p, snow_gust_push, sign * sn->s.gust_mult * (0.45 + (ambience_rng_float(&p->rng) * 0.55)));
    ambience_log_add(&p->log, p->tick, STR("gust"), "%s (dur=%d, push=%+.2f)", verb, p->timers[snow_gust],
                     p->values[snow_gust_push]);
}

static void snow_start_calm(struct snow *sn, const char *verb) {
    struct ambience_proc *p = &sn->p;
    p->timers[snow_calm] = ambience_jitter_int(&p->rng, ambience_proc_int(sn->s.calm_dur), 0.3);
    ambience_log_add(&p->log, p->tick, STR("calm"), "%s (dur=%d, x%.2f)", verb, p->timers[snow_calm], sn->s.calm_mult);
}

static void snow_start_intro(struct snow *sn) {
    struct ambience_proc *p = &sn->p;
    p->timers[snow_gust] = 0;
    p->timers[snow_calm] = 0;
    p->timers[snow_ending] = 0;
    ambience_proc_set(p, snow_gust_push, 0);
    p->timers[snow_intro] = ambience_proc_int(sn->s.intro_dur);
    ambience_proc_set(p, snow_intro_total, p->timers[snow_intro]);
}

static void snow_start_ending(struct snow *sn) {
    struct ambience_proc *p = &sn->p;
    p->timers[snow_intro] = 0;
    p->timers[snow_gust] = 0;
    p->timers[snow_calm] = 0;
    ambience_proc_set(p, snow_gust_push, 0);
    int total = ambience_proc_ending_total(sn->s.ending_dur, sn->s.ending_linger);
    p->timers[snow_ending] = total;
    ambience_proc_set(p, snow_ending_total, total);
}

static bool snow_trigger(void *self, str name) {
    struct snow *sn = self;
    struct ambience_proc *p = &sn->p;
    if (str_eq(name, STR("gust"))) {
        snow_start_gust(sn, "triggered");
    } else if (str_eq(name, STR("calm"))) {
        snow_start_calm(sn, "triggered");
    } else if (str_eq(name, STR("intro"))) {
        snow_start_intro(sn);
        ambience_log_add(&p->log, p->tick, STR("intro"), "started (dur=%d, density=%.2f)", p->timers[snow_intro],
                         sn->s.intro_density);
    } else if (str_eq(name, STR("ending"))) {
        snow_start_ending(sn);
        ambience_log_add(&p->log, p->tick, STR("ending"), "started (fade=%d, linger=%d)",
                         ambience_proc_int(sn->s.ending_dur), ambience_proc_int(sn->s.ending_linger));
    } else {
        return false;
    }
    return true;
}

static void snow_step(void *self) {
    struct snow *sn = self;
    struct ambience_proc *p = &sn->p;
    ambience_proc_advance(p);
    if (p->timers[snow_gust] <= 0) {
        ambience_proc_set(p, snow_gust_push, 0);
    }
    if (p->timers[snow_intro] <= 0) {
        ambience_proc_unset(p, snow_intro_total);
    }
    if (p->timers[snow_ending] <= 0) {
        ambience_proc_unset(p, snow_ending_total);
    }
    if (p->timers[snow_intro] > 0 || p->timers[snow_ending] > 0) {
        return;
    }
    if (p->timers[snow_gust] <= 0 && sn->s.gust_p > 0 && ambience_rng_float(&p->rng) < sn->s.gust_p) {
        snow_start_gust(sn, "started");
    }
    if (p->timers[snow_calm] <= 0 && sn->s.calm_p > 0 && ambience_rng_float(&p->rng) < sn->s.calm_p) {
        snow_start_calm(sn, "started");
    }
}

static enum ambience_lifecycle snow_lifecycle(void *self) {
    struct snow *sn = self;
    if (sn->p.timers[snow_intro] > 0) {
        return ambience_lifecycle_intro;
    }
    if (sn->p.timers[snow_ending] > 0) {
        return ambience_lifecycle_ending;
    }
    return ambience_lifecycle_running;
}

// ---- painting

// How much of the full snowfall is falling: thinned by a calm, thickened by a gust, ramped through
// the intro and tapered through the ending.
static double snow_density(const struct snow *sn) {
    const struct ambience_proc *p = &sn->p;
    const struct snow_settings *s = &sn->s;
    double level = s->density;
    if (p->timers[snow_gust] > 0) {
        level *= 1.28;
    }
    if (p->timers[snow_calm] > 0) {
        level *= s->calm_mult;
    }
    if (p->timers[snow_intro] > 0) {
        int total = (int)round(ambience_proc_value(p, snow_intro_total, s->intro_dur));
        level *= s->intro_density +
                 ((1 - s->intro_density) * ambience_phase_progress(total, p->timers[snow_intro]));
    }
    if (p->timers[snow_ending] > 0) {
        int total = (int)round(ambience_proc_value(p, snow_ending_total, s->ending_dur + s->ending_linger));
        level *= 1 - ((1 - s->ending_density) * ambience_phase_progress(total, p->timers[snow_ending]));
    }
    return ambience_dmax(0.02, level);
}

static void snow_paint(const struct snow *sn, struct ambience_canvas *c) {
    const struct snow_settings *s = &sn->s;
    double hue = s->hue;
    double sat = s->sat;
    ambience_vertical_gradient(c, (struct ambience_rgba){9, 17, 29, 255}, (struct ambience_rgba){23, 38, 58, 255});
    int ground = (int)((double)c->h * 0.80);
    int moon_x = (int)((double)c->w * (0.16 + (ambience_canvas_hash(c, 401) * 0.18)));
    int moon_y = (int)((double)c->h * (0.14 + (ambience_canvas_hash(c, 402) * 0.08)));
    double moon_r = ambience_dmax(4, (double)ambience_imin(c->w, c->h) * 0.065);
    for (int y = 0; y < ground; y++) {
        for (int x = 0; x < c->w; x++) {
            double d = musl_hypot((double)(x - moon_x), (double)(y - moon_y));
            if (d <= moon_r * 2.6) {
                ambience_paint_px_alpha(c, x, y, (struct ambience_rgba){225, 234, 255, 255},
                                        0.18 * (1 - (d / (moon_r * 2.6))));
            }
        }
    }
    for (int y = ground; y < c->h; y++) {
        double t = (double)(y - ground) / ambience_dmax(1, (double)(c->h - ground));
        ambience_fill_rect(c, 0, y, c->w, 1, ambience_hsl(hue - 8, sat * 0.55, 0.10 + (0.22 * t)));
    }
    for (int i = 0; i < 13; i++) {
        int center = (int)((((double)i + 0.5) * (double)c->w / 13) + ((ambience_canvas_hash(c, 500 + i) - 0.5) * 6));
        int crown_h = 7 + (int)(ambience_canvas_hash(c, 560 + i) * 10);
        int max_half = 2 + (int)(ambience_canvas_hash(c, 590 + i) * 4);
        struct ambience_rgba col = ambience_hsl(hue - 26, sat * 0.6, 0.18 + (ambience_canvas_hash(c, 620 + i) * 0.08));
        for (int row = 0; row < crown_h; row++) {
            int width = ambience_imax(1, max_half - (row / 2));
            ambience_fill_rect(c, center - width, ground - crown_h + row, (width * 2) + 1, 1, col);
        }
        int trunk_h = 1 + (int)floor(ambience_canvas_hash(c, 530 + i) * 2);
        for (int row = 0; row < trunk_h; row++) {
            ambience_paint_px(c, center, ground + row - trunk_h, col);
        }
    }
    int layers = ambience_imax(1, (int)round(s->layers));
    double density = snow_density(sn);
    double gust_push = ambience_proc_value(&sn->p, snow_gust_push, 0);
    for (int layer = 0; layer < layers; layer++) {
        double ratio = layers > 1 ? (double)layer / (double)(layers - 1) : 1.0;
        int count = ambience_imax(8, (int)round((double)c->w * density * (0.35 + (ratio * 0.8))));
        double base_speed = s->speed * (0.4 + (ratio * 0.85));
        double drift = (s->drift * (0.35 + (ratio * 0.65))) + (gust_push * 0.035 * (0.5 + (ratio * 0.65)));
        int size = ambience_imax(1, (int)round(s->size + ratio));
        double fall_span = ambience_dmax(1, (double)(ground - 2));
        double light = ambience_clamp01(s->lmin + ((s->lmax - s->lmin) * (0.35 + (0.55 * (0.3 + (ratio * 0.7))))));
        double alpha = ambience_clamp01(0.35 + (0.55 * (0.25 + (ratio * 0.75))));
        for (int i = 0; i < count; i++) {
            int idx = (layer * 1000) + i;
            double base_x = ambience_canvas_hash(c, 1000 + idx) * (double)c->w;
            double base_y = ambience_canvas_hash(c, 2000 + idx) * fall_span;
            double sway = ((ambience_canvas_hash(c, 3000 + idx) * 2) - 1) * s->sway * (1.4 + (ratio * 2.4));
            double fall = base_y + ((double)c->tick * base_speed * (0.75 + (ambience_canvas_hash(c, 4000 + idx) * 0.5)));
            double row = ambience_positive_mod(fall, fall_span);
            double col_x = ambience_positive_mod(
                base_x + ((double)c->tick * drift) + (musl_sin(((double)c->tick * 0.035) + ((double)idx * 0.19)) * sway),
                (double)c->w);
            double local_hue = hue + (((ambience_canvas_hash(c, 5000 + idx) * 2) - 1) * s->hue_sp);
            ambience_fill_rect_alpha(c, (int)round(col_x), (int)round(row), size, size,
                                     ambience_hsl(local_hue, sat, light), alpha);
        }
    }
}

static const struct ambience_grid *snow_frame(void *self) {
    struct snow *sn = self;
    struct ambience_canvas c = ambience_canvas_over(&sn->p);
    snow_paint(sn, &c);
    return &sn->p.grid;
}

// ---- the calls every effect answers

static const void *snow_get_settings(void *self) {
    struct snow *sn = self;
    return &sn->s;
}

static void snow_configure(void *self, const void *settings) {
    struct snow *sn = self;
    memcpy(&sn->s, settings, sizeof sn->s);
}

static void snow_put(void *self, struct buf *out) {
    struct snow *sn = self;
    ambience_proc_put(&sn->p, snow_lifecycle(self), out);
}





const struct ambience_effect_def ambience_snow = {
    .name = AMBIENCE_S("snow"),
    .knobs = snow_knobs,
    .knob_count = sizeof snow_knobs / sizeof snow_knobs[0],
    .settings_size = sizeof(struct snow_settings),
    .size = sizeof(struct snow),
    .settle = snow_settle,
    .init = snow_init,
    .drop = ambience_proc_drop_self,
    .resize = ambience_proc_resize_self,
    .step = snow_step,
    .frame = snow_frame,
    .trigger = snow_trigger,
    .settings = snow_get_settings,
    .configure = snow_configure,
    .snapshot = snow_put,
    .restore = ambience_proc_get_self,
    .persist = snow_put,
    .restore_persisted = ambience_proc_get_self,
    .entropy = ambience_proc_entropy_self,
    .tick = ambience_proc_tick_self,
    .lifecycle = snow_lifecycle,
    .log = ambience_proc_log_self,
};
