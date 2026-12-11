// Cottage chimney: a cottage silhouette under a starry night sky, its window glowing, and smoke
// puffing from the chimney to drift and spread on the wind; gusts bend the plume, the lamp
// flickers, embers fly up, and quiet nights slow the puffs. An intro lights the lamp before the
// first puff, and the ending lets a few final puffs go as the window darkens and holds dark (the
// Go's sim/cottage_chimney.go).
#include <string.h>

#include "ambience_internal.h"

// The most puffs and embers in the air.
enum : uint8_t { cottage_max_puffs = 80, cottage_max_embers = 24 };

struct cottage_settings {
    double intro_dur, first_puff_delay;
    double ending_dur, ending_tail, final_puffs;
    double puff_every, puff_life, puff_size, plume_width;
    double rise, wind, wander;
    double smoke_hue, smoke_sat, smoke_light;
    double window_hue, window_sat, window_light, window_glow;
    double sky_hue, sky_sat, sky_light;
    double gust_p, flicker_p, ember_p, quiet_p;
    double gust_dur, gust_strength, puff_scatter, flicker_dur, flicker_depth, ember_life, quiet_dur, quiet_mult;
};

#define COTTAGE_KNOB(store, field, key, ...) AMBIENCE_KNOB(struct cottage_settings, field, key, __VA_ARGS__)

static const struct ambience_knob cottage_knobs[] = {
    COTTAGE_KNOB(int, intro_dur, "intro_dur", "intro dur", spawn, "introduction", int, 20, 240, 5, 90, "intro",
            "Ticks spent warming the window from a dark cottage into the steady home-light."),
    COTTAGE_KNOB(int, first_puff_delay, "first_puff_delay", "first puff", spawn, "introduction", int, 0, 120, 5, 34, "",
            "Delay before the first smoke puff during intro, so the plume begins after the lamp is lit."),
    COTTAGE_KNOB(int, ending_dur, "ending_dur", "ending dur", end, "ending", int, 20, 220, 5, 90, "ending",
            "Ticks spent dimming the window toward the terminal dark-cottage resting state."),
    COTTAGE_KNOB(int, ending_tail, "ending_tail", "tail length", end, "ending", int, 20, 260, 5, 130, "",
            "Extra time for the final chimney puffs to drift and fade after the lamp goes out."),
    COTTAGE_KNOB(int, final_puffs, "final_puffs", "final puffs", end, "ending", int, 0, 8, 1, 3, "",
            "Number of last puffs released as the cottage settles into night."),
    COTTAGE_KNOB(int, puff_every, "puff_every", "puff every", spawn, "smoke", int, 12, 90, 1, 30, "puff-emit",
            "Steady-state cadence between slow chimney puffs."),
    COTTAGE_KNOB(int, puff_life, "puff_life", "puff life", spawn, "smoke", int, 70, 320, 5, 185, "",
            "How long each smoke puff survives before fading out near the upper edge."),
    COTTAGE_KNOB(double, puff_size, "puff_size", "puff size", spawn, "smoke", float, 1, 5, 0.05, 2.35, "",
            "Base radius of each emitted puff at low resolution."),
    COTTAGE_KNOB(double, plume_width, "plume_width", "plume width", lever, "smoke", float, 4, 34, 0.5, 16, "",
            "Horizontal spread of the chimney plume as puffs age."),
    COTTAGE_KNOB(double, rise, "rise", "rise", lever, "motion", float, 0.04, 0.32, 0.005, 0.145, "",
            "Upward speed of smoke puffs. Lower values feel sleepy and meditative."),
    COTTAGE_KNOB(double, wind, "wind", "wind", lever, "motion", float, -0.18, 0.24, 0.005, 0.052, "",
            "Constant sideways drift bias for the plume."),
    COTTAGE_KNOB(double, wander, "wander", "wander", lever, "motion", float, 0, 0.9, 0.01, 0.34, "",
            "Small sine-wave meander applied as puffs rise."),
    COTTAGE_KNOB(double, smoke_hue, "smoke_hue", "smoke hue", lever, "smoke color", float, 190, 260, 1, 218, "",
            "Cool night hue mixed into the smoke."),
    COTTAGE_KNOB(double, smoke_sat, "smoke_sat", "smoke sat", lever, "smoke color", float, 0, 0.42, 0.01, 0.16, "",
            "Smoke saturation. Lower values read as soft gray."),
    COTTAGE_KNOB(double, smoke_light, "smoke_light", "smoke light", lever, "smoke color", float, 0.2, 0.75, 0.01, 0.45, "",
            "Smoke lightness before fade is applied."),
    COTTAGE_KNOB(double, window_hue, "window_hue", "window hue", lever, "window palette", float, 26, 220, 1, 40, "",
            "Scene-palette knob for the lit window: amber, yellow, or cold blue."),
    COTTAGE_KNOB(double, window_sat, "window_sat", "window sat", lever, "window palette", float, 0.12, 1, 0.01, 0.86, "",
            "Saturation of the window glow."),
    COTTAGE_KNOB(double, window_light, "window_light", "window light", lever, "window palette", float, 0.28, 0.92, 0.01, 0.68, "",
            "Window lightness at full steady glow."),
    COTTAGE_KNOB(double, window_glow, "window_glow", "window glow", lever, "window palette", float, 0.05, 1, 0.01, 0.78, "",
            "Size and intensity of the warm halo around the window."),
    COTTAGE_KNOB(double, sky_hue, "sky_hue", "sky hue", lever, "night sky", float, 205, 255, 1, 226, "",
            "Base hue of the static night sky behind the cottage."),
    COTTAGE_KNOB(double, sky_sat, "sky_sat", "sky sat", lever, "night sky", float, 0.05, 0.7, 0.01, 0.36, "",
            "Saturation of the quiet night backdrop."),
    COTTAGE_KNOB(double, sky_light, "sky_light", "sky light", lever, "night sky", float, 0.025, 0.16, 0.005, 0.065, "",
            "Overall night-sky lightness."),
    COTTAGE_KNOB(double, gust_p, "gust_p", "wind gust", event, "", float, 0, 0.01, 0.00025, 0, "wind-gust",
            "Per-tick chance of a brief sideways gust bending the smoke plume."),
    COTTAGE_KNOB(double, flicker_p, "flicker_p", "lamp flicker", event, "", float, 0, 0.01, 0.00025, 0, "lamp-flicker",
            "Per-tick chance of the window glow dipping and recovering."),
    COTTAGE_KNOB(double, ember_p, "ember_p", "embers", event, "", float, 0, 0.006, 0.00025, 0, "embers",
            "Per-tick chance of a rare bright spark drifting up with a puff."),
    COTTAGE_KNOB(double, quiet_p, "quiet_p", "quiet night", event, "", float, 0, 0.006, 0.00025, 0, "quiet-night",
            "Per-tick chance of a long, thinner-emission quiet window."),
    COTTAGE_KNOB(int, gust_dur, "gust_dur", "gust dur", event_mod, "wind-gust", int, 20, 220, 5, 95, "",
            "Duration of a wind-gust pulse."),
    COTTAGE_KNOB(double, gust_strength, "gust_strength", "gust str", event_mod, "wind-gust", float, 0.04, 0.55, 0.01, 0.22, "",
            "Extra drift bias applied at the gust peak."),
    COTTAGE_KNOB(double, puff_scatter, "puff_scatter", "scatter", event_mod, "puff-emit", float, 0, 2.2, 0.05, 0.72, "",
            "Spawn-time spread and velocity variation for individual puffs."),
    COTTAGE_KNOB(int, flicker_dur, "flicker_dur", "flicker dur", event_mod, "lamp-flicker", int, 8, 120, 4, 42, "",
            "Duration of a window-glow dip and recovery."),
    COTTAGE_KNOB(double, flicker_depth, "flicker_depth", "flicker depth", event_mod, "lamp-flicker", float, 0.05, 0.8, 0.01, 0.34, "",
            "How far the window glow dips during a lamp-flicker event."),
    COTTAGE_KNOB(int, ember_life, "ember_life", "ember life", event_mod, "embers", int, 20, 160, 5, 78, "",
            "Lifetime of rare sparks rising in the smoke."),
    COTTAGE_KNOB(int, quiet_dur, "quiet_dur", "quiet dur", event_mod, "quiet-night", int, 80, 520, 10, 260, "",
            "Duration of a thin-smoke quiet-night suppression window."),
    COTTAGE_KNOB(double, quiet_mult, "quiet_mult", "quiet mult", event_mod, "quiet-night", float, 0.1, 0.85, 0.05, 0.38, "",
            "Emission multiplier during quiet-night. Lower values create wider gaps."),
};

