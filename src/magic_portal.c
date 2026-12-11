// Magic portal: a runic gate pulsing in the dark. A glowing core and ring breathe on a steady
// beat, runes stand round the rim, and embers fly off it; surges swell the gate, bursts throw
// embers, a rune shifts out of place, and quiet spells dim it. The intro resolves the runes and
// brings the pulse up, and the ending surges once and decays to a held dark gate (the Go's
// sim/magic_portal.go).
#include <string.h>

#include "ambience_internal.h"

// The most embers in the air.
enum : uint8_t { mp_max_embers = 160 };

struct mp_settings {
    int intro_event, intro_resolve, intro_full;
    int ending_event, ending_dur, final_surge_dur;
    double final_surge_int;
    int ember_tail;
    double ring_scale, ring_width;
    int rune_count, pulse_period;
    double pulse_amp, glow;
    int ember_rate;
    double hue, sat, light_min, light_max;
    int pulse_event, surge_event, burst_event, shift_event, quiet_event;
    double surge_p, burst_p, shift_p, quiet_p;
    int pulse_peak_dur, surge_dur;
    double surge_mult;
    int burst_embers, rune_shift_dur, quiet_dur;
    double quiet_mult;
    int ember_life;
};

#define MP_KNOB(store, field, key, ...) AMBIENCE_KNOB_AS(store, struct mp_settings, field, key, __VA_ARGS__)

static const struct ambience_knob mp_knobs[] = {
    MP_KNOB(int, intro_event, "intro_event", "intro", spawn, "introduction", int, 0, 1, 1, 0, "intro",
            "Preview the gate resolving from darkness into its steady pulse."),
    MP_KNOB(int, intro_resolve, "intro_resolve", "rune resolve", spawn, "introduction", int, 20, 220, 5, 70, "",
            "Ticks spent flickering the runes into a readable gate silhouette."),
    MP_KNOB(int, intro_full, "intro_full", "first pulse", spawn, "introduction", int, 60, 420, 10, 180, "",
            "Ticks until the first full-amplitude breathing pulse is allowed."),
    MP_KNOB(int, ending_event, "ending_event", "ending", end, "ending", int, 0, 1, 1, 0, "ending",
            "Run the outro: pulses decay, one surge cracks, then the gate goes dark."),
    MP_KNOB(int, ending_dur, "ending_dur", "outro decay", end, "ending", int, 30, 260, 5, 115, "",
            "Ticks spent fading the gate pulse toward darkness."),
    MP_KNOB(int, final_surge_dur, "final_surge_dur", "surge dur", end, "ending", int, 10, 120, 5, 42, "",
            "Duration of the final crackling surge at the start of the outro."),
    MP_KNOB(double, final_surge_int, "final_surge_int", "surge power", end, "ending", float, 0.6, 3, 0.05, 1.8, "",
            "Brightness multiplier for the outro's final surge."),
    MP_KNOB(int, ember_tail, "ember_tail", "ember tail", end, "ending", int, 0, 220, 5, 70, "",
            "Extra ticks for embers to fade before the terminal dark state is reached."),
    MP_KNOB(double, ring_scale, "ring_scale", "ring scale", lever, "silhouette", float, 0.65, 1.5, 0.05, 1, "",
            "Size of the portal ring/arch silhouette."),
    MP_KNOB(double, ring_width, "ring_width", "ring width", lever, "silhouette", float, 1, 6, 0.1, 2.4, "",
            "Thickness of the bright runic ring in pixels."),
    MP_KNOB(int, rune_count, "rune_count", "runes", lever, "silhouette", int, 6, 28, 1, 14, "",
            "Number of readable runic marks around the gate."),
    MP_KNOB(int, pulse_period, "pulse_period", "pulse period", lever, "pulse", int, 90, 420, 5, 210, "",
            "Ticks per breathing cycle. Higher values make the portal pulse more slowly."),
    MP_KNOB(double, pulse_amp, "pulse_amp", "pulse amp", lever, "pulse", float, 0.2, 1.3, 0.05, 0.72, "",
            "How strongly the central glow expands and contracts."),
    MP_KNOB(double, glow, "glow", "glow", lever, "pulse", float, 0.15, 1.3, 0.05, 0.74, "",
            "Baseline portal-core glow strength."),
    MP_KNOB(int, ember_rate, "ember_rate", "pulse embers", lever, "embers", int, 1, 18, 1, 3, "",
            "Approximate embers emitted from the ring at each automatic pulse peak."),
    MP_KNOB(double, hue, "hue", "hue", lever, "color", float, 0, 359, 1, 208, "",
            "Scene hue: blue for arcane, red for infernal, amber for ancient, low saturation for dormant."),
    MP_KNOB(double, sat, "sat", "saturation", lever, "color", float, 0, 1, 0.02, 0.72, "",
            "Portal color saturation. Lower values produce a dormant gray relic gate."),
    MP_KNOB(double, light_min, "lmin", "light min", lever, "color", float, 0.03, 0.35, 0.01, 0.12, "",
            "Minimum lightness for the gate silhouette and dark background."),
    MP_KNOB(double, light_max, "lmax", "light max", lever, "color", float, 0.35, 1, 0.01, 0.86, "",
            "Maximum lightness used by rune peaks, surges, and embers."),
    MP_KNOB(int, pulse_event, "pulse_event", "pulse", event, "", int, 0, 1, 1, 0, "pulse",
            "Fire one immediate brightness peak and a few embers."),
    MP_KNOB(int, surge_event, "surge_event", "power surge", event, "", int, 0, 1, 1, 0, "power-surge",
            "Fire a brighter, longer pulse with denser embers."),
    MP_KNOB(int, burst_event, "burst_event", "ember burst", event, "", int, 0, 1, 1, 0, "ember-burst",
            "Emit a compact ember cluster from the ring."),
    MP_KNOB(int, shift_event, "shift_event", "rune shift", event, "", int, 0, 1, 1, 0, "rune-shift",
            "Briefly shift one rune out of alignment."),
    MP_KNOB(int, quiet_event, "quiet_event", "quiet gate", event, "", int, 0, 1, 1, 0, "quiet-gate",
            "Dim the gate into a long suppressed breathing window."),
    MP_KNOB(double, surge_p, "surge_p", "surge chance", event, "chance", float, 0, 0.003, 0.0001, 0.0002, "",
            "Per-tick chance of a power surge while the gate is active."),
    MP_KNOB(double, burst_p, "burst_p", "burst chance", event, "chance", float, 0, 0.01, 0.0002, 0.001, "",
            "Per-tick chance of a small ember burst."),
    MP_KNOB(double, shift_p, "shift_p", "shift chance", event, "chance", float, 0, 0.01, 0.0002, 0.0008, "",
            "Per-tick chance that a rune shifts briefly."),
    MP_KNOB(double, quiet_p, "quiet_p", "quiet chance", event, "chance", float, 0, 0.003, 0.0001, 0.00015, "",
            "Per-tick chance of a long quiet-gate suppression window."),
    MP_KNOB(int, pulse_peak_dur, "pulse_peak_dur", "pulse peak", event_mod, "pulse", int, 8, 70, 2, 28, "",
            "Envelope duration for a manually fired pulse peak."),
    MP_KNOB(int, surge_dur, "surge_dur", "surge dur", event_mod, "surge", int, 20, 220, 5, 95, "",
            "Typical power-surge duration in ticks."),
    MP_KNOB(double, surge_mult, "surge_mult", "surge x", event_mod, "surge", float, 1, 3, 0.05, 1.65, "",
            "Brightness multiplier applied during a power surge."),
    MP_KNOB(int, burst_embers, "burst_embers", "burst count", event_mod, "embers", int, 2, 48, 1, 11, "",
            "Approximate ember count emitted by ember-burst and surge events."),
    MP_KNOB(int, rune_shift_dur, "rune_shift_dur", "shift dur", event_mod, "runes", int, 8, 140, 2, 55, "",
            "Ticks a shifted rune takes to settle back into the ring."),
    MP_KNOB(int, quiet_dur, "quiet_dur", "quiet dur", event_mod, "quiet", int, 40, 720, 10, 280, "",
            "Duration of quiet-gate suppression."),
    MP_KNOB(double, quiet_mult, "quiet_mult", "quiet x", event_mod, "quiet", float, 0.05, 0.9, 0.05, 0.32, "",
            "Brightness and event-probability multiplier while quiet-gate is active."),
    MP_KNOB(int, ember_life, "ember_life", "ember life", event_mod, "embers", int, 20, 220, 5, 95, "",
            "Typical ember lifetime before it fades out."),
};

