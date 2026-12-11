// Campfire: a flame over logs and coals on dark ground, its warm light around it and embers rising,
// with crackles and lulls, an intro that catches from a small glow and an ending that dies back
// to embers (the Go's sim/campfire.go and the campfire parts of sim/procedural_renderers.go).
#include <string.h>

#include "ambience_internal.h"

struct campfire_settings {
    double intro_dur, intro_glow;
    double ending_dur, ending_linger, ending_glow;
    double flame_height, flame_width, flame_speed, flicker, ember_rate, ember_speed, glow;
    double hue, hue_sp, sat, lmin, lmax;
    double crackle_p, lull_p;
    double crackle_dur, crackle_mult, lull_dur, lull_mult;
};

#define CAMPFIRE_KNOB(field, ...) AMBIENCE_KNOB(struct campfire_settings, field, #field, __VA_ARGS__)

static const struct ambience_knob campfire_knobs[] = {
    CAMPFIRE_KNOB(intro_dur, "intro dur", spawn, "introduction", int, 10, 180, 5, 45, "intro",
                  "Ticks spent catching from a small glow into a stable flame."),
    CAMPFIRE_KNOB(intro_glow, "intro glow", spawn, "introduction", float, 0.05, 0.5, 0.01, 0.14, "",
                  "Starting fraction of the final campfire intensity before the flame catches fully."),
    CAMPFIRE_KNOB(ending_dur, "ending dur", end, "ending", int, 10, 220, 5, 60, "ending",
                  "Ticks spent collapsing the flame down toward ember glow."),
    CAMPFIRE_KNOB(ending_linger, "ending linger", end, "ending", int, 0, 160, 5, 24, "",
                  "Extra ember time after the flame has mostly died back."),
    CAMPFIRE_KNOB(ending_glow, "ending glow", end, "ending", float, 0.02, 0.35, 0.01, 0.08, "",
                  "Residual flame and ember intensity near the end of the outro."),
    CAMPFIRE_KNOB(flame_height, "flame height", lever, "flame", float, 6, 24, 0.5, 14, "",
                  "Overall flame height above the logs."),
    CAMPFIRE_KNOB(flame_width, "flame width", lever, "flame", float, 4, 18, 0.5, 10, "",
                  "Width of the flame body and ember bed."),
    CAMPFIRE_KNOB(flame_speed, "flame speed", lever, "flame", float, 0.04, 0.3, 0.01, 0.12, "",
                  "How quickly the flame shape flickers and rolls."),
    CAMPFIRE_KNOB(flicker, "flicker", lever, "flame", float, 0.1, 1.4, 0.02, 0.72, "",
                  "Side-to-side and height variation inside the flame body."),
    CAMPFIRE_KNOB(ember_rate, "ember rate", lever, "embers", float, 0.05, 0.7, 0.01, 0.26, "",
                  "How many embers rise from the fire during the steady state."),
    CAMPFIRE_KNOB(ember_speed, "ember speed", lever, "embers", float, 0.1, 1.4, 0.02, 0.62, "",
                  "How quickly embers travel upward and fade."),
    CAMPFIRE_KNOB(glow, "glow", lever, "embers", float, 0.05, 0.9, 0.01, 0.54, "",
                  "Strength of the warm localized light cast around the campfire."),
    CAMPFIRE_KNOB(hue, "hue", lever, "color", float, 8, 50, 1, 24, "",
                  "Base flame hue. Lower values lean redder; higher values lean more yellow-orange."),
    CAMPFIRE_KNOB(hue_sp, "hue spread", lever, "color", float, 0, 28, 1, 18, "",
                  "Variation between coal reds, orange mids, and bright flame tips."),
    CAMPFIRE_KNOB(sat, "saturation", lever, "color", float, 0.2, 1, 0.01, 0.82, "",
                  "Overall color saturation of the fire and ember tones."),
    CAMPFIRE_KNOB(lmin, "light min", lever, "color", float, 0.1, 0.7, 0.01, 0.32, "",
                  "Minimum lightness used for darker coals, logs, and outer flame edges."),
    CAMPFIRE_KNOB(lmax, "light max", lever, "color", float, 0.4, 1, 0.01, 0.94, "",
                  "Maximum lightness used for the hottest flame cores and bright embers."),
    CAMPFIRE_KNOB(crackle_p, "crackle", event, "", float, 0, 0.02, 0.0005, 0, "crackle",
                  "Per-tick chance of a brighter crackle that throws extra embers."),
    CAMPFIRE_KNOB(lull_p, "lull", event, "", float, 0, 0.02, 0.0005, 0, "lull",
                  "Per-tick chance of the flame briefly settling into a lower, calmer burn."),
    CAMPFIRE_KNOB(crackle_dur, "crackle dur", event_mod, "crackle", int, 8, 160, 4, 36, "",
                  "Duration of the brighter crackling burst."),
    CAMPFIRE_KNOB(crackle_mult, "crackle x", event_mod, "crackle", float, 1.05, 3, 0.05, 1.85, "",
                  "Intensity multiplier applied while a crackle burst is active."),
    CAMPFIRE_KNOB(lull_dur, "lull dur", event_mod, "lull", int, 10, 220, 5, 68, "",
                  "Duration of the quieter lower-flame window."),
    CAMPFIRE_KNOB(lull_mult, "lull x", event_mod, "lull", float, 0.1, 1, 0.05, 0.55, "",
                  "Flame intensity multiplier applied while lull is active."),
};

