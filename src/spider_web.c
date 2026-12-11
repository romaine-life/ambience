// Spider web: a dewy orb web of twelve spokes and seven rings against a sky gradient, its beads
// twinkling and now and then glinting, a small spider repositioning or wrapping a catch, and
// breezes bending the silk; an intro brings the light up, and the ending fades it to a held,
// still web (the Go's sim/spider_web.go).
#include <string.h>

#include "ambience_internal.h"

// The Go's spiderWebTicksPerSecond, spiderWebSpokes and spiderWebRings.
enum : uint8_t { sw_ticks_per_second = 60, sw_spokes = 12, sw_rings = 7, sw_max_droplets = sw_spokes * sw_rings };

// The lighting palettes, by the palette knob.
enum : uint8_t { sw_dawn, sw_moon, sw_autumn, sw_misty };

struct sw_settings {
    double droplet_shimmer, glint_rate, move_chance, web_sway;
    int palette, intro_dur, ending_dur;
};

#define SW_KNOB(store, field, key, ...) AMBIENCE_KNOB_AS(store, struct sw_settings, field, key, __VA_ARGS__)

static const struct ambience_knob sw_knobs[] = {
    SW_KNOB(double, glint_rate, "glintRate", "glint rate", spawn, "dew", float, 0.1, 1.8, 0.05, 0.75, "glint",
            "Dew bead density and autonomous glints per second."),
    SW_KNOB(double, droplet_shimmer, "dropletShimmer", "droplet shimmer", lever, "dew", float, 0.15, 2.5, 0.05, 1.0, "",
            "Continuous bead twinkle as light shifts across the web."),
    SW_KNOB(double, move_chance, "moveChance", "move chance", event, "spider", float, 0, 0.16, 0.002, 0.034, "reposition",
            "Per-second chance of a small spider reposition or catch wrap."),
    SW_KNOB(double, web_sway, "webSway", "web sway", event_mod, "breeze", float, 0, 1.8, 0.05, 0.55, "web-sway",
            "Strength of breeze gusts bending the silk and droplets."),
    SW_KNOB(int, palette, "palette", "palette", lever, "scene", int, 0, 3, 1, 0, "",
            "Lighting: 0 dawn dew, 1 moonlit silver, 2 autumn gold, 3 misty."),
    SW_KNOB(int, intro_dur, "introDur", "intro dur", spawn, "lifecycle", int, 30, 360, 10, 120, "intro",
            "Ticks spent catching first light before the web settles."),
    SW_KNOB(int, ending_dur, "endingDur", "ending dur", end, "lifecycle", int, 60, 720, 10, 240, "ending",
            "Ticks for the light to fade into a held still web."),
};

// A dew bead on a ring between two spokes.
struct sw_droplet {
    int ring, spoke;
    double offset, size, phase;
    int glint_ticks;
};

// The web's state first: the tests read it.
struct spider_web {
    int64_t tick;
    int droplet_count;
    struct sw_droplet droplets[sw_max_droplets];
    double spider_angle, spider_radius;
    double move_from_a, move_from_r, move_to_a, move_to_r;
    int move_ticks, move_total;
    int wrap_ticks, wrap_total;
    int intro_ticks, intro_total;
    int ending_ticks, ending_total;
    int sway_ticks, sway_total;
    double sway_amp, sway_dir;
    bool ended;
    struct allocator *a;
    int w, h;
    struct ambience_grid grid;
    struct ambience_rng rng;
    struct sw_settings settings;
    struct ambience_log log;
};

static void sw_settle(void *settings) {
    struct sw_settings *s = settings;
    if (s->droplet_shimmer <= 0) {
        s->droplet_shimmer = 1.0;
    }
    s->droplet_shimmer = fmax(0.15, fmin(2.5, s->droplet_shimmer));
    if (s->glint_rate <= 0) {
        s->glint_rate = 0.75;
    }
    s->glint_rate = fmax(0.08, fmin(1.8, s->glint_rate));
    if (s->move_chance <= 0) {
        s->move_chance = 0.034;
    }
    s->move_chance = fmax(0, fmin(0.16, s->move_chance));
    if (s->web_sway <= 0) {
        s->web_sway = 0.55;
    }
    s->web_sway = fmax(0, fmin(1.8, s->web_sway));
    s->palette = ambience_imax(sw_dawn, ambience_imin(sw_misty, s->palette));
    if (s->intro_dur <= 0) {
        s->intro_dur = 120;
    }
    s->intro_dur = ambience_imax(15, ambience_imin(360, s->intro_dur));
    if (s->ending_dur <= 0) {
        s->ending_dur = 240;
    }
    s->ending_dur = ambience_imax(30, ambience_imin(720, s->ending_dur));
}