// The Go's withDefaults: an unset group (the ending's, or the colour's) takes its defaults whole.
static void mp_settle(void *settings) {
    struct mp_settings *s = settings;
    if (s->intro_resolve <= 0) {
        s->intro_resolve = 70;
    }
    if (s->intro_full <= 0) {
        s->intro_full = 180;
    }
    if (s->ending_dur == 0 && s->final_surge_dur == 0 && s->final_surge_int == 0 && s->ember_tail == 0) {
        s->ending_dur = 115;
        s->final_surge_dur = 42;
        s->final_surge_int = 1.8;
        s->ember_tail = 70;
    } else {
        if (s->ending_dur <= 0) {
            s->ending_dur = 115;
        }
        if (s->final_surge_dur <= 0) {
            s->final_surge_dur = 42;
        }
        if (s->final_surge_int <= 0) {
            s->final_surge_int = 1.8;
        }
        s->ember_tail = ambience_imax(0, s->ember_tail);
    }
    s->ring_scale = s->ring_scale <= 0 ? 1 : fmin(s->ring_scale, 1.6);
    s->ring_width = s->ring_width <= 0 ? 2.4 : fmin(s->ring_width, 8);
    s->rune_count = s->rune_count <= 0 ? 14 : ambience_imin(s->rune_count, 32);
    s->pulse_period = s->pulse_period <= 0 ? 210 : ambience_imax(s->pulse_period, 60);
    s->pulse_amp = s->pulse_amp <= 0 ? 0.72 : fmin(s->pulse_amp, 1.4);
    s->glow = s->glow <= 0 ? 0.74 : fmin(s->glow, 1.4);
    s->ember_rate = s->ember_rate <= 0 ? 3 : ambience_imin(s->ember_rate, 24);
    if (s->hue == 0 && s->sat == 0 && s->light_min == 0 && s->light_max == 0) {
        s->hue = 208;
        s->sat = 0.72;
        s->light_min = 0.12;
        s->light_max = 0.86;
    } else {
        s->sat = ambience_clamp01(s->sat);
        if (s->light_min <= 0) {
            s->light_min = 0.12;
        }
        if (s->light_max <= 0) {
            s->light_max = 0.86;
        }
    }
    if (s->light_max < s->light_min) {
        double t = s->light_min;
        s->light_min = s->light_max;
        s->light_max = t;
    }
    s->surge_p = fmax(0, s->surge_p);
    s->burst_p = fmax(0, s->burst_p);
    s->shift_p = fmax(0, s->shift_p);
    s->quiet_p = fmax(0, s->quiet_p);
    if (s->pulse_peak_dur <= 0) {
        s->pulse_peak_dur = 28;
    }
    if (s->surge_dur <= 0) {
        s->surge_dur = 95;
    }
    if (s->surge_mult <= 0) {
        s->surge_mult = 1.65;
    }
    s->burst_embers = s->burst_embers <= 0 ? 11 : ambience_imin(s->burst_embers, 80);
    if (s->rune_shift_dur <= 0) {
        s->rune_shift_dur = 55;
    }
    if (s->quiet_dur <= 0) {
        s->quiet_dur = 280;
    }
    if (s->quiet_mult <= 0 || s->quiet_mult > 1) {
        s->quiet_mult = 0.32;
    }
    s->ember_life = s->ember_life <= 0 ? 95 : ambience_imin(s->ember_life, 360);
}

