// Windmill: a dark mill on a hill against a dusk sky, its four blades turning, with gusts that spin
// them faster and lulls that slow them, an intro that starts them turning and an ending that coasts
// them to a stop (the Go's sim/windmill.go and the windmill parts of
// sim/procedural_renderers.go).
#include <string.h>

#include "ambience_internal.h"

struct mill_settings {
    double intro_dur, intro_turn;
    double ending_dur, ending_linger, ending_turn;
    double turn_speed, blade_len, blade_width, tower_height, tower_width, horizon, glow;
    double hue, hue_sp, sat, lmin, lmax;
    double gust_p, lull_p;
    double gust_dur, gust_mult, lull_dur, lull_mult;
};

#define MILL_KNOB(field, ...) AMBIENCE_KNOB(struct mill_settings, field, #field, __VA_ARGS__)

static const struct ambience_knob mill_knobs[] = {
    MILL_KNOB(intro_dur, "intro dur", spawn, "introduction", int, 10, 180, 5, 45, "intro",
              "Ticks spent easing the blades from stillness into a readable turn."),
    MILL_KNOB(intro_turn, "intro turn", spawn, "introduction", float, 0.02, 0.5, 0.01, 0.12, "",
              "Starting fraction of the final rotation speed before the mill settles into motion."),
    MILL_KNOB(ending_dur, "ending dur", end, "ending", int, 10, 220, 5, 60, "ending",
              "Ticks spent coasting the blades back down toward stillness."),
    MILL_KNOB(ending_linger, "ending linger", end, "ending", int, 0, 160, 5, 20, "",
              "Extra quiet ticks after the blades have mostly stopped."),
    MILL_KNOB(ending_turn, "ending turn", end, "ending", float, 0.01, 0.35, 0.01, 0.05, "", "Residual blade motion near the end of the outro."),
    MILL_KNOB(turn_speed, "turn speed", lever, "mill", float, 0.02, 0.25, 0.01, 0.08, "", "Base blade rotation speed."),
    MILL_KNOB(blade_len, "blade len", lever, "mill", float, 6, 22, 0.5, 14, "", "Length of the windmill blades."),
    MILL_KNOB(blade_width, "blade width", lever, "mill", float, 0.5, 4, 0.1, 1.8, "", "Thickness of each blade arm."),
    MILL_KNOB(tower_height, "tower height", lever, "mill", float, 10, 30, 0.5, 20, "", "Height of the windmill tower above the hill."),
    MILL_KNOB(tower_width, "tower width", lever, "mill", float, 3, 10, 0.5, 6, "", "Width of the windmill tower silhouette."),
    MILL_KNOB(horizon, "horizon", lever, "mill", float, 0.56, 0.86, 0.01, 0.72, "", "Height of the ground line and hill in frame."),
    MILL_KNOB(glow, "glow", lever, "mill", float, 0.02, 0.5, 0.01, 0.18, "", "Strength of the dusk haze and tiny warm window glow."),
    MILL_KNOB(hue, "hue", lever, "color", float, 10, 240, 1, 28, "", "Base sky hue spanning cool night blues through warm dusk."),
    MILL_KNOB(hue_sp, "hue spread", lever, "color", float, 0, 28, 1, 18, "", "Variation between the upper sky and the horizon glow."),
    MILL_KNOB(sat, "saturation", lever, "color", float, 0.05, 0.7, 0.01, 0.42, "", "Overall sky and glow saturation."),
    MILL_KNOB(lmin, "light min", lever, "color", float, 0.05, 0.5, 0.01, 0.18, "",
              "Minimum lightness used for the upper sky and dark ground."),
    MILL_KNOB(lmax, "light max", lever, "color", float, 0.25, 0.95, 0.01, 0.82, "", "Maximum lightness used for the horizon and glow."),
    MILL_KNOB(gust_p, "gust", event, "", float, 0, 0.02, 0.0005, 0, "gust", "Per-tick chance of the blades briefly spinning faster."),
    MILL_KNOB(lull_p, "lull", event, "", float, 0, 0.02, 0.0005, 0, "lull", "Per-tick chance of the wind settling into a slower turn."),
    MILL_KNOB(gust_dur, "gust dur", event_mod, "gust", int, 10, 220, 5, 50, "", "Duration of a faster-turning gust."),
    MILL_KNOB(gust_mult, "gust x", event_mod, "gust", float, 1.05, 3, 0.05, 1.9, "", "Rotation multiplier applied during a gust."),
    MILL_KNOB(lull_dur, "lull dur", event_mod, "lull", int, 10, 220, 5, 72, "", "Duration of the calmer slower-turning window."),
    MILL_KNOB(lull_mult, "lull x", event_mod, "lull", float, 0.1, 1, 0.05, 0.45, "", "Rotation multiplier applied while lull is active."),
};