static double sw_ring_norm(int ring) {
    return 0.17 + (double)(ring - 1) * 0.83 / (double)ambience_imax(1, sw_rings - 1);
}

static double sw_angle(int spoke) {
    return -AMBIENCE_PI / 2 + (double)spoke * 2 * AMBIENCE_PI / (double)sw_spokes;
}

static double sw_ease(double t) {
    t = ambience_clamp01(t);
    return t * t * (3 - 2 * t);
}

// From a toward b by t, the short way round.
static double sw_lerp_angle(double a, double b, double t) {
    double d = musl_fmod(b - a + AMBIENCE_PI * 3, AMBIENCE_PI * 2) - AMBIENCE_PI;
    return a + d * t;
}

// About a third of the web's beads at the lowest glint rate, three quarters at the highest.
static int sw_desired_droplets(const struct spider_web *e) {
    double norm = ambience_clamp01((e->settings.glint_rate - 0.1) / 1.7);
    double density = 0.34 + norm * 0.44;
    return (int)round((double)sw_max_droplets * density);
}

// Trims the beads to the glint rate's count, or hangs new ones where none hangs yet.
static void sw_reconcile(struct spider_web *e) {
    int target = ambience_imax(0, ambience_imin(sw_max_droplets, sw_desired_droplets(e)));
    if (e->droplet_count > target) {
        e->droplet_count = target;
        return;
    }
    bool used[sw_rings + 1][sw_spokes] = {0};
    for (int i = 0; i < e->droplet_count; i++) {
        const struct sw_droplet *d = &e->droplets[i];
        if (d->ring >= 1 && d->ring <= sw_rings && d->spoke >= 0 && d->spoke < sw_spokes) {
            used[d->ring][d->spoke] = true;
        }
    }
    while (e->droplet_count < target) {
        int ring = 0;
        int spoke = 0;
        for (int attempt = 0; attempt < 80; attempt++) {
            ring = 1 + ambience_rng_intn(&e->rng, sw_rings);
            spoke = ambience_rng_intn(&e->rng, sw_spokes);
            if (!used[ring][spoke]) {
                break;
            }
        }
        if (used[ring][spoke]) {
            for (int r = 1; r <= sw_rings && used[ring][spoke]; r++) {
                for (int s = 0; s < sw_spokes; s++) {
                    if (!used[r][s]) {
                        ring = r;
                        spoke = s;
                        break;
                    }
                }
            }
            if (used[ring][spoke]) {
                return;
            }
        }
        used[ring][spoke] = true;
        double offset = (ambience_rng_float(&e->rng) - 0.5) * 0.105;
        double size = 0.75 + ambience_rng_float(&e->rng) * 0.8;
        double phase = ambience_rng_float(&e->rng) * AMBIENCE_PI * 2;
        e->droplets[e->droplet_count++] =
            (struct sw_droplet){.ring = ring, .spoke = spoke, .offset = offset, .size = size, .phase = phase};
    }
}

// Where the spider is, part way along a move.
static void sw_spider_polar(const struct spider_web *e, double *angle, double *radius) {
    if (e->move_ticks <= 0 || e->move_total <= 0) {
        *angle = e->spider_angle;
        *radius = e->spider_radius;
        return;
    }
    double progress = sw_ease(1 - (double)e->move_ticks / (double)e->move_total);
    *angle = sw_lerp_angle(e->move_from_a, e->move_to_a, progress);
    *radius = e->move_from_r + (e->move_to_r - e->move_from_r) * progress;
}

struct sw_palette {
    struct ambience_rgba top, bottom, web, dew, glint, spider;
};

