// Autumn leaves: layers of leaves drifting down under a canopy onto the ground, pushed by gusts,
// thinned by lulls and pulled round by swirls, with an intro from a few leaves and an ending that
// settles back to stillness (the Go's sim/autumn_leaves.go and the autumn-leaves parts of
// sim/procedural_renderers.go).
#include <string.h>

#include "ambience_internal.h"

struct autumn_settings {
    double intro_dur, intro_density;
    double ending_dur, ending_linger, ending_density;
    double density, speed, drift, sway, layers, size;
    double hue, hue_sp, sat, lmin, lmax;
    double gust_p, lull_p, swirl_p;
    double gust_dur, gust_mult, lull_dur, lull_mult, swirl_dur, swirl_pull;
};

#define AUTUMN_KNOB(field, ...) AMBIENCE_KNOB(struct autumn_settings, field, #field, __VA_ARGS__)

static const struct ambience_knob autumn_knobs[] = {
    AUTUMN_KNOB(intro_dur, "intro dur", spawn, "introduction", int, 10, 220, 5, 55, "intro",
                "Ticks spent building from a few drifting leaves into the full fall."),
    AUTUMN_KNOB(intro_density, "intro density", spawn, "introduction", float, 0.02, 0.5, 0.02, 0.12, "",
                "Starting fraction of the full leaf field before the fall settles in."),
    AUTUMN_KNOB(ending_dur, "ending dur", end, "ending", int, 10, 220, 5, 60, "ending",
                "Ticks spent tapering the leaf detachments back toward stillness."),
    AUTUMN_KNOB(ending_linger, "ending linger", end, "ending", int, 0, 120, 5, 18, "",
                "Extra quiet ticks for the last airborne leaves to settle out."),
    AUTUMN_KNOB(ending_density, "ending residue", end, "ending", float, 0, 0.4, 0.02, 0.04, "",
                "How much low-level drift remains at the end of the outro."),
    AUTUMN_KNOB(density, "density", lever, "fall", float, 0.05, 0.75, 0.01, 0.24, "",
                "Base number of drifting leaves across the field."),
    AUTUMN_KNOB(speed, "fall speed", lever, "fall", float, 0.1, 1.4, 0.02, 0.44, "",
                "How quickly leaves drop through the scene."),
    AUTUMN_KNOB(drift, "drift", lever, "fall", float, -0.8, 0.8, 0.01, 0.18, "",
                "Baseline sideways carry applied to the leaf field."),
    AUTUMN_KNOB(sway, "flutter", lever, "fall", float, 0.1, 1.8, 0.02, 0.86, "",
                "How much the leaves wobble and flutter on the way down."),
    AUTUMN_KNOB(layers, "layers", lever, "fall", int, 1, 3, 1, 2, "", "Number of leaf depth layers."),
    AUTUMN_KNOB(size, "leaf size", lever, "fall", float, 0.5, 3, 0.1, 1.2, "", "Pixel size of the nearer leaf blocks."),
    AUTUMN_KNOB(hue, "hue", lever, "color", float, 8, 70, 1, 28, "",
                "Base leaf hue. Lower values warm toward red; higher values lean gold."),
    AUTUMN_KNOB(hue_sp, "hue spread", lever, "color", float, 0, 50, 1, 24, "", "Variation in leaf color across the field."),
    AUTUMN_KNOB(sat, "saturation", lever, "color", float, 0.05, 1, 0.01, 0.62, "", "Overall leaf saturation."),
    AUTUMN_KNOB(lmin, "light min", lever, "color", float, 0.1, 0.8, 0.01, 0.38, "",
                "Minimum lightness used for distant leaves and background tones."),
    AUTUMN_KNOB(lmax, "light max", lever, "color", float, 0.2, 0.95, 0.01, 0.78, "",
                "Maximum lightness used for the brightest near leaves."),
    AUTUMN_KNOB(gust_p, "gust", event, "", float, 0, 0.02, 0.0005, 0, "gust",
                "Per-tick chance of a stronger wind push across the leaf field."),
    AUTUMN_KNOB(lull_p, "lull", event, "", float, 0, 0.02, 0.0005, 0, "lull",
                "Per-tick chance of the leaf fall thinning into a quieter stretch."),
    AUTUMN_KNOB(swirl_p, "swirl", event, "", float, 0, 0.02, 0.0005, 0, "swirl",
                "Per-tick chance of a circular eddy tugging leaves into a swirl."),
    AUTUMN_KNOB(gust_dur, "gust dur", event_mod, "gust", int, 10, 200, 5, 48, "",
                "Typical gust duration in ticks (jittered by +/-30%)."),
    AUTUMN_KNOB(gust_mult, "gust x", event_mod, "gust", float, 1.05, 4, 0.05, 1.9, "",
                "How strongly a gust bends the leaf field sideways."),
    AUTUMN_KNOB(lull_dur, "lull dur", event_mod, "lull", int, 10, 220, 5, 72, "", "Duration of the lower-density lull window."),
    AUTUMN_KNOB(lull_mult, "lull x", event_mod, "lull", float, 0.05, 1, 0.05, 0.35, "",
                "Density multiplier applied while lull is active."),
    AUTUMN_KNOB(swirl_dur, "swirl dur", event_mod, "swirl", int, 10, 220, 5, 52, "", "How long the swirl eddy stays active."),
    AUTUMN_KNOB(swirl_pull, "swirl pull", event_mod, "swirl", float, 0.1, 2.5, 0.05, 1.15, "",
                "Strength of the circular pull during a swirl event."),
};

