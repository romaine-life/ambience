// Train: a night rail line under a banded sky, crossed now and then by a train (a headlight cue, the
// locomotive and its cars sweeping through, a tail of dust) or a brighter express, with quiet gaps
// when trains are rare, an intro that eases the first cue in and an ending that fades it out (the
// Go's sim/train.go and the train parts of sim/procedural_renderers.go).
#include <string.h>

#include "ambience_internal.h"

struct train_settings {
    double intro_dur, intro_glow;
    double ending_dur, ending_linger, ending_glow;
    double horizon, track_y;
    double loco_len, car_len, cars, train_height, light_glow, smoke;
    double cue_lead, tail_linger;
    double hue, hue_sp, sat, lmin, lmax;
    double pass_p, express_p, quiet_p;
    double pass_dur, express_dur, express_speed_mult, quiet_dur, quiet_mult;
};

#define TRAIN_KNOB(field, ...) AMBIENCE_KNOB(struct train_settings, field, #field, __VA_ARGS__)

static const struct ambience_knob train_knobs[] = {
    TRAIN_KNOB(intro_dur, "intro dur", spawn, "introduction", int, 10, 180, 5, 60, "intro",
               "Ticks spent easing the first headlight cue and rumble into the empty frame."),
    TRAIN_KNOB(intro_glow, "intro glow", spawn, "introduction", float, 0.05, 0.6, 0.01, 0.4, "",
               "Starting fraction of the lead-light glow before the scene settles into rhythm."),
    TRAIN_KNOB(ending_dur, "ending dur", end, "ending", int, 10, 220, 5, 70, "ending",
               "Ticks spent fading any in-flight train and clearing the residual dust."),
    TRAIN_KNOB(ending_linger, "ending linger", end, "ending", int, 0, 160, 5, 24, "",
               "Extra quiet ticks after the last train has cleared the frame."),
    TRAIN_KNOB(ending_glow, "ending glow", end, "ending", float, 0.02, 0.4, 0.01, 0.1, "",
               "Residual headlight or steam glow strength near the end of the outro."),
    TRAIN_KNOB(horizon, "horizon", lever, "scene", float, 0.5, 0.86, 0.01, 0.7, "", "Vertical position of the distant horizon line."),
    TRAIN_KNOB(track_y, "track y", lever, "scene", float, 0.55, 0.92, 0.01, 0.78, "",
               "Vertical position of the rail line that the train rides on."),
    TRAIN_KNOB(loco_len, "loco len", lever, "train", float, 4, 14, 0.5, 7, "", "Length of the locomotive silhouette in grid cells."),
    TRAIN_KNOB(car_len, "car len", lever, "train", float, 3, 14, 0.5, 6, "", "Length of each trailing car silhouette in grid cells."),
    TRAIN_KNOB(cars, "cars", lever, "train", int, 0, 8, 1, 3, "", "Number of trailing cars pulled behind the locomotive."),
    TRAIN_KNOB(train_height, "train height", lever, "train", float, 2, 10, 0.5, 5, "",
               "Visible height of the train silhouette above the rail."),
    TRAIN_KNOB(light_glow, "light glow", lever, "train", float, 0.05, 1, 0.05, 0.45, "",
               "Headlight halo intensity at the front of the locomotive."),
    TRAIN_KNOB(smoke, "smoke", lever, "train", float, 0, 1, 0.05, 0.32, "",
               "Trailing smoke / steam plume drifting up off the locomotive."),
    TRAIN_KNOB(cue_lead, "cue lead", lever, "rhythm", int, 0, 60, 1, 14, "",
               "Ticks of distant headlight / vibration cue before the locomotive enters the frame."),
    TRAIN_KNOB(tail_linger, "tail linger", lever, "rhythm", int, 0, 60, 1, 12, "",
               "Ticks of residual dust or steam glow after the last car clears the frame."),
    TRAIN_KNOB(hue, "hue", lever, "color", float, 0, 360, 1, 220, "",
               "Base sky hue. Lower values lean dawn pinks; higher values lean deeper blue."),
    TRAIN_KNOB(hue_sp, "hue spread", lever, "color", float, 0, 30, 1, 18, "", "Variation between sky bands and trackside terrain."),
    TRAIN_KNOB(sat, "saturation", lever, "color", float, 0.05, 0.7, 0.01, 0.42, "", "Overall scene saturation."),
    TRAIN_KNOB(lmin, "light min", lever, "color", float, 0.05, 0.5, 0.01, 0.1, "",
               "Minimum lightness used for shadows and trackside silhouette."),
    TRAIN_KNOB(lmax, "light max", lever, "color", float, 0.25, 0.95, 0.01, 0.78, "",
               "Maximum lightness used for sky glow and headlight halo."),
    TRAIN_KNOB(pass_p, "pass", event, "", float, 0, 0.02, 0.0005, 0, "pass",
               "Per-tick chance of an ordinary train passing through the frame."),
    TRAIN_KNOB(express_p, "express", event, "", float, 0, 0.02, 0.0005, 0, "express",
               "Per-tick chance of a brighter, faster express crossing the frame."),
    TRAIN_KNOB(quiet_p, "quiet gap", event, "", float, 0, 0.02, 0.0005, 0, "quiet-gap",
               "Per-tick chance of a long quiet window where passes are rare."),
    TRAIN_KNOB(pass_dur, "pass dur", event_mod, "pass", int, 40, 400, 5, 160, "",
               "Total duration of a pass: cue, sweep, and tail combined."),
    TRAIN_KNOB(express_dur, "express dur", event_mod, "express", int, 30, 320, 5, 110, "", "Total duration of an express crossing."),
    TRAIN_KNOB(express_speed_mult, "express x", event_mod, "express", float, 1.05, 3, 0.05, 1.7, "",
               "Headlight and smoke intensity multiplier applied during an express."),
    TRAIN_KNOB(quiet_dur, "quiet dur", event_mod, "quiet-gap", int, 50, 800, 10, 240, "", "Duration of the quiet-gap window."),
    TRAIN_KNOB(quiet_mult, "quiet x", event_mod, "quiet-gap", float, 0.0, 1, 0.05, 0.15, "",
               "Probability multiplier applied to pass and express odds while quiet-gap is active."),
};