struct mp_ember {
    double x, y, vx, vy;
    int age, life;
    double hue_offset;
};

// Its counters and embers first: the tests read them.
struct magic_portal {
    int64_t tick;
    int intro_ticks, intro_total;
    int ending_ticks, ending_total;
    int final_surge_ticks, final_surge_total;
    int surge_ticks, surge_total;
    int pulse_ticks, pulse_total;
    int quiet_ticks;
    int rune_shift_ticks, rune_shift_total;
    int shifted_rune;
    int64_t last_pulse_beat;
    bool gate_dark;
    int ember_count;
    struct mp_ember embers[mp_max_embers];
    int w, h;
    struct ambience_grid grid;
    struct ambience_rng rng;
    struct mp_settings s;
    struct ambience_log log;
};

static void mp_init(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings) {
    struct magic_portal *m = self;
    m->w = w;
    m->h = h;
    ambience_grid_init(&m->grid, a, w, h);
    m->rng = ambience_rng_new(seed);
    memcpy(&m->s, settings, sizeof m->s);
    ambience_log_init(&m->log, a);
    m->shifted_rune = -1;
    m->last_pulse_beat = -1;
}

static void mp_drop(void *self) {
    struct magic_portal *m = self;
    ambience_grid_drop(&m->grid);
    ambience_log_drop(&m->log);
}

// A new size stretches the embers' places and speeds to it.
static void mp_resize(void *self, int w, int h) {
    struct magic_portal *m = self;
    if (w <= 0 || h <= 0 || (w == m->w && h == m->h)) {
        return;
    }
    double scale_x = (double)w / fmax(1, (double)m->w);
    double scale_y = (double)h / fmax(1, (double)m->h);
    m->w = w;
    m->h = h;
    ambience_grid_resize(&m->grid, w, h);
    for (int i = 0; i < m->ember_count; i++) {
        struct mp_ember *e = &m->embers[i];
        e->x *= scale_x;
        e->y *= scale_y;
        e->vx *= scale_x;
        e->vy *= scale_y;
    }
}

static void mp_configure(void *self, const void *settings) {
    struct magic_portal *m = self;
    memcpy(&m->s, settings, sizeof m->s);
    if (m->s.rune_count > 0 && m->shifted_rune >= m->s.rune_count) {
        m->shifted_rune = m->s.rune_count - 1;
    }
}

static const void *mp_get_settings(void *self) {
    struct magic_portal *m = self;
    return &m->s;
}

// The gate's centre and radii at a scale (the Go's portalGeometryLocked): sized to the shorter
// side, set a little below the middle, and kept inside the frame.
struct mp_geometry {
    double cx, cy, rx, ry;
};

static struct mp_geometry mp_geometry_of(const struct magic_portal *m, double scale) {
    double w = (double)m->w;
    double h = (double)m->h;
    double min_dim = fmin(w, h);
    double base = fmin(w * 0.22, h * 0.35);
    if (base < min_dim * 0.18) {
        base = min_dim * 0.18;
    }
    if (base < 3) {
        base = 3;
    }
    struct mp_geometry g = {
        .cx = (double)(m->w - 1) * 0.5,
        .cy = (double)(m->h - 1) * 0.53,
        .rx = base * m->s.ring_scale * scale,
        .ry = base * 1.2 * m->s.ring_scale * scale,
    };
    double bottom = g.cy + g.ry;
    if (bottom > h - 3) {
        g.cy -= bottom - (h - 3);
    }
    if (g.cy - g.ry < 2) {
        g.cy = g.ry + 2;
    }
    return g;
}

