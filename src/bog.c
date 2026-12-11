// Bog: still murky water under a band of mist, its only motion methane bubbles welling up from
// the muck and popping into ripples at the surface, with gushes, calms and surges (the Go's
// sim/bog.go).
#include <string.h>

#include "ambience_internal.h"

struct bog_settings {
    double surface, depth_dim, mist;
    int spawn, max;
    double rise, wobble, size;
    double water_hue, mist_hue, sat, lmin, lmax;
    double gush_p, calm_p, surge_p;
    int gush_count, gush_dur, calm_dur;
    double calm_mult;
    int surge_dur;
    double surge_mult;
};

#define BOG_KNOB(store, field, ...) AMBIENCE_KNOB_AS(store, struct bog_settings, field, #field, __VA_ARGS__)

static const struct ambience_knob bog_knobs[] = {
    BOG_KNOB(double, surface, "surface", lever, "water", float, 0.15, 0.55, 0.01, 0.36, "",
             "Vertical position of the bog surface as a fraction of the frame height."),
    BOG_KNOB(double, depth_dim, "depth", lever, "water", float, 0, 1, 0.02, 0.55, "",
             "How much darker the water gets toward the bottom of the bog."),
    BOG_KNOB(double, mist, "mist", lever, "water", float, 0, 1, 0.02, 0.28, "",
             "How heavy the haze above the surface reads. Higher values feel like fog."),
    BOG_KNOB(int, spawn, "spawn 1/", lever, "bubbles", int, 1, 16, 1, 4, "",
             "One-in-N per-tick chance of a new bubble welling up while under the cap."),
    BOG_KNOB(int, max, "max bubbles", lever, "bubbles", int, 4, 96, 1, 36, "",
             "Maximum live bubbles climbing through the bog at once."),
    BOG_KNOB(double, rise, "rise", lever, "bubbles", float, 0.04, 0.5, 0.01, 0.14, "",
             "Rows per tick a bubble drifts upward toward the surface."),
    BOG_KNOB(double, wobble, "wobble", lever, "bubbles", float, 0, 3, 0.1, 1.2, "",
             "Side-to-side sway amplitude of each bubble's path."),
    BOG_KNOB(double, size, "size", lever, "bubbles", float, 1, 3, 0.25, 1.6, "",
             "Maximum bubble radius. Most bubbles are smaller; this caps the largest."),
    BOG_KNOB(double, water_hue, "water hue", lever, "color", float, 60, 200, 1, 105, "",
             "Base hue of the bog water. Lower values lean yellow-green; higher lean teal."),
    BOG_KNOB(double, mist_hue, "mist hue", lever, "color", float, 60, 200, 1, 95, "",
             "Base hue of the haze above the surface."),
    BOG_KNOB(double, sat, "saturation", lever, "color", float, 0.05, 1, 0.02, 0.46, "", "Overall scene saturation."),
    BOG_KNOB(double, lmin, "light min", lever, "color", float, 0.02, 0.4, 0.01, 0.08, "",
             "Minimum lightness for the deepest water and the night behind the mist."),
    BOG_KNOB(double, lmax, "light max", lever, "color", float, 0.3, 0.95, 0.01, 0.7, "",
             "Maximum lightness used for surface highlights and bubble rims."),
    BOG_KNOB(double, gush_p, "gush", event, "", float, 0, 0.02, 0.0005, 0, "bubble-burst",
             "Per-tick chance of a localized burst that releases several bubbles together."),
    BOG_KNOB(double, calm_p, "calm", event, "", float, 0, 0.02, 0.0005, 0, "calm",
             "Per-tick chance of a quieter window where bubbles barely surface."),
    BOG_KNOB(double, surge_p, "surge", event, "", float, 0, 0.02, 0.0005, 0, "surge",
             "Per-tick chance of methane pressure briefly speeding bubbles up."),
    BOG_KNOB(int, gush_count, "gush count", event_mod, "bubble-burst", int, 2, 24, 1, 8, "",
             "Approximate number of bubbles released during a single gush."),
    BOG_KNOB(int, gush_dur, "gush dur", event_mod, "bubble-burst", int, 4, 80, 2, 18, "",
             "How long the gush keeps releasing extra bubbles, in ticks."),
    BOG_KNOB(int, calm_dur, "calm dur", event_mod, "calm", int, 10, 240, 5, 80, "",
             "Duration of a quiet bog window, in ticks."),
    BOG_KNOB(double, calm_mult, "calm x", event_mod, "calm", float, 0.05, 1, 0.05, 0.25, "",
             "Spawn-rate multiplier applied while a calm is active."),
    BOG_KNOB(int, surge_dur, "surge dur", event_mod, "surge", int, 10, 180, 5, 50, "",
             "How long a surge keeps bubbles rising faster, in ticks."),
    BOG_KNOB(double, surge_mult, "surge x", event_mod, "surge", float, 1.05, 3, 0.05, 1.8, "",
             "Rise-speed multiplier applied to active bubbles during a surge."),
};

