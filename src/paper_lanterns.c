// Paper lanterns: a calm sky-lantern release. Lone lanterns and clusters rise from below the
// frame, swaying on the wind, glowing round a small flame, and fading as they near the top; an
// intro launches a first lantern and then a cluster, and the ending stops the releases, lets the
// lanterns in the air fade, and holds a dark sky (the Go's sim/paper_lanterns.go).
#include <string.h>

#include "ambience_internal.h"

struct pl_settings {
    int intro_dur, intro_first_delay, intro_cluster_delay;
    int ending_stop, ending_tail;
    int lone_every, release_gap, max_lanterns, release_min, release_max, release_window;
    double rise_speed, speed_jitter, wind, wind_jitter, sway;
    double size, fade_start;
    int fade_dur;
    double hue, hue_spread, saturation, lightness_min, lightness_max;
    int layers;
    double layer_balance;
    double emit_chance, release_chance, wind_drift_chance, fade_chance, quiet_gap_chance;
    int wind_drift_dur;
    double wind_drift_strength;
    int quiet_gap_dur;
};

#define PL_KNOB(store, field, key, ...) AMBIENCE_KNOB_AS(store, struct pl_settings, field, key, __VA_ARGS__)

static const struct ambience_knob pl_knobs[] = {
    PL_KNOB(int, intro_dur, "intro_dur", "intro dur", spawn, "introduction", int, 40, 480, 10, 190, "",
            "Ticks spent from dark sky through the first cluster. Fire intro to preview."),
    PL_KNOB(int, intro_first_delay, "intro_first", "first delay", spawn, "introduction", int, 0, 160, 5, 24, "intro",
            "Delay before the first lone lantern launches during the intro."),
    PL_KNOB(int, intro_cluster_delay, "intro_cluster", "cluster delay", spawn, "introduction", int, 20, 360, 5, 105, "",
            "Delay before the intro release pulse establishes the festival rhythm."),
    PL_KNOB(int, ending_stop, "ending_stop", "stop delay", end, "ending", int, 0, 240, 5, 0, "ending",
            "Ticks after ending fires before automatic releases stop."),
    PL_KNOB(int, ending_tail, "ending_tail", "tail", end, "ending", int, 60, 900, 15, 260, "",
            "Ticks for in-flight lanterns to rise and fade before the sky holds dark."),
    PL_KNOB(int, lone_every, "lone_every", "lone every", lever, "rhythm", int, 25, 420, 5, 95, "",
            "Average ticks between lone drifters outside cluster releases."),
    PL_KNOB(int, release_gap, "release_gap", "cluster gap", lever, "rhythm", int, 90, 1200, 15, 420, "",
            "Average ticks between scheduled release-pulse clusters."),
    PL_KNOB(int, max_lanterns, "max", "max lanterns", lever, "rhythm", int, 8, 180, 1, 80, "",
            "Maximum active lantern count."),
    PL_KNOB(int, release_min, "release_min", "cluster min", event_mod, "release-pulse", int, 1, 16, 1, 5, "",
            "Minimum lanterns queued by a release-pulse event."),
    PL_KNOB(int, release_max, "release_max", "cluster max", event_mod, "release-pulse", int, 2, 20, 1, 9, "",
            "Maximum lanterns queued by a release-pulse event."),
    PL_KNOB(int, release_window, "release_window", "release win", event_mod, "release-pulse", int, 1, 90, 1, 24, "",
            "Ticks over which a cluster is emitted instead of appearing at once."),
    PL_KNOB(double, rise_speed, "rise", "rise speed", lever, "motion", float, 0.025, 0.22, 0.005, 0.076, "",
            "Rows per tick each lantern rises. Lower values read more buoyant."),
    PL_KNOB(double, speed_jitter, "rise_jit", "rise jitter", spawn, "motion", float, 0, 0.8, 0.02, 0.28, "",
            "Per-lantern speed variation at launch."),
    PL_KNOB(double, wind, "wind", "wind", lever, "motion", float, -1.5, 1.5, 0.05, 0.18, "",
            "Global horizontal drift bias. Negative bends left, positive bends right."),
    PL_KNOB(double, wind_jitter, "wind_jit", "wind jitter", spawn, "motion", float, 0, 1.0, 0.05, 0.22, "",
            "Per-lantern horizontal drift variation at launch."),
    PL_KNOB(double, sway, "sway", "sway", lever, "motion", float, 0, 1.8, 0.05, 0.55, "",
            "Slow side-to-side breathing in each lantern path."),
    PL_KNOB(double, size, "size", "size", spawn, "shape", float, 0.7, 3.2, 0.1, 1.45, "",
            "Lantern body size in low-resolution pixels."),
    PL_KNOB(double, fade_start, "fade_start", "fade top", end, "shape", float, 0.08, 0.65, 0.01, 0.28, "",
            "Top-screen fraction where natural altitude fade begins."),
    PL_KNOB(int, fade_dur, "fade_dur", "fade dur", event_mod, "lantern-fade", int, 20, 240, 5, 95, "",
            "Ticks for a manually faded lantern to dim out."),
    PL_KNOB(double, hue, "hue", "hue", lever, "color", float, 18, 58, 1, 36, "",
            "Lantern palette hue. The main scene knob for warm paper colors."),
    PL_KNOB(double, hue_spread, "hue_sp", "hue spread", spawn, "color", float, 0, 36, 1, 11, "",
            "Per-lantern hue variation across the warm palette."),
    PL_KNOB(double, saturation, "sat", "saturation", lever, "color", float, 0.15, 1, 0.01, 0.76, "",
            "Paper and glow color saturation."),
    PL_KNOB(double, lightness_min, "lmin", "light min", lever, "color", float, 0.15, 0.8, 0.01, 0.46, "",
            "Dim end of the lantern paper palette."),
    PL_KNOB(double, lightness_max, "lmax", "light max", lever, "color", float, 0.25, 0.95, 0.01, 0.78, "",
            "Bright end of the lantern paper palette."),
    PL_KNOB(int, layers, "layers", "layers", lever, "depth", int, 1, 2, 1, 2, "",
            "1 = single field. 2 = dimmer smaller background lanterns."),
    PL_KNOB(double, layer_balance, "lbal", "bg balance", lever, "depth", float, 0, 0.9, 0.05, 0.42, "",
            "Fraction of newly launched lanterns assigned to the background layer."),
    PL_KNOB(double, emit_chance, "emit_p", "lantern emit", event, "", float, 0, 0.02, 0.0005, 0, "lantern-emit",
            "Per-tick chance of an extra single-lantern launch."),
    PL_KNOB(double, release_chance, "release_p", "release pulse", event, "", float, 0, 0.01, 0.00025, 0, "release-pulse",
            "Per-tick chance of an extra cluster release."),
    PL_KNOB(double, wind_drift_chance, "wind_drift_p", "wind drift", event, "", float, 0, 0.01, 0.00025, 0, "wind-drift",
            "Per-tick chance of a temporary global drift-bias shift."),
    PL_KNOB(double, fade_chance, "fade_p", "lantern fade", event, "", float, 0, 0.02, 0.0005, 0, "lantern-fade",
            "Per-tick chance to dim the highest in-flight lantern."),
    PL_KNOB(double, quiet_gap_chance, "quiet_gap_p", "quiet gap", event, "", float, 0, 0.01, 0.00025, 0, "quiet-gap",
            "Per-tick chance of a temporary suppression window between releases."),
    PL_KNOB(int, wind_drift_dur, "wind_drift_dur", "drift dur", event_mod, "wind-drift", int, 30, 600, 10, 210, "",
            "Duration of a wind-drift bias shift."),
    PL_KNOB(double, wind_drift_strength, "wind_drift_str", "drift str", event_mod, "wind-drift", float, 0.05, 2.0, 0.05, 0.55, "",
            "Magnitude of the temporary wind-drift bias."),
    PL_KNOB(int, quiet_gap_dur, "quiet_gap_dur", "quiet dur", event_mod, "quiet-gap", int, 60, 1200, 15, 300, "",
            "Duration of the quiet-gap release suppression window."),
};