#define CAMPFIRE_DEF(field) \
    ambience_knob_default(campfire_knobs, sizeof campfire_knobs / sizeof campfire_knobs[0], offsetof(struct campfire_settings, field))
#define CAMPFIRE_POSITIVE(s, field)       \
    if ((s)->field <= 0) {                \
        (s)->field = CAMPFIRE_DEF(field); \
    }

// The Go's mergeCampfireDefaults.
static void campfire_settle(void *settings) {
    struct campfire_settings *s = settings;
    CAMPFIRE_POSITIVE(s, intro_dur)
    s->intro_glow = ambience_clamp01(s->intro_glow);
    CAMPFIRE_POSITIVE(s, ending_dur)
    if (s->ending_linger < 0) {
        s->ending_linger = 0;
    }
    s->ending_glow = ambience_clamp01(s->ending_glow);
    CAMPFIRE_POSITIVE(s, flame_height)
    CAMPFIRE_POSITIVE(s, flame_width)
    CAMPFIRE_POSITIVE(s, flame_speed)
    CAMPFIRE_POSITIVE(s, flicker)
    CAMPFIRE_POSITIVE(s, ember_rate)
    CAMPFIRE_POSITIVE(s, ember_speed)
    CAMPFIRE_POSITIVE(s, glow)
    if (s->hue == 0) {
        s->hue = CAMPFIRE_DEF(hue);
    }
    if (s->hue_sp < 0) {
        s->hue_sp = 0;
    }
    CAMPFIRE_POSITIVE(s, sat)
    CAMPFIRE_POSITIVE(s, lmin)
    CAMPFIRE_POSITIVE(s, lmax)
    if (s->lmax < s->lmin) {
        double t = s->lmin;
        s->lmin = s->lmax;
        s->lmax = t;
    }
    CAMPFIRE_POSITIVE(s, crackle_dur)
    CAMPFIRE_POSITIVE(s, crackle_mult)
    CAMPFIRE_POSITIVE(s, lull_dur)
    CAMPFIRE_POSITIVE(s, lull_mult)
}

enum campfire_timer { campfire_intro, campfire_ending, campfire_crackle, campfire_lull };
enum campfire_value { campfire_crackle_gain, campfire_intro_total, campfire_ending_total };

struct campfire {
    struct ambience_proc p;
    struct campfire_settings s;
};

static void campfire_init(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings) {
    struct campfire *cf = self;
    ambience_proc_init(&cf->p, a, w, h, seed);
    memcpy(&cf->s, settings, sizeof cf->s);
}

static void campfire_start_crackle(struct campfire *cf, const char *verb) {
    struct ambience_proc *p = &cf->p;
    p->timers[campfire_crackle] = ambience_jitter_int(&p->rng, ambience_proc_int(cf->s.crackle_dur), 0.3);
    ambience_proc_set(p, campfire_crackle_gain, cf->s.crackle_mult * (0.75 + (ambience_rng_float(&p->rng) * 0.50)));
    ambience_log_add(&p->log, p->tick, STR("crackle"), "%s (dur=%d, x%.2f)", verb, p->timers[campfire_crackle],
                     p->values[campfire_crackle_gain]);
}

static void campfire_start_lull(struct campfire *cf, const char *verb) {
    struct ambience_proc *p = &cf->p;
    p->timers[campfire_lull] = ambience_jitter_int(&p->rng, ambience_proc_int(cf->s.lull_dur), 0.3);
    ambience_log_add(&p->log, p->tick, STR("lull"), "%s (dur=%d, x%.2f)", verb, p->timers[campfire_lull], cf->s.lull_mult);
}