#define COTTAGE_DEF(field) \
    ambience_knob_default(cottage_knobs, sizeof cottage_knobs / sizeof cottage_knobs[0], offsetof(struct cottage_settings, field))
#define COTTAGE_POSITIVE(s, field)       \
    if ((s)->field <= 0) {               \
        (s)->field = COTTAGE_DEF(field); \
    }
#define COTTAGE_NONNEGATIVE(s, field) \
    if ((s)->field < 0) {             \
        (s)->field = 0;               \
    }

// The Go's mergeCottageChimneyDefaults.
static void cottage_settle(void *settings) {
    struct cottage_settings *s = settings;
    COTTAGE_POSITIVE(s, intro_dur)
    COTTAGE_NONNEGATIVE(s, first_puff_delay)
    COTTAGE_POSITIVE(s, ending_dur)
    COTTAGE_NONNEGATIVE(s, ending_tail)
    COTTAGE_NONNEGATIVE(s, final_puffs)
    COTTAGE_POSITIVE(s, puff_every)
    COTTAGE_POSITIVE(s, puff_life)
    COTTAGE_POSITIVE(s, puff_size)
    COTTAGE_POSITIVE(s, plume_width)
    COTTAGE_POSITIVE(s, rise)
    COTTAGE_NONNEGATIVE(s, wander)
    if (s->smoke_hue == 0) {
        s->smoke_hue = COTTAGE_DEF(smoke_hue);
    }
    s->smoke_sat = ambience_clamp01(s->smoke_sat);
    COTTAGE_POSITIVE(s, smoke_light)
    s->smoke_light = ambience_clamp01(s->smoke_light);
    if (s->window_hue == 0) {
        s->window_hue = COTTAGE_DEF(window_hue);
    }
    COTTAGE_POSITIVE(s, window_sat)
    s->window_sat = ambience_clamp01(s->window_sat);
    COTTAGE_POSITIVE(s, window_light)
    s->window_light = ambience_clamp01(s->window_light);
    COTTAGE_POSITIVE(s, window_glow)
    s->window_glow = ambience_clamp01(s->window_glow);
    if (s->sky_hue == 0) {
        s->sky_hue = COTTAGE_DEF(sky_hue);
    }
    COTTAGE_POSITIVE(s, sky_sat)
    s->sky_sat = ambience_clamp01(s->sky_sat);
    COTTAGE_POSITIVE(s, sky_light)
    s->sky_light = ambience_clamp01(s->sky_light);
    COTTAGE_NONNEGATIVE(s, gust_p)
    COTTAGE_NONNEGATIVE(s, flicker_p)
    COTTAGE_NONNEGATIVE(s, ember_p)
    COTTAGE_NONNEGATIVE(s, quiet_p)
    COTTAGE_POSITIVE(s, gust_dur)
    COTTAGE_NONNEGATIVE(s, gust_strength)
    COTTAGE_NONNEGATIVE(s, puff_scatter)
    COTTAGE_POSITIVE(s, flicker_dur)
    COTTAGE_NONNEGATIVE(s, flicker_depth)
    s->flicker_depth = ambience_clamp01(s->flicker_depth);
    COTTAGE_POSITIVE(s, ember_life)
    COTTAGE_POSITIVE(s, quiet_dur)
    COTTAGE_POSITIVE(s, quiet_mult)
    s->quiet_mult = ambience_clamp01(s->quiet_mult);
}

