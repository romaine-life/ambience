// Cave crystals: a slow field of faceted crystals along a cave floor. Nuclei seed at random
// columns and grow a step at a time, sparkling as they grow; an intro reseeds a bare floor and an
// ending dims the cave and lets growing crystals finish before the intro comes round again (the
// Go's sim/cave_crystals.go).
#include <string.h>

#include "ambience_internal.h"

// The most crystals a field holds (the Go's withDefaults caps MaxCrystals here).
enum : uint8_t { cc_max = 120 };

struct cc_settings {
    int intro_dur, intro_burst;
    double intro_growth;
    int ending_dur, ending_linger;
    double ending_dim;
    double baseline, floor_jitter, ambient;
    int max_crystals, max_growth;
    double crystal_height, crystal_width;
    double hue, hue_spread, sat, light_min, light_max;
    double nucleus_chance, growth_chance, pop_chance, burst_chance, quiet_chance;
    int sparkle_dur, burst_sparkles;
    double pop_growth;
    int quiet_dur;
    double quiet_mult;
};

#define CC_KNOB(store, field, key, ...) AMBIENCE_KNOB_AS(store, struct cc_settings, field, key, __VA_ARGS__)

static const struct ambience_knob cc_knobs[] = {
    CC_KNOB(int, intro_dur, "intro_dur", "intro dur", spawn, "introduction", int, 10, 240, 5, 60, "intro",
            "Ticks spent seeding the floor with the first nuclei before normal growth takes over."),
    CC_KNOB(int, intro_burst, "intro_burst", "intro burst", spawn, "introduction", int, 0, 24, 1, 5, "",
            "Number of small crystals seeded immediately when intro fires so the floor isn't bare."),
    CC_KNOB(double, intro_growth, "intro_growth", "intro growth", spawn, "introduction", float, 0, 0.6, 0.02, 0.18, "",
            "Starting growth step for intro-burst crystals, as a fraction of max growth."),
    CC_KNOB(int, ending_dur, "ending_dur", "ending dur", end, "ending", int, 10, 240, 5, 80, "ending",
            "Ticks during which new nuclei stop and in-progress crystals finish their last growth step."),
    CC_KNOB(int, ending_linger, "ending_linger", "ending linger", end, "ending", int, 0, 160, 5, 30, "",
            "Extra still ticks after growth ends so the field can hold the frame as the cave dims."),
    CC_KNOB(double, ending_dim, "ending_dim", "ending dim", end, "ending", float, 0, 1, 0.05, 0.18, "",
            "Residual crystal brightness at the end of the outro."),
    CC_KNOB(double, baseline, "baseline", "baseline", lever, "cave", float, 0.55, 0.95, 0.01, 0.82, "",
            "Vertical position of the cave floor as a fraction of frame height."),
    CC_KNOB(double, floor_jitter, "floor_jitter", "floor rough", lever, "cave", float, 0, 4, 0.1, 1.4, "",
            "Per-column jitter applied to the cave floor silhouette."),
    CC_KNOB(double, ambient, "ambient", "ambient", lever, "cave", float, 0, 0.5, 0.01, 0.08, "",
            "Faint ambient glow above the floor, so the cave isn't pitch-black."),
    CC_KNOB(int, max_crystals, "max_crystals", "max field", lever, "field", int, 4, 80, 1, 28, "",
            "Cap on the number of crystals seeded into the field over the effect's lifetime."),
    CC_KNOB(int, max_growth, "max_growth", "max grow", lever, "field", int, 1, 8, 1, 4, "",
            "Maximum growth steps a single crystal can reach. Higher values stretch the long-arc growth window."),
    CC_KNOB(double, crystal_height, "crystal_height", "height", lever, "field", float, 3, 14, 0.5, 7, "",
            "Approximate full-grown crystal height in pixels."),
    CC_KNOB(double, crystal_width, "crystal_width", "width", lever, "field", float, 1, 5, 0.2, 2.4, "",
            "Approximate fully-grown crystal half-width in pixels."),
    CC_KNOB(double, hue, "hue", "hue", lever, "color", float, 0, 359, 1, 268, "",
            "Base crystal hue. Around 270 gives amethyst, 200 gives quartz, 150 glowstone, 0 obsidian."),
    CC_KNOB(double, hue_spread, "hue_sp", "hue spread", lever, "color", float, 0, 60, 1, 18, "",
            "Per-crystal variation around the base hue."),
    CC_KNOB(double, sat, "sat", "saturation", lever, "color", float, 0, 1, 0.02, 0.62, "",
            "Crystal-color saturation. Lower values lean toward dim stone tones."),
    CC_KNOB(double, light_min, "lmin", "light min", lever, "color", float, 0.05, 0.5, 0.01, 0.18, "",
            "Minimum lightness used for crystal silhouettes and the cave floor."),
    CC_KNOB(double, light_max, "lmax", "light max", lever, "color", float, 0.45, 1, 0.01, 0.86, "",
            "Maximum lightness used for sparkles and crystal highlights."),
    CC_KNOB(double, nucleus_chance, "nucleus_p", "nucleus", event, "", float, 0, 0.02, 0.0005, 0.004, "nucleus-spawn",
            "Per-tick chance of seeding a new crystal nucleus on the floor."),
    CC_KNOB(double, growth_chance, "growth_p", "growth", event, "", float, 0, 0.05, 0.001, 0.012, "growth-pulse",
            "Per-tick chance of one existing crystal advancing a growth step."),
    CC_KNOB(double, pop_chance, "pop_p", "pop", event, "", float, 0, 0.005, 0.0001, 0, "crystal-pop",
            "Per-tick chance of a fully-formed crystal popping in. Rare — meant as an accent, not the default."),
    CC_KNOB(double, burst_chance, "burst_p", "sparkle burst", event, "", float, 0, 0.02, 0.0005, 0, "sparkle-burst",
            "Per-tick chance of an extra sparkle burst around an existing crystal cluster."),
    CC_KNOB(double, quiet_chance, "quiet_p", "quiet cave", event, "", float, 0, 0.01, 0.0002, 0, "quiet-cave",
            "Per-tick chance of a long suppression window during which growth almost stops."),
    CC_KNOB(int, sparkle_dur, "sparkle_dur", "sparkle dur", event_mod, "sparkle", int, 4, 60, 2, 14, "",
            "Ticks each crystal sparkles after a growth pulse before settling."),
    CC_KNOB(int, burst_sparkles, "burst_sparkles", "burst count", event_mod, "sparkle", int, 1, 24, 1, 8, "",
            "Approximate number of crystals lit up by a sparkle burst event."),
    CC_KNOB(double, pop_growth, "pop_growth", "pop grown", event_mod, "pop", float, 0.5, 1, 0.05, 0.85, "",
            "Initial growth fraction (0..1) for a popped crystal — closer to 1 means it appears fully formed."),
    CC_KNOB(int, quiet_dur, "quiet_dur", "quiet dur", event_mod, "quiet", int, 20, 400, 5, 90, "",
            "Duration of a quiet-cave window in ticks."),
    CC_KNOB(double, quiet_mult, "quiet_mult", "quiet x", event_mod, "quiet", float, 0.05, 1, 0.05, 0.25, "",
            "Growth/nucleus probability multiplier while quiet-cave is active."),
};

