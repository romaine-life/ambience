// Lava lamp: a dim bottle on a warm base, holding a handful of viscous blobs that rest on the base,
// detach and rise, flatten against the top, sink, merge and split. The intro warms the bottle and
// sends a first blob up; the ending cools it until every blob rests on a faint glow (the Go's
// sim/lava_lamp.go).
#include <float.h>
#include <string.h>

#include "ambience_internal.h"

struct ll_settings {
    int intro_dur, intro_first;
    int ending_dur, ending_settle;
    double ending_glow;
    int min_blobs, max_blobs;
    double blob_min, blob_max;
    int detach_every, surface_hold;
    double merge_dist, split_min;
    double rise, fall, drift, viscosity;
    double hue, hue_sp, sat, liquid_light, blob_light, glass_light, heat_glow;
    double blob_rise_p, merge_p, split_p, surface_pop_p, quiet_flow_p;
    int quiet_dur;
    double quiet_mult;
};

#define LL_KNOB(store, field, key, ...) AMBIENCE_KNOB_AS(store, struct ll_settings, field, key, __VA_ARGS__)

static const struct ambience_knob ll_knobs[] = {
    LL_KNOB(int, intro_dur, "intro_dur", "intro dur", spawn, "introduction", int, 30, 520, 10, 180, "intro",
            "Ticks spent warming the bottle from dim glass into steady flow."),
    LL_KNOB(int, intro_first, "intro_first", "first blob", spawn, "introduction", int, 5, 220, 5, 55, "",
            "Delay before the first blob detaches during the intro."),
    LL_KNOB(int, ending_dur, "ending_dur", "ending dur", end, "ending", int, 40, 520, 10, 170, "ending",
            "Ticks spent fading the heat source and liquid glow."),
    LL_KNOB(int, ending_settle, "ending_settle", "settle", end, "ending", int, 40, 620, 10, 190, "",
            "Extra ticks for in-flight blobs to sink back to the base."),
    LL_KNOB(double, ending_glow, "ending_glow", "residual", end, "ending", float, 0, 0.35, 0.01, 0.08, "",
            "Residual base glow held after the terminal ending settles."),
    LL_KNOB(int, min_blobs, "min_blobs", "min blobs", lever, "rhythm", int, 2, 6, 1, 3, "",
            "Minimum blob count kept in the lamp."),
    LL_KNOB(int, max_blobs, "max_blobs", "max blobs", lever, "rhythm", int, 3, 8, 1, 5, "",
            "Maximum blob count before merges become likely."),
    LL_KNOB(double, blob_min, "blob_min", "blob min", spawn, "shape", float, 3.8, 8.2, 0.1, 5.1, "",
            "Smallest blob radius in grid cells."),
    LL_KNOB(double, blob_max, "blob_max", "blob max", spawn, "shape", float, 7, 15, 0.1, 10.6, "",
            "Largest ordinary blob radius before split events become readable."),
    LL_KNOB(int, detach_every, "detach_every", "detach every", lever, "rhythm", int, 80, 720, 10, 220, "",
            "Typical rest ticks before a base blob slowly detaches and rises."),
    LL_KNOB(int, surface_hold, "surface_hold", "surface hold", event_mod, "surface-pop", int, 12, 140, 4, 48, "",
            "Ticks a blob spends flattened against the top before sinking."),
    LL_KNOB(double, merge_dist, "merge_dist", "merge dist", event_mod, "blob-merge", float, 0.55, 1.35, 0.01, 0.86, "",
            "Distance multiplier used to decide whether adjacent blobs can merge."),
    LL_KNOB(double, split_min, "split_min", "split min", event_mod, "blob-split", float, 6, 16, 0.1, 8.2, "",
            "Minimum radius for a blob to split into two slower blobs."),
    LL_KNOB(double, rise, "rise", "rise speed", lever, "motion", float, 0.018, 0.16, 0.002, 0.058, "",
            "Upward rows per tick for warm rising blobs."),
    LL_KNOB(double, fall, "fall", "fall speed", lever, "motion", float, 0.014, 0.13, 0.002, 0.043, "",
            "Downward rows per tick for cooling sinking blobs."),
    LL_KNOB(double, drift, "drift", "drift", lever, "motion", float, 0.01, 0.45, 0.01, 0.10, "",
            "Slow sideways wander applied inside the bottle silhouette."),
    LL_KNOB(double, viscosity, "viscosity", "viscosity", lever, "motion", float, 0.012, 0.12, 0.002, 0.038, "",
            "How slowly blob velocity eases toward the current rise or sink speed."),
    LL_KNOB(double, hue, "hue", "hue", lever, "palette", float, 4, 165, 1, 7, "",
            "Scene palette knob: red, blue, green, or in-between goo colors."),
    LL_KNOB(double, hue_sp, "hue_sp", "hue spread", spawn, "palette", float, 0, 34, 1, 8, "",
            "Per-blob hue variation around the main palette color."),
    LL_KNOB(double, sat, "sat", "saturation", lever, "palette", float, 0.25, 1, 0.01, 0.88, "",
            "Saturation of blobs, base heat, and liquid tint."),
    LL_KNOB(double, liquid_light, "liquid_light", "liquid", lever, "palette", float, 0.03, 0.28, 0.01, 0.10, "",
            "Dark liquid lightness inside the glass bottle."),
    LL_KNOB(double, blob_light, "blob_light", "blob light", lever, "palette", float, 0.25, 0.88, 0.01, 0.62, "",
            "Lightness of the suspended lava blobs."),
    LL_KNOB(double, glass_light, "glass_light", "glass", lever, "palette", float, 0.08, 0.55, 0.01, 0.22, "",
            "Brightness of the bottle outline and shoulder highlights."),
    LL_KNOB(double, heat_glow, "heat_glow", "heat glow", lever, "palette", float, 0.08, 1, 0.01, 0.84, "",
            "Strength of the warm lamp base glow."),
    LL_KNOB(double, blob_rise_p, "blob_rise_p", "blob rise", event, "", float, 0, 0.002, 0.00005, 0.00045, "blob-rise",
            "Per-tick chance of an extra base blob detaching."),
    LL_KNOB(double, merge_p, "merge_p", "merge", event, "", float, 0, 0.0015, 0.00005, 0.00025, "blob-merge",
            "Per-tick chance that nearby blobs combine into one larger blob."),
    LL_KNOB(double, split_p, "split_p", "split", event, "", float, 0, 0.0015, 0.00005, 0.00022, "blob-split",
            "Per-tick chance a large moving blob splits into two smaller blobs."),
    LL_KNOB(double, surface_pop_p, "surface_pop_p", "surface pop", event, "", float, 0, 0.001, 0.00005, 0.00012, "surface-pop",
            "Per-tick chance the highest blob flattens at the top and starts sinking."),
    LL_KNOB(double, quiet_flow_p, "quiet_flow_p", "quiet flow", event, "", float, 0, 0.0008, 0.00002, 0.00004, "quiet-flow",
            "Per-tick chance of a long low-detachment settling window."),
    LL_KNOB(int, quiet_dur, "quiet_dur", "quiet dur", event_mod, "quiet-flow", int, 120, 1400, 20, 420, "",
            "Duration of a quiet-flow suppression window."),
    LL_KNOB(double, quiet_mult, "quiet_mult", "quiet mult", event_mod, "quiet-flow", float, 0.02, 0.75, 0.01, 0.28, "",
            "Detachment probability multiplier while quiet-flow is active."),
};

