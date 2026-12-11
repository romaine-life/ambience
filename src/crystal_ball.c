// Crystal ball: an orb on a stand holding a slow spiral of mist, now and then a fleeting vision
// forming in it, with glow pulses, swirls and clearings, an intro that gathers the mist and an
// ending that clears it and leaves the orb dark until the next intro (the Go's
// sim/crystal_ball.go).
#include <stdlib.h>
#include <string.h>

#include "ambience_internal.h"

// The Go's crystalBallTicksPerSecond and crystalBallVisionDefaultP.
static constexpr int crystal_ticks_per_second = 60;
static constexpr double crystal_vision_default_p = 0.00055;

struct crystal_settings {
    double swirl;
    double mist_rate;
    double vision_chance;
    double glow_pulse;
    double hue;
};

#define CRYSTAL_KNOB(field, key, ...) AMBIENCE_KNOB_AS(double, struct crystal_settings, field, key, __VA_ARGS__)

static const struct ambience_knob crystal_knobs[] = {
    CRYSTAL_KNOB(mist_rate, "mistRate", "mist rate", spawn, "orb", float, 0.18, 1.45, 0.05, 0.74, "intro",
                 "Density of the contained mist wisps; fire intro to gather the mist."),
    CRYSTAL_KNOB(swirl, "swirl", "swirl", lever, "motion", float, 0.12, 1.8, 0.05, 0.72, "swirl",
                 "Speed of the internal spiral; higher values tighten the slow hypnotic turn."),
    CRYSTAL_KNOB(vision_chance, "visionChance", "vision chance", event, "vision", float, 0.00005, 0.003, 0.00005,
                 crystal_vision_default_p, "vision-form", "Average cadence for a fleeting vision to coalesce from the mist."),
    CRYSTAL_KNOB(glow_pulse, "glowPulse", "glow pulse", event_mod, "glow", float, 0.12, 1.4, 0.05, 0.64, "glow-pulse",
                 "Strength of the soft inner pulse when glow-pulse fires."),
    CRYSTAL_KNOB(hue, "hue", "hue", lever, "scene", float, 0, 359, 1, 276, "ending",
                 "Mystic hue; fire ending to clear the mist and dim the ball."),
};

// The orb's timers first: the tests read them.
struct crystal_ball {
    int64_t tick;
    int intro_ticks, intro_total;
    int ending_ticks, ending_total;
    int clear_ticks, clear_total;
    int vision_ticks, vision_total, vision_kind;
    int glow_ticks, glow_total;
    int swirl_ticks, swirl_total;
    int vision_cooldown;
    bool ball_dark;
    uint64_t vision_seed, mist_seed;
    struct allocator *a;
    int w, h;
    struct ambience_grid grid;
    struct ambience_rng rng;
    struct crystal_settings settings;
    struct ambience_log log;
};

static void crystal_settle(void *settings) {
    struct crystal_settings *s = settings;
    if (s->swirl <= 0) {
        s->swirl = 0.72;
    }
    s->swirl = fmax(0.08, fmin(2.2, s->swirl));
    if (s->mist_rate <= 0) {
        s->mist_rate = 0.74;
    }
    s->mist_rate = fmax(0.12, fmin(1.7, s->mist_rate));
    if (s->vision_chance <= 0) {
        s->vision_chance = crystal_vision_default_p;
    }
    s->vision_chance = fmax(0.00005, fmin(0.004, s->vision_chance));
    if (s->glow_pulse <= 0) {
        s->glow_pulse = 0.64;
    }
    s->glow_pulse = fmax(0.08, fmin(1.6, s->glow_pulse));
    if (ambience_unset(s->hue)) {
        s->hue = 276;
    }
    // Into [0, 360), where the Go leaves a hue below -360 negative and takes one that wraps to 0
    // (360) for unset when it settles again.
    s->hue = musl_fmod(s->hue + 360, 360);
    if (s->hue < 0) {
        s->hue += 360;
    }
    s->hue = ambience_kept_zero(s->hue);
}

// The wait before the next vision forms of itself: 20 to 40 seconds at the default chance,
// shorter as the chance rises, kept within 5 seconds and 2 minutes.
static void crystal_schedule_vision(struct crystal_ball *b) {
    if (b->settings.vision_chance <= 0) {
        b->vision_cooldown = 0;
        return;
    }
    int base = (20 + ambience_rng_intn(&b->rng, 21)) * crystal_ticks_per_second;
    double scale = sqrt(crystal_vision_default_p / b->settings.vision_chance);
    int delay = (int)round((double)base * scale);
    b->vision_cooldown = ambience_imax(5 * crystal_ticks_per_second, ambience_imin(120 * crystal_ticks_per_second, delay));
}