struct cc_crystal {
    int col, growth, variant;
    double hue_offset;
    int sparkle_ticks;
    bool big;
};

// The field's counters and crystals first: the tests read them.
struct cave_crystals {
    int64_t tick;
    int intro_ticks, intro_total;
    int ending_ticks, ending_total, ending_fade;
    int quiet_ticks;
    int count;
    struct cc_crystal crystals[cc_max];
    struct allocator *a;
    int w, h;
    struct ambience_grid grid;
    struct ambience_rng rng;
    struct cc_settings settings;
    struct ambience_log log;
};

static void cc_settle(void *settings) {
    struct cc_settings *c = settings;
    if (c->intro_dur <= 0) {
        c->intro_dur = 60;
    }
    c->intro_burst = ambience_imax(0, ambience_imin(200, c->intro_burst));
    c->intro_growth = ambience_clamp01(c->intro_growth);
    if (c->ending_dur <= 0) {
        c->ending_dur = 80;
    }
    c->ending_linger = ambience_imax(0, c->ending_linger);
    c->ending_dim = ambience_clamp01(c->ending_dim);
    if (c->baseline <= 0) {
        c->baseline = 0.82;
    }
    c->floor_jitter = fmax(0, c->floor_jitter);
    c->ambient = fmax(0, c->ambient);
    if (c->max_crystals <= 0) {
        c->max_crystals = 28;
    }
    c->max_crystals = ambience_imin(cc_max, c->max_crystals);
    if (c->max_growth <= 0) {
        c->max_growth = 4;
    }
    c->max_growth = ambience_imin(8, c->max_growth);
    if (c->crystal_height <= 0) {
        c->crystal_height = 7;
    }
    if (c->crystal_width <= 0) {
        c->crystal_width = 2.4;
    }
    if (c->hue == 0) {
        c->hue = 268;
    }
    c->hue_spread = fmax(0, c->hue_spread);
    if (c->sat <= 0) {
        c->sat = 0.62;
    }
    if (c->light_min <= 0) {
        c->light_min = 0.18;
    }
    if (c->light_max <= 0) {
        c->light_max = 0.86;
    }
    if (c->light_max < c->light_min) {
        double t = c->light_min;
        c->light_min = c->light_max;
        c->light_max = t;
    }
    c->nucleus_chance = fmax(0, c->nucleus_chance);
    c->growth_chance = fmax(0, c->growth_chance);
    c->pop_chance = fmax(0, c->pop_chance);
    c->burst_chance = fmax(0, c->burst_chance);
    c->quiet_chance = fmax(0, c->quiet_chance);
    if (c->sparkle_dur <= 0) {
        c->sparkle_dur = 14;
    }
    if (c->burst_sparkles <= 0) {
        c->burst_sparkles = 8;
    }
    if (c->pop_growth <= 0) {
        c->pop_growth = 0.85;
    }
    c->pop_growth = fmin(1, c->pop_growth);
    if (c->quiet_dur <= 0) {
        c->quiet_dur = 90;
    }
    if (c->quiet_mult <= 0 || c->quiet_mult > 1) {
        c->quiet_mult = 0.25;
    }
}