struct pl_lantern {
    double row, col, v_row, v_col;
    struct ambience_rgba color;
    double phase, sway, size;
    bool background;
    int fade_ticks, fade_total;
};

// Its counters and lanterns first: the tests read them.
struct paper_lanterns {
    int64_t tick;
    int intro_ticks, intro_total;
    bool intro_first_launched, intro_cluster_launched;
    int ending_ticks, ending_total;
    bool ended;
    int quiet_gap_ticks, wind_drift_ticks;
    double wind_shift;
    int release_queue, release_window_ticks;
    int next_lone_in, next_release_in;
    struct pl_lantern *lanterns;
    size_t lanterns_len, lanterns_cap;
    struct allocator *a;
    int w, h;
    struct ambience_grid grid;
    struct ambience_rng rng;
    struct pl_settings settings;
    struct ambience_log log;
};

static void pl_settle(void *settings) {
    struct pl_settings *s = settings;
    if (s->intro_dur <= 0) {
        s->intro_dur = 190;
    }
    if (s->intro_first_delay <= 0) {
        s->intro_first_delay = 24; // a delay of 0 reads as unset, as in the Go
    }
    if (s->intro_cluster_delay <= s->intro_first_delay) {
        s->intro_cluster_delay = 105;
    }
    s->ending_stop = ambience_imax(0, s->ending_stop);
    if (s->ending_tail <= 0) {
        s->ending_tail = 260;
    }
    if (s->lone_every <= 0) {
        s->lone_every = 95;
    }
    if (s->release_gap <= 0) {
        s->release_gap = 420;
    }
    if (s->max_lanterns <= 0) {
        s->max_lanterns = 80;
    }
    if (s->release_min <= 0) {
        s->release_min = 5;
    }
    if (s->release_max <= 0) {
        s->release_max = 9;
    }
    if (s->release_max < s->release_min) {
        int t = s->release_min;
        s->release_min = s->release_max;
        s->release_max = t;
    }
    if (s->release_window <= 0) {
        s->release_window = 24;
    }
    if (s->rise_speed <= 0) {
        s->rise_speed = 0.076;
    }
    if (s->wind == 0) {
        s->wind = 0.18;
    }
    if (s->speed_jitter <= 0) {
        s->speed_jitter = 0.28;
    }
    if (s->wind_jitter <= 0) {
        s->wind_jitter = 0.22;
    }
    if (s->sway <= 0) {
        s->sway = 0.55;
    }
    if (s->size <= 0) {
        s->size = 1.45;
    }
    if (s->fade_start <= 0) {
        s->fade_start = 0.28;
    }
    s->fade_start = fmin(0.9, s->fade_start);
    if (s->fade_dur <= 0) {
        s->fade_dur = 95;
    }
    if (s->hue == 0) {
        s->hue = 36;
    }
    if (s->hue_spread <= 0) {
        s->hue_spread = 11;
    }
    if (s->saturation <= 0) {
        s->saturation = 0.76;
    }
    if (s->lightness_min <= 0) {
        s->lightness_min = 0.46;
    }
    if (s->lightness_max <= 0) {
        s->lightness_max = 0.78;
    }
    if (s->lightness_max < s->lightness_min) {
        double t = s->lightness_min;
        s->lightness_min = s->lightness_max;
        s->lightness_max = t;
    }
    if (s->layers <= 0) {
        s->layers = 2;
    }
    if (s->layer_balance <= 0) {
        s->layer_balance = 0.42;
    }
    if (s->wind_drift_dur <= 0) {
        s->wind_drift_dur = 210;
    }
    if (s->wind_drift_strength <= 0) {
        s->wind_drift_strength = 0.55;
    }
    if (s->quiet_gap_dur <= 0) {
        s->quiet_gap_dur = 300;
    }
}