static void crystal_init(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings) {
    struct crystal_ball *b = self;
    b->a = a;
    b->w = w;
    b->h = h;
    ambience_grid_init(&b->grid, a, w, h);
    b->rng = ambience_rng_new(seed);
    memcpy(&b->settings, settings, sizeof b->settings);
    ambience_log_init(&b->log, a);
    b->vision_kind = -1;
    b->mist_seed = ambience_rng_u64(&b->rng);
    crystal_schedule_vision(b);
}

static void crystal_drop(void *self) {
    struct crystal_ball *b = self;
    ambience_grid_drop(&b->grid);
    ambience_log_drop(&b->log);
}

static void crystal_resize(void *self, int w, int h) {
    struct crystal_ball *b = self;
    if (w <= 0 || h <= 0) {
        return;
    }
    b->w = w;
    b->h = h;
}

static void crystal_start_vision(struct crystal_ball *b, const char *verb) {
    int dur = ambience_jitter_int(&b->rng, 260, 0.22);
    b->vision_ticks = dur;
    b->vision_total = dur;
    b->vision_kind = ambience_rng_intn(&b->rng, 4);
    b->vision_seed = ambience_rng_u64(&b->rng);
    b->vision_cooldown = 0;
    ambience_log_add(&b->log, b->tick, STR("vision-form"), "%s (shape=%d, dur=%d)", verb, b->vision_kind, dur);
}

static void crystal_start_glow_pulse(struct crystal_ball *b, const char *verb) {
    int base = 70 + (int)round(70 * b->settings.glow_pulse);
    int dur = ambience_jitter_int(&b->rng, base, 0.12);
    b->glow_ticks = dur;
    b->glow_total = dur;
    ambience_log_add(&b->log, b->tick, STR("glow-pulse"), "%s (dur=%d, strength=%.2f)", verb, dur, b->settings.glow_pulse);
}

static void crystal_start_swirl(struct crystal_ball *b, const char *verb) {
    int dur = ambience_jitter_int(&b->rng, 180, 0.18);
    b->swirl_ticks = dur;
    b->swirl_total = dur;
    ambience_log_add(&b->log, b->tick, STR("swirl"), "%s (dur=%d, swirl=%.2f)", verb, dur, b->settings.swirl);
}

static void crystal_drop_vision(struct crystal_ball *b) {
    b->vision_ticks = 0;
    b->vision_total = 0;
    b->vision_kind = -1;
    b->vision_seed = 0;
}

static void crystal_start_clear(struct crystal_ball *b, const char *verb) {
    int dur = ambience_jitter_int(&b->rng, 210, 0.16);
    b->clear_ticks = dur;
    b->clear_total = dur;
    crystal_drop_vision(b);
    ambience_log_add(&b->log, b->tick, STR("clear"), "%s (dur=%d)", verb, dur);
}

static void crystal_start_intro(struct crystal_ball *b) {
    b->ball_dark = false;
    b->ending_ticks = 0;
    b->ending_total = 0;
    b->clear_ticks = 0;
    b->clear_total = 0;
    b->intro_total = 180;
    b->intro_ticks = b->intro_total;
    crystal_start_glow_pulse(b, "intro");
    crystal_schedule_vision(b);
    ambience_log_add(&b->log, b->tick, STR("intro"), "mist gathered (dur=%d)", b->intro_total);
}

static void crystal_start_ending(struct crystal_ball *b) {
    b->ball_dark = false;
    b->intro_ticks = 0;
    b->intro_total = 0;
    b->clear_ticks = 0;
    b->clear_total = 0;
    crystal_drop_vision(b);
    b->vision_cooldown = 0;
    b->ending_total = 300;
    b->ending_ticks = b->ending_total;
    ambience_log_add(&b->log, b->tick, STR("ending"), "clearing to terminal dim (dur=%d)", b->ending_total);
}

static void crystal_finish_ending(struct crystal_ball *b) {
    b->ball_dark = true;
    b->ending_total = 0;
    b->glow_ticks = 0;
    b->glow_total = 0;
    b->swirl_ticks = 0;
    b->swirl_total = 0;
    ambience_log_add(&b->log, b->tick, STR("clear"), "mist cleared; orb dark");
}

static void crystal_count_down(int *v) {
    if (*v > 0) {
        (*v)--;
    }
}