static struct sw_palette sw_palette_for(int palette) {
    switch (palette) {
    case sw_moon:
        return (struct sw_palette){
            .top = ambience_hsl_to_rgb(228, 0.26, 0.065),
            .bottom = ambience_hsl_to_rgb(206, 0.20, 0.14),
            .web = ambience_hsl_to_rgb(208, 0.16, 0.68),
            .dew = ambience_hsl_to_rgb(210, 0.20, 0.82),
            .glint = ambience_hsl_to_rgb(215, 0.08, 0.96),
            .spider = ambience_hsl_to_rgb(226, 0.12, 0.05),
        };
    case sw_autumn:
        return (struct sw_palette){
            .top = ambience_hsl_to_rgb(236, 0.20, 0.08),
            .bottom = ambience_hsl_to_rgb(34, 0.44, 0.23),
            .web = ambience_hsl_to_rgb(42, 0.18, 0.62),
            .dew = ambience_hsl_to_rgb(50, 0.52, 0.72),
            .glint = ambience_hsl_to_rgb(43, 0.85, 0.88),
            .spider = ambience_hsl_to_rgb(24, 0.26, 0.045),
        };
    case sw_misty:
        return (struct sw_palette){
            .top = ambience_hsl_to_rgb(192, 0.15, 0.13),
            .bottom = ambience_hsl_to_rgb(142, 0.12, 0.20),
            .web = ambience_hsl_to_rgb(178, 0.12, 0.64),
            .dew = ambience_hsl_to_rgb(174, 0.24, 0.74),
            .glint = ambience_hsl_to_rgb(168, 0.18, 0.92),
            .spider = ambience_hsl_to_rgb(196, 0.10, 0.055),
        };
    default:
        return (struct sw_palette){
            .top = ambience_hsl_to_rgb(210, 0.32, 0.095),
            .bottom = ambience_hsl_to_rgb(42, 0.40, 0.22),
            .web = ambience_hsl_to_rgb(205, 0.18, 0.62),
            .dew = ambience_hsl_to_rgb(188, 0.42, 0.72),
            .glint = ambience_hsl_to_rgb(48, 0.78, 0.86),
            .spider = ambience_hsl_to_rgb(218, 0.12, 0.045),
        };
    }
}

// c scaled by f, at least 0, held to a byte (the Go's scaleSpiderWebColor).
static struct ambience_rgba sw_scale(struct ambience_rgba c, double f) {
    f = fmax(0, f);
    return (struct ambience_rgba){
        .r = (uint8_t)fmin(255, (double)c.r * f),
        .g = (uint8_t)fmin(255, (double)c.g * f),
        .b = (uint8_t)fmin(255, (double)c.b * f),
        .a = 255,
    };
}

// How lit the web is: rising through the intro, sinking through the ending, dim once ended.
static double sw_visibility(const struct spider_web *e) {
    if (e->ended) {
        return 0.34;
    }
    double level = 1.0;
    if (e->intro_ticks > 0) {
        double p = 1 - (double)e->intro_ticks / (double)ambience_imax(1, e->intro_total);
        level = 0.12 + 0.88 * sw_ease(p);
    }
    if (e->ending_ticks > 0) {
        double p = (double)e->ending_ticks / (double)ambience_imax(1, e->ending_total);
        level = 0.28 + 0.72 * sw_ease(p);
    }
    return ambience_clamp01(level);
}

// The web's centre and radii on the grid.
struct sw_frame {
    double cx, cy, rx, ry, sway;
};

// A slow sideways drift, with a gust's swing on top while one blows.
static double sw_sway(const struct spider_web *e) {
    if (e->ended) {
        return 0;
    }
    double base = musl_sin((double)e->tick * 0.025) * e->settings.web_sway * 0.28;
    if (e->sway_ticks <= 0 || e->sway_total <= 0) {
        return base;
    }
    double p = 1 - (double)e->sway_ticks / (double)e->sway_total;
    double envelope = musl_sin(AMBIENCE_PI * p);
    double gust = musl_sin(p * AMBIENCE_PI * 2.8) * envelope * e->sway_amp * e->sway_dir;
    return base + gust;
}

// The point at radius r (of the web's) and angle, warped a little and bent by the sway, more
// toward the rim.
static void sw_point(const struct spider_web *e, const struct sw_frame *f, double r, double angle, double *x,
                     double *y) {
    double tick = e->ended ? 0.0 : (double)e->tick;
    double warp = 1 + 0.025 * musl_sin(angle * 3 + tick * 0.011);
    *x = f->cx + musl_cos(angle) * f->rx * r * warp + f->sway * r * r * 2.4;
    *y = f->cy + musl_sin(angle) * f->ry * r * (1 + 0.018 * musl_cos(angle * 2)) + f->sway * r * 0.35;
}

static void sw_line(struct ambience_canvas *cv, double x0, double y0, double x1, double y1, struct ambience_rgba c,
                    double alpha) {
    int steps = ambience_imax(1, (int)ceil(fmax(fabs(x1 - x0), fabs(y1 - y0)) * 1.35));
    for (int i = 0; i <= steps; i++) {
        double t = (double)i / (double)steps;
        int x = (int)round(x0 + (x1 - x0) * t);
        int y = (int)round(y0 + (y1 - y0) * t);
        ambience_paint_px_alpha(cv, x, y, c, alpha);
    }
}