static void cc_init(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings) {
    struct cave_crystals *c = self;
    c->a = a;
    c->w = w;
    c->h = h;
    ambience_grid_init(&c->grid, a, w, h);
    c->rng = ambience_rng_new(seed);
    memcpy(&c->settings, settings, sizeof c->settings);
    ambience_log_init(&c->log, a);
}

static void cc_drop(void *self) {
    struct cave_crystals *c = self;
    ambience_grid_drop(&c->grid);
    ambience_log_drop(&c->log);
}

// Each crystal keeps its place across the floor's width.
static void cc_resize(void *self, int w, int h) {
    struct cave_crystals *c = self;
    if (w <= 0 || h <= 0 || (w == c->w && h == c->h)) {
        return;
    }
    double scale_x = (double)w / fmax(1, (double)c->w);
    c->w = w;
    c->h = h;
    for (int i = 0; i < c->count; i++) {
        int col = (int)round((double)c->crystals[i].col * scale_x);
        c->crystals[i].col = ambience_imin(ambience_imax(0, col), c->w - 1);
    }
}

// Trims growth past a tightened max_growth, and crystals past a smaller max_crystals.
static void cc_configure(void *self, const void *settings) {
    struct cave_crystals *c = self;
    memcpy(&c->settings, settings, sizeof c->settings);
    for (int i = 0; i < c->count; i++) {
        c->crystals[i].growth = ambience_imin(c->crystals[i].growth, c->settings.max_growth);
    }
    c->count = ambience_imin(c->count, c->settings.max_crystals);
}

// Seeds a crystal at a random floor column, unless the field is full.
static bool cc_spawn(struct cave_crystals *c, int start_growth) {
    if (c->count >= c->settings.max_crystals || c->count >= cc_max || c->w <= 0) {
        return false;
    }
    start_growth = ambience_imin(ambience_imax(0, start_growth), c->settings.max_growth);
    int col = ambience_rng_intn(&c->rng, c->w);
    double hue_offset = (ambience_rng_float(&c->rng) * 2 - 1) * c->settings.hue_spread;
    int variant = ambience_rng_intn(&c->rng, 3);
    c->crystals[c->count++] = (struct cc_crystal){
        .col = col,
        .growth = start_growth,
        .variant = variant,
        .hue_offset = hue_offset,
        .sparkle_ticks = c->settings.sparkle_dur,
    };
    return true;
}

