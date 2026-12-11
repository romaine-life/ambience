// Wheat field: layers of wheat under a dusk sky and a low sun, leaning in waves that travel across
// the field, with gusts that push it harder and calms that still it, an intro that spreads the
// motion through it and an ending that damps it (the Go's sim/wheat_field.go and the wheat-field
// parts of sim/procedural_renderers.go).
#include <string.h>

#include "ambience_internal.h"

struct wheat_settings {
    double intro_dur, intro_breeze;
    double ending_dur, ending_linger, ending_sway;
    double density, speed, drift, sway, wave_freq, field_top, stalk_h, layers;
    double hue, hue_sp, sat, lmin, lmax;
    double gust_p, calm_p;
    double gust_dur, gust_mult, calm_dur, calm_mult;
};

#define WHEAT_KNOB(field, ...) AMBIENCE_KNOB(struct wheat_settings, field, #field, __VA_ARGS__)

static const struct ambience_knob wheat_knobs[] = {
    WHEAT_KNOB(intro_dur, "intro dur", spawn, "introduction", int, 10, 240, 5, 60, "intro",
               "Ticks spent spreading motion through the field from near-stillness into full waves."),
    WHEAT_KNOB(intro_breeze, "intro breeze", spawn, "introduction", float, 0.08, 0.5, 0.02, 0.16, "",
               "Starting fraction of the full sway before the waves finish arriving."),
    WHEAT_KNOB(ending_dur, "ending dur", end, "ending", int, 10, 240, 5, 70, "ending", "Ticks spent damping the field back toward calm."),
    WHEAT_KNOB(ending_linger, "ending linger", end, "ending", int, 0, 140, 5, 20, "",
               "Extra quiet ticks for the last residual motion to settle out."),
    WHEAT_KNOB(ending_sway, "ending sway", end, "ending", float, 0.04, 0.28, 0.02, 0.08, "",
               "Residual sway fraction that remains near the end of the outro."),
    WHEAT_KNOB(density, "density", lever, "field", float, 0.24, 0.92, 0.02, 0.48, "",
               "How densely the field is packed with visible stalk highlights."),
    WHEAT_KNOB(speed, "wave speed", lever, "field", float, 0.02, 0.4, 0.01, 0.12, "",
               "How quickly the broad waves travel through the field."),
    WHEAT_KNOB(drift, "drift", lever, "field", float, -0.5, 0.5, 0.01, 0.16, "",
               "Preferred direction of the wave travel. Positive values push right."),
    WHEAT_KNOB(sway, "sway", lever, "field", float, 0.25, 1.35, 0.02, 0.68, "", "How far the stalk tips lean and recover."),
    WHEAT_KNOB(wave_freq, "wave freq", lever, "field", float, 0.06, 0.35, 0.01, 0.18, "",
               "Horizontal frequency of the passing field waves."),
    WHEAT_KNOB(field_top, "field top", lever, "field", float, 0.54, 0.74, 0.01, 0.62, "",
               "Where the top of the wheat band sits in the frame."),
    WHEAT_KNOB(stalk_h, "stalk height", lever, "field", float, 8, 28, 1, 18, "",
               "Apparent height of the stalks rising above the field base."),
    WHEAT_KNOB(layers, "layers", lever, "field", int, 1, 4, 1, 3, "", "Number of depth layers used to build the field."),
    WHEAT_KNOB(hue, "hue", lever, "color", float, 38, 66, 1, 46, "",
               "Base wheat hue. Lower values warm toward amber; higher values lean green-gold."),
    WHEAT_KNOB(hue_sp, "hue spread", lever, "color", float, 0, 32, 1, 18, "", "Variation across stalk highlights and shadow bands."),
    WHEAT_KNOB(sat, "saturation", lever, "color", float, 0.32, 0.95, 0.01, 0.64, "", "Overall color saturation of the field."),
    WHEAT_KNOB(lmin, "light min", lever, "color", float, 0.18, 0.55, 0.01, 0.30, "", "Minimum lightness used for deeper shadowed wheat."),
    WHEAT_KNOB(lmax, "light max", lever, "color", float, 0.55, 0.92, 0.01, 0.76, "", "Maximum lightness used for sunstruck stalk tips."),
    WHEAT_KNOB(gust_p, "gust", event, "", float, 0, 0.02, 0.0005, 0, "gust", "Per-tick chance of a stronger wind wave crossing the field."),
    WHEAT_KNOB(calm_p, "calm", event, "", float, 0, 0.02, 0.0005, 0, "calm",
               "Per-tick chance of the field settling into a quieter, lighter sway."),
    WHEAT_KNOB(gust_dur, "gust dur", event_mod, "gust", int, 10, 220, 5, 50, "", "Typical duration of a stronger wind pulse."),
    WHEAT_KNOB(gust_mult, "gust x", event_mod, "gust", float, 1.05, 4, 0.05, 1.85, "", "Sway multiplier applied during a gust."),
    WHEAT_KNOB(calm_dur, "calm dur", event_mod, "calm", int, 10, 220, 5, 72, "", "Duration of the quieter low-amplitude window."),
    WHEAT_KNOB(calm_mult, "calm x", event_mod, "calm", float, 0.05, 1, 0.05, 0.4, "", "Sway multiplier applied while calm is active."),
};