static void pl_init(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings) {
    struct paper_lanterns *p = self;
    p->a = a;
    p->w = w;
    p->h = h;
    ambience_grid_init(&p->grid, a, w, h);
    p->rng = ambience_rng_new(seed);
    memcpy(&p->settings, settings, sizeof p->settings);
    ambience_log_init(&p->log, a);
    p->next_lone_in = 1;
    p->next_release_in = ambience_imax(20, p->settings.release_gap / 4);
}

static void pl_drop_lanterns(struct paper_lanterns *p) {
    if (p->lanterns != nullptr) {
        ALLOC_DROP(p->a, p->lanterns, p->lanterns_cap);
    }
    p->lanterns = nullptr;
    p->lanterns_len = p->lanterns_cap = 0;
}

static void pl_drop(void *self) {
    struct paper_lanterns *p = self;
    ambience_grid_drop(&p->grid);
    pl_drop_lanterns(p);
    ambience_log_drop(&p->log);
}

// base ticks give or take spread, drawing from the generator only past a tick.
static int pl_jitter_ticks(struct paper_lanterns *p, int base, double spread) {
    if (base <= 1) {
        return 1;
    }
    return ambience_jitter_int(&p->rng, base, spread);
}

// A fresh empty sky with no lanterns, painted at the next step (as the Go's Resize leaves it).
static void pl_resize(void *self, int w, int h) {
    struct paper_lanterns *p = self;
    if (w <= 0 || h <= 0 || (w == p->w && h == p->h)) {
        return;
    }
    p->w = w;
    p->h = h;
    ambience_grid_resize(&p->grid, w, h);
    p->lanterns_len = 0;
}

static void pl_configure(void *self, const void *settings) {
    struct paper_lanterns *p = self;
    memcpy(&p->settings, settings, sizeof p->settings);
    if (p->next_lone_in <= 0) {
        p->next_lone_in = pl_jitter_ticks(p, p->settings.lone_every, 0.25);
    }
    if (p->next_release_in <= 0) {
        p->next_release_in = pl_jitter_ticks(p, p->settings.release_gap, 0.25);
    }
}

