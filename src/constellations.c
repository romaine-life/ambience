// Constellations: a night sky of sparse twinkling stars where now and then a figure from the chosen
// set is drawn star to star, holds, shimmers and dissolves, with an intro that brings the stars out
// and an ending that quiets the sky and holds it dim until the next intro (the Go's
// sim/constellations.go).
#include <string.h>

#include "ambience_internal.h"

// The Go's constellationsIntroTicks, EndingTicks, QuietTicks and ShimmerTicks.
enum : int16_t {
    constellations_intro_ticks = 180,
    constellations_ending_ticks = 240,
    constellations_quiet_ticks = 600,
    constellations_shimmer_ticks = 100,
};

struct constellations_settings {
    double twinkle;
    double star_rate;
    double draw_chance;
    double figure_shimmer;
    int figure_set;
};

#define CONSTELLATIONS_KNOB(store, field, key, ...) \
    AMBIENCE_KNOB_AS(store, struct constellations_settings, field, key, __VA_ARGS__)

static const struct ambience_knob constellations_knobs[] = {
    CONSTELLATIONS_KNOB(double, star_rate, "starRate", "star rate", spawn, "sky", float, 0.05, 1.2, 0.05, 0.55, "intro",
                        "Density of the sparse background stars as the sky emerges."),
    CONSTELLATIONS_KNOB(double, twinkle, "twinkle", "twinkle", lever, "sky", float, 0, 1.5, 0.05, 0.55, "",
                        "Strength of the gentle brightness drift on background and figure stars."),
    CONSTELLATIONS_KNOB(double, draw_chance, "drawChance", "draw chance", event, "figure", float, 0, 0.003, 0.00005, 0.00055,
                        "figure-draw", "Per-tick chance that a new constellation starts drawing while the sky is quiet."),
    CONSTELLATIONS_KNOB(double, figure_shimmer, "figureShimmer", "figure shimmer", event_mod, "figure", float, 0, 1.5, 0.05, 0.6,
                        "dissolve", "Strength of the shimmer that rides over the active figure before it fades."),
    CONSTELLATIONS_KNOB(int, figure_set, "figureSet", "figure set", end, "scene", int, 0, 3, 1, 0, "ending",
                        "Scene selector: 0=zodiac, 1=northern winter, 2=summer triangle, 3=mythic."),
};

// The most stars and lines a figure has.
enum : uint8_t { constellations_max_points = 8, constellations_max_edges = 8 };

struct constellations_point {
    double x, y;
};

struct constellations_template {
    const char *name;
    int point_count, edge_count;
    struct constellations_point points[constellations_max_points];
    int edges[constellations_max_edges][2];
};

struct constellations_set {
    const char *name;
    struct constellations_template figures[3];
};