// A crystal not yet at max_growth, at random; -1 when every one is grown.
static int cc_pick_growing(struct cave_crystals *c) {
    int growable = 0;
    for (int i = 0; i < c->count; i++) {
        growable += c->crystals[i].growth < c->settings.max_growth;
    }
    if (growable == 0) {
        return -1;
    }
    int k = ambience_rng_intn(&c->rng, growable);
    for (int i = 0; i < c->count; i++) {
        if (c->crystals[i].growth < c->settings.max_growth && k-- == 0) {
            return i;
        }
    }
    return -1;
}

static void cc_advance(struct cave_crystals *c, int i) {
    if (i < 0 || i >= c->count || c->crystals[i].growth >= c->settings.max_growth) {
        return;
    }
    c->crystals[i].growth++;
    c->crystals[i].sparkle_ticks = c->settings.sparkle_dur;
}

// A crystal popped in nearly grown, big and sparkling; false when the field is full.
static bool cc_pop(struct cave_crystals *c) {
    int start_growth = ambience_imax(1, (int)round((double)c->settings.max_growth * c->settings.pop_growth));
    if (!cc_spawn(c, start_growth)) {
        return false;
    }
    c->crystals[c->count - 1].big = true;
    c->crystals[c->count - 1].sparkle_ticks = c->settings.sparkle_dur * 2;
    ambience_log_add(&c->log, c->tick, STR("crystal-pop"), "popped (g=%d/%d)", start_growth, c->settings.max_growth);
    return true;
}

static void cc_start_burst(struct cave_crystals *c, const char *verb) {
    int dur = ambience_jitter_int(&c->rng, c->settings.sparkle_dur, 0.3);
    int count = ambience_imin(c->settings.burst_sparkles, c->count);
    if (count == 0) {
        ambience_log_add(&c->log, c->tick, STR("sparkle-burst"), "%s (skipped — no crystals)", verb);
        return;
    }
    for (int i = 0; i < count; i++) {
        int idx = ambience_rng_intn(&c->rng, c->count);
        c->crystals[idx].sparkle_ticks = ambience_imax(c->crystals[idx].sparkle_ticks, dur);
    }
    ambience_log_add(&c->log, c->tick, STR("sparkle-burst"), "%s (lit=%d, dur=%d)", verb, count, dur);
}

static void cc_start_quiet(struct cave_crystals *c, const char *verb) {
    int dur = ambience_jitter_int(&c->rng, c->settings.quiet_dur, 0.3);
    c->quiet_ticks = dur;
    ambience_log_add(&c->log, c->tick, STR("quiet-cave"), "%s (dur=%d, x%.2f)", verb, dur, c->settings.quiet_mult);
}

// A bare floor, reseeded with intro_burst small crystals.
static void cc_start_intro(struct cave_crystals *c) {
    c->count = 0;
    c->intro_total = c->settings.intro_dur > 0 ? c->settings.intro_dur : 60;
    c->intro_ticks = c->intro_total;
    c->ending_ticks = 0;
    c->ending_total = 0;
    c->ending_fade = 0;
    c->quiet_ticks = 0;
    int start_growth = ambience_imax(0, (int)round((double)c->settings.max_growth * c->settings.intro_growth));
    for (int i = 0; i < c->settings.intro_burst; i++) {
        cc_spawn(c, start_growth);
    }
}

static void cc_start_ending(struct cave_crystals *c) {
    c->intro_ticks = 0;
    c->intro_total = 0;
    c->quiet_ticks = 0;
    c->ending_fade = c->settings.ending_dur > 0 ? c->settings.ending_dur : 80;
    int linger = ambience_imax(0, c->settings.ending_linger);
    c->ending_total = c->ending_fade + linger;
    if (c->ending_total < 1) {
        c->ending_total = c->ending_fade;
    }
    c->ending_ticks = c->ending_total;
}

// Thinly seeds the floor across the intro, about max_crystals/2 nuclei in all.
static void cc_intro_spawn(struct cave_crystals *c) {
    if (c->count >= c->settings.max_crystals) {
        return;
    }
    int target = ambience_imax(2, c->settings.max_crystals / 2);
    double cadence = fmax(1, (double)c->intro_total / (double)target);
    if (ambience_rng_float(&c->rng) < 1.0 / cadence) {
        cc_spawn(c, 0);
    }
}

