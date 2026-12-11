// What the procedural effects share: named timers and values beside the tick and generator, their
// state on the wire, and painting a frame from nothing each time it's asked for (the Go's
// sim/proc_helpers.go and the helpers of sim/procedural_renderers.go).
#include "ambience_internal.h"

void ambience_proc_init(struct ambience_proc *p, struct allocator *a, int w, int h, int64_t seed) {
    *p = (struct ambience_proc){.a = a, .rng = ambience_rng_new(seed)};
    ambience_grid_init(&p->grid, a, w, h);
    ambience_log_init(&p->log, a);
}

void ambience_proc_drop(struct ambience_proc *p) {
    ambience_grid_drop(&p->grid);
    ambience_log_drop(&p->log);
}

void ambience_proc_resize(struct ambience_proc *p, int w, int h) {
    if (w != p->grid.w || h != p->grid.h) {
        ambience_grid_resize(&p->grid, w, h);
    }
}

void ambience_proc_advance(struct ambience_proc *p) {
    p->tick++;
    for (int i = 0; i < AMBIENCE_PROC_SLOTS; i++) {
        if (p->timers[i] > 0) {
            p->timers[i]--;
        }
    }
}

void ambience_proc_set(struct ambience_proc *p, int slot, double v) {
    p->values[slot] = v;
    p->has_value |= 1U << (unsigned)slot;
}

void ambience_proc_unset(struct ambience_proc *p, int slot) {
    p->values[slot] = 0;
    p->has_value &= ~(1U << (unsigned)slot);
}

double ambience_proc_value(const struct ambience_proc *p, int slot, double fallback) {
    return (p->has_value & (1U << (unsigned)slot)) != 0 ? p->values[slot] : fallback;
}

void ambience_proc_put(const struct ambience_proc *p, enum ambience_lifecycle l, struct buf *out) {
    ambience_put_i64(out, p->tick);
    ambience_put_u8(out, (uint8_t)l);
    for (int i = 0; i < AMBIENCE_PROC_SLOTS; i++) {
        ambience_put_i32(out, p->timers[i]);
    }
    ambience_put_u32(out, p->has_value);
    for (int i = 0; i < AMBIENCE_PROC_SLOTS; i++) {
        ambience_put_f64(out, p->values[i]);
    }
    ambience_put_u64(out, p->rng.state);
}

void ambience_proc_get(struct ambience_proc *p, struct ambience_wire *in) {
    int64_t tick = ambience_get_i64(in);
    (void)ambience_get_u8(in);
    int32_t timers[AMBIENCE_PROC_SLOTS];
    for (int i = 0; i < AMBIENCE_PROC_SLOTS; i++) {
        timers[i] = ambience_get_i32(in);
    }
    uint32_t has = ambience_get_u32(in);
    double values[AMBIENCE_PROC_SLOTS];
    for (int i = 0; i < AMBIENCE_PROC_SLOTS; i++) {
        values[i] = ambience_get_f64(in);
    }
    uint64_t state = ambience_get_u64(in);
    if (in->bad) {
        return; // the envelope's check says what was cut short
    }
    p->tick = tick;
    for (int i = 0; i < AMBIENCE_PROC_SLOTS; i++) {
        p->timers[i] = timers[i];
        p->values[i] = values[i];
    }
    p->has_value = has;
    if (state != 0) {
        ambience_rng_set_state(&p->rng, state);
    }
}

void ambience_proc_drop_self(void *self) {
    ambience_proc_drop(self);
}

void ambience_proc_resize_self(void *self, int w, int h) {
    ambience_proc_resize(self, w, h);
}

STATUS enum status ambience_proc_get_self(void *self, struct ambience_wire *in, struct error *err) {
    (void)err; // the envelope's check says what was cut short
    ambience_proc_get(self, in);
    return status_ok;
}

void ambience_proc_entropy_self(void *self, int64_t delta) {
    struct ambience_proc *p = self;
    ambience_rng_mix(&p->rng, delta);
}

int64_t ambience_proc_tick_self(void *self) {
    const struct ambience_proc *p = self;
    return p->tick;
}

struct ambience_log *ambience_proc_log_self(void *self) {
    struct ambience_proc *p = self;
    return &p->log;
}

