// Rain: drops falling at the speed of real rain, each with a size and a distance that set its speed,
// streak, width and brightness together, over a procedural sheet of far rain and flashes of rain
// crossing close to the glass. Downpours, calms, gusts and splashes come and go; the intro opens
// the rain from a few drops (across the screen or from a curtain), and the ending tapers it to a
// lane, a few last splashes and bare air, then the rain comes back. Drops near enough are drawn
// again on an overlay above the page (the Go's sim/rain.go).
#include <string.h>

#include "ambience_internal.h"

struct rn_settings {
    // motion
    double wind, wind_jit, speed, speed_jit;
    // introduction
    int intro_style, intro_dur;
    double intro_sparse, intro_open;
    int intro_seed;
    // ending
    int ending_style, ending_dur, ending_linger, ending_splashes;
    // shape
    int streak;
    double fade, drop_width;
    // spawn
    int spawn, burst;
    // colour
    double hue, hue_sp, sat, lmin, lmax;
    // depth
    int layers;
    double lbal, overlay;
    // texture
    double sheet, sheet_alpha;
    int sheet_len;
    double sheet_speed, front, front_alpha;
    int front_len;
    double front_speed;
    // drift
    double hue_drift, wind_drift;
    // event chances
    double downpour_p, calm_p, gust_p, splash_p;
    // event modifiers
    int downpour_dur;
    double downpour_mult;
    int calm_dur, gust_dur;
    double gust_str;
    int splash_size;
};

#define RN_KNOB(store, field, key, ...) AMBIENCE_KNOB_AS(store, struct rn_settings, field, key, __VA_ARGS__)

static const struct ambience_knob rn_knobs[] = {
    RN_KNOB(int, intro_style, "intro_style", "intro style", spawn, "introduction", int, 0, 3, 1, 0, "",
            "Start-pattern selector: 0=full drizzle, 1=left curtain, 2=center bloom, 3=right curtain. Fire intro to preview."),
    RN_KNOB(int, intro_dur, "intro_dur", "intro dur", spawn, "introduction", int, 60, 1440, 30, 360, "intro",
            "Ticks the introduction spends ramping from sparse first drops into full rain. Fire button previews the current setup."),
    RN_KNOB(double, intro_sparse, "intro_sparse", "intro sparse", spawn, "introduction", float, 1, 20, 0.5, 8, "",
            "How sparse the very first intro drops are relative to steady-state density. 1 = already full, larger = gentler build-in."),
    RN_KNOB(double, intro_open, "intro_open", "intro open", spawn, "introduction", float, 0.01, 0.5, 0.01, 0.08, "",
            "Fraction of the screen initially active for curtain-style intros before the rainy area expands."),
    RN_KNOB(int, intro_seed, "intro_seed", "intro seed", spawn, "introduction", int, 1, 16, 1, 4, "",
            "Drops injected immediately when intro fires so the scene starts with a readable first beat."),
    RN_KNOB(int, ending_style, "ending_style", "ending style", end, "ending", int, 0, 3, 1, 0, "",
            "Outro selector: 0=full taper, 1=left lane, 2=center thread, 3=right lane. Fire ending to preview."),
    RN_KNOB(int, ending_dur, "ending_dur", "ending dur", end, "ending", int, 60, 1440, 30, 360, "ending",
            "Ticks spent thinning the rain before the field settles. Fire button previews the current outro setup."),
    RN_KNOB(int, ending_linger, "ending_linger", "ending linger", end, "ending", int, 0, 720, 30, 120, "",
            "Extra quiet ticks after spawns stop so the last drops and splashes can resolve before the next state."),
    RN_KNOB(int, ending_splashes, "ending_splashes", "ending splashes", end, "ending", int, 0, 12, 1, 3, "",
            "Residual splash beats spread across the outro so the rain can stop before the scene fully settles."),
    RN_KNOB(double, wind, "wind", "wind", lever, "motion", float, -3, 3, 0.1, 0, "",
            "Slope of the rain: cols sideways per row of descent. 0 = straight down, ±1 = 45°. Next drop onward."),
    RN_KNOB(double, wind_jit, "wind_jit", "wind jitter", lever, "motion", float, 0, 1, 0.05, 0, "",
            "Per-drop random variation in wind (± this fraction of base). Adds organic scatter. Next drop onward."),
    RN_KNOB(double, speed, "speed", "speed", lever, "motion", float, 0.3, 3, 0.05, 1.8, "",
            "Base rows descended per tick. Rescales every in-flight drop proportionally."),
    RN_KNOB(double, speed_jit, "speed_jit", "speed jitter", lever, "motion", float, 0, 1, 0.05, 0, "",
            "Per-drop random variation in speed (± this fraction of base). Next drop onward."),
    RN_KNOB(int, streak, "streak", "streak len", lever, "shape", int, 1, 16, 1, 12, "",
            "Pixels painted behind each drop's head, tracing a visible streak. Applied at paint time."),
    RN_KNOB(double, fade, "fade", "fade", lever, "shape", float, 0.5, 1, 0.01, 0.91, "",
            "Brightness multiplier per position along a streak. 1.0 = uniform, 0.5 = sharp tail fade. Applied at paint time."),
    RN_KNOB(double, drop_width, "drop_width", "drop width", lever, "shape", float, 1, 5, 0.5, 3, "",
            "Cells wide for the biggest, nearest drops (needs layers ≥ 2), tapering to 1 for distant drizzle — so fast heavy drops read thick and far drops thin. 1 = uniform one-cell rain. Next drop onward."),
    RN_KNOB(int, spawn, "spawn", "spawn 1/", lever, "density", int, 1, 30, 1, 3, "",
            "Rolls 1 in N per tick for a new drop. Smaller = denser rain."),
    RN_KNOB(int, burst, "burst", "burst max", lever, "density", int, 1, 8, 1, 4, "",
            "Max drops emitted per spawn event. 1 = no clumping; higher = drops in clusters."),
    RN_KNOB(double, hue, "hue", "hue", lever, "color", float, 0, 359, 1, 214, "",
            "Base hue on the color wheel in degrees (0=red, 120=green, 240=blue). Next drop onward."),
    RN_KNOB(double, hue_sp, "hue_sp", "hue spread", lever, "color", float, 0, 60, 1, 8, "",
            "Per-drop hue variation (± degrees). Larger = more color variety within the rain. Next drop onward."),
    RN_KNOB(double, sat, "sat", "saturation", lever, "color", float, 0, 1, 0.01, 0.32, "",
            "Color saturation. 0 = grayscale, 1 = fully vivid. Next drop onward."),
    RN_KNOB(double, lmin, "lmin", "light min", lever, "color", float, 0.05, 0.95, 0.01, 0.34, "",
            "Minimum lightness for drop colors. Lower = allows darker drops. Next drop onward."),
    RN_KNOB(double, lmax, "lmax", "light max", lever, "color", float, 0.05, 0.95, 0.01, 0.68, "",
            "Maximum lightness for drop colors. Higher = allows brighter drops. Next drop onward."),
    RN_KNOB(int, layers, "layers", "layers", lever, "depth", int, 1, 2, 1, 2, "",
            "1 = single layer. 2 = adds a dimmer/shorter/slower background layer for parallax depth. Next drop onward."),
    RN_KNOB(double, lbal, "lbal", "bg balance", lever, "depth", float, 0, 1, 0.05, 0.55, "",
            "Fraction of drops assigned to the background layer. Ignored unless layers=2. Next drop onward."),
    RN_KNOB(double, overlay, "overlay", "overlay", lever, "depth", float, 0, 1, 0.05, 0, "",
            "Near-depth cutoff: drops at or nearer than this (by synthetic depth, 0=near..1=far) ALSO render in a front plane a consumer can composite over its own UI, so the nearest drops cross in front of the page. 0 = none. The same drops still render in the main field unchanged."),
    RN_KNOB(double, sheet, "sheet", "sheet", lever, "texture", float, 0, 1, 0.05, 0.6, "",
            "Procedural background rain texture density. 0 = only foreground drops; higher = fuller rain field."),
    RN_KNOB(double, sheet_alpha, "sheet_alpha", "sheet alpha", lever, "texture", float, 0.1, 1, 0.05, 0.3, "",
            "Brightness of the procedural rain sheet before foreground drops are painted."),
    RN_KNOB(int, sheet_len, "sheet_len", "sheet len", lever, "texture", int, 2, 20, 1, 11, "",
            "Streak length for the procedural background sheet."),
    RN_KNOB(double, sheet_speed, "sheet_speed", "sheet speed", lever, "texture", float, 0.3, 3, 0.05, 1.65, "",
            "Rows per tick for the procedural background sheet."),
    RN_KNOB(double, front, "front", "front", lever, "front plane", float, 0, 1, 0.05, 0.35, "",
            "Near-window rain streak density. This layer represents rain crossing the screen plane, not slow falling particles."),
    RN_KNOB(double, front_alpha, "front_alpha", "front alpha", lever, "front plane", float, 0.1, 1, 0.05, 0.55, "",
            "Brightness of front-plane rain flashes."),
    RN_KNOB(int, front_len, "front_len", "front len", lever, "front plane", int, 4, 48, 1, 24, "",
            "Streak length for near-window rain flashes."),
    RN_KNOB(double, front_speed, "front_speed", "front speed", lever, "front plane", float, 8, 100, 1, 54, "",
            "Rows per tick for front-plane rain. High values model monitor-height rain crossing in only a few frames."),
    RN_KNOB(double, hue_drift, "hue_drift", "hue drift", lever, "drift", float, 0, 60, 1, 0, "",
            "Amplitude (±degrees) the base hue slowly wanders over ~30s cycles. 0 = static."),
    RN_KNOB(double, wind_drift, "wind_drift", "wind drift", lever, "drift", float, 0, 1, 0.05, 0, "",
            "Amplitude the effective wind sways around base. 0 = static; creates gentle direction changes."),
    RN_KNOB(double, downpour_p, "downpour_p", "downpour", event, "", float, 0, 0.001, 0.00005, 0, "downpour",
            "Per-tick probability of starting a downpour (temporary dense rain burst)."),
    RN_KNOB(double, calm_p, "calm_p", "calm", event, "", float, 0, 0.001, 0.00005, 0, "calm",
            "Per-tick probability of a calm event — drops stop spawning for a while."),
    RN_KNOB(double, gust_p, "gust_p", "gust", event, "", float, 0, 0.001, 0.00005, 0, "gust",
            "Per-tick probability of a wind gust — a sudden sideways push for a stretch of time."),
    RN_KNOB(double, splash_p, "splash_p", "splash", event, "", float, 0, 0.003, 0.0001, 0, "splash",
            "Per-tick probability of a splash — an expanding radial ring at a random point."),
    RN_KNOB(int, downpour_dur, "downpour_dur", "downpour dur", event_mod, "downpour", int, 60, 1800, 30, 360, "",
            "Typical downpour duration in ticks (actual value jitters ±30%)."),
    RN_KNOB(double, downpour_mult, "downpour_mult", "downpour ×", event_mod, "downpour", float, 1.5, 10, 0.5, 3, "",
            "Spawn-rate multiplier during a downpour. 3 = three times denser than baseline."),
    RN_KNOB(int, calm_dur, "calm_dur", "calm dur", event_mod, "calm", int, 60, 1800, 30, 300, "",
            "Typical calm duration in ticks (spawning pauses for this long ±30%)."),
    RN_KNOB(int, gust_dur, "gust_dur", "gust dur", event_mod, "gust", int, 30, 600, 30, 180, "",
            "Typical gust duration in ticks (how long the wind push lasts ±30%)."),
    RN_KNOB(double, gust_str, "gust_str", "gust strength", event_mod, "gust", float, 0.3, 3, 0.1, 1.5, "",
            "Magnitude of the extra wind added during a gust. Sign is random per event."),
    RN_KNOB(int, splash_size, "splash_size", "splash size", event_mod, "splash", int, 2, 12, 1, 4, "",
            "Max splash-ring radius in pixels (actual jitters ±30%)."),
};

