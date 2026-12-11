// Pond: a still pond under a pale sky, with a small flock of ducks circling their own centres on
// the water, leaving wake ripples, now and then diving or quacking; gusts stir it and calms settle
// it, an intro brings the motion up, and the ending lets it settle before carrying on (the Go's
// sim/pond.go).
#include <string.h>

#include "ambience_internal.h"

// The most ducks settle allows, and the most ripples the pond keeps.
enum : uint16_t { pond_max_ducks = 12, pond_max_ripples = 240 };

struct pond_settings {
    int intro_dur;
    double intro_drift;
    int ending_dur, ending_linger;
    double ending_fade;
    double waterline, wave_amp, wave_freq;
    int ripple_life;
    int duck_count;
    double circle_min, circle_max, swim_speed;
    int wake_rate;
    double water_hue, duck_hue, hue_spread, saturation, light_min, light_max;
    double dive_chance, quack_chance, gust_chance, calm_chance;
    int dive_dur, quack_burst, gust_dur;
    double gust_mult;
    int calm_dur;
    double calm_mult;
};

#define POND_KNOB(store, field, key, ...) AMBIENCE_KNOB_AS(store, struct pond_settings, field, key, __VA_ARGS__)

static const struct ambience_knob pond_knobs[] = {
    POND_KNOB(int, intro_dur, "intro_dur", "intro dur", spawn, "introduction", int, 10, 240, 5, 60, "intro",
            "Ticks spent fading the ducks and water highlights in at scene start."),
    POND_KNOB(double, intro_drift, "intro_drift", "intro drift", spawn, "introduction", float, 0.05, 0.6, 0.01, 0.20, "",
            "Starting fraction of the final swim speed and wake density during the intro."),
    POND_KNOB(int, ending_dur, "ending_dur", "ending dur", end, "ending", int, 10, 240, 5, 70, "ending",
            "Ticks spent slowing the ducks and dimming the pond before the scene clears."),
    POND_KNOB(int, ending_linger, "ending_linger", "ending linger", end, "ending", int, 0, 160, 5, 20, "",
            "Extra quiet ticks after the visible motion has mostly faded."),
    POND_KNOB(double, ending_fade, "ending_fade", "ending fade", end, "ending", float, 0.02, 0.5, 0.01, 0.12, "",
            "Residual motion fraction remaining at the very end of the outro."),
    POND_KNOB(double, waterline, "waterline", "waterline", lever, "pond", float, 0.2, 0.7, 0.01, 0.42, "",
            "Vertical position of the pond surface as a fraction of the frame height."),
    POND_KNOB(double, wave_amp, "wave_amp", "wave amp", lever, "pond", float, 0.2, 3, 0.1, 0.9, "",
            "Amplitude of the gentle surface undulation."),
    POND_KNOB(double, wave_freq, "wave_freq", "wave freq", lever, "pond", float, 0.05, 0.4, 0.01, 0.18, "",
            "Horizontal frequency of the surface wiggle."),
    POND_KNOB(int, ripple_life, "ripple_life", "ripple life", lever, "pond", int, 8, 80, 2, 28, "",
            "How many ticks a duck wake or quack ripple takes to fade out."),
    POND_KNOB(int, duck_count, "duck_count", "ducks", lever, "ducks", int, 1, 12, 1, 3, "",
            "Number of ducks circling on the pond."),
    POND_KNOB(double, circle_min, "circle_min", "circle min", lever, "ducks", float, 2, 18, 0.5, 6, "",
            "Smallest circle radius any duck may have, in pixels."),
    POND_KNOB(double, circle_max, "circle_max", "circle max", lever, "ducks", float, 4, 30, 0.5, 14, "",
            "Largest circle radius any duck may have, in pixels."),
    POND_KNOB(double, swim_speed, "swim_speed", "swim speed", lever, "ducks", float, 0.01, 0.2, 0.005, 0.06, "",
            "Base angular speed each duck advances around its circle each tick."),
    POND_KNOB(int, wake_rate, "wake_rate", "wake 1/", lever, "ducks", int, 1, 16, 1, 4, "",
            "One-in-N per-tick chance per duck of leaving a fresh wake ripple behind it."),
    POND_KNOB(double, water_hue, "water_hue", "water hue", lever, "color", float, 160, 240, 1, 198, "",
            "Base hue of the pond water. Lower values lean teal; higher values lean deeper blue."),
    POND_KNOB(double, duck_hue, "duck_hue", "duck hue", lever, "color", float, 0, 80, 1, 44, "",
            "Base hue of the ducks. Lower values lean brown; higher values lean yellow."),
    POND_KNOB(double, hue_spread, "hue_sp", "hue spread", lever, "color", float, 0, 30, 1, 12, "",
            "Variation between water, sky reflection, and duck plumage tones."),
    POND_KNOB(double, saturation, "sat", "saturation", lever, "color", float, 0.05, 0.85, 0.02, 0.42, "",
            "Overall scene saturation."),
    POND_KNOB(double, light_min, "lmin", "light min", lever, "color", float, 0.05, 0.4, 0.01, 0.14, "",
            "Minimum lightness used for the deepest water and duck shadow."),
    POND_KNOB(double, light_max, "lmax", "light max", lever, "color", float, 0.45, 0.95, 0.01, 0.78, "",
            "Maximum lightness used for sky reflection and duck highlight."),
    POND_KNOB(double, dive_chance, "dive_p", "dive", event, "", float, 0, 0.02, 0.0005, 0, "dive",
            "Per-tick chance of a duck ducking under for a few seconds and resurfacing."),
    POND_KNOB(double, quack_chance, "quack_p", "quack", event, "", float, 0, 0.02, 0.0005, 0, "quack",
            "Per-tick chance of a quack — a small burst of ripples at one duck's position."),
    POND_KNOB(double, gust_chance, "gust_p", "gust", event, "", float, 0, 0.02, 0.0005, 0, "gust",
            "Per-tick chance of a wind gust that briefly speeds the ducks up."),
    POND_KNOB(double, calm_chance, "calm_p", "calm", event, "", float, 0, 0.02, 0.0005, 0, "calm",
            "Per-tick chance of a calm interval that briefly slows the ducks down."),
    POND_KNOB(int, dive_dur, "dive_dur", "dive dur", event_mod, "dive", int, 6, 90, 2, 24, "",
            "Duration of a duck's dive in ticks before it pops back up."),
    POND_KNOB(int, quack_burst, "quack_burst", "quack burst", event_mod, "quack", int, 1, 6, 1, 2, "",
            "Number of extra ripples emitted on each quack."),
    POND_KNOB(int, gust_dur, "gust_dur", "gust dur", event_mod, "gust", int, 10, 160, 5, 40, "",
            "Duration of a wind gust window in ticks."),
    POND_KNOB(double, gust_mult, "gust_mult", "gust x", event_mod, "gust", float, 1.05, 3, 0.05, 1.8, "",
            "Swim-speed multiplier applied while a gust is active."),
    POND_KNOB(int, calm_dur, "calm_dur", "calm dur", event_mod, "calm", int, 10, 220, 5, 70, "",
            "Duration of a calm window in ticks."),
    POND_KNOB(double, calm_mult, "calm_mult", "calm x", event_mod, "calm", float, 0.1, 1, 0.05, 0.45, "",
            "Swim-speed multiplier applied while a calm is active."),
};

