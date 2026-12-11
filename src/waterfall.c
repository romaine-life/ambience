// Waterfall: a calm sheet of water falling into a pool, wobbling as it falls, foaming where it
// lands, ripples spreading across the pool and mist drifting up off it; surges swell the flow,
// calms thin it, and mist bursts thicken the spray. The intro starts as a trickle, and the ending
// thins the fall to a thread before the flow comes back (the Go's sim/waterfall.go).
#include <string.h>

#include "ambience_internal.h"

struct wf_settings {
    int intro_dur;
    double intro_trickle, intro_mist;
    int ending_dur, ending_linger;
    double ending_mist;
    double width, wobble, speed, pool_y, pool_span;
    int mist_spawn, mist_max, ripple_every, ripple_max;
    double hue, hue_spread, sat, light_min, light_max;
    double surge_p, calm_p, mist_burst_p;
    int surge_dur;
    double surge_mult;
    int calm_dur;
    double calm_mult;
    int mist_burst_dur;
    double mist_burst_mult;
};

#define WF_KNOB(store, field, key, ...) AMBIENCE_KNOB_AS(store, struct wf_settings, field, key, __VA_ARGS__)

static const struct ambience_knob wf_knobs[] = {
    WF_KNOB(int, intro_dur, "intro_dur", "intro dur", spawn, "introduction", int, 10, 240, 5, 60, "intro",
            "Ticks spent ramping from a trickle into the full waterfall sheet."),
    WF_KNOB(double, intro_trickle, "intro_trickle", "intro trickle", spawn, "introduction", float, 0.05, 0.9, 0.05, 0.18, "",
            "Starting flow fraction during the intro before the sheet reaches full width."),
    WF_KNOB(double, intro_mist, "intro_mist", "intro mist", spawn, "introduction", float, 0, 1, 0.05, 0.25, "",
            "How much mist is already present at the beginning of the intro."),
    WF_KNOB(int, ending_dur, "ending_dur", "ending dur", end, "ending", int, 10, 240, 5, 60, "ending",
            "Ticks spent tapering the sheet back down toward a trickle."),
    WF_KNOB(int, ending_linger, "ending_linger", "ending linger", end, "ending", int, 0, 120, 5, 24, "",
            "Extra quiet ticks for ripples and mist to settle after the sheet weakens."),
    WF_KNOB(double, ending_mist, "ending_mist", "ending mist", end, "ending", float, 0, 1, 0.05, 0.2, "",
            "Fraction of mist that remains near the end of the outro."),
    WF_KNOB(double, width, "width", "sheet width", lever, "shape", float, 2, 24, 0.5, 7, "",
            "Base width of the waterfall sheet before events widen or narrow it."),
    WF_KNOB(double, wobble, "wobble", "sheet wobble", lever, "shape", float, 0, 5, 0.1, 1.8, "",
            "Side-to-side shimmer along the falling sheet."),
    WF_KNOB(double, speed, "speed", "flow speed", lever, "motion", float, 0.2, 2.5, 0.05, 1, "",
            "How quickly the sheet shimmer, mist rise, and pool accents move."),
    WF_KNOB(double, pool_y, "pool_y", "pool height", lever, "pool", float, 0.45, 0.9, 0.01, 0.72, "",
            "Vertical position of the pool surface as a fraction of the screen height."),
    WF_KNOB(double, pool_span, "pool_span", "pool span", lever, "pool", float, 0.12, 0.75, 0.01, 0.34, "",
            "Horizontal span of the visible pool beneath the waterfall."),
    WF_KNOB(int, mist_spawn, "mist_spawn", "mist 1/", lever, "accents", int, 1, 12, 1, 2, "",
            "One-in-N roll for new mist particles around the impact zone."),
    WF_KNOB(int, mist_max, "mist_max", "max mist", lever, "accents", int, 4, 120, 1, 48, "",
            "Maximum live mist particles drifting near the pool."),
    WF_KNOB(int, ripple_every, "ripple_every", "ripple every", lever, "accents", int, 1, 30, 1, 8, "",
            "Typical cadence between pool ripple beats, in ticks."),
    WF_KNOB(int, ripple_max, "ripple_max", "max ripples", lever, "accents", int, 1, 24, 1, 10, "",
            "Maximum live ripple fronts expanding across the pool."),
    WF_KNOB(double, hue, "hue", "hue", lever, "color", float, 160, 240, 1, 204, "",
            "Base hue of the water and mist accents."),
    WF_KNOB(double, hue_spread, "hue_sp", "hue spread", lever, "color", float, 0, 40, 1, 12, "",
            "Variation in hue across the sheet and mist accents."),
    WF_KNOB(double, sat, "sat", "saturation", lever, "color", float, 0.05, 1, 0.01, 0.48, "",
            "Overall color saturation of the water scene."),
    WF_KNOB(double, light_min, "lmin", "light min", lever, "color", float, 0.05, 0.9, 0.01, 0.45, "",
            "Minimum lightness used for the pool body and darker parts of the sheet."),
    WF_KNOB(double, light_max, "lmax", "light max", lever, "color", float, 0.05, 0.98, 0.01, 0.82, "",
            "Maximum lightness used for highlights, foam, and bright mist."),
    WF_KNOB(double, surge_p, "surge_p", "surge", event, "", float, 0, 0.02, 0.0005, 0, "surge",
            "Per-tick chance of a broader, louder surge in the waterfall sheet."),
    WF_KNOB(double, calm_p, "calm_p", "calm", event, "", float, 0, 0.02, 0.0005, 0, "calm",
            "Per-tick chance of the falls easing down into a quieter period."),
    WF_KNOB(double, mist_burst_p, "mist_burst_p", "mist burst", event, "", float, 0, 0.02, 0.0005, 0, "mist-burst",
            "Per-tick chance of the impact zone throwing off extra mist."),
    WF_KNOB(int, surge_dur, "surge_dur", "surge dur", event_mod, "surge", int, 10, 240, 5, 55, "",
            "Typical surge duration in ticks (jittered by +/-30%)."),
    WF_KNOB(double, surge_mult, "surge_mult", "surge x", event_mod, "surge", float, 1.05, 3, 0.05, 1.6, "",
            "Flow multiplier applied while a surge is active."),
    WF_KNOB(int, calm_dur, "calm_dur", "calm dur", event_mod, "calm", int, 10, 240, 5, 70, "",
            "Duration of a quieter, thinner waterfall period."),
    WF_KNOB(double, calm_mult, "calm_mult", "calm x", event_mod, "calm", float, 0.1, 1, 0.05, 0.55, "",
            "Flow multiplier applied while calm is active."),
    WF_KNOB(int, mist_burst_dur, "mist_burst_dur", "mist dur", event_mod, "mist-burst", int, 10, 240, 5, 40, "",
            "Duration of the extra-mist burst event."),
    WF_KNOB(double, mist_burst_mult, "mist_burst_mult", "mist x", event_mod, "mist-burst", float, 1.05, 4, 0.05, 2.5, "",
            "Mist density multiplier while a burst is active."),
};