static const struct constellations_set constellations_sets[] = {
    {"zodiac",
     {
         {"aries", 5, 4, {{0.18, 0.48}, {0.34, 0.38}, {0.52, 0.43}, {0.68, 0.35}, {0.82, 0.47}}, {{0, 1}, {1, 2}, {2, 3}, {3, 4}}},
         {"leo",
          7,
          7,
          {{0.18, 0.62}, {0.34, 0.53}, {0.44, 0.37}, {0.58, 0.34}, {0.55, 0.52}, {0.69, 0.64}, {0.84, 0.55}},
          {{0, 1}, {1, 2}, {2, 3}, {3, 4}, {4, 5}, {5, 6}, {4, 1}}},
         {"scorpio",
          7,
          6,
          {{0.15, 0.36}, {0.31, 0.41}, {0.47, 0.49}, {0.61, 0.6}, {0.72, 0.72}, {0.84, 0.65}, {0.9, 0.5}},
          {{0, 1}, {1, 2}, {2, 3}, {3, 4}, {4, 5}, {5, 6}}},
     }},
    {"northern-winter",
     {
         {"orion",
          7,
          8,
          {{0.32, 0.22}, {0.67, 0.24}, {0.43, 0.45}, {0.51, 0.47}, {0.59, 0.49}, {0.36, 0.76}, {0.68, 0.75}},
          {{0, 2}, {2, 3}, {3, 4}, {4, 1}, {2, 5}, {4, 6}, {0, 1}, {5, 6}}},
         {"cassiopeia",
          5,
          4,
          {{0.15, 0.45}, {0.32, 0.32}, {0.48, 0.54}, {0.66, 0.36}, {0.85, 0.5}},
          {{0, 1}, {1, 2}, {2, 3}, {3, 4}}},
         {"taurus",
          6,
          5,
          {{0.2, 0.24}, {0.38, 0.4}, {0.5, 0.5}, {0.64, 0.39}, {0.82, 0.22}, {0.52, 0.68}},
          {{0, 1}, {1, 2}, {2, 3}, {3, 4}, {2, 5}}},
     }},
    {"summer-triangle",
     {
         {"summer-triangle", 4, 4, {{0.2, 0.72}, {0.5, 0.2}, {0.82, 0.67}, {0.48, 0.52}}, {{0, 1}, {1, 2}, {2, 0}, {1, 3}}},
         {"cygnus",
          6,
          5,
          {{0.48, 0.18}, {0.5, 0.36}, {0.52, 0.55}, {0.55, 0.78}, {0.22, 0.46}, {0.78, 0.47}},
          {{0, 1}, {1, 2}, {2, 3}, {4, 2}, {2, 5}}},
         {"lyra",
          6,
          6,
          {{0.3, 0.2}, {0.43, 0.45}, {0.62, 0.38}, {0.72, 0.6}, {0.52, 0.72}, {0.35, 0.58}},
          {{0, 1}, {1, 2}, {2, 3}, {3, 4}, {4, 5}, {5, 1}}},
     }},
    {"mythic",
     {
         {"crown",
          7,
          7,
          {{0.2, 0.55}, {0.3, 0.38}, {0.43, 0.48}, {0.52, 0.3}, {0.62, 0.49}, {0.75, 0.38}, {0.85, 0.56}},
          {{0, 1}, {1, 2}, {2, 3}, {3, 4}, {4, 5}, {5, 6}, {0, 6}}},
         {"dragon",
          7,
          6,
          {{0.16, 0.32}, {0.28, 0.45}, {0.42, 0.36}, {0.54, 0.52}, {0.67, 0.45}, {0.79, 0.6}, {0.88, 0.42}},
          {{0, 1}, {1, 2}, {2, 3}, {3, 4}, {4, 5}, {5, 6}}},
         {"pegasus",
          6,
          6,
          {{0.26, 0.28}, {0.62, 0.25}, {0.72, 0.6}, {0.36, 0.66}, {0.18, 0.5}, {0.82, 0.42}},
          {{0, 1}, {1, 2}, {2, 3}, {3, 0}, {3, 4}, {1, 5}}},
     }},
};

static constexpr int constellations_set_count = (int)(sizeof constellations_sets / sizeof constellations_sets[0]);
static constexpr int constellations_figures_per_set = 3;

// A figure's phase: drawn star to star, held, faded; anything else starts it drawing again.
enum constellations_phase : uint8_t {
    constellations_drawing,
    constellations_holding,
    constellations_dissolving,
    constellations_unknown,
};

// A figure in the sky, placed and turned from its template.
struct constellations_figure {
    int set, figure;
    uint64_t seed;
    double scale, offset_x, offset_y, rotation;
    int point_count, edge_count;
    struct constellations_point points[constellations_max_points];
    int edges[constellations_max_edges][2];
    uint8_t phase;
    int phase_ticks, phase_total;
    int draw_ticks, hold_ticks, dissolve_ticks;
    double progress, fade;
    int shimmer_ticks, shimmer_total;
};

// The sky's counters and figure first: the tests read them.
struct constellations {
    int64_t tick;
    int intro_ticks, intro_total;
    int ending_ticks, ending_total;
    bool ended;
    int quiet_ticks;
    uint64_t sky_seed;
    bool has_figure;
    struct constellations_figure figure;
    struct allocator *a;
    int w, h;
    struct ambience_grid grid;
    struct ambience_rng rng;
    struct constellations_settings settings;
    struct ambience_log log;
};

static void constellations_settle(void *settings) {
    struct constellations_settings *s = settings;
    if (ambience_unset(s->twinkle)) {
        s->twinkle = 0.55;
    }
    if (s->star_rate == 0) {
        s->star_rate = 0.55;
    }
    if (ambience_unset(s->draw_chance)) {
        s->draw_chance = 0.00055;
    }
    if (ambience_unset(s->figure_shimmer)) {
        s->figure_shimmer = 0.6;
    }
    // A negative one comes to 0, which the Go then takes for unset when it settles again.
    s->twinkle = ambience_kept_zero(fmax(0, fmin(1.5, s->twinkle)));
    s->star_rate = fmax(0.05, fmin(1.2, s->star_rate));
    s->draw_chance = ambience_kept_zero(fmax(0, fmin(0.003, s->draw_chance)));
    s->figure_shimmer = ambience_kept_zero(fmax(0, fmin(1.5, s->figure_shimmer)));
    s->figure_set = ambience_imax(0, ambience_imin(constellations_set_count - 1, s->figure_set));
}