// The Go's withDefaults. An ending left wholly unset takes all its defaults; one partly set keeps a
// 0 linger or splash count. The overlay's 0 is off, and the sheet's and front plane's 0 is none.
static void rn_settle(void *settings) {
    struct rn_settings *s = settings;
    if (s->speed <= 0) {
        s->speed = 1.8;
    }
    if (s->spawn <= 0) {
        s->spawn = 3;
    }
    if (s->burst <= 0) {
        s->burst = 4;
    }
    if (s->streak <= 0) {
        s->streak = 12;
    }
    if (s->drop_width <= 0) {
        s->drop_width = 3;
    }
    if (s->intro_dur <= 0) {
        s->intro_dur = 360;
    }
    if (s->intro_sparse < 1) {
        s->intro_sparse = 8;
    }
    if (s->intro_open <= 0) {
        s->intro_open = 0.08;
    }
    s->intro_open = ambience_clamp01(s->intro_open);
    if (s->intro_seed <= 0) {
        s->intro_seed = 4;
    }
    if (s->ending_style == 0 && s->ending_dur == 0 && s->ending_linger == 0 && s->ending_splashes == 0) {
        s->ending_dur = 360;
        s->ending_linger = 120;
        s->ending_splashes = 3;
    } else {
        if (s->ending_dur <= 0) {
            s->ending_dur = 360;
        }
        s->ending_linger = ambience_imax(0, s->ending_linger);
        s->ending_splashes = ambience_imax(0, s->ending_splashes);
    }
    if (s->fade <= 0) {
        s->fade = 0.91;
    }
    if (s->hue == 0) {
        s->hue = 214;
    }
    if (s->sat <= 0) {
        s->sat = 0.32;
    }
    if (s->lmin <= 0) {
        s->lmin = 0.34;
    }
    if (s->lmax <= 0) {
        s->lmax = 0.68;
    }
    if (s->lmax < s->lmin) {
        double t = s->lmin;
        s->lmin = s->lmax;
        s->lmax = t;
    }
    if (s->layers <= 0) {
        s->layers = 2;
    }
    if (s->lbal <= 0) {
        s->lbal = 0.55;
    }
    s->overlay = ambience_clamp01(s->overlay);
    if (s->sheet_alpha <= 0) {
        s->sheet_alpha = 0.3;
    }
    if (s->sheet_len <= 0) {
        s->sheet_len = 11;
    }
    if (s->sheet_speed <= 0) {
        s->sheet_speed = 1.65;
    }
    if (s->front_alpha <= 0) {
        s->front_alpha = 0.55;
    }
    if (s->front_len <= 0) {
        s->front_len = 24;
    }
    if (s->front_speed <= 0) {
        s->front_speed = 54;
    }
    if (s->downpour_dur <= 0) {
        s->downpour_dur = 360;
    }
    if (s->downpour_mult <= 0) {
        s->downpour_mult = 3;
    }
    if (s->calm_dur <= 0) {
        s->calm_dur = 300;
    }
    if (s->gust_dur <= 0) {
        s->gust_dur = 180;
    }
    if (s->gust_str <= 0) {
        s->gust_str = 1.5;
    }
    if (s->splash_size <= 0) {
        s->splash_size = 4;
    }
}

