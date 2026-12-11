// Underwater (the Go's sim/underwater_test.go): its knobs, a bubble burst and current shift restored
// from a snapshot, a calm ending a current shift, an ending stilling the water, and frames that hash
// to what the Go painted.
#include "grids.h"

static const struct ambience_effect_def *underwater(void) {
    return &ambience_underwater;
}

// The slots of src/underwater.c's enums.
enum { ending = 1, burst = 2, shift = 3, calm = 4, bubble_gain = 0, current_push = 1 };

static int32_t timer(struct ambience_effect *e, int slot) {
    return ((const struct ambience_proc *)e->self)->timers[slot];
}

TEST(schema) {
    EXPECT_STR_EQ(underwater()->name, STR("underwater"));
    CHECK(underwater()->knob_count > 0);
}

TEST(snapshot_restore) {
    struct ambience_effect *p = grids_effect(underwater(), 160, 80, 12, nullptr, 0);
    CHECK(underwater()->trigger(p->self, STR("bubble-burst")));
    CHECK(underwater()->trigger(p->self, STR("current-shift")));
    underwater()->step(p->self);
    CHECK(timer(p, burst) > 0);
    CHECK(timer(p, shift) > 0);
    CHECK(ambience_proc_value(p->self, bubble_gain, 0) > 1);
    CHECK(ambience_proc_value(p->self, current_push, 0) != 0);

    struct ambience_effect *restored = grids_effect(underwater(), 160, 80, 7, nullptr, 0);
    CHECK(grids_snapshot_round_trip(p, restored));
    EXPECT_EQ(timer(restored, burst), timer(p, burst));
    EXPECT_EQ(timer(restored, shift), timer(p, shift));
    EXPECT_EQ(ambience_proc_value(restored->self, bubble_gain, 0), ambience_proc_value(p->self, bubble_gain, 0));
    EXPECT_EQ(ambience_proc_value(restored->self, current_push, 0), ambience_proc_value(p->self, current_push, 0));
    CHECK(ambience_grid_equal(underwater()->frame(p->self), underwater()->frame(restored->self)));
    ambience_effect_drop(p);
    ambience_effect_drop(restored);
}

// A calm ends a current shift and its push; a burst's gain falls back to 1 when it ends.
TEST(a_calm_ends_a_current_shift) {
    struct ambience_effect *e = grids_effect(underwater(), 64, 36, 4, nullptr, 0);
    CHECK(underwater()->trigger(e->self, STR("current-shift")));
    CHECK(underwater()->trigger(e->self, STR("calm")));
    EXPECT_EQ(timer(e, shift), 0);
    CHECK(timer(e, calm) > 0);
    EXPECT_EQ(ambience_proc_value(e->self, current_push, 1), 0.0);
    CHECK(underwater()->trigger(e->self, STR("bubble-burst")));
    grids_steps(e, timer(e, burst));
    EXPECT_EQ(ambience_proc_value(e->self, bubble_gain, 0), 1.0);
    ambience_effect_drop(e);
}

TEST(an_ending_stills_the_water) {
    struct ambience_effect *e = grids_effect(underwater(), 64, 36, 5, nullptr, 0);
    CHECK(underwater()->trigger(e->self, STR("bubble-burst")));
    CHECK(underwater()->trigger(e->self, STR("calm")));
    CHECK(underwater()->trigger(e->self, STR("ending")));
    EXPECT_EQ(timer(e, burst), 0);
    EXPECT_EQ(timer(e, calm), 0);
    EXPECT_EQ(timer(e, ending), 92); // 70 fade and 22 linger
    EXPECT_EQ(underwater()->lifecycle(e->self), ambience_lifecycle_ending);
    CHECK(!underwater()->trigger(e->self, STR("kraken")));
    ambience_effect_drop(e);
}

TEST(frames_hash_to_what_the_go_painted) {
    static const struct grids_setting chance[] = {{"bubble_burst_p", 0.01}, {"current_shift_p", 0.01}, {"calm_p", 0.01}, {"drift", -0.5}};
    static const struct grids_setting shaped[] = {{"lmin", 0.9},  {"lmax", 0.3},  {"weed_count", 18}, {"weed_height", 30},
                                                  {"depth", 0.95}, {"hue", 0}};
    static const struct grids_setting lively[] = {{"caustics", 0.8}, {"density", 0.8}, {"sway", 1.4}};
    static const struct grids_case cases[] = {
        {0xc5190e3e0fb3a340U, 1, nullptr, 0, nullptr, nullptr, 160, 80, 20, 0, 0},
        {0x2379cef0fc3187d2U, 1, nullptr, 0, "bubble-burst", "current-shift", 320, 180, 277, 250, 260},
        {0x23fb15b9800c19ceU, 42, chance, 4, "intro", nullptr, 384, 216, 5000, 4980, 0},
        {0x0b8a051897ef7e01U, 7, shaped, 6, "calm", "ending", 97, 55, 3000, 2950, 2990},
        {0x71f950277e2c2842U, 3, lively, 3, "current-shift", nullptr, 1920, 1080, 600, 580, 0},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        EXPECT_EQ(grids_case_hash(underwater(), &cases[i]), cases[i].hash);
    }
}