static void sw_paint_droplets(const struct spider_web *e, struct ambience_canvas *cv, const struct sw_palette *pal,
                              const struct sw_frame *f, double level) {
    for (int i = 0; i < e->droplet_count; i++) {
        const struct sw_droplet *d = &e->droplets[i];
        if (d->ring < 1 || d->ring > sw_rings || d->spoke < 0 || d->spoke >= sw_spokes) {
            continue;
        }
        double x;
        double y;
        sw_point(e, f, sw_ring_norm(d->ring), sw_angle(d->spoke) + d->offset, &x, &y);
        double shimmer = 0.5 + 0.5 * musl_sin((double)e->tick * 0.065 * e->settings.droplet_shimmer + d->phase);
        if (e->ended) {
            shimmer = 0.18 + 0.12 * musl_sin(d->phase);
        }
        double alpha = (0.32 + 0.38 * shimmer) * level;
        double glint = 0.0;
        if (d->glint_ticks > 0) {
            double p = fmax(0, fmin(1, 1 - (double)d->glint_ticks / 52.0));
            glint = musl_sin(AMBIENCE_PI * p) * (0.70 + 0.25 * d->size) * level;
        }
        struct ambience_rgba main = ambience_mix(pal->dew, pal->glint, glint);
        int ix = (int)round(x);
        int iy = (int)round(y);
        ambience_paint_px_alpha(cv, ix, iy, main, fmin(1, alpha + glint));
        if (d->size > 1.18 || glint > 0.28) {
            struct ambience_rgba halo = sw_scale(pal->glint, 0.82);
            ambience_paint_px_alpha(cv, ix + 1, iy, halo, 0.18 * level + glint * 0.35);
            ambience_paint_px_alpha(cv, ix, iy - 1, halo, 0.12 * level + glint * 0.22);
        }
    }
}

// The spider: a short body with legs either side, and while it wraps a catch, the catch pulsing
// beside it on a strand.
static void sw_paint_spider(const struct spider_web *e, struct ambience_canvas *cv, const struct sw_palette *pal,
                            const struct sw_frame *f, double level) {
    double a;
    double r;
    sw_spider_polar(e, &a, &r);
    double x;
    double y;
    sw_point(e, f, r, a, &x, &y);
    int ix = (int)round(x);
    int iy = (int)round(y);
    struct ambience_rgba body = pal->spider;
    if (level < 0.75) {
        body = ambience_mix(body, pal->web, 0.22 * (1 - level));
    }
    ambience_paint_px(cv, ix, iy, body);
    ambience_paint_px(cv, ix, iy + 1, body);
    ambience_paint_px(cv, ix, iy - 1, ambience_mix(body, pal->web, 0.20));
    static const int legs[8][2] = {{-1, -1}, {-2, -1}, {1, -1}, {2, -1}, {-1, 1}, {-2, 1}, {1, 1}, {2, 1}};
    for (int i = 0; i < 8; i++) {
        ambience_paint_px_alpha(cv, ix + legs[i][0], iy + legs[i][1], body, 0.78 * level);
    }
    if (e->wrap_ticks > 0 && e->wrap_total > 0) {
        double p = 1 - (double)e->wrap_ticks / (double)e->wrap_total;
        double pulse = 0.45 + 0.55 * musl_sin(AMBIENCE_PI * 4 * p) * musl_sin(AMBIENCE_PI * p);
        struct ambience_rgba catch_ = ambience_mix(pal->dew, pal->glint, 0.45 + 0.35 * pulse);
        ambience_paint_px_alpha(cv, ix + 1, iy, catch_, 0.72 * level);
        ambience_paint_px_alpha(cv, ix + 1, iy + 1, catch_, 0.56 * level);
        ambience_paint_px_alpha(cv, ix + 2, iy, catch_, 0.38 * level);
        sw_line(cv, x, y, x + 2.2, y + 0.5, pal->web, 0.52 * level);
    }
}

