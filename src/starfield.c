// Starfield: layers of stars drifting at parallax speeds across deep space, twinkling, with
// shooting stars and field-wide twinkle bursts, an intro that blooms the field in and an ending
// that dims it (the Go's sim/starfield.go and the starfield parts of sim/procedural_renderers.go).
#include <string.h>

#include "ambience_internal.h"

struct star_settings {
    double intro_dur, intro_density;
    double ending_dur, ending_linger, ending_density;
    double density, speed, drift, layers, size;
    double hue, hue_sp, sat, lmin, lmax;
    double shooting_star_p, twinkle_burst_p;
    double shooting_star_dur, shooting_star_mult, twinkle_burst_dur, twinkle_burst_mult;
};

#define STAR_KNOB(field, ...) AMBIENCE_KNOB(struct star_settings, field, #field, __VA_ARGS__)

static const struct ambience_knob star_knobs[] = {
    STAR_KNOB(intro_dur, "intro dur", spawn, "introduction", int, 10, 220, 5, 50, "intro",
              "Ticks spent populating the star layers from sparse points into the full field."),
    STAR_KNOB(intro_density, "intro density", spawn, "introduction", float, 0.01, 0.4, 0.01, 0.08, "",
              "Starting fraction of the full star density before the field finishes blooming in."),
    STAR_KNOB(ending_dur, "ending dur", end, "ending", int, 10, 220, 5, 60, "ending",
              "Ticks spent dimming the starfield back toward near-darkness."),
    STAR_KNOB(ending_linger, "ending linger", end, "ending", int, 0, 120, 5, 16, "",
              "Extra quiet ticks after the fade so the last points can linger."),
    STAR_KNOB(ending_density, "ending residue", end, "ending", float, 0, 0.3, 0.01, 0.03, "",
              "How much of the far starfield remains near the end of the outro."),
    STAR_KNOB(density, "density", lever, "field", float, 0.05, 0.6, 0.01, 0.22, "", "Base star density across the full field."),
    STAR_KNOB(speed, "parallax", lever, "field", float, 0.02, 0.4, 0.01, 0.12, "",
              "How quickly the parallax layers drift across the scene."),
    STAR_KNOB(drift, "drift", lever, "field", float, -0.25, 0.25, 0.01, 0.04, "", "Baseline horizontal drift direction for the starfield."),
    STAR_KNOB(layers, "layers", lever, "field", int, 1, 4, 1, 3, "", "Number of parallax layers."),
    STAR_KNOB(size, "star size", lever, "field", float, 0.5, 2.5, 0.1, 1, "", "Pixel size of the nearest stars."),
    STAR_KNOB(hue, "hue", lever, "color", float, 190, 250, 1, 218, "",
              "Base star tint. Lower values lean blue-cyan; higher values lean violet."),
    STAR_KNOB(hue_sp, "hue spread", lever, "color", float, 0, 36, 1, 18, "", "Variation in the star tint across the field."),
    STAR_KNOB(sat, "saturation", lever, "color", float, 0.01, 0.5, 0.01, 0.18, "", "Overall star color saturation."),
    STAR_KNOB(lmin, "light min", lever, "color", float, 0.2, 0.85, 0.01, 0.55, "",
              "Minimum lightness used for the dimmest background stars."),
    STAR_KNOB(lmax, "light max", lever, "color", float, 0.3, 1.0, 0.01, 0.95, "",
              "Maximum lightness used for the nearest stars and bright accents."),
    STAR_KNOB(shooting_star_p, "shooting star", event, "", float, 0, 0.01, 0.0002, 0, "shooting-star",
              "Per-tick chance of a rare shooting star crossing the field."),
    STAR_KNOB(twinkle_burst_p, "twinkle burst", event, "", float, 0, 0.02, 0.0005, 0, "twinkle-burst",
              "Per-tick chance of a brief field-wide brightening."),
    STAR_KNOB(shooting_star_dur, "shoot dur", event_mod, "shooting-star", int, 6, 80, 2, 26, "",
              "How long a shooting star remains visible."),
    STAR_KNOB(shooting_star_mult, "shoot x", event_mod, "shooting-star", float, 1.05, 4, 0.05, 1.8, "",
              "Brightness multiplier for the shooting star accent."),
    STAR_KNOB(twinkle_burst_dur, "burst dur", event_mod, "twinkle-burst", int, 10, 160, 5, 42, "",
              "Duration of the twinkle burst brightening window."),
    STAR_KNOB(twinkle_burst_mult, "burst x", event_mod, "twinkle-burst", float, 1.05, 3, 0.05, 1.7, "",
              "Brightness multiplier applied during a twinkle burst."),
};