// Launches a lantern just below the frame, unless the sky is full. A cluster's lanterns spread a
// little more on the wind. The generator's draws are taken one statement at a time, in the Go's
// order.
static bool pl_spawn(struct paper_lanterns *p, bool cluster) {
    const struct pl_settings *s = &p->settings;
    if (p->lanterns_len >= (size_t)ambience_imax(0, s->max_lanterns) || p->w <= 0 || p->h <= 0) {
        return false;
    }
    bool background = s->layers >= 2 && ambience_rng_float(&p->rng) < s->layer_balance;
    double speed = s->rise_speed * (1 + (ambience_rng_float(&p->rng) * 2 - 1) * s->speed_jitter);
    if (speed < s->rise_speed * 0.35) {
        speed = s->rise_speed * 0.35;
    }
    if (background) {
        speed *= 0.72;
    }
    double wind = (s->wind + p->wind_shift) * 0.045;
    wind += (ambience_rng_float(&p->rng) * 2 - 1) * s->wind_jitter * 0.045;
    if (cluster) {
        wind += (ambience_rng_float(&p->rng) * 2 - 1) * 0.018;
    }
    double hue = musl_fmod(s->hue + (ambience_rng_float(&p->rng) * 2 - 1) * s->hue_spread + 360, 360);
    double light = s->lightness_min + ambience_rng_float(&p->rng) * (s->lightness_max - s->lightness_min);
    if (background) {
        light *= 0.82;
    }
    struct ambience_rgba body = ambience_hsl_to_rgb(hue, ambience_clamp01(s->saturation), ambience_clamp01(light));
    double size = s->size * (0.85 + ambience_rng_float(&p->rng) * 0.3);
    if (background) {
        size *= 0.78;
    }
    double row = (double)(p->h - 1) + ambience_rng_float(&p->rng) * 2;
    double col = ambience_rng_float(&p->rng) * (double)p->w;
    double phase = ambience_rng_float(&p->rng) * 2 * AMBIENCE_PI;
    double sway = 0.55 + ambience_rng_float(&p->rng) * 0.9;
    AMBIENCE_RESERVE(p->a, p->lanterns, p->lanterns_cap, p->lanterns_len + 1);
    p->lanterns[p->lanterns_len++] = (struct pl_lantern){
        .row = row,
        .col = col,
        .v_row = -speed,
        .v_col = wind,
        .color = body,
        .phase = phase,
        .sway = sway,
        .size = size,
        .background = background,
    };
    return true;
}

// Queues a cluster of release_min to release_max lanterns to launch over the release window. A
// pulse off the schedule (not the intro's) moves the next scheduled one back.
static int pl_start_release(struct paper_lanterns *p, bool on_schedule) {
    const struct pl_settings *s = &p->settings;
    int span = s->release_max - s->release_min + 1;
    int count = s->release_min;
    if (span > 1) {
        count += ambience_rng_intn(&p->rng, span);
    }
    p->release_queue += count;
    p->release_window_ticks = ambience_imax(p->release_window_ticks, s->release_window);
    if (!on_schedule) {
        p->next_release_in = pl_jitter_ticks(p, s->release_gap, 0.25);
    }
    return count;
}

static void pl_start_wind_drift(struct paper_lanterns *p, const char *reason) {
    const struct pl_settings *s = &p->settings;
    double sign = ambience_rng_intn(&p->rng, 2) == 0 ? -1.0 : 1.0;
    p->wind_shift = sign * s->wind_drift_strength * (0.55 + ambience_rng_float(&p->rng) * 0.9);
    p->wind_drift_ticks = pl_jitter_ticks(p, s->wind_drift_dur, 0.25);
    ambience_log_add(&p->log, p->tick, STR("wind-drift"), "%s (dur=%d, bias=%+.2f)", reason, p->wind_drift_ticks,
                     p->wind_shift);
}

// Starts the highest lantern fading out; false when there is none.
static bool pl_fade_highest(struct paper_lanterns *p) {
    if (p->lanterns_len == 0) {
        return false;
    }
    size_t idx = 0;
    for (size_t i = 1; i < p->lanterns_len; i++) {
        if (p->lanterns[i].row < p->lanterns[idx].row) {
            idx = i;
        }
    }
    p->lanterns[idx].fade_total = p->settings.fade_dur;
    p->lanterns[idx].fade_ticks = p->settings.fade_dur;
    return true;
}

static void pl_quiet_gap(struct paper_lanterns *p) {
    p->quiet_gap_ticks = pl_jitter_ticks(p, p->settings.quiet_gap_dur, 0.25);
    p->release_queue = 0;
    p->release_window_ticks = 0;
}

static void pl_start_intro(struct paper_lanterns *p) {
    p->ended = false;
    p->ending_ticks = 0;
    p->ending_total = 0;
    p->intro_total = p->settings.intro_dur;
    p->intro_ticks = p->intro_total;
    p->intro_first_launched = false;
    p->intro_cluster_launched = false;
    p->quiet_gap_ticks = 0;
    p->release_queue = 0;
    p->release_window_ticks = 0;
    p->lanterns_len = 0;
    ambience_log_add(&p->log, p->tick, STR("intro"), "first=%d cluster=%d", p->settings.intro_first_delay,
                     p->settings.intro_cluster_delay);
}

static void pl_start_ending(struct paper_lanterns *p) {
    p->intro_ticks = 0;
    p->intro_total = 0;
    p->intro_first_launched = false;
    p->intro_cluster_launched = false;
    p->ended = false;
    p->ending_total = p->settings.ending_stop + p->settings.ending_tail;
    if (p->ending_total <= 0) {
        p->ending_total = 1;
    }
    p->ending_ticks = p->ending_total;
    p->release_queue = 0;
    p->release_window_ticks = 0;
    ambience_log_add(&p->log, p->tick, STR("ending"), "stop=%d tail=%d", p->settings.ending_stop,
                     p->settings.ending_tail);
}