// Paints the web afresh from the state (the Go paints after every step, trigger, resize,
// configure and restore).
static void sw_render(struct spider_web *e) {
    if (e->w <= 0 || e->h <= 0) {
        return;
    }
    struct ambience_canvas cv = {.g = &e->grid, .w = e->w, .h = e->h, .tick = e->tick};
    struct sw_palette pal = sw_palette_for(e->settings.palette);
    double level = sw_visibility(e);
    for (int y = 0; y < e->h; y++) {
        double t = e->h > 1 ? (double)y / (double)(e->h - 1) : 0.0;
        struct ambience_rgba bg = ambience_mix(pal.top, pal.bottom, t);
        if (e->ended) {
            bg = ambience_mix(bg, (struct ambience_rgba){0}, 0.36);
        }
        ambience_fill_rect(&cv, 0, y, e->w, 1, sw_scale(bg, 0.58 + 0.42 * level));
    }
    if (e->w < 3 || e->h < 3) {
        return;
    }
    struct sw_frame f = {
        .cx = (double)(e->w - 1) * 0.52,
        .cy = (double)(e->h - 1) * 0.47,
        .rx = fmax(3, (double)e->w * 0.46),
        .ry = fmax(3, (double)e->h * 0.44),
        .sway = sw_sway(e),
    };
    double line_alpha = 0.34 * level;
    if (e->ended) {
        line_alpha *= 0.74;
    }
    for (int s = 0; s < sw_spokes; s++) {
        double a = sw_angle(s);
        double x0;
        double y0;
        double x1;
        double y1;
        sw_point(e, &f, 0.05, a, &x0, &y0);
        sw_point(e, &f, 1.02, a, &x1, &y1);
        sw_line(&cv, x0, y0, x1, y1, pal.web, line_alpha);
    }
    for (int ring = 1; ring <= sw_rings; ring++) {
        double r = sw_ring_norm(ring);
        double alpha = line_alpha * (0.72 + 0.28 * (double)ring / sw_rings);
        double prev_x = 0;
        double prev_y = 0;
        double first_x = 0;
        double first_y = 0;
        for (int s = 0; s <= sw_spokes; s++) {
            double x;
            double y;
            sw_point(e, &f, r, sw_angle(s % sw_spokes), &x, &y);
            if (s == 0) {
                first_x = x;
                first_y = y;
            } else {
                sw_line(&cv, prev_x, prev_y, x, y, pal.web, alpha);
            }
            prev_x = x;
            prev_y = y;
        }
        sw_line(&cv, prev_x, prev_y, first_x, first_y, pal.web, alpha);
    }
    sw_paint_droplets(e, &cv, &pal, &f, level);
    sw_paint_spider(e, &cv, &pal, &f, level);
}

static void sw_init(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings) {
    struct spider_web *e = self;
    e->a = a;
    e->w = ambience_imax(1, w);
    e->h = ambience_imax(1, h);
    ambience_grid_init(&e->grid, a, e->w, e->h);
    e->rng = ambience_rng_new(seed);
    memcpy(&e->settings, settings, sizeof e->settings);
    ambience_log_init(&e->log, a);
    e->spider_angle = -AMBIENCE_PI / 2;
    e->spider_radius = 0.06;
    sw_reconcile(e);
    sw_render(e);
}

static void sw_drop(void *self) {
    struct spider_web *e = self;
    ambience_grid_drop(&e->grid);
    ambience_log_drop(&e->log);
}

// At least a cell each way, painted at once.
static void sw_resize(void *self, int w, int h) {
    struct spider_web *e = self;
    e->w = ambience_imax(1, w);
    e->h = ambience_imax(1, h);
    ambience_grid_resize(&e->grid, e->w, e->h);
    sw_render(e);
}

static void sw_configure(void *self, const void *settings) {
    struct spider_web *e = self;
    memcpy(&e->settings, settings, sizeof e->settings);
    sw_reconcile(e);
    sw_render(e);
}

static void sw_start_intro(struct spider_web *e) {
    e->ended = false;
    e->ending_ticks = 0;
    e->ending_total = 0;
    e->intro_ticks = e->settings.intro_dur;
    e->intro_total = e->settings.intro_dur;
    e->spider_radius = 0.06;
    e->spider_angle = -AMBIENCE_PI / 2;
    e->move_ticks = 0;
    e->move_total = 0;
    e->wrap_ticks = 0;
    e->wrap_total = 0;
    ambience_log_add(&e->log, e->tick, STR("intro"), "dew catches first light (dur=%d)", e->intro_ticks);
}

static void sw_start_ending(struct spider_web *e) {
    e->intro_ticks = 0;
    e->intro_total = 0;
    e->ending_ticks = e->settings.ending_dur;
    e->ending_total = e->settings.ending_dur;
    e->ended = false;
    ambience_log_add(&e->log, e->tick, STR("ending"), "light fading (dur=%d)", e->ending_ticks);
}