#define AUTUMN_DEF(field) \
    ambience_knob_default(autumn_knobs, sizeof autumn_knobs / sizeof autumn_knobs[0], offsetof(struct autumn_settings, field))
#define AUTUMN_POSITIVE(s, field)       \
    if ((s)->field <= 0) {              \
        (s)->field = AUTUMN_DEF(field); \
    }

// The Go's mergeAutumnLeavesDefaults.
static void autumn_settle(void *settings) {
    struct autumn_settings *s = settings;
    AUTUMN_POSITIVE(s, intro_dur)
    s->intro_density = ambience_clamp01(s->intro_density);
    AUTUMN_POSITIVE(s, ending_dur)
    if (s->ending_linger < 0) {
        s->ending_linger = 0;
    }
    s->ending_density = ambience_clamp01(s->ending_density);
    AUTUMN_POSITIVE(s, density)
    AUTUMN_POSITIVE(s, speed)
    if (s->layers < 1) {
        s->layers = AUTUMN_DEF(layers);
    }
    AUTUMN_POSITIVE(s, size)
    if (s->hue == 0) {
        s->hue = AUTUMN_DEF(hue);
    }
    if (s->hue_sp < 0) {
        s->hue_sp = 0;
    }
    AUTUMN_POSITIVE(s, sat)
    AUTUMN_POSITIVE(s, lmin)
    AUTUMN_POSITIVE(s, lmax)
    if (s->lmax < s->lmin) {
        double t = s->lmin;
        s->lmin = s->lmax;
        s->lmax = t;
    }
    AUTUMN_POSITIVE(s, gust_dur)
    AUTUMN_POSITIVE(s, gust_mult)
    AUTUMN_POSITIVE(s, lull_dur)
    AUTUMN_POSITIVE(s, lull_mult)
    AUTUMN_POSITIVE(s, swirl_dur)
    AUTUMN_POSITIVE(s, swirl_pull)
}

enum autumn_timer { autumn_intro, autumn_ending, autumn_gust, autumn_lull, autumn_swirl };
enum autumn_value { autumn_gust_push, autumn_swirl_spin, autumn_swirl_row, autumn_swirl_col, autumn_intro_total, autumn_ending_total };

struct autumn {
    struct ambience_proc p;
    struct autumn_settings s;
};

static void autumn_init(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings) {
    struct autumn *au = self;
    ambience_proc_init(&au->p, a, w, h, seed);
    memcpy(&au->s, settings, sizeof au->s);
}

static double autumn_sign(struct ambience_rng *rng) {
    return ambience_rng_float(rng) < 0.5 ? -1.0 : 1.0;
}

static void autumn_start_gust(struct autumn *au, const char *verb) {
    struct ambience_proc *p = &au->p;
    p->timers[autumn_gust] = ambience_jitter_int(&p->rng, ambience_proc_int(au->s.gust_dur), 0.3);
    double sign = autumn_sign(&p->rng);
    ambience_proc_set(p, autumn_gust_push, sign * au->s.gust_mult * (0.5 + (ambience_rng_float(&p->rng) * 0.7)));
    ambience_log_add(&p->log, p->tick, STR("gust"), "%s (dur=%d, push=%+.2f)", verb, p->timers[autumn_gust],
                     p->values[autumn_gust_push]);
}