#define MILL_DEF(field) ambience_knob_default(mill_knobs, sizeof mill_knobs / sizeof mill_knobs[0], offsetof(struct mill_settings, field))
#define MILL_POSITIVE(s, field)       \
    if ((s)->field <= 0) {            \
        (s)->field = MILL_DEF(field); \
    }

// The Go's mergeWindmillDefaults.
static void mill_settle(void *settings) {
    struct mill_settings *s = settings;
    MILL_POSITIVE(s, intro_dur)
    s->intro_turn = ambience_clamp01(s->intro_turn);
    MILL_POSITIVE(s, ending_dur)
    if (s->ending_linger < 0) {
        s->ending_linger = 0;
    }
    s->ending_turn = ambience_clamp01(s->ending_turn);
    MILL_POSITIVE(s, turn_speed)
    MILL_POSITIVE(s, blade_len)
    MILL_POSITIVE(s, blade_width)
    MILL_POSITIVE(s, tower_height)
    MILL_POSITIVE(s, tower_width)
    MILL_POSITIVE(s, horizon)
    MILL_POSITIVE(s, glow)
    if (s->hue == 0) {
        s->hue = MILL_DEF(hue);
    }
    if (s->hue_sp < 0) {
        s->hue_sp = 0;
    }
    MILL_POSITIVE(s, sat)
    MILL_POSITIVE(s, lmin)
    MILL_POSITIVE(s, lmax)
    if (s->lmax < s->lmin) {
        double t = s->lmin;
        s->lmin = s->lmax;
        s->lmax = t;
    }
    MILL_POSITIVE(s, gust_dur)
    MILL_POSITIVE(s, gust_mult)
    MILL_POSITIVE(s, lull_dur)
    MILL_POSITIVE(s, lull_mult)
}

enum mill_timer { mill_intro, mill_ending, mill_gust, mill_lull };
enum mill_value { mill_gust_gain, mill_intro_total, mill_ending_total };

struct mill {
    struct ambience_proc p;
    struct mill_settings s;
};

static void mill_init(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings) {
    struct mill *m = self;
    ambience_proc_init(&m->p, a, w, h, seed);
    memcpy(&m->s, settings, sizeof m->s);
}

static void mill_start_gust(struct mill *m, const char *verb) {
    struct ambience_proc *p = &m->p;
    p->timers[mill_gust] = ambience_jitter_int(&p->rng, ambience_proc_int(m->s.gust_dur), 0.3);
    double gain = m->s.gust_mult * (0.75 + (ambience_rng_float(&p->rng) * 0.45));
    ambience_proc_set(p, mill_gust_gain, gain);
    ambience_log_add(&p->log, p->tick, STR("gust"), "%s (dur=%d, x%.2f)", verb, p->timers[mill_gust], gain);
}

static void mill_start_lull(struct mill *m, const char *verb) {
    struct ambience_proc *p = &m->p;
    p->timers[mill_lull] = ambience_jitter_int(&p->rng, ambience_proc_int(m->s.lull_dur), 0.3);
    ambience_log_add(&p->log, p->tick, STR("lull"), "%s (dur=%d, x%.2f)", verb, p->timers[mill_lull], m->s.lull_mult);
}

static bool mill_trigger(void *self, str name) {
    struct mill *m = self;
    struct ambience_proc *p = &m->p;
    if (str_eq(name, STR("gust"))) {
        mill_start_gust(m, "triggered");
    } else if (str_eq(name, STR("lull"))) {
        mill_start_lull(m, "triggered");
    } else if (str_eq(name, STR("intro"))) {
        p->timers[mill_gust] = 0;
        p->timers[mill_lull] = 0;
        p->timers[mill_ending] = 0;
        ambience_proc_set(p, mill_gust_gain, 1);
        p->timers[mill_intro] = ambience_proc_int(m->s.intro_dur);
        ambience_proc_set(p, mill_intro_total, p->timers[mill_intro]);
        ambience_log_add(&p->log, p->tick, STR("intro"), "started (dur=%d, turn=%.2f)", p->timers[mill_intro], m->s.intro_turn);
    } else if (str_eq(name, STR("ending"))) {
        p->timers[mill_intro] = 0;
        p->timers[mill_gust] = 0;
        p->timers[mill_lull] = 0;
        ambience_proc_set(p, mill_gust_gain, 1);
        int total = ambience_proc_ending_total(m->s.ending_dur, m->s.ending_linger);
        p->timers[mill_ending] = total;
        ambience_proc_set(p, mill_ending_total, total);
        ambience_log_add(&p->log, p->tick, STR("ending"), "started (fade=%d, linger=%d)", ambience_proc_int(m->s.ending_dur),
                         ambience_proc_int(m->s.ending_linger));
    } else {
        return false;
    }
    return true;
}