static void crystal_dec_timers(struct crystal_ball *b) {
    crystal_count_down(&b->intro_ticks);
    crystal_count_down(&b->ending_ticks);
    crystal_count_down(&b->clear_ticks);
    crystal_count_down(&b->vision_ticks);
    crystal_count_down(&b->glow_ticks);
    crystal_count_down(&b->swirl_ticks);
    crystal_count_down(&b->vision_cooldown);
    if (b->intro_ticks <= 0) {
        b->intro_total = 0;
    }
    if (b->clear_ticks <= 0) {
        b->clear_total = 0;
    }
    if (b->glow_ticks <= 0) {
        b->glow_total = 0;
    }
    if (b->swirl_ticks <= 0) {
        b->swirl_total = 0;
    }
}

static void crystal_step(void *self) {
    struct crystal_ball *b = self;
    b->tick++;
    int prev_ending = b->ending_ticks;
    int prev_vision = b->vision_ticks;
    crystal_dec_timers(b);
    if (prev_ending > 0 && b->ending_ticks <= 0) {
        crystal_finish_ending(b);
        return;
    }
    if (prev_vision > 0 && b->vision_ticks <= 0) {
        b->vision_total = 0;
        b->vision_kind = -1;
        b->vision_seed = 0;
        if (!b->ball_dark && b->ending_ticks <= 0) {
            crystal_schedule_vision(b);
        }
    }
    if (b->ball_dark || b->ending_ticks > 0 || b->intro_ticks > 0 || b->clear_ticks > 0 || b->vision_cooldown > 0) {
        return;
    }
    if (b->vision_ticks <= 0) {
        crystal_start_vision(b, "started");
    }
}

// A fixed number in [0, 1) for salt, from seed (a splitmix64 finish).
static double crystal_hash(uint64_t seed, int salt) {
    uint64_t x = seed + ((uint64_t)salt * 0x9e3779b97f4a7c15U);
    x ^= x >> 30;
    x *= 0xbf58476d1ce4e5b9U;
    x ^= x >> 27;
    x *= 0x94d049bb133111ebU;
    x ^= x >> 31;
    return (double)(x & 0x1fffffffffffffU) / 0x1p53;
}

static bool crystal_inside_orb(double x, double y, double cx, double cy, double rx, double ry) {
    double dx = (x - cx) / rx;
    double dy = (y - cy) / ry;
    return dx * dx + dy * dy <= 1;
}

// The orb's shape on the grid: its centre and radii.
struct crystal_orb {
    double cx, cy, rx, ry;
};

// The mist's density, the glow's strength and the scene's brightness, from the breathing, the
// pulse and the phase the orb is in.
static void crystal_levels(const struct crystal_ball *b, double *mist_out, double *glow_out, double *dim_out) {
    double dim = 1;
    double mist = b->settings.mist_rate;
    double breath = 0.5 + 0.5 * musl_sin((double)b->tick * 0.026);
    double glow = 0.46 + 0.28 * breath;
    if (b->glow_ticks > 0 && b->glow_total > 0) {
        double p = ambience_phase_progress(b->glow_total, b->glow_ticks);
        glow += b->settings.glow_pulse * musl_sin(AMBIENCE_PI * p) * 0.58;
    }
    if (b->intro_ticks > 0 && b->intro_total > 0) {
        double p = ambience_phase_progress(b->intro_total, b->intro_ticks);
        dim *= 0.18 + 0.82 * p;
        mist *= 0.08 + 0.92 * p;
        glow *= 0.18 + 0.82 * p;
    }
    if (b->clear_ticks > 0 && b->clear_total > 0) {
        double p = ambience_phase_progress(b->clear_total, b->clear_ticks);
        double e = musl_sin(AMBIENCE_PI * p);
        mist *= 1 - 0.86 * e;
        glow *= 1 - 0.42 * e;
    }
    if (b->ending_ticks > 0 && b->ending_total > 0) {
        double p = ambience_phase_progress(b->ending_total, b->ending_ticks);
        dim *= 1 - 0.88 * p;
        mist *= 1 - p;
        glow *= 1 - 0.94 * p;
    }
    if (b->ball_dark) {
        dim = 0.18;
        mist = 0;
        glow = 0.02;
    }
    *mist_out = fmax(0, mist);
    *glow_out = fmax(0, glow);
    *dim_out = fmax(0, dim);
}