struct rn_drop {
    double row, col;
    struct ambience_rgba color;
    double v_row, v_col; // its motion a tick
    int streak_len;      // the trail's cells, its head among them
    bool background;     // in the far half of the depth field
    double depth;        // 0 near to 1 far
    int width_cells;     // the brush's width, at least 1; near drops are wider
    double d_mm;         // its diameter in mm, which set its speed (the Go's provenance)
};

// A ring expanding from (row, col) over max_age ticks and fading as it grows.
struct rn_splash {
    int row, col;
    int age, max_age, max_radius;
    struct ambience_rgba color;
};

// Its counters and lists first: the tests read them.
struct rain {
    int64_t tick;
    int downpour_ticks;
    double downpour_mult;
    int calm_ticks, gust_ticks;
    double gust_wind;
    int intro_ticks, intro_total;
    int ending_ticks, ending_total, ending_fade;
    int ending_splash_left, ending_splash_total;
    struct rn_drop *drops;
    size_t drops_len, drops_cap;
    struct rn_splash *splashes;
    size_t splashes_len, splashes_cap;
    struct allocator *a;
    int w, h;
    struct ambience_grid grid;
    // The near drops alone, drawn over the frame; painted when asked for.
    struct ambience_grid overlay;
    struct ambience_rng rng;
    struct rn_settings s;
    struct ambience_log log;
};

// ---- numbers as the Go's amd64 build converts them

// A float to a 64-bit int, truncated; out of range (or NaN) it is the Go's 0x8000000000000000.
static int64_t rn_i64(double v) {
    return v >= -9.2e18 && v <= 9.2e18 ? (int64_t)v : INT64_MIN;
}

// A float to an int, its 64-bit value held to an int's range.
static int rn_int(double v) {
    int64_t n = rn_i64(v);
    return n < INT32_MIN ? INT32_MIN : n > INT32_MAX ? INT32_MAX : (int)n;
}

// A float to a byte, as the Go's uint8(f): truncated to 64 bits, then its low byte.
static uint8_t rn_byte(double v) {
    return (uint8_t)rn_i64(v);
}

static struct ambience_rgba rn_scale(struct ambience_rgba c, double by) {
    return (struct ambience_rgba){rn_byte((double)c.r * by), rn_byte((double)c.g * by), rn_byte((double)c.b * by), c.a};
}

static uint64_t rn_hash64(uint64_t x) {
    x ^= x >> 30;
    x *= 0xbf58476d1ce4e5b9U;
    x ^= x >> 27;
    x *= 0x94d049bb133111ebU;
    x ^= x >> 31;
    return x;
}

static double rn_hash_unit(uint64_t x) {
    return (double)(x >> 11) * (1.0 / 9007199254740992.0);
}

static int64_t rn_wrap(int64_t v, int limit) {
    if (limit <= 0) {
        return 0;
    }
    v %= limit;
    return v < 0 ? v + limit : v;
}

// A motion as a unit step; nearly still is straight down.
static void rn_normalized_motion(double v_row, double v_col, double *row_step, double *col_step) {
    double length = musl_hypot(v_row, v_col);
    if (length < 0.0001) {
        *row_step = 1;
        *col_step = 0;
        return;
    }
    *row_step = v_row / length;
    *col_step = v_col / length;
}

// A max blend that fills a cell even with black, as the Go's rain does.
static void rn_paint_max(struct ambience_grid *g, int64_t row, int64_t col, struct ambience_rgba c) {
    if (row < 0 || row >= g->h || col < 0 || col >= g->w) {
        return;
    }
    struct ambience_pixel *px = ambience_cell(g, (int)col, (int)row);
    if (!px->filled) {
        *px = (struct ambience_pixel){.filled = true, .c = c};
        return;
    }
    px->c.r = c.r > px->c.r ? c.r : px->c.r;
    px->c.g = c.g > px->c.g ? c.g : px->c.g;
    px->c.b = c.b > px->c.b ? c.b : px->c.b;
    px->c.a = 255;
}

// ---- the scale of things

// The grid height the config was calibrated at: at 180 rows a drop at speed 1.8 crosses in about
// 1.7 s. Taller grids scale the fall and the streaks up, so a finer grid only thins the pixels;
// shorter ones keep the config's literal cells.
static constexpr int rn_ref_grid_h = 180;

static double rn_res_scale(const struct rain *e) {
    return e->h <= rn_ref_grid_h ? 1 : (double)e->h / rn_ref_grid_h;
}

// A reference drop's diameter (mm), near the median of moderate rain.
static constexpr double rn_ref_rain_mm = 1.3;
// The viewport spans 4.5 m of falling rain, seen at 60 ticks a second; speed 1.8 is nominal.
static constexpr double rn_client_fps = 60.0;
static constexpr double rn_world_height_m = 4.5;
static constexpr double rn_ref_speed_knob = 1.8;

// A drop's terminal velocity (m/s) for its diameter (mm), Gunn and Kinzer's fit.
static double rn_gunn_kinzer(double d_mm) {
    double v = 9.65 - 10.3 * musl_exp(-0.6 * d_mm);
    return v < 0.5 ? 0.5 : v;
}

static double rn_lerp_depth(double near, double far, double t) {
    return near + (far - near) * t;
}

// ---- levers

static double rn_current_hue(const struct rain *e) {
    double base = e->s.hue;
    if (e->s.hue_drift > 0) {
        base += e->s.hue_drift * musl_sin((double)e->tick * 0.0035);
    }
    return musl_fmod(base + 360, 360);
}

static double rn_current_wind(const struct rain *e) {
    double w = e->s.wind;
    if (e->s.wind_drift > 0) {
        w += e->s.wind_drift * musl_sin(((double)e->tick * 0.0022) + 1.7);
    }
    return w + e->gust_wind;
}

// The sheet's and front plane's density through the intro and ending, so the whole field ramps.
static double rn_layer_intensity(const struct rain *e) {
    if (e->intro_ticks > 0) {
        return ambience_phase_progress(e->intro_total, e->intro_ticks);
    }
    if (e->ending_ticks > 0) {
        if (e->ending_fade <= 1) {
            return 0;
        }
        int elapsed = e->ending_total - e->ending_ticks;
        if (elapsed >= e->ending_fade) {
            return 0;
        }
        return ambience_clamp01(1 - (double)elapsed / (double)(e->ending_fade - 1));
    }
    return 1;
}

static int rn_style(int style) {
    return style >= 1 && style <= 3 ? style : 0;
}