static bool campfire_trigger(void *self, str name) {
    struct campfire *cf = self;
    struct ambience_proc *p = &cf->p;
    if (str_eq(name, STR("crackle"))) {
        campfire_start_crackle(cf, "triggered");
    } else if (str_eq(name, STR("lull"))) {
        campfire_start_lull(cf, "triggered");
    } else if (str_eq(name, STR("intro"))) {
        p->timers[campfire_crackle] = 0;
        p->timers[campfire_lull] = 0;
        p->timers[campfire_ending] = 0;
        ambience_proc_set(p, campfire_crackle_gain, 1);
        p->timers[campfire_intro] = ambience_proc_int(cf->s.intro_dur);
        ambience_proc_set(p, campfire_intro_total, p->timers[campfire_intro]);
        ambience_log_add(&p->log, p->tick, STR("intro"), "started (dur=%d, glow=%.2f)", p->timers[campfire_intro],
                         cf->s.intro_glow);
    } else if (str_eq(name, STR("ending"))) {
        p->timers[campfire_intro] = 0;
        p->timers[campfire_crackle] = 0;
        p->timers[campfire_lull] = 0;
        ambience_proc_set(p, campfire_crackle_gain, 1);
        int total = ambience_proc_ending_total(cf->s.ending_dur, cf->s.ending_linger);
        p->timers[campfire_ending] = total;
        ambience_proc_set(p, campfire_ending_total, total);
        ambience_log_add(&p->log, p->tick, STR("ending"), "started (fade=%d, linger=%d)",
                         ambience_proc_int(cf->s.ending_dur), ambience_proc_int(cf->s.ending_linger));
    } else {
        return false;
    }
    return true;
}

static void campfire_step(void *self) {
    struct campfire *cf = self;
    struct ambience_proc *p = &cf->p;
    ambience_proc_advance(p);
    if (p->timers[campfire_crackle] <= 0) {
        ambience_proc_set(p, campfire_crackle_gain, 1);
    }
    if (p->timers[campfire_intro] <= 0) {
        ambience_proc_unset(p, campfire_intro_total);
    }
    if (p->timers[campfire_ending] <= 0) {
        ambience_proc_unset(p, campfire_ending_total);
    }
    if (p->timers[campfire_intro] > 0 || p->timers[campfire_ending] > 0) {
        return;
    }
    if (p->timers[campfire_crackle] <= 0 && cf->s.crackle_p > 0 && ambience_rng_float(&p->rng) < cf->s.crackle_p) {
        campfire_start_crackle(cf, "started");
    }
    if (p->timers[campfire_lull] <= 0 && cf->s.lull_p > 0 && ambience_rng_float(&p->rng) < cf->s.lull_p) {
        campfire_start_lull(cf, "started");
    }
}

static enum ambience_lifecycle campfire_lifecycle(void *self) {
    struct campfire *cf = self;
    if (cf->p.timers[campfire_intro] > 0) {
        return ambience_lifecycle_intro;
    }
    if (cf->p.timers[campfire_ending] > 0) {
        return ambience_lifecycle_ending;
    }
    return ambience_lifecycle_running;
}

// ---- painting

static double campfire_flame_level(const struct campfire *cf) {
    const struct ambience_proc *p = &cf->p;
    const struct campfire_settings *s = &cf->s;
    double level = 1.0;
    if (p->timers[campfire_crackle] > 0) {
        level *= ambience_proc_value(p, campfire_crackle_gain, s->crackle_mult);
    }
    if (p->timers[campfire_lull] > 0) {
        level *= s->lull_mult;
    }
    if (p->timers[campfire_intro] > 0) {
        int total = (int)round(ambience_proc_value(p, campfire_intro_total, s->intro_dur));
        level *= s->intro_glow + ((1 - s->intro_glow) * ambience_phase_progress(total, p->timers[campfire_intro]));
    }
    if (p->timers[campfire_ending] > 0) {
        int total = (int)round(ambience_proc_value(p, campfire_ending_total, s->ending_dur + s->ending_linger));
        level *= 1 - ((1 - s->ending_glow) * ambience_phase_progress(total, p->timers[campfire_ending]));
    }
    return ambience_dmax(0.05, level);
}

// The fire's shape this frame.
struct campfire_shape {
    int ground, cx, half_w, flame_h;
    double level, speed;
};