static void crystal_paint_background(const struct crystal_ball *b, struct ambience_canvas *c) {
    struct ambience_rgba top = ambience_hsl_to_rgb(musl_fmod(b->settings.hue + 224, 360), 0.22, 0.045);
    struct ambience_rgba bottom = ambience_hsl_to_rgb(musl_fmod(b->settings.hue + 250, 360), 0.20, 0.085);
    for (int y = 0; y < b->h; y++) {
        double t = (double)y / fmax(1, (double)(b->h - 1));
        ambience_fill_rect(c, 0, y, c->w, 1, ambience_mix(top, bottom, t));
    }
}

static void crystal_paint_stand(const struct crystal_ball *b, struct ambience_canvas *c, struct crystal_orb o, double dim) {
    int base_top = ambience_imin(b->h - 3, (int)round(o.cy + o.ry * 0.82));
    int base_bottom = ambience_imin(b->h - 1, base_top + ambience_imax(4, (int)round(o.ry * 0.42)));
    int neck_top = ambience_imin(b->h - 1, (int)round(o.cy + o.ry * 0.58));
    int neck_bottom = ambience_imin(b->h - 1, base_top + 1);
    double stand_hue = musl_fmod(b->settings.hue + 54, 360);
    int neck_half = ambience_imax(2, (int)round(o.rx * 0.16));
    int center = (int)round(o.cx);
    for (int y = neck_top; y <= neck_bottom; y++) {
        double t = (double)(y - neck_top) / fmax(1, (double)(neck_bottom - neck_top));
        struct ambience_rgba col = ambience_hsl_to_rgb(stand_hue, 0.23, ambience_clamp01((0.12 + 0.08 * t) * dim));
        ambience_fill_rect_alpha(c, center - neck_half, y, (neck_half * 2) + 1, 1, col, 0.96);
    }
    int top_half = (int)round(o.rx * 0.72);
    int bottom_half = (int)round(o.rx * 0.52);
    for (int y = base_top; y <= base_bottom; y++) {
        double t = (double)(y - base_top) / fmax(1, (double)(base_bottom - base_top));
        int half = (int)round(((double)top_half * (1 - t)) + ((double)bottom_half * t));
        double light = (0.20 - 0.09 * t) * dim;
        struct ambience_rgba col = ambience_hsl_to_rgb(stand_hue, 0.28, ambience_clamp01(light));
        ambience_fill_rect_alpha(c, center - half, y, (half * 2) + 1, 1, col, 1);
        if (y <= base_top + 1) {
            struct ambience_rgba hi = ambience_hsl_to_rgb(stand_hue + 8, 0.22, ambience_clamp01(0.38 * dim));
            ambience_fill_rect_alpha(c, center - top_half, y, (top_half * 2) + 1, 1, hi, 0.38);
        }
    }
    int label_half = ambience_imax(3, bottom_half / 3);
    int label_y = base_top + ambience_imax(2, (base_bottom - base_top) / 2);
    struct ambience_rgba label = ambience_hsl_to_rgb(stand_hue + 12, 0.20, ambience_clamp01(0.36 * dim));
    ambience_fill_rect_alpha(c, center - label_half, label_y, (label_half * 2) + 1, 1, label, 0.48);
}

static void crystal_paint_body(const struct crystal_ball *b, struct ambience_canvas *c, struct crystal_orb o, double glow,
                               double dim) {
    int top = (int)floor(o.cy - o.ry - 1);
    int bottom = (int)ceil(o.cy + o.ry + 1);
    int left = (int)floor(o.cx - o.rx - 1);
    int right = (int)ceil(o.cx + o.rx + 1);
    double sat = b->settings.hue > 190 && b->settings.hue < 245 ? 0.25 : 0.32;
    for (int y = ambience_imax(0, top); y <= ambience_imin(b->h - 1, bottom); y++) {
        for (int x = ambience_imax(0, left); x <= ambience_imin(b->w - 1, right); x++) {
            double dx = ((double)x - o.cx) / o.rx;
            double dy = ((double)y - o.cy) / o.ry;
            double d2 = dx * dx + dy * dy;
            if (d2 > 1) {
                continue;
            }
            double radial = 1 - sqrt(d2);
            double vertical = ambience_clamp01(((double)y - (o.cy - o.ry)) / fmax(1, 2 * o.ry));
            double light = (0.065 + 0.14 * vertical + 0.28 * radial + 0.16 * glow) * dim;
            struct ambience_rgba col = ambience_hsl_to_rgb(
                musl_fmod(b->settings.hue + 10 * musl_sin((double)x * 0.10), 360), sat, ambience_clamp01(light));
            ambience_paint_px_alpha(c, x, y, col, d2 > 0.78 ? 0.78 : 0.92);
        }
    }
}