// The figure's name, from its template; "?" for a set or figure out of range.
static const char *constellations_name(const struct constellations_figure *f) {
    if (f->set < 0 || f->set >= constellations_set_count || f->figure < 0 || f->figure >= constellations_figures_per_set) {
        return "?";
    }
    return constellations_sets[f->set].figures[f->figure].name;
}

static void constellations_init(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings) {
    struct constellations *c = self;
    c->a = a;
    c->w = w;
    c->h = h;
    ambience_grid_init(&c->grid, a, w, h);
    c->rng = ambience_rng_new(seed);
    memcpy(&c->settings, settings, sizeof c->settings);
    ambience_log_init(&c->log, a);
    c->sky_seed = ambience_rng_u64(&c->rng);
}

static void constellations_drop(void *self) {
    struct constellations *c = self;
    ambience_grid_drop(&c->grid);
    ambience_log_drop(&c->log);
}

static void constellations_resize(void *self, int w, int h) {
    struct constellations *c = self;
    if (w <= 0 || h <= 0) {
        return;
    }
    c->w = w;
    c->h = h;
}

static void constellations_start_figure(struct constellations *c, const char *verb) {
    int set_index = ambience_imax(0, ambience_imin(constellations_set_count - 1, c->settings.figure_set));
    const struct constellations_set *set = &constellations_sets[set_index];
    int figure_index = ambience_rng_intn(&c->rng, constellations_figures_per_set);
    const struct constellations_template *tpl = &set->figures[figure_index];
    int draw = ambience_jitter_int(&c->rng, 240, 0.22);
    int hold = ambience_jitter_int(&c->rng, 720, 0.35);
    int dissolve = ambience_jitter_int(&c->rng, 230, 0.25);
    struct constellations_figure *f = &c->figure;
    *f = (struct constellations_figure){
        .set = set_index,
        .figure = figure_index,
        .point_count = tpl->point_count,
        .edge_count = tpl->edge_count,
        .phase = constellations_drawing,
        .phase_total = draw,
        .draw_ticks = draw,
        .hold_ticks = hold,
        .dissolve_ticks = dissolve,
        .fade = 1,
    };
    f->seed = ambience_rng_u64(&c->rng);
    f->scale = 0.74 + ambience_rng_float(&c->rng) * 0.2;
    f->offset_x = (ambience_rng_float(&c->rng) * 2 - 1) * 0.045;
    f->offset_y = (ambience_rng_float(&c->rng) * 2 - 1) * 0.055;
    f->rotation = (ambience_rng_float(&c->rng) * 2 - 1) * 0.12;
    memcpy(f->points, tpl->points, sizeof f->points);
    memcpy(f->edges, tpl->edges, sizeof f->edges);
    c->has_figure = true;
    ambience_log_add(&c->log, c->tick, STR("figure-draw"), "%s %s/%s (draw=%d hold=%d)", verb, set->name, tpl->name, draw,
                     hold);
}

static void constellations_start_shimmer(struct constellations *c, const char *verb) {
    if (!c->has_figure) {
        return;
    }
    int total = ambience_jitter_int(&c->rng, constellations_shimmer_ticks, 0.25);
    c->figure.shimmer_total = total;
    c->figure.shimmer_ticks = total;
    ambience_log_add(&c->log, c->tick, STR("shimmer"), "%s (%s, %d ticks)", verb, constellations_name(&c->figure), total);
}

static void constellations_start_dissolve(struct constellations *c, int total) {
    if (!c->has_figure) {
        return;
    }
    struct constellations_figure *f = &c->figure;
    if (total <= 0) {
        total = f->dissolve_ticks;
    }
    if (total <= 0) {
        total = 1;
    }
    if (f->progress < 1) {
        f->progress = 1;
    }
    f->phase = constellations_dissolving;
    f->phase_ticks = 0;
    f->phase_total = total;
    f->fade = 1;
}