#define WHEAT_DEF(field) \
    ambience_knob_default(wheat_knobs, sizeof wheat_knobs / sizeof wheat_knobs[0], offsetof(struct wheat_settings, field))
#define WHEAT_POSITIVE(s, field)       \
    if ((s)->field <= 0) {             \
        (s)->field = WHEAT_DEF(field); \
    }

// The Go's mergeWheatFieldDefaults.
static void wheat_settle(void *settings) {
    struct wheat_settings *s = settings;
    WHEAT_POSITIVE(s, intro_dur)
    s->intro_breeze = ambience_clamp01(s->intro_breeze);
    WHEAT_POSITIVE(s, ending_dur)
    if (s->ending_linger < 0) {
        s->ending_linger = 0;
    }
    s->ending_sway = ambience_clamp01(s->ending_sway);
    WHEAT_POSITIVE(s, density)
    WHEAT_POSITIVE(s, speed)
    WHEAT_POSITIVE(s, sway)
    WHEAT_POSITIVE(s, wave_freq)
    WHEAT_POSITIVE(s, field_top)
    WHEAT_POSITIVE(s, stalk_h)
    if (s->layers < 1) {
        s->layers = WHEAT_DEF(layers);
    }
    if (s->hue == 0) {
        s->hue = WHEAT_DEF(hue);
    }
    if (s->hue_sp < 0) {
        s->hue_sp = 0;
    }
    WHEAT_POSITIVE(s, sat)
    WHEAT_POSITIVE(s, lmin)
    WHEAT_POSITIVE(s, lmax)
    if (s->lmax < s->lmin) {
        double t = s->lmin;
        s->lmin = s->lmax;
        s->lmax = t;
    }
    WHEAT_POSITIVE(s, gust_dur)
    WHEAT_POSITIVE(s, gust_mult)
    WHEAT_POSITIVE(s, calm_dur)
    WHEAT_POSITIVE(s, calm_mult)
}

enum wheat_timer { wheat_intro, wheat_ending, wheat_gust, wheat_calm };
enum wheat_value { wheat_gust_push, wheat_intro_total, wheat_ending_total };

struct wheat {
    struct ambience_proc p;
    struct wheat_settings s;
};

static void wheat_init(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings) {
    struct wheat *f = self;
    ambience_proc_init(&f->p, a, w, h, seed);
    memcpy(&f->s, settings, sizeof f->s);
}

// A gust leans right two times in three.
static void wheat_start_gust(struct wheat *f, const char *verb) {
    struct ambience_proc *p = &f->p;
    p->timers[wheat_gust] = ambience_jitter_int(&p->rng, ambience_proc_int(f->s.gust_dur), 0.3);
    double sign = ambience_rng_float(&p->rng) < 0.35 ? -1.0 : 1.0;
    double push = sign * f->s.gust_mult * (0.55 + (ambience_rng_float(&p->rng) * 0.55));
    ambience_proc_set(p, wheat_gust_push, push);
    ambience_log_add(&p->log, p->tick, STR("gust"), "%s (dur=%d, push=%+.2f)", verb, p->timers[wheat_gust], push);
}