// The Go's withDefaults: an unset intro or ending group takes its defaults whole.
static void wf_settle(void *settings) {
    struct wf_settings *s = settings;
    if (s->intro_dur == 0 && s->intro_trickle == 0 && s->intro_mist == 0) {
        s->intro_dur = 60;
        s->intro_trickle = 0.18;
        s->intro_mist = 0.25;
    } else {
        if (s->intro_dur <= 0) {
            s->intro_dur = 60;
        }
        if (s->intro_trickle <= 0) {
            s->intro_trickle = 0.18;
        }
        s->intro_mist = fmax(0, s->intro_mist);
    }
    s->intro_trickle = ambience_clamp01(s->intro_trickle);
    s->intro_mist = ambience_clamp01(s->intro_mist);
    if (s->ending_dur == 0 && s->ending_linger == 0 && s->ending_mist == 0) {
        s->ending_dur = 60;
        s->ending_linger = 24;
        s->ending_mist = 0.2;
    } else {
        if (s->ending_dur <= 0) {
            s->ending_dur = 60;
        }
        s->ending_linger = ambience_imax(0, s->ending_linger);
        s->ending_mist = fmax(0, s->ending_mist);
    }
    s->ending_mist = ambience_clamp01(s->ending_mist);
    if (s->width <= 0) {
        s->width = 7;
    }
    if (s->wobble <= 0) {
        s->wobble = 1.8; // a negative wobble goes to 0 and then, being 0, to the default
    }
    if (s->speed <= 0) {
        s->speed = 1.0;
    }
    s->pool_y = ambience_clamp01(s->pool_y <= 0 ? 0.72 : s->pool_y);
    s->pool_span = ambience_clamp01(s->pool_span <= 0 ? 0.34 : s->pool_span);
    if (s->mist_spawn <= 0) {
        s->mist_spawn = 2;
    }
    if (s->mist_max <= 0) {
        s->mist_max = 48;
    }
    if (s->ripple_every <= 0) {
        s->ripple_every = 8;
    }
    if (s->ripple_max <= 0) {
        s->ripple_max = 10;
    }
    if (s->hue == 0) {
        s->hue = 204;
    }
    if (s->hue_spread <= 0) {
        s->hue_spread = 12;
    }
    if (s->sat <= 0) {
        s->sat = 0.48;
    }
    if (s->light_min <= 0) {
        s->light_min = 0.45;
    }
    if (s->light_max <= 0) {
        s->light_max = 0.82;
    }
    if (s->light_max < s->light_min) {
        double t = s->light_min;
        s->light_min = s->light_max;
        s->light_max = t;
    }
    if (s->surge_dur <= 0) {
        s->surge_dur = 55;
    }
    if (s->surge_mult <= 0) {
        s->surge_mult = 1.6;
    }
    if (s->calm_dur <= 0) {
        s->calm_dur = 70;
    }
    if (s->calm_mult <= 0) {
        s->calm_mult = 0.55;
    }
    if (s->mist_burst_dur <= 0) {
        s->mist_burst_dur = 40;
    }
    if (s->mist_burst_mult <= 0) {
        s->mist_burst_mult = 2.5;
    }
}