enum cottage_timer {
    cottage_intro,
    cottage_ending,
    cottage_puff,
    cottage_final_gap,
    cottage_wind_gust,
    cottage_lamp_flicker,
    cottage_quiet_night,
};
enum cottage_value {
    cottage_intro_total,
    cottage_ending_total,
    cottage_ending_fade,
    cottage_final_left,
    cottage_gust_total,
    cottage_gust_strength,
    cottage_flicker_total,
    cottage_flicker_depth,
    cottage_quiet_total,
};

struct cottage_puff {
    double x, y, vx, vy;
    int age, life;
    double size, phase;
};

struct cottage_ember {
    double x, y, vx, vy;
    int age, life;
    double phase;
};

struct cottage {
    struct ambience_proc p;
    bool ended;
    int puff_count, ember_count;
    struct cottage_puff puffs[cottage_max_puffs];
    struct cottage_ember embers[cottage_max_embers];
    struct cottage_settings s;
};

static void cottage_init(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings) {
    struct cottage *c = self;
    ambience_proc_init(&c->p, a, w, h, seed);
    memcpy(&c->s, settings, sizeof c->s);
    c->p.timers[cottage_puff] = 1;
}

static void cottage_resize(void *self, int w, int h) {
    struct cottage *c = self;
    if (w <= 0 || h <= 0) {
        return;
    }
    ambience_proc_resize(&c->p, w, h);
}

static void cottage_configure(void *self, const void *settings) {
    struct cottage *c = self;
    memcpy(&c->s, settings, sizeof c->s);
}

static const void *cottage_get_settings(void *self) {
    struct cottage *c = self;
    return &c->s;
}

static int cottage_clamp_int(int v, int lo, int hi) {
    if (hi < lo) {
        int t = lo;
        lo = hi;
        hi = t;
    }
    return v < lo ? lo : (v > hi ? hi : v);
}

static int cottage_base_y(int h) {
    if (h <= 0) {
        return 0;
    }
    return ambience_imax(1, h - ambience_imax(4, h / 10));
}

// Where the cottage, its roof and its chimney stand (the Go's cottageGeometry).
struct cottage_geometry {
    int body_left, body_top, body_right, base_y, roof_peak_y;
    int chimney_left, chimney_top, chimney_w, chimney_h;
};

static struct cottage_geometry cottage_geometry_of(int w, int h) {
    struct cottage_geometry g = {.base_y = cottage_base_y(h)};
    int body_w = cottage_clamp_int((int)round((double)w * 0.42), 18, ambience_imax(18, w - 8));
    int body_h = cottage_clamp_int((int)round((double)h * 0.25), 8, ambience_imax(8, h / 3));
    int center = w / 2;
    g.body_left = center - body_w / 2;
    g.body_right = g.body_left + body_w;
    g.body_top = g.base_y - body_h;
    int roof_h = cottage_clamp_int((int)round((double)h * 0.16), 5, ambience_imax(5, h / 4));
    g.roof_peak_y = g.body_top - roof_h;
    g.chimney_w = ambience_imax(2, body_w / 12);
    g.chimney_h = ambience_imax(5, roof_h);
    g.chimney_left = center - body_w / 4;
    g.chimney_top = g.roof_peak_y + ambience_imax(1, roof_h / 5);
    return g;
}

static void cottage_mouth(const struct cottage *c, int *x, int *y) {
    struct cottage_geometry g = cottage_geometry_of(c->p.grid.w, c->p.grid.h);
    *x = g.chimney_left + g.chimney_w / 2;
    *y = g.chimney_top - 1;
}

// The wind, with a gust's swell on top while one blows.
static double cottage_wind(const struct cottage *c) {
    const struct ambience_proc *p = &c->p;
    double wind = c->s.wind;
    if (p->timers[cottage_wind_gust] > 0) {
        int total = ambience_proc_int(ambience_proc_value(p, cottage_gust_total, 0));
        double progress = ambience_phase_progress(total, p->timers[cottage_wind_gust]);
        wind += ambience_proc_value(p, cottage_gust_strength, 0) * musl_sin(progress * AMBIENCE_PI);
    }
    return wind;
}

// How bright the lamp is: coming up through the intro, going down through the ending's fade and
// dark after, and dipping while it flickers.
static double cottage_lamp_level(const struct cottage *c) {
    const struct ambience_proc *p = &c->p;
    if (c->ended) {
        return 0;
    }
    double level = 1.0;
    if (p->timers[cottage_intro] > 0) {
        int total = ambience_proc_int(ambience_proc_value(p, cottage_intro_total, 0));
        double t = ambience_phase_progress(total, p->timers[cottage_intro]);
        level = t * t * (3 - 2 * t);
    }
    if (p->timers[cottage_ending] > 0) {
        int total = ambience_proc_int(ambience_proc_value(p, cottage_ending_total, 0));
        int fade = ambience_proc_int(ambience_proc_value(p, cottage_ending_fade, 0));
        int elapsed = total - p->timers[cottage_ending];
        if (fade <= 0 || elapsed >= fade) {
            level = 0;
        } else {
            double t = ambience_clamp01((double)elapsed / (double)fade);
            t = t * t * (3 - 2 * t);
            level *= 1 - t;
        }
    }
    if (p->timers[cottage_lamp_flicker] > 0) {
        int total = ambience_proc_int(ambience_proc_value(p, cottage_flicker_total, 0));
        double t = ambience_phase_progress(total, p->timers[cottage_lamp_flicker]);
        double env = musl_sin(t * AMBIENCE_PI);
        double flutter = 0.68 + 0.32 * musl_sin((double)p->tick * 0.71);
        level *= 1 - ambience_clamp01(ambience_proc_value(p, cottage_flicker_depth, 0)) * env * flutter;
    }
    return ambience_clamp01(level);
}