// A duck circling a centre given as a fraction of the frame, on a circle of radius pixels.
struct pond_duck {
    double cx, cy, radius, angle, angular_vel, hue;
    int dive_left, dive_total;
};

struct pond_ripple {
    double x, y, radius;
    int life, max_life;
};

// The pond's state first: the tests read it.
struct pond {
    int64_t tick;
    int intro_ticks, intro_total;
    int ending_ticks, ending_total, ending_fade;
    int gust_ticks;
    double gust_gain;
    int calm_ticks;
    int duck_count;
    struct pond_duck ducks[pond_max_ducks];
    struct pond_ripple *ripples;
    size_t ripples_len, ripples_cap;
    bool dirty;
    struct allocator *a;
    int w, h;
    struct ambience_grid grid;
    struct ambience_rng rng;
    struct pond_settings settings;
    struct ambience_log log;
};

static void pond_settle(void *settings) {
    struct pond_settings *s = settings;
    if (s->intro_dur <= 0) {
        s->intro_dur = 60;
    }
    s->intro_drift = ambience_clamp01(s->intro_drift);
    if (s->intro_drift == 0) {
        s->intro_drift = 0.20;
    }
    if (s->ending_dur <= 0) {
        s->ending_dur = 70;
    }
    s->ending_linger = ambience_imax(0, s->ending_linger);
    if (s->ending_fade <= 0) {
        s->ending_fade = 0.12;
    }
    s->ending_fade = ambience_clamp01(s->ending_fade);
    if (s->waterline <= 0) {
        s->waterline = 0.42;
    }
    s->waterline = ambience_clamp01(s->waterline);
    if (s->wave_amp <= 0) {
        s->wave_amp = 0.9;
    }
    if (s->wave_freq <= 0) {
        s->wave_freq = 0.18;
    }
    if (s->ripple_life <= 0) {
        s->ripple_life = 28;
    }
    if (s->duck_count <= 0) {
        s->duck_count = 3;
    }
    s->duck_count = ambience_imin(pond_max_ducks, s->duck_count);
    if (s->circle_min <= 0) {
        s->circle_min = 6;
    }
    if (s->circle_max <= 0) {
        s->circle_max = 14;
    }
    if (s->circle_max < s->circle_min) {
        double t = s->circle_min;
        s->circle_min = s->circle_max;
        s->circle_max = t;
    }
    if (s->swim_speed <= 0) {
        s->swim_speed = 0.06;
    }
    if (s->wake_rate <= 0) {
        s->wake_rate = 4;
    }
    if (s->water_hue == 0) {
        s->water_hue = 198;
    }
    if (s->duck_hue == 0) {
        s->duck_hue = 44;
    }
    s->hue_spread = fmax(0, s->hue_spread);
    if (s->saturation <= 0) {
        s->saturation = 0.42;
    }
    if (s->light_min <= 0) {
        s->light_min = 0.14;
    }
    if (s->light_max <= 0) {
        s->light_max = 0.78;
    }
    if (s->light_max < s->light_min) {
        double t = s->light_min;
        s->light_min = s->light_max;
        s->light_max = t;
    }
    s->dive_chance = fmax(0, s->dive_chance);
    s->quack_chance = fmax(0, s->quack_chance);
    s->gust_chance = fmax(0, s->gust_chance);
    s->calm_chance = fmax(0, s->calm_chance);
    if (s->dive_dur <= 0) {
        s->dive_dur = 24;
    }
    if (s->quack_burst <= 0) {
        s->quack_burst = 2;
    }
    if (s->gust_dur <= 0) {
        s->gust_dur = 40;
    }
    if (s->gust_mult <= 0) {
        s->gust_mult = 1.8;
    }
    if (s->calm_dur <= 0) {
        s->calm_dur = 70;
    }
    if (s->calm_mult <= 0 || s->calm_mult > 1) {
        s->calm_mult = 0.45;
    }
}