// Embers flung off the rim, faster for a stronger event; the oldest go past the most in the air.
static void mp_spawn_embers(struct magic_portal *m, int count, double speed_boost) {
    if (count <= 0 || m->w <= 0 || m->h <= 0) {
        return;
    }
    struct mp_geometry g = mp_geometry_of(m, 1);
    for (int i = 0; i < count; i++) {
        double angle = ambience_rng_float(&m->rng) * AMBIENCE_PI * 2;
        struct mp_ember e = {.x = g.cx + musl_cos(angle) * g.rx, .y = g.cy + musl_sin(angle) * g.ry};
        double speed = (0.18 + ambience_rng_float(&m->rng) * 0.34) * speed_boost;
        e.life = ambience_jitter_int(&m->rng, m->s.ember_life, 0.35);
        e.vx = musl_cos(angle) * speed + (ambience_rng_float(&m->rng) * 2 - 1) * 0.05;
        e.vy = musl_sin(angle) * speed + (ambience_rng_float(&m->rng) * 2 - 1) * 0.05;
        e.hue_offset = (ambience_rng_float(&m->rng) * 2 - 1) * 18;
        if (m->ember_count == mp_max_embers) {
            memmove(&m->embers[0], &m->embers[1], (mp_max_embers - 1) * sizeof m->embers[0]);
            m->ember_count--;
        }
        m->embers[m->ember_count++] = e;
    }
}

static void mp_start_pulse(struct magic_portal *m, const char *verb) {
    int dur = ambience_jitter_int(&m->rng, m->s.pulse_peak_dur, 0.18);
    m->pulse_ticks = dur;
    m->pulse_total = dur;
    int count = m->s.ember_rate;
    if (ambience_rng_float(&m->rng) < 0.35) {
        count++;
    }
    mp_spawn_embers(m, count, 1);
    ambience_log_add(&m->log, m->tick, STR("pulse"), "%s (embers=%d)", verb, count);
}

static void mp_start_power_surge(struct magic_portal *m, const char *verb) {
    int dur = ambience_jitter_int(&m->rng, m->s.surge_dur, 0.25);
    m->surge_ticks = dur;
    m->surge_total = dur;
    int pulse_dur = ambience_imax(m->s.pulse_peak_dur, dur / 2);
    m->pulse_ticks = pulse_dur;
    m->pulse_total = pulse_dur;
    int count = ambience_imax(m->s.burst_embers, m->s.ember_rate * 3);
    mp_spawn_embers(m, count, 1.55);
    ambience_log_add(&m->log, m->tick, STR("power-surge"), "%s (dur=%d, embers=%d)", verb, dur, count);
}

static void mp_start_ember_burst(struct magic_portal *m, const char *verb) {
    int count = ambience_jitter_int(&m->rng, m->s.burst_embers, 0.35);
    mp_spawn_embers(m, count, 1.25);
    ambience_log_add(&m->log, m->tick, STR("ember-burst"), "%s (embers=%d)", verb, count);
}

static void mp_start_rune_shift(struct magic_portal *m, const char *verb) {
    int dur = ambience_jitter_int(&m->rng, m->s.rune_shift_dur, 0.25);
    m->rune_shift_ticks = dur;
    m->rune_shift_total = dur;
    m->shifted_rune = m->s.rune_count > 0 ? ambience_rng_intn(&m->rng, m->s.rune_count) : -1;
    ambience_log_add(&m->log, m->tick, STR("rune-shift"), "%s (rune=%d, dur=%d)", verb, m->shifted_rune, dur);
}

static void mp_start_quiet(struct magic_portal *m, const char *verb) {
    int dur = ambience_jitter_int(&m->rng, m->s.quiet_dur, 0.25);
    m->quiet_ticks = dur;
    ambience_log_add(&m->log, m->tick, STR("quiet-gate"), "%s (dur=%d, x%.2f)", verb, dur, m->s.quiet_mult);
}

// The gate relit: runes resolving, the pulse coming up, the beat counted from now.
static void mp_start_intro(struct magic_portal *m) {
    int total = ambience_imax(1, ambience_imax(m->s.intro_resolve, m->s.intro_full));
    m->gate_dark = false;
    m->intro_ticks = total;
    m->intro_total = total;
    m->ending_ticks = m->ending_total = 0;
    m->final_surge_ticks = m->final_surge_total = 0;
    m->surge_ticks = m->surge_total = 0;
    m->quiet_ticks = 0;
    m->pulse_ticks = m->pulse_total = 0;
    m->ember_count = 0;
    m->last_pulse_beat = m->tick / ambience_imax(1, m->s.pulse_period);
}

// A last surge and a spray of embers, then the decay.
static void mp_start_ending(struct magic_portal *m) {
    m->gate_dark = false;
    m->intro_ticks = m->intro_total = 0;
    m->surge_ticks = m->surge_total = 0;
    m->quiet_ticks = 0;
    m->rune_shift_ticks = m->rune_shift_total = 0;
    m->shifted_rune = -1;
    int total = ambience_imax(1, m->s.ending_dur + ambience_imax(0, m->s.ember_tail));
    m->ending_ticks = total;
    m->ending_total = total;
    int dur = ambience_imax(1, m->s.final_surge_dur);
    m->final_surge_ticks = dur;
    m->final_surge_total = dur;
    mp_spawn_embers(m, ambience_imax(m->s.burst_embers * 2, m->s.ember_rate * 4), 1.8);
}

static void mp_finish_ending(struct magic_portal *m) {
    m->gate_dark = true;
    m->ending_total = 0;
    m->final_surge_ticks = m->final_surge_total = 0;
    m->surge_ticks = m->surge_total = 0;
    m->pulse_ticks = m->pulse_total = 0;
    m->quiet_ticks = 0;
    m->rune_shift_ticks = m->rune_shift_total = 0;
    m->shifted_rune = -1;
    m->ember_count = 0;
    ambience_log_add(&m->log, m->tick, STR("ending"), "complete (gateDark=true)");
}