// A puff from the chimney mouth, scattered more in a gust; the oldest goes past the most in the air.
static void cottage_emit_puff(struct cottage *c, const char *verb) {
    struct ambience_proc *p = &c->p;
    int x;
    int y;
    cottage_mouth(c, &x, &y);
    double scatter = c->s.puff_scatter;
    if (p->timers[cottage_wind_gust] > 0) {
        scatter *= 1.35;
    }
    int life = ambience_jitter_int(&p->rng, ambience_imax(1, ambience_proc_int(c->s.puff_life)), 0.18);
    double size = c->s.puff_size * (0.78 + ambience_rng_float(&p->rng) * 0.46);
    struct cottage_puff puff = {.y = (double)y, .life = life, .size = size};
    puff.x = (double)x + (ambience_rng_float(&p->rng) * 2 - 1) * scatter;
    puff.vx = (ambience_rng_float(&p->rng) * 2 - 1) * scatter * 0.018;
    puff.vy = -c->s.rise * (0.82 + ambience_rng_float(&p->rng) * 0.36);
    puff.phase = ambience_rng_float(&p->rng) * AMBIENCE_PI * 2;
    if (c->puff_count == cottage_max_puffs) {
        memmove(&c->puffs[0], &c->puffs[1], (cottage_max_puffs - 1) * sizeof c->puffs[0]);
        c->puff_count--;
    }
    c->puffs[c->puff_count++] = puff;
    ambience_log_add(&p->log, p->tick, STR("puff-emit"), "%s (life=%d)", verb, life);
}

// An ember from the chimney mouth, carried a little on the wind.
static void cottage_emit_ember(struct cottage *c) {
    struct ambience_proc *p = &c->p;
    int x;
    int y;
    cottage_mouth(c, &x, &y);
    int life = ambience_jitter_int(&p->rng, ambience_imax(1, ambience_proc_int(c->s.ember_life)), 0.28);
    struct cottage_ember e = {.life = life};
    e.x = (double)x + (ambience_rng_float(&p->rng) * 2 - 1) * 1.4;
    e.y = (double)y + ambience_rng_float(&p->rng) * 1.2;
    e.vx = cottage_wind(c) * 0.45 + (ambience_rng_float(&p->rng) * 2 - 1) * 0.035;
    e.vy = -c->s.rise * (1.15 + ambience_rng_float(&p->rng) * 0.8);
    e.phase = ambience_rng_float(&p->rng) * AMBIENCE_PI * 2;
    if (c->ember_count == cottage_max_embers) {
        memmove(&c->embers[0], &c->embers[1], (cottage_max_embers - 1) * sizeof c->embers[0]);
        c->ember_count--;
    }
    c->embers[c->ember_count++] = e;
}

// The ticks to the next puff: slower on a quiet night, more uneven in a gust.
static int cottage_next_puff_delay(struct cottage *c) {
    struct ambience_proc *p = &c->p;
    int every = ambience_imax(1, ambience_proc_int(c->s.puff_every));
    if (p->timers[cottage_quiet_night] > 0) {
        every = (int)round((double)every / fmax(0.1, c->s.quiet_mult));
    }
    double jitter = p->timers[cottage_wind_gust] > 0 ? 0.28 : 0.18;
    return ambience_jitter_int(&p->rng, every, jitter);
}

static void cottage_start_wind_gust(struct cottage *c, const char *verb) {
    struct ambience_proc *p = &c->p;
    int dur = ambience_jitter_int(&p->rng, ambience_imax(1, ambience_proc_int(c->s.gust_dur)), 0.25);
    double dir = ambience_rng_float(&p->rng) < 0.35 ? -1.0 : 1.0;
    double strength = c->s.gust_strength * (0.75 + ambience_rng_float(&p->rng) * 0.5) * dir;
    p->timers[cottage_wind_gust] = dur;
    ambience_proc_set(p, cottage_gust_total, dur);
    ambience_proc_set(p, cottage_gust_strength, strength);
    ambience_log_add(&p->log, p->tick, STR("wind-gust"), "%s (dur=%d, drift=%+.2f)", verb, dur, strength);
}

static void cottage_start_lamp_flicker(struct cottage *c, const char *verb) {
    struct ambience_proc *p = &c->p;
    int dur = ambience_jitter_int(&p->rng, ambience_imax(1, ambience_proc_int(c->s.flicker_dur)), 0.25);
    double depth = ambience_clamp01(c->s.flicker_depth * (0.8 + ambience_rng_float(&p->rng) * 0.4));
    p->timers[cottage_lamp_flicker] = dur;
    ambience_proc_set(p, cottage_flicker_total, dur);
    ambience_proc_set(p, cottage_flicker_depth, depth);
    ambience_log_add(&p->log, p->tick, STR("lamp-flicker"), "%s (dur=%d, depth=%.2f)", verb, dur, depth);
}

static void cottage_start_quiet_night(struct cottage *c, const char *verb) {
    struct ambience_proc *p = &c->p;
    int dur = ambience_jitter_int(&p->rng, ambience_imax(1, ambience_proc_int(c->s.quiet_dur)), 0.2);
    p->timers[cottage_quiet_night] = dur;
    ambience_proc_set(p, cottage_quiet_total, dur);
    ambience_log_add(&p->log, p->tick, STR("quiet-night"), "%s (dur=%d, emission=%.2f)", verb, dur, c->s.quiet_mult);
}

// A fresh night: no smoke yet, the lamp coming up, and the first puff on its delay.
static void cottage_start_intro(struct cottage *c) {
    struct ambience_proc *p = &c->p;
    c->ended = false;
    c->puff_count = 0;
    c->ember_count = 0;
    memset(p->timers, 0, sizeof p->timers);
    p->has_value = 0;
    int total = ambience_imax(1, ambience_proc_int(c->s.intro_dur));
    p->timers[cottage_intro] = total;
    ambience_proc_set(p, cottage_intro_total, total);
    p->timers[cottage_puff] = ambience_imax(0, ambience_proc_int(c->s.first_puff_delay));
}

