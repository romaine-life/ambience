// The painter's core: every effect shown so far, the one on show stepped by its clock, and its
// frames painted into RGBA8 under the luminance cap (the Go's ambience-paint painter, without its
// stdin and stdout). One thread drives it: painter.c's, or a test's.
#include <string.h>

#include "ambience_internal.h"

// The ticks one frame steps at most, so a stall (the PC asleep) moves on instead of replaying
// minutes at once.
static constexpr int64_t paint_max_catch_up = AMBIENCE_TICK_RATE;
// The grid height an effect with no calibration of its own is drawn at: about a 16-bit game's
// screen, the meadow's art height, so a 1080-line window draws each cell 5x5.
static constexpr int paint_art_height = 216;

static size_t effect_index(const struct ambience_effect_def *def) {
    for (size_t i = 0; i < ambience_effects_len; i++) {
        if (ambience_effects[i] == def) {
            return i;
        }
    }
    fault("ambience: an effect outside the list");
}

void ambience_paint_init(struct ambience_paint *p, struct allocator *a, uint64_t seed, int fps) {
    *p = (struct ambience_paint){.a = a, .seed = seed, .fps = fps};
    p->scenes = ALLOC_ZEROED(a, struct ambience_scene, ambience_effects_len);
}

void ambience_paint_drop(struct ambience_paint *p) {
    for (size_t i = 0; i < ambience_effects_len; i++) {
        ambience_effect_drop(p->scenes[i].e);
    }
    ALLOC_DROP(p->a, p->scenes, ambience_effects_len);
    if (p->pixels != nullptr) {
        ALLOC_DROP(p->a, p->pixels, p->pixels_cap);
    }
    *p = (struct ambience_paint){0};
}

bool ambience_paint_moving(const struct ambience_paint *p) {
    return p->running && p->shown != nullptr;
}

void ambience_paint_grid(const struct ambience_paint *p, const struct ambience_effect_def *def, int *w, int *h,
                         int *scale) {
    int target = def->grid_height > 0 ? def->grid_height : paint_art_height;
    int s = (int)round((double)p->screen_h / (double)target);
    s = s < 1 ? 1 : s;
    *w = (p->screen_w + s - 1) / s;
    *h = (p->screen_h + s - 1) / s;
    *scale = s;
}

// Resizes a scene's simulation to the window's grid if the window changed.
static void paint_fit(struct ambience_paint *p, struct ambience_scene *s) {
    int w, h, scale;
    ambience_paint_grid(p, s->e->def, &w, &h, &scale);
    if (w != s->w || h != s->h) {
        ambience_effect_resize(s->e, w, h);
    }
    s->w = w;
    s->h = h;
    s->scale = scale;
}

static void paint_restart_clock(struct ambience_paint *p) {
    p->clock_start = p->now(p->now_ctx);
    p->ticks_owed = 0;
    p->frames_due = 0;
}

// FNV-1a, 64 bits: each effect's seed is the painter's mixed with its name's hash.
static uint64_t paint_fnv64a(str s) {
    uint64_t h = 14695981039346656037U;
    for (size_t i = 0; i < s.len; i++) {
        h ^= (uint8_t)s.ptr[i];
        h *= 1099511628211U;
    }
    return h;
}

// Puts the effect show named on screen once the window's size is known, making its simulation the
// first time, and paints it at once.
static void paint_make_wanted(struct ambience_paint *p) {
    if (p->wanted == nullptr || p->screen_w == 0) {
        return;
    }
    struct ambience_scene *s = &p->scenes[effect_index(p->wanted)];
    if (s->e == nullptr) {
        int w, h, scale;
        ambience_paint_grid(p, p->wanted, &w, &h, &scale);
        s->e = ambience_effect_new(p->a, p->wanted, w, h, (int64_t)(p->seed ^ paint_fnv64a(p->wanted->name)), nullptr);
        // A fresh-join effect starts from its intro, as a browser joining it does; the rest
        // start as built.
        if (p->wanted->fresh_join) {
            (void)p->wanted->trigger(s->e->self, STR("intro"));
        }
        s->w = w;
        s->h = h;
        s->scale = scale;
    }
    p->shown = s;
    paint_fit(p, s);
    paint_restart_clock(p);
    ambience_paint_emit(p);
}

void ambience_paint_size(struct ambience_paint *p, int w, int h) {
    if (w < 1 || h < 1) {
        return;
    }
    p->screen_w = w;
    p->screen_h = h;
    if (p->shown == nullptr) {
        paint_make_wanted(p);
        return;
    }
    // A held window resized gets one frame at its new size, painted from where it stands; it
    // still doesn't move.
    paint_fit(p, p->shown);
    ambience_paint_emit(p);
}

void ambience_paint_show(struct ambience_paint *p, const struct ambience_effect_def *def) {
    p->wanted = def;
    p->running = true;
    paint_make_wanted(p);
}

void ambience_paint_hold(struct ambience_paint *p) {
    p->running = false;
}

void ambience_paint_resume(struct ambience_paint *p) {
    if (p->running) {
        return;
    }
    p->running = true;
    if (p->shown != nullptr) {
        paint_restart_clock(p);
    }
}