static void autumn_start_lull(struct autumn *au, const char *verb) {
    struct ambience_proc *p = &au->p;
    p->timers[autumn_lull] = ambience_jitter_int(&p->rng, ambience_proc_int(au->s.lull_dur), 0.3);
    ambience_log_add(&p->log, p->tick, STR("lull"), "%s (dur=%d, x%.2f)", verb, p->timers[autumn_lull], au->s.lull_mult);
}

static void autumn_start_swirl(struct autumn *au, const char *verb) {
    struct ambience_proc *p = &au->p;
    p->timers[autumn_swirl] = ambience_jitter_int(&p->rng, ambience_proc_int(au->s.swirl_dur), 0.3);
    double sign = autumn_sign(&p->rng);
    ambience_proc_set(p, autumn_swirl_spin, sign * au->s.swirl_pull * (0.65 + (ambience_rng_float(&p->rng) * 0.45)));
    double row = (double)ambience_imax(8, p->grid.h / 3);
    ambience_proc_set(p, autumn_swirl_row, row + (ambience_rng_float(&p->rng) * (double)ambience_imax(1, p->grid.h / 2)));
    ambience_proc_set(p, autumn_swirl_col, ambience_rng_float(&p->rng) * (double)ambience_imax(1, p->grid.w));
    ambience_log_add(&p->log, p->tick, STR("swirl"), "%s (dur=%d, pull=%+.2f)", verb, p->timers[autumn_swirl],
                     p->values[autumn_swirl_spin]);
}

// Every event stopped, as an intro or ending starts.
static void autumn_calm(struct ambience_proc *p) {
    p->timers[autumn_gust] = 0;
    p->timers[autumn_lull] = 0;
    p->timers[autumn_swirl] = 0;
    ambience_proc_set(p, autumn_gust_push, 0);
    ambience_proc_set(p, autumn_swirl_spin, 0);
}

static bool autumn_trigger(void *self, str name) {
    struct autumn *au = self;
    struct ambience_proc *p = &au->p;
    if (str_eq(name, STR("gust"))) {
        autumn_start_gust(au, "triggered");
    } else if (str_eq(name, STR("lull"))) {
        autumn_start_lull(au, "triggered");
    } else if (str_eq(name, STR("swirl"))) {
        autumn_start_swirl(au, "triggered");
    } else if (str_eq(name, STR("intro"))) {
        autumn_calm(p);
        p->timers[autumn_ending] = 0;
        p->timers[autumn_intro] = ambience_proc_int(au->s.intro_dur);
        ambience_proc_set(p, autumn_intro_total, p->timers[autumn_intro]);
        ambience_log_add(&p->log, p->tick, STR("intro"), "started (dur=%d, density=%.2f)", p->timers[autumn_intro],
                         au->s.intro_density);
    } else if (str_eq(name, STR("ending"))) {
        p->timers[autumn_intro] = 0;
        autumn_calm(p);
        int total = ambience_proc_ending_total(au->s.ending_dur, au->s.ending_linger);
        p->timers[autumn_ending] = total;
        ambience_proc_set(p, autumn_ending_total, total);
        ambience_log_add(&p->log, p->tick, STR("ending"), "started (fade=%d, linger=%d)",
                         ambience_proc_int(au->s.ending_dur), ambience_proc_int(au->s.ending_linger));
    } else {
        return false;
    }
    return true;
}