struct bog_bubble {
    double row, col, base_col, v_row, radius, phase, wobble;
};

struct bog_ripple {
    double col, radius;
    int life, max_life;
};

// Its counters and lists first: the tests read them.
struct bog {
    int64_t tick;
    int gush_ticks, calm_ticks, surge_ticks;
    struct bog_bubble *bubbles;
    size_t bubbles_len, bubbles_cap;
    struct bog_ripple *ripples;
    size_t ripples_len, ripples_cap;
    struct allocator *a;
    int w, h;
    struct ambience_grid grid;
    // The grid is stale: the next frame paints it from the state, so steps nobody looks at skip
    // the full-screen paint.
    bool dirty;
    struct ambience_rng rng;
    struct bog_settings settings;
    struct ambience_log log;
};

static void bog_settle(void *settings) {
    struct bog_settings *s = settings;
    if (s->surface <= 0) {
        s->surface = 0.36;
    }
    s->surface = ambience_clamp01(s->surface);
    if (s->depth_dim < 0) {
        s->depth_dim = 0;
    }
    s->depth_dim = ambience_clamp01(s->depth_dim);
    if (s->mist < 0) {
        s->mist = 0;
    }
    s->mist = ambience_clamp01(s->mist);
    if (s->spawn <= 0) {
        s->spawn = 4;
    }
    if (s->max <= 0) {
        s->max = 36;
    }
    if (s->rise <= 0) {
        s->rise = 0.14;
    }
    if (s->wobble < 0) {
        s->wobble = 0;
    }
    if (s->size <= 0) {
        s->size = 1.6;
    }
    if (s->water_hue == 0) {
        s->water_hue = 105;
    }
    if (s->mist_hue == 0) {
        s->mist_hue = 95;
    }
    if (s->sat <= 0) {
        s->sat = 0.46;
    }
    if (s->lmin <= 0) {
        s->lmin = 0.08;
    }
    if (s->lmax <= 0) {
        s->lmax = 0.7;
    }
    if (s->lmax < s->lmin) {
        double t = s->lmin;
        s->lmin = s->lmax;
        s->lmax = t;
    }
    if (s->gush_p < 0) {
        s->gush_p = 0;
    }
    if (s->calm_p < 0) {
        s->calm_p = 0;
    }
    if (s->surge_p < 0) {
        s->surge_p = 0;
    }
    if (s->gush_count <= 0) {
        s->gush_count = 8;
    }
    if (s->gush_dur <= 0) {
        s->gush_dur = 18;
    }
    if (s->calm_dur <= 0) {
        s->calm_dur = 80;
    }
    if (s->calm_mult <= 0 || s->calm_mult > 1) {
        s->calm_mult = 0.25;
    }
    if (s->surge_dur <= 0) {
        s->surge_dur = 50;
    }
    if (s->surge_mult <= 0) {
        s->surge_mult = 1.8;
    }
}

static void bog_init(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings) {
    struct bog *b = self;
    b->a = a;
    b->w = w;
    b->h = h;
    ambience_grid_init(&b->grid, a, w, h);
    b->rng = ambience_rng_new(seed);
    memcpy(&b->settings, settings, sizeof b->settings);
    ambience_log_init(&b->log, a);
}

