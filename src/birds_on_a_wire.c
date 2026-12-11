// Birds on a wire: a dusk sky over a rooftop skyline, a sagging wire or two across it, and small
// birds flying in to perch, bobbing and turning, and flying off alone or in clusters. The intro
// lands a first few birds quickly, quiet spells thin the arrivals, and the ending empties the
// wire and holds it empty (the Go's sim/birds_on_a_wire.go).
#include <stdlib.h>
#include <string.h>

#include "ambience_internal.h"

struct bw_settings {
    int intro_dur, intro_land_every, intro_target;
    int ending_dur, outro_every, residual_life;
    double sky_hue, sky_sat, top_light, horizon_light, horizon_y;
    double wire_y, wire_sag;
    int wire_count, max_birds;
    double perch_spacing;
    int arrival_every;
    double pair_chance, bob_chance;
    int takeoff_every;
    double flock_chance;
    int quiet_dur;
    double quiet_arrival;
};

#define BW_KNOB(store, field, key, ...) AMBIENCE_KNOB_AS(store, struct bw_settings, field, key, __VA_ARGS__)

static const struct ambience_knob bw_knobs[] = {
    BW_KNOB(int, intro_dur, "intro_dur", "intro dur", spawn, "introduction", int, 40, 420, 10, 180, "intro",
            "Ticks for an empty wire to fill toward the intro target."),
    BW_KNOB(int, intro_land_every, "intro_land_every", "intro arrivals", spawn, "introduction", int, 8, 100, 2, 28, "",
            "Spacing between early arrivals after intro starts."),
    BW_KNOB(int, intro_target, "intro_target", "intro target", spawn, "introduction", int, 1, 18, 1, 5, "",
            "Bird count the intro tries to establish quickly."),
    BW_KNOB(int, ending_dur, "ending_dur", "ending dur", end, "outro", int, 40, 420, 10, 180, "ending",
            "Ticks spent sending perched birds away before holding the empty wire."),
    BW_KNOB(int, outro_every, "outro_every", "outro cadence", end, "outro", int, 8, 90, 2, 26, "",
            "Takeoff spacing while the outro empties the wire."),
    BW_KNOB(int, residual_life, "residual_life", "residual life", end, "outro", int, 0, 240, 5, 90, "",
            "Maximum extra perch time assigned to birds at outro start."),
    BW_KNOB(double, sky_hue, "sky_hue", "sky hue", lever, "sky", float, 0, 360, 1, 34, "",
            "Base sky hue; warm dusk and cool dawn live here."),
    BW_KNOB(double, sky_sat, "sky_sat", "sky sat", lever, "sky", float, 0, 1, 0.01, 0.52, "",
            "Sky saturation. Lower values read as overcast."),
    BW_KNOB(double, top_light, "top_light", "top light", lever, "sky", float, 0.04, 0.5, 0.01, 0.20, "",
            "Brightness at the top of the sky gradient."),
    BW_KNOB(double, horizon_light, "horizon_light", "horizon light", lever, "sky", float, 0.12, 0.82, 0.01, 0.56, "",
            "Brightness near the rooftop and treeline silhouette."),
    BW_KNOB(double, horizon_y, "horizon_y", "horizon", lever, "sky", float, 0.55, 0.94, 0.01, 0.78, "",
            "Vertical position of the distant rooftop and treeline band."),
    BW_KNOB(double, wire_y, "wire_y", "wire height", lever, "wire", float, 0.18, 0.72, 0.01, 0.42, "",
            "Vertical position of the upper wire."),
    BW_KNOB(double, wire_sag, "wire_sag", "wire sag", lever, "wire", float, 0.2, 10, 0.1, 3.2, "",
            "Center sag in grid cells."),
    BW_KNOB(int, wire_count, "wire_count", "wire count", lever, "wire", int, 1, 2, 1, 1, "",
            "One power line or a lower telephone-row pair."),
    BW_KNOB(int, max_birds, "max_birds", "max birds", lever, "birds", int, 1, 30, 1, 12, "",
            "Capacity cap for settled and incoming birds."),
    BW_KNOB(double, perch_spacing, "perch_spacing", "spacing", lever, "birds", float, 2.5, 12, 0.25, 5.5, "",
            "Minimum space between selected perches on the same wire."),
    BW_KNOB(int, arrival_every, "arrival_every", "arrival every", event, "arrivals", int, 30, 900, 10, 190, "bird-land",
            "Average ticks between steady-state arriving birds."),
    BW_KNOB(double, pair_chance, "pair_chance", "pair chance", event_mod, "arrivals", float, 0, 1, 0.01, 0.22, "",
            "Chance that an arrival event brings a second bird."),
    BW_KNOB(double, bob_chance, "bob_chance", "bob chance", event, "idle", float, 0, 0.02, 0.0005, 0.003, "bird-bob",
            "Per-bird idle chance for a preen, shuffle, or bob."),
    BW_KNOB(int, takeoff_every, "takeoff_every", "takeoff every", event, "takeoff", int, 120, 1800, 20, 540, "single-takeoff",
            "Average ticks between natural departure checks."),
    BW_KNOB(double, flock_chance, "flock_chance", "flock chance", event_mod, "takeoff", float, 0, 1, 0.01, 0.24, "flock-takeoff",
            "Chance that a departure check startles a nearby cluster."),
    BW_KNOB(int, quiet_dur, "quiet_dur", "quiet dur", event_mod, "quiet", int, 120, 2400, 30, 720, "quiet-wire",
            "Suppression window where the wire stays empty or near-empty."),
    BW_KNOB(double, quiet_arrival, "quiet_arrival", "quiet arrivals", event_mod, "quiet", float, 0.01, 0.5, 0.01, 0.12, "",
            "Arrival-rate multiplier while quiet-wire is active."),
};