static void constellations_start_intro(struct constellations *c) {
    c->ended = false;
    c->has_figure = false;
    c->quiet_ticks = 0;
    c->ending_ticks = 0;
    c->ending_total = 0;
    c->intro_total = constellations_intro_ticks;
    c->intro_ticks = c->intro_total;
    ambience_log_add(&c->log, c->tick, STR("intro"), "first stars emerging (%d ticks)", c->intro_ticks);
}

static void constellations_start_ending(struct constellations *c) {
    c->intro_ticks = 0;
    c->intro_total = 0;
    c->quiet_ticks = 0;
    c->ended = false;
    c->ending_total = constellations_ending_ticks;
    c->ending_ticks = c->ending_total;
    if (c->has_figure) {
        constellations_start_dissolve(c, c->ending_total);
    }
    ambience_log_add(&c->log, c->tick, STR("ending"), "sky quieting (%d ticks)", c->ending_ticks);
}

static void constellations_step_figure(struct constellations *c) {
    if (!c->has_figure) {
        return;
    }
    struct constellations_figure *f = &c->figure;
    if (f->shimmer_ticks > 0) {
        f->shimmer_ticks--;
        if (f->shimmer_ticks == 0) {
            f->shimmer_total = 0;
        }
    }
    int total = ambience_imax(1, f->phase_total);
    f->phase_ticks++;
    switch (f->phase) {
    case constellations_drawing:
        f->progress = ambience_clamp01((double)f->phase_ticks / (double)total);
        f->fade = 1;
        if (f->phase_ticks >= total) {
            f->phase = constellations_holding;
            f->phase_ticks = 0;
            f->phase_total = ambience_imax(1, f->hold_ticks);
            f->progress = 1;
        }
        break;
    case constellations_holding:
        f->progress = 1;
        f->fade = 1;
        if (f->phase_ticks >= total) {
            constellations_start_dissolve(c, f->dissolve_ticks);
        }
        break;
    case constellations_dissolving:
        f->progress = 1;
        f->fade = ambience_clamp01(1 - (double)f->phase_ticks / (double)total);
        if (f->phase_ticks >= total) {
            ambience_log_add(&c->log, c->tick, STR("dissolve"), "completed (%s)", constellations_name(f));
            c->has_figure = false;
        }
        break;
    default:
        f->phase = constellations_drawing;
        f->phase_ticks = 0;
        f->phase_total = ambience_imax(1, f->draw_ticks);
        f->progress = 0;
        f->fade = 1;
        break;
    }
}

static void constellations_step(void *self) {
    struct constellations *c = self;
    c->tick++;
    if (c->quiet_ticks > 0) {
        c->quiet_ticks--;
    }
    if (c->intro_ticks > 0) {
        c->intro_ticks--;
        if (c->intro_ticks == 0) {
            c->intro_total = 0;
            ambience_log_add(&c->log, c->tick, STR("intro"), "settled into quiet sky");
        }
    }
    if (c->ending_ticks > 0) {
        constellations_step_figure(c);
        c->ending_ticks--;
        if (c->ending_ticks == 0) {
            c->ending_total = 0;
            c->ended = true;
            c->has_figure = false;
            c->quiet_ticks = 0;
            ambience_log_add(&c->log, c->tick, STR("ended"), "terminal quiet sky");
        }
        return;
    }
    if (c->ended) {
        return;
    }
    constellations_step_figure(c);
    if (c->intro_ticks > 0 || c->quiet_ticks > 0 || c->has_figure) {
        return;
    }
    if (c->settings.draw_chance > 0 && ambience_rng_float(&c->rng) < c->settings.draw_chance) {
        constellations_start_figure(c, "started");
    }
}

// A fixed number in [0, 1) for index, from seed (a splitmix64 finish).
static double constellations_hash(uint64_t seed, int index) {
    uint64_t z = seed + ((uint64_t)(index + 1) * 0x9e3779b97f4a7c15U);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9U;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebU;
    z ^= z >> 31;
    return (double)(z >> 11) * (1.0 / 0x1p53);
}

static double constellations_clamp(double v, double lo, double hi) {
    if (hi < lo) {
        double t = lo;
        lo = hi;
        hi = t;
    }
    return v < lo ? lo : v > hi ? hi : v;
}