static void bog_drop_lists(struct bog *b) {
    if (b->bubbles != nullptr) {
        ALLOC_DROP(b->a, b->bubbles, b->bubbles_cap);
    }
    if (b->ripples != nullptr) {
        ALLOC_DROP(b->a, b->ripples, b->ripples_cap);
    }
    b->bubbles = nullptr;
    b->ripples = nullptr;
    b->bubbles_len = b->bubbles_cap = b->ripples_len = b->ripples_cap = 0;
}

static void bog_drop(void *self) {
    struct bog *b = self;
    ambience_grid_drop(&b->grid);
    bog_drop_lists(b);
    ambience_log_drop(&b->log);
}

// A fresh empty grid, left as it is until the next step marks it stale (as the Go's Resize leaves
// it).
static void bog_resize(void *self, int w, int h) {
    struct bog *b = self;
    if (w == b->w && h == b->h) {
        return;
    }
    b->w = w;
    b->h = h;
    ambience_grid_resize(&b->grid, w, h);
}

static int bog_surface_row(const struct bog *b) {
    int row = (int)round((double)(b->h - 1) * b->settings.surface);
    if (row < 1) {
        row = 1;
    }
    if (row >= b->h) {
        row = b->h - 1;
    }
    return row;
}

// A bubble at the bottom, anywhere or (anchor at least 0) near the anchor's column.
static void bog_spawn_bubble(struct bog *b, int anchor) {
    const struct bog_settings *s = &b->settings;
    double col = (double)ambience_rng_intn(&b->rng, b->w);
    if (anchor >= 0) {
        double spread = fmax(2, (double)b->w * 0.06);
        col = (double)anchor + (ambience_rng_float(&b->rng) * 2 - 1) * spread;
        if (col < 0) {
            col = 0;
        }
        if (col >= (double)b->w) {
            col = (double)(b->w - 1);
        }
    }
    double row = (double)b->h - 1 - ambience_rng_float(&b->rng) * fmax(1, (double)b->h * 0.08);
    double radius = fmax(1, s->size * (0.55 + ambience_rng_float(&b->rng) * 0.55));
    double wobble = s->wobble * (0.4 + ambience_rng_float(&b->rng) * 0.8);
    double v_row = s->rise * (0.65 + ambience_rng_float(&b->rng) * 0.8);
    double phase = ambience_rng_float(&b->rng) * 2 * AMBIENCE_PI;
    AMBIENCE_RESERVE(b->a, b->bubbles, b->bubbles_cap, b->bubbles_len + 1);
    b->bubbles[b->bubbles_len++] = (struct bog_bubble){
        .row = row,
        .col = col,
        .base_col = col,
        .v_row = v_row,
        .radius = radius,
        .phase = phase,
        .wobble = wobble,
    };
}

static bool bog_room(const struct bog *b) {
    return b->bubbles_len < (size_t)ambience_imax(b->settings.max, 0);
}

static void bog_spawn_bubbles(struct bog *b) {
    const struct bog_settings *s = &b->settings;
    int cadence = s->spawn;
    if (b->calm_ticks > 0) {
        double mult = 1.0 / fmax(0.05, s->calm_mult);
        cadence = (int)round((double)cadence * mult);
    }
    if (cadence < 1) {
        cadence = 1;
    }
    if (bog_room(b) && ambience_rng_intn(&b->rng, cadence) == 0) {
        bog_spawn_bubble(b, -1);
    }
    if (b->gush_ticks > 0 && bog_room(b)) {
        double expected = (double)s->gush_count / fmax(1, (double)s->gush_dur);
        int n = (int)floor(expected);
        if (ambience_rng_float(&b->rng) < expected - (double)n) {
            n++;
        }
        int col = ambience_rng_intn(&b->rng, ambience_imax(1, b->w));
        for (int i = 0; i < n && bog_room(b); i++) {
            bog_spawn_bubble(b, col);
        }
    }
}