// Duck i of n: centres spread across the pond with a little jitter, just below the waterline.
static struct pond_duck pond_make_duck(struct pond *p, int i, int n) {
    const struct pond_settings *s = &p->settings;
    double x_frac = ((double)i + 0.5) / (double)n + (ambience_rng_float(&p->rng) - 0.5) * 0.08;
    x_frac = fmax(0.05, fmin(0.95, x_frac));
    double y_frac = fmin(0.92, s->waterline + 0.10 + ambience_rng_float(&p->rng) * 0.30);
    double r = s->circle_min + ambience_rng_float(&p->rng) * fmax(0, s->circle_max - s->circle_min);
    double dir = ambience_rng_float(&p->rng) < 0.5 ? -1.0 : 1.0;
    double vel = dir * s->swim_speed * (0.75 + ambience_rng_float(&p->rng) * 0.5);
    double hue = musl_fmod(s->duck_hue + (ambience_rng_float(&p->rng) - 0.5) * s->hue_spread + 360, 360);
    double angle = ambience_rng_float(&p->rng) * 2 * AMBIENCE_PI;
    return (struct pond_duck){
        .cx = x_frac, .cy = y_frac, .radius = r, .angle = angle, .angular_vel = vel, .hue = hue};
}

static void pond_spawn_ducks(struct pond *p) {
    int n = ambience_imax(1, p->settings.duck_count);
    p->duck_count = n;
    for (int i = 0; i < n; i++) {
        p->ducks[i] = pond_make_duck(p, i, n);
    }
}

static void pond_init(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings) {
    struct pond *p = self;
    p->a = a;
    p->w = w;
    p->h = h;
    ambience_grid_init(&p->grid, a, w, h);
    p->rng = ambience_rng_new(seed);
    memcpy(&p->settings, settings, sizeof p->settings);
    ambience_log_init(&p->log, a);
    p->gust_gain = 1;
    pond_spawn_ducks(p);
}

static void pond_drop_ripples(struct pond *p) {
    if (p->ripples != nullptr) {
        ALLOC_DROP(p->a, p->ripples, p->ripples_cap);
    }
    p->ripples = nullptr;
    p->ripples_len = p->ripples_cap = 0;
}

static void pond_drop(void *self) {
    struct pond *p = self;
    ambience_grid_drop(&p->grid);
    pond_drop_ripples(p);
    ambience_log_drop(&p->log);
}

// A fresh empty grid, painted at the next frame after a step (as the Go's Resize leaves it).
static void pond_resize(void *self, int w, int h) {
    struct pond *p = self;
    if (w <= 0 || h <= 0 || (w == p->w && h == p->h)) {
        return;
    }
    p->w = w;
    p->h = h;
    ambience_grid_resize(&p->grid, w, h);
}

// A change to the flock's count, circles or speed hatches a new flock.
static void pond_configure(void *self, const void *settings) {
    struct pond *p = self;
    const struct pond_settings *next = settings;
    bool respawn = next->duck_count != p->settings.duck_count || next->circle_min != p->settings.circle_min ||
                   next->circle_max != p->settings.circle_max || next->swim_speed != p->settings.swim_speed;
    memcpy(&p->settings, settings, sizeof p->settings);
    if (respawn) {
        pond_spawn_ducks(p);
    }
}

// Where a duck is on the grid: its circle squashed into an ellipse on the water.
static void pond_duck_pos(const struct pond *p, const struct pond_duck *d, double *x, double *y) {
    double cx = d->cx * (double)(p->w - 1);
    double cy = d->cy * (double)(p->h - 1);
    *x = cx + musl_cos(d->angle) * d->radius;
    *y = cy + musl_sin(d->angle) * d->radius * 0.45;
}