// How bright the sky is: rising through the intro, sinking through the ending, dim once ended,
// and dimmer while quiet.
static double constellations_sky_level(const struct constellations *c) {
    double level = 1.0;
    if (c->intro_ticks > 0) {
        level = 0.12 + 0.88 * ambience_phase_progress(c->intro_total, c->intro_ticks);
    }
    if (c->ending_ticks > 0) {
        level = 1 - 0.86 * ambience_phase_progress(c->ending_total, c->ending_ticks);
    }
    if (c->ended) {
        level = 0.12;
    }
    if (c->quiet_ticks > 0) {
        level *= 0.6;
    }
    return ambience_clamp01(level);
}

static void constellations_paint_sky(const struct constellations *c, struct ambience_canvas *cv) {
    double level = constellations_sky_level(c);
    struct ambience_rgba top = ambience_hsl_to_rgb(226, 0.58, 0.025 + 0.018 * level);
    struct ambience_rgba bottom = ambience_hsl_to_rgb(222, 0.5, 0.065 + 0.035 * level);
    for (int y = 0; y < c->h; y++) {
        double t = c->h > 1 ? (double)y / (double)(c->h - 1) : 0.0;
        ambience_fill_rect(cv, 0, y, c->w, 1, ambience_mix(top, bottom, t));
    }
    int area = c->w * c->h;
    int count = (int)round((double)area * (0.004 + 0.012 * c->settings.star_rate) * (0.18 + 0.82 * level));
    if (level > 0.05) {
        count = ambience_imax(8, count);
    }
    double tick = (double)c->tick;
    for (int i = 0; i < count; i++) {
        int x = ambience_imin((int)(constellations_hash(c->sky_seed, (i * 5) + 1) * (double)c->w), c->w - 1);
        int y = ambience_imin((int)(constellations_hash(c->sky_seed, (i * 5) + 2) * (double)c->h), c->h - 1);
        double size_roll = constellations_hash(c->sky_seed, (i * 5) + 3);
        double phase = constellations_hash(c->sky_seed, (i * 5) + 4) * AMBIENCE_PI * 2;
        double twinkle = 1 + c->settings.twinkle * 0.32 * musl_sin(tick * 0.028 * (0.35 + size_roll) + phase);
        double base = 0.35 + constellations_hash(c->sky_seed, (i * 5) + 5) * 0.65;
        double alpha = ambience_clamp01((0.25 + 0.55 * base) * level * twinkle);
        double light = ambience_clamp01(0.58 + 0.36 * base * twinkle);
        struct ambience_rgba col = ambience_hsl_to_rgb(216 + (base - 0.5) * 24, 0.12 + 0.08 * base, light);
        ambience_paint_px_alpha(cv, x, y, col, alpha);
        if (size_roll > 0.94 && c->w >= 48 && c->h >= 28) {
            struct ambience_rgba halo = ambience_hsl_to_rgb(215, 0.1, 0.72);
            ambience_paint_px_alpha(cv, x + 1, y, halo, alpha * 0.22);
            ambience_paint_px_alpha(cv, x - 1, y, halo, alpha * 0.18);
        }
    }
}

// The figure's stars on the grid: scaled, turned and placed, kept a cell inside the edges.
static void constellations_screen_points(const struct constellations *c, const struct constellations_figure *f,
                                         struct constellations_point *out) {
    double cos_r = musl_cos(f->rotation);
    double sin_r = musl_sin(f->rotation);
    double cx = 0.5 + f->offset_x;
    double cy = 0.49 + f->offset_y;
    for (int i = 0; i < f->point_count; i++) {
        double x = (f->points[i].x - 0.5) * f->scale;
        double y = (f->points[i].y - 0.5) * f->scale;
        double rx = x * cos_r - y * sin_r;
        double ry = x * sin_r + y * cos_r;
        double sx = (cx + rx) * (double)ambience_imax(1, c->w - 1);
        double sy = (cy + ry) * (double)ambience_imax(1, c->h - 1);
        out[i] = (struct constellations_point){
            .x = constellations_clamp(sx, 1, (double)ambience_imax(1, c->w - 2)),
            .y = constellations_clamp(sy, 1, (double)ambience_imax(1, c->h - 2)),
        };
    }
}

static void constellations_line(struct ambience_canvas *cv, struct constellations_point a, struct constellations_point b,
                                struct ambience_rgba col, double alpha) {
    int steps = ambience_imax(1, (int)ceil(fmax(fabs(b.x - a.x), fabs(b.y - a.y)) * 1.35));
    for (int i = 0; i <= steps; i++) {
        double t = (double)i / (double)steps;
        int x = (int)round(a.x + (b.x - a.x) * t);
        int y = (int)round(a.y + (b.y - a.y) * t);
        ambience_paint_px_alpha(cv, x, y, col, alpha);
    }
}