// One bead glints, or two at a high glint rate.
static void sw_start_glint(struct spider_web *e, const char *verb) {
    if (e->droplet_count == 0) {
        return;
    }
    int count = 1;
    if (e->settings.glint_rate > 1.15 && ambience_rng_float(&e->rng) < 0.55) {
        count = 2;
    }
    for (int i = 0; i < count; i++) {
        int idx = ambience_rng_intn(&e->rng, e->droplet_count);
        e->droplets[idx].glint_ticks = 22 + ambience_rng_intn(&e->rng, 30);
    }
    ambience_log_add(&e->log, e->tick, STR("glint"), "%s (%d bead)", verb, count);
}

// The spider heads back toward the hub from far out, or else out along a spoke.
static void sw_start_reposition(struct spider_web *e, const char *verb) {
    double a;
    double r;
    sw_spider_polar(e, &a, &r);
    e->move_from_a = a;
    e->move_from_r = r;
    if (r > 0.24 && ambience_rng_float(&e->rng) < 0.55) {
        e->move_to_r = 0.06 + ambience_rng_float(&e->rng) * 0.05;
        e->move_to_a = -AMBIENCE_PI / 2 + (ambience_rng_float(&e->rng) - 0.5) * 0.55;
    } else {
        int spoke = ambience_rng_intn(&e->rng, sw_spokes);
        e->move_to_a = sw_angle(spoke) + (ambience_rng_float(&e->rng) - 0.5) * 0.18;
        e->move_to_r = 0.10 + ambience_rng_float(&e->rng) * 0.23;
    }
    e->move_total = 80 + ambience_rng_intn(&e->rng, 80);
    e->move_ticks = e->move_total;
    ambience_log_add(&e->log, e->tick, STR("reposition"), "%s (dur=%d)", verb, e->move_total);
}

// The spider runs out to a catch near the rim and wraps it.
static void sw_start_wrap(struct spider_web *e, const char *verb) {
    double a;
    double r;
    sw_spider_polar(e, &a, &r);
    e->move_from_a = a;
    e->move_from_r = r;
    int spoke = ambience_rng_intn(&e->rng, sw_spokes);
    e->move_to_a = sw_angle(spoke) + (ambience_rng_float(&e->rng) - 0.5) * 0.16;
    e->move_to_r = 0.33 + ambience_rng_float(&e->rng) * 0.30;
    e->move_total = 70 + ambience_rng_intn(&e->rng, 65);
    e->move_ticks = e->move_total;
    e->wrap_total = 210 + ambience_rng_intn(&e->rng, 100);
    e->wrap_ticks = e->wrap_total;
    ambience_log_add(&e->log, e->tick, STR("wrap-catch"), "%s (wrap=%d)", verb, e->wrap_total);
}

static void sw_start_sway(struct spider_web *e, const char *verb) {
    e->sway_total = 90 + ambience_rng_intn(&e->rng, 150);
    e->sway_ticks = e->sway_total;
    e->sway_dir = ambience_rng_float(&e->rng) < 0.5 ? -1.0 : 1.0;
    e->sway_amp = (0.7 + ambience_rng_float(&e->rng) * 0.75) * e->settings.web_sway;
    ambience_log_add(&e->log, e->tick, STR("web-sway"), "%s (amp=%.2f)", verb, e->sway_amp);
}

static void sw_roll(struct spider_web *e) {
    const struct sw_settings *s = &e->settings;
    if (ambience_rng_float(&e->rng) < s->glint_rate / (double)sw_ticks_per_second) {
        sw_start_glint(e, "started");
    }
    if (e->move_ticks <= 0 && e->wrap_ticks <= 0 &&
        ambience_rng_float(&e->rng) < s->move_chance / (double)sw_ticks_per_second) {
        if (ambience_rng_float(&e->rng) < 0.25) {
            sw_start_wrap(e, "started");
        } else {
            sw_start_reposition(e, "started");
        }
    }
    if (e->sway_ticks <= 0 && s->web_sway > 0 && ambience_rng_float(&e->rng) < 0.00005 * s->web_sway) {
        sw_start_sway(e, "started");
    }
}

// Counts a timer down by a tick; true when it has just run out.
static bool sw_count_down(int *ticks) {
    if (*ticks <= 0) {
        return false;
    }
    (*ticks)--;
    return *ticks == 0;
}