// The Go's withDefaults. A negative pair chance means none, where a negative bob or flock chance
// takes the default, as in the Go. The Go turns a negative pair chance into 0, which settled again
// is the default; kept negative here, it lands no pairs all the same and settles to itself, so a
// restored wire's settings (settled again) keep it.
static void bw_settle(void *settings) {
    struct bw_settings *s = settings;
    if (s->intro_dur <= 0) {
        s->intro_dur = 180;
    }
    if (s->intro_land_every <= 0) {
        s->intro_land_every = 28;
    }
    s->intro_target = s->intro_target <= 0 ? 5 : ambience_imin(s->intro_target, 24);
    if (s->ending_dur <= 0) {
        s->ending_dur = 180;
    }
    if (s->outro_every <= 0) {
        s->outro_every = 26;
    }
    if (s->residual_life <= 0) {
        s->residual_life = 90;
    }
    if (s->sky_hue == 0) {
        s->sky_hue = 34;
    }
    s->sky_sat = ambience_clamp01(s->sky_sat <= 0 ? 0.52 : s->sky_sat);
    s->top_light = ambience_clamp01(s->top_light <= 0 ? 0.20 : s->top_light);
    s->horizon_light = ambience_clamp01(s->horizon_light <= 0 ? 0.56 : s->horizon_light);
    s->horizon_y = fmin(0.94, fmax(0.55, s->horizon_y <= 0 ? 0.78 : s->horizon_y));
    s->wire_y = fmin(0.72, fmax(0.18, s->wire_y <= 0 ? 0.42 : s->wire_y));
    s->wire_sag = s->wire_sag <= 0 ? 3.2 : fmin(10, s->wire_sag);
    s->wire_count = s->wire_count <= 0 ? 1 : ambience_imin(s->wire_count, 2);
    s->max_birds = s->max_birds <= 0 ? 12 : ambience_imin(s->max_birds, 36);
    s->perch_spacing = s->perch_spacing <= 0 ? 5.5 : fmax(2.5, s->perch_spacing);
    if (s->arrival_every <= 0) {
        s->arrival_every = 190;
    }
    if (s->pair_chance == 0) {
        s->pair_chance = 0.22;
    }
    s->pair_chance = fmin(1, s->pair_chance);
    if (s->bob_chance <= 0) {
        s->bob_chance = 0.003;
    }
    if (s->takeoff_every <= 0) {
        s->takeoff_every = 540;
    }
    s->flock_chance = s->flock_chance <= 0 ? 0.24 : fmin(1, s->flock_chance);
    if (s->quiet_dur <= 0) {
        s->quiet_dur = 720;
    }
    s->quiet_arrival = s->quiet_arrival <= 0 ? 0.12 : fmin(1, s->quiet_arrival);
}

enum bw_state : uint8_t { bw_arriving, bw_perched, bw_departing, bw_gone };

struct bw_bird {
    int id;
    enum bw_state state;
    double x, y, start_x, start_y, target_x, target_y;
    int wire, facing, age, t, duration;
    double phase;
    int bob_ticks, perched;
    int64_t depart_at;
};

// Its counters and birds first: the tests read them.
struct birds_on_a_wire {
    int64_t tick;
    int intro_ticks, intro_target;
    int ending_ticks, quiet_ticks;
    int arrival_ticks, takeoff_ticks;
    bool ended;
    int next_id;
    struct bw_bird *birds;
    size_t birds_len, birds_cap;
    struct allocator *a;
    int w, h;
    struct ambience_grid grid;
    struct ambience_rng rng;
    struct bw_settings s;
    struct ambience_log log;
};

// ---- the wire and the frame

// The wire's height at x: sagging most at the middle, the second wire below the first, and kept
// off the frame's edges.
static double bw_wire_y(const struct birds_on_a_wire *e, double x, int wire) {
    if (e->h <= 1) {
        return 0;
    }
    double t = e->w > 1 ? x / (double)(e->w - 1) : 0.5;
    double curve = 1 - musl_pow(2 * t - 1, 2);
    double y = e->s.wire_y * (double)(e->h - 1) + e->s.wire_sag * curve + (double)wire * fmax(5, (double)e->h * 0.13);
    double max_y = fmax(0, (double)e->h - 3);
    if (y > max_y) {
        y = max_y;
    }
    return y < 2 ? 2 : y;
}

static void bw_set(struct birds_on_a_wire *e, int x, int y, struct ambience_rgba c) {
    if (x < 0 || y < 0 || x >= e->w || y >= e->h) {
        return;
    }
    *ambience_cell(&e->grid, x, y) = (struct ambience_pixel){.filled = true, .c = c};
}