static void wheat_start_calm(struct wheat *f, const char *verb) {
    struct ambience_proc *p = &f->p;
    p->timers[wheat_calm] = ambience_jitter_int(&p->rng, ambience_proc_int(f->s.calm_dur), 0.3);
    ambience_log_add(&p->log, p->tick, STR("calm"), "%s (dur=%d, x%.2f)", verb, p->timers[wheat_calm], f->s.calm_mult);
}

static bool wheat_trigger(void *self, str name) {
    struct wheat *f = self;
    struct ambience_proc *p = &f->p;
    if (str_eq(name, STR("gust"))) {
        wheat_start_gust(f, "triggered");
    } else if (str_eq(name, STR("calm"))) {
        wheat_start_calm(f, "triggered");
    } else if (str_eq(name, STR("intro"))) {
        p->timers[wheat_gust] = 0;
        p->timers[wheat_calm] = 0;
        p->timers[wheat_ending] = 0;
        ambience_proc_set(p, wheat_gust_push, 0);
        p->timers[wheat_intro] = ambience_proc_int(f->s.intro_dur);
        ambience_proc_set(p, wheat_intro_total, p->timers[wheat_intro]);
        ambience_log_add(&p->log, p->tick, STR("intro"), "started (dur=%d, breeze=%.2f)", p->timers[wheat_intro], f->s.intro_breeze);
    } else if (str_eq(name, STR("ending"))) {
        p->timers[wheat_intro] = 0;
        p->timers[wheat_gust] = 0;
        p->timers[wheat_calm] = 0;
        ambience_proc_set(p, wheat_gust_push, 0);
        int total = ambience_proc_ending_total(f->s.ending_dur, f->s.ending_linger);
        p->timers[wheat_ending] = total;
        ambience_proc_set(p, wheat_ending_total, total);
        ambience_log_add(&p->log, p->tick, STR("ending"), "started (fade=%d, linger=%d)", ambience_proc_int(f->s.ending_dur),
                         ambience_proc_int(f->s.ending_linger));
    } else {
        return false;
    }
    return true;
}

static void wheat_step(void *self) {
    struct wheat *f = self;
    struct ambience_proc *p = &f->p;
    const struct wheat_settings *s = &f->s;
    ambience_proc_advance(p);
    if (p->timers[wheat_gust] <= 0) {
        ambience_proc_set(p, wheat_gust_push, 0);
    }
    if (p->timers[wheat_intro] <= 0) {
        ambience_proc_unset(p, wheat_intro_total);
    }
    if (p->timers[wheat_ending] <= 0) {
        ambience_proc_unset(p, wheat_ending_total);
    }
    if (p->timers[wheat_intro] > 0 || p->timers[wheat_ending] > 0) {
        return;
    }
    if (p->timers[wheat_gust] <= 0 && s->gust_p > 0 && ambience_rng_float(&p->rng) < s->gust_p) {
        wheat_start_gust(f, "started");
    }
    if (p->timers[wheat_calm] <= 0 && s->calm_p > 0 && ambience_rng_float(&p->rng) < s->calm_p) {
        wheat_start_calm(f, "started");
    }
}

static enum ambience_lifecycle wheat_lifecycle(void *self) {
    struct wheat *f = self;
    if (f->p.timers[wheat_intro] > 0) {
        return ambience_lifecycle_intro;
    }
    if (f->p.timers[wheat_ending] > 0) {
        return ambience_lifecycle_ending;
    }
    return ambience_lifecycle_running;
}

// ---- painting