// Through the ending one growing crystal now and then finishes its step, so the field doesn't
// freeze mid-shimmer.
static void cc_finish_step(struct cave_crystals *c) {
    if (c->settings.ending_dur <= 0 || c->ending_fade <= 0) {
        return;
    }
    if (ambience_rng_float(&c->rng) > 1.0 / (double)ambience_imax(1, c->settings.ending_dur / 4)) {
        return;
    }
    cc_advance(c, cc_pick_growing(c));
}

static void cc_step(void *self) {
    struct cave_crystals *c = self;
    c->tick++;
    if (c->ending_ticks > 0) {
        c->ending_ticks--;
        if (c->ending_ticks == 0) {
            cc_start_intro(c);
            ambience_log_add(&c->log, c->tick, STR("intro"), "auto-restart (dur=%d, burst=%d)", c->intro_total,
                             c->settings.intro_burst);
        }
    } else if (c->intro_ticks > 0) {
        c->intro_ticks--;
    }
    if (c->quiet_ticks > 0) {
        c->quiet_ticks--;
    }
    for (int i = 0; i < c->count; i++) {
        if (c->crystals[i].sparkle_ticks > 0) {
            c->crystals[i].sparkle_ticks--;
        }
    }
    if (c->ending_ticks > 0) {
        cc_finish_step(c);
        return;
    }
    if (c->intro_ticks > 0) {
        cc_intro_spawn(c);
        return;
    }
    const struct cc_settings *s = &c->settings;
    double mult = c->quiet_ticks > 0 ? s->quiet_mult : 1.0;
    if (s->nucleus_chance > 0 && ambience_rng_float(&c->rng) < s->nucleus_chance * mult && cc_spawn(c, 0)) {
        ambience_log_add(&c->log, c->tick, STR("nucleus-spawn"), "seeded (count=%d)", c->count);
    }
    if (s->growth_chance > 0 && ambience_rng_float(&c->rng) < s->growth_chance * mult) {
        cc_advance(c, cc_pick_growing(c));
    }
    if (s->pop_chance > 0 && ambience_rng_float(&c->rng) < s->pop_chance * mult) {
        cc_pop(c);
    }
    if (s->burst_chance > 0 && ambience_rng_float(&c->rng) < s->burst_chance * mult) {
        cc_start_burst(c, "started");
    }
    if (s->quiet_chance > 0 && c->quiet_ticks <= 0 && ambience_rng_float(&c->rng) < s->quiet_chance) {
        cc_start_quiet(c, "started");
    }
}

// The cave floor's row before its jitter.
static int cc_floor_row(const struct cave_crystals *c) {
    int row = (int)round((double)(c->h - 1) * c->settings.baseline);
    row = ambience_imax(1, row);
    return ambience_imin(row, c->h - 1);
}

// Darker toward the roof, with a faint glow rising from the floor.
static void cc_paint_cave(const struct cave_crystals *c, struct ambience_canvas *cv, double dim) {
    const struct cc_settings *s = &c->settings;
    double sat = s->sat * 0.18;
    int floor = cc_floor_row(c);
    double ambient = ambience_clamp01(s->ambient * dim);
    struct ambience_rgba col;
    for (int y = 0; y < c->h; y++) {
        double t = (double)y / fmax(1, (double)(c->h - 1));
        double light = s->light_min * (0.18 + 0.55 * t);
        light *= dim;
        if (ambient > 0 && y < floor) {
            double distance = fmax(0, (double)(floor - y));
            double glow = ambient * musl_exp(-distance / fmax(2, (double)c->h * 0.2));
            light = fmin(1, light + glow);
        }
        col = ambience_hsl_to_rgb(musl_fmod(s->hue + 360, 360), sat, ambience_clamp01(light));
        ambience_fill_rect(cv, 0, y, c->w, 1, col);
    }
}