struct wf_mist {
    double row, col, v_row, v_col;
    int life, max_life;
    struct ambience_rgba color;
};

struct wf_ripple {
    double col, radius, speed;
    int life, max_life;
    double strength;
};

// Its counters and lists first: the tests read them.
struct waterfall {
    int64_t tick;
    int surge_ticks, calm_ticks, mist_burst_ticks;
    int intro_ticks, intro_total;
    int ending_ticks, ending_total, ending_fade;
    int ripple_cooldown;
    struct wf_mist *mists;
    size_t mists_len, mists_cap;
    struct wf_ripple *ripples;
    size_t ripples_len, ripples_cap;
    struct allocator *a;
    int w, h;
    struct ambience_grid grid;
    struct ambience_rng rng;
    struct wf_settings s;
    struct ambience_log log;
};

static void wf_init(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings) {
    struct waterfall *f = self;
    f->a = a;
    f->w = w;
    f->h = h;
    ambience_grid_init(&f->grid, a, w, h);
    f->rng = ambience_rng_new(seed);
    memcpy(&f->s, settings, sizeof f->s);
    ambience_log_init(&f->log, a);
}

static void wf_drop_lists(struct waterfall *f) {
    if (f->mists != nullptr) {
        ALLOC_DROP(f->a, f->mists, f->mists_cap);
    }
    if (f->ripples != nullptr) {
        ALLOC_DROP(f->a, f->ripples, f->ripples_cap);
    }
    f->mists = nullptr;
    f->ripples = nullptr;
    f->mists_len = f->mists_cap = f->ripples_len = f->ripples_cap = 0;
}

static void wf_drop(void *self) {
    struct waterfall *f = self;
    ambience_grid_drop(&f->grid);
    wf_drop_lists(f);
    ambience_log_drop(&f->log);
}

// A new size starts from an empty grid, painted at the next step.
static void wf_resize(void *self, int w, int h) {
    struct waterfall *f = self;
    if (w <= 0 || h <= 0 || (w == f->w && h == f->h)) {
        return;
    }
    f->w = w;
    f->h = h;
    ambience_grid_resize(&f->grid, w, h);
}

// New settings; a new flow speed carries over to the mist and ripples already moving.
static void wf_configure(void *self, const void *settings) {
    struct waterfall *f = self;
    const struct wf_settings *next = settings;
    if (f->s.speed > 0 && next->speed != f->s.speed) {
        double ratio = next->speed / f->s.speed;
        for (size_t i = 0; i < f->mists_len; i++) {
            f->mists[i].v_row *= ratio;
            f->mists[i].v_col *= ratio;
        }
        for (size_t i = 0; i < f->ripples_len; i++) {
            f->ripples[i].speed *= 0.7 + 0.3 * ratio;
        }
    }
    memcpy(&f->s, settings, sizeof f->s);
}

static const void *wf_get_settings(void *self) {
    struct waterfall *f = self;
    return &f->s;
}

// How hard the water falls: swelled by a surge, thinned by a calm, a trickle at the intro's start,
// and fading to a thread through the ending.
static double wf_flow(const struct waterfall *f) {
    const struct wf_settings *s = &f->s;
    double flow = 1.0;
    if (f->surge_ticks > 0) {
        flow *= s->surge_mult;
    }
    if (f->calm_ticks > 0) {
        flow *= s->calm_mult;
    }
    if (f->intro_ticks > 0) {
        double progress = ambience_phase_progress(f->intro_total, f->intro_ticks);
        flow *= s->intro_trickle + (1 - s->intro_trickle) * progress;
    }
    if (f->ending_ticks > 0) {
        int elapsed = f->ending_total - f->ending_ticks;
        if (elapsed < f->ending_fade) {
            double fade = ambience_clamp01((double)elapsed / (double)ambience_imax(1, f->ending_fade - 1));
            flow *= 1 - 0.88 * fade;
        } else {
            flow *= 0.12;
        }
    }
    return flow < 0.05 ? 0.05 : flow;
}

// How much mist rises: more in a surge or a burst, less in a calm, the intro and the ending.
static double wf_mist_level(const struct waterfall *f) {
    const struct wf_settings *s = &f->s;
    double level = 1.0;
    if (f->surge_ticks > 0) {
        level *= 1.25;
    }
    if (f->calm_ticks > 0) {
        level *= 0.65;
    }
    if (f->mist_burst_ticks > 0) {
        level *= s->mist_burst_mult;
    }
    if (f->intro_ticks > 0) {
        double progress = ambience_phase_progress(f->intro_total, f->intro_ticks);
        level *= s->intro_mist + (1 - s->intro_mist) * progress;
    }
    if (f->ending_ticks > 0) {
        double progress = ambience_phase_progress(f->ending_total, f->ending_ticks);
        level *= 1 - (1 - s->ending_mist) * progress;
    }
    return level < 0.05 ? 0.05 : level;
}