#define STAR_DEF(field) \
    ambience_knob_default(star_knobs, sizeof star_knobs / sizeof star_knobs[0], offsetof(struct star_settings, field))
#define STAR_POSITIVE(s, field)       \
    if ((s)->field <= 0) {            \
        (s)->field = STAR_DEF(field); \
    }

// The Go's mergeStarfieldDefaults.
static void star_settle(void *settings) {
    struct star_settings *s = settings;
    STAR_POSITIVE(s, intro_dur)
    s->intro_density = ambience_clamp01(s->intro_density);
    STAR_POSITIVE(s, ending_dur)
    if (s->ending_linger < 0) {
        s->ending_linger = 0;
    }
    s->ending_density = ambience_clamp01(s->ending_density);
    STAR_POSITIVE(s, density)
    STAR_POSITIVE(s, speed)
    if (s->layers < 1) {
        s->layers = STAR_DEF(layers);
    }
    STAR_POSITIVE(s, size)
    if (s->hue == 0) {
        s->hue = STAR_DEF(hue);
    }
    if (s->hue_sp < 0) {
        s->hue_sp = 0;
    }
    STAR_POSITIVE(s, sat)
    STAR_POSITIVE(s, lmin)
    STAR_POSITIVE(s, lmax)
    if (s->lmax < s->lmin) {
        double t = s->lmin;
        s->lmin = s->lmax;
        s->lmax = t;
    }
    STAR_POSITIVE(s, shooting_star_dur)
    STAR_POSITIVE(s, shooting_star_mult)
    STAR_POSITIVE(s, twinkle_burst_dur)
    STAR_POSITIVE(s, twinkle_burst_mult)
}

enum star_timer { star_intro, star_ending, star_shooting, star_burst };
enum star_value { star_shooting_dir, star_shooting_row, star_shooting_start, star_intro_total, star_ending_total };

struct star {
    struct ambience_proc p;
    struct star_settings s;
};

static void star_init(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings) {
    struct star *st = self;
    ambience_proc_init(&st->p, a, w, h, seed);
    memcpy(&st->s, settings, sizeof st->s);
}

// A shooting star's direction, row and start are kept after it has gone, as the Go keeps them.
static void star_start_shooting(struct star *st, const char *verb) {
    struct ambience_proc *p = &st->p;
    p->timers[star_shooting] = ambience_jitter_int(&p->rng, ambience_proc_int(st->s.shooting_star_dur), 0.3);
    double sign = ambience_rng_float(&p->rng) < 0.5 ? -1.0 : 1.0;
    ambience_proc_set(p, star_shooting_dir, sign);
    ambience_proc_set(p, star_shooting_row, 6 + (ambience_rng_float(&p->rng) * ambience_dmax(4, (double)p->grid.h / 3)));
    ambience_proc_set(p, star_shooting_start, ambience_rng_float(&p->rng) * (double)ambience_imax(1, p->grid.w));
    ambience_log_add(&p->log, p->tick, STR("shooting-star"), "%s (dur=%d, dir=%+.0f)", verb, p->timers[star_shooting], sign);
}

static void star_start_burst(struct star *st, const char *verb) {
    struct ambience_proc *p = &st->p;
    p->timers[star_burst] = ambience_jitter_int(&p->rng, ambience_proc_int(st->s.twinkle_burst_dur), 0.3);
    ambience_log_add(&p->log, p->tick, STR("twinkle-burst"), "%s (dur=%d, x%.2f)", verb, p->timers[star_burst],
                     st->s.twinkle_burst_mult);
}