// The intro's first lantern and cluster on their delays, then the schedules; the ending's
// countdown, then a dark, empty sky.
static void pl_advance_lifecycle(struct paper_lanterns *p) {
    const struct pl_settings *s = &p->settings;
    if (p->intro_ticks > 0) {
        int elapsed = p->intro_total - p->intro_ticks;
        if (!p->intro_first_launched && elapsed >= s->intro_first_delay) {
            pl_spawn(p, true);
            p->intro_first_launched = true;
        }
        if (!p->intro_cluster_launched && elapsed >= s->intro_cluster_delay) {
            pl_start_release(p, true);
            p->intro_cluster_launched = true;
        }
        p->intro_ticks--;
        if (p->intro_ticks == 0) {
            p->next_lone_in = pl_jitter_ticks(p, s->lone_every, 0.2);
            p->next_release_in = pl_jitter_ticks(p, s->release_gap, 0.25);
        }
    }
    if (p->ending_ticks > 0) {
        p->ending_ticks--;
        if (p->ending_ticks == 0) {
            p->ended = true;
            p->release_queue = 0;
            p->release_window_ticks = 0;
            p->lanterns_len = 0;
        }
    }
}

// Whether lanterns launch on their own: not once ended, in the intro or a quiet gap, nor past the
// ending's stop.
static bool pl_auto_spawns(const struct paper_lanterns *p) {
    if (p->ended || p->intro_ticks > 0 || p->quiet_gap_ticks > 0) {
        return false;
    }
    if (p->ending_ticks <= 0) {
        return true;
    }
    return p->ending_total - p->ending_ticks < p->settings.ending_stop;
}

static void pl_roll_chances(struct paper_lanterns *p) {
    const struct pl_settings *s = &p->settings;
    if (p->ended) {
        return;
    }
    if (pl_auto_spawns(p) && s->emit_chance > 0 && ambience_rng_float(&p->rng) < s->emit_chance) {
        pl_spawn(p, false);
        ambience_log_add(&p->log, p->tick, STR("lantern-emit"), "chance launch");
    }
    if (pl_auto_spawns(p) && s->release_chance > 0 && ambience_rng_float(&p->rng) < s->release_chance) {
        int count = pl_start_release(p, false);
        ambience_log_add(&p->log, p->tick, STR("release-pulse"), "chance cluster (%d lanterns)", count);
    }
    if (p->wind_drift_ticks == 0 && s->wind_drift_chance > 0 && ambience_rng_float(&p->rng) < s->wind_drift_chance) {
        pl_start_wind_drift(p, "chance");
    }
    if (p->lanterns_len > 0 && s->fade_chance > 0 && ambience_rng_float(&p->rng) < s->fade_chance &&
        pl_fade_highest(p)) {
        ambience_log_add(&p->log, p->tick, STR("lantern-fade"), "chance fade");
    }
    if (p->quiet_gap_ticks == 0 && s->quiet_gap_chance > 0 && ambience_rng_float(&p->rng) < s->quiet_gap_chance) {
        pl_quiet_gap(p);
        ambience_log_add(&p->log, p->tick, STR("quiet-gap"), "chance quiet (%d ticks)", p->quiet_gap_ticks);
    }
}

static void pl_advance_schedules(struct paper_lanterns *p) {
    const struct pl_settings *s = &p->settings;
    p->next_lone_in--;
    if (p->next_lone_in <= 0) {
        pl_spawn(p, false);
        p->next_lone_in = pl_jitter_ticks(p, s->lone_every, 0.35);
    }
    p->next_release_in--;
    if (p->next_release_in <= 0) {
        pl_start_release(p, true);
        p->next_release_in = pl_jitter_ticks(p, s->release_gap, 0.28);
    }
}

// Launches the queued cluster evenly across what is left of its window.
static void pl_emit_queued(struct paper_lanterns *p) {
    if (p->release_queue <= 0) {
        p->release_queue = 0;
        p->release_window_ticks = 0;
        return;
    }
    if (p->ended || p->quiet_gap_ticks > 0) {
        return;
    }
    int window = ambience_imax(1, p->release_window_ticks);
    int per_tick = (int)ceil((double)p->release_queue / (double)window);
    for (int i = 0; i < per_tick && p->release_queue > 0; i++) {
        pl_spawn(p, true);
        p->release_queue--;
    }
    if (p->release_window_ticks > 0) {
        p->release_window_ticks--;
    }
}