// Bubbles rise and sway; one that reaches the surface pops into a ripple.
static void bog_step_bubbles(struct bog *b) {
    if (b->bubbles_len == 0) {
        return;
    }
    int surface = bog_surface_row(b);
    double speed = b->surge_ticks > 0 ? b->settings.surge_mult : 1.0;
    size_t kept = 0;
    for (size_t i = 0; i < b->bubbles_len; i++) {
        struct bog_bubble bb = b->bubbles[i];
        bb.row -= bb.v_row * speed;
        bb.phase += 0.18;
        bb.col = bb.base_col + musl_sin(bb.phase) * bb.wobble;
        if (bb.col < 0) {
            bb.col = 0;
        }
        if (bb.col >= (double)b->w) {
            bb.col = (double)(b->w - 1);
        }
        if (bb.row <= (double)surface) {
            int life = 14 + (int)round(bb.radius * 6);
            AMBIENCE_RESERVE(b->a, b->ripples, b->ripples_cap, b->ripples_len + 1);
            b->ripples[b->ripples_len++] = (struct bog_ripple){.col = bb.base_col, .life = life, .max_life = life};
            continue;
        }
        b->bubbles[kept++] = bb;
    }
    b->bubbles_len = kept;
}

static void bog_step_ripples(struct bog *b) {
    size_t kept = 0;
    for (size_t i = 0; i < b->ripples_len; i++) {
        struct bog_ripple r = b->ripples[i];
        r.radius += 0.45;
        r.life--;
        if (r.life > 0 && r.radius < (double)b->w) {
            b->ripples[kept++] = r;
        }
    }
    b->ripples_len = kept;
}

static void bog_start_gush(struct bog *b, const char *how) {
    b->gush_ticks = ambience_jitter_int(&b->rng, b->settings.gush_dur, 0.3);
    ambience_log_add(&b->log, b->tick, STR("bubble-burst"), "%s (dur=%d, count~%d)", how, b->gush_ticks,
                     b->settings.gush_count);
}

static void bog_step(void *self) {
    struct bog *b = self;
    const struct bog_settings *s = &b->settings;
    b->tick++;
    if (b->gush_ticks > 0) {
        b->gush_ticks--;
    }
    if (b->calm_ticks > 0) {
        b->calm_ticks--;
    }
    if (b->surge_ticks > 0) {
        b->surge_ticks--;
    }
    if (b->gush_ticks == 0 && s->gush_p > 0 && ambience_rng_float(&b->rng) < s->gush_p) {
        bog_start_gush(b, "started");
    }
    if (b->calm_ticks == 0 && s->calm_p > 0 && ambience_rng_float(&b->rng) < s->calm_p) {
        b->calm_ticks = ambience_jitter_int(&b->rng, s->calm_dur, 0.3);
        ambience_log_add(&b->log, b->tick, STR("calm"), "started (dur=%d)", b->calm_ticks);
    }
    if (b->surge_ticks == 0 && s->surge_p > 0 && ambience_rng_float(&b->rng) < s->surge_p) {
        b->surge_ticks = ambience_jitter_int(&b->rng, s->surge_dur, 0.3);
        ambience_log_add(&b->log, b->tick, STR("surge"), "started (dur=%d, x%.2f)", b->surge_ticks, s->surge_mult);
    }
    bog_spawn_bubbles(b);
    bog_step_bubbles(b);
    bog_step_ripples(b);
    b->dirty = true;
}

static void bog_put_pixel(struct ambience_grid *g, int x, int y, struct ambience_rgba c) {
    if (x < 0 || x >= g->w || y < 0 || y >= g->h) {
        return;
    }
    *ambience_cell(g, x, y) = (struct ambience_pixel){.filled = true, .c = c};
}

static void bog_paint_mist(struct bog *b, int surface) {
    const struct bog_settings *s = &b->settings;
    double hue = musl_fmod(s->mist_hue + 360, 360);
    double sat = ambience_clamp01(s->sat * 0.4);
    for (int y = 0; y < surface; y++) {
        double t = surface > 1 ? (double)y / (double)(surface - 1) : 1.0;
        double base = s->lmin * (0.6 + 0.4 * t);
        double glow = s->mist * (s->lmax - s->lmin) * 0.2 * t;
        struct ambience_rgba c = ambience_hsl_to_rgb(hue, sat, ambience_clamp01(base + glow));
        for (int x = 0; x < b->w; x++) {
            bog_put_pixel(&b->grid, x, y, c);
        }
    }
}