#define TRAIN_DEF(field) \
    ambience_knob_default(train_knobs, sizeof train_knobs / sizeof train_knobs[0], offsetof(struct train_settings, field))
#define TRAIN_POSITIVE(s, field)       \
    if ((s)->field <= 0) {             \
        (s)->field = TRAIN_DEF(field); \
    }
#define TRAIN_NOT_NEGATIVE(s, field) \
    if ((s)->field < 0) {            \
        (s)->field = 0;              \
    }

// The Go's mergeTrainDefaults.
static void train_settle(void *settings) {
    struct train_settings *s = settings;
    TRAIN_POSITIVE(s, intro_dur)
    s->intro_glow = ambience_clamp01(s->intro_glow);
    TRAIN_POSITIVE(s, ending_dur)
    TRAIN_NOT_NEGATIVE(s, ending_linger)
    s->ending_glow = ambience_clamp01(s->ending_glow);
    TRAIN_POSITIVE(s, horizon)
    TRAIN_POSITIVE(s, track_y)
    if (s->track_y < s->horizon) {
        s->track_y = s->horizon + 0.04;
    }
    TRAIN_POSITIVE(s, loco_len)
    TRAIN_POSITIVE(s, car_len)
    TRAIN_NOT_NEGATIVE(s, cars)
    TRAIN_POSITIVE(s, train_height)
    TRAIN_POSITIVE(s, light_glow)
    TRAIN_NOT_NEGATIVE(s, smoke)
    TRAIN_NOT_NEGATIVE(s, cue_lead)
    TRAIN_NOT_NEGATIVE(s, tail_linger)
    TRAIN_NOT_NEGATIVE(s, hue_sp)
    TRAIN_POSITIVE(s, sat)
    TRAIN_POSITIVE(s, lmin)
    TRAIN_POSITIVE(s, lmax)
    if (s->lmax < s->lmin) {
        double t = s->lmin;
        s->lmin = s->lmax;
        s->lmax = t;
    }
    TRAIN_POSITIVE(s, pass_dur)
    TRAIN_POSITIVE(s, express_dur)
    TRAIN_POSITIVE(s, express_speed_mult)
    TRAIN_POSITIVE(s, quiet_dur)
    TRAIN_NOT_NEGATIVE(s, quiet_mult)
}