// Three arms of mist turning, then motes drifting each its own way.
static void crystal_paint_mist(const struct crystal_ball *b, struct ambience_canvas *c, struct crystal_orb o, double mist,
                               double glow) {
    if (mist <= 0) {
        return;
    }
    double swirl = b->settings.swirl;
    if (b->swirl_ticks > 0 && b->swirl_total > 0) {
        double p = ambience_phase_progress(b->swirl_total, b->swirl_ticks);
        swirl *= 1 + 1.25 * musl_sin(AMBIENCE_PI * p);
    }
    double tick = (double)b->tick;
    double phase = tick * 0.019 * swirl;
    int arms = 3;
    int points = ambience_imax(34, (int)round(72 * mist));
    for (int arm = 0; arm < arms; arm++) {
        double offset = (double)arm * AMBIENCE_PI * 2 / (double)arms;
        for (int i = 0; i < points; i++) {
            double t = (double)i / fmax(1, (double)(points - 1));
            double radius = 0.09 + 0.74 * t;
            double angle =
                offset + phase + t * 5.6 + musl_sin(tick * 0.011 + (double)i * 0.17 + offset) * 0.36;
            double x = o.cx + musl_cos(angle) * o.rx * radius;
            double y = o.cy + musl_sin(angle) * o.ry * radius * 0.72 + musl_cos(angle * 0.7) * o.ry * 0.05;
            if (!crystal_inside_orb(x, y, o.cx, o.cy, o.rx * 0.90, o.ry * 0.90)) {
                continue;
            }
            double fade = musl_sin(AMBIENCE_PI * t);
            double alpha = ambience_clamp01((0.11 + 0.28 * fade) * mist * (0.72 + 0.25 * glow));
            double hue = musl_fmod(b->settings.hue + 24 * musl_sin(t * AMBIENCE_PI * 2 + (double)arm), 360);
            struct ambience_rgba col = ambience_hsl_to_rgb(hue, 0.24, ambience_clamp01(0.46 + 0.22 * glow));
            int px = (int)round(x);
            int py = (int)round(y);
            ambience_paint_px_alpha(c, px, py, col, alpha);
            if (i % 7 == 0) {
                ambience_paint_px_alpha(c, px + 1, py, col, alpha * 0.44);
            }
        }
    }

    int count = ambience_imax(10, (int)round(o.rx * o.ry * 0.045 * mist));
    uint64_t seed = b->mist_seed;
    for (int i = 0; i < count; i++) {
        double base_angle = crystal_hash(seed, 1000 + i) * AMBIENCE_PI * 2;
        double base_radius = sqrt(crystal_hash(seed, 2000 + i)) * 0.78;
        double dir = crystal_hash(seed, 3000 + i) < 0.5 ? -1.0 : 1.0;
        double angle = base_angle + dir * phase * (0.55 + crystal_hash(seed, 4000 + i) * 0.65);
        angle += musl_sin(tick * 0.017 + (double)i) * 0.32;
        double radius = base_radius * (0.90 + 0.10 * musl_sin(tick * 0.021 + (double)i * 0.41));
        double x = o.cx + musl_cos(angle) * o.rx * radius;
        double y = o.cy + musl_sin(angle) * o.ry * radius * 0.76;
        double alpha = ambience_clamp01((0.12 + crystal_hash(seed, 5000 + i) * 0.18) * mist);
        double hue = musl_fmod(b->settings.hue + (crystal_hash(seed, 6000 + i) * 2 - 1) * 34, 360);
        struct ambience_rgba col = ambience_hsl_to_rgb(hue, 0.16, ambience_clamp01(0.55 + 0.18 * glow));
        int px = (int)round(x);
        int py = (int)round(y);
        ambience_paint_px_alpha(c, px, py, col, alpha);
        if (crystal_hash(seed, 7000 + i) > 0.86) {
            ambience_paint_px_alpha(c, px + 1, py, col, alpha * 0.54);
        }
    }
}

// Where a vision is painted from and how: its anchor, colour and strength, and the orb it must stay
// inside.
struct crystal_vision_pen {
    struct ambience_canvas *c;
    struct crystal_orb o;
    int x, y;
    struct ambience_rgba col;
    double alpha;
};

