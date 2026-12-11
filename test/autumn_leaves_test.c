// Autumn leaves (the Go's sim/autumn_leaves_test.go and its parts of sim/gridcopy_test.go): its
// knobs, a swirl restored from a snapshot, warm leaves over an earthy ground, an outro that isn't
// terminal, and frames that hash to what the Go painted.
#include "grids.h"

static const struct ambience_effect_def *autumn(void) {
    return &ambience_autumn_leaves;
}

TEST(schema) {
    EXPECT_STR_EQ(autumn()->name, STR("autumn-leaves"));
    CHECK(autumn()->knob_count > 0);
}

// The swirl's timer slot (src/autumn_leaves.c's enum).
static int32_t swirl_timer(struct ambience_effect *e) {
    return ((const struct ambience_proc *)e->self)->timers[4];
}

TEST(snapshot_restore) {
    struct ambience_effect *p = grids_effect(autumn(), 160, 80, 99, nullptr, 0);
    CHECK(autumn()->trigger(p->self, STR("swirl")));
    autumn()->step(p->self);
    EXPECT_EQ(autumn()->tick(p->self), 1);
    CHECK(swirl_timer(p) > 0);

    struct ambience_effect *restored = grids_effect(autumn(), 160, 80, 7, nullptr, 0);
    CHECK(grids_snapshot_round_trip(p, restored));
    EXPECT_EQ(swirl_timer(restored), swirl_timer(p));
    CHECK(ambience_grid_equal(autumn()->frame(p->self), autumn()->frame(restored->self)));
    ambience_effect_drop(p);
    ambience_effect_drop(restored);
}

static bool warm_leaf(const struct ambience_pixel *p) {
    return p->filled && p->c.r > p->c.g && p->c.g > p->c.b && p->c.r > 95;
}

static bool earthy(const struct ambience_pixel *p) {
    return p->filled && p->c.r > 35 && p->c.g > 25 && p->c.b < 45;
}

TEST(warm_leaves_over_earthy_ground) {
    struct ambience_effect *e = grids_effect(autumn(), 160, 80, 1, nullptr, 0);
    grids_steps(e, 20);
    const struct ambience_grid *g = autumn()->frame(e->self);
    EXPECT_GE(grids_count(g, 0, 0, g->w, g->h * 3 / 4, warm_leaf), 120);
    EXPECT_GE(grids_count(g, 0, g->h * 3 / 4, g->w, g->h, earthy), 1000);
    ambience_effect_drop(e);
}

TEST(the_outro_is_not_terminal) {
    struct ambience_effect *e = grids_effect(autumn(), 64, 36, 5, nullptr, 0);
    CHECK(autumn()->trigger(e->self, STR("intro")));
    EXPECT_EQ(autumn()->lifecycle(e->self), ambience_lifecycle_intro);
    CHECK(autumn()->trigger(e->self, STR("ending")));
    EXPECT_EQ(autumn()->lifecycle(e->self), ambience_lifecycle_ending);
    // The default fade of 60 and linger of 18.
    grids_steps(e, 77);
    EXPECT_EQ(autumn()->lifecycle(e->self), ambience_lifecycle_ending);
    grids_steps(e, 1);
    EXPECT_EQ(autumn()->lifecycle(e->self), ambience_lifecycle_running);
    ambience_effect_drop(e);
}

TEST(settle_swaps_light_and_keeps_defaults) {
    static const struct grids_setting set[] = {{"lmin", 0.9}, {"lmax", 0.3}, {"speed", 0}, {"layers", 0}};
    struct ambience_effect *e = grids_effect(autumn(), 16, 9, 1, set, sizeof set / sizeof set[0]);
    const void *s = autumn()->settings(e->self);
    double v = 0;
    CHECK(ambience_settings_get(autumn()->knobs, autumn()->knob_count, s, STR("lmin"), &v));
    EXPECT_EQ(v, 0.3);
    CHECK(ambience_settings_get(autumn()->knobs, autumn()->knob_count, s, STR("lmax"), &v));
    EXPECT_EQ(v, 0.9);
    CHECK(ambience_settings_get(autumn()->knobs, autumn()->knob_count, s, STR("speed"), &v));
    EXPECT_EQ(v, 0.44);
    CHECK(ambience_settings_get(autumn()->knobs, autumn()->knob_count, s, STR("layers"), &v));
    EXPECT_EQ(v, 2.0);
    ambience_effect_drop(e);
}

TEST(frames_hash_to_what_the_go_painted) {
    static const struct grids_setting chance[] = {{"gust_p", 0.01}, {"lull_p", 0.01}, {"swirl_p", 0.01}};
    static const struct grids_setting shaped[] = {
        {"layers", 3}, {"size", 2}, {"drift", -0.3}, {"lmin", 0.9}, {"lmax", 0.3}};
    static const struct grids_case cases[] = {
        {0x56af0eaeb5d64ab1U, 1, nullptr, 0, nullptr, nullptr, 160, 80, 20, 0, 0},
        {0xdf9a788f4e1ba997U, 1, nullptr, 0, "gust", "swirl", 320, 180, 277, 100, 150},
        {0x0471050d21eec404U, 42, chance, 3, "intro", nullptr, 384, 216, 5000, 0, 0},
        {0x46ccd31c680fc54eU, 7, shaped, 5, "ending", nullptr, 97, 55, 3000, 2900, 0},
        {0xdcfa21cf142189cbU, 3, nullptr, 0, "swirl", nullptr, 1920, 1080, 600, 560, 0},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        EXPECT_EQ(grids_case_hash(autumn(), &cases[i]), cases[i].hash);
    }
}