static const char *rn_intro_style_name(int style) {
    static const char *const names[] = {"full-drizzle", "left-curtain", "center-bloom", "right-curtain"};
    return names[rn_style(style)];
}

static const char *rn_ending_style_name(int style) {
    static const char *const names[] = {"full-taper", "left-lane", "center-thread", "right-lane"};
    return names[rn_style(style)];
}

// The columns a curtain covers at a width: from the left, about the centre, or from the right.
static void rn_columns(const struct rain *e, int style, double width, double *lo, double *hi) {
    double w = (double)e->w;
    if (width < 1) {
        width = 1;
    }
    switch (style) {
    case 1:
        *lo = 0;
        *hi = fmin(w, width);
        return;
    case 2:
        *lo = fmax(0, w / 2 - width / 2);
        *hi = fmin(w, w / 2 + width / 2);
        return;
    case 3:
        *lo = fmax(0, w - width);
        *hi = w;
        return;
    default:
        *lo = 0;
        *hi = w;
        return;
    }
}

static void rn_intro_columns(const struct rain *e, double progress, double *lo, double *hi) {
    int style = rn_style(e->s.intro_style);
    if (e->w <= 1 || style == 0) {
        *lo = 0;
        *hi = (double)e->w;
        return;
    }
    double open = ambience_clamp01(e->s.intro_open);
    if (open <= 0) {
        open = 0.08;
    }
    rn_columns(e, style, (open + (1 - open) * ambience_clamp01(progress)) * (double)e->w, lo, hi);
}

static void rn_ending_columns(const struct rain *e, double progress, double *lo, double *hi) {
    int style = rn_style(e->s.ending_style);
    if (e->w <= 1 || style == 0) {
        *lo = 0;
        *hi = (double)e->w;
        return;
    }
    rn_columns(e, style, (1 - ambience_clamp01(progress)) * (double)e->w, lo, hi);
}

// ---- spawning

// A drop at col. With layers its size and distance are drawn (sizes biased small, as Marshall and
// Palmer found), and its fall speed, streak, width and brightness all follow from them: near big
// drops fast, long, wide and bright, far small ones the opposite.
static void rn_spawn_drop_at(struct rain *e, double col) {
    const struct rn_settings *s = &e->s;
    col = fmax(0, fmin((double)e->w - 1, col));
    double rs = rn_res_scale(e);
    bool depth_on = s->layers >= 2;
    double size_frac = 0;
    double depth_t = 0;
    double d_mm = rn_ref_rain_mm;
    double dist_fall = 1.0;
    if (depth_on) {
        size_frac = musl_pow(ambience_rng_float(&e->rng), 1.3);
        depth_t = ambience_rng_float(&e->rng);
        d_mm = rn_lerp_depth(0.5, 4.5, size_frac);
        dist_fall = rn_lerp_depth(1.0, 0.65, depth_t);
    }
    double v_term = rn_gunn_kinzer(d_mm);
    double speed_mul = (v_term / rn_gunn_kinzer(rn_ref_rain_mm)) * dist_fall;
    double size_mul = (d_mm / rn_ref_rain_mm) * dist_fall;
    double bright = 1.0;
    if (depth_on) {
        bright = (0.45 + 0.55 * dist_fall) * (0.45 + 0.55 * size_frac);
    }
    double s_jit = (ambience_rng_float(&e->rng) * 2 - 1) * s->speed_jit;
    double w_jit = (ambience_rng_float(&e->rng) * 2 - 1) * s->wind_jit;
    double intensity = s->speed / rn_ref_speed_knob;
    double speed = (v_term * dist_fall) * intensity * (1 + s_jit) * ((double)e->h / (rn_world_height_m * rn_client_fps));
    double wind = rn_current_wind(e) + w_jit * s->wind;
    if (speed < 0.05) {
        speed = 0.05;
    }
    double h_jit = (ambience_rng_float(&e->rng) * 2 - 1) * s->hue_sp;
    double hue = musl_fmod(rn_current_hue(e) + h_jit + 360, 360);
    double lt = ambience_rng_float(&e->rng);
    double lightness = (s->lmin + lt * (s->lmax - s->lmin)) * bright;
    struct ambience_rgba c = ambience_hsl_to_rgb(hue, s->sat, lightness);
    int streak = rn_int(round((double)s->streak * rs * speed_mul));
    if (streak < 1) {
        streak = 1;
    }
    int width = 1;
    if (depth_on && s->drop_width > 1) {
        double wf = ambience_clamp01(size_mul / (4.5 / rn_ref_rain_mm));
        width = rn_int(round(1 + (s->drop_width - 1) * wf));
        if (width < 1) {
            width = 1;
        }
    }
    AMBIENCE_RESERVE(e->a, e->drops, e->drops_cap, e->drops_len + 1);
    e->drops[e->drops_len++] = (struct rn_drop){
        .row = 0,
        .col = col,
        .color = c,
        .v_row = speed,
        .v_col = wind * speed,
        .streak_len = streak,
        .background = depth_t >= 0.55,
        .depth = depth_t,
        .width_cells = width,
        .d_mm = d_mm,
    };
}

static void rn_spawn_drop(struct rain *e) {
    rn_spawn_drop_at(e, ambience_rng_float(&e->rng) * (double)e->w);
}

static void rn_spawn_between(struct rain *e, double lo, double hi) {
    double col = lo;
    if (hi > lo) {
        col += ambience_rng_float(&e->rng) * (hi - lo);
    }
    rn_spawn_drop_at(e, col);
}

static void rn_spawn_splash(struct rain *e) {
    const struct rn_settings *s = &e->s;
    if (s->splash_size <= 0) {
        return;
    }
    int base = rn_int(round((double)s->splash_size * rn_res_scale(e)));
    if (base < 1) {
        base = 1;
    }
    int radius = ambience_jitter_int(&e->rng, base, 0.3);
    double hue = musl_fmod(rn_current_hue(e) + (ambience_rng_float(&e->rng) * 2 - 1) * s->hue_sp + 360, 360);
    struct ambience_rgba c = ambience_hsl_to_rgb(hue, s->sat, s->lmax);
    int row = ambience_rng_intn(&e->rng, e->h);
    int col = ambience_rng_intn(&e->rng, e->w);
    AMBIENCE_RESERVE(e->a, e->splashes, e->splashes_cap, e->splashes_len + 1);
    e->splashes[e->splashes_len++] = (struct rn_splash){row, col, 0, radius * 2, radius, c};
}

// A burst of 1 to burst drops.
static int rn_burst(struct rain *e) {
    return e->s.burst > 1 ? 1 + ambience_rng_intn(&e->rng, e->s.burst) : 1;
}

// ---- the intro and ending

static void rn_start_intro(struct rain *e) {
    e->downpour_ticks = 0;
    e->downpour_mult = 0;
    e->calm_ticks = 0;
    e->gust_ticks = 0;
    e->gust_wind = 0;
    e->splashes_len = 0;
    e->drops_len = 0;
    e->ending_ticks = 0;
    e->ending_total = 0;
    e->ending_fade = 0;
    e->ending_splash_left = 0;
    e->ending_splash_total = 0;
    e->intro_total = e->s.intro_dur <= 0 ? 60 : e->s.intro_dur;
    e->intro_ticks = e->intro_total;
    double lo = 0;
    double hi = 0;
    for (int i = 0; i < e->s.intro_seed; i++) {
        rn_intro_columns(e, 0, &lo, &hi);
        rn_spawn_between(e, lo, hi);
    }
}