// Rooftops and treetops along the horizon, dark against the sky.
static void bw_paint_silhouette(struct birds_on_a_wire *e) {
    if (e->h <= 0 || e->w <= 0) {
        return;
    }
    int horizon = ambience_imax(0, (int)round(e->s.horizon_y * (double)(e->h - 1)));
    struct ambience_rgba dark = ambience_hsl_to_rgb(e->s.sky_hue + 205, 0.18, fmax(0.035, e->s.top_light * 0.24));
    for (int x = 0; x < e->w; x++) {
        double wave = musl_sin((double)x * 0.19 + 0.8) + 0.55 * musl_sin((double)x * 0.47);
        int top = horizon + (int)round(1.5 + wave * 1.8);
        int seg = x % 19;
        if (seg >= 3 && seg <= 9) {
            top -= 3 - abs(seg - 6);
        }
        if (top < horizon - 4) {
            top = horizon - 4;
        }
        if (top > e->h - 1) {
            top = e->h - 1;
        }
        for (int y = top; y < e->h; y++) {
            bw_set(e, x, y, dark);
        }
    }
}

static void bw_paint_wires(struct birds_on_a_wire *e) {
    static const struct ambience_rgba wire = {21, 18, 20, 255};
    for (int w = 0; w < e->s.wire_count; w++) {
        int prev_y = (int)round(bw_wire_y(e, 0, w));
        for (int x = 0; x < e->w; x++) {
            int y = (int)round(bw_wire_y(e, (double)x, w));
            bw_set(e, x, y, wire);
            if (abs(y - prev_y) > 0) {
                bw_set(e, x, prev_y, wire);
            }
            prev_y = y;
        }
    }
}

// A perched bird: body, tail and head, its head bobbing while it shuffles.
static void bw_paint_perched(struct birds_on_a_wire *e, const struct bw_bird *b) {
    static const struct ambience_rgba c = {17, 15, 18, 255};
    int x = (int)round(b->x);
    int y = (int)round(b->y);
    if (b->bob_ticks > 0) {
        y -= (int)round(musl_sin((double)b->bob_ticks * 0.42) * 0.7);
    }
    int f = b->facing == 0 ? 1 : b->facing;
    bw_set(e, x, y - 1, c);
    bw_set(e, x - f, y - 1, c);
    bw_set(e, x, y - 2, c);
    bw_set(e, x + f, y - 2, c);
    bw_set(e, x - 2 * f, y - 1, c);
    if (b->bob_ticks > 12) {
        bw_set(e, x - f, y - 3, c);
    }
    bw_set(e, x, y, c);
}

// A flying bird: a body and two wings flapping up and down.
static void bw_paint_flying(struct birds_on_a_wire *e, const struct bw_bird *b) {
    static const struct ambience_rgba c = {16, 14, 18, 255};
    int x = (int)round(b->x);
    int y = (int)round(b->y);
    int f = b->facing == 0 ? 1 : b->facing;
    double flap = musl_sin((double)e->tick * 0.38 + b->phase);
    int wing_y = flap < 0 ? 1 : -1;
    bw_set(e, x, y, c);
    bw_set(e, x + f, y, c);
    bw_set(e, x - f, y + wing_y, c);
    bw_set(e, x - 2 * f, y + wing_y * 2, c);
    bw_set(e, x + 2 * f, y - wing_y, c);
}

static void bw_render(struct birds_on_a_wire *e) {
    const struct bw_settings *s = &e->s;
    for (int y = 0; y < e->h; y++) {
        double t = e->h > 1 ? (double)y / (double)(e->h - 1) : 0.0;
        double light = s->top_light + (s->horizon_light - s->top_light) * musl_pow(t, 1.35);
        double sat = s->sky_sat * (0.92 - 0.18 * t);
        struct ambience_rgba c = ambience_hsl_to_rgb(s->sky_hue + 7 * t, ambience_clamp01(sat), ambience_clamp01(light));
        for (int x = 0; x < e->w; x++) {
            *ambience_cell(&e->grid, x, y) = (struct ambience_pixel){.filled = true, .c = c};
        }
    }
    bw_paint_silhouette(e);
    bw_paint_wires(e);
    for (size_t i = 0; i < e->birds_len; i++) {
        const struct bw_bird *b = &e->birds[i];
        if (b->state == bw_departing || b->state == bw_arriving) {
            bw_paint_flying(e, b);
        } else if (b->state == bw_perched) {
            bw_paint_perched(e, b);
        }
    }
}

// Each bird kept to a wire there is, and those arriving or perched set on its line again.
static void bw_retarget(struct birds_on_a_wire *e) {
    for (size_t i = 0; i < e->birds_len; i++) {
        struct bw_bird *b = &e->birds[i];
        if (b->wire >= e->s.wire_count) {
            b->wire = e->s.wire_count - 1;
        }
        if (b->wire < 0) {
            b->wire = 0;
        }
        if (b->state == bw_arriving || b->state == bw_perched) {
            b->target_y = bw_wire_y(e, b->target_x, b->wire) - 1;
            if (b->state == bw_perched) {
                b->y = bw_wire_y(e, b->x, b->wire) - 1;
            }
        }
    }
}

// ---- lifetime