// Each lantern rises, sways and drifts on the wind, wrapping sideways; it goes once its fade runs
// out or it has risen past the top.
static void pl_step_lanterns(struct paper_lanterns *p) {
    const struct pl_settings *s = &p->settings;
    double wind = (s->wind + p->wind_shift) * 0.002;
    double span = (double)(p->w + 4);
    size_t kept = 0;
    for (size_t i = 0; i < p->lanterns_len; i++) {
        struct pl_lantern l = p->lanterns[i];
        double sway = musl_sin(l.phase) * s->sway * l.sway * 0.025;
        l.v_col += wind;
        if (l.v_col > 0.16) {
            l.v_col = 0.16;
        } else if (l.v_col < -0.16) {
            l.v_col = -0.16;
        }
        l.row += l.v_row;
        l.col += l.v_col + sway;
        l.phase += 0.025 + 0.018 * l.sway;
        while (l.col < -2) {
            l.col += span;
        }
        while (l.col >= (double)(p->w + 2)) {
            l.col -= span;
        }
        if (l.fade_ticks > 0) {
            l.fade_ticks--;
        }
        if ((l.fade_total > 0 && l.fade_ticks <= 0) || l.row < -4) {
            continue;
        }
        p->lanterns[kept++] = l;
    }
    p->lanterns_len = kept;
}

// Lightens a cell to at least c, channel by channel.
static void pl_blend(struct paper_lanterns *p, int x, int y, struct ambience_rgba c) {
    if (x < 0 || y < 0 || x >= p->w || y >= p->h) {
        return;
    }
    struct ambience_pixel *px = ambience_cell(&p->grid, x, y);
    if (!px->filled) {
        *px = (struct ambience_pixel){.filled = true, .c = c};
        return;
    }
    px->c.r = c.r > px->c.r ? c.r : px->c.r;
    px->c.g = c.g > px->c.g ? c.g : px->c.g;
    px->c.b = c.b > px->c.b ? c.b : px->c.b;
    px->c.a = 255;
}

// c dimmed by f, held to [0, 1] (the Go's scaleRGBA).
static struct ambience_rgba pl_scale(struct ambience_rgba c, double f) {
    f = ambience_clamp01(f);
    return (struct ambience_rgba){
        .r = (uint8_t)((double)c.r * f),
        .g = (uint8_t)((double)c.g * f),
        .b = (uint8_t)((double)c.b * f),
        .a = 255,
    };
}

// How much a lantern at row shows: fading in the top band, and fading in below the frame.
static double pl_altitude_fade(const struct paper_lanterns *p, double row) {
    if (p->h <= 0) {
        return 0;
    }
    double top_band = fmax(1, (double)p->h * p->settings.fade_start);
    if (row <= top_band) {
        return ambience_clamp01(row / top_band);
    }
    if (row > (double)p->h) {
        return ambience_clamp01(1 - (row - (double)p->h) * 0.5);
    }
    return 1;
}

// A lantern: a faint glow round a body with a dimmer rim, and the flame (and below it an ember
// when the body is tall enough) at its heart.
static void pl_paint_lantern(struct paper_lanterns *p, const struct pl_lantern *l) {
    const struct pl_settings *s = &p->settings;
    int x = (int)round(l->col);
    int y = (int)round(l->row);
    double fade = pl_altitude_fade(p, l->row);
    if (l->fade_total > 0) {
        fade *= ambience_clamp01((double)l->fade_ticks / (double)ambience_imax(1, l->fade_total));
    }
    if (p->ending_ticks > 0 && p->ending_total > 0) {
        int elapsed = p->ending_total - p->ending_ticks;
        if (elapsed >= s->ending_stop) {
            int tail_elapsed = elapsed - s->ending_stop;
            int tail = ambience_imax(1, s->ending_tail);
            fade *= ambience_clamp01(1 - (double)tail_elapsed / (double)tail);
        }
    }
    if (l->background) {
        fade *= 0.72;
    }
    if (fade <= 0.03) {
        return;
    }
    int size = ambience_imax(1, (int)round(l->size));
    int body_w = ambience_imax(1, size + 1);
    int body_h = ambience_imax(2, size + 2);
    int left = x - body_w / 2;
    int top = y - body_h / 2;

    struct ambience_rgba glow = pl_scale(l->color, 0.18 * fade);
    for (int gy = top - 1; gy <= top + body_h; gy++) {
        for (int gx = left - 1; gx <= left + body_w; gx++) {
            if (gx >= left && gx < left + body_w && gy >= top && gy < top + body_h) {
                continue;
            }
            pl_blend(p, gx, gy, glow);
        }
    }

    struct ambience_rgba body = pl_scale(l->color, fade);
    struct ambience_rgba rim = pl_scale(l->color, 0.62 * fade);
    for (int gy = top; gy < top + body_h; gy++) {
        for (int gx = left; gx < left + body_w; gx++) {
            bool edge = gx == left || gx == left + body_w - 1 || gy == top || gy == top + body_h - 1;
            pl_blend(p, gx, gy, edge ? rim : body);
        }
    }

    double flame_pulse = 0.72 + 0.28 * musl_sin(l->phase * 2.7);
    struct ambience_rgba flame = ambience_hsl_to_rgb(32, 0.96, 0.78);
    pl_blend(p, x, top + body_h / 2, pl_scale(flame, fade * flame_pulse));
    if (body_h >= 4) {
        struct ambience_rgba ember = ambience_hsl_to_rgb(18, 0.95, 0.55);
        pl_blend(p, x, top + body_h / 2 + 1, pl_scale(ember, fade * 0.65));
    }
}