static int wf_pool_row(const struct waterfall *f) {
    if (f->h <= 0) {
        return 0;
    }
    int row = (int)round(f->s.pool_y * (double)(f->h - 1));
    if (row < 6) {
        row = 6;
    }
    if (row > f->h - 4) {
        row = f->h - 4;
    }
    return row;
}

static void wf_pool_bounds(const struct waterfall *f, int *left, int *right) {
    int center = (int)round((double)f->w * 0.5);
    int half = ambience_imax(4, (int)round(f->s.pool_span * (double)f->w * 0.5));
    *left = ambience_imax(0, center - half);
    *right = center + half >= f->w ? f->w - 1 : center + half;
}

static bool wf_in_linger(const struct waterfall *f) {
    return f->ending_ticks > 0 && f->ending_total - f->ending_ticks >= f->ending_fade;
}

// A ripple from where the water lands, wider and quicker for a stronger flow.
static void wf_spawn_ripple(struct waterfall *f, double flow) {
    if (f->ripples_len >= (size_t)ambience_imax(0, f->s.ripple_max)) {
        return;
    }
    double center = (double)f->w * 0.5;
    struct wf_ripple r = {0};
    r.col = center + (ambience_rng_float(&f->rng) * 2 - 1) * f->s.width * fmax(0.35, flow) * 0.35;
    r.life = ambience_jitter_int(&f->rng, 18, 0.25);
    r.max_life = r.life;
    r.speed = (0.5 + ambience_rng_float(&f->rng) * 0.55) * (0.8 + 0.25 * fmax(0.5, flow));
    r.strength = ambience_clamp01(0.45 + ambience_rng_float(&f->rng) * 0.35 + (flow - 1) * 0.12);
    AMBIENCE_RESERVE(f->a, f->ripples, f->ripples_cap, f->ripples_len + 1);
    f->ripples[f->ripples_len++] = r;
}

// A wisp of mist rising off the pool by the fall, pale in the water's hue.
static void wf_spawn_mist(struct waterfall *f, double level) {
    const struct wf_settings *s = &f->s;
    if (f->mists_len >= (size_t)ambience_imax(0, s->mist_max)) {
        return;
    }
    double center = (double)f->w * 0.5;
    double flow = wf_flow(f);
    double surface = (double)wf_pool_row(f);
    struct wf_mist m = {0};
    m.col = center + (ambience_rng_float(&f->rng) * 2 - 1) * s->width * fmax(0.35, flow) * 0.6;
    m.row = surface - 1 - ambience_rng_float(&f->rng) * 2;
    m.v_row = -(0.12 + ambience_rng_float(&f->rng) * 0.22) * (0.8 + 0.35 * s->speed);
    m.v_col = (ambience_rng_float(&f->rng) * 2 - 1) * (0.08 + 0.1 * fmax(0.5, level) + s->wobble * 0.02);
    m.life = ambience_jitter_int(&f->rng, 22, 0.35);
    m.max_life = m.life;
    double hue = musl_fmod(s->hue + (ambience_rng_float(&f->rng) * 2 - 1) * s->hue_spread * 0.35 + 360, 360);
    double light = ambience_clamp01(s->light_max * (0.88 + ambience_rng_float(&f->rng) * 0.12));
    m.color = ambience_hsl_to_rgb(hue, ambience_clamp01(s->sat * 0.45), light);
    AMBIENCE_RESERVE(f->a, f->mists, f->mists_cap, f->mists_len + 1);
    f->mists[f->mists_len++] = m;
}

static void wf_step_mists(struct waterfall *f) {
    double speed_scale = 0.75 + 0.4 * f->s.speed;
    size_t kept = 0;
    for (size_t i = 0; i < f->mists_len; i++) {
        struct wf_mist m = f->mists[i];
        m.v_col += (ambience_rng_float(&f->rng) * 2 - 1) * 0.015;
        if (m.v_col > 0.4) {
            m.v_col = 0.4;
        }
        if (m.v_col < -0.4) {
            m.v_col = -0.4;
        }
        m.row += m.v_row * speed_scale;
        m.col += m.v_col;
        m.v_row *= 0.99;
        m.life--;
        if (m.life > 0 && m.row >= -2 && m.row < (double)f->h && m.col >= -2 && m.col < (double)f->w + 2) {
            f->mists[kept++] = m;
        }
    }
    f->mists_len = kept;
}

static void wf_step_ripples(struct waterfall *f) {
    size_t kept = 0;
    for (size_t i = 0; i < f->ripples_len; i++) {
        struct wf_ripple r = f->ripples[i];
        r.radius += r.speed;
        r.life--;
        if (r.life > 0 && r.radius < (double)f->w) {
            f->ripples[kept++] = r;
        }
    }
    f->ripples_len = kept;
}

// A ripple whenever the cooldown runs out, sooner for a stronger flow and later while the
// ending lingers.
static void wf_step_ripple_spawner(struct waterfall *f) {
    if (f->ripples_len >= (size_t)ambience_imax(0, f->s.ripple_max) || f->ripple_cooldown > 0) {
        return;
    }
    double flow = wf_flow(f);
    double cadence = (double)f->s.ripple_every;
    if (flow > 0) {
        cadence /= fmax(0.25, flow);
    }
    if (wf_in_linger(f)) {
        cadence *= 2;
    }
    if (cadence < 1) {
        cadence = 1;
    }
    wf_spawn_ripple(f, flow);
    f->ripple_cooldown = ambience_jitter_int(&f->rng, (int)round(cadence), 0.25);
}