enum train_timer { train_intro, train_ending, train_pass, train_express, train_quiet };
enum train_value { train_pass_total, train_pass_dir, train_express_total, train_express_dir, train_intro_total, train_ending_total };

struct train {
    struct ambience_proc p;
    struct train_settings s;
};

static void train_init(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings) {
    struct train *t = self;
    ambience_proc_init(&t->p, a, w, h, seed);
    memcpy(&t->s, settings, sizeof t->s);
}

static double train_pick_direction(struct ambience_proc *p) {
    return ambience_rng_float(&p->rng) < 0.5 ? -1.0 : 1.0;
}

static void train_forget(struct ambience_proc *p, enum train_value total, enum train_value dir) {
    ambience_proc_unset(p, total);
    ambience_proc_unset(p, dir);
}

// A pass and an express each cancel the other.
static void train_start_pass(struct train *t, const char *verb) {
    struct ambience_proc *p = &t->p;
    p->timers[train_pass] = ambience_jitter_int(&p->rng, ambience_proc_int(t->s.pass_dur), 0.18);
    p->timers[train_express] = 0;
    ambience_proc_set(p, train_pass_total, p->timers[train_pass]);
    double dir = train_pick_direction(p);
    ambience_proc_set(p, train_pass_dir, dir);
    train_forget(p, train_express_total, train_express_dir);
    ambience_log_add(&p->log, p->tick, STR("pass"), "%s (dur=%d, dir=%+0.0f)", verb, p->timers[train_pass], dir);
}

static void train_start_express(struct train *t, const char *verb) {
    struct ambience_proc *p = &t->p;
    p->timers[train_express] = ambience_jitter_int(&p->rng, ambience_proc_int(t->s.express_dur), 0.18);
    p->timers[train_pass] = 0;
    ambience_proc_set(p, train_express_total, p->timers[train_express]);
    double dir = train_pick_direction(p);
    ambience_proc_set(p, train_express_dir, dir);
    train_forget(p, train_pass_total, train_pass_dir);
    ambience_log_add(&p->log, p->tick, STR("express"), "%s (dur=%d, dir=%+0.0f)", verb, p->timers[train_express], dir);
}

static void train_start_quiet(struct train *t, const char *verb) {
    struct ambience_proc *p = &t->p;
    p->timers[train_quiet] = ambience_jitter_int(&p->rng, ambience_proc_int(t->s.quiet_dur), 0.25);
    ambience_log_add(&p->log, p->tick, STR("quiet-gap"), "%s (dur=%d, x%.2f)", verb, p->timers[train_quiet], t->s.quiet_mult);
}

// An intro or an ending clears every train and gap.
static void train_clear(struct ambience_proc *p) {
    p->timers[train_pass] = 0;
    p->timers[train_express] = 0;
    p->timers[train_quiet] = 0;
    train_forget(p, train_pass_total, train_pass_dir);
    train_forget(p, train_express_total, train_express_dir);
}

