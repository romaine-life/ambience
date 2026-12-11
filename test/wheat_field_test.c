// Wheat field (the Go's sim/wheat_field_test.go): its knobs, a gust restored from a snapshot, a
// gust's push ending with it, an ending damping the field, and frames that hash to what the Go
// painted.
#include "grids.h"

static const struct ambience_effect_def *wheat(void) {
    return &ambience_wheat_field;
}

// The slots of src/wheat_field.c's enums.
enum { ending = 1, gust = 2, calm = 3, gust_push = 0 };

static int32_t timer(struct ambience_effect *e, int slot) {
    return ((const struct ambience_proc *)e->self)->timers[slot];
}

TEST(schema) {
    EXPECT_STR_EQ(wheat()->name, STR("wheat-field"));
    CHECK(wheat()->knob_count > 0);
}

TEST(snapshot_restore) {
    struct ambience_effect *p = grids_effect(wheat(), 160, 80, 88, nullptr, 0);
    CHECK(wheat()->trigger(p->self, STR("gust")));
    wheat()->step(p->self);
    CHECK(timer(p, gust) > 0);
    CHECK(ambience_proc_value(p->self, gust_push, 0) != 0);

    struct ambience_effect *restored = grids_effect(wheat(), 160, 80, 7, nullptr, 0);
    CHECK(grids_snapshot_round_trip(p, restored));
    EXPECT_EQ(timer(restored, gust), timer(p, gust));
    EXPECT_EQ(ambience_proc_value(restored->self, gust_push, 0), ambience_proc_value(p->self, gust_push, 0));
    CHECK(ambience_grid_equal(wheat()->frame(p->self), wheat()->frame(restored->self)));
    ambience_effect_drop(p);
    ambience_effect_drop(restored);
}

TEST(a_gusts_push_ends_with_it) {
    struct ambience_effect *e = grids_effect(wheat(), 64, 36, 4, nullptr, 0);
    CHECK(wheat()->trigger(e->self, STR("gust")));
    grids_steps(e, timer(e, gust));
    EXPECT_EQ(ambience_proc_value(e->self, gust_push, 1), 0.0);
    ambience_effect_drop(e);
}

TEST(an_ending_damps_the_field) {
    struct ambience_effect *e = grids_effect(wheat(), 64, 36, 5, nullptr, 0);
    CHECK(wheat()->trigger(e->self, STR("gust")));
    CHECK(wheat()->trigger(e->self, STR("calm")));
    CHECK(wheat()->trigger(e->self, STR("ending")));
    EXPECT_EQ(timer(e, gust), 0);
    EXPECT_EQ(timer(e, calm), 0);
    EXPECT_EQ(timer(e, ending), 90); // 70 fade and 20 linger
    EXPECT_EQ(ambience_proc_value(e->self, gust_push, 1), 0.0);
    EXPECT_EQ(wheat()->lifecycle(e->self), ambience_lifecycle_ending);
    CHECK(!wheat()->trigger(e->self, STR("harvest")));
    ambience_effect_drop(e);
}

TEST(frames_hash_to_what_the_go_painted) {
    static const struct grids_setting chance[] = {{"gust_p", 0.01}, {"calm_p", 0.01}, {"layers", 4}, {"drift", -0.5}};
    static const struct grids_setting shaped[] = {{"lmin", 0.9}, {"lmax", 0.55}, {"density", 0.92}, {"stalk_h", 28}, {"layers", 1}, {"hue", 0}};
    static const struct grids_setting wild[] = {{"sway", 1.35}, {"wave_freq", 0.35}, {"field_top", 0.74}};
    static const struct grids_case cases[] = {
        {0x9de5ca6360cdaddfU, 1, nullptr, 0, nullptr, nullptr, 160, 80, 20, 0, 0},
        {0x0c9048bb5bc56ef6U, 1, nullptr, 0, "gust", "calm", 320, 180, 277, 250, 270},
        {0x53ee096482d87d91U, 42, chance, 4, "intro", nullptr, 384, 216, 5000, 4980, 0},
        {0x89c9409ec3b4b5d2U, 7, shaped, 6, "gust", "ending", 97, 55, 3000, 2950, 2990},
        {0x4b3060b7494048f3U, 3, wild, 3, "gust", nullptr, 1920, 1080, 600, 580, 0},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        EXPECT_EQ(grids_case_hash(wheat(), &cases[i]), cases[i].hash);
    }
}