static void bw_init(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings) {
    struct birds_on_a_wire *e = self;
    e->a = a;
    e->w = ambience_imax(1, w);
    e->h = ambience_imax(1, h);
    ambience_grid_init(&e->grid, a, e->w, e->h);
    e->rng = ambience_rng_new(seed);
    memcpy(&e->s, settings, sizeof e->s);
    ambience_log_init(&e->log, a);
    e->arrival_ticks = 1;
    e->takeoff_ticks = e->s.takeoff_every;
    e->intro_target = e->s.intro_target;
    e->next_id = 1;
    bw_render(e);
}

static void bw_drop_birds(struct birds_on_a_wire *e) {
    if (e->birds != nullptr) {
        ALLOC_DROP(e->a, e->birds, e->birds_cap);
    }
    e->birds = nullptr;
    e->birds_len = e->birds_cap = 0;
}

static void bw_drop(void *self) {
    struct birds_on_a_wire *e = self;
    ambience_grid_drop(&e->grid);
    bw_drop_birds(e);
    ambience_log_drop(&e->log);
}

// A new size sets the birds on the wire's new line and repaints.
static void bw_resize(void *self, int w, int h) {
    struct birds_on_a_wire *e = self;
    e->w = ambience_imax(1, w);
    e->h = ambience_imax(1, h);
    ambience_grid_resize(&e->grid, e->w, e->h);
    bw_retarget(e);
    bw_render(e);
}

static void bw_configure(void *self, const void *settings) {
    struct birds_on_a_wire *e = self;
    memcpy(&e->s, settings, sizeof e->s);
    if (e->intro_target > e->s.intro_target) {
        e->intro_target = e->s.intro_target;
    }
    bw_retarget(e);
    bw_render(e);
}

static const void *bw_get_settings(void *self) {
    struct birds_on_a_wire *e = self;
    return &e->s;
}

// ---- counting

static int bw_count(const struct birds_on_a_wire *e, bool arriving, bool perched, bool departing) {
    int n = 0;
    for (size_t i = 0; i < e->birds_len; i++) {
        enum bw_state st = e->birds[i].state;
        n += (st == bw_arriving && arriving) || (st == bw_perched && perched) || (st == bw_departing && departing) ? 1 : 0;
    }
    return n;
}

static int bw_count_perched(const struct birds_on_a_wire *e) {
    return bw_count(e, false, true, false);
}

// Arriving or perched: the birds the intro counts towards its target.
static int bw_count_settling(const struct birds_on_a_wire *e) {
    return bw_count(e, true, true, false);
}

// The index of the nth perched bird, in list order.
static size_t bw_nth_perched(const struct birds_on_a_wire *e, int n) {
    for (size_t i = 0; i < e->birds_len; i++) {
        if (e->birds[i].state == bw_perched && n-- == 0) {
            return i;
        }
    }
    fault("birds-on-a-wire: fewer perched birds than counted");
}

static bool bw_can_accept(const struct birds_on_a_wire *e) {
    int active = 0;
    for (size_t i = 0; i < e->birds_len; i++) {
        active += e->birds[i].state != bw_departing && e->birds[i].state != bw_gone ? 1 : 0;
    }
    return active < e->s.max_birds;
}

// A base jittered by up to spread either way; a base of 1 or less draws nothing.
static int bw_jitter(struct birds_on_a_wire *e, int base, double spread) {
    if (base <= 1) {
        return 1;
    }
    double f = (double)base * (1 + spread * (ambience_rng_float(&e->rng) * 2 - 1));
    return ambience_imax(1, (int)round(f));
}

// ---- arrivals and departures

static bool bw_perch_free(const struct birds_on_a_wire *e, double x, int wire) {
    for (size_t i = 0; i < e->birds_len; i++) {
        const struct bw_bird *b = &e->birds[i];
        if (b->state == bw_departing || b->state == bw_gone || b->wire != wire) {
            continue;
        }
        double bx = b->state == bw_perched ? b->x : b->target_x;
        if (fabs(bx - x) < e->s.perch_spacing) {
            return false;
        }
    }
    return true;
}

static bool bw_pick_free_perch(struct birds_on_a_wire *e, double *x, int *wire) {
    if (e->w < 8) {
        *x = (double)e->w / 2;
        *wire = 0;
        return true;
    }
    double margin = fmin(7, fmax(2, (double)e->w * 0.08));
    for (int attempt = 0; attempt < 80; attempt++) {
        int w = ambience_rng_intn(&e->rng, e->s.wire_count);
        double px = margin + ambience_rng_float(&e->rng) * fmax(1, (double)e->w - 1 - 2 * margin);
        if (bw_perch_free(e, px, w)) {
            *x = px;
            *wire = w;
            return true;
        }
    }
    return false;
}