static bool train_trigger(void *self, str name) {
    struct train *t = self;
    struct ambience_proc *p = &t->p;
    if (str_eq(name, STR("pass"))) {
        train_start_pass(t, "triggered");
    } else if (str_eq(name, STR("express"))) {
        train_start_express(t, "triggered");
    } else if (str_eq(name, STR("quiet-gap"))) {
        train_start_quiet(t, "triggered");
    } else if (str_eq(name, STR("intro"))) {
        train_clear(p);
        p->timers[train_ending] = 0;
        p->timers[train_intro] = ambience_proc_int(t->s.intro_dur);
        ambience_proc_set(p, train_intro_total, p->timers[train_intro]);
        ambience_log_add(&p->log, p->tick, STR("intro"), "started (dur=%d, glow=%.2f)", p->timers[train_intro], t->s.intro_glow);
    } else if (str_eq(name, STR("ending"))) {
        p->timers[train_intro] = 0;
        train_clear(p);
        int total = ambience_proc_ending_total(t->s.ending_dur, t->s.ending_linger);
        p->timers[train_ending] = total;
        ambience_proc_set(p, train_ending_total, total);
        ambience_log_add(&p->log, p->tick, STR("ending"), "started (fade=%d, linger=%d)", ambience_proc_int(t->s.ending_dur),
                         ambience_proc_int(t->s.ending_linger));
    } else {
        return false;
    }
    return true;
}

static void train_step(void *self) {
    struct train *t = self;
    struct ambience_proc *p = &t->p;
    const struct train_settings *s = &t->s;
    ambience_proc_advance(p);
    if (p->timers[train_pass] <= 0) {
        train_forget(p, train_pass_total, train_pass_dir);
    }
    if (p->timers[train_express] <= 0) {
        train_forget(p, train_express_total, train_express_dir);
    }
    if (p->timers[train_intro] <= 0) {
        ambience_proc_unset(p, train_intro_total);
    }
    if (p->timers[train_ending] <= 0) {
        ambience_proc_unset(p, train_ending_total);
    }
    if (p->timers[train_intro] > 0 || p->timers[train_ending] > 0) {
        return;
    }
    bool quiet = p->timers[train_quiet] > 0;
    double quiet_mult = quiet ? s->quiet_mult : 1.0;
    if (p->timers[train_pass] <= 0 && p->timers[train_express] <= 0 && s->pass_p > 0 &&
        ambience_rng_float(&p->rng) < s->pass_p * quiet_mult) {
        train_start_pass(t, "started");
    }
    if (p->timers[train_pass] <= 0 && p->timers[train_express] <= 0 && s->express_p > 0 &&
        ambience_rng_float(&p->rng) < s->express_p * quiet_mult) {
        train_start_express(t, "started");
    }
    if (!quiet && s->quiet_p > 0 && ambience_rng_float(&p->rng) < s->quiet_p) {
        train_start_quiet(t, "started");
    }
}

static enum ambience_lifecycle train_lifecycle(void *self) {
    struct train *t = self;
    if (t->p.timers[train_intro] > 0) {
        return ambience_lifecycle_intro;
    }
    if (t->p.timers[train_ending] > 0) {
        return ambience_lifecycle_ending;
    }
    return ambience_lifecycle_running;
}

// ---- painting

static int train_iabs(int v) {
    return v < 0 ? -v : v;
}

static double train_lifecycle_level(const struct train *t) {
    const struct ambience_proc *p = &t->p;
    const struct train_settings *s = &t->s;
    double level = 1.0;
    if (p->timers[train_intro] > 0) {
        int total = (int)round(ambience_proc_value(p, train_intro_total, s->intro_dur));
        level *= s->intro_glow + ((1 - s->intro_glow) * ambience_phase_progress(total, p->timers[train_intro]));
    }
    if (p->timers[train_ending] > 0) {
        int total = (int)round(ambience_proc_value(p, train_ending_total, s->ending_dur + s->ending_linger));
        level *= 1 - ((1 - s->ending_glow) * ambience_phase_progress(total, p->timers[train_ending]));
    }
    return ambience_dmax(0.04, level);
}

// The headlight glowing at the edge the train will come in from.
static void train_cue(const struct train *t, struct ambience_canvas *c, int track_y, double dir, double progress, double intensity,
                      bool express) {
    const struct train_settings *s = &t->s;
    double alpha = ambience_clamp01((s->intro_glow + ((1 - s->intro_glow) * progress)) * s->light_glow * intensity);
    if (express) {
        alpha *= 1.25;
    }
    double edge_x = dir < 0 ? (double)(c->w + 2) : -2.0;
    double cx = dir < 0 ? edge_x - 6 - (progress * 4) : edge_x + 6 + (progress * 4);
    struct ambience_rgba glow = ambience_hsl(42, 0.75, 0.72);
    for (int y = -2; y <= 2; y++) {
        for (int x = -6; x <= 6; x++) {
            if (train_iabs(x) + train_iabs(y) <= 7) {
                ambience_paint_px_alpha(c, (int)round(cx + (double)x), track_y - 1 + y, glow, alpha * 0.35);
            }
        }
    }
}