static void mp_count_down(int *v) {
    if (*v > 0) {
        (*v)--;
    }
}

static void mp_count_down_all(struct magic_portal *m) {
    mp_count_down(&m->intro_ticks);
    mp_count_down(&m->ending_ticks);
    mp_count_down(&m->final_surge_ticks);
    mp_count_down(&m->surge_ticks);
    mp_count_down(&m->pulse_ticks);
    mp_count_down(&m->quiet_ticks);
    mp_count_down(&m->rune_shift_ticks);
    if (m->rune_shift_ticks == 0) {
        m->shifted_rune = -1;
    }
    if (m->pulse_ticks == 0) {
        m->pulse_total = 0;
    }
    if (m->surge_ticks == 0) {
        m->surge_total = 0;
    }
    if (m->final_surge_ticks == 0) {
        m->final_surge_total = 0;
    }
    if (m->intro_ticks == 0) {
        m->intro_total = 0;
    }
}

// Embers age, drift and speed up a little; each goes when its life runs out.
static void mp_step_embers(struct magic_portal *m) {
    int kept = 0;
    for (int i = 0; i < m->ember_count; i++) {
        struct mp_ember e = m->embers[i];
        e.age++;
        if (e.life <= 0 || e.age >= e.life) {
            continue;
        }
        e.x += e.vx;
        e.y += e.vy;
        e.vx *= 1.006;
        e.vy *= 1.006;
        m->embers[kept++] = e;
    }
    m->ember_count = kept;
}

static void mp_step(void *self) {
    struct magic_portal *m = self;
    m->tick++;
    mp_count_down_all(m);
    mp_step_embers(m);
    if (m->ending_ticks == 0 && m->ending_total > 0) {
        mp_finish_ending(m);
        return;
    }
    if (m->gate_dark || m->ending_ticks > 0 || m->intro_ticks > 0) {
        return;
    }
    int64_t period = ambience_imax(1, m->s.pulse_period);
    int64_t beat = m->tick / period;
    if (m->tick > 0 && m->tick % period == 0 && beat != m->last_pulse_beat) {
        m->last_pulse_beat = beat;
        mp_start_pulse(m, "steady");
    }
    double chance_mult = m->quiet_ticks > 0 ? m->s.quiet_mult : 1.0;
    const struct mp_settings *s = &m->s;
    if (m->surge_ticks <= 0 && s->surge_p > 0 && ambience_rng_float(&m->rng) < s->surge_p * chance_mult) {
        mp_start_power_surge(m, "started");
    }
    if (s->burst_p > 0 && ambience_rng_float(&m->rng) < s->burst_p * chance_mult) {
        mp_start_ember_burst(m, "started");
    }
    if (m->rune_shift_ticks <= 0 && s->shift_p > 0 && ambience_rng_float(&m->rng) < s->shift_p * chance_mult) {
        mp_start_rune_shift(m, "started");
    }
    if (m->quiet_ticks <= 0 && s->quiet_p > 0 && ambience_rng_float(&m->rng) < s->quiet_p) {
        mp_start_quiet(m, "started");
    }
}

// ---- painting (the Go paints at every GridCopy)

// A swell over an event's life: 0 at its ends, 1 at its middle.
static double mp_envelope(int total, int left) {
    if (total <= 0 || left <= 0) {
        return 0;
    }
    return musl_sin(AMBIENCE_PI * ambience_phase_progress(total, left));
}

// How much of the gate shows, and of its runes: both come up through the intro (the runes first)
// and decay through the ending.
static void mp_levels(const struct magic_portal *m, double *level, double *rune_level) {
    *level = 1;
    *rune_level = 1;
    if (m->intro_ticks > 0 && m->intro_total > 0) {
        int elapsed = m->intro_total - m->intro_ticks;
        *rune_level = ambience_clamp01((double)elapsed / fmax(1, (double)m->s.intro_resolve));
        double pulse_level = ambience_clamp01((double)elapsed / fmax(1, (double)m->s.intro_full));
        *level *= 0.08 + 0.92 * pulse_level;
    }
    if (m->ending_ticks > 0 && m->ending_total > 0) {
        int elapsed = m->ending_total - m->ending_ticks;
        double fade = 1 - ambience_clamp01((double)elapsed / fmax(1, (double)m->s.ending_dur));
        *level *= fade;
        *rune_level *= fade;
    }
    *level = ambience_clamp01(*level);
    *rune_level = ambience_clamp01(*rune_level);
}

static double mp_pulse_wave(const struct magic_portal *m) {
    double period = fmax(1, (double)m->s.pulse_period);
    double phase = musl_fmod((double)m->tick, period) / period;
    return 0.5 + 0.5 * musl_cos(phase * AMBIENCE_PI * 2);
}

// A near-black night, faintly tinted, a touch lighter round the gate's height while it is lit.
static void mp_paint_background(const struct magic_portal *m, struct ambience_canvas *cv) {
    double hue = musl_fmod(m->s.hue + 236, 360);
    double sat = ambience_clamp01(m->s.sat * 0.12);
    for (int y = 0; y < m->h; y++) {
        double t = (double)y / fmax(1, (double)(m->h - 1));
        double light = 0.012 + 0.024 * (1 - t);
        if (!m->gate_dark) {
            light += 0.012 * (1 - fabs(t - 0.55));
        }
        ambience_fill_rect(cv, 0, y, m->w, 1, ambience_hsl_to_rgb(hue, sat, ambience_clamp01(light)));
    }
}