static void bog_paint_water(struct bog *b, int surface) {
    const struct bog_settings *s = &b->settings;
    double hue = musl_fmod(s->water_hue + 360, 360);
    double sat = ambience_clamp01(s->sat);
    double depth = fmax(1, (double)(b->h - 1 - surface));
    double tick = (double)b->tick;
    for (int y = surface; y < b->h; y++) {
        double d = (double)(y - surface) / depth;
        double base_light = s->lmax * (1 - d) + s->lmin * d;
        base_light *= 1 - s->depth_dim * d;
        base_light = ambience_clamp01(base_light);
        double shimmer = musl_sin((double)y * 0.31 + tick * 0.05);
        for (int x = 0; x < b->w; x++) {
            double ripple = musl_sin((double)x * 0.13 + (double)y * 0.09 + tick * 0.04);
            double light = ambience_clamp01(base_light + (s->lmax - s->lmin) * 0.04 * ripple + 0.015 * shimmer);
            double shift = musl_sin((double)x * 0.07 + (double)y * 0.05) * 6;
            bog_put_pixel(&b->grid, x, y, ambience_hsl_to_rgb(ambience_mod_small(hue + shift + 360, 360), sat, light));
        }
    }
    // The meniscus: a brighter band undulating along the surface, so the seam between mist and
    // water reads as water rather than a hard line.
    struct ambience_rgba highlight =
        ambience_hsl_to_rgb(musl_fmod(hue + 12 + 360, 360), ambience_clamp01(sat * 0.7), ambience_clamp01(s->lmax * 0.95));
    for (int x = 0; x < b->w; x++) {
        double wave = musl_sin((double)x * 0.42 + tick * 0.07);
        int row = surface + (int)round(wave * 0.4);
        if (row < surface) {
            row = surface;
        }
        if (row >= b->h) {
            row = b->h - 1;
        }
        bog_put_pixel(&b->grid, x, row, highlight);
    }
}

static void bog_paint_ripples(struct bog *b, int surface) {
    const struct bog_settings *s = &b->settings;
    if (b->ripples_len == 0 || surface < 0 || surface >= b->h) {
        return;
    }
    double hue = musl_fmod(s->water_hue + 18 + 360, 360);
    for (size_t i = 0; i < b->ripples_len; i++) {
        const struct bog_ripple *r = &b->ripples[i];
        double fade = ambience_clamp01((double)r->life / fmax(1, (double)r->max_life));
        if (fade <= 0) {
            continue;
        }
        double light = ambience_clamp01(s->lmin + (s->lmax - s->lmin) * (0.4 + 0.55 * fade));
        struct ambience_rgba c = ambience_hsl_to_rgb(hue, ambience_clamp01(s->sat * 0.6), light);
        bog_put_pixel(&b->grid, (int)round(r->col - r->radius), surface, c);
        bog_put_pixel(&b->grid, (int)round(r->col + r->radius), surface, c);
    }
}