// Paints the sky afresh from the state, dark once ended (the Go paints after every step, trigger
// and restore).
static void pl_paint(struct paper_lanterns *p) {
    ambience_grid_clear(&p->grid);
    if (p->ended) {
        return;
    }
    for (size_t i = 0; i < p->lanterns_len; i++) {
        pl_paint_lantern(p, &p->lanterns[i]);
    }
}

static void pl_step(void *self) {
    struct paper_lanterns *p = self;
    p->tick++;
    if (p->quiet_gap_ticks > 0) {
        p->quiet_gap_ticks--;
    }
    if (p->wind_drift_ticks > 0) {
        p->wind_drift_ticks--;
        if (p->wind_drift_ticks == 0) {
            p->wind_shift = 0;
        }
    }
    pl_advance_lifecycle(p);
    pl_roll_chances(p);
    pl_emit_queued(p);
    if (pl_auto_spawns(p)) {
        pl_advance_schedules(p);
    }
    pl_step_lanterns(p);
    pl_paint(p);
}

static const struct ambience_grid *pl_frame(void *self) {
    struct paper_lanterns *p = self;
    return &p->grid;
}

static bool pl_trigger(void *self, str name) {
    struct paper_lanterns *p = self;
    if (str_eq(name, STR("intro"))) {
        pl_start_intro(p);
    } else if (str_eq(name, STR("ending"))) {
        pl_start_ending(p);
    } else if (str_eq(name, STR("lantern-emit"))) {
        if (pl_spawn(p, false)) {
            ambience_log_add(&p->log, p->tick, STR("lantern-emit"), "single lantern launched");
        } else {
            ambience_log_add(&p->log, p->tick, STR("lantern-emit"), "launch skipped at cap");
        }
    } else if (str_eq(name, STR("release-pulse"))) {
        p->quiet_gap_ticks = 0;
        int count = pl_start_release(p, false);
        ambience_log_add(&p->log, p->tick, STR("release-pulse"), "cluster queued (%d lanterns)", count);
    } else if (str_eq(name, STR("wind-drift"))) {
        pl_start_wind_drift(p, "triggered");
    } else if (str_eq(name, STR("lantern-fade"))) {
        if (pl_fade_highest(p)) {
            ambience_log_add(&p->log, p->tick, STR("lantern-fade"), "highest lantern dimming");
        } else {
            ambience_log_add(&p->log, p->tick, STR("lantern-fade"), "no lantern to fade");
        }
    } else if (str_eq(name, STR("quiet-gap"))) {
        pl_quiet_gap(p);
        ambience_log_add(&p->log, p->tick, STR("quiet-gap"), "release suppression (%d ticks)", p->quiet_gap_ticks);
    } else {
        return false;
    }
    pl_paint(p);
    return true;
}

static const void *pl_get_settings(void *self) {
    struct paper_lanterns *p = self;
    return &p->settings;
}

// The ending is terminal: once its tail runs out the sky holds dark until the next intro.
static enum ambience_lifecycle pl_lifecycle(void *self) {
    struct paper_lanterns *p = self;
    if (p->ended) {
        return ambience_lifecycle_ended;
    }
    if (p->ending_ticks > 0) {
        return ambience_lifecycle_ending;
    }
    if (p->intro_ticks > 0) {
        return ambience_lifecycle_intro;
    }
    return ambience_lifecycle_running;
}

// The bytes a lantern takes on the wire.
static constexpr size_t pl_lantern_wire_bytes = sizeof(double[7]) + 4 + sizeof(int32_t[2]);

// The Go's PaperLanternsState, generator and lanterns, as both the snapshot and the persisted
// state carry them.
static void pl_put(void *self, struct buf *out) {
    struct paper_lanterns *p = self;
    ambience_put_i64(out, p->tick);
    ambience_put_i32(out, p->intro_ticks);
    ambience_put_i32(out, p->intro_total);
    ambience_put_u8(out, p->intro_first_launched);
    ambience_put_u8(out, p->intro_cluster_launched);
    ambience_put_i32(out, p->ending_ticks);
    ambience_put_i32(out, p->ending_total);
    ambience_put_u8(out, p->ended);
    ambience_put_i32(out, p->quiet_gap_ticks);
    ambience_put_i32(out, p->wind_drift_ticks);
    ambience_put_f64(out, p->wind_shift);
    ambience_put_i32(out, p->release_queue);
    ambience_put_i32(out, p->release_window_ticks);
    ambience_put_i32(out, p->next_lone_in);
    ambience_put_i32(out, p->next_release_in);
    ambience_put_u8(out, pl_lifecycle(p));
    ambience_put_u64(out, p->rng.state);
    ambience_put_u32(out, (uint32_t)p->lanterns_len);
    for (size_t i = 0; i < p->lanterns_len; i++) {
        const struct pl_lantern *l = &p->lanterns[i];
        ambience_put_f64(out, l->row);
        ambience_put_f64(out, l->col);
        ambience_put_f64(out, l->v_row);
        ambience_put_f64(out, l->v_col);
        ambience_put_u8(out, l->color.r);
        ambience_put_u8(out, l->color.g);
        ambience_put_u8(out, l->color.b);
        ambience_put_f64(out, l->phase);
        ambience_put_f64(out, l->sway);
        ambience_put_f64(out, l->size);
        ambience_put_u8(out, l->background);
        ambience_put_i32(out, l->fade_ticks);
        ambience_put_i32(out, l->fade_total);
    }
}