static void autumn_step(void *self) {
    struct autumn *au = self;
    struct ambience_proc *p = &au->p;
    ambience_proc_advance(p);
    if (p->timers[autumn_gust] <= 0) {
        ambience_proc_set(p, autumn_gust_push, 0);
    }
    if (p->timers[autumn_swirl] <= 0) {
        ambience_proc_set(p, autumn_swirl_spin, 0);
    }
    if (p->timers[autumn_intro] <= 0) {
        ambience_proc_unset(p, autumn_intro_total);
    }
    if (p->timers[autumn_ending] <= 0) {
        ambience_proc_unset(p, autumn_ending_total);
    }
    if (p->timers[autumn_intro] > 0 || p->timers[autumn_ending] > 0) {
        return;
    }
    if (p->timers[autumn_gust] <= 0 && au->s.gust_p > 0 && ambience_rng_float(&p->rng) < au->s.gust_p) {
        autumn_start_gust(au, "started");
    }
    if (p->timers[autumn_lull] <= 0 && au->s.lull_p > 0 && ambience_rng_float(&p->rng) < au->s.lull_p) {
        autumn_start_lull(au, "started");
    }
    if (p->timers[autumn_swirl] <= 0 && au->s.swirl_p > 0 && ambience_rng_float(&p->rng) < au->s.swirl_p) {
        autumn_start_swirl(au, "started");
    }
}

// The outro isn't terminal: when its timer runs out the leaves fall as before.
static enum ambience_lifecycle autumn_lifecycle(void *self) {
    struct autumn *au = self;
    if (au->p.timers[autumn_intro] > 0) {
        return ambience_lifecycle_intro;
    }
    if (au->p.timers[autumn_ending] > 0) {
        return ambience_lifecycle_ending;
    }
    return ambience_lifecycle_running;
}

// ---- painting

static double autumn_density(const struct autumn *au) {
    const struct ambience_proc *p = &au->p;
    const struct autumn_settings *s = &au->s;
    double level = s->density;
    if (p->timers[autumn_gust] > 0) {
        level *= 1.22;
    }
    if (p->timers[autumn_lull] > 0) {
        level *= s->lull_mult;
    }
    if (p->timers[autumn_intro] > 0) {
        int total = (int)round(ambience_proc_value(p, autumn_intro_total, s->intro_dur));
        level *= s->intro_density + ((1 - s->intro_density) * ambience_phase_progress(total, p->timers[autumn_intro]));
    }
    if (p->timers[autumn_ending] > 0) {
        int total = (int)round(ambience_proc_value(p, autumn_ending_total, s->ending_dur + s->ending_linger));
        level *= 1 - ((1 - s->ending_density) * ambience_phase_progress(total, p->timers[autumn_ending]));
    }
    return ambience_dmax(0.015, level);
}

// One layer of leaves, from far (ratio 0) to near (1).
static void autumn_layer(const struct autumn *au, struct ambience_canvas *c, int layer, double ratio, int ground,
                         double density) {
    const struct ambience_proc *p = &au->p;
    const struct autumn_settings *s = &au->s;
    double tick = (double)c->tick;
    double fall = ambience_dmax(1, (double)(ground - 2));
    int count = ambience_imax(6, (int)round((double)c->w * density * (0.28 + (ratio * 0.62))));
    double base_speed = s->speed * (0.34 + (ratio * 0.72));
    double drift = (s->drift * (0.45 + (ratio * 0.65))) +
                   (ambience_proc_value(p, autumn_gust_push, 0) * 0.04 * (0.5 + (ratio * 0.7)));
    int size = ambience_imax(1, (int)round(s->size + (ratio * 0.8)));
    bool swirl = p->timers[autumn_swirl] > 0;
    for (int i = 0; i < count; i++) {
        int idx = (layer * 1000) + i;
        double base_x = ambience_canvas_hash(c, 7000 + idx) * (double)c->w;
        double base_y = ambience_canvas_hash(c, 8000 + idx) * fall;
        double flutter = ((ambience_canvas_hash(c, 9000 + idx) * 2) - 1) * s->sway * (2.4 + (ratio * 2.8));
        double row = ambience_positive_mod(
            base_y + (tick * base_speed * (0.7 + (ambience_canvas_hash(c, 10000 + idx) * 0.55))), fall);
        double col = ambience_positive_mod(
            base_x + (tick * drift) + (musl_sin((tick * 0.04) + ((double)idx * 0.23)) * flutter), (double)c->w);
        if (swirl) {
            double sr = ambience_proc_value(p, autumn_swirl_row, (double)c->h * 0.55);
            double sc = ambience_proc_value(p, autumn_swirl_col, (double)c->w * 0.5);
            double angle = musl_atan2(row - sr, col - sc) + (ambience_proc_value(p, autumn_swirl_spin, 0) * 0.015);
            double radius = musl_hypot(col - sc, row - sr);
            col = ambience_positive_mod(sc + (musl_cos(angle) * radius), (double)c->w);
            row = ambience_dmax(0, ambience_dmin((double)(ground - 2), sr + (musl_sin(angle) * radius * 0.94)));
        }
        double hue = s->hue + (((ambience_canvas_hash(c, 11000 + idx) * 2) - 1) * s->hue_sp);
        double light = ambience_clamp01(s->lmin + ((s->lmax - s->lmin) * (0.3 + (ambience_canvas_hash(c, 12000 + idx) * 0.7))));
        double alpha = ambience_clamp01(0.4 + (ratio * 0.45));
        int x = (int)round(col);
        int y = (int)round(row);
        ambience_fill_rect_alpha(c, x, y, size, 1, ambience_hsl(hue, s->sat, light), alpha);
        if ((idx + c->tick) % 3 == 0) {
            int offset = ambience_canvas_hash(c, 13000 + idx) >= 0.5 ? 1 : 0;
            struct ambience_rgba accent = ambience_hsl(hue + 12, s->sat * 0.85, light * 1.08);
            ambience_fill_rect_alpha(c, x + offset, y, 1, 1, accent, alpha * 0.8);
        }
    }
}

