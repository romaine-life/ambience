// Fireflies (the Go's sim/fireflies_test.go): defaults, a step painting the grid, a burst restored
// from a snapshot with its fireflies, a new drift scaling their motion, a persisted state that
// waits for a step to paint, and frames that hash to what the Go painted.
#include "grids.h"

static const struct ambience_effect_def *fireflies(void) {
    return &ambience_fireflies;
}

// The head of src/fireflies.c's struct fireflies, as far as the tests read it.
struct fly_view {
    double row, col, v_row, v_col;
    struct ambience_rgba color;
    double phase, blink_rate;
    bool background;
};

struct fireflies_view {
    struct allocator *a;
    int w, h;
    struct ambience_grid grid;
    struct fly_view *flies;
    size_t len, cap;
    struct ambience_rng rng;
};

static const struct fireflies_view *view(struct ambience_effect *e) {
    return e->self;
}

// What src/fireflies.c's settings start with: drift and wander, then the spawn cadence and cap.
struct fly_head {
    double drift, wander;
    int spawn, max;
    double hue, hue_sp, sat, lmin, lmax;
};

static const struct grids_setting quiet[] = {{"spawn", 1}, {"max", 4}, {"drift", 0.2}, {"wander", 0.2}};

TEST(schema) {
    EXPECT_STR_EQ(fireflies()->name, STR("fireflies"));
    EXPECT_EQ(fireflies()->knob_count, (size_t)19);
}

TEST(new_fireflies_applies_defaults) {
    alignas(max_align_t) unsigned char zero[256] = {0};
    CHECK(fireflies()->settings_size <= sizeof zero);
    struct ambience_effect *e = ambience_effect_new(alloc_heap(), fireflies(), 16, 12, 1, zero);
    const struct fly_head *s = fireflies()->settings(e->self);
    CHECK(s->drift > 0);
    CHECK(s->spawn > 0);
    CHECK(s->max > 0);
    CHECK(s->lmin > 0 && s->lmax > 0);
    EXPECT_EQ(s->hue, 72.0);
    ambience_effect_drop(e);
}

TEST(step_paints_grid) {
    struct ambience_effect *e = grids_effect(fireflies(), 20, 10, 1, quiet, 4);
    grids_steps(e, 8);
    const struct ambience_grid *g = fireflies()->frame(e->self);
    CHECK(grids_count(g, 0, 0, g->w, g->h, grids_filled) > 0);
    ambience_effect_drop(e);
}

TEST(trigger_event_and_restore_round_trip) {
    static const struct grids_setting set[] = {{"spawn", 1}, {"max", 6}, {"drift", 0.22}, {"wander", 0.3}};
    struct ambience_effect *f = grids_effect(fireflies(), 24, 16, 42, set, 4);
    grids_steps(f, 6);
    CHECK(fireflies()->trigger(f->self, STR("blink-burst")));
    CHECK(!fireflies()->trigger(f->self, STR("ending")));

    struct ambience_effect *restored = grids_effect(fireflies(), 24, 16, 9, nullptr, 0);
    CHECK(grids_snapshot_round_trip(f, restored));
    EXPECT_EQ(fireflies()->tick(restored->self), fireflies()->tick(f->self));
    EXPECT_EQ(view(restored)->len, view(f)->len);
    CHECK(view(restored)->len > 0);
    // The restored one paints at once, with the burst; f painted before it, so they meet a step on.
    grids_steps(f, 40);
    grids_steps(restored, 40);
    CHECK(ambience_grid_equal(fireflies()->frame(f->self), fireflies()->frame(restored->self)));
    ambience_effect_drop(f);
    ambience_effect_drop(restored);
}

TEST(a_new_drift_scales_their_motion) {
    struct ambience_effect *e = grids_effect(fireflies(), 40, 20, 3, quiet, 4);
    grids_steps(e, 10);
    CHECK(view(e)->len > 0);
    double before = view(e)->flies[0].v_col;
    alignas(max_align_t) unsigned char s[256];
    memcpy(s, fireflies()->settings(e->self), fireflies()->settings_size);
    CHECK(ambience_settings_set(fireflies()->knobs, fireflies()->knob_count, s, STR("drift"), 0.4));
    ambience_effect_configure(e, s);
    EXPECT_EQ(view(e)->flies[0].v_col, before * (0.4 / 0.2));
    ambience_effect_drop(e);
}

TEST(a_persisted_state_paints_on_the_next_step) {
    struct ambience_effect *a = grids_effect(fireflies(), 30, 20, 5, quiet, 4);
    grids_steps(a, 12);
    struct ambience_effect *b = grids_effect(fireflies(), 30, 20, 6, nullptr, 0);
    CHECK(grids_persisted_round_trip(a, b));
    const struct ambience_grid *g = fireflies()->frame(b->self);
    EXPECT_EQ(grids_count(g, 0, 0, g->w, g->h, grids_filled), 0);
    grids_steps(a, 1);
    grids_steps(b, 1);
    CHECK(ambience_grid_equal(fireflies()->frame(a->self), fireflies()->frame(b->self)));
    ambience_effect_drop(a);
    ambience_effect_drop(b);
}

TEST(a_resize_keeps_the_focus_inside) {
    struct ambience_effect *e = grids_effect(fireflies(), 200, 100, 8, nullptr, 0);
    CHECK(fireflies()->trigger(e->self, STR("cluster-shift")));
    ambience_effect_resize(e, 10, 6);
    grids_steps(e, 30);
    const struct ambience_grid *g = fireflies()->frame(e->self);
    EXPECT_EQ(g->w, 10);
    EXPECT_EQ(g->h, 6);
    ambience_effect_drop(e);
}

TEST(frames_hash_to_what_the_go_painted) {
    static const struct grids_setting chance[] = {{"blink_burst_p", 0.01}, {"cluster_shift_p", 0.01}, {"calm_p", 0.01}};
    static const struct grids_setting shaped[] = {{"lmin", 0.9}, {"lmax", 0.3}, {"layers", 1},
                                                  {"hue", 0},    {"spawn", 1},  {"max", 120}};
    static const struct grids_setting fast[] = {{"drift", 0.6}, {"wander", 1}, {"max", 120}, {"spawn", 1}};
    static const struct grids_case cases[] = {
        {0xf37d9a19d1c6ebe8U, 1, nullptr, 0, nullptr, nullptr, 160, 80, 20, 0, 0},
        {0xca87baf4ccd1d939U, 1, nullptr, 0, "blink-burst", "calm", 320, 180, 277, 250, 270},
        {0x6e633fd92ca33511U, 42, chance, 3, "cluster-shift", nullptr, 384, 216, 5000, 4980, 0},
        {0x4eb463977c7c4057U, 7, shaped, 6, "cluster-shift", "blink-burst", 97, 55, 3000, 2950, 2990},
        {0xe636007e8f1426c0U, 3, fast, 4, "calm", nullptr, 1920, 1080, 600, 580, 0},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        EXPECT_EQ(grids_case_hash(fireflies(), &cases[i]), cases[i].hash);
    }
}
