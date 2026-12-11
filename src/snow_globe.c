// Snow globe: a glass globe on a wooden base around a small winter scene (a cabin, a lone pine, a
// village or a lighthouse), still but for shakes that swirl its snow and let it settle again, an
// intro that sets it down and an ending that settles it for good (the Go's sim/snow_globe.go and
// the snow-globe parts of sim/procedural_renderers.go).
#include <string.h>

#include "ambience_internal.h"

static constexpr int globe_ticks_per_second = 60;

enum globe_scene { globe_cabin, globe_pine, globe_village, globe_beacon };

// The Go keeps these in a struct, not a map, so three are whole numbers and the keys are camelCase.
struct globe_settings {
    double settle_rate, snow_volume, shake_cadence, swirl_turbulence;
    int scene, intro_dur, ending_dur;
};

#define GLOBE_KNOB(field, key_, label_, slot_, group_, kind, store_, min_, max_, step_, def_, trigger_, desc) \
    {.key = AMBIENCE_S(key_),                                                                             \
     .label = AMBIENCE_S(label_),                                                                         \
     .group = AMBIENCE_S(group_),                                                                         \
     .description = AMBIENCE_S(desc),                                                                     \
     .trigger = AMBIENCE_S(trigger_),                                                                     \
     .min = (min_),                                                                                       \
     .max = (max_),                                                                                       \
     .step = (step_),                                                                                     \
     .def = (def_),                                                                                       \
     .offset = offsetof(struct globe_settings, field),                                                    \
     .slot = ambience_slot_##slot_,                                                                       \
     .type = ambience_knob_##kind,                                                                        \
     .store = ambience_store_##store_}

static const struct ambience_knob globe_knobs[] = {
    GLOBE_KNOB(snow_volume, "snowVolume", "snow volume", spawn, "globe", float, double, 0.25, 1.35, 0.05, 0.72, "",
               "Amount of settled snow banked at the bottom of the globe."),
    GLOBE_KNOB(settle_rate, "settleRate", "settle rate", lever, "motion", float, double, 0.5, 1.8, 0.05, 1.0, "",
               "How quickly airborne flakes resettle after a shake."),
    GLOBE_KNOB(shake_cadence, "shakeCadence", "shake cadence", event, "shake", float, double, 30, 60, 1, 45, "shake",
               "Approximate seconds between autonomous shakes."),
    GLOBE_KNOB(swirl_turbulence, "swirlTurbulence", "swirl turbulence", event_mod, "shake", float, double, 0.35, 2.2, 0.05, 1.0,
               "", "How wild the contained snow spiral becomes after a shake."),
    GLOBE_KNOB(scene, "scene", "scene", lever, "inside", int, int, 0, 3, 1, 0, "",
               "Inner scene: 0 cabin, 1 lone pine, 2 village, 3 lighthouse."),
    GLOBE_KNOB(intro_dur, "introDur", "intro dur", spawn, "lifecycle", int, int, 30, 240, 5, 90, "intro",
               "Ticks spent setting the globe down as the last flakes settle."),
    GLOBE_KNOB(ending_dur, "endingDur", "ending dur", end, "lifecycle", int, int, 120, 600, 10, 300, "ending",
               "Ticks spent resolving to a fully settled terminal globe."),
};

static double globe_clamp(double v, double lo, double hi) {
    return ambience_dmax(lo, ambience_dmin(hi, v));
}

// The Go's withDefaults.
static void globe_settle(void *settings) {
    struct globe_settings *s = settings;
    if (s->settle_rate <= 0) {
        s->settle_rate = 1.0;
    }
    s->settle_rate = globe_clamp(s->settle_rate, 0.35, 2.5);
    if (s->snow_volume <= 0) {
        s->snow_volume = 0.72;
    }
    s->snow_volume = globe_clamp(s->snow_volume, 0.2, 1.6);
    if (s->shake_cadence <= 0) {
        s->shake_cadence = 45;
    }
    s->shake_cadence = globe_clamp(s->shake_cadence, 5, 120);
    if (s->swirl_turbulence <= 0) {
        s->swirl_turbulence = 1.0;
    }
    s->swirl_turbulence = globe_clamp(s->swirl_turbulence, 0.25, 3.0);
    s->scene = ambience_imax(globe_cabin, ambience_imin(globe_beacon, s->scene));
    if (s->intro_dur <= 0) {
        s->intro_dur = 90;
    }
    if (s->ending_dur <= 0) {
        s->ending_dur = 300;
    }
}

enum globe_timer { globe_intro, globe_ending, globe_next_shake, globe_swirl, globe_settle_left };
enum globe_value {
    globe_intro_total,
    globe_ending_total,
    globe_swirl_total,
    globe_swirl_start_tick,
    globe_swirl_seed,
    globe_swirl_dir,
    globe_settle_total,
    globe_settle_start_tick,
};

struct globe {
    struct ambience_proc p;
    struct globe_settings s;
    bool ended; // settled for good by an ending, until an intro
};

static enum ambience_lifecycle globe_lifecycle_of(const struct globe *g) {
    if (g->p.timers[globe_intro] > 0) {
        return ambience_lifecycle_intro;
    }
    if (g->p.timers[globe_ending] > 0) {
        return ambience_lifecycle_ending;
    }
    if (g->ended) {
        return ambience_lifecycle_ended;
    }
    return ambience_lifecycle_running;
}

static void globe_schedule_next_shake(struct globe *g) {
    if (g->ended) {
        return;
    }
    int base = ambience_imax(1, (int)round(g->s.shake_cadence * globe_ticks_per_second));
    g->p.timers[globe_next_shake] = ambience_jitter_int(&g->p.rng, base, 0.33);
}

// The values that go with a timer go when it has run out (the Go's pruneTimersLocked; a timer run
// out is already absent, as 0).
static void globe_prune(struct globe *g) {
    struct ambience_proc *p = &g->p;
    if (p->timers[globe_intro] <= 0) {
        ambience_proc_unset(p, globe_intro_total);
    }
    if (p->timers[globe_ending] <= 0) {
        ambience_proc_unset(p, globe_ending_total);
    }
    if (p->timers[globe_swirl] <= 0) {
        ambience_proc_unset(p, globe_swirl_total);
        ambience_proc_unset(p, globe_swirl_start_tick);
    }
    if (p->timers[globe_settle_left] <= 0) {
        ambience_proc_unset(p, globe_settle_total);
        ambience_proc_unset(p, globe_settle_start_tick);
    }
    if (p->timers[globe_swirl] <= 0 && p->timers[globe_settle_left] <= 0) {
        ambience_proc_unset(p, globe_swirl_seed);
        ambience_proc_unset(p, globe_swirl_dir);
    }
}

static void globe_clear_motion(struct globe *g) {
    struct ambience_proc *p = &g->p;
    p->timers[globe_intro] = 0;
    p->timers[globe_ending] = 0;
    p->timers[globe_next_shake] = 0;
    p->timers[globe_swirl] = 0;
    p->timers[globe_settle_left] = 0;
    for (int v = globe_intro_total; v <= globe_settle_start_tick; v++) {
        ambience_proc_unset(p, v);
    }
}

static int globe_swirl_duration(const struct globe *g) {
    double turb = sqrt(ambience_dmax(0.25, g->s.swirl_turbulence));
    return ambience_imax(90, ambience_imin(240, (int)round((double)globe_ticks_per_second * (1.7 + (0.8 * turb)))));
}

static int globe_settle_duration(const struct globe *g) {
    return ambience_imax(180, ambience_imin(600, (int)round((double)globe_ticks_per_second * 5.0 / g->s.settle_rate)));
}

static double globe_seed_draw(struct globe *g) {
    return (double)(ambience_rng_u64(&g->p.rng) % 1000000U);
}

static void globe_start_shake(struct globe *g, const char *verb) {
    struct ambience_proc *p = &g->p;
    p->timers[globe_next_shake] = 0;
    p->timers[globe_settle_left] = 0;
    p->timers[globe_swirl] = globe_swirl_duration(g);
    ambience_proc_set(p, globe_swirl_total, p->timers[globe_swirl]);
    ambience_proc_set(p, globe_swirl_start_tick, (double)p->tick);
    ambience_proc_set(p, globe_swirl_seed, globe_seed_draw(g));
    ambience_proc_set(p, globe_swirl_dir, ambience_rng_float(&p->rng) < 0.5 ? -1.0 : 1.0);
    globe_prune(g);
    ambience_log_add(&g->p.log, g->p.tick, STR("shake"), "%s (swirl=%d, turbulence=%.2f)", verb, p->timers[globe_swirl], g->s.swirl_turbulence);
}

static void globe_start_settle(struct globe *g, const char *verb) {
    struct ambience_proc *p = &g->p;
    int settle = globe_settle_duration(g);
    p->timers[globe_settle_left] = settle;
    ambience_proc_set(p, globe_settle_total, settle);
    ambience_proc_set(p, globe_settle_start_tick, (double)p->tick);
    if ((p->has_value & (1U << globe_swirl_seed)) == 0) {
        ambience_proc_set(p, globe_swirl_seed, globe_seed_draw(g));
    }
    ambience_log_add(&g->p.log, g->p.tick, STR("settle"), "%s (dur=%d)", verb, settle);
}

static void globe_init(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings) {
    struct globe *g = self;
    ambience_proc_init(&g->p, a, w, h, seed);
    memcpy(&g->s, settings, sizeof g->s);
    g->ended = false;
    globe_schedule_next_shake(g);
}

static bool globe_trigger(void *self, str name) {
    struct globe *g = self;
    struct ambience_proc *p = &g->p;
    if (str_eq(name, STR("intro"))) {
        g->ended = false;
        globe_clear_motion(g);
        globe_start_settle(g, "intro");
        p->timers[globe_intro] = ambience_imax(ambience_imax(1, g->s.intro_dur), p->timers[globe_settle_left]);
        ambience_proc_set(p, globe_intro_total, p->timers[globe_intro]);
        ambience_log_add(&g->p.log, g->p.tick, STR("intro"), "started (dur=%d)", p->timers[globe_intro]);
    } else if (str_eq(name, STR("ending"))) {
        g->ended = false;
        p->timers[globe_intro] = 0;
        p->timers[globe_next_shake] = 0;
        p->timers[globe_swirl] = 0;
        globe_start_settle(g, "ending");
        int ending = ambience_imax(g->s.ending_dur, p->timers[globe_settle_left]);
        p->timers[globe_ending] = ending;
        ambience_proc_set(p, globe_ending_total, ending);
        globe_prune(g);
        ambience_log_add(&g->p.log, g->p.tick, STR("ending"), "started (dur=%d)", ending);
    } else if (str_eq(name, STR("shake")) || str_eq(name, STR("swirl"))) {
        if (g->ended) {
            return false;
        }
        globe_start_shake(g, "triggered");
    } else if (str_eq(name, STR("settle"))) {
        if (g->ended) {
            return false;
        }
        globe_start_settle(g, "triggered");
    } else if (str_eq(name, STR("still"))) {
        globe_clear_motion(g);
        globe_schedule_next_shake(g);
        ambience_log_add(&g->p.log, g->p.tick, STR("still"), "snow fully resettled");
    } else {
        return false;
    }
    return true;
}

static void globe_step(void *self) {
    struct globe *g = self;
    struct ambience_proc *p = &g->p;
    int32_t prev_swirl = p->timers[globe_swirl];
    int32_t prev_settle = p->timers[globe_settle_left];
    int32_t prev_intro = p->timers[globe_intro];
    int32_t prev_ending = p->timers[globe_ending];
    ambience_proc_advance(p);
    if (prev_swirl > 0 && p->timers[globe_swirl] <= 0 && p->timers[globe_settle_left] <= 0 && !g->ended) {
        globe_start_settle(g, "settle");
    }
    if (prev_settle > 0 && p->timers[globe_settle_left] <= 0 && p->timers[globe_ending] <= 0 && !g->ended) {
        ambience_log_add(&g->p.log, g->p.tick, STR("still"), "snow fully resettled");
        globe_schedule_next_shake(g);
    }
    if (prev_intro > 0 && p->timers[globe_intro] <= 0 && p->timers[globe_settle_left] <= 0 && !g->ended) {
        globe_schedule_next_shake(g);
    }
    if (prev_ending > 0 && p->timers[globe_ending] <= 0) {
        globe_clear_motion(g);
        g->ended = true;
        ambience_log_add(&g->p.log, g->p.tick, STR("still"), "terminal globe settled");
    }
    globe_prune(g);
    if (globe_lifecycle_of(g) == ambience_lifecycle_running && p->timers[globe_swirl] <= 0 &&
        p->timers[globe_settle_left] <= 0 && p->timers[globe_next_shake] <= 0) {
        globe_start_shake(g, "started");
    }
}

static enum ambience_lifecycle globe_lifecycle(void *self) {
    return globe_lifecycle_of(self);
}

// ---- painting

// The globe's shape on the grid.
struct globe_view {
    struct ambience_canvas *c;
    double cx, cy, rx, ry, surface_base;
    int dome_bottom;
};

static bool globe_inside(const struct globe_view *v, int x, int y) {
    double dx = ((double)x - v->cx) / v->rx;
    double dy = ((double)y - v->cy) / v->ry;
    return (dx * dx) + (dy * dy) <= 1.0;
}

static void globe_paint_clip(const struct globe_view *v, int x, int y, struct ambience_rgba col, double alpha) {
    if (globe_inside(v, x, y)) {
        ambience_paint_px_alpha(v->c, x, y, col, alpha);
    }
}

static void globe_fill_clip(const struct globe_view *v, int x0, int y0, int w, int h, struct ambience_rgba col, double alpha) {
    for (int y = y0; y < y0 + h; y++) {
        for (int x = x0; x < x0 + w; x++) {
            globe_paint_clip(v, x, y, col, alpha);
        }
    }
}

static void globe_draw_pine(const struct globe_view *v, int x, int base, int height) {
    struct ambience_rgba trunk = {79, 55, 38, 255};
    struct ambience_rgba needle = {35, 76, 61, 255};
    struct ambience_rgba snow = {222, 235, 244, 255};
    globe_fill_clip(v, x, base - ambience_imax(1, height / 5), 1, ambience_imax(1, height / 5), trunk, 0.95);
    for (int row = 0; row < height; row++) {
        double t = (double)row / ambience_dmax(1, (double)(height - 1));
        int half = ambience_imax(1, (int)round(t * (double)height * 0.34));
        int y = base - height + row;
        globe_fill_clip(v, x - half, y, (half * 2) + 1, 1, needle, 0.92);
        if (row % 3 == 0) {
            globe_paint_clip(v, x - half, y, snow, 0.72);
            globe_paint_clip(v, x + half, y, snow, 0.64);
        }
    }
}

static void globe_draw_cabin(const struct globe_view *v, int center, int base, int width) {
    int body_h = ambience_imax(2, width / 3);
    int roof_h = ambience_imax(2, width / 4);
    int body_y = base - body_h;
    int body_x = center - (width / 2);
    globe_fill_clip(v, body_x, body_y, width, body_h, (struct ambience_rgba){106, 68, 48, 255}, 0.98);
    for (int row = 0; row < roof_h; row++) {
        int half = (width / 2) + 1 - (row / 2);
        globe_fill_clip(v, center - half, body_y - roof_h + row, (half * 2) + 1, 1, (struct ambience_rgba){105, 40, 43, 255}, 0.98);
    }
    globe_fill_clip(v, center - (width / 5), body_y + 1, ambience_imax(1, width / 5), ambience_imax(1, body_h / 2),
                    (struct ambience_rgba){238, 187, 91, 255}, 0.92);
    globe_fill_clip(v, center + (width / 4), body_y - roof_h - 1, 1, ambience_imax(1, roof_h), (struct ambience_rgba){66, 48, 43, 255},
                    0.95);
}

static void globe_scene_at(const struct globe_view *v, int scene, double base_y) {
    double rx = v->rx;
    double ry = v->ry;
    int unit = ambience_imax(1, (int)round(ambience_dmin(rx, ry) / 12));
    int base = (int)round(base_y);
    int center = (int)round(v->cx);
    switch (scene) {
    case globe_pine:
        globe_draw_pine(v, center, base, ambience_imax(7, (int)(ry * 0.46)));
        globe_draw_pine(v, center - (int)(rx * 0.26), base + 1, ambience_imax(5, (int)(ry * 0.32)));
        globe_draw_pine(v, center + (int)(rx * 0.25), base + 1, ambience_imax(4, (int)(ry * 0.28)));
        break;
    case globe_village:
        globe_draw_cabin(v, center - (int)(rx * 0.18), base, ambience_imax(5, unit * 5));
        globe_draw_cabin(v, center + (int)(rx * 0.18), base + 1, ambience_imax(4, unit * 4));
        globe_draw_cabin(v, center, base - 2, ambience_imax(4, unit * 4));
        globe_draw_pine(v, center - (int)(rx * 0.38), base + 1, ambience_imax(5, (int)(ry * 0.30)));
        globe_draw_pine(v, center + (int)(rx * 0.39), base + 1, ambience_imax(5, (int)(ry * 0.31)));
        break;
    case globe_beacon: {
        int tower_h = ambience_imax(8, (int)(ry * 0.52));
        int tower_w = ambience_imax(3, (int)(rx * 0.16));
        int top_y = base - tower_h;
        for (int row = 0; row < tower_h; row++) {
            double t = (double)row / ambience_dmax(1, (double)(tower_h - 1));
            int w = ambience_imax(2, (int)round((double)tower_w * (0.72 + (0.36 * t))));
            struct ambience_rgba col = ambience_mix((struct ambience_rgba){214, 221, 220, 255}, (struct ambience_rgba){154, 165, 170, 255}, t);
            globe_fill_clip(v, center - (w / 2), top_y + row, w, 1, col, 0.98);
            if (row % 4 == 1) {
                globe_fill_clip(v, center - (w / 2), top_y + row, w, 1, (struct ambience_rgba){111, 52, 56, 255}, 0.86);
            }
        }
        globe_fill_clip(v, center - (tower_w / 2) - 1, top_y - 2, tower_w + 2, 2, (struct ambience_rgba){43, 55, 66, 255}, 0.95);
        globe_paint_clip(v, center, top_y - 1, (struct ambience_rgba){255, 223, 111, 255}, 0.98);
        for (int x = center + 1; x < center + (int)(rx * 0.38); x++) {
            globe_paint_clip(v, x, top_y - 1 + ((x - center) / 5), (struct ambience_rgba){255, 229, 126, 255}, 0.18);
        }
        break;
    }
    default:
        globe_draw_cabin(v, center - (int)(rx * 0.08), base, ambience_imax(6, unit * 6));
        globe_draw_pine(v, center + (int)(rx * 0.28), base + 1, ambience_imax(6, (int)(ry * 0.34)));
        globe_draw_pine(v, center - (int)(rx * 0.36), base + 1, ambience_imax(4, (int)(ry * 0.26)));
        break;
    }
}

// Where flake i is in the swirl at tick.
static void globe_swirl_at(const struct globe *g, const struct globe_view *v, int i, int64_t tick, double strength,
                           double turbulence, double *x, double *y) {
    const struct ambience_canvas *c = v->c;
    int seed = (int)round(ambience_proc_value(&g->p, globe_swirl_seed, 0));
    double dir = ambience_proc_value(&g->p, globe_swirl_dir, 1);
    int idx = seed + (i * 17);
    double t = (double)tick;
    double base_angle = ambience_canvas_hash(c, 70000 + idx) * AMBIENCE_PI * 2;
    double base_radius = sqrt(ambience_canvas_hash(c, 71000 + idx)) * 0.82;
    double angular = base_angle + (dir * ((t * 0.074 * turbulence * (0.7 + (ambience_canvas_hash(c, 72000 + idx) * 0.75))) +
                                          (strength * 4.4)));
    angular += musl_sin((t * 0.041) + ((double)i * 0.61)) * 0.42 * turbulence;
    double radius = base_radius * (0.76 + (0.18 * musl_sin((t * 0.05) + ((double)i * 0.27))));
    *x = v->cx + (musl_cos(angular) * v->rx * radius) + (musl_sin((t * 0.09) + (double)i) * v->rx * 0.055 * strength * turbulence);
    *y = v->cy + (musl_sin(angular) * v->ry * radius * 0.78) - (v->ry * 0.05 * strength) +
         (musl_cos((t * 0.06) + (double)i) * v->ry * 0.045 * turbulence);
}

// Where flake i lies once settled.
static void globe_settled_at(const struct globe_view *v, int i, double *x, double *y) {
    const struct ambience_canvas *c = v->c;
    *x = v->cx + (((ambience_canvas_hash(c, 73000 + i) * 2) - 1) * v->rx * 0.82);
    double nx = (*x - v->cx) / v->rx;
    double surface = v->surface_base + (nx * nx * v->ry * 0.06) + ((ambience_canvas_hash(c, 74000 + i) - 0.5) * 2.2);
    double depth = ambience_canvas_hash(c, 75000 + i) * ambience_dmax(2, (double)v->dome_bottom - surface);
    *y = ambience_dmin((double)v->dome_bottom, surface + (depth * 0.62));
}

static void globe_airborne(const struct globe *g, const struct globe_view *v) {
    const struct ambience_proc *p = &g->p;
    int swirl_left = p->timers[globe_swirl];
    int settle_left = p->timers[globe_settle_left];
    if (swirl_left <= 0 && settle_left <= 0) {
        return;
    }
    int count = ambience_imax(18, (int)round(v->rx * v->ry * 0.095 * g->s.snow_volume));
    if (p->timers[globe_intro] > 0) {
        count = ambience_imax(12, (int)((double)count * 0.62));
    }
    double turbulence = g->s.swirl_turbulence;
    struct ambience_rgba flake = {238, 246, 255, 255};
    for (int i = 0; i < count; i++) {
        double x = 0;
        double y = 0;
        double alpha = 0.72;
        if (swirl_left > 0) {
            int total = (int)round(ambience_proc_value(p, globe_swirl_total, (double)swirl_left));
            double progress = ambience_phase_progress(ambience_imax(total, swirl_left), swirl_left);
            double strength = musl_sin(AMBIENCE_PI * progress);
            globe_swirl_at(g, v, i, v->c->tick, strength, turbulence, &x, &y);
            alpha = 0.58 + (0.34 * strength);
        } else {
            int total = (int)round(ambience_proc_value(p, globe_settle_total, (double)settle_left));
            double progress = ambience_phase_progress(ambience_imax(total, settle_left), settle_left);
            double eased = 1 - musl_pow(1 - progress, 2.4);
            int64_t start = (int64_t)round(ambience_proc_value(p, globe_settle_start_tick, (double)v->c->tick));
            double sx = 0;
            double sy = 0;
            double tx = 0;
            double ty = 0;
            globe_swirl_at(g, v, i, start, 0.72, turbulence, &sx, &sy);
            globe_settled_at(v, i, &tx, &ty);
            x = sx + ((tx - sx) * eased) + (musl_sin(((double)v->c->tick * 0.03) + (double)i) * v->rx * 0.018 * (1 - eased));
            y = sy + ((ty - sy) * eased);
            alpha = 0.72 * (1 - (0.38 * eased));
        }
        int size = 1;
        if (v->rx > 28 && ambience_canvas_hash(v->c, 82000 + i) > 0.86) {
            size = 2;
            alpha *= 0.8;
        }
        globe_fill_clip(v, (int)round(x), (int)round(y), size, size, flake, alpha);
    }
}

static void globe_base(struct ambience_canvas *c, double cx, double rx, int base_top, int base_bottom) {
    int top_half = (int)round(rx * 0.88);
    int bottom_half = (int)round(rx * 0.66);
    int mid = (int)round(cx);
    for (int y = base_top; y <= base_bottom; y++) {
        double t = base_bottom > base_top ? (double)(y - base_top) / (double)(base_bottom - base_top) : 0.0;
        int half = (int)round(((double)top_half * (1 - t)) + ((double)bottom_half * t));
        ambience_fill_rect(c, mid - half, y, (half * 2) + 1, 1,
                           ambience_mix((struct ambience_rgba){131, 86, 53, 255}, (struct ambience_rgba){70, 47, 40, 255}, t));
        if (y == base_top || y == base_top + 1) {
            ambience_fill_rect_alpha(c, mid - top_half, y, (top_half * 2) + 1, 1, (struct ambience_rgba){205, 155, 91, 255}, 0.45);
        }
    }
    int label_half = ambience_imax(3, bottom_half / 3);
    int label_y = base_top + ambience_imax(2, (base_bottom - base_top) / 2);
    ambience_fill_rect_alpha(c, mid - label_half, label_y, (label_half * 2) + 1, 1, (struct ambience_rgba){211, 169, 96, 255}, 0.65);
}

static void globe_paint(const struct globe *g, struct ambience_canvas *c) {
    ambience_vertical_gradient(c, (struct ambience_rgba){13, 18, 28, 255}, (struct ambience_rgba){30, 33, 41, 255});
    struct globe_view v = {.c = c, .cx = (double)(c->w - 1) / 2, .cy = (double)c->h * 0.43};
    v.rx = ambience_dmax(7, ambience_dmin((double)c->w * 0.36, (double)c->h * 0.52));
    v.ry = ambience_dmax(7, ambience_dmin((double)c->h * 0.38, (double)c->w * 0.29));
    int base_top = ambience_imin(c->h - 3, (int)round(v.cy + (v.ry * 0.70)));
    int base_bottom = ambience_imin(c->h - 1, base_top + ambience_imax(4, (int)round(v.ry * 0.42)));
    v.dome_bottom = (int)round(v.cy + (v.ry * 0.78));
    double depth_of_snow = ambience_dmax(2, v.ry * (0.14 + (0.08 * ambience_dmin(1.6, g->s.snow_volume))));
    v.surface_base = (double)v.dome_bottom - depth_of_snow;

    int top = (int)floor(v.cy - v.ry);
    int bottom = (int)ceil(v.cy + v.ry);
    int left = (int)floor(v.cx - v.rx);
    int right = (int)ceil(v.cx + v.rx);
    int snow_row = (int)round(v.surface_base);
    for (int y = ambience_imax(0, top); y <= ambience_imin(c->h - 1, bottom); y++) {
        for (int x = ambience_imax(0, left); x <= ambience_imin(c->w - 1, right); x++) {
            if (!globe_inside(&v, x, y)) {
                continue;
            }
            double t = ambience_clamp01(((double)y - (v.cy - v.ry)) / ambience_dmax(1, 2 * v.ry));
            struct ambience_rgba sky = ambience_mix((struct ambience_rgba){31, 52, 78, 255}, (struct ambience_rgba){96, 118, 139, 255}, t);
            if (y >= snow_row) {
                sky = ambience_mix(sky, (struct ambience_rgba){196, 212, 230, 255}, 0.55);
            }
            ambience_paint_px_alpha(c, x, y, sky, 0.88);
        }
    }

    for (int x = ambience_imax(0, left); x <= ambience_imin(c->w - 1, right); x++) {
        double nx = ((double)x - v.cx) / v.rx;
        double lump = (musl_sin(((double)x * 0.31) + (ambience_canvas_hash(c, 9201) * 5.7)) * 1.2) +
                      ((ambience_canvas_hash(c, 9300 + x) - 0.5) * 1.3);
        int surface = (int)round(v.surface_base + (nx * nx * v.ry * 0.06) + lump);
        for (int y = ambience_imax(0, surface); y <= ambience_imin(c->h - 1, v.dome_bottom); y++) {
            if (!globe_inside(&v, x, y)) {
                continue;
            }
            double depth = ambience_clamp01((double)(y - surface) / ambience_dmax(1, (double)(v.dome_bottom - surface)));
            ambience_paint_px_alpha(c, x, y,
                                    ambience_mix((struct ambience_rgba){225, 235, 246, 255}, (struct ambience_rgba){162, 183, 207, 255}, depth),
                                    0.96);
        }
    }

    globe_scene_at(&v, g->s.scene, (double)(int)round(v.surface_base + 1));
    globe_airborne(g, &v);
    int specks = ambience_imax(10, (int)round(v.rx * g->s.snow_volume * 1.5));
    for (int i = 0; i < specks; i++) {
        double x = 0;
        double y = 0;
        globe_settled_at(&v, 900 + i, &x, &y);
        globe_paint_clip(&v, (int)round(x), (int)round(y), (struct ambience_rgba){248, 252, 255, 255}, 0.72);
    }

    // The glass: its rim, and a glint across it.
    struct ambience_rgba rim = {195, 220, 240, 255};
    for (int y = ambience_imax(0, top - 1); y <= ambience_imin(c->h - 1, bottom + 1); y++) {
        for (int x = ambience_imax(0, left - 1); x <= ambience_imin(c->w - 1, right + 1); x++) {
            double dx = ((double)x - v.cx) / v.rx;
            double dy = ((double)y - v.cy) / v.ry;
            double d = (dx * dx) + (dy * dy);
            if (d >= 0.92 && d <= 1.08 && y <= base_top + 1) {
                ambience_paint_px_alpha(c, x, y, rim, 0.42);
            }
        }
    }
    struct ambience_rgba glint = {245, 252, 255, 255};
    for (int i = 0; i < (int)(v.rx * 0.82); i++) {
        int x = (int)round(v.cx - (v.rx * 0.50) + (double)i);
        int y = (int)round(v.cy - (v.ry * 0.58) + (musl_sin((double)i * 0.22) * 1.1));
        globe_paint_clip(&v, x, y, glint, 0.35);
        if (i % 3 == 0) {
            globe_paint_clip(&v, x, y + 1, glint, 0.16);
        }
    }

    globe_base(c, v.cx, v.rx, base_top, base_bottom);
}

static const struct ambience_grid *globe_frame(void *self) {
    struct globe *g = self;
    struct ambience_canvas c = ambience_canvas_over(&g->p);
    if (c.w > 0 && c.h > 0) {
        globe_paint(g, &c);
    }
    return &g->p.grid;
}

// ---- the calls every effect answers

static const void *globe_get_settings(void *self) {
    struct globe *g = self;
    return &g->s;
}

// New settings, and the next shake scheduled if a running globe has none coming.
static void globe_configure(void *self, const void *settings) {
    struct globe *g = self;
    memcpy(&g->s, settings, sizeof g->s);
    const struct ambience_proc *p = &g->p;
    if (globe_lifecycle_of(g) == ambience_lifecycle_running && p->timers[globe_next_shake] <= 0 &&
        p->timers[globe_swirl] <= 0 && p->timers[globe_settle_left] <= 0) {
        globe_schedule_next_shake(g);
    }
}

// The state is the procedural one with whether the globe has ended, ahead of it.
static void globe_put(void *self, struct buf *out) {
    struct globe *g = self;
    ambience_put_u8(out, g->ended ? 1 : 0);
    ambience_proc_put(&g->p, globe_lifecycle_of(g), out);
}

STATUS static enum status globe_get(void *self, struct ambience_wire *in, struct error *err) {
    (void)err; // the envelope's check says what was cut short
    struct globe *g = self;
    bool ended = ambience_get_u8(in) != 0;
    ambience_proc_get(&g->p, in);
    if (!in->bad) {
        g->ended = ended;
    }
    return status_ok;
}

const struct ambience_effect_def ambience_snow_globe = {
    .name = AMBIENCE_S("snow-globe"),
    .ending_terminal = true,
    .knobs = globe_knobs,
    .knob_count = sizeof globe_knobs / sizeof globe_knobs[0],
    .settings_size = sizeof(struct globe_settings),
    .size = sizeof(struct globe),
    .settle = globe_settle,
    .init = globe_init,
    .drop = ambience_proc_drop_self,
    .resize = ambience_proc_resize_self,
    .step = globe_step,
    .frame = globe_frame,
    .trigger = globe_trigger,
    .settings = globe_get_settings,
    .configure = globe_configure,
    .snapshot = globe_put,
    .restore = globe_get,
    .persist = globe_put,
    .restore_persisted = globe_get,
    .entropy = ambience_proc_entropy_self,
    .tick = ambience_proc_tick_self,
    .lifecycle = globe_lifecycle,
    .log = ambience_proc_log_self,
};