// Sparse first drops, thickening to the steady rate as the curtain opens.
static void rn_step_intro(struct rain *e) {
    double progress = ambience_phase_progress(e->intro_total, e->intro_ticks);
    double sparse = e->s.intro_sparse < 1 ? 1 : e->s.intro_sparse;
    double factor = 1 + (sparse - 1) * (1 - progress);
    int every = rn_int(round((double)e->s.spawn * factor));
    if (every < 1) {
        every = 1;
    }
    if (ambience_rng_intn(&e->rng, every) == 0) {
        int burst = rn_burst(e);
        double lo = 0;
        double hi = 0;
        for (int i = 0; i < burst; i++) {
            rn_intro_columns(e, progress, &lo, &hi);
            rn_spawn_between(e, lo, hi);
        }
    }
    e->intro_ticks--;
}

static void rn_start_ending(struct rain *e) {
    e->intro_ticks = 0;
    e->intro_total = 0;
    e->downpour_ticks = 0;
    e->downpour_mult = 0;
    e->calm_ticks = 0;
    e->gust_ticks = 0;
    e->gust_wind = 0;
    e->ending_fade = e->s.ending_dur <= 0 ? 60 : e->s.ending_dur;
    e->ending_total = e->ending_fade + ambience_imax(0, e->s.ending_linger);
    if (e->ending_total < 1) {
        e->ending_total = e->ending_fade;
    }
    e->ending_ticks = e->ending_total;
    e->ending_splash_total = ambience_imax(0, e->s.ending_splashes);
    e->ending_splash_left = e->ending_splash_total;
}

// The last splashes spread over the ending, and drops thinning to nothing over its fade.
static void rn_step_ending(struct rain *e) {
    double total_progress = ambience_phase_progress(e->ending_total, e->ending_ticks);
    if (e->ending_splash_left > 0 && e->ending_splash_total > 0) {
        int target = rn_int(floor(musl_pow(total_progress, 1.8) * (double)e->ending_splash_total));
        int done = e->ending_splash_total - e->ending_splash_left;
        while (done < target && e->ending_splash_left > 0) {
            rn_spawn_splash(e);
            e->ending_splash_left--;
            done++;
        }
    }
    int elapsed = e->ending_total - e->ending_ticks;
    if (elapsed < e->ending_fade) {
        double fade = ambience_clamp01((double)elapsed / (double)ambience_imax(1, e->ending_fade - 1));
        double factor = 1 + 18 * fade * fade;
        int every = rn_int(round((double)e->s.spawn * factor));
        if (every < 1) {
            every = 1;
        }
        if (ambience_rng_intn(&e->rng, every) == 0) {
            double lo = 0;
            double hi = 0;
            rn_ending_columns(e, fade, &lo, &hi);
            rn_spawn_between(e, lo, hi);
        }
    }
    e->ending_ticks = ambience_imax(0, e->ending_ticks - 1);
}

// ---- painting

static void rn_paint_splashes(struct rain *e) {
    for (size_t i = 0; i < e->splashes_len; i++) {
        const struct rn_splash *sp = &e->splashes[i];
        double t = (double)sp->age / (double)sp->max_age;
        double radius = t * (double)sp->max_radius;
        struct ambience_rgba c = rn_scale(sp->color, 1 - t);
        int steps = rn_int(2 * AMBIENCE_PI * radius);
        if (steps < 8) {
            steps = 8;
        }
        for (int k = 0; k < steps; k++) {
            double theta = 2 * AMBIENCE_PI * (double)k / (double)steps;
            int64_t gc = (int64_t)sp->col + rn_i64(round(radius * musl_cos(theta)));
            int64_t gr = (int64_t)sp->row + rn_i64(round(radius * musl_sin(theta)));
            rn_paint_max(&e->grid, gr, gc, c);
        }
    }
}

// Far rain as a sheet of streaks, each placed by a hash of its index and moved by the tick alone.
static void rn_paint_sheet(struct rain *e) {
    const struct rn_settings *s = &e->s;
    if (s->sheet <= 0 || e->w <= 0 || e->h <= 0) {
        return;
    }
    double rs = rn_res_scale(e);
    int length = rn_int(round((double)s->sheet_len * rs));
    length = ambience_imax(length, rn_int(round(2 * rs)));
    length = ambience_imin(length, rn_int(round(40 * rs)));
    length = ambience_imax(length, 2);
    double strength = ambience_clamp01(s->sheet_alpha);
    if (strength <= 0) {
        return;
    }
    double speed = (s->sheet_speed <= 0 ? 1 : s->sheet_speed) * rs;
    double intensity = rn_layer_intensity(e);
    if (intensity <= 0) {
        return;
    }
    int streams = rn_int(round(ambience_clamp01(s->sheet) * (double)e->w * 0.85 * intensity));
    if (streams < 1) {
        return;
    }
    double span = (double)(e->h + length * 2);
    double wind = rn_current_wind(e);
    double row_step = 0;
    double col_step = 0;
    rn_normalized_motion(1, wind, &row_step, &col_step);
    for (int i = 0; i < streams; i++) {
        uint64_t n = (uint64_t)i;
        uint64_t h0 = rn_hash64((n * 0x9e3779b97f4a7c15U) + 0x6a09e667f3bcc909U);
        uint64_t h1 = rn_hash64((n * 0xc2b2ae3d27d4eb4fU) + 0xbb67ae8584caa73bU);
        uint64_t h2 = rn_hash64((n * 0x165667b19e3779f9U) + 0x3c6ef372fe94f82bU);
        double phase = rn_hash_unit(h0) * span;
        double stream_speed = speed * (0.75 + rn_hash_unit(h1) * 0.5);
        double head_row = musl_fmod(phase + (double)e->tick * stream_speed, span) - (double)length;
        double base_col = rn_hash_unit(h2) * (double)e->w;
        double hue = musl_fmod(rn_current_hue(e) + (rn_hash_unit(h1) * 2 - 1) * s->hue_sp * 0.5 + 360, 360);
        double light = s->lmin + rn_hash_unit(h0) * (s->lmax - s->lmin);
        struct ambience_rgba base = ambience_hsl_to_rgb(hue, s->sat * 0.55, light);
        for (int j = 0; j < length; j++) {
            double row = head_row - (double)j * row_step;
            double col = base_col + row * wind - (double)j * col_step;
            int64_t gr = rn_i64(floor(row));
            if (gr < 0 || gr >= e->h) {
                continue;
            }
            int64_t gc = rn_wrap(rn_i64(round(col)), e->w);
            double tail = 1 - (double)j / (double)length;
            double brightness = strength * (0.35 + 0.65 * tail) * (0.75 + rn_hash_unit(h2) * 0.25);
            rn_paint_max(&e->grid, gr, gc, rn_scale(base, brightness));
        }
    }
}