// A ripple from (x, y), dropping the oldest past the most the pond keeps.
static void pond_emit_ripple(struct pond *p, double x, double y, int life) {
    life = ambience_imax(1, life);
    AMBIENCE_RESERVE(p->a, p->ripples, p->ripples_cap, p->ripples_len + 1);
    p->ripples[p->ripples_len++] = (struct pond_ripple){.x = x, .y = y, .life = life, .max_life = life};
    if (p->ripples_len > pond_max_ripples) {
        size_t extra = p->ripples_len - pond_max_ripples;
        memmove(p->ripples, &p->ripples[extra], pond_max_ripples * sizeof p->ripples[0]);
        p->ripples_len = pond_max_ripples;
    }
}

// A duck on the surface, picked at random, dives with a ripple.
static void pond_dive(struct pond *p, const char *verb) {
    int surface = 0;
    for (int i = 0; i < p->duck_count; i++) {
        surface += p->ducks[i].dive_left == 0 ? 1 : 0;
    }
    if (surface == 0) {
        return;
    }
    int target = ambience_rng_intn(&p->rng, surface);
    int count = 0;
    for (int i = 0; i < p->duck_count; i++) {
        struct pond_duck *d = &p->ducks[i];
        if (d->dive_left != 0) {
            continue;
        }
        if (count == target) {
            int dur = ambience_jitter_int(&p->rng, p->settings.dive_dur, 0.25);
            d->dive_left = dur;
            d->dive_total = dur;
            double x;
            double y;
            pond_duck_pos(p, d, &x, &y);
            pond_emit_ripple(p, x, y, dur + 8);
            ambience_log_add(&p->log, p->tick, STR("dive"), "%s duck %d (dur=%d)", verb, i + 1, dur);
            return;
        }
        count++;
    }
}

// A duck, picked at random, quacks a burst of ripples.
static void pond_quack(struct pond *p, const char *verb) {
    if (p->duck_count == 0) {
        return;
    }
    int idx = ambience_rng_intn(&p->rng, p->duck_count);
    double x;
    double y;
    pond_duck_pos(p, &p->ducks[idx], &x, &y);
    int burst = ambience_imax(1, p->settings.quack_burst);
    int life = p->settings.ripple_life > 0 ? p->settings.ripple_life : 24;
    for (int i = 0; i < burst; i++) {
        double offset_x = (ambience_rng_float(&p->rng) - 0.5) * 2;
        double offset_y = (ambience_rng_float(&p->rng) - 0.5) * 1;
        pond_emit_ripple(p, x + offset_x, y + offset_y, life + i * 4);
    }
    ambience_log_add(&p->log, p->tick, STR("quack"), "%s duck %d (burst=%d)", verb, idx + 1, burst);
}

static void pond_start_gust(struct pond *p, const char *verb) {
    int dur = ambience_jitter_int(&p->rng, p->settings.gust_dur, 0.3);
    p->gust_ticks = dur;
    p->gust_gain = fmax(1, p->settings.gust_mult * (0.85 + ambience_rng_float(&p->rng) * 0.3));
    ambience_log_add(&p->log, p->tick, STR("gust"), "%s (dur=%d, x%.2f)", verb, dur, p->gust_gain);
}

static void pond_start_calm(struct pond *p, const char *verb) {
    int dur = ambience_jitter_int(&p->rng, p->settings.calm_dur, 0.3);
    p->calm_ticks = dur;
    ambience_log_add(&p->log, p->tick, STR("calm"), "%s (dur=%d, x%.2f)", verb, dur, p->settings.calm_mult);
}

static void pond_start_intro(struct pond *p) {
    p->intro_total = p->settings.intro_dur > 0 ? p->settings.intro_dur : 60;
    p->intro_ticks = p->intro_total;
    p->ending_ticks = 0;
    p->ending_total = 0;
    p->ending_fade = 0;
    p->gust_ticks = 0;
    p->gust_gain = 1;
    p->calm_ticks = 0;
    for (int i = 0; i < p->duck_count; i++) {
        p->ducks[i].dive_left = 0;
        p->ducks[i].dive_total = 0;
    }
}

static void pond_start_ending(struct pond *p) {
    p->intro_ticks = 0;
    p->intro_total = 0;
    p->gust_ticks = 0;
    p->gust_gain = 1;
    p->calm_ticks = 0;
    p->ending_fade = p->settings.ending_dur > 0 ? p->settings.ending_dur : 70;
    int linger = ambience_imax(0, p->settings.ending_linger);
    p->ending_total = p->ending_fade + linger;
    if (p->ending_total < 1) {
        p->ending_total = p->ending_fade;
    }
    p->ending_ticks = p->ending_total;
}