// The events stop, the lamp starts to fade, and the first of the final puffs goes.
static void cottage_start_ending(struct cottage *c) {
    struct ambience_proc *p = &c->p;
    p->timers[cottage_intro] = 0;
    p->timers[cottage_wind_gust] = 0;
    p->timers[cottage_lamp_flicker] = 0;
    p->timers[cottage_quiet_night] = 0;
    ambience_proc_unset(p, cottage_intro_total);
    ambience_proc_unset(p, cottage_gust_total);
    ambience_proc_unset(p, cottage_flicker_total);
    ambience_proc_unset(p, cottage_quiet_total);
    c->ended = false;
    int fade = ambience_imax(1, ambience_proc_int(c->s.ending_dur));
    int tail = ambience_imax(0, ambience_proc_int(c->s.ending_tail));
    int total = ambience_imax(1, fade + tail);
    p->timers[cottage_ending] = total;
    ambience_proc_set(p, cottage_ending_total, total);
    ambience_proc_set(p, cottage_ending_fade, fade);
    int final_puffs = ambience_imax(0, ambience_proc_int(c->s.final_puffs));
    if (final_puffs > 0) {
        cottage_emit_puff(c, "final");
        ambience_proc_set(p, cottage_final_left, final_puffs - 1);
        p->timers[cottage_final_gap] = ambience_imax(6, ambience_proc_int(c->s.puff_every) / 2);
    } else {
        ambience_proc_set(p, cottage_final_left, 0);
    }
}

static void cottage_emit_final_puffs(struct cottage *c) {
    struct ambience_proc *p = &c->p;
    int left = ambience_proc_int(ambience_proc_value(p, cottage_final_left, 0));
    if (left <= 0 || p->timers[cottage_final_gap] > 0) {
        return;
    }
    cottage_emit_puff(c, "final");
    ambience_proc_set(p, cottage_final_left, left - 1);
    p->timers[cottage_final_gap] = ambience_imax(6, ambience_proc_int(c->s.puff_every) / 2);
}

// Puffs drift up, slowing and spreading as they age and wandering on the wind; embers rise faster
// and flutter. Each goes when its life runs out or it leaves the sky.
static void cottage_advance_particles(struct cottage *c) {
    const struct ambience_proc *p = &c->p;
    double w = (double)p->grid.w;
    double wind = cottage_wind(c);
    int kept = 0;
    for (int i = 0; i < c->puff_count; i++) {
        struct cottage_puff q = c->puffs[i];
        q.age++;
        double age_t = q.life > 0 ? ambience_clamp01((double)q.age / (double)q.life) : 0.0;
        double wander = musl_sin((double)p->tick * 0.025 + q.phase + (double)q.age * 0.04) * c->s.wander *
                        (0.08 + age_t * 0.22);
        q.x += q.vx + wind * (0.38 + age_t * 0.9) + wander;
        q.y += q.vy * (1 - 0.32 * age_t);
        q.size += 0.004 + c->s.plume_width * 0.00065;
        if (q.age < q.life && q.y > -q.size * 3 && q.x > -q.size * 5 && q.x < w + q.size * 5) {
            c->puffs[kept++] = q;
        }
    }
    c->puff_count = kept;
    kept = 0;
    for (int i = 0; i < c->ember_count; i++) {
        struct cottage_ember e = c->embers[i];
        e.age++;
        e.x += e.vx + wind * 0.18 + musl_sin(e.phase + (double)e.age * 0.11) * 0.035;
        e.y += e.vy;
        if (e.age < e.life && e.y >= 0 && e.x >= -2 && e.x < w + 2) {
            c->embers[kept++] = e;
        }
    }
    c->ember_count = kept;
}

// Final puffs through the ending; once it has run out, the window dark and the sky empty.
static void cottage_step_lifecycle(struct cottage *c) {
    struct ambience_proc *p = &c->p;
    if (p->timers[cottage_intro] <= 0) {
        ambience_proc_unset(p, cottage_intro_total);
    }
    if (p->timers[cottage_ending] > 0) {
        cottage_emit_final_puffs(c);
        return;
    }
    if ((p->has_value & (1U << cottage_ending_total)) != 0) {
        c->ended = true;
        c->puff_count = 0;
        c->ember_count = 0;
        ambience_proc_unset(p, cottage_ending_total);
        ambience_proc_unset(p, cottage_ending_fade);
        ambience_proc_unset(p, cottage_final_left);
        p->timers[cottage_final_gap] = 0;
        ambience_log_add(&p->log, p->tick, STR("ended"), "window dark, smoke tail gone");
    }
}

static void cottage_roll(struct cottage *c) {
    struct ambience_proc *p = &c->p;
    const struct cottage_settings *s = &c->s;
    if (s->gust_p > 0 && p->timers[cottage_wind_gust] <= 0 && ambience_rng_float(&p->rng) < s->gust_p) {
        cottage_start_wind_gust(c, "started");
    }
    if (s->flicker_p > 0 && p->timers[cottage_lamp_flicker] <= 0 && ambience_rng_float(&p->rng) < s->flicker_p) {
        cottage_start_lamp_flicker(c, "started");
    }
    if (s->ember_p > 0 && ambience_rng_float(&p->rng) < s->ember_p) {
        cottage_emit_ember(c);
        ambience_log_add(&p->log, p->tick, STR("embers"), "spark rolled");
    }
    if (s->quiet_p > 0 && p->timers[cottage_quiet_night] <= 0 && ambience_rng_float(&p->rng) < s->quiet_p) {
        cottage_start_quiet_night(c, "started");
    }
}

// A puff when its timer runs out, held back while the intro's lamp is still dim.
static void cottage_maybe_puff(struct cottage *c) {
    struct ambience_proc *p = &c->p;
    if (p->timers[cottage_puff] > 0) {
        return;
    }
    if (p->timers[cottage_intro] > 0 && cottage_lamp_level(c) < 0.58) {
        p->timers[cottage_puff] = 2;
        return;
    }
    cottage_emit_puff(c, "emitted");
    p->timers[cottage_puff] = cottage_next_puff_delay(c);
}