// Mist by chance each tick, with more tries when the mist runs high.
static void wf_step_mist_spawner(struct waterfall *f) {
    if (f->mists_len >= (size_t)ambience_imax(0, f->s.mist_max)) {
        return;
    }
    double level = wf_mist_level(f);
    int spawn_every = (int)round((double)f->s.mist_spawn / fmax(0.2, level));
    if (spawn_every < 1) {
        spawn_every = 1;
    }
    int attempts = 1;
    if (level > 1) {
        attempts += (int)floor(level);
        if (ambience_rng_float(&f->rng) < level - floor(level)) {
            attempts++;
        }
    }
    if (wf_in_linger(f)) {
        spawn_every *= 3;
        attempts = 1;
    }
    for (int i = 0; i < attempts && f->mists_len < (size_t)ambience_imax(0, f->s.mist_max); i++) {
        if (ambience_rng_intn(&f->rng, spawn_every) == 0) {
            wf_spawn_mist(f, level);
        }
    }
}

// ---- painting

// The brighter of what is there and c, channel by channel (the Go's paintMax); black paints
// nothing.
static void wf_paint_max(struct waterfall *f, int row, int col, struct ambience_rgba c) {
    if (row < 0 || row >= f->h || col < 0 || col >= f->w) {
        return;
    }
    if (c.r == 0 && c.g == 0 && c.b == 0) {
        return;
    }
    struct ambience_pixel *px = ambience_cell(&f->grid, col, row);
    if (!px->filled) {
        *px = (struct ambience_pixel){.filled = true, .c = c};
        return;
    }
    px->c.r = c.r > px->c.r ? c.r : px->c.r;
    px->c.g = c.g > px->c.g ? c.g : px->c.g;
    px->c.b = c.b > px->c.b ? c.b : px->c.b;
    px->c.a = 255;
}

static struct ambience_rgba wf_scale(struct ambience_rgba c, double k) {
    c.r = (uint8_t)((double)c.r * k);
    c.g = (uint8_t)((double)c.g * k);
    c.b = (uint8_t)((double)c.b * k);
    return c;
}

// The pool: a dark basin, lighter towards its middle and its surface, shimmering.
static void wf_paint_pool(struct waterfall *f) {
    const struct wf_settings *s = &f->s;
    int surface = wf_pool_row(f);
    int left;
    int right;
    wf_pool_bounds(f, &left, &right);
    int depth = f->h - surface;
    if (depth > 10) {
        depth = 10;
    }
    if (depth < 3) {
        depth = 3;
    }
    double center = (double)f->w * 0.5;
    double half = fmax(1, (double)(right - left) / 2);
    for (int y = surface; y < f->h && y < surface + depth; y++) {
        double row_depth = 1 - (double)(y - surface) / (double)depth;
        for (int x = left; x <= right; x++) {
            double edge = 1 - fabs((double)x - center) / half;
            if (edge <= 0) {
                continue;
            }
            double shimmer =
                0.72 + 0.28 * musl_sin((double)x * 0.13 + (double)y * 0.27 + (double)f->tick * 0.07 * s->speed);
            double light = ambience_clamp01(s->light_min * 0.22 +
                                            (s->light_max - s->light_min) * 0.28 * edge * row_depth * shimmer);
            wf_paint_max(f, y, x, ambience_hsl_to_rgb(musl_fmod(s->hue - 8 + 360, 360), ambience_clamp01(s->sat * 0.9), light));
        }
    }
}

// The falling sheet: wider for a stronger flow and towards the bottom, its bend drifting down so
// the wobble reads as the fall, and pulses of light running down it.
static void wf_paint_sheet(struct waterfall *f) {
    const struct wf_settings *s = &f->s;
    int surface = wf_pool_row(f);
    if (surface <= 0) {
        return;
    }
    double center = (double)f->w * 0.5;
    double width = fmax(1, s->width * wf_flow(f));
    for (int y = 0; y < surface; y++) {
        double progress = (double)y / (double)ambience_imax(1, surface - 1);
        double row_center = center + musl_sin(progress * 5.1 - (double)f->tick * 0.05 * s->speed) * s->wobble * 0.55;
        double row_width = width * (0.86 + 0.32 * progress);
        double half = fmax(0.6, row_width * 0.5);
        int start = ambience_imax(0, (int)floor(row_center - half - 1));
        int end = (int)ceil(row_center + half + 1);
        if (end >= f->w) {
            end = f->w - 1;
        }
        for (int x = start; x <= end; x++) {
            double dist = fabs(((double)x + 0.5) - row_center) / half;
            if (dist > 1.1) {
                continue;
            }
            double edge = ambience_clamp01(1 - dist * dist);
            double pulse = 0.72 + 0.28 * musl_sin(progress * 11 - (double)f->tick * 0.22 * s->speed + (double)x * 0.35);
            double intensity = edge * pulse;
            if (intensity < 0.08) {
                continue;
            }
            double hue = musl_fmod(s->hue + musl_sin(progress * 3 + (double)x * 0.1) * s->hue_spread + 360, 360);
            double light = ambience_clamp01(s->light_min + (s->light_max - s->light_min) * (0.3 + 0.7 * intensity));
            wf_paint_max(f, y, x, ambience_hsl_to_rgb(hue, s->sat, light));
        }
    }
}

