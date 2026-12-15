// What the effects' tests share (the Go's sim/gridcopy_test.go helpers): an effect made with some
// settings changed, stepped, its frame hashed as the Go program that printed the golden values
// hashed it, and its cells counted by colour.
#ifndef AMBIENCE_TEST_GRIDS_H
#define AMBIENCE_TEST_GRIDS_H

#include <test_harness.h>

#include <string.h>

#include "../src/ambience_internal.h"

struct grids_setting {
    const char *key;
    double value;
};

// An effect of w x h cells, seeded, made with settings changed from the defaults (count of them),
// as the Go's NewX(w, h, seed, cfg) makes one: an effect that draws from its generator as it starts
// (snow globe's first shake) draws with those settings. The defaults are zeros for an effect whose
// Go config is a struct (bare_zero), as a Go config with only some fields set has the rest at zero.
static inline struct ambience_effect *grids_effect(const struct ambience_effect_def *def, int w, int h, int64_t seed,
                                                   const struct grids_setting *set, size_t count) {
    alignas(max_align_t) unsigned char s[1024];
    if (def->settings_size > sizeof s) {
        fault("grids_effect: the settings don't fit the test's");
    }
    if (def->bare_zero) {
        memset(s, 0, def->settings_size);
    } else {
        ambience_settings_defaults(def->knobs, def->knob_count, s);
    }
    for (size_t i = 0; i < count; i++) {
        if (!ambience_settings_set(def->knobs, def->knob_count, s, str_from(set[i].key), set[i].value)) {
            fault("grids_effect: no such setting");
        }
    }
    return ambience_effect_new(alloc_heap(), def, w, h, seed, s);
}

static inline void grids_steps(struct ambience_effect *e, int n) {
    for (int i = 0; i < n; i++) {
        e->def->step(e->self);
    }
}

// FNV-1a over every cell's RGBA.
static inline uint64_t grids_hash(const struct ambience_grid *g) {
    uint64_t h = 14695981039346656037U;
    for (int y = 0; y < g->h; y++) {
        for (int x = 0; x < g->w; x++) {
            const struct ambience_pixel *p = ambience_cell(g, x, y);
            const uint8_t b[4] = {p->c.r, p->c.g, p->c.b, p->c.a};
            for (int i = 0; i < 4; i++) {
                h ^= b[i];
                h *= 1099511628211U;
            }
        }
    }
    return h;
}

static inline int grids_brightness(const struct ambience_pixel *p) {
    return p->filled ? ((int)p->c.r + (int)p->c.g + (int)p->c.b) / 3 : 0;
}

// Cells in [x0, x1) x [y0, y1) for which pred holds.
static inline int grids_count(const struct ambience_grid *g, int x0, int y0, int x1, int y1,
                              bool (*pred)(const struct ambience_pixel *)) {
    int n = 0;
    for (int y = ambience_imax(0, y0); y < ambience_imin(g->h, y1); y++) {
        for (int x = ambience_imax(0, x0); x < ambience_imin(g->w, x1); x++) {
            n += pred(ambience_cell(g, x, y)) ? 1 : 0;
        }
    }
    return n;
}

static inline bool grids_filled(const struct ambience_pixel *p) {
    return p->filled;
}

static inline bool grids_very_dark(const struct ambience_pixel *p) {
    return p->filled && grids_brightness(p) < 32;
}

// A case the Go painted: the effect made with settings changed, up to two events fired before
// given steps, stepped, and its frame's hash.
struct grids_case {
    uint64_t hash;
    int64_t seed;
    const struct grids_setting *set;
    size_t set_count;
    const char *event, *event2;
    int w, h, steps, event_at, event2_at;
};

// The case's frame hash in the C port.
static inline uint64_t grids_case_hash(const struct ambience_effect_def *def, const struct grids_case *c) {
    struct ambience_effect *e = grids_effect(def, c->w, c->h, c->seed, c->set, c->set_count);
    for (int t = 0; t < c->steps; t++) {
        if (c->event != nullptr && t == c->event_at && !def->trigger(e->self, str_from(c->event))) {
            fault("grids_case_hash: no such event");
        }
        if (c->event2 != nullptr && t == c->event2_at && !def->trigger(e->self, str_from(c->event2))) {
            fault("grids_case_hash: no such event");
        }
        def->step(e->self);
    }
    uint64_t h = grids_hash(def->frame(e->self));
    ambience_effect_drop(e);
    return h;
}

// The envelope's snapshot of a, restored into b, snapshots to the same bytes.
static inline bool grids_snapshot_round_trip(struct ambience_effect *a, struct ambience_effect *b) {
    struct buf snap;
    buf_init(&snap, alloc_heap());
    ambience_effect_snapshot(a, &snap);
    struct error err;
    bool ok = ambience_effect_restore(b, buf_str(&snap), &err) == status_ok;
    struct buf again;
    buf_init(&again, alloc_heap());
    ambience_effect_snapshot(b, &again);
    ok = ok && again.len == snap.len && memcmp(again.ptr, snap.ptr, snap.len) == 0;
    buf_drop(&again);
    buf_drop(&snap);
    return ok;
}

// The same for the restart-safe state.
static inline bool grids_persisted_round_trip(struct ambience_effect *a, struct ambience_effect *b) {
    struct buf saved;
    buf_init(&saved, alloc_heap());
    ambience_effect_persist(a, &saved);
    struct error err;
    bool ok = ambience_effect_restore_persisted(b, buf_str(&saved), &err) == status_ok;
    struct buf again;
    buf_init(&again, alloc_heap());
    ambience_effect_persist(b, &again);
    ok = ok && again.len == saved.len && memcmp(again.ptr, saved.ptr, saved.len) == 0;
    buf_drop(&again);
    buf_drop(&saved);
    return ok;
}

#endif