static void cottage_step(void *self) {
    struct cottage *c = self;
    struct ambience_proc *p = &c->p;
    ambience_proc_advance(p);
    cottage_advance_particles(c);
    cottage_step_lifecycle(c);
    if (c->ended || p->timers[cottage_ending] > 0) {
        return;
    }
    if (p->timers[cottage_intro] <= 0) {
        cottage_roll(c);
    }
    cottage_maybe_puff(c);
}

// Faint stars, twinkling, scattered by a hash of their cell over the upper sky.
static void cottage_paint_stars(struct ambience_canvas *cv, int64_t tick) {
    int limit = (int)((double)cv->h * 0.58);
    for (int y = 1; y < limit; y++) {
        for (int x = 0; x < cv->w; x++) {
            uint32_t hash = ((uint32_t)x * 73856093U) ^ ((uint32_t)y * 19349663U) ^ 0x6a09e667U;
            if (hash % 137 != 0) {
                continue;
            }
            double twinkle = 0.62 + 0.22 * musl_sin((double)tick * 0.015 + (double)(hash % 53));
            struct ambience_rgba star = {
                .r = (uint8_t)(128 + (hash % 72)),
                .g = (uint8_t)(132 + (hash % 68)),
                .b = (uint8_t)(152 + (hash % 84)),
                .a = 255,
            };
            ambience_paint_px_alpha(cv, x, y, star, 0.22 * twinkle);
        }
    }
}

// A soft ellipse of smoke, growing and thinning with age and fading near the top of the sky.
static void cottage_paint_puff(struct ambience_canvas *cv, const struct cottage_puff *q, struct ambience_rgba smoke,
                               double plume_width) {
    if (q->life <= 0) {
        return;
    }
    double age_t = ambience_clamp01((double)q->age / (double)q->life);
    double fade = musl_pow(1 - age_t, 0.72);
    double top_band = (double)cv->h * 0.18;
    if (q->y < top_band) {
        fade *= ambience_clamp01(q->y / fmax(1, top_band));
    }
    if (fade <= 0.01) {
        return;
    }
    double rx = fmax(1.4, q->size * (0.72 + age_t * 1.25) + plume_width * age_t * 0.055);
    double ry = fmax(1.2, q->size * (0.62 + age_t * 1.05));
    int min_x = (int)floor(q->x - rx - 1);
    int max_x = (int)ceil(q->x + rx + 1);
    int min_y = (int)floor(q->y - ry - 1);
    int max_y = (int)ceil(q->y + ry + 1);
    for (int y = ambience_imax(0, min_y); y <= max_y && y < cv->h; y++) {
        for (int x = ambience_imax(0, min_x); x <= max_x && x < cv->w; x++) {
            double nx = ((double)x - q->x) / rx;
            double ny = ((double)y - q->y) / ry;
            double d2 = nx * nx + ny * ny;
            if (d2 > 1.18) {
                continue;
            }
            double core = 1 - d2 / 1.18;
            double strength = ambience_clamp01((0.16 + 0.42 * fade) * (0.36 + 0.64 * core));
            ambience_paint_px_alpha(cv, x, y, smoke, strength);
        }
    }
}

// The lit window: a glow round it, the pane, and its glazing bars.
static void cottage_paint_window(const struct cottage *c, struct ambience_canvas *cv, const struct cottage_geometry *g,
                                 double level) {
    const struct cottage_settings *s = &c->s;
    int body_w = g->body_right - g->body_left;
    int body_h = g->base_y - g->body_top;
    int win_w = ambience_imax(4, body_w / 7);
    int win_h = ambience_imax(3, body_h / 3);
    int win_x = g->body_left + body_w * 58 / 100;
    int win_y = g->body_top + body_h * 34 / 100;
    struct ambience_rgba window =
        ambience_hsl_to_rgb(s->window_hue, ambience_clamp01(s->window_sat), ambience_clamp01(0.12 + s->window_light * level));
    struct ambience_rgba glow =
        ambience_hsl_to_rgb(s->window_hue, ambience_clamp01(s->window_sat * 0.82), ambience_clamp01(s->window_light * 0.86));
    int glow_r = (int)round((double)ambience_imax(win_w, win_h) * (1.4 + s->window_glow * 1.4));
    double cx = (double)win_x + (double)(win_w - 1) / 2;
    double cy = (double)win_y + (double)(win_h - 1) / 2;
    double reach = (double)ambience_imax(1, glow_r);
    for (int y = win_y - glow_r; y <= win_y + win_h + glow_r; y++) {
        for (int x = win_x - glow_r; x <= win_x + win_w + glow_r; x++) {
            double d = musl_hypot(((double)x - cx) / reach, ((double)y - cy) / reach);
            if (d > 1) {
                continue;
            }
            ambience_paint_px_alpha(cv, x, y, glow, s->window_glow * level * musl_pow(1 - d, 1.5) * 0.62);
        }
    }
    ambience_fill_rect(cv, win_x, win_y, win_w, win_h, window);
    struct ambience_rgba bar = ambience_mix(window, (struct ambience_rgba){.a = 255}, 0.48);
    if (win_w >= 5) {
        ambience_fill_rect(cv, win_x + win_w / 2, win_y, 1, win_h, bar);
    }
    if (win_h >= 4) {
        ambience_fill_rect(cv, win_x, win_y + win_h / 2, win_w, 1, bar);
    }
}