// How much the water and ducks move: raised by a gust, lowered by a calm, rising through the intro
// and settling through the ending.
static double pond_motion(const struct pond *p) {
    const struct pond_settings *s = &p->settings;
    double level = 1.0;
    if (p->gust_ticks > 0) {
        level *= p->gust_gain;
    }
    if (p->calm_ticks > 0) {
        level *= s->calm_mult;
    }
    if (p->intro_ticks > 0 && p->intro_total > 0) {
        level *= s->intro_drift + (1 - s->intro_drift) * ambience_phase_progress(p->intro_total, p->intro_ticks);
    }
    if (p->ending_ticks > 0 && p->ending_total > 0) {
        level *= 1 - (1 - s->ending_fade) * ambience_phase_progress(p->ending_total, p->ending_ticks);
    }
    return fmax(0.04, level);
}

// A diving duck counts down and resurfaces with a ripple; one on the surface swims on round its
// circle, now and then leaving a wake ripple just behind it.
static void pond_step_ducks(struct pond *p) {
    const struct pond_settings *s = &p->settings;
    double motion = pond_motion(p);
    for (int i = 0; i < p->duck_count; i++) {
        struct pond_duck *d = &p->ducks[i];
        double x;
        double y;
        if (d->dive_left > 0) {
            d->dive_left--;
            if (d->dive_left == 0) {
                pond_duck_pos(p, d, &x, &y);
                pond_emit_ripple(p, x, y, s->ripple_life);
                ambience_log_add(&p->log, p->tick, STR("dive"), "duck %d resurfaced", i + 1);
            }
            continue;
        }
        d->angle += d->angular_vel * motion;
        if (s->wake_rate > 0 && ambience_rng_intn(&p->rng, s->wake_rate) == 0) {
            pond_duck_pos(p, d, &x, &y);
            double wake_angle = d->angle - copysign(AMBIENCE_PI / 2, d->angular_vel);
            double tx = x - musl_cos(wake_angle) * 0.6;
            double ty = y - musl_sin(wake_angle) * 0.6 * 0.45;
            int life = ambience_imax(4, (int)round((double)s->ripple_life * (0.35 + 0.4 * motion)));
            pond_emit_ripple(p, tx, ty, life);
        }
    }
}

static void pond_roll(struct pond *p) {
    const struct pond_settings *s = &p->settings;
    if (s->dive_chance > 0 && ambience_rng_float(&p->rng) < s->dive_chance) {
        pond_dive(p, "rolled");
    }
    if (s->quack_chance > 0 && ambience_rng_float(&p->rng) < s->quack_chance) {
        pond_quack(p, "rolled");
    }
    if (p->gust_ticks == 0 && s->gust_chance > 0 && ambience_rng_float(&p->rng) < s->gust_chance) {
        pond_start_gust(p, "started");
    }
    if (p->calm_ticks == 0 && s->calm_chance > 0 && ambience_rng_float(&p->rng) < s->calm_chance) {
        pond_start_calm(p, "started");
    }
}

static void pond_step_ripples(struct pond *p) {
    size_t kept = 0;
    for (size_t i = 0; i < p->ripples_len; i++) {
        struct pond_ripple r = p->ripples[i];
        r.radius += 0.35;
        r.life--;
        if (r.life > 0 && r.radius < (double)p->w) {
            p->ripples[kept++] = r;
        }
    }
    p->ripples_len = kept;
}

static void pond_step(void *self) {
    struct pond *p = self;
    p->tick++;
    if (p->intro_ticks > 0) {
        p->intro_ticks--;
    }
    if (p->ending_ticks > 0) {
        p->ending_ticks--;
    }
    if (p->gust_ticks > 0) {
        p->gust_ticks--;
        if (p->gust_ticks == 0) {
            p->gust_gain = 1;
        }
    }
    if (p->calm_ticks > 0) {
        p->calm_ticks--;
    }
    pond_step_ducks(p);
    if (p->intro_ticks <= 0 && p->ending_ticks <= 0) {
        pond_roll(p);
    }
    pond_step_ripples(p);
    p->dirty = true;
}

static int pond_surface_row(const struct pond *p) {
    int row = (int)round((double)(p->h - 1) * p->settings.waterline);
    row = ambience_imax(1, row);
    return row >= p->h ? p->h - 1 : row;
}

// The sky above the waterline, lighter toward it.
static void pond_paint_sky(const struct pond *p, struct ambience_canvas *cv, int surface) {
    const struct pond_settings *s = &p->settings;
    if (surface <= 0) {
        return;
    }
    double hue = musl_fmod(s->water_hue + s->hue_spread * 0.6 + 360, 360);
    double sat = ambience_clamp01(s->saturation * 0.5);
    for (int y = 0; y < surface; y++) {
        double t = surface > 1 ? (double)y / (double)(surface - 1) : 1.0;
        double light = ambience_clamp01(s->light_max * (0.55 + 0.35 * t) + s->light_min * 0.1);
        ambience_fill_rect(cv, 0, y, p->w, 1, ambience_hsl_to_rgb(hue, sat, light));
    }
}