static void crystal_vision_dot(const struct crystal_vision_pen *pen, int x, int y, double a) {
    int px = pen->x + x;
    int py = pen->y + y;
    if (crystal_inside_orb((double)px, (double)py, pen->o.cx, pen->o.cy, pen->o.rx * 0.82, pen->o.ry * 0.82)) {
        ambience_paint_px_alpha(pen->c, px, py, pen->col, pen->alpha * a);
    }
}

// One of four shapes coalescing and fading: a wave, a crescent, a flame and a star.
static void crystal_paint_vision(const struct crystal_ball *b, struct ambience_canvas *c, struct crystal_orb o, double mist,
                                 double glow) {
    if (b->vision_ticks <= 0 || b->vision_total <= 0 || b->vision_kind < 0) {
        return;
    }
    double p = ambience_phase_progress(b->vision_total, b->vision_ticks);
    double envelope = musl_sin(AMBIENCE_PI * p);
    if (envelope <= 0) {
        return;
    }
    double local_x = o.cx + (crystal_hash(b->vision_seed, 10) - 0.5) * o.rx * 0.18;
    double local_y = o.cy + (crystal_hash(b->vision_seed, 11) - 0.5) * o.ry * 0.12;
    double size = fmax(3, fmin(o.rx, o.ry) * 0.25);
    struct crystal_vision_pen pen = {
        .c = c,
        .o = o,
        .x = (int)round(local_x),
        .y = (int)round(local_y),
        .col = ambience_hsl_to_rgb(musl_fmod(b->settings.hue + 36, 360), 0.18, ambience_clamp01(0.72 + 0.18 * glow)),
        .alpha = ambience_clamp01((0.42 + 0.22 * glow) * envelope * (0.78 + 0.18 * mist)),
    };
    switch (b->vision_kind) {
    case 0: {
        int half = ambience_imax(2, (int)round(size));
        for (int x = -half; x <= half; x++) {
            double t = (double)x / fmax(1, (double)half);
            int y = (int)round(musl_sin((t + 1) * AMBIENCE_PI) * size * 0.28);
            crystal_vision_dot(&pen, x, y, 0.9);
            crystal_vision_dot(&pen, x, -y, 0.62);
        }
        crystal_vision_dot(&pen, 0, 0, 1);
        crystal_vision_dot(&pen, 0, 1, 0.75);
        break;
    }
    case 1: {
        int r = ambience_imax(3, (int)round(size));
        for (int a = -70; a <= 100; a += 12) {
            double ang = (double)a * AMBIENCE_PI / 180;
            int x = (int)round(musl_cos(ang) * (double)r * 0.62);
            int y = (int)round(musl_sin(ang) * (double)r);
            crystal_vision_dot(&pen, x, y, 0.88);
            crystal_vision_dot(&pen, x + 1, y, 0.48);
        }
        break;
    }
    case 2: {
        int h = ambience_imax(5, (int)round(size * 1.25));
        for (int y = -h; y <= h / 2; y++) {
            int width = ambience_imax(1, (int)round((double)(h - y) * 0.10));
            for (int x = -width; x <= width; x++) {
                crystal_vision_dot(&pen, x, y, 0.78);
            }
        }
        for (int x = -h / 3; x <= h / 3; x++) {
            crystal_vision_dot(&pen, x, -h - 1 + abs(x) / 2, 0.88);
        }
        break;
    }
    default: {
        int r = ambience_imax(3, (int)round(size));
        for (int i = -r; i <= r; i++) {
            crystal_vision_dot(&pen, i, 0, 0.82);
            crystal_vision_dot(&pen, 0, i, 0.82);
            if (abs(i) <= r / 2) {
                crystal_vision_dot(&pen, i, i, 0.60);
                crystal_vision_dot(&pen, i, -i, 0.60);
            }
        }
        break;
    }
    }
}