// The Go's withDefaults. A blob count past what the lamp holds is cut to it.
static void ll_settle(void *settings) {
    struct ll_settings *s = settings;
    if (s->intro_dur <= 0) {
        s->intro_dur = 180;
    }
    if (s->intro_first <= 0) {
        s->intro_first = 55;
    }
    if (s->ending_dur <= 0) {
        s->ending_dur = 170;
    }
    if (s->ending_settle <= 0) {
        s->ending_settle = 190;
    }
    s->ending_glow = ambience_clamp01(s->ending_glow <= 0 ? 0.08 : s->ending_glow);
    if (s->min_blobs <= 0) {
        s->min_blobs = 3;
    }
    if (s->max_blobs <= 0) {
        s->max_blobs = 5;
    }
    s->min_blobs = ambience_imin(s->min_blobs, 8);
    s->max_blobs = ambience_imin(s->max_blobs, 9);
    if (s->max_blobs < s->min_blobs) {
        int t = s->min_blobs;
        s->min_blobs = s->max_blobs;
        s->max_blobs = t;
    }
    if (s->blob_min <= 0) {
        s->blob_min = 5.1;
    }
    if (s->blob_max <= 0) {
        s->blob_max = 10.6;
    }
    if (s->blob_max < s->blob_min) {
        double t = s->blob_min;
        s->blob_min = s->blob_max;
        s->blob_max = t;
    }
    if (s->detach_every <= 0) {
        s->detach_every = 220;
    }
    if (s->surface_hold <= 0) {
        s->surface_hold = 48;
    }
    if (s->merge_dist <= 0) {
        s->merge_dist = 0.86;
    }
    if (s->split_min <= 0) {
        s->split_min = 8.2;
    }
    if (s->rise <= 0) {
        s->rise = 0.058;
    }
    if (s->fall <= 0) {
        s->fall = 0.043;
    }
    if (s->drift <= 0) {
        s->drift = 0.10;
    }
    if (s->viscosity <= 0) {
        s->viscosity = 0.038;
    }
    if (s->hue == 0) {
        s->hue = 7;
    }
    if (s->hue_sp <= 0) {
        s->hue_sp = 8;
    }
    s->sat = ambience_clamp01(s->sat <= 0 ? 0.88 : s->sat);
    s->liquid_light = ambience_clamp01(s->liquid_light <= 0 ? 0.10 : s->liquid_light);
    s->blob_light = ambience_clamp01(s->blob_light <= 0 ? 0.62 : s->blob_light);
    s->glass_light = ambience_clamp01(s->glass_light <= 0 ? 0.22 : s->glass_light);
    s->heat_glow = ambience_clamp01(s->heat_glow <= 0 ? 0.84 : s->heat_glow);
    double *chances[] = {&s->blob_rise_p, &s->merge_p, &s->split_p, &s->surface_pop_p, &s->quiet_flow_p};
    for (size_t i = 0; i < sizeof chances / sizeof chances[0]; i++) {
        if (*chances[i] < 0) {
            *chances[i] = 0;
        }
    }
    if (s->quiet_dur <= 0) {
        s->quiet_dur = 420;
    }
    s->quiet_mult = ambience_clamp01(s->quiet_mult <= 0 ? 0.28 : s->quiet_mult);
}

// The most blobs the lamp holds: settle cuts max_blobs to it.
enum { ll_most_blobs = 9 };

enum : uint8_t { ll_base, ll_rising, ll_falling, ll_surface };

struct ll_blob {
    int id;
    double x, y, vx, vy, r;
    uint8_t mode;
    double phase;
    int rest_ticks, surface_ticks;
    double hue_offset;
    int age;
};

// Its counters and blobs first: the tests read them.
struct lava_lamp {
    int64_t tick;
    int intro_ticks, intro_total;
    bool intro_first_launched;
    int ending_ticks, ending_total;
    bool ended;
    int quiet_ticks;
    int next_id;
    size_t blobs_len;
    struct ll_blob blobs[ll_most_blobs];
    // The grid is painted when a frame is asked for, as the Go's GridCopy paints it.
    bool dirty;
    struct allocator *a;
    int w, h;
    struct ambience_grid grid;
    struct ambience_rng rng;
    struct ll_settings s;
    struct ambience_log log;
};

// ---- the bottle

struct ll_bottle {
    double cx, top, bottom, neck, body;
};

static struct ll_bottle ll_bottle_at(int w, int h) {
    struct ll_bottle b;
    b.cx = (double)w * 0.52;
    b.top = fmax(1, (double)h * 0.07);
    b.bottom = fmax(b.top + 8, (double)h * 0.88);
    b.neck = fmax(3, (double)w * 0.055);
    b.body = fmax(b.neck + 4, fmin((double)w * 0.20, (double)h * 0.30));
    return b;
}

static double ll_smoothstep(double t) {
    t = ambience_clamp01(t);
    return t * t * (3 - 2 * t);
}

// The bottle's half width at row y: the neck, widening through the shoulder to the body, which
// narrows a little at the foot.
static double ll_half_width_at(int w, int h, double y) {
    struct ll_bottle b = ll_bottle_at(w, h);
    if (y <= b.top || y >= b.bottom) {
        return b.neck;
    }
    double t = ambience_clamp01((y - b.top) / fmax(1, b.bottom - b.top));
    if (t < 0.16) {
        return b.neck;
    }
    if (t < 0.30) {
        double p = ll_smoothstep((t - 0.16) / 0.14);
        return b.neck + (b.body - b.neck) * p;
    }
    if (t > 0.90) {
        double p = ll_smoothstep((t - 0.90) / 0.10);
        return b.body * (1 - 0.10 * p);
    }
    return b.body * (0.98 + 0.04 * musl_sin((t - 0.30) / 0.60 * AMBIENCE_PI));
}

static bool ll_inside_bottle(int w, int h, double x, double y) {
    struct ll_bottle b = ll_bottle_at(w, h);
    if (y < b.top || y > b.bottom) {
        return false;
    }
    return fabs(x - b.cx) <= ll_half_width_at(w, h, y);
}

// ---- the blobs

static void ll_push(struct lava_lamp *e, struct ll_blob b) {
    if (e->blobs_len < ll_most_blobs) {
        e->blobs[e->blobs_len++] = b;
    }
}