// The water below, darker with depth and rippled by waves and shimmer, with a bright meniscus
// riding the waves along the waterline.
static void pond_paint_water(struct pond *p, struct ambience_canvas *cv, int surface) {
    const struct pond_settings *s = &p->settings;
    if (surface >= p->h) {
        return;
    }
    double hue = musl_fmod(s->water_hue + 360, 360);
    double sat = ambience_clamp01(s->saturation);
    double depth = fmax(1, (double)(p->h - 1 - surface));
    double motion = pond_motion(p);
    double *waves = ALLOC(p->a, double, (size_t)p->w);
    for (int x = 0; x < p->w; x++) {
        waves[x] = musl_sin((double)x * s->wave_freq + (double)p->tick * 0.06);
    }
    for (int y = surface; y < p->h; y++) {
        double d = (double)(y - surface) / depth;
        double base_light = ambience_clamp01(s->light_min + (s->light_max - s->light_min) * (0.55 - 0.35 * d));
        double shimmer = musl_sin((double)y * 0.27 + (double)p->tick * 0.05);
        for (int x = 0; x < p->w; x++) {
            double light = ambience_clamp01(base_light + (s->light_max - s->light_min) * 0.05 * waves[x] * motion +
                                            0.02 * shimmer);
            double hue_shift = musl_sin((double)x * 0.05 + (double)y * 0.04) * s->hue_spread * 0.15;
            *ambience_cell(&p->grid, x, y) = (struct ambience_pixel){
                .filled = true, .c = ambience_hsl_to_rgb(ambience_mod_small(hue + hue_shift + 360, 360), sat, light)};
        }
    }
    ALLOC_DROP(p->a, waves, (size_t)p->w);
    struct ambience_rgba highlight = ambience_hsl_to_rgb(musl_fmod(hue - 6 + 360, 360), ambience_clamp01(sat * 0.7),
                                                         ambience_clamp01(s->light_max * 0.95));
    for (int x = 0; x < p->w; x++) {
        double wave = musl_sin((double)x * s->wave_freq + (double)p->tick * 0.08);
        int row = surface + (int)round(wave * s->wave_amp * motion * 0.5);
        row = ambience_imax(surface, ambience_imin(p->h - 1, row));
        ambience_paint_px(cv, x, row, highlight);
    }
}

// Each ripple's rim: four points of an ellipse squashed onto the water, fading with its life.
static void pond_paint_ripples(const struct pond *p, struct ambience_canvas *cv, int surface) {
    const struct pond_settings *s = &p->settings;
    double hue = musl_fmod(s->water_hue + 12 + 360, 360);
    for (size_t i = 0; i < p->ripples_len; i++) {
        const struct pond_ripple *r = &p->ripples[i];
        double fade = ambience_clamp01((double)r->life / fmax(1, (double)r->max_life));
        if (fade <= 0) {
            continue;
        }
        double light = ambience_clamp01(s->light_min + (s->light_max - s->light_min) * (0.5 + 0.45 * fade));
        struct ambience_rgba c = ambience_hsl_to_rgb(hue, ambience_clamp01(s->saturation * 0.6), light);
        int xs[2] = {(int)round(r->x - r->radius), (int)round(r->x + r->radius)};
        int ys[2] = {(int)round(r->y - r->radius * 0.45), (int)round(r->y + r->radius * 0.45)};
        for (int k = 0; k < 2; k++) {
            int y = (int)round(r->y);
            if (xs[k] >= 0 && xs[k] < p->w && y > surface && y < p->h) {
                ambience_paint_px(cv, xs[k], y, c);
            }
        }
        for (int k = 0; k < 2; k++) {
            int x = (int)round(r->x);
            if (ys[k] > surface && ys[k] < p->h && x >= 0 && x < p->w) {
                ambience_paint_px(cv, x, ys[k], c);
            }
        }
    }
}