static void crystal_paint_rim(const struct crystal_ball *b, struct ambience_canvas *c, struct crystal_orb o, double dim) {
    int top = (int)floor(o.cy - o.ry - 2);
    int bottom = (int)ceil(o.cy + o.ry + 2);
    int left = (int)floor(o.cx - o.rx - 2);
    int right = (int)ceil(o.cx + o.rx + 2);
    struct ambience_rgba rim = ambience_hsl_to_rgb(musl_fmod(b->settings.hue + 10, 360), 0.20, ambience_clamp01(0.58 * dim));
    struct ambience_rgba edge = ambience_hsl_to_rgb(musl_fmod(b->settings.hue + 24, 360), 0.12, ambience_clamp01(0.82 * dim));
    for (int y = ambience_imax(0, top); y <= ambience_imin(b->h - 1, bottom); y++) {
        for (int x = ambience_imax(0, left); x <= ambience_imin(b->w - 1, right); x++) {
            double dx = ((double)x - o.cx) / o.rx;
            double dy = ((double)y - o.cy) / o.ry;
            double d2 = dx * dx + dy * dy;
            if (d2 >= 0.88 && d2 <= 1.08) {
                ambience_paint_px_alpha(c, x, y, rim, d2 > 0.98 ? 0.46 : 0.36);
            }
        }
    }
    int highlight_len = (int)round(o.rx * 0.86);
    for (int i = 0; i < highlight_len; i++) {
        double t = (double)i / fmax(1, (double)(highlight_len - 1));
        int x = (int)round(o.cx - o.rx * 0.50 + t * o.rx * 0.72);
        int y = (int)round(o.cy - o.ry * 0.56 + musl_sin(t * AMBIENCE_PI) * o.ry * 0.08);
        if (crystal_inside_orb((double)x, (double)y, o.cx, o.cy, o.rx, o.ry)) {
            ambience_paint_px_alpha(c, x, y, edge, 0.34);
            if (i % 4 == 0) {
                ambience_paint_px_alpha(c, x, y + 1, edge, 0.13);
            }
        }
    }
}

// Painted afresh every call, as the Go's GridCopy is.
static const struct ambience_grid *crystal_frame(void *self) {
    struct crystal_ball *b = self;
    if (b->grid.w != b->w || b->grid.h != b->h) {
        ambience_grid_resize(&b->grid, b->w, b->h);
    } else {
        ambience_grid_clear(&b->grid);
    }
    if (b->w <= 0 || b->h <= 0) {
        return &b->grid;
    }
    struct ambience_canvas c = {.g = &b->grid, .w = b->w, .h = b->h, .tick = b->tick};
    double mist;
    double glow;
    double dim;
    crystal_levels(b, &mist, &glow, &dim);
    double w = (double)b->w;
    double h = (double)b->h;
    struct crystal_orb o = {
        .cx = (w - 1) / 2,
        .cy = h * 0.42,
        .rx = fmax(6, fmin(w * 0.30, h * 0.34)),
        .ry = fmax(6, fmin(h * 0.33, w * 0.28)),
    };
    crystal_paint_background(b, &c);
    crystal_paint_stand(b, &c, o, dim);
    crystal_paint_body(b, &c, o, glow, dim);
    crystal_paint_mist(b, &c, o, mist, glow);
    crystal_paint_vision(b, &c, o, mist, glow);
    crystal_paint_rim(b, &c, o, dim);
    return &b->grid;
}

static bool crystal_trigger(void *self, str name) {
    struct crystal_ball *b = self;
    if (str_eq(name, STR("intro"))) {
        crystal_start_intro(b);
        return true;
    }
    if (str_eq(name, STR("ending"))) {
        crystal_start_ending(b);
        return true;
    }
    bool quiet = !str_eq(name, STR("vision-form")) && !str_eq(name, STR("glow-pulse")) && !str_eq(name, STR("swirl")) &&
                 !str_eq(name, STR("clear"));
    if (quiet) {
        return false;
    }
    if (b->ball_dark || b->ending_ticks > 0) {
        return true; // accepted, but a dark or darkening orb shows nothing
    }
    if (str_eq(name, STR("vision-form"))) {
        crystal_start_vision(b, "triggered");
    } else if (str_eq(name, STR("glow-pulse"))) {
        crystal_start_glow_pulse(b, "triggered");
    } else if (str_eq(name, STR("swirl"))) {
        crystal_start_swirl(b, "triggered");
    } else {
        crystal_start_clear(b, "triggered");
    }
    return true;
}

static const void *crystal_get_settings(void *self) {
    struct crystal_ball *b = self;
    return &b->settings;
}

// New settings; an idle orb waits afresh for its next vision.
static void crystal_configure(void *self, const void *settings) {
    struct crystal_ball *b = self;
    memcpy(&b->settings, settings, sizeof b->settings);
    if (b->vision_cooldown <= 0 && b->vision_ticks <= 0 && !b->ball_dark && b->ending_ticks <= 0) {
        crystal_schedule_vision(b);
    }
}

static enum ambience_lifecycle crystal_lifecycle(void *self) {
    struct crystal_ball *b = self;
    if (b->intro_ticks > 0) {
        return ambience_lifecycle_intro;
    }
    if (b->ending_ticks > 0) {
        return ambience_lifecycle_ending;
    }
    if (b->ball_dark) {
        return ambience_lifecycle_ended;
    }
    return ambience_lifecycle_running;
}