uint64_t ambience_paint_next_frame_at(const struct ambience_paint *p) {
    return p->clock_start + (uint64_t)(p->frames_due + 1) * 1000U / (uint64_t)p->fps;
}

void ambience_paint_step(struct ambience_paint *p, int64_t n) {
    struct ambience_effect *e = p->shown->e;
    for (int64_t i = 0; i < n; i++) {
        e->def->step(e->self);
    }
    // Nobody reads the log here: it is the website's.
    ambience_log_clear(e->def->log(e->self));
}

void ambience_paint_advance(struct ambience_paint *p) {
    uint64_t elapsed = p->now(p->now_ctx) - p->clock_start;
    int64_t owed = (int64_t)(elapsed * (uint64_t)AMBIENCE_TICK_RATE / 1000U);
    int64_t steps = owed - p->ticks_owed;
    if (steps > paint_max_catch_up) {
        steps = paint_max_catch_up;
    }
    ambience_paint_step(p, steps);
    p->ticks_owed = owed;
    int64_t due = (int64_t)(elapsed * (uint64_t)p->fps / 1000U);
    p->frames_due = p->frames_due + 1 > due ? p->frames_due + 1 : due;
}

// A grid's filled cells written into px as opaque RGBA (the browser draws a cell's colour and
// ignores its alpha); an unfilled cell is left as it was, transparent unless a layer below
// filled it.
static void paint_grid_into(uint8_t *px, int w, int h, const struct ambience_grid *g) {
    for (int y = 0; y < h && y < g->h; y++) {
        for (int x = 0; x < w && x < g->w; x++) {
            const struct ambience_pixel *c = ambience_cell(g, x, y);
            if (!c->filled) {
                continue;
            }
            size_t i = (((size_t)y * (size_t)w) + (size_t)x) * 4;
            px[i] = c->c.r;
            px[i + 1] = c->c.g;
            px[i + 2] = c->c.b;
            px[i + 3] = 0xff;
        }
    }
}

void ambience_paint_emit(struct ambience_paint *p) {
    if (p->shown == nullptr) {
        return;
    }
    struct ambience_scene *s = p->shown;
    size_t n = (size_t)s->w * (size_t)s->h * 4;
    if (p->pixels_cap < n) {
        if (p->pixels != nullptr) {
            ALLOC_DROP(p->a, p->pixels, p->pixels_cap);
        }
        p->pixels = ALLOC(p->a, uint8_t, n);
        p->pixels_cap = n;
    }
    memset(p->pixels, 0, n);
    const struct ambience_effect_def *def = s->e->def;
    paint_grid_into(p->pixels, s->w, s->h, def->frame(s->e->self));
    if (def->overlay != nullptr) {
        paint_grid_into(p->pixels, s->w, s->h, def->overlay(s->e->self));
    }
    ambience_dim(p->pixels, n);
    if (p->publish != nullptr) {
        p->publish(p->publish_ctx, s->w, s->h, s->scale, p->pixels);
    }
}

// ---- the luminance cap

// sRGB bytes in linear light, once.
static double paint_linear_table[256];
static bool paint_linear_ready;

static void paint_linear_init(void) {
    if (paint_linear_ready) {
        return;
    }
    for (int i = 0; i < 256; i++) {
        double v = (double)i / 255;
        paint_linear_table[i] = v <= 0.04045 ? v / 12.92 : musl_pow((v + 0.055) / 1.055, 2.4);
    }
    paint_linear_ready = true;
}

double ambience_linear(uint8_t v) {
    paint_linear_init();
    return paint_linear_table[v];
}

double ambience_luminance(uint8_t r, uint8_t g, uint8_t b) {
    return (0.2126 * ambience_linear(r)) + (0.7152 * ambience_linear(g)) + (0.0722 * ambience_linear(b));
}

// Linear light back to an sRGB byte, rounded down so the pixel never ends up brighter than asked.
static uint8_t paint_encode(double v) {
    if (v <= 0.0031308) {
        v *= 12.92;
    } else {
        v = (1.055 * musl_pow(v, 1 / 2.4)) - 0.055;
    }
    double b = floor(v * 255);
    return (uint8_t)(b > 255 ? 255 : b < 0 ? 0 : b);
}

// Caps every pixel's luminance: a pixel at or over the cap has its linear RGB scaled down
// together, which keeps its hue, and one under it is left exactly as it is.
void ambience_dim(uint8_t *px, size_t len) {
    for (size_t i = 0; i + 3 < len; i += 4) {
        uint8_t r = px[i];
        uint8_t g = px[i + 1];
        uint8_t b = px[i + 2];
        double l = ambience_luminance(r, g, b);
        if (l < AMBIENCE_LUM_CAP) {
            continue;
        }
        double f = AMBIENCE_LUM_CAP * (1 - 1e-6) / l;
        px[i] = paint_encode(ambience_linear(r) * f);
        px[i + 1] = paint_encode(ambience_linear(g) * f);
        px[i + 2] = paint_encode(ambience_linear(b) * f);
    }
}