// Each duck on the water: a two-cell body, a head above, and a bill ahead of the head the way it
// swims; a diving duck shows only a bubble.
static void pond_paint_ducks(const struct pond *p, struct ambience_canvas *cv, int surface) {
    const struct pond_settings *s = &p->settings;
    double sat = ambience_clamp01(s->saturation * 0.9);
    double body_light = ambience_clamp01(s->light_min + (s->light_max - s->light_min) * 0.6);
    double head_light = ambience_clamp01(s->light_min + (s->light_max - s->light_min) * 0.78);
    double bill_light = ambience_clamp01(s->light_max * 0.92);
    for (int i = 0; i < p->duck_count; i++) {
        const struct pond_duck *d = &p->ducks[i];
        double x;
        double y;
        pond_duck_pos(p, d, &x, &y);
        int col = (int)round(x);
        int row = (int)round(y);
        if (row <= surface || row >= p->h || col < 0 || col >= p->w) {
            continue;
        }
        if (d->dive_left > 0) {
            struct ambience_rgba pip =
                ambience_hsl_to_rgb(musl_fmod(s->water_hue + 360, 360), ambience_clamp01(s->saturation * 0.5),
                                    ambience_clamp01(s->light_max * 0.9));
            ambience_paint_px(cv, col, row, pip);
            continue;
        }
        double hue = musl_fmod(d->hue + 360, 360);
        struct ambience_rgba body = ambience_hsl_to_rgb(hue, sat, body_light);
        struct ambience_rgba head =
            ambience_hsl_to_rgb(musl_fmod(hue + 8 + 360, 360), ambience_clamp01(sat * 0.85), head_light);
        struct ambience_rgba bill =
            ambience_hsl_to_rgb(musl_fmod(hue - 12 + 360, 360), ambience_clamp01(sat * 0.9), bill_light);
        ambience_paint_px(cv, col, row, body);
        ambience_paint_px(cv, col - 1, row, body);
        ambience_paint_px(cv, col, row - 1, head);
        double tangent = -musl_sin(d->angle) * copysign(1, d->angular_vel);
        ambience_paint_px(cv, col + (tangent < 0 ? -1 : 1), row - 1, bill);
    }
}

// The grid repainted from the state when a step or restore has left it stale (the Go's GridCopy).
static const struct ambience_grid *pond_frame(void *self) {
    struct pond *p = self;
    if (!p->dirty) {
        return &p->grid;
    }
    p->dirty = false;
    if (p->w <= 0 || p->h <= 0) {
        return &p->grid;
    }
    ambience_grid_clear(&p->grid);
    struct ambience_canvas cv = {.g = &p->grid, .w = p->w, .h = p->h, .tick = p->tick};
    int surface = pond_surface_row(p);
    pond_paint_sky(p, &cv, surface);
    pond_paint_water(p, &cv, surface);
    pond_paint_ripples(p, &cv, surface);
    pond_paint_ducks(p, &cv, surface);
    return &p->grid;
}

static bool pond_trigger(void *self, str name) {
    struct pond *p = self;
    if (str_eq(name, STR("dive"))) {
        pond_dive(p, "triggered");
    } else if (str_eq(name, STR("quack"))) {
        pond_quack(p, "triggered");
    } else if (str_eq(name, STR("gust"))) {
        pond_start_gust(p, "triggered");
    } else if (str_eq(name, STR("calm"))) {
        pond_start_calm(p, "triggered");
    } else if (str_eq(name, STR("intro"))) {
        pond_start_intro(p);
        ambience_log_add(&p->log, p->tick, STR("intro"), "started (dur=%d, drift=%.2f)", p->intro_total,
                         p->settings.intro_drift);
    } else if (str_eq(name, STR("ending"))) {
        pond_start_ending(p);
        ambience_log_add(&p->log, p->tick, STR("ending"), "started (fade=%d, linger=%d)", p->ending_fade,
                         p->ending_total - p->ending_fade);
    } else {
        return false;
    }
    return true;
}

static const void *pond_get_settings(void *self) {
    struct pond *p = self;
    return &p->settings;
}

// The ending is not terminal: once it runs out the pond carries on.
static enum ambience_lifecycle pond_lifecycle(void *self) {
    struct pond *p = self;
    if (p->intro_ticks > 0) {
        return ambience_lifecycle_intro;
    }
    if (p->ending_ticks > 0) {
        return ambience_lifecycle_ending;
    }
    return ambience_lifecycle_running;
}

// The bytes a duck and a ripple take on the wire.
static constexpr size_t pond_duck_wire_bytes = sizeof(double[6]) + sizeof(int32_t[2]);
static constexpr size_t pond_ripple_wire_bytes = sizeof(double[3]) + sizeof(int32_t[2]);

// The Go's PondState, generator, ducks and ripples, as both the snapshot and the persisted state
// carry them.
static void pond_put(void *self, struct buf *out) {
    struct pond *p = self;
    ambience_put_i64(out, p->tick);
    ambience_put_i32(out, p->intro_ticks);
    ambience_put_i32(out, p->intro_total);
    ambience_put_i32(out, p->ending_ticks);
    ambience_put_i32(out, p->ending_total);
    ambience_put_u8(out, pond_lifecycle(p));
    ambience_put_i32(out, p->ending_fade);
    ambience_put_i32(out, p->gust_ticks);
    ambience_put_f64(out, p->gust_gain);
    ambience_put_i32(out, p->calm_ticks);
    ambience_put_u64(out, p->rng.state);
    ambience_put_u32(out, (uint32_t)p->duck_count);
    for (int i = 0; i < p->duck_count; i++) {
        const struct pond_duck *d = &p->ducks[i];
        ambience_put_f64(out, d->cx);
        ambience_put_f64(out, d->cy);
        ambience_put_f64(out, d->radius);
        ambience_put_f64(out, d->angle);
        ambience_put_f64(out, d->angular_vel);
        ambience_put_f64(out, d->hue);
        ambience_put_i32(out, d->dive_left);
        ambience_put_i32(out, d->dive_total);
    }
    ambience_put_u32(out, (uint32_t)p->ripples_len);
    for (size_t i = 0; i < p->ripples_len; i++) {
        const struct pond_ripple *r = &p->ripples[i];
        ambience_put_f64(out, r->x);
        ambience_put_f64(out, r->y);
        ambience_put_f64(out, r->radius);
        ambience_put_i32(out, r->life);
        ambience_put_i32(out, r->max_life);
    }
}