// A bird flying in from the nearer side to a free place on a wire.
static bool bw_spawn_bird(struct birds_on_a_wire *e) {
    if (!bw_can_accept(e)) {
        return false;
    }
    double x;
    int wire;
    if (!bw_pick_free_perch(e, &x, &wire)) {
        return false;
    }
    double target_y = bw_wire_y(e, x, wire) - 1;
    bool from_left = ambience_rng_intn(&e->rng, 2) == 0;
    if (x < (double)e->w * 0.35) {
        from_left = true;
    } else if (x > (double)e->w * 0.65) {
        from_left = false;
    }
    double start_x = from_left ? -5.0 : (double)(e->w + 5);
    double start_y = target_y - (6 + ambience_rng_float(&e->rng) * 10);
    double dist = musl_hypot(x - start_x, target_y - start_y);
    struct bw_bird b = {
        .id = e->next_id,
        .state = bw_arriving,
        .x = start_x,
        .y = start_y,
        .start_x = start_x,
        .start_y = start_y,
        .target_x = x,
        .target_y = target_y,
        .wire = wire,
        .facing = from_left ? 1 : -1,
        .duration = (int)fmax(42, fmin(150, dist * 1.8)),
    };
    b.phase = ambience_rng_float(&e->rng) * AMBIENCE_PI * 2;
    e->next_id++;
    AMBIENCE_RESERVE(e->a, e->birds, e->birds_cap, e->birds_len + 1);
    e->birds[e->birds_len++] = b;
    return true;
}

// One bird, or by chance a pair.
static bool bw_spawn_arrival_group(struct birds_on_a_wire *e, bool manual) {
    if (e->ended || e->ending_ticks > 0) {
        return false;
    }
    int count = ambience_rng_float(&e->rng) < e->s.pair_chance ? 2 : 1;
    int spawned = 0;
    for (int i = 0; i < count; i++) {
        spawned += bw_spawn_bird(e) ? 1 : 0;
    }
    if (spawned > 0 && manual) {
        ambience_log_add(&e->log, e->tick, STR("bird-land"), "%d bird arrival triggered", spawned);
    }
    return spawned > 0;
}

// A perched bird shuffles, its head bobbing, and sometimes turns round.
static void bw_start_bob(struct birds_on_a_wire *e, size_t i, bool manual) {
    struct bw_bird *b = &e->birds[i];
    b->bob_ticks = 34 + ambience_rng_intn(&e->rng, 26);
    if (ambience_rng_float(&e->rng) < 0.25) {
        b->facing *= -1;
        if (b->facing == 0) {
            b->facing = 1;
        }
    }
    if (manual) {
        ambience_log_add(&e->log, e->tick, STR("bird-bob"), "bird %d shuffled", b->id);
    }
}

static bool bw_start_random_bob(struct birds_on_a_wire *e, bool manual) {
    int n = (int)e->birds_len;
    for (int attempt = 0; attempt < n * 2; attempt++) {
        size_t i = (size_t)ambience_rng_intn(&e->rng, n);
        if (e->birds[i].state == bw_perched) {
            bw_start_bob(e, i, manual);
            return true;
        }
    }
    return false;
}

// A bird lifts off and flies out of the frame, often the way it faces.
static void bw_start_departing(struct birds_on_a_wire *e, size_t i) {
    struct bw_bird *b = &e->birds[i];
    b->state = bw_departing;
    b->start_x = b->x;
    b->start_y = b->y;
    b->t = 0;
    b->duration = 48 + ambience_rng_intn(&e->rng, 48);
    if (b->facing == 0) {
        b->facing = 1;
    }
    if (ambience_rng_float(&e->rng) < 0.35) {
        b->facing *= -1;
    }
    b->target_x = b->facing < 0 ? -6 : (double)(e->w + 6);
    b->target_y = b->y - (10 + ambience_rng_float(&e->rng) * 10);
    b->bob_ticks = 0;
    b->depart_at = 0;
}

static bool bw_start_single_takeoff(struct birds_on_a_wire *e, bool manual) {
    int perched = bw_count_perched(e);
    if (perched == 0) {
        return false;
    }
    size_t i = bw_nth_perched(e, ambience_rng_intn(&e->rng, perched));
    int id = e->birds[i].id;
    bw_start_departing(e, i);
    if (manual) {
        ambience_log_add(&e->log, e->tick, STR("single-takeoff"), "bird %d lifted off", id);
    }
    return true;
}

// Up to limit perched birds lift off together: those on one bird's wire near it, or with broad,
// any.
static bool bw_start_cluster_takeoff(struct birds_on_a_wire *e, int limit, bool broad) {
    int perched = bw_count_perched(e);
    if (perched == 0 || limit <= 0) {
        return false;
    }
    if (limit > perched) {
        limit = perched;
    }
    struct bw_bird anchor = e->birds[bw_nth_perched(e, ambience_rng_intn(&e->rng, perched))];
    size_t first = bw_nth_perched(e, 0);
    double radius = broad ? (double)e->w : 18.0;
    int selected = 0;
    // A bird departing here was perched when the list was taken, and no later bird changes, so
    // walking the list live sees what the Go's list of perched indices holds.
    for (size_t i = 0; i < e->birds_len && selected < limit; i++) {
        const struct bw_bird *b = &e->birds[i];
        if (b->state != bw_perched) {
            continue;
        }
        if (broad || (b->wire == anchor.wire && fabs(b->x - anchor.x) <= radius)) {
            bw_start_departing(e, i);
            selected++;
        }
    }
    if (selected == 0) {
        bw_start_departing(e, first);
    }
    return true;
}