// Foam where the water lands, across the surface and a row either side of it.
static void wf_paint_impact(struct waterfall *f) {
    const struct wf_settings *s = &f->s;
    int surface = wf_pool_row(f);
    int center = (int)round((double)f->w * 0.5);
    double flow = wf_flow(f);
    double level = wf_mist_level(f);
    int radius = (int)round(fmax(2, s->width * flow * 0.6));
    for (int dx = -radius; dx <= radius; dx++) {
        int x = center + dx;
        double dist = fabs((double)dx) / (double)(radius + 1);
        double foam = ambience_clamp01((1 - dist * dist) * (0.65 + 0.2 * fmax(0.5, level)));
        double light = ambience_clamp01(s->light_min + (s->light_max - s->light_min) * (0.55 + 0.45 * foam));
        struct ambience_rgba c = ambience_hsl_to_rgb(musl_fmod(s->hue - 16 + 360, 360), ambience_clamp01(s->sat * 0.25), light);
        wf_paint_max(f, surface, x, c);
        wf_paint_max(f, surface - 1, x, c);
        if (surface + 1 < f->h && dx % 2 == 0) {
            wf_paint_max(f, surface + 1, x, wf_scale(c, 0.8));
        }
    }
}

// Each ripple a pair of bright points spreading along the surface, fading as it goes.
static void wf_paint_ripples(struct waterfall *f) {
    const struct wf_settings *s = &f->s;
    int surface = wf_pool_row(f);
    int left;
    int right;
    wf_pool_bounds(f, &left, &right);
    for (size_t i = 0; i < f->ripples_len; i++) {
        const struct wf_ripple *r = &f->ripples[i];
        double fade = ambience_clamp01((double)r->life / (double)ambience_imax(1, r->max_life));
        if (fade <= 0) {
            continue;
        }
        for (int x = left; x <= right; x++) {
            double wave = fabs(fabs((double)x - r->col) - r->radius);
            if (wave > 0.8) {
                continue;
            }
            double bright = r->strength * fade * (1 - wave / 0.8);
            double light =
                ambience_clamp01(s->light_min * 0.85 + (s->light_max - s->light_min) * (0.25 + 0.55 * bright));
            struct ambience_rgba c =
                ambience_hsl_to_rgb(musl_fmod(s->hue - 10 + 360, 360), ambience_clamp01(s->sat * 0.7), light);
            wf_paint_max(f, surface, x, c);
            if (surface + 1 < f->h && bright > 0.45) {
                wf_paint_max(f, surface + 1, x, wf_scale(c, 0.75));
            }
        }
    }
}

// Each wisp a point dimming with age, with a fainter one beside it while it is young.
static void wf_paint_mists(struct waterfall *f) {
    for (size_t i = 0; i < f->mists_len; i++) {
        const struct wf_mist *m = &f->mists[i];
        double fade = ambience_clamp01((double)m->life / (double)ambience_imax(1, m->max_life));
        if (fade <= 0) {
            continue;
        }
        int row = (int)round(m->row);
        int col = (int)round(m->col);
        struct ambience_rgba c = wf_scale(m->color, 0.25 + 0.75 * fade);
        wf_paint_max(f, row, col, c);
        if (fade > 0.7) {
            wf_paint_max(f, row, m->v_col >= 0 ? col + 1 : col - 1, wf_scale(c, 0.65));
        }
    }
}

static void wf_paint(struct waterfall *f) {
    ambience_grid_clear(&f->grid);
    wf_paint_pool(f);
    wf_paint_sheet(f);
    wf_paint_impact(f);
    wf_paint_ripples(f);
    wf_paint_mists(f);
}

static void wf_count_down(int *v) {
    if (*v > 0) {
        (*v)--;
    }
}

static void wf_start_surge(struct waterfall *f, const char *verb) {
    f->surge_ticks = ambience_jitter_int(&f->rng, f->s.surge_dur, 0.3);
    wf_spawn_ripple(f, wf_flow(f));
    ambience_log_add(&f->log, f->tick, STR("surge"), "%s (dur=%d, x%.2f)", verb, f->surge_ticks, f->s.surge_mult);
}

static void wf_start_calm(struct waterfall *f, const char *verb) {
    f->calm_ticks = ambience_jitter_int(&f->rng, f->s.calm_dur, 0.3);
    ambience_log_add(&f->log, f->tick, STR("calm"), "%s (dur=%d, x%.2f)", verb, f->calm_ticks, f->s.calm_mult);
}