// How far the wheat sways: a gust raises it, a calm lowers it, and the intro and ending scale it.
static double wheat_motion(const struct wheat *f) {
    const struct ambience_proc *p = &f->p;
    const struct wheat_settings *s = &f->s;
    double level = s->sway;
    if (p->timers[wheat_gust] > 0) {
        level *= 1 + (fabs(ambience_proc_value(p, wheat_gust_push, s->gust_mult)) * 0.35);
    }
    if (p->timers[wheat_calm] > 0) {
        level *= s->calm_mult;
    }
    if (p->timers[wheat_intro] > 0) {
        int total = (int)round(ambience_proc_value(p, wheat_intro_total, s->intro_dur));
        level *= s->intro_breeze + ((1 - s->intro_breeze) * ambience_phase_progress(total, p->timers[wheat_intro]));
    }
    if (p->timers[wheat_ending] > 0) {
        int total = (int)round(ambience_proc_value(p, wheat_ending_total, s->ending_dur + s->ending_linger));
        level *= 1 - ((1 - s->ending_sway) * ambience_phase_progress(total, p->timers[wheat_ending]));
    }
    return ambience_dmax(0.05, level);
}

// The sky, the sun's glow, the hills and the field's ground.
static void wheat_backdrop(const struct wheat *f, struct ambience_canvas *c, int field_base) {
    (void)f;
    struct ambience_rgba night = {22, 33, 63, 255};
    struct ambience_rgba dusk = {85, 103, 133, 255};
    struct ambience_rgba glow = {210, 173, 102, 255};
    for (int y = 0; y < c->h; y++) {
        double t = (double)y / ambience_dmax(1, (double)(c->h - 1));
        ambience_fill_rect(c, 0, y, c->w, 1, t < 0.56 ? ambience_mix(night, dusk, t / 0.56) : ambience_mix(dusk, glow, (t - 0.56) / 0.44));
    }
    int sun_x = (int)((double)c->w * (0.16 + (ambience_canvas_hash(c, 21000) * 0.18)));
    int sun_y = (int)((double)c->h * (0.2 + (ambience_canvas_hash(c, 21001) * 0.06)));
    double reach = (double)ambience_imin(c->w, c->h) * 0.18;
    struct ambience_rgba sun = {255, 228, 153, 255};
    for (int y = 0; y < field_base; y++) {
        for (int x = 0; x < c->w; x++) {
            double d = musl_hypot((double)(x - sun_x), (double)(y - sun_y));
            ambience_paint_px_alpha(c, x, y, sun, ambience_clamp01(0.16 * (1 - (d / reach))));
        }
    }
    struct ambience_rgba hills = ambience_hsl(38, 0.18, 0.30);
    for (int x = 0; x < c->w; x++) {
        int k = x % 8;
        int hill = (int)((double)c->h * 0.56) - (int)(ambience_canvas_hash(c, 21100 + k) * 5) -
                   (int)((0.5 + (0.5 * musl_sin(((double)x * 0.045) + (ambience_canvas_hash(c, 21200 + k) * 3)))) * 5);
        ambience_fill_rect(c, x, hill, 1, c->h - hill, hills);
    }
    for (int y = field_base; y < c->h; y++) {
        double t = (double)(y - field_base) / ambience_dmax(1, (double)(c->h - field_base));
        ambience_fill_rect(c, 0, y, c->w, 1, ambience_mix((struct ambience_rgba){178, 141, 69, 255}, (struct ambience_rgba){142, 110, 50, 255}, t));
    }
}