static void mill_step(void *self) {
    struct mill *m = self;
    struct ambience_proc *p = &m->p;
    const struct mill_settings *s = &m->s;
    ambience_proc_advance(p);
    if (p->timers[mill_gust] <= 0) {
        ambience_proc_set(p, mill_gust_gain, 1);
    }
    if (p->timers[mill_intro] <= 0) {
        ambience_proc_unset(p, mill_intro_total);
    }
    if (p->timers[mill_ending] <= 0) {
        ambience_proc_unset(p, mill_ending_total);
    }
    if (p->timers[mill_intro] > 0 || p->timers[mill_ending] > 0) {
        return;
    }
    if (p->timers[mill_gust] <= 0 && s->gust_p > 0 && ambience_rng_float(&p->rng) < s->gust_p) {
        mill_start_gust(m, "started");
    }
    if (p->timers[mill_lull] <= 0 && s->lull_p > 0 && ambience_rng_float(&p->rng) < s->lull_p) {
        mill_start_lull(m, "started");
    }
}

static enum ambience_lifecycle mill_lifecycle(void *self) {
    struct mill *m = self;
    if (m->p.timers[mill_intro] > 0) {
        return ambience_lifecycle_intro;
    }
    if (m->p.timers[mill_ending] > 0) {
        return ambience_lifecycle_ending;
    }
    return ambience_lifecycle_running;
}

// ---- painting

// How fast the blades turn, as a fraction of the setting: a gust raises it, a lull lowers it, and
// the intro and ending scale it. The blades' angle is the tick times this, so a change of rate
// swings them as well as speeding them, as the Go's does.
static double mill_rotation(const struct mill *m) {
    const struct ambience_proc *p = &m->p;
    const struct mill_settings *s = &m->s;
    double level = 1.0;
    if (p->timers[mill_gust] > 0) {
        level *= ambience_proc_value(p, mill_gust_gain, s->gust_mult);
    }
    if (p->timers[mill_lull] > 0) {
        level *= s->lull_mult;
    }
    if (p->timers[mill_intro] > 0) {
        int total = (int)round(ambience_proc_value(p, mill_intro_total, s->intro_dur));
        level *= s->intro_turn + ((1 - s->intro_turn) * ambience_phase_progress(total, p->timers[mill_intro]));
    }
    if (p->timers[mill_ending] > 0) {
        int total = (int)round(ambience_proc_value(p, mill_ending_total, s->ending_dur + s->ending_linger));
        level *= 1 - ((1 - s->ending_turn) * ambience_phase_progress(total, p->timers[mill_ending]));
    }
    return ambience_dmax(0.03, level);
}

static void mill_blades(const struct mill *m, struct ambience_canvas *c, int cx, int hub_y) {
    const struct mill_settings *s = &m->s;
    double angle = ((double)c->tick * s->turn_speed * mill_rotation(m)) + (AMBIENCE_PI * 0.08);
    int length = ambience_imax(5, (int)round(s->blade_len));
    struct ambience_rgba blade = ambience_hsl(s->hue + 210, s->sat * 0.08, 0.13);
    for (int b = 0; b < 4; b++) {
        double a = angle + ((double)b * AMBIENCE_PI / 2);
        double ca = musl_cos(a);
        double sa = musl_sin(a);
        double px = -sa;
        double py = ca * 0.88;
        for (int d = 0; d < length; d++) {
            double fade = 1 - ((double)d / ambience_dmax(1, (double)length));
            double bx = (double)cx + (ca * (double)d);
            double by = (double)hub_y + (sa * (double)d * 0.88);
            int half = ambience_imax(0, (int)round(s->blade_width * fade * 0.55));
            for (int spread = -half; spread <= half; spread++) {
                ambience_paint_px(c, (int)round(bx + (px * (double)spread * 0.7)), (int)round(by + (py * (double)spread * 0.7)), blade);
            }
        }
    }
}