static void autumn_paint(const struct autumn *au, struct ambience_canvas *c) {
    ambience_vertical_gradient(c, (struct ambience_rgba){32, 23, 15, 255}, (struct ambience_rgba){124, 96, 66, 255});
    int ground = (int)((double)c->h * 0.82);
    for (int y = ground; y < c->h; y++) {
        double ratio = (double)(y - ground) / ambience_dmax(1, (double)(c->h - ground));
        ambience_fill_rect(c, 0, y, c->w, 1, ambience_hsl(38, 0.35, 0.1 + (ratio * 0.16)));
    }
    for (int x = 0; x < c->w; x++) {
        int depth = 4 + (int)floor(ambience_canvas_hash(c, 6100 + x) * 6);
        struct ambience_rgba shade = ambience_hsl(24 + (ambience_canvas_hash(c, 6200 + x) * 18), 0.45,
                                                  0.14 + (ambience_canvas_hash(c, 6300 + x) * 0.08));
        ambience_fill_rect_alpha(c, x, 0, 1, depth, shade, 0.75);
    }
    double density = autumn_density(au);
    int layers = ambience_imax(1, (int)round(au->s.layers));
    for (int layer = 0; layer < layers; layer++) {
        double ratio = layers > 1 ? (double)layer / (double)(layers - 1) : 1.0;
        autumn_layer(au, c, layer, ratio, ground, density);
    }
}

static const struct ambience_grid *autumn_frame(void *self) {
    struct autumn *au = self;
    struct ambience_canvas c = ambience_canvas_over(&au->p);
    autumn_paint(au, &c);
    return &au->p.grid;
}

// ---- the calls every effect answers

static const void *autumn_get_settings(void *self) {
    struct autumn *au = self;
    return &au->s;
}

static void autumn_configure(void *self, const void *settings) {
    struct autumn *au = self;
    memcpy(&au->s, settings, sizeof au->s);
}

static void autumn_put(void *self, struct buf *out) {
    struct autumn *au = self;
    ambience_proc_put(&au->p, autumn_lifecycle(self), out);
}

const struct ambience_effect_def ambience_autumn_leaves = {
    .name = AMBIENCE_S("autumn-leaves"),
    .knobs = autumn_knobs,
    .knob_count = sizeof autumn_knobs / sizeof autumn_knobs[0],
    .settings_size = sizeof(struct autumn_settings),
    .size = sizeof(struct autumn),
    .settle = autumn_settle,
    .init = autumn_init,
    .drop = ambience_proc_drop_self,
    .resize = ambience_proc_resize_self,
    .step = autumn_step,
    .frame = autumn_frame,
    .trigger = autumn_trigger,
    .settings = autumn_get_settings,
    .configure = autumn_configure,
    .snapshot = autumn_put,
    .restore = ambience_proc_get_self,
    .persist = autumn_put,
    .restore_persisted = ambience_proc_get_self,
    .entropy = ambience_proc_entropy_self,
    .tick = ambience_proc_tick_self,
    .lifecycle = autumn_lifecycle,
    .log = ambience_proc_log_self,
};