// Rain crossing close to the glass: a few streaks born each tick (by a hash of the tick), each
// crossing the screen in a handful of frames.
static void rn_paint_front_plane(struct rain *e) {
    const struct rn_settings *s = &e->s;
    if (s->front <= 0 || e->w <= 0 || e->h <= 0) {
        return;
    }
    double rs = rn_res_scale(e);
    int length = rn_int(round((double)s->front_len * rs));
    length = ambience_imax(length, rn_int(round(4 * rs)));
    length = ambience_imin(length, rn_int(round(64 * rs)));
    length = ambience_imax(length, 4);
    double strength = ambience_clamp01(s->front_alpha);
    if (strength <= 0) {
        return;
    }
    double speed = (s->front_speed <= 0 ? 54 : s->front_speed) * rs;
    double wind = rn_current_wind(e);
    int life = rn_int(ceil(((double)e->h + (double)length * 2) / speed)) + 1;
    life = ambience_imin(18, ambience_imax(3, life));
    double events_per_tick = ambience_clamp01(s->front) * (double)e->w * 0.038 * rn_layer_intensity(e);
    for (int age = 0; age <= life; age++) {
        int64_t birth = e->tick - age;
        if (birth < 0) {
            continue;
        }
        uint64_t birth_hash = rn_hash64(((uint64_t)birth * 0x9e3779b97f4a7c15U) + 0x8f1bbcdcaf1476d9U);
        int count = rn_int(floor(events_per_tick));
        if (rn_hash_unit(rn_hash64(birth_hash + 0x632be59bd9b4e019U)) < events_per_tick - (double)count) {
            count++;
        }
        if (count == 0 && events_per_tick > 0 && rn_hash_unit(birth_hash) < events_per_tick) {
            count = 1;
        }
        for (int i = 0; i < count; i++) {
            uint64_t n = (uint64_t)i;
            uint64_t h0 = rn_hash64(birth_hash + (n * 0x94d049bb133111ebU) + 0xa54ff53a5f1d36f1U);
            uint64_t h1 = rn_hash64(birth_hash + (n * 0xbf58476d1ce4e5b9U) + 0x510e527fade682d1U);
            uint64_t h2 = rn_hash64(birth_hash + (n * 0xd6e8feb86659fd93U) + 0x1f83d9abfb41bd6bU);
            uint64_t h3 = rn_hash64(birth_hash + (n * 0x9e3779b97f4a7c15U) + 0x243f6a8885a308d3U);
            double event_speed = speed * (0.68 + rn_hash_unit(h0) * 0.64);
            double sub_frame = rn_hash_unit(h1) * event_speed;
            double head_row = -(double)length + sub_frame + (double)age * event_speed;
            double event_wind = wind + (rn_hash_unit(h2) * 2 - 1) * 0.035;
            double row_step = 0;
            double col_step = 0;
            rn_normalized_motion(1, event_wind, &row_step, &col_step);
            double base_col = rn_hash_unit(h3) * (double)e->w;
            double hue = musl_fmod(rn_current_hue(e) + (rn_hash_unit(h1) * 2 - 1) * s->hue_sp * 0.35 + 360, 360);
            double light = s->lmax + (1 - s->lmax) * 0.25;
            struct ambience_rgba base = ambience_hsl_to_rgb(hue, s->sat * 0.45, light);
            int exposure = length + rn_int(round(fmin(event_speed * 0.65, (double)length * 1.5)));
            exposure = ambience_imin(exposure, rn_int(round(72 * rs)));
            for (int j = 0; j < exposure; j++) {
                double row = head_row - (double)j * row_step;
                double col = base_col + row * event_wind - (double)j * col_step;
                int64_t gr = rn_i64(floor(row));
                if (gr < 0 || gr >= e->h) {
                    continue;
                }
                int64_t gc = rn_i64(round(col));
                if (gc < 0 || gc >= e->w) {
                    continue;
                }
                double tail = musl_pow(1 - (double)j / (double)exposure, 1.7);
                double brightness = strength * (0.08 + 0.62 * tail) * (0.85 + rn_hash_unit(h0) * 0.15);
                rn_paint_max(&e->grid, gr, gc, rn_scale(base, brightness));
            }
        }
    }
}

// A drop's streak, its head back along its motion, fading by fade a cell and stamped its width
// across the motion.
static void rn_paint_drop_into(const struct rain *e, struct ambience_grid *g, const struct rn_drop *d) {
    double row_step = 0;
    double col_step = 0;
    rn_normalized_motion(d->v_row, d->v_col, &row_step, &col_step);
    int w = d->width_cells < 1 ? 1 : d->width_cells;
    double perp_row = -col_step;
    double perp_col = row_step;
    double half = (double)(w - 1) / 2;
    for (int i = 0; i < d->streak_len; i++) {
        double row = d->row - (double)i * row_step;
        double col = d->col - (double)i * col_step;
        struct ambience_rgba c = rn_scale(d->color, musl_pow(e->s.fade, (double)i));
        for (int k = 0; k < w; k++) {
            double off = (double)k - half;
            int64_t gr = rn_i64(floor(row + off * perp_row));
            int64_t gc = rn_i64(round(col + off * perp_col));
            rn_paint_max(g, gr, gc, c);
        }
    }
}

static void rn_paint(struct rain *e) {
    ambience_grid_clear(&e->grid);
    rn_paint_sheet(e);
    rn_paint_splashes(e);
    for (size_t i = 0; i < e->drops_len; i++) {
        rn_paint_drop_into(e, &e->grid, &e->drops[i]);
    }
    rn_paint_front_plane(e);
}

// ---- lifetime

static void rn_init(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings) {
    struct rain *e = self;
    e->a = a;
    e->w = w;
    e->h = h;
    ambience_grid_init(&e->grid, a, w, h);
    ambience_grid_init(&e->overlay, a, w, h);
    e->rng = ambience_rng_new(seed);
    memcpy(&e->s, settings, sizeof e->s);
    ambience_log_init(&e->log, a);
}

static void rn_drop_lists(struct rain *e) {
    if (e->drops != nullptr) {
        ALLOC_DROP(e->a, e->drops, e->drops_cap);
    }
    if (e->splashes != nullptr) {
        ALLOC_DROP(e->a, e->splashes, e->splashes_cap);
    }
    e->drops = nullptr;
    e->splashes = nullptr;
    e->drops_len = e->drops_cap = e->splashes_len = e->splashes_cap = 0;
}

static void rn_free(void *self) {
    struct rain *e = self;
    ambience_grid_drop(&e->grid);
    ambience_grid_drop(&e->overlay);
    rn_drop_lists(e);
    ambience_log_drop(&e->log);
}

// A new size empties the grid and lets the drops and splashes go (new ones fall soon); the event
// timers stay. The same size changes nothing.
static void rn_resize(void *self, int w, int h) {
    struct rain *e = self;
    if (w == e->w && h == e->h) {
        return;
    }
    e->w = w;
    e->h = h;
    ambience_grid_resize(&e->grid, w, h);
    ambience_grid_resize(&e->overlay, w, h);
    e->drops_len = 0;
    e->splashes_len = 0;
}

// New settings; a new speed rescales the drops already falling, so the lever is seen at once.
static void rn_configure(void *self, const void *settings) {
    struct rain *e = self;
    const struct rn_settings *next = settings;
    if (e->s.speed > 0 && next->speed != e->s.speed) {
        double ratio = next->speed / e->s.speed;
        for (size_t i = 0; i < e->drops_len; i++) {
            e->drops[i].v_row *= ratio;
            e->drops[i].v_col *= ratio;
        }
    }
    memcpy(&e->s, settings, sizeof e->s);
}