static bool star_trigger(void *self, str name) {
    struct star *st = self;
    struct ambience_proc *p = &st->p;
    if (str_eq(name, STR("shooting-star"))) {
        star_start_shooting(st, "triggered");
    } else if (str_eq(name, STR("twinkle-burst"))) {
        star_start_burst(st, "triggered");
    } else if (str_eq(name, STR("intro"))) {
        p->timers[star_ending] = 0;
        p->timers[star_shooting] = 0;
        p->timers[star_burst] = 0;
        p->timers[star_intro] = ambience_proc_int(st->s.intro_dur);
        ambience_proc_set(p, star_intro_total, p->timers[star_intro]);
        ambience_log_add(&p->log, p->tick, STR("intro"), "started (dur=%d, density=%.2f)", p->timers[star_intro],
                         st->s.intro_density);
    } else if (str_eq(name, STR("ending"))) {
        p->timers[star_intro] = 0;
        p->timers[star_shooting] = 0;
        p->timers[star_burst] = 0;
        int total = ambience_proc_ending_total(st->s.ending_dur, st->s.ending_linger);
        p->timers[star_ending] = total;
        ambience_proc_set(p, star_ending_total, total);
        ambience_log_add(&p->log, p->tick, STR("ending"), "started (fade=%d, linger=%d)",
                         ambience_proc_int(st->s.ending_dur), ambience_proc_int(st->s.ending_linger));
    } else {
        return false;
    }
    return true;
}

static void star_step(void *self) {
    struct star *st = self;
    struct ambience_proc *p = &st->p;
    ambience_proc_advance(p);
    if (p->timers[star_intro] <= 0) {
        ambience_proc_unset(p, star_intro_total);
    }
    if (p->timers[star_ending] <= 0) {
        ambience_proc_unset(p, star_ending_total);
    }
    if (p->timers[star_intro] > 0 || p->timers[star_ending] > 0) {
        return;
    }
    const struct star_settings *s = &st->s;
    if (p->timers[star_shooting] <= 0 && s->shooting_star_p > 0 && ambience_rng_float(&p->rng) < s->shooting_star_p) {
        star_start_shooting(st, "started");
    }
    if (p->timers[star_burst] <= 0 && s->twinkle_burst_p > 0 && ambience_rng_float(&p->rng) < s->twinkle_burst_p) {
        star_start_burst(st, "started");
    }
}

static enum ambience_lifecycle star_lifecycle(void *self) {
    struct star *st = self;
    if (st->p.timers[star_intro] > 0) {
        return ambience_lifecycle_intro;
    }
    if (st->p.timers[star_ending] > 0) {
        return ambience_lifecycle_ending;
    }
    return ambience_lifecycle_running;
}

// ---- painting

static double star_density(const struct star *st) {
    const struct ambience_proc *p = &st->p;
    const struct star_settings *s = &st->s;
    double density = s->density;
    if (p->timers[star_intro] > 0) {
        int total = (int)round(ambience_proc_value(p, star_intro_total, s->intro_dur));
        density *= s->intro_density + ((1 - s->intro_density) * ambience_phase_progress(total, p->timers[star_intro]));
    }
    if (p->timers[star_ending] > 0) {
        int total = (int)round(ambience_proc_value(p, star_ending_total, s->ending_dur + s->ending_linger));
        density *= 1 - ((1 - s->ending_density) * ambience_phase_progress(total, p->timers[star_ending]));
    }
    return density;
}