static void campfire_flame(const struct campfire *cf, struct ambience_canvas *c, const struct campfire_shape *f) {
    const struct campfire_settings *s = &cf->s;
    for (int x = -f->half_w; x <= f->half_w; x++) {
        double nx = fabs((double)x) / ambience_dmax(1, (double)f->half_w);
        double width_shape = ambience_dmax(0, 1 - musl_pow(nx, 1.32));
        if (width_shape <= 0.04) {
            continue;
        }
        double pulse = 0.8 + (0.2 * musl_sin((f->speed * 1.3) + ((double)x * 0.7) + (ambience_canvas_hash(c, 26000 + x + f->half_w) * 5)));
        int column_h = ambience_imax(2, (int)round((double)f->flame_h * width_shape * pulse));
        for (int y = 0; y < column_h; y++) {
            double lift = (double)y / ambience_dmax(1, (double)column_h);
            double taper = 1 - lift;
            double sway = musl_sin((f->speed * 2.1) + ((double)x * 0.35) + ((double)y * 0.24) +
                                   (ambience_canvas_hash(c, 26100 + (y * 31) + x + 400) * 6)) *
                          s->flicker * taper * 0.72;
            int col = (int)round((double)(f->cx + x) + sway);
            int row = f->ground - 1 - y;
            double hue = s->hue - (lift * s->hue_sp * 0.34) +
                         (((ambience_canvas_hash(c, 26200 + (x * 17) + y + 700) * 2) - 1) * s->hue_sp * 0.08);
            double light = ambience_clamp01(s->lmin + ((s->lmax - s->lmin) * (0.18 + (taper * 0.8))));
            double alpha = ambience_clamp01((0.12 + (taper * 0.56)) * (0.36 + (width_shape * 0.64)) * (0.72 + (f->level * 0.18)));
            ambience_paint_px_alpha(c, col, row, ambience_hsl(hue, s->sat * (0.88 + (taper * 0.16)), light), alpha);
            if (width_shape > 0.35 && lift < 0.6 && (x + y) % 2 == 0) {
                ambience_paint_px_alpha(c, col, row, ambience_hsl(s->hue + 8, s->sat * 0.74, s->lmax * (0.72 + (taper * 0.24))),
                                        alpha * 0.52);
            }
        }
    }
}

static void campfire_embers(const struct campfire *cf, struct ambience_canvas *c, const struct campfire_shape *f) {
    const struct campfire_settings *s = &cf->s;
    double crackle_gain = ambience_proc_value(&cf->p, campfire_crackle_gain, 1);
    bool crackling = cf->p.timers[campfire_crackle] > 0;
    double tick = (double)c->tick;
    int count = ambience_imax(4, (int)round(s->flame_width * (0.8 + (s->ember_rate * 3.8))));
    int max_rise = ambience_imax(10, (int)round((s->flame_height * 2.1) + (s->ember_speed * 12)));
    for (int i = 0; i < count; i++) {
        int cycle = max_rise + 8 + (int)(ambience_canvas_hash(c, 27000 + i) * 12);
        double progress = ambience_positive_mod((tick * s->ember_speed * (0.7 + (ambience_canvas_hash(c, 27100 + i) * 0.7))) +
                                                    (ambience_canvas_hash(c, 27200 + i) * (double)cycle),
                                                (double)cycle);
        if (progress > (double)max_rise) {
            continue;
        }
        double fade = 1 - (progress / ambience_dmax(1, (double)max_rise));
        double drift = (((ambience_canvas_hash(c, 27300 + i) * 2) - 1) * (1.2 + (progress * 0.08))) +
                       (musl_sin(f->speed + ((double)i * 0.7)) * 0.6);
        int row = f->ground - 2 - (int)round(progress);
        int size = fade > 0.72 && crackling && ambience_canvas_hash(c, 27400 + i) > 0.5 ? 2 : 1;
        struct ambience_rgba col = ambience_hsl(s->hue - 6 + (ambience_canvas_hash(c, 27500 + i) * 10), s->sat * 0.8,
                                                s->lmin + ((s->lmax - s->lmin) * (0.42 + (fade * 0.5))));
        ambience_fill_rect_alpha(c, f->cx + (int)round(drift), row, size, 1, col,
                                 ambience_clamp01((0.16 + (fade * 0.68)) * (0.78 + (ambience_dmax(0, crackle_gain - 1) * 0.16))));
    }
}