static void cc_paint_floor(const struct cave_crystals *c, struct ambience_canvas *cv, double dim) {
    const struct cc_settings *s = &c->settings;
    double sat = s->sat * 0.32;
    int base = cc_floor_row(c);
    double jitter = s->floor_jitter;
    double hue = musl_fmod(s->hue + 340, 360);
    for (int x = 0; x < c->w; x++) {
        double offset = 0.0;
        if (jitter > 0) {
            offset = musl_sin((double)x * 0.42) * jitter * 0.4 + musl_sin((double)x * 0.13 + 1.7) * jitter * 0.6;
        }
        int top = base + (int)round(offset);
        top = ambience_imin(ambience_imax(0, top), c->h - 1);
        for (int y = top; y < c->h; y++) {
            double t = (double)(y - top) / fmax(1, (double)(c->h - top));
            double light = (s->light_min * 0.5 + (s->light_max - s->light_min) * 0.06 * (1 - t)) * dim;
            ambience_paint_px(cv, x, y, ambience_hsl_to_rgb(hue, sat, ambience_clamp01(light)));
        }
    }
}

// A faceted crystal tapering from the floor to a lit tip, with sparkles round the tip while it
// sparkles: fixed for each crystal and tick, so every replica paints the same ones.
static void cc_paint_crystal(const struct cave_crystals *c, struct ambience_canvas *cv, const struct cc_crystal *cr,
                             double dim) {
    const struct cc_settings *s = &c->settings;
    if (cr->growth <= 0 || s->max_growth <= 0) {
        return;
    }
    double hue = musl_fmod(s->hue + cr->hue_offset + 360, 360);
    double sat = s->sat;
    double growth = fmin(1, (double)cr->growth / (double)s->max_growth);
    double height = fmax(1, round(s->crystal_height * growth));
    double half_width = fmax(0, s->crystal_width * growth * 0.5);
    if (cr->big) {
        height *= 1.3;
        half_width *= 1.3;
    }
    int col = cr->col;
    int floor_row = cc_floor_row(c);
    int tip_row = ambience_imax(0, floor_row - (int)height);
    double body_light = s->light_min + (s->light_max - s->light_min) * 0.55;
    double edge_light = s->light_min + (s->light_max - s->light_min) * 0.82;
    double tip_light = s->light_max;
    body_light *= dim;
    edge_light *= dim;
    tip_light *= dim;
    struct ambience_rgba body = ambience_hsl_to_rgb(hue, sat, ambience_clamp01(body_light));
    struct ambience_rgba edge = ambience_hsl_to_rgb(hue, sat, ambience_clamp01(edge_light));
    for (int row = tip_row; row <= floor_row; row++) {
        double t = (double)(floor_row - row) / fmax(1, (double)(floor_row - tip_row));
        double shape = musl_pow(1 - t, 0.85);
        int half = (int)round(half_width * shape);
        if (cr->variant == 1) {
            half = ambience_imax(half, (int)round(half_width * 0.4));
        } else if (cr->variant == 2 && half > 0) {
            half--;
        }
        for (int dx = -half; dx <= half; dx++) {
            bool on_edge = (dx == -half || dx == half) && half > 0;
            ambience_paint_px(cv, col + dx, row, on_edge ? edge : body);
        }
    }
    ambience_paint_px(cv, col, tip_row, ambience_hsl_to_rgb(hue, ambience_clamp01(sat * 0.85), ambience_clamp01(tip_light)));
    if (cr->big) {
        struct ambience_rgba facet = ambience_hsl_to_rgb(hue, ambience_clamp01(sat * 0.7), ambience_clamp01(tip_light * 0.85));
        ambience_paint_px(cv, col - 1, tip_row + 1, facet);
        ambience_paint_px(cv, col + 1, tip_row + 1, facet);
    }
    if (cr->sparkle_ticks > 0) {
        int count = 1 + cr->sparkle_ticks / 6;
        struct ambience_rgba spark = ambience_hsl_to_rgb(hue, ambience_clamp01(sat * 0.9), ambience_clamp01(tip_light));
        int64_t mixed = ((int64_t)col * 131) + ((int64_t)cr->variant * 97) + (c->tick * 53);
        uint32_t seed = (uint32_t)mixed;
        for (int i = 0; i < count; i++) {
            seed = seed * 1664525U + 1013904223U;
            int dx = (int)(seed % 5) - 2;
            seed = seed * 1664525U + 1013904223U;
            int dy = (int)(seed % 5) - 4;
            ambience_paint_px(cv, col + dx, tip_row + dy, spark);
        }
    }
}