static enum ambience_lifecycle ll_lifecycle(void *self) {
    struct lava_lamp *e = self;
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

static double ll_heat(const struct lava_lamp *e) {
    if (e->intro_ticks > 0) {
        return ambience_clamp01(0.12 + 0.88 * ambience_phase_progress(e->intro_total, e->intro_ticks));
    }
    if (e->ending_ticks > 0) {
        double p = ambience_phase_progress(e->ending_total, e->ending_ticks);
        return ambience_clamp01(1 - (1 - e->s.ending_glow) * p);
    }
    if (e->ended) {
        return e->s.ending_glow;
    }
    return 1;
}

// A blob resting on the base, somewhere near the middle.
static struct ll_blob ll_new_base_blob(struct lava_lamp *e) {
    struct ll_bottle b = ll_bottle_at(e->w, e->h);
    double r = e->s.blob_min + ambience_rng_float(&e->rng) * fmax(0.1, e->s.blob_max - e->s.blob_min);
    if (b.body > 0) {
        r = fmin(r, b.body * 0.42);
    }
    struct ll_blob blob = {.id = e->next_id++, .mode = ll_base, .r = r};
    blob.x = b.cx + (ambience_rng_float(&e->rng) * 2 - 1) * b.body * 0.22;
    blob.y = b.bottom - r * 0.35;
    blob.phase = ambience_rng_float(&e->rng) * AMBIENCE_PI * 2;
    blob.rest_ticks = ambience_jitter_int(&e->rng, e->s.detach_every, 0.55);
    blob.hue_offset = (ambience_rng_float(&e->rng) * 2 - 1) * e->s.hue_sp;
    return blob;
}

static void ll_ensure_count(struct lava_lamp *e) {
    while (e->blobs_len < (size_t)e->s.min_blobs) {
        ll_push(e, ll_new_base_blob(e));
    }
}

static void ll_trim(struct lava_lamp *e) {
    if (e->blobs_len > (size_t)e->s.max_blobs) {
        e->blobs_len = (size_t)e->s.max_blobs;
    }
}

// Every blob from least up to a little past blob_max.
static void ll_clamp_sizes(struct lava_lamp *e, double least) {
    for (size_t i = 0; i < e->blobs_len; i++) {
        struct ll_blob *b = &e->blobs[i];
        if (b->r < least) {
            b->r = least;
        }
        if (b->r > e->s.blob_max * 1.6) {
            b->r = e->s.blob_max * 1.6;
        }
    }
}

// Every blob inside the glass.
static void ll_clamp_to_bottle(struct lava_lamp *e) {
    struct ll_bottle bt = ll_bottle_at(e->w, e->h);
    for (size_t i = 0; i < e->blobs_len; i++) {
        struct ll_blob *b = &e->blobs[i];
        if (b->r <= 0) {
            b->r = e->s.blob_min;
        }
        if (b->y < bt.top + b->r * 0.25) {
            b->y = bt.top + b->r * 0.25;
        }
        if (b->y > bt.bottom - b->r * 0.25) {
            b->y = bt.bottom - b->r * 0.25;
        }
        double hw = fmax(1, ll_half_width_at(e->w, e->h, b->y) - b->r * 0.55);
        if (b->x < bt.cx - hw) {
            b->x = bt.cx - hw;
        }
        if (b->x > bt.cx + hw) {
            b->x = bt.cx + hw;
        }
    }
}

// The lamp as it starts: a few blobs, every third rising, falling or resting.
static void ll_seed_initial(struct lava_lamp *e) {
    e->blobs_len = 0;
    size_t target = (size_t)e->s.min_blobs +
                    (size_t)ambience_rng_intn(&e->rng, ambience_imax(1, e->s.max_blobs - e->s.min_blobs + 1));
    struct ll_bottle bt = ll_bottle_at(e->w, e->h);
    while (e->blobs_len < target) {
        ll_push(e, ll_new_base_blob(e));
    }
    for (size_t i = 0; i < e->blobs_len; i++) {
        struct ll_blob *b = &e->blobs[i];
        switch (i % 3) {
        case 0:
            b->mode = ll_rising;
            b->y = bt.bottom - (bt.bottom - bt.top) * (0.18 + 0.42 * ambience_rng_float(&e->rng));
            b->vy = -e->s.rise * (0.6 + ambience_rng_float(&e->rng) * 0.5);
            break;
        case 1:
            b->mode = ll_falling;
            b->y = bt.top + (bt.bottom - bt.top) * (0.18 + 0.45 * ambience_rng_float(&e->rng));
            b->vy = e->s.fall * (0.5 + ambience_rng_float(&e->rng) * 0.5);
            break;
        default:
            b->mode = ll_base;
            b->y = bt.bottom - b->r * 0.35;
            b->rest_ticks = ambience_jitter_int(&e->rng, e->s.detach_every, 0.55);
            break;
        }
        b->x += (ambience_rng_float(&e->rng) * 2 - 1) * bt.body * 0.28;
    }
    ll_clamp_to_bottle(e);
}

// Sends a resting blob up: the one rested longest, or with force any resting one, or a new one when
// none rests and there is room; its index, or -1 when none could go (and always through an ending).
static int ll_detach_one(struct lava_lamp *e, bool force) {
    if (e->ended || e->ending_ticks > 0) {
        return -1;
    }
    int best = -1;
    for (size_t i = 0; i < e->blobs_len; i++) {
        const struct ll_blob *b = &e->blobs[i];
        if (b->mode != ll_base || (!force && b->rest_ticks > 0)) {
            continue;
        }
        if (best < 0 || b->rest_ticks < e->blobs[best].rest_ticks) {
            best = (int)i;
        }
    }
    if (best < 0 && e->blobs_len < (size_t)e->s.max_blobs) {
        ll_push(e, ll_new_base_blob(e));
        best = (int)e->blobs_len - 1;
    }
    if (best < 0) {
        return -1;
    }
    struct ll_blob *b = &e->blobs[best];
    b->mode = ll_rising;
    b->rest_ticks = 0;
    b->surface_ticks = 0;
    b->vy = -e->s.rise * (0.4 + ambience_rng_float(&e->rng) * 0.35);
    b->vx += (ambience_rng_float(&e->rng) * 2 - 1) * e->s.drift;
    b->age = 0;
    return best;
}

static int ll_count_suspended(const struct lava_lamp *e) {
    int n = 0;
    for (size_t i = 0; i < e->blobs_len; i++) {
        n += e->blobs[i].mode != ll_base ? 1 : 0;
    }
    return n;
}

// While running, a few blobs are always up in the liquid.
static void ll_ensure_suspended_flow(struct lava_lamp *e) {
    int target = ambience_imin(4, ambience_imax(2, e->s.min_blobs - 1));
    while (ll_count_suspended(e) < target) {
        if (ll_detach_one(e, true) < 0) {
            return;
        }
    }
}

// The two closest blobs, not both resting, become one when near enough; the kept one's id, or 0.
static int ll_force_merge(struct lava_lamp *e) {
    if (e->blobs_len < 2) {
        return 0;
    }
    size_t bi = 0;
    size_t bj = 0;
    bool found = false;
    double best = DBL_MAX;
    for (size_t i = 0; i < e->blobs_len; i++) {
        for (size_t j = i + 1; j < e->blobs_len; j++) {
            const struct ll_blob *p = &e->blobs[i];
            const struct ll_blob *q = &e->blobs[j];
            if (p->mode == ll_base && q->mode == ll_base) {
                continue;
            }
            double d = musl_hypot(p->x - q->x, p->y - q->y);
            double limit = (p->r + q->r) * e->s.merge_dist;
            double score = d / fmax(1, limit);
            if (score < best) {
                best = score;
                bi = i;
                bj = j;
                found = true;
            }
        }
    }
    if (!found || best > 1.45) {
        return 0;
    }
    struct ll_blob *a = &e->blobs[bi];
    struct ll_blob b = e->blobs[bj];
    double area_a = a->r * a->r;
    double area_b = b.r * b.r;
    double total = area_a + area_b;
    a->x = (a->x * area_a + b.x * area_b) / total;
    a->y = (a->y * area_a + b.y * area_b) / total;
    a->vx = (a->vx * area_a + b.vx * area_b) / total;
    a->vy = (a->vy * area_a + b.vy * area_b) / total;
    a->r = fmin(e->s.blob_max * 1.55, sqrt(total) * 0.96);
    if (a->mode == ll_base && b.mode != ll_base) {
        a->mode = b.mode;
    }
    a->hue_offset = (a->hue_offset + b.hue_offset) / 2;
    int id = a->id;
    memmove(&e->blobs[bj], &e->blobs[bj + 1], (e->blobs_len - bj - 1) * sizeof e->blobs[0]);
    e->blobs_len--;
    return id;
}

// The largest moving blob over split_min parts in two, when there is room; its id, or 0.
static int ll_force_split(struct lava_lamp *e) {
    if (e->blobs_len >= (size_t)e->s.max_blobs) {
        return 0;
    }
    int best = -1;
    for (size_t i = 0; i < e->blobs_len; i++) {
        const struct ll_blob *b = &e->blobs[i];
        if (b->r < e->s.split_min || b->mode == ll_base) {
            continue;
        }
        if (best < 0 || b->r > e->blobs[best].r) {
            best = (int)i;
        }
    }
    if (best < 0) {
        return 0;
    }
    struct ll_blob *parent = &e->blobs[best];
    double child_r = fmax(e->s.blob_min, parent->r * 0.68);
    parent->r = child_r;
    parent->x -= child_r * 0.42;
    parent->vx -= e->s.drift * (0.35 + ambience_rng_float(&e->rng) * 0.3);
    struct ll_blob child = *parent;
    child.id = e->next_id++;
    child.x += child_r * 1.05;
    child.vx = -parent->vx * 0.7;
    child.vy += (ambience_rng_float(&e->rng) * 2 - 1) * e->s.viscosity;
    child.phase += AMBIENCE_PI * (0.75 + ambience_rng_float(&e->rng) * 0.5);
    child.hue_offset += (ambience_rng_float(&e->rng) * 2 - 1) * e->s.hue_sp * 0.35;
    int id = parent->id;
    ll_push(e, child);
    return id;
}

// The highest moving blob flattens against the top; its id, or 0.
static int ll_force_surface_pop(struct lava_lamp *e) {
    int best = -1;
    for (size_t i = 0; i < e->blobs_len; i++) {
        const struct ll_blob *b = &e->blobs[i];
        if (b->mode == ll_base || b->mode == ll_surface) {
            continue;
        }
        if (best < 0 || b->y < e->blobs[best].y) {
            best = (int)i;
        }
    }
    if (best < 0) {
        return 0;
    }
    struct ll_bottle bt = ll_bottle_at(e->w, e->h);
    struct ll_blob *b = &e->blobs[best];
    b->mode = ll_surface;
    b->y = bt.top + b->r * 0.32;
    b->vy = 0;
    b->surface_ticks = ambience_jitter_int(&e->rng, e->s.surface_hold, 0.35);
    return b->id;
}

static void ll_start_quiet(struct lava_lamp *e) {
    e->quiet_ticks = ambience_jitter_int(&e->rng, e->s.quiet_dur, 0.28);
}

// A cold lamp warming up: every blob at rest, the first leaving after intro_first.
static void ll_start_intro(struct lava_lamp *e) {
    e->intro_total = e->s.intro_dur;
    e->intro_ticks = e->intro_total;
    e->intro_first_launched = false;
    e->ending_ticks = 0;
    e->ending_total = 0;
    e->ended = false;
    e->quiet_ticks = 0;
    e->blobs_len = 0;
    ll_ensure_count(e);
    for (size_t i = 0; i < e->blobs_len; i++) {
        struct ll_blob *b = &e->blobs[i];
        b->mode = ll_base;
        b->vy = 0;
        b->vx = 0;
        b->rest_ticks = e->s.intro_first + (int)i * ambience_jitter_int(&e->rng, e->s.detach_every / 3, 0.5);
    }
}

// The heat fades and every moving blob sinks.
static void ll_start_ending(struct lava_lamp *e) {
    e->intro_ticks = 0;
    e->intro_total = 0;
    e->intro_first_launched = false;
    e->ended = false;
    e->quiet_ticks = 0;
    e->ending_total = e->s.ending_dur + e->s.ending_settle;
    e->ending_ticks = e->ending_total;
    for (size_t i = 0; i < e->blobs_len; i++) {
        struct ll_blob *b = &e->blobs[i];
        if (b->mode != ll_base) {
            b->mode = ll_falling;
            b->surface_ticks = 0;
            if (b->vy < 0) {
                b->vy = 0;
            }
        }
    }
}

// Every blob comes to rest on the base, and stays.
static void ll_finish_ending(struct lava_lamp *e) {
    e->ended = true;
    e->intro_ticks = 0;
    e->ending_ticks = 0;
    struct ll_bottle bt = ll_bottle_at(e->w, e->h);
    ll_ensure_count(e);
    for (size_t i = 0; i < e->blobs_len; i++) {
        struct ll_blob *b = &e->blobs[i];
        b->mode = ll_base;
        b->y = bt.bottom - b->r * 0.35;
        b->vy = 0;
        b->vx = 0;
        b->rest_ticks = e->s.detach_every;
        b->surface_ticks = 0;
    }
}

static void ll_advance_base(struct lava_lamp *e, struct ll_blob *b, struct ll_bottle bt, double quiet_mult) {
    b->y += (bt.bottom - b->r * 0.35 - b->y) * 0.08;
    b->x += (bt.cx + musl_sin((double)e->tick * 0.009 + b->phase) * bt.body * 0.10 - b->x) * 0.015;
    b->vx *= 0.85;
    b->vy *= 0.85;
    if (ll_lifecycle(e) == ambience_lifecycle_running) {
        if (b->rest_ticks > 0) {
            b->rest_ticks--;
        }
        if (b->rest_ticks <= 0 && ambience_rng_float(&e->rng) < quiet_mult) {
            (void)ll_detach_one(e, false);
        }
    }
}

static void ll_advance_rising(struct lava_lamp *e, struct ll_blob *b, struct ll_bottle bt, double heat) {
    double t = (double)e->tick;
    double target_v = -e->s.rise * (0.55 + heat * 0.65) * (0.86 + 0.18 * musl_sin(t * 0.011 + b->phase));
    b->vy += (target_v - b->vy) * e->s.viscosity;
    double target_x = bt.cx + musl_sin(t * 0.008 + b->phase) * bt.body * e->s.drift;
    b->vx += (target_x - b->x) * e->s.viscosity * 0.08;
    b->x += b->vx;
    b->y += b->vy;
    if (b->y - b->r <= bt.top + 1) {
        b->mode = ll_surface;
        b->y = bt.top + b->r * 0.32;
        b->vy = 0;
        b->surface_ticks = ambience_jitter_int(&e->rng, e->s.surface_hold, 0.25);
    }
}

static void ll_advance_surface(struct lava_lamp *e, struct ll_blob *b, struct ll_bottle bt) {
    b->y += (bt.top + b->r * 0.32 - b->y) * 0.12;
    b->x += (bt.cx + musl_sin((double)e->tick * 0.006 + b->phase) * bt.body * 0.15 - b->x) * 0.02;
    if (b->surface_ticks > 0) {
        b->surface_ticks--;
    }
    if (b->surface_ticks <= 0 || e->ending_ticks > 0) {
        b->mode = ll_falling;
        b->vy = e->s.fall * 0.35;
    }
}

static void ll_advance_falling(struct lava_lamp *e, struct ll_blob *b, struct ll_bottle bt, double heat) {
    double target_v = e->s.fall * (0.75 + (1 - heat) * 0.8);
    if (e->ending_ticks > 0 || e->ended) {
        target_v *= 1.75;
    }
    b->vy += (target_v - b->vy) * e->s.viscosity;
    double target_x = bt.cx + musl_sin((double)e->tick * 0.006 + b->phase) * bt.body * e->s.drift * 0.65;
    b->vx += (target_x - b->x) * e->s.viscosity * 0.06;
    b->x += b->vx;
    b->y += b->vy;
    if (b->y + b->r * 0.42 >= bt.bottom) {
        b->mode = ll_base;
        b->y = bt.bottom - b->r * 0.35;
        b->vy = 0;
        b->vx *= 0.25;
        b->rest_ticks = ambience_jitter_int(&e->rng, e->s.detach_every, 0.55);
    }
}

// One tick of one blob's motion, kept inside the glass. A resting blob may send one up, which never
// adds a blob: it is itself due to go.
static void ll_advance(struct lava_lamp *e, size_t i) {
    struct ll_blob *b = &e->blobs[i];
    b->age++;
    struct ll_bottle bt = ll_bottle_at(e->w, e->h);
    double heat = ll_heat(e);
    double quiet_mult = e->quiet_ticks > 0 ? e->s.quiet_mult : 1.0;
    switch (b->mode) {
    case ll_base:
        ll_advance_base(e, b, bt, quiet_mult);
        break;
    case ll_rising:
        ll_advance_rising(e, b, bt, heat);
        break;
    case ll_surface:
        ll_advance_surface(e, b, bt);
        break;
    default:
        ll_advance_falling(e, b, bt, heat);
        break;
    }
    double hw = fmax(1, ll_half_width_at(e->w, e->h, b->y) - b->r * 0.55);
    if (b->x < bt.cx - hw) {
        b->x = bt.cx - hw;
        b->vx *= -0.2;
    }
    if (b->x > bt.cx + hw) {
        b->x = bt.cx + hw;
        b->vx *= -0.2;
    }
    if (b->y < bt.top + b->r * 0.25) {
        b->y = bt.top + b->r * 0.25;
    }
    if (b->y > bt.bottom - b->r * 0.25) {
        b->y = bt.bottom - b->r * 0.25;
    }
}

static void ll_roll_events(struct lava_lamp *e) {
    const struct ll_settings *s = &e->s;
    double quiet_mult = e->quiet_ticks > 0 ? s->quiet_mult : 1.0;
    if (s->blob_rise_p > 0 && ambience_rng_float(&e->rng) < s->blob_rise_p * quiet_mult) {
        int i = ll_detach_one(e, true);
        if (i >= 0) {
            ambience_log_add(&e->log, e->tick, STR("blob-rise"), "blob %d detached", e->blobs[i].id);
        }
    }
    if (s->merge_p > 0 && ambience_rng_float(&e->rng) < s->merge_p) {
        int id = ll_force_merge(e);
        if (id != 0) {
            ambience_log_add(&e->log, e->tick, STR("blob-merge"), "blob %d absorbed a neighbor", id);
        }
    }
    if (s->split_p > 0 && ambience_rng_float(&e->rng) < s->split_p) {
        int id = ll_force_split(e);
        if (id != 0) {
            ambience_log_add(&e->log, e->tick, STR("blob-split"), "blob %d split", id);
        }
    }
    if (s->surface_pop_p > 0 && ambience_rng_float(&e->rng) < s->surface_pop_p) {
        int id = ll_force_surface_pop(e);
        if (id != 0) {
            ambience_log_add(&e->log, e->tick, STR("surface-pop"), "blob %d flattened", id);
        }
    }
    if (s->quiet_flow_p > 0 && ambience_rng_float(&e->rng) < s->quiet_flow_p) {
        ll_start_quiet(e);
        ambience_log_add(&e->log, e->tick, STR("quiet-flow"), "settling window (%d ticks)", e->quiet_ticks);
    }
}

// ---- painting

static void ll_blend(struct ambience_grid *g, int x, int y, struct ambience_rgba c, double alpha) {
    if (y < 0 || y >= g->h || x < 0 || x >= g->w || alpha <= 0) {
        return;
    }
    if (alpha > 1) {
        alpha = 1;
    }
    struct ambience_pixel *p = ambience_cell(g, x, y);
    struct ambience_rgba dst = p->filled ? p->c : (struct ambience_rgba){0};
    double inv = 1 - alpha;
    p->filled = true;
    p->c = (struct ambience_rgba){
        (uint8_t)((double)dst.r * inv + (double)c.r * alpha + 0.5),
        (uint8_t)((double)dst.g * inv + (double)c.g * alpha + 0.5),
        (uint8_t)((double)dst.b * inv + (double)c.b * alpha + 0.5),
        255,
    };
}

static void ll_fill_rect(struct ambience_grid *g, int x0, int y0, int ww, int hh, struct ambience_rgba c,
                         double alpha) {
    for (int y = ambience_imax(0, y0); y < ambience_imin(g->h, y0 + hh); y++) {
        for (int x = ambience_imax(0, x0); x < ambience_imin(g->w, x0 + ww); x++) {
            ll_blend(g, x, y, c, alpha);
        }
    }
}

// The dark liquid inside the glass, and the glass's edge.
static void ll_paint_liquid(struct lava_lamp *e, struct ll_bottle bt, double heat) {
    const struct ll_settings *s = &e->s;
    for (int y = ambience_imax(0, (int)bt.top - 4); y < ambience_imin(e->h, (int)bt.bottom + 8); y++) {
        double yy = (double)y + 0.5;
        double hw = ll_half_width_at(e->w, e->h, yy);
        for (int x = ambience_imax(0, (int)(bt.cx - hw) - 4); x < ambience_imin(e->w, (int)(bt.cx + hw) + 5); x++) {
            double xx = (double)x + 0.5;
            double d = fabs(xx - bt.cx) - hw;
            if (d <= 0) {
                double v = ambience_clamp01((yy - bt.top) / fmax(1, bt.bottom - bt.top));
                double light = s->liquid_light * (0.72 + 0.28 * (1 - v)) + heat * 0.045 * (1 - v * 0.65);
                struct ambience_rgba liquid = ambience_hsl_to_rgb(s->hue + 22, s->sat * 0.38, ambience_clamp01(light));
                ll_blend(&e->grid, x, y, liquid, 0.94);
            }
            if (fabs(d) < 1.45) {
                struct ambience_rgba glass = ambience_hsl_to_rgb(s->hue + 12, 0.18, s->glass_light * (0.65 + 0.35 * heat));
                ll_blend(&e->grid, x, y, glass, 0.78);
            }
        }
    }
}

static void ll_paint_glass_highlights(struct lava_lamp *e, struct ll_bottle bt, double heat) {
    struct ambience_rgba glass = ambience_hsl_to_rgb(e->s.hue + 18, 0.16, e->s.glass_light * (0.88 + 0.32 * heat));
    for (int y = ambience_imax(0, (int)bt.top); y < ambience_imin(e->h, (int)bt.bottom); y++) {
        double yy = (double)y + 0.5;
        double t = ambience_clamp01((yy - bt.top) / fmax(1, bt.bottom - bt.top));
        if (t < 0.12 || t > 0.90) {
            continue;
        }
        double hw = ll_half_width_at(e->w, e->h, yy);
        double alpha = (0.18 + 0.18 * (1 - fabs(t - 0.44))) * (0.58 + 0.42 * heat);
        int left = (int)(bt.cx - hw * 0.70);
        int right = (int)(bt.cx + hw * 0.82);
        ll_blend(&e->grid, left, y, glass, alpha);
        if (hw > 8) {
            ll_blend(&e->grid, left + 1, y, glass, alpha * 0.55);
            ll_blend(&e->grid, right, y, glass, alpha * 0.42);
        }
    }
}

static void ll_paint_heat_glow(struct lava_lamp *e, struct ll_bottle bt, double heat) {
    struct ambience_rgba glow = ambience_hsl_to_rgb(34, 0.95, 0.48);
    struct ambience_rgba core = ambience_hsl_to_rgb(42, 1.0, 0.68);
    for (int y = ambience_imax(0, (int)(bt.bottom - bt.body * 0.55)); y < e->h; y++) {
        for (int x = ambience_imax(0, (int)(bt.cx - bt.body * 1.55)); x < ambience_imin(e->w, (int)(bt.cx + bt.body * 1.55));
             x++) {
            double dx = ((double)x + 0.5 - bt.cx) / fmax(1, bt.body * 1.25);
            double dy = ((double)y + 0.5 - bt.bottom) / fmax(1, bt.body * 0.60);
            double d = sqrt(dx * dx + dy * dy);
            if (d > 1.35) {
                continue;
            }
            double alpha = (1 - d / 1.35) * e->s.heat_glow * heat;
            ll_blend(&e->grid, x, y, glow, alpha * 0.75);
            if (d < 0.38) {
                ll_blend(&e->grid, x, y, core, alpha * 0.55);
            }
        }
    }
}

// A blob as a soft ellipse with a hot core: squashed at rest and flattened against the top.
static void ll_paint_blob(struct lava_lamp *e, const struct ll_blob *b, double heat) {
    const struct ll_settings *s = &e->s;
    double rx = b->r;
    double ry = b->r;
    if (b->mode == ll_base) {
        rx *= 1.45;
        ry *= 0.52;
    } else if (b->mode == ll_surface) {
        rx *= 1.65;
        ry *= 0.43;
    }
    double wobble = musl_sin((double)e->tick * 0.004 + b->phase) * s->hue_sp * 0.18;
    struct ambience_rgba c = ambience_hsl_to_rgb(s->hue + b->hue_offset + wobble, s->sat, s->blob_light * (0.45 + 0.55 * heat));
    struct ambience_rgba hot = ambience_hsl_to_rgb(s->hue + b->hue_offset + 8, fmin(1, s->sat * 1.05),
                                                   fmin(0.95, s->blob_light + 0.18 * heat));
    int x0 = (int)(b->x - rx * 1.35);
    int x1 = (int)(b->x + rx * 1.35) + 1;
    int y0 = (int)(b->y - ry * 1.35);
    int y1 = (int)(b->y + ry * 1.35) + 1;
    for (int y = ambience_imax(0, y0); y < ambience_imin(e->h, y1); y++) {
        for (int x = ambience_imax(0, x0); x < ambience_imin(e->w, x1); x++) {
            double xx = (double)x + 0.5;
            double yy = (double)y + 0.5;
            if (!ll_inside_bottle(e->w, e->h, xx, yy)) {
                continue;
            }
            double dx = (xx - b->x) / fmax(0.1, rx);
            double dy = (yy - b->y) / fmax(0.1, ry);
            double d = sqrt(dx * dx + dy * dy);
            if (d > 1.34) {
                continue;
            }
            if (d <= 1) {
                ll_blend(&e->grid, x, y, c, 0.84 + 0.12 * (1 - d));
                if (d < 0.45) {
                    ll_blend(&e->grid, x, y, hot, (0.45 - d) * 0.6);
                }
            } else {
                ll_blend(&e->grid, x, y, c, (1.34 - d) / 0.34 * 0.34);
            }
        }
    }
}

static void ll_paint_caps(struct lava_lamp *e, struct ll_bottle bt, double heat) {
    struct ambience_grid *g = &e->grid;
    struct ambience_rgba glass = ambience_hsl_to_rgb(e->s.hue + 14, 0.16, e->s.glass_light * (0.55 + 0.45 * heat));
    struct ambience_rgba metal = ambience_hsl_to_rgb(232, 0.11, 0.10 + 0.07 * heat);
    struct ambience_rgba hot = ambience_hsl_to_rgb(35, 0.94, 0.38 + 0.16 * heat);
    ll_fill_rect(g, (int)(bt.cx - bt.neck) - 2, (int)bt.top - 4, (int)(bt.neck * 2) + 4, 3, metal, 0.9);
    ll_fill_rect(g, (int)(bt.cx - bt.neck) - 1, (int)bt.top - 1, (int)(bt.neck * 2) + 2, 2, glass, 0.75);
    ll_fill_rect(g, (int)(bt.cx - bt.body) - 4, (int)bt.bottom, (int)(bt.body * 2) + 8, 3, metal, 0.95);
    ll_fill_rect(g, (int)(bt.cx - bt.body * 0.56), (int)bt.bottom + 1, (int)(bt.body * 1.12), 2, hot, 0.45 * heat);
    ll_fill_rect(g, (int)(bt.cx - bt.body * 0.86), ambience_imin(e->h - 3, (int)bt.bottom + 4), (int)(bt.body * 1.72), 3,
                 metal, 0.9);
}

static void ll_render(struct lava_lamp *e) {
    double heat = ll_heat(e);
    struct ll_bottle bt = ll_bottle_at(e->w, e->h);
    struct ambience_rgba bg = ambience_hsl_to_rgb(245, 0.18, 0.035);
    for (int y = 0; y < e->h; y++) {
        for (int x = 0; x < e->w; x++) {
            *ambience_cell(&e->grid, x, y) = (struct ambience_pixel){true, bg};
        }
    }
    ll_paint_liquid(e, bt, heat);
    ll_paint_glass_highlights(e, bt, heat);
    ll_paint_heat_glow(e, bt, heat);
    for (size_t i = 0; i < e->blobs_len; i++) {
        ll_paint_blob(e, &e->blobs[i], heat);
    }
    ll_paint_caps(e, bt, heat);
}

// ---- lifetime

static void ll_init(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings) {
    struct lava_lamp *e = self;
    e->a = a;
    e->w = w;
    e->h = h;
    ambience_grid_init(&e->grid, a, w, h);
    e->rng = ambience_rng_new(seed);
    memcpy(&e->s, settings, sizeof e->s);
    ambience_log_init(&e->log, a);
    e->next_id = 1;
    e->dirty = true;
    ll_seed_initial(e);
}

static void ll_free(void *self) {
    struct lava_lamp *e = self;
    ambience_grid_drop(&e->grid);
    ambience_log_drop(&e->log);
}

static void ll_resize(void *self, int w, int h) {
    struct lava_lamp *e = self;
    e->w = w;
    e->h = h;
    ambience_grid_resize(&e->grid, w, h);
    ll_clamp_to_bottle(e);
    e->dirty = true;
}

// A new blob count adds or drops blobs; any change sizes them anew and keeps them in the glass.
static void ll_configure(void *self, const void *settings) {
    struct lava_lamp *e = self;
    struct ll_settings prev = e->s;
    memcpy(&e->s, settings, sizeof e->s);
    if (e->s.max_blobs != prev.max_blobs || e->s.min_blobs != prev.min_blobs) {
        ll_trim(e);
        ll_ensure_count(e);
    }
    ll_clamp_sizes(e, e->s.blob_min);
    ll_clamp_to_bottle(e);
    e->dirty = true;
}

static const void *ll_get_settings(void *self) {
    struct lava_lamp *e = self;
    return &e->s;
}

static void ll_step(void *self) {
    struct lava_lamp *e = self;
    e->tick++;
    e->dirty = true;
    ll_trim(e);
    if (!e->ended) {
        ll_ensure_count(e);
    }
    if (e->intro_ticks > 0) {
        int elapsed = e->intro_total - e->intro_ticks;
        if (!e->intro_first_launched && elapsed >= e->s.intro_first && ll_detach_one(e, false) >= 0) {
            e->intro_first_launched = true;
        }
        e->intro_ticks--;
        if (e->intro_ticks == 0) {
            e->ended = false;
        }
    }
    if (e->ending_ticks > 0) {
        e->ending_ticks--;
        if (e->ending_ticks == 0) {
            ll_finish_ending(e);
        }
    }
    if (e->quiet_ticks > 0) {
        e->quiet_ticks--;
    }
    if (ll_lifecycle(e) == ambience_lifecycle_running && e->quiet_ticks == 0) {
        ll_ensure_suspended_flow(e);
    }
    size_t n = e->blobs_len;
    for (size_t i = 0; i < n && i < e->blobs_len; i++) {
        ll_advance(e, i);
    }
    if (ll_lifecycle(e) == ambience_lifecycle_running) {
        ll_roll_events(e);
    }
}

static const struct ambience_grid *ll_frame(void *self) {
    struct lava_lamp *e = self;
    if (e->dirty) {
        ll_render(e);
        e->dirty = false;
    }
    return &e->grid;
}

static bool ll_trigger(void *self, str name) {
    struct lava_lamp *e = self;
    e->dirty = true;
    if (str_eq(name, STR("blob-rise"))) {
        int i = ll_detach_one(e, true);
        if (i >= 0) {
            ambience_log_add(&e->log, e->tick, STR("blob-rise"), "blob %d detached", e->blobs[i].id);
        } else {
            ambience_log_add(&e->log, e->tick, STR("blob-rise"), "skipped (no base blob)");
        }
    } else if (str_eq(name, STR("blob-merge"))) {
        int id = ll_force_merge(e);
        if (id != 0) {
            ambience_log_add(&e->log, e->tick, STR("blob-merge"), "blob %d absorbed a neighbor", id);
        } else {
            ambience_log_add(&e->log, e->tick, STR("blob-merge"), "skipped (no adjacent blobs)");
        }
    } else if (str_eq(name, STR("blob-split"))) {
        int id = ll_force_split(e);
        if (id != 0) {
            ambience_log_add(&e->log, e->tick, STR("blob-split"), "blob %d split", id);
        } else {
            ambience_log_add(&e->log, e->tick, STR("blob-split"), "skipped (no large blob)");
        }
    } else if (str_eq(name, STR("surface-pop"))) {
        int id = ll_force_surface_pop(e);
        if (id != 0) {
            ambience_log_add(&e->log, e->tick, STR("surface-pop"), "blob %d flattened", id);
        } else {
            ambience_log_add(&e->log, e->tick, STR("surface-pop"), "skipped (no moving blob)");
        }
    } else if (str_eq(name, STR("quiet-flow"))) {
        ll_start_quiet(e);
        ambience_log_add(&e->log, e->tick, STR("quiet-flow"), "settling window (%d ticks)", e->quiet_ticks);
    } else if (str_eq(name, STR("intro"))) {
        ll_start_intro(e);
        ambience_log_add(&e->log, e->tick, STR("intro"), "warm-up (dur=%d, first=%d)", e->intro_total,
                         e->s.intro_first);
    } else if (str_eq(name, STR("ending"))) {
        ll_start_ending(e);
        ambience_log_add(&e->log, e->tick, STR("ending"), "cool-down (dur=%d)", e->ending_total);
    } else {
        return false;
    }
    return true;
}

// ---- the wire

static constexpr size_t ll_blob_wire_bytes = sizeof(int32_t) + sizeof(double[5]) + 1 + sizeof(double) +
                                             sizeof(int32_t[2]) + sizeof(double) + sizeof(int32_t);

// The Go's LavaLampState, as both the snapshot and the persisted state carry it.
static void ll_put(void *self, struct buf *out) {
    struct lava_lamp *e = self;
    ambience_put_i64(out, e->tick);
    ambience_put_u32(out, (uint32_t)e->blobs_len);
    for (size_t i = 0; i < e->blobs_len; i++) {
        const struct ll_blob *b = &e->blobs[i];
        ambience_put_i32(out, b->id);
        ambience_put_f64(out, b->x);
        ambience_put_f64(out, b->y);
        ambience_put_f64(out, b->vx);
        ambience_put_f64(out, b->vy);
        ambience_put_f64(out, b->r);
        ambience_put_u8(out, b->mode);
        ambience_put_f64(out, b->phase);
        ambience_put_i32(out, b->rest_ticks);
        ambience_put_i32(out, b->surface_ticks);
        ambience_put_f64(out, b->hue_offset);
        ambience_put_i32(out, b->age);
    }
    ambience_put_i32(out, e->next_id);
    ambience_put_i32(out, e->intro_ticks);
    ambience_put_i32(out, e->intro_total);
    ambience_put_u8(out, e->intro_first_launched);
    ambience_put_i32(out, e->ending_ticks);
    ambience_put_i32(out, e->ending_total);
    ambience_put_u8(out, e->ended);
    ambience_put_i32(out, e->quiet_ticks);
    ambience_put_u8(out, ll_lifecycle(e));
    ambience_put_u64(out, e->rng.state);
}

// Reads what ll_put wrote, applying it only when all of it was there. Blobs past what the lamp
// holds are dropped, as the trim would drop them; a blob of no known mode rests on the base; a
// lamp of no blobs gets its fresh ones.
static void ll_restore_state(struct lava_lamp *e, struct ambience_wire *in) {
    struct lava_lamp next = *e;
    next.tick = ambience_get_i64(in);
    size_t n = ambience_get_count(in, ll_blob_wire_bytes);
    int64_t past_ids = INT64_MIN;
    next.blobs_len = 0;
    for (size_t i = 0; i < n; i++) {
        struct ll_blob b = {0};
        b.id = ambience_get_i32(in);
        b.x = ambience_get_f64(in);
        b.y = ambience_get_f64(in);
        b.vx = ambience_get_f64(in);
        b.vy = ambience_get_f64(in);
        b.r = ambience_get_f64(in);
        b.mode = ambience_get_u8(in);
        b.phase = ambience_get_f64(in);
        b.rest_ticks = ambience_get_i32(in);
        b.surface_ticks = ambience_get_i32(in);
        b.hue_offset = ambience_get_f64(in);
        b.age = ambience_get_i32(in);
        if (b.mode > ll_surface) {
            b.mode = ll_base;
        }
        past_ids = (int64_t)b.id + 1 > past_ids ? (int64_t)b.id + 1 : past_ids;
        ll_push(&next, b);
    }
    next.next_id = ambience_get_i32(in);
    next.intro_ticks = ambience_get_i32(in);
    next.intro_total = ambience_get_i32(in);
    next.intro_first_launched = ambience_get_u8(in) != 0;
    next.ending_ticks = ambience_get_i32(in);
    next.ending_total = ambience_get_i32(in);
    next.ended = ambience_get_u8(in) != 0;
    next.quiet_ticks = ambience_get_i32(in);
    (void)ambience_get_u8(in); // the lifecycle, which the counters say
    uint64_t state = ambience_get_u64(in);
    if (in->bad) {
        return;
    }
    if (next.next_id <= 0) {
        // Past every blob's id, as the Go finds it.
        if (past_ids > next.next_id) {
            next.next_id = past_ids > INT32_MAX ? INT32_MIN : (int)past_ids;
        }
        if (next.next_id <= 0) {
            next.next_id = 1;
        }
    }
    *e = next;
    if (state != 0) {
        ambience_rng_set_state(&e->rng, state);
    }
    if (e->blobs_len == 0) {
        ll_ensure_count(e);
    }
    ll_trim(e);
    // As small as the lamp makes them: a small bottle's new blobs are under blob_min, and the Go's
    // restore raising them to it gave a client joining from a snapshot bigger blobs than the server's.
    double body = ll_bottle_at(e->w, e->h).body;
    ll_clamp_sizes(e, body > 0 ? fmin(e->s.blob_min, body * 0.42) : e->s.blob_min);
    ll_clamp_to_bottle(e);
    e->dirty = true;
}

STATUS static enum status ll_restore(void *self, struct ambience_wire *in, struct error *err) {
    (void)err;
    ll_restore_state(self, in);
    return status_ok; // the envelope's check says what was cut short
}

static void ll_entropy(void *self, int64_t delta) {
    struct lava_lamp *e = self;
    ambience_rng_mix(&e->rng, delta);
}

static int64_t ll_tick(void *self) {
    struct lava_lamp *e = self;
    return e->tick;
}

static struct ambience_log *ll_log(void *self) {
    struct lava_lamp *e = self;
    return &e->log;
}

const struct ambience_effect_def ambience_lava_lamp = {
    .name = AMBIENCE_S("lava-lamp"),
    .ending_terminal = true,
    .bare_zero = true,
    .knobs = ll_knobs,
    .knob_count = sizeof ll_knobs / sizeof ll_knobs[0],
    .settings_size = sizeof(struct ll_settings),
    .size = sizeof(struct lava_lamp),
    .settle = ll_settle,
    .init = ll_init,
    .drop = ll_free,
    .resize = ll_resize,
    .step = ll_step,
    .frame = ll_frame,
    .trigger = ll_trigger,
    .settings = ll_get_settings,
    .configure = ll_configure,
    .snapshot = ll_put,
    .restore = ll_restore,
    .persist = ll_put,
    .restore_persisted = ll_restore,
    .entropy = ll_entropy,
    .tick = ll_tick,
    .lifecycle = ll_lifecycle,
    .log = ll_log,
};