// The Go's CrystalBallState, as both the snapshot and the persisted state carry it.
static void crystal_put(void *self, struct buf *out) {
    struct crystal_ball *b = self;
    ambience_put_i64(out, b->tick);
    ambience_put_i32(out, b->intro_ticks);
    ambience_put_i32(out, b->intro_total);
    ambience_put_i32(out, b->ending_ticks);
    ambience_put_i32(out, b->ending_total);
    ambience_put_i32(out, b->clear_ticks);
    ambience_put_i32(out, b->clear_total);
    ambience_put_i32(out, b->vision_ticks);
    ambience_put_i32(out, b->vision_total);
    ambience_put_i32(out, b->vision_kind);
    ambience_put_u64(out, b->vision_seed);
    ambience_put_i32(out, b->glow_ticks);
    ambience_put_i32(out, b->glow_total);
    ambience_put_i32(out, b->swirl_ticks);
    ambience_put_i32(out, b->swirl_total);
    ambience_put_i32(out, b->vision_cooldown);
    ambience_put_u8(out, b->ball_dark);
    ambience_put_u64(out, b->mist_seed);
    ambience_put_u8(out, crystal_lifecycle(b));
    ambience_put_u64(out, b->rng.state);
}

// Reads what crystal_put wrote, applying it only when all of it was there. A missing mist seed is
// drawn before the generator is restored, as in the Go.
STATUS static enum status crystal_restore(void *self, struct ambience_wire *in, struct error *err) {
    (void)err;
    struct crystal_ball *b = self;
    struct crystal_ball next = *b;
    next.tick = ambience_get_i64(in);
    next.intro_ticks = ambience_get_i32(in);
    next.intro_total = ambience_get_i32(in);
    next.ending_ticks = ambience_get_i32(in);
    next.ending_total = ambience_get_i32(in);
    next.clear_ticks = ambience_get_i32(in);
    next.clear_total = ambience_get_i32(in);
    next.vision_ticks = ambience_get_i32(in);
    next.vision_total = ambience_get_i32(in);
    next.vision_kind = ambience_get_i32(in);
    next.vision_seed = ambience_get_u64(in);
    next.glow_ticks = ambience_get_i32(in);
    next.glow_total = ambience_get_i32(in);
    next.swirl_ticks = ambience_get_i32(in);
    next.swirl_total = ambience_get_i32(in);
    next.vision_cooldown = ambience_get_i32(in);
    next.ball_dark = ambience_get_u8(in) != 0;
    next.mist_seed = ambience_get_u64(in);
    (void)ambience_get_u8(in); // the lifecycle: derived
    uint64_t state = ambience_get_u64(in);
    if (in->bad) {
        return status_ok; // the envelope's check says what was cut short
    }
    *b = next;
    if (b->mist_seed == 0) {
        b->mist_seed = ambience_rng_u64(&b->rng);
    }
    if (state != 0) {
        ambience_rng_set_state(&b->rng, state);
    }
    if (b->vision_kind < 0 || b->vision_kind > 3) {
        b->vision_kind = -1;
    }
    return status_ok;
}

static void crystal_entropy(void *self, int64_t delta) {
    struct crystal_ball *b = self;
    ambience_rng_mix(&b->rng, delta);
}

static int64_t crystal_tick(void *self) {
    struct crystal_ball *b = self;
    return b->tick;
}

static struct ambience_log *crystal_log(void *self) {
    struct crystal_ball *b = self;
    return &b->log;
}

const struct ambience_effect_def ambience_crystal_ball = {
    .name = AMBIENCE_S("crystal-ball"),
    .ending_terminal = true,
    .bare_zero = true,
    .knobs = crystal_knobs,
    .knob_count = sizeof crystal_knobs / sizeof crystal_knobs[0],
    .settings_size = sizeof(struct crystal_settings),
    .size = sizeof(struct crystal_ball),
    .settle = crystal_settle,
    .init = crystal_init,
    .drop = crystal_drop,
    .resize = crystal_resize,
    .step = crystal_step,
    .frame = crystal_frame,
    .trigger = crystal_trigger,
    .settings = crystal_get_settings,
    .configure = crystal_configure,
    .snapshot = crystal_put,
    .restore = crystal_restore,
    .persist = crystal_put,
    .restore_persisted = crystal_restore,
    .entropy = crystal_entropy,
    .tick = crystal_tick,
    .lifecycle = crystal_lifecycle,
    .log = crystal_log,
};