static void wf_start_mist_burst(struct waterfall *f, const char *verb) {
    f->mist_burst_ticks = ambience_jitter_int(&f->rng, f->s.mist_burst_dur, 0.3);
    wf_spawn_ripple(f, wf_flow(f));
    ambience_log_add(&f->log, f->tick, STR("mist-burst"), "%s (dur=%d, x%.2f)", verb, f->mist_burst_ticks,
                     f->s.mist_burst_mult);
}

static void wf_step(void *self) {
    struct waterfall *f = self;
    f->tick++;
    wf_count_down(&f->surge_ticks);
    wf_count_down(&f->calm_ticks);
    wf_count_down(&f->mist_burst_ticks);
    wf_count_down(&f->intro_ticks);
    wf_count_down(&f->ending_ticks);
    wf_count_down(&f->ripple_cooldown);
    if (f->surge_ticks == 0 && ambience_rng_float(&f->rng) < f->s.surge_p) {
        wf_start_surge(f, "started");
    }
    if (f->calm_ticks == 0 && ambience_rng_float(&f->rng) < f->s.calm_p) {
        wf_start_calm(f, "started");
    }
    if (f->mist_burst_ticks == 0 && ambience_rng_float(&f->rng) < f->s.mist_burst_p) {
        wf_start_mist_burst(f, "started");
    }
    wf_step_mists(f);
    wf_step_ripples(f);
    wf_step_ripple_spawner(f);
    wf_step_mist_spawner(f);
    wf_paint(f);
}

static const struct ambience_grid *wf_frame(void *self) {
    struct waterfall *f = self;
    return &f->grid;
}

static bool wf_trigger(void *self, str name) {
    struct waterfall *f = self;
    if (str_eq(name, STR("surge"))) {
        wf_start_surge(f, "triggered");
    } else if (str_eq(name, STR("calm"))) {
        wf_start_calm(f, "triggered");
    } else if (str_eq(name, STR("mist-burst"))) {
        wf_start_mist_burst(f, "triggered");
    } else if (str_eq(name, STR("intro"))) {
        f->ending_ticks = f->ending_total = f->ending_fade = 0;
        f->intro_total = f->s.intro_dur <= 0 ? 60 : f->s.intro_dur;
        f->intro_ticks = f->intro_total;
        f->ripple_cooldown = 1;
        ambience_log_add(&f->log, f->tick, STR("intro"), "started (dur=%d, trickle=%.2f)", f->intro_total,
                         f->s.intro_trickle);
    } else if (str_eq(name, STR("ending"))) {
        f->intro_ticks = f->intro_total = 0;
        f->ending_fade = f->s.ending_dur <= 0 ? 60 : f->s.ending_dur;
        f->ending_total = f->ending_fade + ambience_imax(0, f->s.ending_linger);
        if (f->ending_total < 1) {
            f->ending_total = f->ending_fade;
        }
        f->ending_ticks = f->ending_total;
        ambience_log_add(&f->log, f->tick, STR("ending"), "started (fade=%d, linger=%d)", f->ending_fade,
                         f->ending_total - f->ending_fade);
    } else {
        return false;
    }
    return true;
}

static enum ambience_lifecycle wf_lifecycle(void *self) {
    struct waterfall *f = self;
    if (f->intro_ticks > 0) {
        return ambience_lifecycle_intro;
    }
    if (f->ending_ticks > 0) {
        return ambience_lifecycle_ending;
    }
    return ambience_lifecycle_running;
}

// The bytes a wisp of mist and a ripple take on the wire.
static constexpr size_t wf_mist_wire_bytes = sizeof(double[4]) + sizeof(int32_t[2]) + 3;
static constexpr size_t wf_ripple_wire_bytes = sizeof(double[4]) + sizeof(int32_t[2]);

// The Go's WaterfallState, generator, mist and ripples, as both the snapshot and the persisted
// state carry them.
static void wf_put(void *self, struct buf *out) {
    struct waterfall *f = self;
    ambience_put_i64(out, f->tick);
    ambience_put_i32(out, f->surge_ticks);
    ambience_put_i32(out, f->calm_ticks);
    ambience_put_i32(out, f->mist_burst_ticks);
    ambience_put_i32(out, f->intro_ticks);
    ambience_put_i32(out, f->intro_total);
    ambience_put_i32(out, f->ending_ticks);
    ambience_put_i32(out, f->ending_total);
    ambience_put_i32(out, f->ending_fade);
    ambience_put_u8(out, wf_lifecycle(f));
    ambience_put_i32(out, f->ripple_cooldown);
    ambience_put_u64(out, f->rng.state);
    ambience_put_u32(out, (uint32_t)f->mists_len);
    for (size_t i = 0; i < f->mists_len; i++) {
        const struct wf_mist *m = &f->mists[i];
        ambience_put_f64(out, m->row);
        ambience_put_f64(out, m->col);
        ambience_put_f64(out, m->v_row);
        ambience_put_f64(out, m->v_col);
        ambience_put_i32(out, m->life);
        ambience_put_i32(out, m->max_life);
        ambience_put_u8(out, m->color.r);
        ambience_put_u8(out, m->color.g);
        ambience_put_u8(out, m->color.b);
    }
    ambience_put_u32(out, (uint32_t)f->ripples_len);
    for (size_t i = 0; i < f->ripples_len; i++) {
        const struct wf_ripple *r = &f->ripples[i];
        ambience_put_f64(out, r->col);
        ambience_put_f64(out, r->radius);
        ambience_put_f64(out, r->speed);
        ambience_put_i32(out, r->life);
        ambience_put_i32(out, r->max_life);
        ambience_put_f64(out, r->strength);
    }
}