static const void *rn_get_settings(void *self) {
    struct rain *e = self;
    return &e->s;
}

static void rn_start_gust(struct rain *e) {
    e->gust_ticks = ambience_jitter_int(&e->rng, e->s.gust_dur, 0.3);
    double sign = ambience_rng_float(&e->rng) < 0.5 ? -1 : 1.0;
    e->gust_wind = sign * e->s.gust_str * (0.7 + ambience_rng_float(&e->rng) * 0.6);
}

static void rn_step(void *self) {
    struct rain *e = self;
    const struct rn_settings *s = &e->s;
    e->tick++;
    if (e->downpour_ticks > 0) {
        e->downpour_ticks--;
    }
    if (e->calm_ticks > 0) {
        e->calm_ticks--;
    }
    if (e->gust_ticks > 0) {
        e->gust_ticks--;
    } else {
        e->gust_wind = 0;
    }

    // The events roll only while no intro or ending is setting the scene.
    if (e->intro_ticks == 0 && e->ending_ticks == 0) {
        if (e->downpour_ticks == 0 && ambience_rng_float(&e->rng) < s->downpour_p) {
            e->downpour_ticks = ambience_jitter_int(&e->rng, s->downpour_dur, 0.3);
            e->downpour_mult = s->downpour_mult;
            ambience_log_add(&e->log, e->tick, STR("downpour"), "started (dur=%d, ×%.1f)", e->downpour_ticks,
                             e->downpour_mult);
        }
        if (e->calm_ticks == 0 && ambience_rng_float(&e->rng) < s->calm_p) {
            e->calm_ticks = ambience_jitter_int(&e->rng, s->calm_dur, 0.3);
            ambience_log_add(&e->log, e->tick, STR("calm"), "started (dur=%d)", e->calm_ticks);
        }
        if (e->gust_ticks == 0 && ambience_rng_float(&e->rng) < s->gust_p) {
            rn_start_gust(e);
            ambience_log_add(&e->log, e->tick, STR("gust"), "started (dur=%d, wind=%+.2f)", e->gust_ticks, e->gust_wind);
        }
        if (ambience_rng_float(&e->rng) < s->splash_p) {
            rn_spawn_splash(e);
            ambience_log_add(&e->log, e->tick, STR("splash"), "fired");
        }
    }

    if (e->intro_ticks > 0) {
        rn_step_intro(e);
    } else if (e->ending_ticks > 0) {
        rn_step_ending(e);
    } else {
        int every = s->spawn;
        if (e->downpour_ticks > 0 && e->downpour_mult > 1) {
            every = ambience_imax(1, rn_int((double)s->spawn / e->downpour_mult));
        }
        if (e->calm_ticks == 0 && ambience_rng_intn(&e->rng, every) == 0) {
            int burst = rn_burst(e);
            for (int i = 0; i < burst; i++) {
                rn_spawn_drop(e);
            }
        }
    }

    // Each drop moves; one whose whole trail has left the bottom (or that rose off the top) goes.
    size_t kept = 0;
    for (size_t i = 0; i < e->drops_len; i++) {
        struct rn_drop d = e->drops[i];
        d.row += d.v_row;
        d.col += d.v_col;
        double row_step = 0;
        double col_step = 0;
        rn_normalized_motion(d.v_row, d.v_col, &row_step, &col_step);
        double tail_row = d.row - (double)(d.streak_len - 1) * row_step;
        if (tail_row < (double)e->h && d.row > -(double)d.streak_len) {
            e->drops[kept++] = d;
        }
    }
    e->drops_len = kept;

    kept = 0;
    for (size_t i = 0; i < e->splashes_len; i++) {
        struct rn_splash sp = e->splashes[i];
        sp.age++;
        if (sp.age < sp.max_age) {
            e->splashes[kept++] = sp;
        }
    }
    e->splashes_len = kept;

    rn_paint(e);
}

static const struct ambience_grid *rn_frame(void *self) {
    struct rain *e = self;
    return &e->grid;
}

// The drops at or nearer than the overlay's depth, alone on a clear grid, for drawing over the
// page; with the overlay at 0 it is empty. The frame is the same whatever this holds.
static const struct ambience_grid *rn_overlay(void *self) {
    struct rain *e = self;
    ambience_grid_clear(&e->overlay);
    if (e->s.overlay <= 0) {
        return &e->overlay;
    }
    for (size_t i = 0; i < e->drops_len; i++) {
        if (e->drops[i].depth <= e->s.overlay) {
            rn_paint_drop_into(e, &e->overlay, &e->drops[i]);
        }
    }
    return &e->overlay;
}

static bool rn_trigger(void *self, str name) {
    struct rain *e = self;
    if (str_eq(name, STR("intro"))) {
        rn_start_intro(e);
        // Painted now, so a client that has not stepped yet shows the near-empty start rather than
        // the storm its snapshot restored.
        rn_paint(e);
        ambience_log_add(&e->log, e->tick, STR("intro"), "started (%s, dur=%d)", rn_intro_style_name(e->s.intro_style),
                         e->intro_total);
    } else if (str_eq(name, STR("ending"))) {
        rn_start_ending(e);
        ambience_log_add(&e->log, e->tick, STR("ending"), "started (%s, taper=%d, linger=%d, splashes=%d)",
                         rn_ending_style_name(e->s.ending_style), e->ending_fade, e->ending_total - e->ending_fade,
                         e->ending_splash_total);
    } else if (str_eq(name, STR("downpour"))) {
        e->downpour_ticks = ambience_jitter_int(&e->rng, e->s.downpour_dur, 0.3);
        e->downpour_mult = e->s.downpour_mult;
        ambience_log_add(&e->log, e->tick, STR("downpour"), "triggered (dur=%d, ×%.1f)", e->downpour_ticks,
                         e->downpour_mult);
    } else if (str_eq(name, STR("calm"))) {
        e->calm_ticks = ambience_jitter_int(&e->rng, e->s.calm_dur, 0.3);
        ambience_log_add(&e->log, e->tick, STR("calm"), "triggered (dur=%d)", e->calm_ticks);
    } else if (str_eq(name, STR("gust"))) {
        rn_start_gust(e);
        ambience_log_add(&e->log, e->tick, STR("gust"), "triggered (dur=%d, wind=%+.2f)", e->gust_ticks, e->gust_wind);
    } else if (str_eq(name, STR("splash"))) {
        rn_spawn_splash(e);
        ambience_log_add(&e->log, e->tick, STR("splash"), "triggered");
    } else {
        return false;
    }
    return true;
}

// Not terminal: once the ending runs out the events and the steady rain come back.
static enum ambience_lifecycle rn_lifecycle(void *self) {
    struct rain *e = self;
    if (e->intro_ticks > 0) {
        return ambience_lifecycle_intro;
    }
    if (e->ending_ticks > 0) {
        return ambience_lifecycle_ending;
    }
    return ambience_lifecycle_running;
}

// ---- the wire

static constexpr size_t rn_drop_wire_bytes = sizeof(double[2]) + 3 + sizeof(double[2]) + sizeof(int32_t) + 1 +
                                             sizeof(double) + sizeof(int32_t) + sizeof(double);
static constexpr size_t rn_splash_wire_bytes = sizeof(int32_t[5]) + 3;