static void wheat_paint(const struct wheat *f, struct ambience_canvas *c) {
    const struct wheat_settings *s = &f->s;
    int field_base = (int)floor((double)c->h * s->field_top);
    wheat_backdrop(f, c, field_base);
    double motion = wheat_motion(f);
    double density = ambience_dmax(0.08, s->density);
    int layers = ambience_imax(1, (int)round(s->layers));
    double gust_push = ambience_proc_value(&f->p, wheat_gust_push, 0);
    double t = (double)c->tick;
    for (int layer = 0; layer < layers; layer++) {
        double ratio = layers > 1 ? (double)layer / (double)(layers - 1) : 1.0;
        double amp = motion * (2.4 + (ratio * 4.8));
        double speed = s->speed * (0.4 + (ratio * 0.65));
        double drift = (s->drift * (0.25 + (ratio * 0.75))) + (gust_push * 0.04 * (0.5 + (ratio * 0.5)));
        double top_base = (double)field_base - (s->stalk_h * (0.28 + (ratio * 0.46)));
        double tip_chance = ambience_clamp01(density * (0.4 + (ratio * 0.22)));
        int depth = ambience_imax(6, (int)round(s->stalk_h * (0.48 + (ratio * 0.42))));
        double light = ambience_clamp01(s->lmin + ((s->lmax - s->lmin) * (0.18 + (ratio * 0.6))));
        double alpha = ambience_clamp01(0.34 + (ratio * 0.24));
        for (int x = 0; x < c->w;) {
            int width = ambience_imax(1, ambience_imin(4, (int)round(1 + (ambience_canvas_hash(c, 21700 + (layer * 4000) + x) * (1.2 + (ratio * 2.4))))));
            int sample_x = ambience_imin(c->w - 1, x + (width / 2));
            int idx = (layer * 2000) + sample_x;
            double sx = (double)sample_x;
            double wave = musl_sin((sx * s->wave_freq * (0.85 + (ratio * 0.25))) + (t * speed) + ((double)layer * 1.7));
            double sub = musl_sin((sx * s->wave_freq * 0.42) - (t * speed * 0.62) + ((double)layer * 2.3));
            double lean = (wave * amp) + (sub * amp * 0.32) + (musl_sin((t * 0.012) + (sx * 0.05)) * drift * 3.2);
            int top = ambience_imax(0, ambience_imin(c->h - 2, (int)round(top_base + lean + (ambience_canvas_hash(c, 21300 + idx) * 2))));
            double hue = s->hue + (((ambience_canvas_hash(c, 21400 + idx) * 2) - 1) * s->hue_sp);
            ambience_fill_rect_alpha(c, x, top, width, depth, ambience_hsl(hue, s->sat, light), alpha);
            ambience_fill_rect_alpha(c, x, top, width, ambience_imax(1, (int)round((double)depth * 0.28)),
                                     ambience_hsl(hue, s->sat * 0.72, light * 0.76), alpha * 0.55);
            if (ambience_canvas_hash(c, 21500 + idx) < tip_chance) {
                int tip_h = 1 + (int)(ambience_canvas_hash(c, 21600 + idx) * (1 + (ratio * 3)));
                int tip_x = ambience_imax(0, ambience_imin(c->w - 1, (int)round((double)x + ((double)width * 0.5) + (lean * 0.18))));
                ambience_fill_rect_alpha(c, tip_x, top - tip_h + 1, 1, tip_h, ambience_hsl(hue + 4, s->sat * 0.82, light * 1.08), alpha * 0.9);
            }
            x += width;
        }
    }
}

static const struct ambience_grid *wheat_frame(void *self) {
    struct wheat *f = self;
    struct ambience_canvas c = ambience_canvas_over(&f->p);
    if (c.w > 0 && c.h > 0) {
        wheat_paint(f, &c);
    }
    return &f->p.grid;
}

// ---- the calls every effect answers

static const void *wheat_get_settings(void *self) {
    struct wheat *f = self;
    return &f->s;
}

static void wheat_configure(void *self, const void *settings) {
    struct wheat *f = self;
    memcpy(&f->s, settings, sizeof f->s);
}

static void wheat_put(void *self, struct buf *out) {
    struct wheat *f = self;
    ambience_proc_put(&f->p, wheat_lifecycle(self), out);
}

const struct ambience_effect_def ambience_wheat_field = {
    .name = AMBIENCE_S("wheat-field"),
    .knobs = wheat_knobs,
    .knob_count = sizeof wheat_knobs / sizeof wheat_knobs[0],
    .settings_size = sizeof(struct wheat_settings),
    .size = sizeof(struct wheat),
    .settle = wheat_settle,
    .init = wheat_init,
    .drop = ambience_proc_drop_self,
    .resize = ambience_proc_resize_self,
    .step = wheat_step,
    .frame = wheat_frame,
    .trigger = wheat_trigger,
    .settings = wheat_get_settings,
    .configure = wheat_configure,
    .snapshot = wheat_put,
    .restore = ambience_proc_get_self,
    .persist = wheat_put,
    .restore_persisted = ambience_proc_get_self,
    .entropy = ambience_proc_entropy_self,
    .tick = ambience_proc_tick_self,
    .lifecycle = wheat_lifecycle,
    .log = ambience_proc_log_self,
};