// The cottage: chimney, walls, a pitched roof and a door, dark against the sky, and its window
// while the lamp is lit.
static void cottage_paint_silhouette(const struct cottage *c, struct ambience_canvas *cv) {
    const struct cottage_settings *s = &c->s;
    struct cottage_geometry g = cottage_geometry_of(cv->w, cv->h);
    double sky_hue = s->sky_hue;
    struct ambience_rgba body = ambience_hsl_to_rgb(musl_fmod(sky_hue + 18, 360), 0.18, ambience_clamp01(s->sky_light * 0.43));
    struct ambience_rgba roof = ambience_hsl_to_rgb(musl_fmod(sky_hue + 10, 360), 0.22, ambience_clamp01(s->sky_light * 0.30));
    struct ambience_rgba edge = ambience_hsl_to_rgb(musl_fmod(sky_hue + 20, 360), 0.12, ambience_clamp01(s->sky_light * 0.72));

    ambience_fill_rect(cv, g.chimney_left, g.chimney_top, g.chimney_w, g.chimney_h, roof);
    if (g.chimney_top >= 0) {
        ambience_fill_rect(cv, g.chimney_left - 1, g.chimney_top, g.chimney_w + 2, 1, edge);
    }
    ambience_fill_rect(cv, g.body_left, g.body_top, g.body_right - g.body_left, g.base_y - g.body_top, body);
    if (g.body_top >= 0) {
        ambience_fill_rect(cv, g.body_left, g.body_top, g.body_right - g.body_left, 1, edge);
    }
    int roof_span = g.body_right - g.body_left + ambience_imax(4, (g.body_right - g.body_left) / 5);
    int center = (g.body_left + g.body_right) / 2;
    for (int y = g.roof_peak_y; y <= g.body_top + 1; y++) {
        if (y < 0 || y >= cv->h) {
            continue;
        }
        double t = g.body_top + 1 > g.roof_peak_y ? (double)(y - g.roof_peak_y) / (double)(g.body_top + 1 - g.roof_peak_y)
                                                  : 0.0;
        int half = (int)round((double)roof_span * 0.5 * t);
        ambience_fill_rect(cv, center - half, y, 2 * half + 1, 1, roof);
    }

    int door_w = ambience_imax(3, (g.body_right - g.body_left) / 8);
    int door_h = ambience_imax(5, (g.base_y - g.body_top) * 2 / 3);
    int door_x = g.body_left + ambience_imax(2, (g.body_right - g.body_left) / 7);
    int door_y = g.base_y - door_h;
    struct ambience_rgba door = ambience_hsl_to_rgb(musl_fmod(sky_hue + 30, 360), 0.16, ambience_clamp01(s->sky_light * 0.22));
    ambience_fill_rect(cv, door_x, door_y, door_w, door_h, door);
    if (door_h > 4) {
        ambience_paint_px(cv, door_x + door_w - 1, door_y + door_h / 2, edge);
    }

    double level = cottage_lamp_level(c);
    if (level > 0.01) {
        cottage_paint_window(c, cv, &g, level);
    }
}

// An ember: a bright spark with a dim halo, fading with age.
static void cottage_paint_ember(struct ambience_canvas *cv, const struct cottage_ember *e) {
    if (e->life <= 0) {
        return;
    }
    double age_t = ambience_clamp01((double)e->age / (double)e->life);
    double strength = musl_pow(1 - age_t, 0.8);
    if (strength <= 0) {
        return;
    }
    struct ambience_rgba spark = ambience_hsl_to_rgb(34 + musl_sin(e->phase) * 8, 0.9, 0.66 + 0.16 * strength);
    int x = (int)round(e->x);
    int y = (int)round(e->y);
    ambience_paint_px_alpha(cv, x, y, spark, 0.92 * strength);
    struct ambience_rgba halo = ambience_hsl_to_rgb(28, 0.75, 0.48);
    ambience_paint_px_alpha(cv, x - 1, y, halo, 0.24 * strength);
    ambience_paint_px_alpha(cv, x + 1, y, halo, 0.24 * strength);
    ambience_paint_px_alpha(cv, x, y - 1, halo, 0.18 * strength);
}

// The night painted afresh from the state (the Go paints at every GridCopy).
static const struct ambience_grid *cottage_frame(void *self) {
    struct cottage *c = self;
    const struct cottage_settings *s = &c->s;
    struct ambience_canvas cv = ambience_canvas_over(&c->p);
    if (cv.w <= 0 || cv.h <= 0) {
        return &c->p.grid;
    }
    double sky_hue = musl_fmod(s->sky_hue + 360, 360);
    double sky_sat = ambience_clamp01(s->sky_sat);
    struct ambience_rgba top = ambience_hsl_to_rgb(sky_hue, sky_sat, ambience_clamp01(s->sky_light * 0.62));
    struct ambience_rgba bottom =
        ambience_hsl_to_rgb(musl_fmod(sky_hue - 8 + 360, 360), sky_sat * 0.9, ambience_clamp01(s->sky_light * 1.45));
    ambience_vertical_gradient(&cv, top, bottom);
    cottage_paint_stars(&cv, c->p.tick);
    int base_y = cottage_base_y(cv.h);
    struct ambience_rgba ground = ambience_hsl_to_rgb(musl_fmod(sky_hue + 122, 360), 0.18, ambience_clamp01(s->sky_light * 0.54));
    for (int y = base_y; y < cv.h; y++) {
        double t = (double)(y - base_y) / (double)ambience_imax(1, cv.h - base_y) * 0.45;
        ambience_fill_rect(&cv, 0, y, cv.w, 1, ambience_mix(ground, (struct ambience_rgba){.a = 255}, t));
    }
    struct ambience_rgba smoke =
        ambience_hsl_to_rgb(s->smoke_hue, ambience_clamp01(s->smoke_sat), ambience_clamp01(s->smoke_light));
    for (int i = 0; i < c->puff_count; i++) {
        cottage_paint_puff(&cv, &c->puffs[i], smoke, s->plume_width);
    }
    cottage_paint_silhouette(c, &cv);
    for (int i = 0; i < c->ember_count; i++) {
        cottage_paint_ember(&cv, &c->embers[i]);
    }
    return &c->p.grid;
}