static bool bw_start_flock_takeoff(struct birds_on_a_wire *e, bool manual) {
    if (bw_count_perched(e) == 0) {
        return false;
    }
    int n = 2 + ambience_rng_intn(&e->rng, 3);
    bool ok = bw_start_cluster_takeoff(e, n, false);
    if (ok && manual) {
        ambience_log_add(&e->log, e->tick, STR("flock-takeoff"), "nearby birds startled together");
    }
    return ok;
}

static int bw_quiet_arrival_every(const struct birds_on_a_wire *e) {
    return ambience_imax(1, (int)((double)e->s.arrival_every / fmax(0.02, e->s.quiet_arrival)));
}

// Most of the wire lifts off and arrivals slow right down.
static void bw_start_quiet(struct birds_on_a_wire *e) {
    e->quiet_ticks = e->s.quiet_dur;
    e->arrival_ticks = bw_quiet_arrival_every(e);
    (void)bw_start_cluster_takeoff(e, (int)ceil((double)bw_count_perched(e) * 0.65), true);
    ambience_log_add(&e->log, e->tick, STR("quiet-wire"), "arrivals suppressed for %d ticks", e->quiet_ticks);
}

// An empty wire, birds landing quickly until the intro's target is reached.
static void bw_start_intro(struct birds_on_a_wire *e) {
    e->ended = false;
    e->ending_ticks = 0;
    e->quiet_ticks = 0;
    e->birds_len = 0;
    e->intro_ticks = e->s.intro_dur;
    e->intro_target = e->s.intro_target;
    e->arrival_ticks = 1;
    e->takeoff_ticks = e->s.takeoff_every;
    ambience_log_add(&e->log, e->tick, STR("intro"), "wire reset; first arrivals target %d", e->intro_target);
}

// No more arrivals, and every perched bird given a time to leave by.
static void bw_start_ending(struct birds_on_a_wire *e) {
    e->intro_ticks = 0;
    e->intro_target = 0;
    e->quiet_ticks = 0;
    e->ending_ticks = e->s.ending_dur;
    e->arrival_ticks = e->s.arrival_every;
    e->ended = false;
    for (size_t i = 0; i < e->birds_len; i++) {
        if (e->birds[i].state == bw_perched) {
            e->birds[i].depart_at = e->tick + ambience_rng_intn(&e->rng, ambience_imax(1, e->s.residual_life + 1));
        }
    }
    ambience_log_add(&e->log, e->tick, STR("ending"), "emptying wire over %d ticks", e->ending_ticks);
}

// Birds leave on the outro's beat and at their own times; when it runs out the wire is empty.
static void bw_run_ending(struct birds_on_a_wire *e) {
    if (e->tick % ambience_imax(1, e->s.outro_every) == 0) {
        if (bw_count_perched(e) > 1 && ambience_rng_float(&e->rng) < 0.35) {
            (void)bw_start_cluster_takeoff(e, 2, false);
        } else {
            (void)bw_start_single_takeoff(e, false);
        }
    }
    for (size_t i = 0; i < e->birds_len; i++) {
        const struct bw_bird *b = &e->birds[i];
        if (b->state == bw_perched && b->depart_at > 0 && e->tick >= b->depart_at) {
            bw_start_departing(e, i);
        }
    }
    e->ending_ticks--;
    if (e->ending_ticks <= 0) {
        e->ending_ticks = 0;
        e->birds_len = 0;
        e->ended = true;
        ambience_log_add(&e->log, e->tick, STR("ending"), "wire empty");
    }
}

static int bw_current_arrival_every(const struct birds_on_a_wire *e) {
    if (e->intro_target > 0 && bw_count_settling(e) < e->intro_target) {
        return e->s.intro_land_every;
    }
    if (e->quiet_ticks > 0) {
        return bw_quiet_arrival_every(e);
    }
    return e->s.arrival_every;
}

static void bw_roll_arrivals(struct birds_on_a_wire *e) {
    if (--e->arrival_ticks > 0) {
        return;
    }
    int base = bw_current_arrival_every(e);
    if (bw_can_accept(e)) {
        (void)bw_spawn_arrival_group(e, false);
    }
    e->arrival_ticks = bw_jitter(e, base, 0.45);
}

static void bw_roll_takeoffs(struct birds_on_a_wire *e) {
    if (--e->takeoff_ticks > 0) {
        return;
    }
    int perched = bw_count_perched(e);
    if (perched > 0) {
        if (perched >= 3 && ambience_rng_float(&e->rng) < e->s.flock_chance) {
            (void)bw_start_flock_takeoff(e, false);
        } else {
            (void)bw_start_single_takeoff(e, false);
        }
    }
    e->takeoff_ticks = bw_jitter(e, e->s.takeoff_every, 0.5);
}

static void bw_roll_idle(struct birds_on_a_wire *e) {
    for (size_t i = 0; i < e->birds_len; i++) {
        if (e->birds[i].state != bw_perched || e->birds[i].bob_ticks > 0) {
            continue;
        }
        if (ambience_rng_float(&e->rng) < e->s.bob_chance) {
            bw_start_bob(e, i, false);
        }
    }
}