// Painted afresh every call, as the Go's GridCopy is: dimming through the ending toward
// ending_dim and brightening through the intro from intro_growth.
static const struct ambience_grid *cc_frame(void *self) {
    struct cave_crystals *c = self;
    if (c->grid.w != c->w || c->grid.h != c->h) {
        ambience_grid_resize(&c->grid, c->w, c->h);
    } else {
        ambience_grid_clear(&c->grid);
    }
    if (c->w <= 0 || c->h <= 0) {
        return &c->grid;
    }
    double dim = 1.0;
    if (c->ending_ticks > 0 && c->ending_total > 0) {
        double p = ambience_phase_progress(c->ending_total, c->ending_ticks);
        dim = 1 - (1 - c->settings.ending_dim) * p;
    }
    if (c->intro_ticks > 0 && c->intro_total > 0) {
        double p = ambience_phase_progress(c->intro_total, c->intro_ticks);
        double base = c->settings.intro_growth;
        dim *= base + (1 - base) * p;
    }
    dim = fmax(0, dim);
    struct ambience_canvas cv = {.g = &c->grid, .w = c->w, .h = c->h, .tick = c->tick};
    cc_paint_cave(c, &cv, dim);
    cc_paint_floor(c, &cv, dim);
    for (int i = 0; i < c->count; i++) {
        cc_paint_crystal(c, &cv, &c->crystals[i], dim);
    }
    return &c->grid;
}

static bool cc_trigger(void *self, str name) {
    struct cave_crystals *c = self;
    const struct cc_settings *s = &c->settings;
    if (str_eq(name, STR("nucleus-spawn"))) {
        if (cc_spawn(c, 0)) {
            ambience_log_add(&c->log, c->tick, STR("nucleus-spawn"), "seeded (count=%d)", c->count);
        } else {
            ambience_log_add(&c->log, c->tick, STR("nucleus-spawn"), "skipped (field full)");
        }
    } else if (str_eq(name, STR("growth-pulse"))) {
        int i = cc_pick_growing(c);
        if (i >= 0) {
            cc_advance(c, i);
            ambience_log_add(&c->log, c->tick, STR("growth-pulse"), "crystal %d -> %d/%d", i + 1, c->crystals[i].growth,
                             s->max_growth);
        } else {
            ambience_log_add(&c->log, c->tick, STR("growth-pulse"), "skipped (no growing crystals)");
        }
    } else if (str_eq(name, STR("crystal-pop"))) {
        if (!cc_pop(c)) {
            ambience_log_add(&c->log, c->tick, STR("crystal-pop"), "skipped (field full)");
        }
    } else if (str_eq(name, STR("sparkle-burst"))) {
        cc_start_burst(c, "triggered");
    } else if (str_eq(name, STR("quiet-cave"))) {
        cc_start_quiet(c, "triggered");
    } else if (str_eq(name, STR("intro"))) {
        cc_start_intro(c);
        ambience_log_add(&c->log, c->tick, STR("intro"), "started (dur=%d, burst=%d)", c->intro_total, s->intro_burst);
    } else if (str_eq(name, STR("ending"))) {
        cc_start_ending(c);
        ambience_log_add(&c->log, c->tick, STR("ending"), "started (fade=%d, linger=%d)", c->ending_fade,
                         c->ending_total - c->ending_fade);
    } else {
        return false;
    }
    return true;
}

static const void *cc_get_settings(void *self) {
    struct cave_crystals *c = self;
    return &c->settings;
}

// The ending isn't terminal: once it runs out the intro restarts.
static enum ambience_lifecycle cc_lifecycle(void *self) {
    struct cave_crystals *c = self;
    if (c->intro_ticks > 0) {
        return ambience_lifecycle_intro;
    }
    if (c->ending_ticks > 0) {
        return ambience_lifecycle_ending;
    }
    return ambience_lifecycle_running;
}

// The bytes a crystal takes on the wire.
static constexpr size_t cc_crystal_wire_bytes = sizeof(int32_t[4]) + sizeof(double) + 1;