int ambience_proc_int(double v) {
    return (int)round(v);
}

int ambience_proc_ending_total(double dur, double linger) {
    int d = ambience_proc_int(dur);
    int total = d + ambience_imax(0, ambience_proc_int(linger));
    return total < 1 ? ambience_imax(1, d) : total;
}

double ambience_knob_default(const struct ambience_knob *knobs, size_t count, size_t offset) {
    for (size_t i = 0; i < count; i++) {
        if (knobs[i].offset == offset) {
            return knobs[i].def;
        }
    }
    return 0;
}

int ambience_jitter_int(struct ambience_rng *rng, int base, double spread) {
    double f = (double)base * (1 + (spread * ((ambience_rng_float(rng) * 2) - 1)));
    int n = (int)round(f);
    return n < 1 ? 1 : n;
}

// ---- painting

struct ambience_canvas ambience_canvas_over(struct ambience_proc *p) {
    ambience_grid_clear(&p->grid);
    return (struct ambience_canvas){.g = &p->grid, .w = p->grid.w, .h = p->grid.h, .tick = p->tick, .seed = p->rng.state};
}

double ambience_canvas_hash(const struct ambience_canvas *c, int i) {
    double x = musl_sin((((double)(c->seed % 1000003) * 0.000001) + ((double)i * 12.9898)) * 43758.5453);
    return x - floor(x);
}

void ambience_paint_max(struct ambience_grid *g, int row, int col, struct ambience_rgba c) {
    if (row < 0 || row >= g->h || col < 0 || col >= g->w) {
        return;
    }
    if (c.r == 0 && c.g == 0 && c.b == 0) {
        return;
    }
    struct ambience_pixel *px = ambience_cell(g, col, row);
    if (!px->filled) {
        *px = (struct ambience_pixel){.filled = true, .c = c};
        return;
    }
    px->c.r = c.r > px->c.r ? c.r : px->c.r;
    px->c.g = c.g > px->c.g ? c.g : px->c.g;
    px->c.b = c.b > px->c.b ? c.b : px->c.b;
    px->c.a = 255;
}

bool ambience_unset(double v) {
    return v == 0 && !signbit(v);
}

double ambience_kept_zero(double v) {
    return v == 0 ? -0.0 : v;
}

double ambience_clamp01(double v) {
    if (v < 0) {
        return 0;
    }
    if (v > 1) {
        return 1;
    }
    return v;
}

static struct ambience_rgba opaque(struct ambience_rgba c) {
    return (struct ambience_rgba){c.r, c.g, c.b, 255};
}

void ambience_blend(struct ambience_canvas *c, int x, int y, struct ambience_rgba col, double alpha) {
    alpha = ambience_clamp01(alpha);
    if (alpha <= 0) {
        return;
    }
    struct ambience_pixel *px = ambience_cell(c->g, x, y);
    if (alpha >= 1 || !px->filled) {
        *px = (struct ambience_pixel){.filled = true, .c = opaque(col)};
        return;
    }
    struct ambience_rgba prev = px->c;
    px->c = (struct ambience_rgba){
        .r = (uint8_t)(((double)prev.r * (1 - alpha)) + ((double)col.r * alpha) + 0.5),
        .g = (uint8_t)(((double)prev.g * (1 - alpha)) + ((double)col.g * alpha) + 0.5),
        .b = (uint8_t)(((double)prev.b * (1 - alpha)) + ((double)col.b * alpha) + 0.5),
        .a = 255,
    };
}

void ambience_fill_rect_alpha(struct ambience_canvas *c, int x0, int y0, int w, int h, struct ambience_rgba col,
                              double alpha) {
    alpha = ambience_clamp01(alpha);
    if (alpha <= 0) {
        return;
    }
    int xa = ambience_imax(0, x0);
    int xb = ambience_imin(c->w, x0 + w);
    if (xa >= xb) {
        return;
    }
    struct ambience_pixel solid = {.filled = true, .c = opaque(col)};
    for (int y = ambience_imax(0, y0); y < ambience_imin(c->h, y0 + h); y++) {
        for (int x = xa; x < xb; x++) {
            if (alpha >= 1) {
                *ambience_cell(c->g, x, y) = solid;
            } else {
                ambience_blend(c, x, y, col, alpha);
            }
        }
    }
}