static void sw_step(void *self) {
    struct spider_web *e = self;
    e->tick++;
    if (e->ended) {
        sw_render(e);
        return;
    }
    for (int i = 0; i < e->droplet_count; i++) {
        if (e->droplets[i].glint_ticks > 0) {
            e->droplets[i].glint_ticks--;
        }
    }
    if (sw_count_down(&e->intro_ticks)) {
        e->intro_total = 0;
    }
    if (sw_count_down(&e->sway_ticks)) {
        e->sway_total = 0;
        e->sway_amp = 0;
        e->sway_dir = 0;
    }
    if (sw_count_down(&e->move_ticks)) {
        e->spider_angle = e->move_to_a;
        e->spider_radius = e->move_to_r;
        e->move_total = 0;
    }
    if (sw_count_down(&e->wrap_ticks)) {
        e->wrap_total = 0;
    }
    if (sw_count_down(&e->ending_ticks)) {
        e->ending_total = 0;
        e->move_ticks = 0;
        e->move_total = 0;
        e->wrap_ticks = 0;
        e->wrap_total = 0;
        e->sway_ticks = 0;
        e->sway_total = 0;
        for (int i = 0; i < e->droplet_count; i++) {
            e->droplets[i].glint_ticks = 0;
        }
        e->ended = true;
        ambience_log_add(&e->log, e->tick, STR("ending"), "web stilled");
    }
    if (!e->ended && e->ending_ticks == 0) {
        sw_roll(e);
    }
    sw_render(e);
}

static const struct ambience_grid *sw_frame(void *self) {
    struct spider_web *e = self;
    return &e->grid;
}

// The web's own events, refused once it has ended.
static bool sw_web_event(struct spider_web *e, str name) {
    if (e->ended) {
        return false;
    }
    if (str_eq(name, STR("glint"))) {
        sw_start_glint(e, "triggered");
    } else if (str_eq(name, STR("reposition"))) {
        sw_start_reposition(e, "triggered");
    } else if (str_eq(name, STR("wrap-catch"))) {
        sw_start_wrap(e, "triggered");
    } else if (str_eq(name, STR("web-sway"))) {
        sw_start_sway(e, "triggered");
    } else {
        return false;
    }
    return true;
}

static bool sw_trigger(void *self, str name) {
    struct spider_web *e = self;
    if (str_eq(name, STR("intro"))) {
        sw_start_intro(e);
    } else if (str_eq(name, STR("ending"))) {
        sw_start_ending(e);
    } else if (!sw_web_event(e, name)) {
        return false;
    }
    sw_render(e);
    return true;
}

static const void *sw_get_settings(void *self) {
    struct spider_web *e = self;
    return &e->settings;
}

static enum ambience_lifecycle sw_lifecycle(void *self) {
    struct spider_web *e = self;
    if (e->intro_ticks > 0) {
        return ambience_lifecycle_intro;
    }
    if (e->ending_ticks > 0) {
        return ambience_lifecycle_ending;
    }
    if (e->ended) {
        return ambience_lifecycle_ended;
    }
    return ambience_lifecycle_running;
}

// The bytes a bead takes on the wire.
static constexpr size_t sw_droplet_wire_bytes = sizeof(int32_t[3]) + sizeof(double[3]);

// The Go's SpiderWebSnapshot, as both the snapshot and the persisted state carry it.
static void sw_put(void *self, struct buf *out) {
    struct spider_web *e = self;
    ambience_put_i64(out, e->tick);
    ambience_put_u8(out, sw_lifecycle(e));
    ambience_put_u32(out, (uint32_t)e->droplet_count);
    for (int i = 0; i < e->droplet_count; i++) {
        const struct sw_droplet *d = &e->droplets[i];
        ambience_put_i32(out, d->ring);
        ambience_put_i32(out, d->spoke);
        ambience_put_f64(out, d->offset);
        ambience_put_f64(out, d->size);
        ambience_put_f64(out, d->phase);
        ambience_put_i32(out, d->glint_ticks);
    }
    ambience_put_f64(out, e->spider_angle);
    ambience_put_f64(out, e->spider_radius);
    ambience_put_f64(out, e->move_from_a);
    ambience_put_f64(out, e->move_from_r);
    ambience_put_f64(out, e->move_to_a);
    ambience_put_f64(out, e->move_to_r);
    ambience_put_i32(out, e->move_ticks);
    ambience_put_i32(out, e->move_total);
    ambience_put_i32(out, e->wrap_ticks);
    ambience_put_i32(out, e->wrap_total);
    ambience_put_i32(out, e->intro_ticks);
    ambience_put_i32(out, e->intro_total);
    ambience_put_i32(out, e->ending_ticks);
    ambience_put_i32(out, e->ending_total);
    ambience_put_i32(out, e->sway_ticks);
    ambience_put_i32(out, e->sway_total);
    ambience_put_f64(out, e->sway_amp);
    ambience_put_f64(out, e->sway_dir);
    ambience_put_u8(out, e->ended);
    ambience_put_u64(out, e->rng.state);
}