// Reads what pl_put wrote, applying it only when all of it was there, and paints the sky. A
// schedule that has run out is set again from the generator before the generator is restored, as
// in the Go.
STATUS static enum status pl_restore(void *self, struct ambience_wire *in, struct error *err) {
    (void)err;
    struct paper_lanterns *p = self;
    struct paper_lanterns next = *p;
    next.tick = ambience_get_i64(in);
    next.intro_ticks = ambience_get_i32(in);
    next.intro_total = ambience_get_i32(in);
    next.intro_first_launched = ambience_get_u8(in) != 0;
    next.intro_cluster_launched = ambience_get_u8(in) != 0;
    next.ending_ticks = ambience_get_i32(in);
    next.ending_total = ambience_get_i32(in);
    next.ended = ambience_get_u8(in) != 0;
    next.quiet_gap_ticks = ambience_get_i32(in);
    next.wind_drift_ticks = ambience_get_i32(in);
    next.wind_shift = ambience_get_f64(in);
    next.release_queue = ambience_get_i32(in);
    next.release_window_ticks = ambience_get_i32(in);
    next.next_lone_in = ambience_get_i32(in);
    next.next_release_in = ambience_get_i32(in);
    (void)ambience_get_u8(in); // the lifecycle: derived
    uint64_t state = ambience_get_u64(in);
    size_t n = ambience_get_count(in, pl_lantern_wire_bytes);
    struct pl_lantern *lanterns = n == 0 ? nullptr : ALLOC(p->a, struct pl_lantern, n);
    for (size_t i = 0; i < n; i++) {
        struct pl_lantern *l = &lanterns[i];
        l->row = ambience_get_f64(in);
        l->col = ambience_get_f64(in);
        l->v_row = ambience_get_f64(in);
        l->v_col = ambience_get_f64(in);
        l->color.r = ambience_get_u8(in);
        l->color.g = ambience_get_u8(in);
        l->color.b = ambience_get_u8(in);
        l->color.a = 255;
        l->phase = ambience_get_f64(in);
        l->sway = ambience_get_f64(in);
        l->size = ambience_get_f64(in);
        l->background = ambience_get_u8(in) != 0;
        l->fade_ticks = ambience_get_i32(in);
        l->fade_total = ambience_get_i32(in);
    }
    if (in->bad) {
        if (lanterns != nullptr) {
            ALLOC_DROP(p->a, lanterns, n);
        }
        return status_ok; // the envelope's check says what was cut short
    }
    *p = next;
    if (p->next_lone_in <= 0) {
        p->next_lone_in = pl_jitter_ticks(p, p->settings.lone_every, 0.25);
    }
    if (p->next_release_in <= 0) {
        p->next_release_in = pl_jitter_ticks(p, p->settings.release_gap, 0.25);
    }
    if (state != 0) {
        ambience_rng_set_state(&p->rng, state);
    }
    pl_drop_lanterns(p);
    p->lanterns = lanterns;
    p->lanterns_len = p->lanterns_cap = n;
    pl_paint(p);
    return status_ok;
}

static void pl_entropy(void *self, int64_t delta) {
    struct paper_lanterns *p = self;
    ambience_rng_mix(&p->rng, delta);
}

static int64_t pl_tick(void *self) {
    struct paper_lanterns *p = self;
    return p->tick;
}

static struct ambience_log *pl_log(void *self) {
    struct paper_lanterns *p = self;
    return &p->log;
}

const struct ambience_effect_def ambience_paper_lanterns = {
    .name = AMBIENCE_S("paper-lanterns"),
    .ending_terminal = true,
    .bare_zero = true,
    .knobs = pl_knobs,
    .knob_count = sizeof pl_knobs / sizeof pl_knobs[0],
    .settings_size = sizeof(struct pl_settings),
    .size = sizeof(struct paper_lanterns),
    .settle = pl_settle,
    .init = pl_init,
    .drop = pl_drop,
    .resize = pl_resize,
    .step = pl_step,
    .frame = pl_frame,
    .trigger = pl_trigger,
    .settings = pl_get_settings,
    .configure = pl_configure,
    .snapshot = pl_put,
    .restore = pl_restore,
    .persist = pl_put,
    .restore_persisted = pl_restore,
    .entropy = pl_entropy,
    .tick = pl_tick,
    .lifecycle = pl_lifecycle,
    .log = pl_log,
};