static bool constellations_edge_ok(const struct constellations_figure *f, int i) {
    int a = f->edges[i][0];
    int b = f->edges[i][1];
    return a >= 0 && a < f->point_count && b >= 0 && b < f->point_count;
}

// The lines drawn so far along the figure's length, then its stars, brighter as it completes.
static void constellations_paint_figure(const struct constellations *c, struct ambience_canvas *cv,
                                        const struct constellations_figure *f) {
    if (f->point_count == 0) {
        return;
    }
    struct constellations_point points[constellations_max_points];
    constellations_screen_points(c, f, points);
    double shimmer = 0.0;
    if (f->shimmer_ticks > 0 && f->shimmer_total > 0) {
        shimmer = musl_sin(ambience_phase_progress(f->shimmer_total, f->shimmer_ticks) * AMBIENCE_PI) * c->settings.figure_shimmer;
    }
    struct ambience_rgba line_color = ambience_hsl_to_rgb(214, 0.2, ambience_clamp01(0.68 + 0.16 * shimmer));
    struct ambience_rgba star_color = ambience_hsl_to_rgb(46, 0.24, ambience_clamp01(0.86 + 0.08 * shimmer));
    double line_alpha = ambience_clamp01((0.52 + 0.18 * shimmer) * f->fade);

    double total_len = 0.0;
    double edge_lens[constellations_max_edges] = {0};
    for (int i = 0; i < f->edge_count; i++) {
        if (!constellations_edge_ok(f, i)) {
            continue;
        }
        struct constellations_point a = points[f->edges[i][0]];
        struct constellations_point b = points[f->edges[i][1]];
        edge_lens[i] = musl_hypot(b.x - a.x, b.y - a.y);
        total_len += edge_lens[i];
    }
    double remaining = total_len * ambience_clamp01(f->progress);
    for (int i = 0; i < f->edge_count; i++) {
        if (remaining <= 0) {
            break;
        }
        if (!constellations_edge_ok(f, i) || edge_lens[i] <= 0) {
            continue;
        }
        struct constellations_point a = points[f->edges[i][0]];
        struct constellations_point b = points[f->edges[i][1]];
        double portion = fmin(1, remaining / edge_lens[i]);
        struct constellations_point end = {.x = a.x + (b.x - a.x) * portion, .y = a.y + (b.y - a.y) * portion};
        constellations_line(cv, a, end, line_color, line_alpha);
        remaining -= edge_lens[i];
    }

    double point_alpha = ambience_clamp01((0.34 + 0.66 * f->progress) * f->fade);
    double tick = (double)c->tick;
    double seed_phase = (double)(f->seed % 97);
    for (int i = 0; i < f->point_count; i++) {
        double local = 1 + c->settings.twinkle * 0.16 * musl_sin(tick * 0.035 + (double)i * 1.7 + seed_phase);
        double alpha = ambience_clamp01(point_alpha * local);
        int x = (int)round(points[i].x);
        int y = (int)round(points[i].y);
        ambience_paint_px_alpha(cv, x, y, star_color, alpha);
        if (alpha > 0.72 && c->w >= 50 && c->h >= 30) {
            struct ambience_rgba halo = ambience_hsl_to_rgb(45, 0.18, 0.78);
            ambience_paint_px_alpha(cv, x + 1, y, halo, alpha * 0.24);
            ambience_paint_px_alpha(cv, x, y + 1, halo, alpha * 0.16);
        }
    }
}

// Painted afresh every call, as the Go's GridCopy is.
static const struct ambience_grid *constellations_frame(void *self) {
    struct constellations *c = self;
    if (c->grid.w != c->w || c->grid.h != c->h) {
        ambience_grid_resize(&c->grid, c->w, c->h);
    } else {
        ambience_grid_clear(&c->grid);
    }
    if (c->w <= 0 || c->h <= 0) {
        return &c->grid;
    }
    struct ambience_canvas cv = {.g = &c->grid, .w = c->w, .h = c->h, .tick = c->tick};
    constellations_paint_sky(c, &cv);
    if (c->has_figure) {
        constellations_paint_figure(c, &cv, &c->figure);
    }
    return &c->grid;
}