void ambience_fill_rect(struct ambience_canvas *c, int x0, int y0, int w, int h, struct ambience_rgba col) {
    ambience_fill_rect_alpha(c, x0, y0, w, h, col, 1);
}

void ambience_paint_px_alpha(struct ambience_canvas *c, int x, int y, struct ambience_rgba col, double alpha) {
    if (y < 0 || y >= c->h || x < 0 || x >= c->w) {
        return;
    }
    ambience_blend(c, x, y, col, alpha);
}

void ambience_paint_px(struct ambience_canvas *c, int x, int y, struct ambience_rgba col) {
    ambience_paint_px_alpha(c, x, y, col, 1);
}

double ambience_mod_small(double v, double m) {
    if (v >= 0 && v < m) {
        return v;
    }
    if (v >= m && v < 2 * m) {
        return v - m;
    }
    if (v >= 2 * m && v < 3 * m) {
        return v - (2 * m);
    }
    return musl_fmod(v, m);
}

double ambience_positive_mod(double v, double m) {
    if (m == 0) {
        return 0;
    }
    return musl_fmod(musl_fmod(v, m) + m, m);
}

static uint8_t channel(double v) {
    return (uint8_t)round(ambience_clamp01(v) * 255);
}

struct ambience_rgba ambience_hsl_to_rgb(double h, double s, double l) {
    double c = (1 - fabs((2 * l) - 1)) * s;
    double hp = h / 60;
    double x = c * (1 - fabs(ambience_mod_small(hp, 2) - 1));
    double rp = 0;
    double gp = 0;
    double bp = 0;
    if (hp < 1) {
        rp = c;
        gp = x;
    } else if (hp < 2) {
        rp = x;
        gp = c;
    } else if (hp < 3) {
        gp = c;
        bp = x;
    } else if (hp < 4) {
        gp = x;
        bp = c;
    } else if (hp < 5) {
        rp = x;
        bp = c;
    } else {
        rp = c;
        bp = x;
    }
    double m = l - (c / 2);
    return (struct ambience_rgba){channel(rp + m), channel(gp + m), channel(bp + m), 255};
}

struct ambience_rgba ambience_hsl(double hue, double sat, double light) {
    return ambience_hsl_to_rgb(ambience_mod_small(hue + 360, 360), ambience_clamp01(sat), ambience_clamp01(light));
}

struct ambience_rgba ambience_mix(struct ambience_rgba a, struct ambience_rgba b, double t) {
    t = ambience_clamp01(t);
    return (struct ambience_rgba){
        .r = (uint8_t)(((double)a.r * (1 - t)) + ((double)b.r * t) + 0.5),
        .g = (uint8_t)(((double)a.g * (1 - t)) + ((double)b.g * t) + 0.5),
        .b = (uint8_t)(((double)a.b * (1 - t)) + ((double)b.b * t) + 0.5),
        .a = 255,
    };
}

void ambience_vertical_gradient(struct ambience_canvas *c, struct ambience_rgba top, struct ambience_rgba bottom) {
    for (int y = 0; y < c->h; y++) {
        double t = c->h > 1 ? (double)y / (double)(c->h - 1) : 0.0;
        ambience_fill_rect(c, 0, y, c->w, 1, ambience_mix(top, bottom, t));
    }
}

double ambience_phase_progress(int total, int left) {
    if (left <= 1 || total <= 1) {
        return 1;
    }
    int elapsed = total - left;
    if (elapsed <= 0) {
        return 0;
    }
    return ambience_clamp01((double)elapsed / (double)ambience_imax(1, total - 1));
}

void ambience_star_speckles(struct ambience_canvas *c, double density, struct ambience_rgba col, int max_y) {
    int rows = ambience_imax(1, max_y);
    int count = (int)((double)(c->w * rows) * density);
    for (int i = 0; i < count; i++) {
        int x = (int)(ambience_canvas_hash(c, 12000 + i) * (double)c->w);
        int y = (int)(ambience_canvas_hash(c, 14000 + i) * (double)rows);
        ambience_paint_px(c, x, y, col);
    }
}