// The Go's CaveCrystalsState, as both the snapshot and the persisted state carry it.
static void cc_put(void *self, struct buf *out) {
    struct cave_crystals *c = self;
    ambience_put_i64(out, c->tick);
    ambience_put_u32(out, (uint32_t)c->count);
    for (int i = 0; i < c->count; i++) {
        const struct cc_crystal *cr = &c->crystals[i];
        ambience_put_i32(out, cr->col);
        ambience_put_i32(out, cr->growth);
        ambience_put_i32(out, cr->variant);
        ambience_put_f64(out, cr->hue_offset);
        ambience_put_i32(out, cr->sparkle_ticks);
        ambience_put_u8(out, cr->big);
    }
    ambience_put_i32(out, c->intro_ticks);
    ambience_put_i32(out, c->intro_total);
    ambience_put_i32(out, c->ending_ticks);
    ambience_put_i32(out, c->ending_total);
    ambience_put_i32(out, c->ending_fade);
    ambience_put_u8(out, cc_lifecycle(c));
    ambience_put_i32(out, c->quiet_ticks);
    ambience_put_u64(out, c->rng.state);
}

// Reads what cc_put wrote, applying it only when all of it was there. Crystals past the most a
// field holds drop out.
STATUS static enum status cc_restore(void *self, struct ambience_wire *in, struct error *err) {
    (void)err;
    struct cave_crystals *c = self;
    int64_t tick = ambience_get_i64(in);
    size_t n = ambience_get_count(in, cc_crystal_wire_bytes);
    struct cc_crystal crystals[cc_max];
    int count = 0;
    for (size_t i = 0; i < n; i++) {
        struct cc_crystal cr = {0};
        cr.col = ambience_get_i32(in);
        cr.growth = ambience_get_i32(in);
        cr.variant = ambience_get_i32(in);
        cr.hue_offset = ambience_get_f64(in);
        cr.sparkle_ticks = ambience_get_i32(in);
        cr.big = ambience_get_u8(in) != 0;
        if (count < cc_max) {
            crystals[count++] = cr;
        }
    }
    int intro_ticks = ambience_get_i32(in);
    int intro_total = ambience_get_i32(in);
    int ending_ticks = ambience_get_i32(in);
    int ending_total = ambience_get_i32(in);
    int ending_fade = ambience_get_i32(in);
    (void)ambience_get_u8(in); // the lifecycle: derived
    int quiet_ticks = ambience_get_i32(in);
    uint64_t state = ambience_get_u64(in);
    if (in->bad) {
        return status_ok; // the envelope's check says what was cut short
    }
    c->tick = tick;
    c->intro_ticks = intro_ticks;
    c->intro_total = intro_total;
    c->ending_ticks = ending_ticks;
    c->ending_total = ending_total;
    c->ending_fade = ending_fade;
    c->quiet_ticks = quiet_ticks;
    if (state != 0) {
        ambience_rng_set_state(&c->rng, state);
    }
    c->count = count;
    memcpy(c->crystals, crystals, sizeof(struct cc_crystal[cc_max]));
    return status_ok;
}

static void cc_entropy(void *self, int64_t delta) {
    struct cave_crystals *c = self;
    ambience_rng_mix(&c->rng, delta);
}

static int64_t cc_tick(void *self) {
    struct cave_crystals *c = self;
    return c->tick;
}

static struct ambience_log *cc_log(void *self) {
    struct cave_crystals *c = self;
    return &c->log;
}

const struct ambience_effect_def ambience_cave_crystals = {
    .name = AMBIENCE_S("cave-crystals"),
    .bare_zero = true,
    .knobs = cc_knobs,
    .knob_count = sizeof cc_knobs / sizeof cc_knobs[0],
    .settings_size = sizeof(struct cc_settings),
    .size = sizeof(struct cave_crystals),
    .settle = cc_settle,
    .init = cc_init,
    .drop = cc_drop,
    .resize = cc_resize,
    .step = cc_step,
    .frame = cc_frame,
    .trigger = cc_trigger,
    .settings = cc_get_settings,
    .configure = cc_configure,
    .snapshot = cc_put,
    .restore = cc_restore,
    .persist = cc_put,
    .restore_persisted = cc_restore,
    .entropy = cc_entropy,
    .tick = cc_tick,
    .lifecycle = cc_lifecycle,
    .log = cc_log,
};