static void mp_paint_core(const struct magic_portal *m, struct ambience_canvas *cv, struct mp_geometry g, double level,
                          double brightness) {
    const struct mp_settings *s = &m->s;
    double hue = musl_fmod(s->hue + 360, 360);
    double core_rx = fmax(1, g.rx * (0.62 + 0.16 * brightness));
    double core_ry = fmax(1, g.ry * (0.72 + 0.16 * brightness));
    double light = ambience_clamp01(s->light_min + (s->light_max - s->light_min) * (0.28 + 0.55 * brightness));
    struct ambience_rgba c = ambience_hsl_to_rgb(hue, ambience_clamp01(s->sat * 0.82), light);
    for (int y = 0; y < m->h; y++) {
        for (int x = 0; x < m->w; x++) {
            double dx = ((double)x - g.cx) / core_rx;
            double dy = ((double)y - g.cy) / core_ry;
            double d2 = dx * dx + dy * dy;
            if (d2 > 1.35) {
                continue;
            }
            double alpha = musl_exp(-d2 * 2.35) * s->glow * level * (0.42 + 0.65 * brightness);
            ambience_blend(cv, x, y, c, alpha);
        }
    }
}

// The ring: a bright band with a dim glow either side, and a faint threshold line below.
static void mp_paint_ring(const struct magic_portal *m, struct ambience_canvas *cv, struct mp_geometry g, double level,
                          double brightness) {
    const struct mp_settings *s = &m->s;
    double hue = musl_fmod(s->hue + 360, 360);
    double width = fmax(1, s->ring_width);
    double min_r = fmax(1, fmin(g.rx, g.ry));
    double outer_glow = width * 2.2;
    double light = ambience_clamp01(s->light_min + (s->light_max - s->light_min) * (0.42 + 0.48 * brightness));
    struct ambience_rgba band = ambience_hsl_to_rgb(hue, ambience_clamp01(s->sat), light);
    struct ambience_rgba haze = ambience_hsl_to_rgb(hue, ambience_clamp01(s->sat), light * 0.62);
    for (int y = 0; y < m->h; y++) {
        for (int x = 0; x < m->w; x++) {
            double dx = ((double)x - g.cx) / fmax(1, g.rx);
            double dy = ((double)y - g.cy) / fmax(1, g.ry);
            double band_px = fabs(sqrt(dx * dx + dy * dy) - 1) * min_r;
            if (band_px > outer_glow) {
                continue;
            }
            if (band_px <= width) {
                ambience_blend(cv, x, y, band, (1 - band_px / width) * level * (0.55 + 0.65 * brightness));
            } else {
                ambience_blend(cv, x, y, haze, (1 - (band_px - width) / (outer_glow - width)) * level * brightness * 0.22);
            }
        }
    }
    int base_y = (int)round(g.cy + g.ry * 0.92);
    struct ambience_rgba base = ambience_hsl_to_rgb(
        hue, ambience_clamp01(s->sat * 0.72), ambience_clamp01(s->light_min + (s->light_max - s->light_min) * 0.24 * level));
    int cx = (int)round(g.cx);
    for (int dx = (int)round(-g.rx * 0.8); dx <= (int)round(g.rx * 0.8); dx++) {
        ambience_paint_px_alpha(cv, cx + dx, base_y, base, 0.55 * level);
    }
}

// One rune's mark: a dash, a bar, a slash, or a dot with arms, by its place round the ring.
static void mp_paint_rune(struct ambience_canvas *cv, int i, int x, int y, int mark, struct ambience_rgba c, double alpha) {
    switch (i % 4) {
    case 0:
        for (int d = -mark; d <= mark; d++) {
            ambience_paint_px_alpha(cv, x + d, y, c, alpha);
        }
        break;
    case 1:
        for (int d = -mark; d <= mark; d++) {
            ambience_paint_px_alpha(cv, x, y + d, c, alpha);
        }
        break;
    case 2:
        for (int d = -mark; d <= mark; d++) {
            ambience_paint_px_alpha(cv, x + d, y + d, c, alpha);
        }
        break;
    default:
        ambience_paint_px_alpha(cv, x, y, c, alpha);
        ambience_paint_px_alpha(cv, x + 1, y, c, alpha * 0.75);
        ambience_paint_px_alpha(cv, x - 1, y, c, alpha * 0.75);
        break;
    }
}