// Dust settling where the train left the frame.
static void train_tail(const struct train *t, struct ambience_canvas *c, int track_y, double dir, double progress, double intensity,
                       bool express) {
    const struct train_settings *s = &t->s;
    double fade = (1 - progress) * intensity * (express ? 1.2 : 0.9);
    int exit_x = dir < 0 ? 3 : c->w - 4;
    struct ambience_rgba dust = ambience_hsl(s->hue + s->hue_sp, s->sat * 0.32, s->lmax * 0.7);
    for (int i = 0; i < 5; i++) {
        double x = (double)exit_x - (dir * (((double)i * 1.6) + (progress * 5)));
        double y = (double)(track_y - 1) - ((double)i * 1.2) + (musl_sin(((double)c->tick * 0.18) + ((double)i * 1.1)) * 1.1);
        ambience_paint_px_alpha(c, (int)round(x), (int)round(y), dust,
                                ambience_clamp01((0.18 + (s->smoke * 0.22)) * fade * (1 - ((double)i / 6))));
    }
}

struct train_shape {
    int track_y, head_x, cars, loco_len, car_len;
    double dir, intensity;
    bool express;
};

static void train_body(const struct train *t, struct ambience_canvas *c, const struct train_shape *b) {
    const struct train_settings *s = &t->s;
    double dir = b->dir;
    int head_x = b->head_x;
    int loco_len = b->loco_len;
    int car_len = b->car_len;
    double intensity = b->intensity;
    int train_h = ambience_imax(2, (int)round(s->train_height));
    int base_y = b->track_y - 1;
    int top_y = base_y - train_h + 1;
    struct ambience_rgba hull = ambience_hsl(s->hue + 200, s->sat * 0.24, s->lmin + 0.04);
    struct ambience_rgba cab = ambience_hsl(s->hue + 210, s->sat * 0.18, s->lmin * 0.85);
    struct ambience_rgba trim = ambience_hsl(b->express ? 14.0 : 28.0, 0.38, s->lmax * 0.6);
    struct ambience_rgba window = ambience_hsl(48, 0.7, s->lmax * 0.95);
    struct ambience_rgba wheel = ambience_hsl(0, 0, 0.06);
    int idir = (int)dir;
    int loco_back = head_x - (idir * loco_len) + idir;
    int loco_left = ambience_imin(head_x, loco_back);
    int loco_right = ambience_imax(head_x, loco_back);
    ambience_fill_rect_alpha(c, loco_left, top_y, loco_len, train_h, hull, 0.96);
    int cab_len = ambience_imax(2, (int)round((double)loco_len * 0.45));
    int cab_x = dir < 0 ? loco_right - cab_len + 1 : loco_left;
    ambience_fill_rect_alpha(c, cab_x, top_y, cab_len, train_h, cab, 0.95);
    if (train_h >= 3) {
        int win_x = dir > 0 ? cab_x + ambience_imax(0, cab_len - 2) : cab_x + 1;
        ambience_paint_px_alpha(c, win_x, top_y + 1, window, 0.9 * intensity);
    }
    ambience_fill_rect_alpha(c, loco_left, base_y - 1, loco_len, 1, trim, 0.7);
    int stack_x = dir < 0 ? loco_left + 1 : loco_right - 1;
    ambience_paint_px_alpha(c, stack_x, top_y - 1, cab, 0.95);
    ambience_paint_px_alpha(c, head_x, base_y, trim, 0.85);
    for (int i = 0; i < loco_len; i += 2) {
        ambience_paint_px_alpha(c, loco_left + i, base_y + 1, wheel, 0.85);
    }
    int headlight_y = top_y + ambience_imax(0, (int)floor((double)train_h * 0.55));
    struct ambience_rgba light = ambience_hsl(54, 0.78, 0.72);
    ambience_paint_px_alpha(c, head_x, headlight_y, light, 0.9 * intensity);
    double halo = ambience_clamp01(s->light_glow * intensity);
    if (b->express) {
        halo *= 1.35;
    }
    for (int y = -2; y <= 2; y++) {
        for (int x = -5; x <= 5; x++) {
            if (train_iabs(x) + train_iabs(y) <= 6) {
                ambience_paint_px_alpha(c, head_x + x, headlight_y + y, light, halo * 0.25);
            }
        }
    }
    struct ambience_rgba smoke = ambience_hsl(0, 0, 0.74);
    for (int i = 0; i < 6; i++) {
        double x = (double)stack_x - (dir * (((double)i * 1.4) + 0.5));
        double y = (double)(top_y - 1) - ((double)i * 0.9) + (musl_sin(((double)c->tick * 0.19) + ((double)i * 0.6)) * 0.7);
        ambience_paint_px_alpha(c, (int)round(x), (int)round(y), smoke,
                                ambience_clamp01(s->smoke * intensity * (1 - ((double)i / 7)) * 0.55));
    }
    int car_h = ambience_imax(2, train_h - 1);
    for (int i = 0; i < b->cars; i++) {
        int anchor = dir < 0 ? loco_right + 1 + (i * (car_len + 1)) : loco_left - 1 - (i * (car_len + 1));
        int car_left = dir < 0 ? anchor : anchor - car_len + 1;
        int car_top = base_y - car_h + 1;
        double odd = (double)(i % 2);
        struct ambience_rgba car = ambience_hsl(s->hue + 196 + (odd * -8), s->sat * 0.22, s->lmin + 0.06 + (odd * 0.02));
        ambience_fill_rect_alpha(c, car_left, car_top, car_len, car_h, car, 0.95);
        ambience_fill_rect_alpha(c, car_left, base_y - 1, car_len, 1, trim, 0.55);
        for (int wx = 1; wx < car_len - 1; wx += 2) {
            ambience_paint_px_alpha(c, car_left + wx, car_top, window, 0.7 * intensity);
        }
        for (int wx = 0; wx < car_len; wx += 2) {
            ambience_paint_px_alpha(c, car_left + wx, base_y + 1, wheel, 0.85);
        }
    }
}