// Flying birds ease along an arc to their targets, landing or leaving at the end; perched ones
// sit on the wire and settle from a bob.
static void bw_advance_birds(struct birds_on_a_wire *e) {
    for (size_t i = 0; i < e->birds_len; i++) {
        struct bw_bird *b = &e->birds[i];
        b->age++;
        if (b->state == bw_arriving || b->state == bw_departing) {
            b->t++;
            double t = ambience_clamp01((double)b->t / (double)ambience_imax(1, b->duration));
            double s = t * t * (3 - 2 * t);
            b->x = b->start_x + (b->target_x - b->start_x) * s;
            b->y = b->start_y + (b->target_y - b->start_y) * s - musl_sin(t * AMBIENCE_PI) * 2.6;
            if (b->t < b->duration) {
                continue;
            }
            if (b->state == bw_departing) {
                b->state = bw_gone;
                continue;
            }
            b->state = bw_perched;
            b->x = b->target_x;
            b->y = bw_wire_y(e, b->target_x, b->wire) - 1;
            b->t = 0;
            b->perched = 0;
            b->duration = 0;
            b->bob_ticks = 10 + ambience_rng_intn(&e->rng, 18);
            ambience_log_add(&e->log, e->tick, STR("bird-land"), "bird %d settled", b->id);
        } else if (b->state == bw_perched) {
            b->perched++;
            b->target_y = bw_wire_y(e, b->x, b->wire) - 1;
            b->y = b->target_y;
            if (b->bob_ticks > 0) {
                b->bob_ticks--;
            }
        }
    }
    size_t kept = 0;
    for (size_t i = 0; i < e->birds_len; i++) {
        if (e->birds[i].state != bw_gone) {
            e->birds[kept++] = e->birds[i];
        }
    }
    e->birds_len = kept;
}

static void bw_step(void *self) {
    struct birds_on_a_wire *e = self;
    e->tick++;
    if (e->intro_ticks > 0) {
        e->intro_ticks--;
        if (e->intro_ticks == 0) {
            e->intro_target = 0;
        }
    }
    if (e->quiet_ticks > 0) {
        e->quiet_ticks--;
    }
    bw_advance_birds(e);
    if (e->ending_ticks > 0) {
        bw_run_ending(e);
    } else if (!e->ended) {
        bw_roll_arrivals(e);
        bw_roll_takeoffs(e);
        bw_roll_idle(e);
        if (e->intro_ticks == 0 && e->intro_target > 0 && bw_count_settling(e) >= e->intro_target) {
            e->intro_target = 0;
        }
    }
    bw_render(e);
}

static const struct ambience_grid *bw_frame(void *self) {
    struct birds_on_a_wire *e = self;
    return &e->grid;
}

// A takeoff or bob with no bird to do it is still taken, and logged as such, as in the Go. So is a
// landing with no room (the wire full, or emptying or empty): the Go refuses it, and its server
// then answers that the event is unknown, where false here means only that.
static bool bw_trigger(void *self, str name) {
    struct birds_on_a_wire *e = self;
    if (str_eq(name, STR("intro"))) {
        bw_start_intro(e);
    } else if (str_eq(name, STR("ending"))) {
        bw_start_ending(e);
    } else if (str_eq(name, STR("bird-land"))) {
        if (!bw_spawn_arrival_group(e, true)) {
            ambience_log_add(&e->log, e->tick, STR("bird-land"), "no room on the wire");
        }
    } else if (str_eq(name, STR("bird-bob"))) {
        if (!bw_start_random_bob(e, true)) {
            ambience_log_add(&e->log, e->tick, STR("bird-bob"), "empty wire stayed still");
        }
    } else if (str_eq(name, STR("single-takeoff"))) {
        if (!bw_start_single_takeoff(e, true)) {
            ambience_log_add(&e->log, e->tick, STR("single-takeoff"), "empty wire stayed still");
        }
    } else if (str_eq(name, STR("flock-takeoff"))) {
        if (!bw_start_flock_takeoff(e, true)) {
            ambience_log_add(&e->log, e->tick, STR("flock-takeoff"), "empty wire stayed still");
        }
    } else if (str_eq(name, STR("quiet-wire"))) {
        bw_start_quiet(e);
    } else {
        return false;
    }
    bw_render(e);
    return true;
}