static bool constellations_trigger(void *self, str name) {
    struct constellations *c = self;
    if (str_eq(name, STR("intro"))) {
        constellations_start_intro(c);
    } else if (str_eq(name, STR("ending"))) {
        constellations_start_ending(c);
    } else if (str_eq(name, STR("figure-draw"))) {
        c->ended = false;
        c->ending_ticks = 0;
        c->intro_ticks = 0;
        c->quiet_ticks = 0;
        constellations_start_figure(c, "triggered");
    } else if (str_eq(name, STR("shimmer"))) {
        if (!c->has_figure) {
            c->ended = false;
            constellations_start_figure(c, "triggered");
        }
        constellations_start_shimmer(c, "triggered");
    } else if (str_eq(name, STR("dissolve"))) {
        if (c->has_figure) {
            constellations_start_dissolve(c, c->figure.dissolve_ticks);
            ambience_log_add(&c->log, c->tick, STR("dissolve"), "started (%s)", constellations_name(&c->figure));
        } else {
            c->quiet_ticks = constellations_quiet_ticks / 2;
            ambience_log_add(&c->log, c->tick, STR("dissolve"), "quiet sky");
        }
    } else if (str_eq(name, STR("quiet-sky"))) {
        c->has_figure = false;
        c->ending_ticks = 0;
        c->intro_ticks = 0;
        c->ended = false;
        c->quiet_ticks = constellations_quiet_ticks;
        ambience_log_add(&c->log, c->tick, STR("quiet-sky"), "cleared active figure");
    } else {
        return false;
    }
    return true;
}

static const void *constellations_get_settings(void *self) {
    struct constellations *c = self;
    return &c->settings;
}

static void constellations_configure(void *self, const void *settings) {
    struct constellations *c = self;
    memcpy(&c->settings, settings, sizeof c->settings);
}

static enum ambience_lifecycle constellations_lifecycle(void *self) {
    struct constellations *c = self;
    if (c->intro_ticks > 0) {
        return ambience_lifecycle_intro;
    }
    if (c->ending_ticks > 0) {
        return ambience_lifecycle_ending;
    }
    if (c->ended) {
        return ambience_lifecycle_ended;
    }
    return ambience_lifecycle_running;
}

// The Go's ConstellationsState and generator, as both the snapshot and the persisted state carry
// them. A figure carries its own stars and lines, as in the Go.
static void constellations_put(void *self, struct buf *out) {
    struct constellations *c = self;
    ambience_put_i64(out, c->tick);
    ambience_put_i32(out, c->intro_ticks);
    ambience_put_i32(out, c->intro_total);
    ambience_put_i32(out, c->ending_ticks);
    ambience_put_i32(out, c->ending_total);
    ambience_put_u8(out, c->ended);
    ambience_put_i32(out, c->quiet_ticks);
    ambience_put_u64(out, c->sky_seed);
    ambience_put_u8(out, c->has_figure);
    if (c->has_figure) {
        const struct constellations_figure *f = &c->figure;
        ambience_put_i32(out, f->set);
        ambience_put_i32(out, f->figure);
        ambience_put_u64(out, f->seed);
        ambience_put_f64(out, f->scale);
        ambience_put_f64(out, f->offset_x);
        ambience_put_f64(out, f->offset_y);
        ambience_put_f64(out, f->rotation);
        ambience_put_u32(out, (uint32_t)f->point_count);
        for (int i = 0; i < f->point_count; i++) {
            ambience_put_f64(out, f->points[i].x);
            ambience_put_f64(out, f->points[i].y);
        }
        ambience_put_u32(out, (uint32_t)f->edge_count);
        for (int i = 0; i < f->edge_count; i++) {
            ambience_put_i32(out, f->edges[i][0]);
            ambience_put_i32(out, f->edges[i][1]);
        }
        ambience_put_u8(out, f->phase);
        ambience_put_i32(out, f->phase_ticks);
        ambience_put_i32(out, f->phase_total);
        ambience_put_i32(out, f->draw_ticks);
        ambience_put_i32(out, f->hold_ticks);
        ambience_put_i32(out, f->dissolve_ticks);
        ambience_put_f64(out, f->progress);
        ambience_put_f64(out, f->fade);
        ambience_put_i32(out, f->shimmer_ticks);
        ambience_put_i32(out, f->shimmer_total);
    }
    ambience_put_u8(out, constellations_lifecycle(c));
    ambience_put_u64(out, c->rng.state);
}