static void mill_paint(const struct mill *m, struct ambience_canvas *c) {
    const struct mill_settings *s = &m->s;
    double span = s->lmax - s->lmin;
    struct ambience_rgba top = ambience_hsl(s->hue + 210, s->sat * 0.5, s->lmin * 0.95);
    struct ambience_rgba mid = ambience_hsl(s->hue + 248, s->sat * 0.42, s->lmin + (span * 0.32));
    struct ambience_rgba low = ambience_hsl(s->hue, s->sat * 0.82, s->lmin + (span * 0.78));
    for (int y = 0; y < c->h; y++) {
        double t = (double)y / ambience_dmax(1, (double)(c->h - 1));
        ambience_fill_rect(c, 0, y, c->w, 1, t < 0.58 ? ambience_mix(top, mid, t / 0.58) : ambience_mix(mid, low, (t - 0.58) / 0.42));
    }
    int horizon = ambience_imax(8, ambience_imin(c->h - 8, (int)floor((double)c->h * s->horizon)));
    int cx = (int)((double)c->w * 0.58);
    struct ambience_rgba hill = ambience_hsl(s->hue + 205, s->sat * 0.16, 0.08);
    for (int x = 0; x < c->w; x++) {
        double fx = (double)x;
        double broad = (musl_sin((fx * 0.045) + 0.4) * 1.2) + (musl_sin((fx * 0.012) + 1.3) * 2.1);
        double near = (fx - (double)cx) / 18;
        double far = (fx - ((double)c->w * 0.18)) / 24;
        double mound = (musl_exp(-(near * near)) * 6.2) + (musl_exp(-(far * far)) * 2.1);
        int top_y = (int)round((double)horizon + broad - mound);
        ambience_fill_rect(c, x, top_y, 1, c->h - top_y, hill);
    }
    // The mill stands on its mound's crown, e^0 of its height above the horizon.
    int ground = (int)round((double)horizon - 6.2);
    int tower_h = ambience_imax(10, (int)round(s->tower_height));
    int tower_w = ambience_imax(3, (int)round(s->tower_width));
    int hub_y = ground - tower_h + 2;
    struct ambience_rgba mill = ambience_hsl(s->hue + 208, s->sat * 0.08, 0.10);
    for (int y = hub_y; y <= ground; y++) {
        double ratio = (double)(y - hub_y) / ambience_dmax(1, (double)(ground - hub_y));
        int half = ambience_imax(1, (int)round(((double)tower_w * (0.38 + (ratio * 0.62))) * 0.5));
        ambience_fill_rect(c, cx - half, y, (half * 2) + 1, 1, mill);
    }
    ambience_fill_rect(c, cx - ambience_imax(2, (int)round((double)tower_w * 0.42)), hub_y - 2,
                       ambience_imax(4, (int)round((double)tower_w * 0.84)), 1, mill);
    ambience_fill_rect_alpha(c, cx, (int)round((double)hub_y + ((double)tower_h * 0.46)), 1, 2, ambience_hsl(42, 0.72, 0.38 + (s->glow * 0.5)),
                             0.18 + (s->glow * 0.58));
    mill_blades(m, c, cx, hub_y);
    ambience_fill_rect(c, cx - 1, hub_y - 1, 3, 3, mill);
}

static const struct ambience_grid *mill_frame(void *self) {
    struct mill *m = self;
    struct ambience_canvas c = ambience_canvas_over(&m->p);
    if (c.w > 0 && c.h > 0) {
        mill_paint(m, &c);
    }
    return &m->p.grid;
}

// ---- the calls every effect answers

static const void *mill_get_settings(void *self) {
    struct mill *m = self;
    return &m->s;
}

static void mill_configure(void *self, const void *settings) {
    struct mill *m = self;
    memcpy(&m->s, settings, sizeof m->s);
}

static void mill_put(void *self, struct buf *out) {
    struct mill *m = self;
    ambience_proc_put(&m->p, mill_lifecycle(self), out);
}

const struct ambience_effect_def ambience_windmill = {
    .name = AMBIENCE_S("windmill"),
    .knobs = mill_knobs,
    .knob_count = sizeof mill_knobs / sizeof mill_knobs[0],
    .settings_size = sizeof(struct mill_settings),
    .size = sizeof(struct mill),
    .settle = mill_settle,
    .init = mill_init,
    .drop = ambience_proc_drop_self,
    .resize = ambience_proc_resize_self,
    .step = mill_step,
    .frame = mill_frame,
    .trigger = mill_trigger,
    .settings = mill_get_settings,
    .configure = mill_configure,
    .snapshot = mill_put,
    .restore = ambience_proc_get_self,
    .persist = mill_put,
    .restore_persisted = ambience_proc_get_self,
    .entropy = ambience_proc_entropy_self,
    .tick = ambience_proc_tick_self,
    .lifecycle = mill_lifecycle,
    .log = ambience_proc_log_self,
};