static void train_paint(const struct train *t, struct ambience_canvas *c) {
    const struct ambience_proc *p = &t->p;
    const struct train_settings *s = &t->s;
    ambience_vertical_gradient(c, ambience_hsl(s->hue, s->sat * 0.52, s->lmin + 0.02),
                               ambience_hsl(s->hue + s->hue_sp, s->sat * 0.26, s->lmin + 0.06));
    int horizon = (int)floor((double)c->h * s->horizon);
    int track_y = (int)floor((double)c->h * s->track_y);
    for (int y = horizon; y < c->h; y++) {
        double depth = (double)(y - horizon) / ambience_dmax(1, (double)(c->h - horizon));
        ambience_fill_rect(c, 0, y, c->w, 1, ambience_hsl(s->hue + (s->hue_sp * 0.8), s->sat * 0.18, s->lmin * (0.65 + (depth * 0.35))));
    }
    ambience_fill_rect(c, 0, track_y, c->w, 1, ambience_hsl(32, 0.3, 0.35));
    ambience_fill_rect(c, 0, track_y + 2, c->w, 1, ambience_hsl(24, 0.22, 0.18));
    struct ambience_rgba sleeper = ambience_hsl(26, 0.2, 0.14);
    for (int x = 0; x < c->w; x += 4) {
        ambience_fill_rect(c, x, track_y + 1, 2, 2, sleeper);
    }
    double level = train_lifecycle_level(t);
    if (p->timers[train_ending] > 0) {
        ambience_fill_rect_alpha(c, (c->w / 2) - 4, track_y - 1, 8, 1, ambience_hsl(36, 0.4, s->lmax * 0.85),
                                 level * s->ending_glow * 0.33);
    }
    int left = 0;
    int total = 0;
    double dir = 1.0;
    bool express = false;
    if (p->timers[train_express] > 0) {
        express = true;
        left = p->timers[train_express];
        total = (int)round(ambience_proc_value(p, train_express_total, s->express_dur));
        dir = ambience_proc_value(p, train_express_dir, 1);
    } else if (p->timers[train_pass] > 0) {
        left = p->timers[train_pass];
        total = (int)round(ambience_proc_value(p, train_pass_total, s->pass_dur));
        dir = ambience_proc_value(p, train_pass_dir, 1);
    } else {
        return;
    }
    int elapsed = total - left;
    int cue_lead = ambience_imax(0, (int)round(s->cue_lead));
    int tail_linger = ambience_imax(0, (int)round(s->tail_linger));
    int movement = ambience_imax(1, total - cue_lead - tail_linger);
    double intensity = level * (express ? s->express_speed_mult : 1.0);
    if (elapsed < cue_lead) {
        double progress = ambience_clamp01((double)elapsed / ambience_dmax(1, (double)ambience_imax(1, cue_lead)));
        train_cue(t, c, track_y, dir, progress, intensity, express);
        return;
    }
    if (elapsed >= cue_lead + movement) {
        double progress = ambience_clamp01((double)(elapsed - cue_lead - movement) / ambience_dmax(1, (double)ambience_imax(1, tail_linger)));
        train_tail(t, c, track_y, dir, progress, intensity, express);
        return;
    }
    double moved = (double)(elapsed - cue_lead) / ambience_dmax(1, (double)movement);
    struct train_shape b = {
        .track_y = track_y,
        .cars = ambience_imax(0, (int)round(s->cars)),
        .loco_len = ambience_imax(3, (int)round(s->loco_len)),
        .car_len = ambience_imax(2, (int)round(s->car_len)),
        .dir = dir,
        .intensity = intensity,
        .express = express,
    };
    int total_len = b.loco_len + (b.cars * (b.car_len + 1));
    int span = c->w + total_len + 4;
    double travel = (double)(-total_len - 2) + ((double)span * moved);
    double head_x = dir < 0 ? (double)(c->w - 1) - travel : travel;
    b.head_x = (int)round(head_x);
    train_body(t, c, &b);
}