// Reads what wf_put wrote, applying it only when all of it was there.
static bool wf_read(struct waterfall *f, struct ambience_wire *in) {
    struct waterfall next = *f;
    next.tick = ambience_get_i64(in);
    next.surge_ticks = ambience_get_i32(in);
    next.calm_ticks = ambience_get_i32(in);
    next.mist_burst_ticks = ambience_get_i32(in);
    next.intro_ticks = ambience_get_i32(in);
    next.intro_total = ambience_get_i32(in);
    next.ending_ticks = ambience_get_i32(in);
    next.ending_total = ambience_get_i32(in);
    next.ending_fade = ambience_get_i32(in);
    (void)ambience_get_u8(in); // the lifecycle: derived
    next.ripple_cooldown = ambience_get_i32(in);
    uint64_t state = ambience_get_u64(in);
    size_t mists = ambience_get_count(in, wf_mist_wire_bytes);
    struct wf_mist *mist = mists == 0 ? nullptr : ALLOC(f->a, struct wf_mist, mists);
    for (size_t i = 0; i < mists; i++) {
        struct wf_mist *m = &mist[i];
        m->row = ambience_get_f64(in);
        m->col = ambience_get_f64(in);
        m->v_row = ambience_get_f64(in);
        m->v_col = ambience_get_f64(in);
        m->life = ambience_get_i32(in);
        m->max_life = ambience_get_i32(in);
        m->color.r = ambience_get_u8(in);
        m->color.g = ambience_get_u8(in);
        m->color.b = ambience_get_u8(in);
        m->color.a = 255;
    }
    size_t ripples = ambience_get_count(in, wf_ripple_wire_bytes);
    struct wf_ripple *ripple = ripples == 0 ? nullptr : ALLOC(f->a, struct wf_ripple, ripples);
    for (size_t i = 0; i < ripples; i++) {
        struct wf_ripple *r = &ripple[i];
        r->col = ambience_get_f64(in);
        r->radius = ambience_get_f64(in);
        r->speed = ambience_get_f64(in);
        r->life = ambience_get_i32(in);
        r->max_life = ambience_get_i32(in);
        r->strength = ambience_get_f64(in);
    }
    if (in->bad) {
        if (mist != nullptr) {
            ALLOC_DROP(f->a, mist, mists);
        }
        if (ripple != nullptr) {
            ALLOC_DROP(f->a, ripple, ripples);
        }
        return false;
    }
    *f = next;
    if (state != 0) {
        ambience_rng_set_state(&f->rng, state);
    }
    wf_drop_lists(f);
    f->mists = mist;
    f->mists_len = f->mists_cap = mists;
    f->ripples = ripple;
    f->ripples_len = f->ripples_cap = ripples;
    return true;
}

// A snapshot restored is painted at once, as in the Go.
STATUS static enum status wf_restore_snapshot(void *self, struct ambience_wire *in, struct error *err) {
    (void)err;
    struct waterfall *f = self;
    if (wf_read(f, in)) {
        wf_paint(f);
    }
    return status_ok; // the envelope's check says what was cut short
}

// A persisted state restored is painted at the next step, as in the Go.
STATUS static enum status wf_restore_persisted(void *self, struct ambience_wire *in, struct error *err) {
    (void)err;
    (void)wf_read(self, in);
    return status_ok; // the envelope's check says what was cut short
}

static void wf_entropy(void *self, int64_t delta) {
    struct waterfall *f = self;
    ambience_rng_mix(&f->rng, delta);
}

static int64_t wf_tick(void *self) {
    struct waterfall *f = self;
    return f->tick;
}

static struct ambience_log *wf_log(void *self) {
    struct waterfall *f = self;
    return &f->log;
}

const struct ambience_effect_def ambience_waterfall = {
    .name = AMBIENCE_S("waterfall"),
    .bare_zero = true,
    .knobs = wf_knobs,
    .knob_count = sizeof wf_knobs / sizeof wf_knobs[0],
    .settings_size = sizeof(struct wf_settings),
    .size = sizeof(struct waterfall),
    .settle = wf_settle,
    .init = wf_init,
    .drop = wf_drop,
    .resize = wf_resize,
    .step = wf_step,
    .frame = wf_frame,
    .trigger = wf_trigger,
    .settings = wf_get_settings,
    .configure = wf_configure,
    .snapshot = wf_put,
    .restore = wf_restore_snapshot,
    .persist = wf_put,
    .restore_persisted = wf_restore_persisted,
    .entropy = wf_entropy,
    .tick = wf_tick,
    .lifecycle = wf_lifecycle,
    .log = wf_log,
};