static void bog_paint_bubbles(struct bog *b, int surface) {
    const struct bog_settings *s = &b->settings;
    double hue = musl_fmod(s->water_hue + 30 + 360, 360);
    static const int around[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
    for (size_t i = 0; i < b->bubbles_len; i++) {
        const struct bog_bubble *bb = &b->bubbles[i];
        int col = (int)round(bb->col);
        int row = (int)round(bb->row);
        if (row <= surface || row >= b->h || col < 0 || col >= b->w) {
            continue;
        }
        bog_put_pixel(&b->grid, col, row,
                      ambience_hsl_to_rgb(hue, ambience_clamp01(s->sat * 0.55),
                                          ambience_clamp01(s->lmin + (s->lmax - s->lmin) * 0.65)));
        if (bb->radius >= 1.4) {
            struct ambience_rgba rim = ambience_hsl_to_rgb(hue, ambience_clamp01(s->sat * 0.7), ambience_clamp01(s->lmax));
            for (int k = 0; k < 4; k++) {
                int x = col + around[k][0];
                int y = row + around[k][1];
                if (y <= surface || y >= b->h || x < 0 || x >= b->w) {
                    continue;
                }
                bog_put_pixel(&b->grid, x, y, rim);
            }
        }
        if (bb->radius >= 2.2) {
            int x = col - 1;
            int y = row - 1;
            if (y > surface && y < b->h && x >= 0 && x < b->w) {
                bog_put_pixel(&b->grid, x, y,
                              ambience_hsl_to_rgb(hue, ambience_clamp01(s->sat * 0.4), ambience_clamp01(s->lmax * 0.98)));
            }
        }
    }
}

// The grid, painted from the state first if a step or restore left it stale.
static const struct ambience_grid *bog_frame(void *self) {
    struct bog *b = self;
    if (b->dirty) {
        ambience_grid_clear(&b->grid);
        int surface = bog_surface_row(b);
        bog_paint_mist(b, surface);
        bog_paint_water(b, surface);
        bog_paint_ripples(b, surface);
        bog_paint_bubbles(b, surface);
        b->dirty = false;
    }
    return &b->grid;
}

static bool bog_trigger(void *self, str name) {
    struct bog *b = self;
    const struct bog_settings *s = &b->settings;
    if (str_eq(name, STR("bubble-burst"))) {
        bog_start_gush(b, "triggered");
    } else if (str_eq(name, STR("calm"))) {
        b->calm_ticks = ambience_jitter_int(&b->rng, s->calm_dur, 0.3);
        ambience_log_add(&b->log, b->tick, STR("calm"), "triggered (dur=%d, x%.2f)", b->calm_ticks, s->calm_mult);
    } else if (str_eq(name, STR("surge"))) {
        b->surge_ticks = ambience_jitter_int(&b->rng, s->surge_dur, 0.3);
        ambience_log_add(&b->log, b->tick, STR("surge"), "triggered (dur=%d, x%.2f)", b->surge_ticks, s->surge_mult);
    } else {
        return false;
    }
    return true;
}

static const void *bog_get_settings(void *self) {
    struct bog *b = self;
    return &b->settings;
}

static void bog_configure(void *self, const void *settings) {
    struct bog *b = self;
    memcpy(&b->settings, settings, sizeof b->settings);
}

// The bytes a bubble and a ripple take on the wire.
static constexpr size_t bog_bubble_wire_bytes = sizeof(double[7]);
static constexpr size_t bog_ripple_wire_bytes = sizeof(double[2]) + sizeof(int32_t[2]);

// Its counters, generator, bubbles and ripples, as both the snapshot and the persisted state carry
// them.
static void bog_put(void *self, struct buf *out) {
    struct bog *b = self;
    ambience_put_i64(out, b->tick);
    ambience_put_i32(out, b->gush_ticks);
    ambience_put_i32(out, b->calm_ticks);
    ambience_put_i32(out, b->surge_ticks);
    ambience_put_u64(out, b->rng.state);
    ambience_put_u32(out, (uint32_t)b->bubbles_len);
    for (size_t i = 0; i < b->bubbles_len; i++) {
        const struct bog_bubble *bb = &b->bubbles[i];
        ambience_put_f64(out, bb->row);
        ambience_put_f64(out, bb->col);
        ambience_put_f64(out, bb->base_col);
        ambience_put_f64(out, bb->v_row);
        ambience_put_f64(out, bb->radius);
        ambience_put_f64(out, bb->phase);
        ambience_put_f64(out, bb->wobble);
    }
    ambience_put_u32(out, (uint32_t)b->ripples_len);
    for (size_t i = 0; i < b->ripples_len; i++) {
        const struct bog_ripple *r = &b->ripples[i];
        ambience_put_f64(out, r->col);
        ambience_put_f64(out, r->radius);
        ambience_put_i32(out, r->life);
        ambience_put_i32(out, r->max_life);
    }
}

// Reads what bog_put wrote, applying it only when all of it was there.
static void bog_get(struct bog *b, struct ambience_wire *in) {
    int64_t tick = ambience_get_i64(in);
    int gush = ambience_get_i32(in);
    int calm = ambience_get_i32(in);
    int surge = ambience_get_i32(in);
    uint64_t state = ambience_get_u64(in);
    size_t nb = ambience_get_count(in, bog_bubble_wire_bytes);
    struct bog_bubble *bubbles = nb == 0 ? nullptr : ALLOC(b->a, struct bog_bubble, nb);
    for (size_t i = 0; i < nb; i++) {
        struct bog_bubble *bb = &bubbles[i];
        bb->row = ambience_get_f64(in);
        bb->col = ambience_get_f64(in);
        bb->base_col = ambience_get_f64(in);
        bb->v_row = ambience_get_f64(in);
        bb->radius = ambience_get_f64(in);
        bb->phase = ambience_get_f64(in);
        bb->wobble = ambience_get_f64(in);
    }
    size_t nr = ambience_get_count(in, bog_ripple_wire_bytes);
    struct bog_ripple *ripples = nr == 0 ? nullptr : ALLOC(b->a, struct bog_ripple, nr);
    for (size_t i = 0; i < nr; i++) {
        struct bog_ripple *r = &ripples[i];
        r->col = ambience_get_f64(in);
        r->radius = ambience_get_f64(in);
        r->life = ambience_get_i32(in);
        r->max_life = ambience_get_i32(in);
    }
    if (in->bad) {
        if (bubbles != nullptr) {
            ALLOC_DROP(b->a, bubbles, nb);
        }
        if (ripples != nullptr) {
            ALLOC_DROP(b->a, ripples, nr);
        }
        return; // the envelope's check says what was cut short
    }
    b->tick = tick;
    b->gush_ticks = gush;
    b->calm_ticks = calm;
    b->surge_ticks = surge;
    if (state != 0) {
        ambience_rng_set_state(&b->rng, state);
    }
    bog_drop_lists(b);
    b->bubbles = bubbles;
    b->bubbles_len = b->bubbles_cap = nb;
    b->ripples = ripples;
    b->ripples_len = b->ripples_cap = nr;
}

// A snapshot restored is painted on the next frame; a persisted state waits for a step, as in the
// Go.
STATUS static enum status bog_restore(void *self, struct ambience_wire *in, struct error *err) {
    (void)err;
    struct bog *b = self;
    bog_get(b, in);
    if (!in->bad) {
        b->dirty = true;
    }
    return status_ok;
}

STATUS static enum status bog_restore_persisted(void *self, struct ambience_wire *in, struct error *err) {
    (void)err;
    bog_get(self, in);
    return status_ok;
}

static void bog_entropy(void *self, int64_t delta) {
    struct bog *b = self;
    ambience_rng_mix(&b->rng, delta);
}

static int64_t bog_tick(void *self) {
    struct bog *b = self;
    return b->tick;
}

static enum ambience_lifecycle bog_lifecycle(void *self) {
    (void)self;
    return ambience_lifecycle_running;
}

static struct ambience_log *bog_log(void *self) {
    struct bog *b = self;
    return &b->log;
}

const struct ambience_effect_def ambience_bog = {
    .name = AMBIENCE_S("bog"),
    .bare_zero = true,
    .knobs = bog_knobs,
    .knob_count = sizeof bog_knobs / sizeof bog_knobs[0],
    .settings_size = sizeof(struct bog_settings),
    .size = sizeof(struct bog),
    .settle = bog_settle,
    .init = bog_init,
    .drop = bog_drop,
    .resize = bog_resize,
    .step = bog_step,
    .frame = bog_frame,
    .trigger = bog_trigger,
    .settings = bog_get_settings,
    .configure = bog_configure,
    .snapshot = bog_put,
    .restore = bog_restore,
    .persist = bog_put,
    .restore_persisted = bog_restore_persisted,
    .entropy = bog_entropy,
    .tick = bog_tick,
    .lifecycle = bog_lifecycle,
    .log = bog_log,
};