// Reads what pond_put wrote, applying it only when all of it was there. With no ducks a new flock
// hatches from the restored generator, as in the Go; ducks past the most settle allows drop out.
STATUS static enum status pond_restore_with(struct pond *p, struct ambience_wire *in, bool repaint) {
    struct pond next = *p;
    next.tick = ambience_get_i64(in);
    next.intro_ticks = ambience_get_i32(in);
    next.intro_total = ambience_get_i32(in);
    next.ending_ticks = ambience_get_i32(in);
    next.ending_total = ambience_get_i32(in);
    (void)ambience_get_u8(in); // the lifecycle: derived
    next.ending_fade = ambience_get_i32(in);
    next.gust_ticks = ambience_get_i32(in);
    next.gust_gain = ambience_get_f64(in);
    next.calm_ticks = ambience_get_i32(in);
    uint64_t state = ambience_get_u64(in);
    size_t ducks = ambience_get_count(in, pond_duck_wire_bytes);
    next.duck_count = 0;
    for (size_t i = 0; i < ducks; i++) {
        struct pond_duck d;
        d.cx = ambience_get_f64(in);
        d.cy = ambience_get_f64(in);
        d.radius = ambience_get_f64(in);
        d.angle = ambience_get_f64(in);
        d.angular_vel = ambience_get_f64(in);
        d.hue = ambience_get_f64(in);
        d.dive_left = ambience_get_i32(in);
        d.dive_total = ambience_get_i32(in);
        if (next.duck_count < pond_max_ducks) {
            next.ducks[next.duck_count++] = d;
        }
    }
    size_t n = ambience_get_count(in, pond_ripple_wire_bytes);
    struct pond_ripple *ripples = n == 0 ? nullptr : ALLOC(p->a, struct pond_ripple, n);
    for (size_t i = 0; i < n; i++) {
        ripples[i].x = ambience_get_f64(in);
        ripples[i].y = ambience_get_f64(in);
        ripples[i].radius = ambience_get_f64(in);
        ripples[i].life = ambience_get_i32(in);
        ripples[i].max_life = ambience_get_i32(in);
    }
    if (in->bad) {
        if (ripples != nullptr) {
            ALLOC_DROP(p->a, ripples, n);
        }
        return status_ok; // the envelope's check says what was cut short
    }
    *p = next;
    if (p->gust_gain == 0) {
        p->gust_gain = 1;
    }
    if (state != 0) {
        ambience_rng_set_state(&p->rng, state);
    }
    if (p->duck_count == 0) {
        pond_spawn_ducks(p);
    }
    pond_drop_ripples(p);
    p->ripples = ripples;
    p->ripples_len = p->ripples_cap = n;
    if (repaint) {
        p->dirty = true;
    }
    return status_ok;
}

// A snapshot restore repaints at the next frame; a persisted one waits for a step, as in the Go.
STATUS static enum status pond_restore(void *self, struct ambience_wire *in, struct error *err) {
    (void)err;
    return pond_restore_with(self, in, true);
}

STATUS static enum status pond_restore_persisted(void *self, struct ambience_wire *in, struct error *err) {
    (void)err;
    return pond_restore_with(self, in, false);
}

static void pond_entropy(void *self, int64_t delta) {
    struct pond *p = self;
    ambience_rng_mix(&p->rng, delta);
}

static int64_t pond_tick(void *self) {
    struct pond *p = self;
    return p->tick;
}

static struct ambience_log *pond_log(void *self) {
    struct pond *p = self;
    return &p->log;
}

const struct ambience_effect_def ambience_pond = {
    .name = AMBIENCE_S("pond"),
    .bare_zero = true,
    .knobs = pond_knobs,
    .knob_count = sizeof pond_knobs / sizeof pond_knobs[0],
    .settings_size = sizeof(struct pond_settings),
    .size = sizeof(struct pond),
    .settle = pond_settle,
    .init = pond_init,
    .drop = pond_drop,
    .resize = pond_resize,
    .step = pond_step,
    .frame = pond_frame,
    .trigger = pond_trigger,
    .settings = pond_get_settings,
    .configure = pond_configure,
    .snapshot = pond_put,
    .restore = pond_restore,
    .persist = pond_put,
    .restore_persisted = pond_restore_persisted,
    .entropy = pond_entropy,
    .tick = pond_tick,
    .lifecycle = pond_lifecycle,
    .log = pond_log,
};