// The Go's RainSnapshot (and PersistedState, the same fields), with each drop's diameter, which
// the Go's wire leaves out.
static void rn_put(void *self, struct buf *out) {
    struct rain *e = self;
    ambience_put_i64(out, e->tick);
    ambience_put_i32(out, e->downpour_ticks);
    ambience_put_f64(out, e->downpour_mult);
    ambience_put_i32(out, e->calm_ticks);
    ambience_put_i32(out, e->gust_ticks);
    ambience_put_f64(out, e->gust_wind);
    ambience_put_i32(out, e->intro_ticks);
    ambience_put_i32(out, e->intro_total);
    ambience_put_i32(out, e->ending_ticks);
    ambience_put_i32(out, e->ending_total);
    ambience_put_u8(out, rn_lifecycle(e));
    ambience_put_i32(out, e->ending_fade);
    ambience_put_i32(out, e->ending_splash_left);
    ambience_put_i32(out, e->ending_splash_total);
    ambience_put_u64(out, e->rng.state);
    ambience_put_u32(out, (uint32_t)e->drops_len);
    for (size_t i = 0; i < e->drops_len; i++) {
        const struct rn_drop *d = &e->drops[i];
        ambience_put_f64(out, d->row);
        ambience_put_f64(out, d->col);
        ambience_put_u8(out, d->color.r);
        ambience_put_u8(out, d->color.g);
        ambience_put_u8(out, d->color.b);
        ambience_put_f64(out, d->v_row);
        ambience_put_f64(out, d->v_col);
        ambience_put_i32(out, d->streak_len);
        ambience_put_u8(out, d->background ? 1 : 0);
        ambience_put_f64(out, d->depth);
        ambience_put_i32(out, d->width_cells);
        ambience_put_f64(out, d->d_mm);
    }
    ambience_put_u32(out, (uint32_t)e->splashes_len);
    for (size_t i = 0; i < e->splashes_len; i++) {
        const struct rn_splash *sp = &e->splashes[i];
        ambience_put_i32(out, sp->row);
        ambience_put_i32(out, sp->col);
        ambience_put_i32(out, sp->age);
        ambience_put_i32(out, sp->max_age);
        ambience_put_i32(out, sp->max_radius);
        ambience_put_u8(out, sp->color.r);
        ambience_put_u8(out, sp->color.g);
        ambience_put_u8(out, sp->color.b);
    }
}

// Reads what rn_put wrote and paints it, applying it only when all of it was there. A splash
// outside its life (which the Go never makes, and whose ring has no size) is let go.
static bool rn_restore_state(struct rain *e, struct ambience_wire *in) {
    struct rain next = *e;
    next.tick = ambience_get_i64(in);
    next.downpour_ticks = ambience_get_i32(in);
    next.downpour_mult = ambience_get_f64(in);
    next.calm_ticks = ambience_get_i32(in);
    next.gust_ticks = ambience_get_i32(in);
    next.gust_wind = ambience_get_f64(in);
    next.intro_ticks = ambience_get_i32(in);
    next.intro_total = ambience_get_i32(in);
    next.ending_ticks = ambience_get_i32(in);
    next.ending_total = ambience_get_i32(in);
    (void)ambience_get_u8(in); // the lifecycle, which the counters say
    next.ending_fade = ambience_get_i32(in);
    next.ending_splash_left = ambience_get_i32(in);
    next.ending_splash_total = ambience_get_i32(in);
    uint64_t state = ambience_get_u64(in);
    size_t drops_n = ambience_get_count(in, rn_drop_wire_bytes);
    struct rn_drop *drops = drops_n == 0 ? nullptr : ALLOC(e->a, struct rn_drop, drops_n);
    for (size_t i = 0; i < drops_n; i++) {
        struct rn_drop *d = &drops[i];
        d->row = ambience_get_f64(in);
        d->col = ambience_get_f64(in);
        d->color.r = ambience_get_u8(in);
        d->color.g = ambience_get_u8(in);
        d->color.b = ambience_get_u8(in);
        d->color.a = 255;
        d->v_row = ambience_get_f64(in);
        d->v_col = ambience_get_f64(in);
        d->streak_len = ambience_get_i32(in);
        d->background = ambience_get_u8(in) != 0;
        d->depth = ambience_get_f64(in);
        d->width_cells = ambience_get_i32(in);
        d->d_mm = ambience_get_f64(in);
    }
    size_t splashes_n = ambience_get_count(in, rn_splash_wire_bytes);
    struct rn_splash *splashes = splashes_n == 0 ? nullptr : ALLOC(e->a, struct rn_splash, splashes_n);
    size_t kept = 0;
    for (size_t i = 0; i < splashes_n; i++) {
        struct rn_splash sp;
        sp.row = ambience_get_i32(in);
        sp.col = ambience_get_i32(in);
        sp.age = ambience_get_i32(in);
        sp.max_age = ambience_get_i32(in);
        sp.max_radius = ambience_get_i32(in);
        sp.color.r = ambience_get_u8(in);
        sp.color.g = ambience_get_u8(in);
        sp.color.b = ambience_get_u8(in);
        sp.color.a = 255;
        if (sp.max_age > 0 && sp.age >= 0 && sp.age < sp.max_age) {
            splashes[kept++] = sp;
        }
    }
    if (in->bad) {
        if (drops != nullptr) {
            ALLOC_DROP(e->a, drops, drops_n);
        }
        if (splashes != nullptr) {
            ALLOC_DROP(e->a, splashes, splashes_n);
        }
        return false;
    }
    *e = next;
    rn_drop_lists(e);
    e->drops = drops;
    e->drops_len = e->drops_cap = drops_n;
    e->splashes = splashes;
    e->splashes_len = kept;
    e->splashes_cap = splashes_n;
    if (state != 0) {
        ambience_rng_set_state(&e->rng, state);
    }
    rn_paint(e);
    return true;
}

STATUS static enum status rn_restore(void *self, struct ambience_wire *in, struct error *err) {
    (void)err;
    (void)rn_restore_state(self, in);
    return status_ok; // the envelope's check says what was cut short
}

static void rn_entropy(void *self, int64_t delta) {
    struct rain *e = self;
    ambience_rng_mix(&e->rng, delta);
}

static int64_t rn_tick(void *self) {
    struct rain *e = self;
    return e->tick;
}

static struct ambience_log *rn_log(void *self) {
    struct rain *e = self;
    return &e->log;
}

const struct ambience_effect_def ambience_rain = {
    .name = AMBIENCE_S("rain"),
    .grid_height = rn_ref_grid_h,
    .fresh_join = true,
    .bare_zero = true,
    .knobs = rn_knobs,
    .knob_count = sizeof rn_knobs / sizeof rn_knobs[0],
    .settings_size = sizeof(struct rn_settings),
    .size = sizeof(struct rain),
    .settle = rn_settle,
    .init = rn_init,
    .drop = rn_free,
    .resize = rn_resize,
    .step = rn_step,
    .frame = rn_frame,
    .overlay = rn_overlay,
    .trigger = rn_trigger,
    .settings = rn_get_settings,
    .configure = rn_configure,
    .snapshot = rn_put,
    .restore = rn_restore,
    .persist = rn_put,
    .restore_persisted = rn_restore,
    .entropy = rn_entropy,
    .tick = rn_tick,
    .lifecycle = rn_lifecycle,
    .log = rn_log,
};
