// Windmill (the Go's sim/windmill_test.go): its knobs, a gust and a lull restored from a snapshot, a
// gust's gain ending with it, an ending coasting the blades, and frames that hash to what the Go
// painted.
#include "grids.h"

static const struct ambience_effect_def *windmill(void) {
    return &ambience_windmill;
}

// The slots of src/windmill.c's enums.
enum { ending = 1, gust = 2, lull = 3, gust_gain = 0 };

static int32_t timer(struct ambience_effect *e, int slot) {
    return ((const struct ambience_proc *)e->self)->timers[slot];
}

TEST(schema) {
    EXPECT_STR_EQ(windmill()->name, STR("windmill"));
    CHECK(windmill()->knob_count > 0);
}

TEST(snapshot_restore) {
    struct ambience_effect *p = grids_effect(windmill(), 160, 80, 44, nullptr, 0);
    CHECK(windmill()->trigger(p->self, STR("gust")));
    CHECK(windmill()->trigger(p->self, STR("lull")));
    windmill()->step(p->self);
    CHECK(timer(p, gust) > 0);
    CHECK(timer(p, lull) > 0);
    CHECK(ambience_proc_value(p->self, gust_gain, 0) > 1);

    struct ambience_effect *restored = grids_effect(windmill(), 160, 80, 7, nullptr, 0);
    CHECK(grids_snapshot_round_trip(p, restored));
    EXPECT_EQ(timer(restored, gust), timer(p, gust));
    EXPECT_EQ(timer(restored, lull), timer(p, lull));
    EXPECT_EQ(ambience_proc_value(restored->self, gust_gain, 0), ambience_proc_value(p->self, gust_gain, 0));
    CHECK(ambience_grid_equal(windmill()->frame(p->self), windmill()->frame(restored->self)));
    ambience_effect_drop(p);
    ambience_effect_drop(restored);
}

TEST(a_gusts_gain_ends_with_it) {
    struct ambience_effect *e = grids_effect(windmill(), 64, 36, 4, nullptr, 0);
    CHECK(windmill()->trigger(e->self, STR("gust")));
    grids_steps(e, timer(e, gust));
    EXPECT_EQ(ambience_proc_value(e->self, gust_gain, 0), 1.0);
    ambience_effect_drop(e);
}

TEST(an_ending_coasts_the_blades) {
    struct ambience_effect *e = grids_effect(windmill(), 64, 36, 5, nullptr, 0);
    CHECK(windmill()->trigger(e->self, STR("gust")));
    CHECK(windmill()->trigger(e->self, STR("lull")));
    CHECK(windmill()->trigger(e->self, STR("ending")));
    EXPECT_EQ(timer(e, gust), 0);
    EXPECT_EQ(timer(e, lull), 0);
    EXPECT_EQ(timer(e, ending), 80); // 60 fade and 20 linger
    EXPECT_EQ(ambience_proc_value(e->self, gust_gain, 0), 1.0);
    EXPECT_EQ(windmill()->lifecycle(e->self), ambience_lifecycle_ending);
    CHECK(!windmill()->trigger(e->self, STR("tilt")));
    ambience_effect_drop(e);
}

TEST(frames_hash_to_what_the_go_painted) {
    static const struct grids_setting chance[] = {{"gust_p", 0.01}, {"lull_p", 0.01}, {"blade_width", 4}, {"blade_len", 22}};
    static const struct grids_setting shaped[] = {{"lmin", 0.9},       {"lmax", 0.3},     {"tower_height", 30},
                                                  {"tower_width", 10}, {"horizon", 0.86}, {"hue", 0}};
    static const struct grids_setting fast[] = {{"turn_speed", 0.25}, {"glow", 0.5}, {"blade_width", 0.5}};
    static const struct grids_case cases[] = {
        {0x36858e0acf9ad47aU, 1, nullptr, 0, nullptr, nullptr, 160, 80, 20, 0, 0},
        {0xf7e3b8d01b5a8006U, 1, nullptr, 0, "gust", "lull", 320, 180, 277, 250, 270},
        {0x69e3a7d9af90893cU, 42, chance, 4, "intro", nullptr, 384, 216, 5000, 4980, 0},
        {0x788bcf2b5d36fb65U, 7, shaped, 6, "gust", "ending", 97, 55, 3000, 2950, 2990},
        {0x15c550a9a5dcb9adU, 3, fast, 3, "gust", nullptr, 1920, 1080, 600, 580, 0},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        EXPECT_EQ(grids_case_hash(windmill(), &cases[i]), cases[i].hash);
    }
}