static enum ambience_lifecycle bw_lifecycle(void *self) {
    struct birds_on_a_wire *e = self;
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

// ---- the wire

// The bytes a bird takes on the wire.
static constexpr size_t bw_bird_wire_bytes = 4 + 1 + sizeof(double[7]) + sizeof(int32_t[7]) + sizeof(int64_t);

// The Go's BirdsOnAWireSnapshot, as both the snapshot and the persisted state carry it.
static void bw_put(void *self, struct buf *out) {
    struct birds_on_a_wire *e = self;
    ambience_put_i64(out, e->tick);
    ambience_put_u8(out, bw_lifecycle(e));
    ambience_put_u32(out, (uint32_t)e->birds_len);
    for (size_t i = 0; i < e->birds_len; i++) {
        const struct bw_bird *b = &e->birds[i];
        ambience_put_i32(out, b->id);
        ambience_put_u8(out, b->state);
        ambience_put_f64(out, b->x);
        ambience_put_f64(out, b->y);
        ambience_put_f64(out, b->start_x);
        ambience_put_f64(out, b->start_y);
        ambience_put_f64(out, b->target_x);
        ambience_put_f64(out, b->target_y);
        ambience_put_i32(out, b->wire);
        ambience_put_i32(out, b->facing);
        ambience_put_i32(out, b->age);
        ambience_put_i32(out, b->t);
        ambience_put_i32(out, b->duration);
        ambience_put_f64(out, b->phase);
        ambience_put_i32(out, b->bob_ticks);
        ambience_put_i32(out, b->perched);
        ambience_put_i64(out, b->depart_at);
    }
    ambience_put_i32(out, e->intro_ticks);
    ambience_put_i32(out, e->intro_target);
    ambience_put_i32(out, e->ending_ticks);
    ambience_put_i32(out, e->quiet_ticks);
    ambience_put_i32(out, e->arrival_ticks);
    ambience_put_i32(out, e->takeoff_ticks);
    ambience_put_u8(out, e->ended);
    ambience_put_i32(out, e->next_id);
    ambience_put_u64(out, e->rng.state);
}

// Reads what bw_put wrote, applying it only when all of it was there; then the birds are set on
// the wire and the frame repainted, as in the Go. A bird in a state the C doesn't know is gone.
STATUS static enum status bw_restore(void *self, struct ambience_wire *in, struct error *err) {
    (void)err;
    struct birds_on_a_wire *e = self;
    struct birds_on_a_wire next = *e;
    next.tick = ambience_get_i64(in);
    bool ended_phase = ambience_get_u8(in) == ambience_lifecycle_ended;
    size_t n = ambience_get_count(in, bw_bird_wire_bytes);
    struct bw_bird *birds = n == 0 ? nullptr : ALLOC(e->a, struct bw_bird, n);
    for (size_t i = 0; i < n; i++) {
        struct bw_bird *b = &birds[i];
        b->id = ambience_get_i32(in);
        uint8_t state = ambience_get_u8(in);
        b->state = state <= bw_gone ? (enum bw_state)state : bw_gone;
        b->x = ambience_get_f64(in);
        b->y = ambience_get_f64(in);
        b->start_x = ambience_get_f64(in);
        b->start_y = ambience_get_f64(in);
        b->target_x = ambience_get_f64(in);
        b->target_y = ambience_get_f64(in);
        b->wire = ambience_get_i32(in);
        b->facing = ambience_get_i32(in);
        b->age = ambience_get_i32(in);
        b->t = ambience_get_i32(in);
        b->duration = ambience_get_i32(in);
        b->phase = ambience_get_f64(in);
        b->bob_ticks = ambience_get_i32(in);
        b->perched = ambience_get_i32(in);
        b->depart_at = ambience_get_i64(in);
    }
    next.intro_ticks = ambience_get_i32(in);
    next.intro_target = ambience_get_i32(in);
    next.ending_ticks = ambience_get_i32(in);
    next.quiet_ticks = ambience_get_i32(in);
    next.arrival_ticks = ambience_get_i32(in);
    next.takeoff_ticks = ambience_get_i32(in);
    next.ended = ambience_get_u8(in) != 0 || ended_phase;
    next.next_id = ambience_get_i32(in);
    uint64_t state = ambience_get_u64(in);
    if (in->bad) {
        if (birds != nullptr) {
            ALLOC_DROP(e->a, birds, n);
        }
        return status_ok; // the envelope's check says what was cut short
    }
    *e = next;
    bw_drop_birds(e);
    e->birds = birds;
    e->birds_len = e->birds_cap = n;
    if (e->next_id <= 0) {
        e->next_id = 1;
        for (size_t i = 0; i < n; i++) {
            if (birds[i].id >= e->next_id) {
                e->next_id = birds[i].id + 1;
            }
        }
    }
    if (e->arrival_ticks <= 0) {
        e->arrival_ticks = 1;
    }
    if (e->takeoff_ticks <= 0) {
        e->takeoff_ticks = e->s.takeoff_every;
    }
    if (state != 0) {
        ambience_rng_set_state(&e->rng, state);
    }
    bw_retarget(e);
    bw_render(e);
    return status_ok;
}

static void bw_entropy(void *self, int64_t delta) {
    struct birds_on_a_wire *e = self;
    ambience_rng_mix(&e->rng, delta);
}

static int64_t bw_tick(void *self) {
    struct birds_on_a_wire *e = self;
    return e->tick;
}

static struct ambience_log *bw_log(void *self) {
    struct birds_on_a_wire *e = self;
    return &e->log;
}

const struct ambience_effect_def ambience_birds_on_a_wire = {
    .name = AMBIENCE_S("birds-on-a-wire"),
    .ending_terminal = true,
    .bare_zero = true,
    .knobs = bw_knobs,
    .knob_count = sizeof bw_knobs / sizeof bw_knobs[0],
    .settings_size = sizeof(struct bw_settings),
    .size = sizeof(struct birds_on_a_wire),
    .settle = bw_settle,
    .init = bw_init,
    .drop = bw_drop,
    .resize = bw_resize,
    .step = bw_step,
    .frame = bw_frame,
    .trigger = bw_trigger,
    .settings = bw_get_settings,
    .configure = bw_configure,
    .snapshot = bw_put,
    .restore = bw_restore,
    .persist = bw_put,
    .restore_persisted = bw_restore,
    .entropy = bw_entropy,
    .tick = bw_tick,
    .lifecycle = bw_lifecycle,
    .log = bw_log,
};