static bool cottage_trigger(void *self, str name) {
    struct cottage *c = self;
    struct ambience_proc *p = &c->p;
    if (str_eq(name, STR("puff-emit"))) {
        cottage_emit_puff(c, "triggered");
        p->timers[cottage_puff] = cottage_next_puff_delay(c);
    } else if (str_eq(name, STR("wind-gust"))) {
        cottage_start_wind_gust(c, "triggered");
    } else if (str_eq(name, STR("lamp-flicker"))) {
        cottage_start_lamp_flicker(c, "triggered");
    } else if (str_eq(name, STR("embers"))) {
        cottage_emit_puff(c, "spark");
        cottage_emit_ember(c);
        ambience_log_add(&p->log, p->tick, STR("embers"), "spark released with chimney puff");
    } else if (str_eq(name, STR("quiet-night"))) {
        cottage_start_quiet_night(c, "triggered");
    } else if (str_eq(name, STR("intro"))) {
        cottage_start_intro(c);
        ambience_log_add(&p->log, p->tick, STR("intro"), "started (dur=%d, first puff=%d)", p->timers[cottage_intro],
                         ambience_proc_int(c->s.first_puff_delay));
    } else if (str_eq(name, STR("ending"))) {
        cottage_start_ending(c);
        ambience_log_add(&p->log, p->tick, STR("ending"), "started (fade=%d, tail=%d, final=%d)",
                         ambience_proc_int(c->s.ending_dur), ambience_proc_int(c->s.ending_tail),
                         ambience_proc_int(c->s.final_puffs));
    } else {
        return false;
    }
    return true;
}

static enum ambience_lifecycle cottage_lifecycle(void *self) {
    struct cottage *c = self;
    if (c->p.timers[cottage_intro] > 0) {
        return ambience_lifecycle_intro;
    }
    if (c->p.timers[cottage_ending] > 0) {
        return ambience_lifecycle_ending;
    }
    if (c->ended) {
        return ambience_lifecycle_ended;
    }
    return ambience_lifecycle_running;
}

// The bytes a puff and an ember take on the wire.
static constexpr size_t cottage_puff_wire_bytes = sizeof(double[6]) + sizeof(int32_t[2]);
static constexpr size_t cottage_ember_wire_bytes = sizeof(double[5]) + sizeof(int32_t[2]);

// The Go's CottageChimneyState and generator: the procedural state, then whether it has ended, its
// puffs and its embers. A snapshot and the persisted state are the same bytes.
static void cottage_put(void *self, struct buf *out) {
    struct cottage *c = self;
    ambience_proc_put(&c->p, cottage_lifecycle(c), out);
    ambience_put_u8(out, c->ended);
    ambience_put_u32(out, (uint32_t)c->puff_count);
    for (int i = 0; i < c->puff_count; i++) {
        const struct cottage_puff *q = &c->puffs[i];
        ambience_put_f64(out, q->x);
        ambience_put_f64(out, q->y);
        ambience_put_f64(out, q->vx);
        ambience_put_f64(out, q->vy);
        ambience_put_i32(out, q->age);
        ambience_put_i32(out, q->life);
        ambience_put_f64(out, q->size);
        ambience_put_f64(out, q->phase);
    }
    ambience_put_u32(out, (uint32_t)c->ember_count);
    for (int i = 0; i < c->ember_count; i++) {
        const struct cottage_ember *e = &c->embers[i];
        ambience_put_f64(out, e->x);
        ambience_put_f64(out, e->y);
        ambience_put_f64(out, e->vx);
        ambience_put_f64(out, e->vy);
        ambience_put_i32(out, e->age);
        ambience_put_i32(out, e->life);
        ambience_put_f64(out, e->phase);
    }
}

// Reads what cottage_put wrote, applying it only when all of it was there. Puffs and embers past
// the most in the air (more than the C or the Go ever keeps) drop out, the oldest first.
STATUS static enum status cottage_restore(void *self, struct ambience_wire *in, struct error *err) {
    (void)err;
    struct cottage *c = self;
    struct cottage next = *c;
    ambience_proc_get(&next.p, in);
    next.ended = ambience_get_u8(in) != 0;
    size_t puffs = ambience_get_count(in, cottage_puff_wire_bytes);
    next.puff_count = 0;
    for (size_t i = 0; i < puffs; i++) {
        struct cottage_puff q;
        q.x = ambience_get_f64(in);
        q.y = ambience_get_f64(in);
        q.vx = ambience_get_f64(in);
        q.vy = ambience_get_f64(in);
        q.age = ambience_get_i32(in);
        q.life = ambience_get_i32(in);
        q.size = ambience_get_f64(in);
        q.phase = ambience_get_f64(in);
        if (i + cottage_max_puffs >= puffs) {
            next.puffs[next.puff_count++] = q;
        }
    }
    size_t embers = ambience_get_count(in, cottage_ember_wire_bytes);
    next.ember_count = 0;
    for (size_t i = 0; i < embers; i++) {
        struct cottage_ember e;
        e.x = ambience_get_f64(in);
        e.y = ambience_get_f64(in);
        e.vx = ambience_get_f64(in);
        e.vy = ambience_get_f64(in);
        e.age = ambience_get_i32(in);
        e.life = ambience_get_i32(in);
        e.phase = ambience_get_f64(in);
        if (i + cottage_max_embers >= embers) {
            next.embers[next.ember_count++] = e;
        }
    }
    if (in->bad) {
        return status_ok; // the envelope's check says what was cut short
    }
    *c = next;
    return status_ok;
}

const struct ambience_effect_def ambience_cottage_chimney = {
    .name = AMBIENCE_S("cottage-chimney"),
    .ending_terminal = true,
    .knobs = cottage_knobs,
    .knob_count = sizeof cottage_knobs / sizeof cottage_knobs[0],
    .settings_size = sizeof(struct cottage_settings),
    .size = sizeof(struct cottage),
    .settle = cottage_settle,
    .init = cottage_init,
    .drop = ambience_proc_drop_self,
    .resize = cottage_resize,
    .step = cottage_step,
    .frame = cottage_frame,
    .trigger = cottage_trigger,
    .settings = cottage_get_settings,
    .configure = cottage_configure,
    .snapshot = cottage_put,
    .restore = cottage_restore,
    .persist = cottage_put,
    .restore_persisted = cottage_restore,
    .entropy = ambience_proc_entropy_self,
    .tick = ambience_proc_tick_self,
    .lifecycle = cottage_lifecycle,
    .log = ambience_proc_log_self,
};