static void star_paint(const struct star *st, struct ambience_canvas *c) {
    const struct ambience_proc *p = &st->p;
    const struct star_settings *s = &st->s;
    ambience_vertical_gradient(c, (struct ambience_rgba){5, 9, 18, 255}, (struct ambience_rgba){11, 17, 40, 255});
    double density = star_density(st);
    int layers = ambience_imax(1, (int)round(s->layers));
    double burst = p->timers[star_burst] > 0 ? s->twinkle_burst_mult : 1.0;
    for (int layer = 0; layer < layers; layer++) {
        double ratio = layers > 1 ? (double)layer / (double)(layers - 1) : 1.0;
        int count = ambience_imax(10, (int)round((double)c->w * density * (0.4 + (ratio * 1.2))));
        double speed = s->speed * (0.18 + (ratio * 0.82));
        double drift = s->drift * (0.25 + (ratio * 0.9));
        int size = ambience_imax(1, (int)round(s->size + ratio));
        double light_base = s->lmin + ((s->lmax - s->lmin) * (0.3 + (ratio * 0.7)));
        for (int i = 0; i < count; i++) {
            int idx = (layer * 1400) + i;
            double base_x = ambience_canvas_hash(c, 15000 + idx) * (double)c->w;
            double base_y = ambience_canvas_hash(c, 16000 + idx) * (double)c->h;
            double col = ambience_positive_mod(base_x + ((double)c->tick * drift * speed * 2), (double)c->w);
            double hue = s->hue + (((ambience_canvas_hash(c, 17000 + idx) * 2) - 1) * s->hue_sp);
            double v = 0.5 + (0.5 * musl_sin(((double)c->tick * (0.02 + (ambience_canvas_hash(c, 18000 + idx) * 0.03))) + (double)idx));
            double twinkle = 0.4 + (0.6 * (v * v));
            double light = ambience_clamp01(light_base * twinkle * burst);
            double alpha = ambience_clamp01(0.35 + (0.25 * ratio) + (0.25 * twinkle));
            ambience_fill_rect_alpha(c, (int)round(col), (int)round(base_y), size, size, ambience_hsl(hue, s->sat, light), alpha);
        }
    }
    if (p->timers[star_shooting] > 0) {
        // The Go reads a shooting-star total it never sets, so a star's length is always the setting.
        double total = ambience_dmax(1, s->shooting_star_dur);
        double progress = 1 - ((double)p->timers[star_shooting] / total);
        double row = ambience_proc_value(p, star_shooting_row, (double)c->h * 0.25);
        double dir = ambience_proc_value(p, star_shooting_dir, 1);
        double start = ambience_proc_value(p, star_shooting_start, (double)c->w * 0.2);
        double head = ambience_positive_mod(start + (dir * progress * (double)c->w * 0.6), (double)c->w);
        for (int i = 0; i < 7; i++) {
            double fade = 1 - ((double)i / 7);
            int x = (int)round(head - (dir * (double)i * 1.5));
            int y = (int)round(row + ((double)i * 0.6));
            double light = ambience_clamp01(s->lmax * s->shooting_star_mult * fade * 0.55);
            ambience_fill_rect_alpha(c, x, y, 1, 1, ambience_hsl(s->hue - 8, s->sat * 0.9, light), fade);
        }
    }
}

static const struct ambience_grid *star_frame(void *self) {
    struct star *st = self;
    struct ambience_canvas c = ambience_canvas_over(&st->p);
    if (c.w > 0 && c.h > 0) {
        star_paint(st, &c);
    }
    return &st->p.grid;
}

// ---- the calls every effect answers

static const void *star_get_settings(void *self) {
    struct star *st = self;
    return &st->s;
}

static void star_configure(void *self, const void *settings) {
    struct star *st = self;
    memcpy(&st->s, settings, sizeof st->s);
}

static void star_put(void *self, struct buf *out) {
    struct star *st = self;
    ambience_proc_put(&st->p, star_lifecycle(self), out);
}

const struct ambience_effect_def ambience_starfield = {
    .name = AMBIENCE_S("starfield"),
    .knobs = star_knobs,
    .knob_count = sizeof star_knobs / sizeof star_knobs[0],
    .settings_size = sizeof(struct star_settings),
    .size = sizeof(struct star),
    .settle = star_settle,
    .init = star_init,
    .drop = ambience_proc_drop_self,
    .resize = ambience_proc_resize_self,
    .step = star_step,
    .frame = star_frame,
    .trigger = star_trigger,
    .settings = star_get_settings,
    .configure = star_configure,
    .snapshot = star_put,
    .restore = ambience_proc_get_self,
    .persist = star_put,
    .restore_persisted = ambience_proc_get_self,
    .entropy = ambience_proc_entropy_self,
    .tick = ambience_proc_tick_self,
    .lifecycle = star_lifecycle,
    .log = ambience_proc_log_self,
};