static void campfire_paint(const struct campfire *cf, struct ambience_canvas *c) {
    const struct campfire_settings *s = &cf->s;
    ambience_vertical_gradient(c, (struct ambience_rgba){8, 17, 26, 255}, (struct ambience_rgba){22, 17, 12, 255});
    struct campfire_shape f = {.ground = (int)((double)c->h * 0.84), .cx = c->w / 2, .level = campfire_flame_level(cf)};
    f.half_w = ambience_imax(2, (int)round(s->flame_width * 0.5));
    f.flame_h = ambience_imax(4, (int)round(s->flame_height * (0.52 + (f.level * 0.38))));
    f.speed = (double)c->tick * s->flame_speed * 1.7;
    for (int y = f.ground; y < c->h; y++) {
        double ratio = (double)(y - f.ground) / ambience_dmax(1, (double)(c->h - f.ground));
        ambience_fill_rect(c, 0, y, c->w, 1, ambience_hsl(18, 0.24, 0.08 + (ratio * 0.12)));
    }
    double glow = ambience_clamp01(s->glow * (0.6 + (f.level * 0.45)));
    double reach = (double)ambience_imin(c->w, c->h) * 0.32;
    for (int y = 0; y < f.ground; y++) {
        for (int x = 0; x < c->w; x++) {
            double d = musl_hypot((double)(x - f.cx), (double)(y - f.ground));
            ambience_paint_px_alpha(c, x, y, (struct ambience_rgba){255, 120, 44, 255}, ambience_clamp01(glow * 0.35 * (1 - (d / reach))));
        }
    }
    struct ambience_rgba wood = ambience_hsl(20, 0.46, 0.22);
    int log_half = f.half_w + 2;
    for (int dx = -log_half; dx <= log_half; dx++) {
        ambience_paint_px(c, f.cx + dx, f.ground + 1 + (int)round((double)dx * 0.12), wood);
        ambience_paint_px_alpha(c, f.cx + dx, f.ground + 1 - (int)round((double)dx * 0.1), wood, 0.82);
    }
    for (int dx = -f.half_w; dx <= f.half_w; dx++) {
        // The Go's math.Pow(v, 2), which is v*v rounded once.
        double wave = 0.5 + (0.5 * musl_sin((f.speed * 1.8) + ((double)dx * 0.8)));
        double heat = 0.45 + (0.55 * (wave * wave));
        ambience_paint_px_alpha(c, f.cx + dx, f.ground,
                                ambience_hsl(s->hue - 4, s->sat * 0.88, s->lmin + ((s->lmax - s->lmin) * (0.22 + (heat * 0.45)))),
                                0.28 + (heat * 0.42));
    }
    campfire_flame(cf, c, &f);
    campfire_embers(cf, c, &f);
}

static const struct ambience_grid *campfire_frame(void *self) {
    struct campfire *cf = self;
    struct ambience_canvas c = ambience_canvas_over(&cf->p);
    campfire_paint(cf, &c);
    return &cf->p.grid;
}

// ---- the calls every effect answers

static const void *campfire_get_settings(void *self) {
    struct campfire *cf = self;
    return &cf->s;
}

static void campfire_configure(void *self, const void *settings) {
    struct campfire *cf = self;
    memcpy(&cf->s, settings, sizeof cf->s);
}

static void campfire_put(void *self, struct buf *out) {
    struct campfire *cf = self;
    ambience_proc_put(&cf->p, campfire_lifecycle(self), out);
}

const struct ambience_effect_def ambience_campfire = {
    .name = AMBIENCE_S("campfire"),
    .knobs = campfire_knobs,
    .knob_count = sizeof campfire_knobs / sizeof campfire_knobs[0],
    .settings_size = sizeof(struct campfire_settings),
    .size = sizeof(struct campfire),
    .settle = campfire_settle,
    .init = campfire_init,
    .drop = ambience_proc_drop_self,
    .resize = ambience_proc_resize_self,
    .step = campfire_step,
    .frame = campfire_frame,
    .trigger = campfire_trigger,
    .settings = campfire_get_settings,
    .configure = campfire_configure,
    .snapshot = campfire_put,
    .restore = ambience_proc_get_self,
    .persist = campfire_put,
    .restore_persisted = ambience_proc_get_self,
    .entropy = ambience_proc_entropy_self,
    .tick = ambience_proc_tick_self,
    .lifecycle = campfire_lifecycle,
    .log = ambience_proc_log_self,
};