// Reads what sw_put wrote, applying it only when all of it was there. Missing totals are filled
// in, the beads are brought to the glint rate's count from the generator before the generator is
// restored (as in the Go), and the web is painted. Beads past the most a web holds drop out, as
// the count would trim them.
STATUS static enum status sw_restore(void *self, struct ambience_wire *in, struct error *err) {
    (void)err;
    struct spider_web *e = self;
    struct spider_web next = *e;
    next.tick = ambience_get_i64(in);
    (void)ambience_get_u8(in); // the lifecycle: derived
    size_t n = ambience_get_count(in, sw_droplet_wire_bytes);
    next.droplet_count = 0;
    for (size_t i = 0; i < n; i++) {
        struct sw_droplet d;
        d.ring = ambience_get_i32(in);
        d.spoke = ambience_get_i32(in);
        d.offset = ambience_get_f64(in);
        d.size = ambience_get_f64(in);
        d.phase = ambience_get_f64(in);
        d.glint_ticks = ambience_get_i32(in);
        if (next.droplet_count < sw_max_droplets) {
            next.droplets[next.droplet_count++] = d;
        }
    }
    next.spider_angle = ambience_get_f64(in);
    next.spider_radius = ambience_get_f64(in);
    next.move_from_a = ambience_get_f64(in);
    next.move_from_r = ambience_get_f64(in);
    next.move_to_a = ambience_get_f64(in);
    next.move_to_r = ambience_get_f64(in);
    next.move_ticks = ambience_get_i32(in);
    next.move_total = ambience_get_i32(in);
    next.wrap_ticks = ambience_get_i32(in);
    next.wrap_total = ambience_get_i32(in);
    next.intro_ticks = ambience_get_i32(in);
    next.intro_total = ambience_get_i32(in);
    next.ending_ticks = ambience_get_i32(in);
    next.ending_total = ambience_get_i32(in);
    next.sway_ticks = ambience_get_i32(in);
    next.sway_total = ambience_get_i32(in);
    next.sway_amp = ambience_get_f64(in);
    next.sway_dir = ambience_get_f64(in);
    next.ended = ambience_get_u8(in) != 0;
    uint64_t state = ambience_get_u64(in);
    if (in->bad) {
        return status_ok; // the envelope's check says what was cut short
    }
    *e = next;
    if (e->spider_radius == 0) {
        e->spider_radius = 0.06;
    }
    if (e->intro_ticks > 0 && e->intro_total <= 0) {
        e->intro_total = e->settings.intro_dur;
    }
    if (e->ending_ticks > 0 && e->ending_total <= 0) {
        e->ending_total = e->settings.ending_dur;
    }
    if (e->sway_ticks > 0 && e->sway_total <= 0) {
        e->sway_total = e->sway_ticks;
    }
    if (e->move_ticks > 0 && e->move_total <= 0) {
        e->move_total = e->move_ticks;
    }
    sw_reconcile(e);
    if (state != 0) {
        ambience_rng_set_state(&e->rng, state);
    }
    sw_render(e);
    return status_ok;
}

static void sw_entropy(void *self, int64_t delta) {
    struct spider_web *e = self;
    ambience_rng_mix(&e->rng, delta);
}

static int64_t sw_tick(void *self) {
    struct spider_web *e = self;
    return e->tick;
}

static struct ambience_log *sw_log(void *self) {
    struct spider_web *e = self;
    return &e->log;
}

const struct ambience_effect_def ambience_spider_web = {
    .name = AMBIENCE_S("spider-web"),
    .ending_terminal = true,
    .bare_zero = true,
    .knobs = sw_knobs,
    .knob_count = sizeof sw_knobs / sizeof sw_knobs[0],
    .settings_size = sizeof(struct sw_settings),
    .size = sizeof(struct spider_web),
    .settle = sw_settle,
    .init = sw_init,
    .drop = sw_drop,
    .resize = sw_resize,
    .step = sw_step,
    .frame = sw_frame,
    .trigger = sw_trigger,
    .settings = sw_get_settings,
    .configure = sw_configure,
    .snapshot = sw_put,
    .restore = sw_restore,
    .persist = sw_put,
    .restore_persisted = sw_restore,
    .entropy = sw_entropy,
    .tick = sw_tick,
    .lifecycle = sw_lifecycle,
    .log = sw_log,
};