// The runes round the rim; a shifting one stands out, brighter and a little turned.
static void mp_paint_runes(const struct magic_portal *m, struct ambience_canvas *cv, struct mp_geometry g, double level,
                           double brightness) {
    const struct mp_settings *s = &m->s;
    if (level <= 0 || s->rune_count <= 0) {
        return;
    }
    double hue = musl_fmod(s->hue + 360, 360);
    double shift_env = mp_envelope(m->rune_shift_total, m->rune_shift_ticks);
    int mark = (int)fmax(1, round(fmin(g.rx, g.ry) / 22));
    for (int i = 0; i < s->rune_count; i++) {
        double angle = ((double)i / (double)s->rune_count) * AMBIENCE_PI * 2;
        double out = 1.11;
        double alpha = level * (0.45 + 0.65 * brightness);
        bool shifting = i == m->shifted_rune && shift_env > 0;
        if (shifting) {
            out += 0.1 * shift_env;
            alpha *= 1.4;
            angle += 0.08 * shift_env;
        }
        int x = (int)round(g.cx + musl_cos(angle) * g.rx * out);
        int y = (int)round(g.cy + musl_sin(angle) * g.ry * out);
        double light = shifting ? ambience_clamp01(s->light_max)
                                : ambience_clamp01(s->light_min + (s->light_max - s->light_min) * (0.56 + 0.38 * brightness));
        mp_paint_rune(cv, i, x, y, mark, ambience_hsl_to_rgb(hue, ambience_clamp01(s->sat * 0.9), light), alpha);
    }
}

// Each ember a bright point with a fainter one trailing behind it.
static void mp_paint_embers(const struct magic_portal *m, struct ambience_canvas *cv, double level) {
    const struct mp_settings *s = &m->s;
    double base_hue = musl_fmod(s->hue + 24 + 360, 360);
    for (int i = 0; i < m->ember_count; i++) {
        const struct mp_ember *e = &m->embers[i];
        if (e->life <= 0) {
            continue;
        }
        double fade = ambience_clamp01(1 - (double)e->age / (double)e->life);
        if (fade <= 0) {
            continue;
        }
        double hue = musl_fmod(base_hue + e->hue_offset + 360, 360);
        double light = ambience_clamp01(s->light_min + (s->light_max - s->light_min) * (0.62 + 0.36 * fade));
        struct ambience_rgba c = ambience_hsl_to_rgb(hue, ambience_clamp01(s->sat * 0.85), light);
        ambience_paint_px_alpha(cv, (int)round(e->x), (int)round(e->y), c, fade * level);
        ambience_paint_px_alpha(cv, (int)round(e->x - e->vx * 1.8), (int)round(e->y - e->vy * 1.8), c, fade * level * 0.35);
    }
}

static const struct ambience_grid *mp_frame(void *self) {
    struct magic_portal *m = self;
    ambience_grid_clear(&m->grid);
    if (m->w <= 0 || m->h <= 0) {
        return &m->grid;
    }
    struct ambience_canvas cv = {.g = &m->grid, .w = m->w, .h = m->h, .tick = m->tick, .seed = m->rng.state};
    mp_paint_background(m, &cv);
    if (m->gate_dark) {
        return &m->grid;
    }
    double level;
    double rune_level;
    mp_levels(m, &level, &rune_level);
    if (level <= 0) {
        return &m->grid;
    }
    const struct mp_settings *s = &m->s;
    double wave = mp_pulse_wave(m);
    double pulse_env = mp_envelope(m->pulse_total, m->pulse_ticks);
    double surge_env = mp_envelope(m->surge_total, m->surge_ticks);
    double final_env = mp_envelope(m->final_surge_total, m->final_surge_ticks) * s->final_surge_int;
    if (m->quiet_ticks > 0) {
        level *= s->quiet_mult;
        wave *= s->quiet_mult;
        pulse_env *= s->quiet_mult;
    }
    double brightness = ambience_clamp01(0.24 + s->pulse_amp * 0.52 * wave + 0.28 * pulse_env +
                                         0.24 * s->surge_mult * surge_env + 0.24 * final_env);
    double scale = 1 + level * (0.035 * wave + 0.04 * surge_env + 0.045 * final_env);
    struct mp_geometry g = mp_geometry_of(m, scale);
    mp_paint_core(m, &cv, g, level, brightness);
    mp_paint_ring(m, &cv, g, level, brightness);
    mp_paint_runes(m, &cv, g, level * rune_level, brightness);
    mp_paint_embers(m, &cv, level);
    return &m->grid;
}

static bool mp_trigger(void *self, str name) {
    struct magic_portal *m = self;
    if (str_eq(name, STR("pulse"))) {
        mp_start_pulse(m, "triggered");
    } else if (str_eq(name, STR("power-surge"))) {
        mp_start_power_surge(m, "triggered");
    } else if (str_eq(name, STR("ember-burst"))) {
        mp_start_ember_burst(m, "triggered");
    } else if (str_eq(name, STR("rune-shift"))) {
        mp_start_rune_shift(m, "triggered");
    } else if (str_eq(name, STR("quiet-gate"))) {
        mp_start_quiet(m, "triggered");
    } else if (str_eq(name, STR("intro"))) {
        mp_start_intro(m);
        ambience_log_add(&m->log, m->tick, STR("intro"), "started (resolve=%d, full=%d)", m->s.intro_resolve,
                         m->s.intro_full);
    } else if (str_eq(name, STR("ending"))) {
        mp_start_ending(m);
        ambience_log_add(&m->log, m->tick, STR("ending"), "started (decay=%d, tail=%d)", m->s.ending_dur,
                         m->s.ember_tail);
    } else {
        return false;
    }
    return true;
}

static enum ambience_lifecycle mp_lifecycle(void *self) {
    struct magic_portal *m = self;
    if (m->intro_ticks > 0) {
        return ambience_lifecycle_intro;
    }
    if (m->ending_ticks > 0) {
        return ambience_lifecycle_ending;
    }
    if (m->gate_dark) {
        return ambience_lifecycle_ended;
    }
    return ambience_lifecycle_running;
}