static const struct ambience_grid *train_frame(void *self) {
    struct train *t = self;
    struct ambience_canvas c = ambience_canvas_over(&t->p);
    if (c.w > 0 && c.h > 0) {
        train_paint(t, &c);
    }
    return &t->p.grid;
}

// ---- the calls every effect answers

static const void *train_get_settings(void *self) {
    struct train *t = self;
    return &t->s;
}

static void train_configure(void *self, const void *settings) {
    struct train *t = self;
    memcpy(&t->s, settings, sizeof t->s);
}

static void train_put(void *self, struct buf *out) {
    struct train *t = self;
    ambience_proc_put(&t->p, train_lifecycle(self), out);
}

const struct ambience_effect_def ambience_train = {
    .name = AMBIENCE_S("train"),
    .knobs = train_knobs,
    .knob_count = sizeof train_knobs / sizeof train_knobs[0],
    .settings_size = sizeof(struct train_settings),
    .size = sizeof(struct train),
    .settle = train_settle,
    .init = train_init,
    .drop = ambience_proc_drop_self,
    .resize = ambience_proc_resize_self,
    .step = train_step,
    .frame = train_frame,
    .trigger = train_trigger,
    .settings = train_get_settings,
    .configure = train_configure,
    .snapshot = train_put,
    .restore = ambience_proc_get_self,
    .persist = train_put,
    .restore_persisted = ambience_proc_get_self,
    .entropy = ambience_proc_entropy_self,
    .tick = ambience_proc_tick_self,
    .lifecycle = train_lifecycle,
    .log = ambience_proc_log_self,
};