// Reads what constellations_put wrote, applying it only when all of it was there. A figure with
// more stars or lines than any template has drops out. A missing sky seed is drawn before the
// generator is restored, as in the Go.
STATUS static enum status constellations_restore(void *self, struct ambience_wire *in, struct error *err) {
    (void)err;
    struct constellations *c = self;
    struct constellations next = *c;
    next.tick = ambience_get_i64(in);
    next.intro_ticks = ambience_imax(0, ambience_get_i32(in));
    next.intro_total = ambience_imax(0, ambience_get_i32(in));
    next.ending_ticks = ambience_imax(0, ambience_get_i32(in));
    next.ending_total = ambience_imax(0, ambience_get_i32(in));
    next.ended = ambience_get_u8(in) != 0;
    next.quiet_ticks = ambience_imax(0, ambience_get_i32(in));
    next.sky_seed = ambience_get_u64(in);
    next.has_figure = ambience_get_u8(in) != 0;
    if (next.has_figure) {
        struct constellations_figure *f = &next.figure;
        *f = (struct constellations_figure){0};
        f->set = ambience_get_i32(in);
        f->figure = ambience_get_i32(in);
        f->seed = ambience_get_u64(in);
        f->scale = ambience_get_f64(in);
        f->offset_x = ambience_get_f64(in);
        f->offset_y = ambience_get_f64(in);
        f->rotation = ambience_get_f64(in);
        size_t points = ambience_get_count(in, sizeof(double[2]));
        for (size_t i = 0; i < points; i++) {
            double x = ambience_get_f64(in);
            double y = ambience_get_f64(in);
            if (i < constellations_max_points) {
                f->points[i] = (struct constellations_point){x, y};
            }
        }
        size_t edges = ambience_get_count(in, sizeof(int32_t[2]));
        for (size_t i = 0; i < edges; i++) {
            int a = ambience_get_i32(in);
            int b = ambience_get_i32(in);
            if (i < constellations_max_edges) {
                f->edges[i][0] = a;
                f->edges[i][1] = b;
            }
        }
        f->point_count = (int)points;
        f->edge_count = (int)edges;
        uint8_t phase = ambience_get_u8(in);
        f->phase = phase < constellations_unknown ? phase : constellations_unknown;
        f->phase_ticks = ambience_get_i32(in);
        f->phase_total = ambience_get_i32(in);
        f->draw_ticks = ambience_get_i32(in);
        f->hold_ticks = ambience_get_i32(in);
        f->dissolve_ticks = ambience_get_i32(in);
        f->progress = ambience_get_f64(in);
        f->fade = ambience_get_f64(in);
        f->shimmer_ticks = ambience_get_i32(in);
        f->shimmer_total = ambience_get_i32(in);
        next.has_figure = points <= constellations_max_points && edges <= constellations_max_edges;
    }
    (void)ambience_get_u8(in); // the lifecycle: derived
    uint64_t state = ambience_get_u64(in);
    if (in->bad) {
        return status_ok; // the envelope's check says what was cut short
    }
    *c = next;
    if (c->sky_seed == 0) {
        c->sky_seed = ambience_rng_u64(&c->rng);
    }
    if (state != 0) {
        ambience_rng_set_state(&c->rng, state);
    }
    return status_ok;
}

static void constellations_entropy(void *self, int64_t delta) {
    struct constellations *c = self;
    ambience_rng_mix(&c->rng, delta);
}

static int64_t constellations_tick(void *self) {
    struct constellations *c = self;
    return c->tick;
}

static struct ambience_log *constellations_log(void *self) {
    struct constellations *c = self;
    return &c->log;
}

const struct ambience_effect_def ambience_constellations = {
    .name = AMBIENCE_S("constellations"),
    .ending_terminal = true,
    .bare_zero = true,
    .knobs = constellations_knobs,
    .knob_count = sizeof constellations_knobs / sizeof constellations_knobs[0],
    .settings_size = sizeof(struct constellations_settings),
    .size = sizeof(struct constellations),
    .settle = constellations_settle,
    .init = constellations_init,
    .drop = constellations_drop,
    .resize = constellations_resize,
    .step = constellations_step,
    .frame = constellations_frame,
    .trigger = constellations_trigger,
    .settings = constellations_get_settings,
    .configure = constellations_configure,
    .snapshot = constellations_put,
    .restore = constellations_restore,
    .persist = constellations_put,
    .restore_persisted = constellations_restore,
    .entropy = constellations_entropy,
    .tick = constellations_tick,
    .lifecycle = constellations_lifecycle,
    .log = constellations_log,
};