// The bytes an ember takes on the wire.
static constexpr size_t mp_ember_wire_bytes = sizeof(double[5]) + sizeof(int32_t[2]);

// The Go's MagicPortalState, as both the snapshot and the persisted state carry it.
static void mp_put(void *self, struct buf *out) {
    struct magic_portal *m = self;
    ambience_put_i64(out, m->tick);
    ambience_put_i32(out, m->intro_ticks);
    ambience_put_i32(out, m->intro_total);
    ambience_put_i32(out, m->ending_ticks);
    ambience_put_i32(out, m->ending_total);
    ambience_put_i32(out, m->final_surge_ticks);
    ambience_put_i32(out, m->final_surge_total);
    ambience_put_i32(out, m->surge_ticks);
    ambience_put_i32(out, m->surge_total);
    ambience_put_i32(out, m->pulse_ticks);
    ambience_put_i32(out, m->pulse_total);
    ambience_put_i32(out, m->quiet_ticks);
    ambience_put_i32(out, m->rune_shift_ticks);
    ambience_put_i32(out, m->rune_shift_total);
    ambience_put_i32(out, m->shifted_rune);
    ambience_put_i64(out, m->last_pulse_beat);
    ambience_put_u8(out, m->gate_dark);
    ambience_put_u8(out, mp_lifecycle(m));
    ambience_put_u64(out, m->rng.state);
    ambience_put_u32(out, (uint32_t)m->ember_count);
    for (int i = 0; i < m->ember_count; i++) {
        const struct mp_ember *e = &m->embers[i];
        ambience_put_f64(out, e->x);
        ambience_put_f64(out, e->y);
        ambience_put_f64(out, e->vx);
        ambience_put_f64(out, e->vy);
        ambience_put_i32(out, e->age);
        ambience_put_i32(out, e->life);
        ambience_put_f64(out, e->hue_offset);
    }
}

// Reads what mp_put wrote, applying it only when all of it was there. Embers past the most in the
// air (more than the C or the Go ever keeps) drop out, the oldest first.
STATUS static enum status mp_restore(void *self, struct ambience_wire *in, struct error *err) {
    (void)err;
    struct magic_portal *m = self;
    struct magic_portal next = *m;
    next.tick = ambience_get_i64(in);
    next.intro_ticks = ambience_get_i32(in);
    next.intro_total = ambience_get_i32(in);
    next.ending_ticks = ambience_get_i32(in);
    next.ending_total = ambience_get_i32(in);
    next.final_surge_ticks = ambience_get_i32(in);
    next.final_surge_total = ambience_get_i32(in);
    next.surge_ticks = ambience_get_i32(in);
    next.surge_total = ambience_get_i32(in);
    next.pulse_ticks = ambience_get_i32(in);
    next.pulse_total = ambience_get_i32(in);
    next.quiet_ticks = ambience_get_i32(in);
    next.rune_shift_ticks = ambience_get_i32(in);
    next.rune_shift_total = ambience_get_i32(in);
    next.shifted_rune = ambience_get_i32(in);
    next.last_pulse_beat = ambience_get_i64(in);
    next.gate_dark = ambience_get_u8(in) != 0;
    (void)ambience_get_u8(in); // the lifecycle: derived
    uint64_t state = ambience_get_u64(in);
    size_t n = ambience_get_count(in, mp_ember_wire_bytes);
    next.ember_count = 0;
    for (size_t i = 0; i < n; i++) {
        struct mp_ember e;
        e.x = ambience_get_f64(in);
        e.y = ambience_get_f64(in);
        e.vx = ambience_get_f64(in);
        e.vy = ambience_get_f64(in);
        e.age = ambience_get_i32(in);
        e.life = ambience_get_i32(in);
        e.hue_offset = ambience_get_f64(in);
        if (i + mp_max_embers >= n) {
            next.embers[next.ember_count++] = e;
        }
    }
    if (in->bad) {
        return status_ok; // the envelope's check says what was cut short
    }
    if (state != 0) {
        ambience_rng_set_state(&next.rng, state);
    }
    *m = next;
    return status_ok;
}

static void mp_entropy(void *self, int64_t delta) {
    struct magic_portal *m = self;
    ambience_rng_mix(&m->rng, delta);
}

static int64_t mp_tick(void *self) {
    struct magic_portal *m = self;
    return m->tick;
}

static struct ambience_log *mp_log(void *self) {
    struct magic_portal *m = self;
    return &m->log;
}

const struct ambience_effect_def ambience_magic_portal = {
    .name = AMBIENCE_S("magic-portal"),
    .ending_terminal = true,
    .bare_zero = true,
    .knobs = mp_knobs,
    .knob_count = sizeof mp_knobs / sizeof mp_knobs[0],
    .settings_size = sizeof(struct mp_settings),
    .size = sizeof(struct magic_portal),
    .settle = mp_settle,
    .init = mp_init,
    .drop = mp_drop,
    .resize = mp_resize,
    .step = mp_step,
    .frame = mp_frame,
    .trigger = mp_trigger,
    .settings = mp_get_settings,
    .configure = mp_configure,
    .snapshot = mp_put,
    .restore = mp_restore,
    .persist = mp_put,
    .restore_persisted = mp_restore,
    .entropy = mp_entropy,
    .tick = mp_tick,
    .lifecycle = mp_lifecycle,
    .log = mp_log,
};
