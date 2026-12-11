// Starfield (the Go's sim/starfield_test.go): its knobs, a shooting star restored from a snapshot, a
// persisted round trip mid-burst, an ending's residue, and frames that hash to what the Go painted.
#include "grids.h"

static const struct ambience_effect_def *starfield(void) {
    return &ambience_starfield;
}

// The slots of src/starfield.c's enums.
enum { intro = 0, ending = 1, shooting = 2, burst = 3, shooting_dir = 0 };

static int32_t timer(struct ambience_effect *e, int slot) {
    return ((const struct ambience_proc *)e->self)->timers[slot];
}

TEST(schema) {
    EXPECT_STR_EQ(starfield()->name, STR("starfield"));
    CHECK(starfield()->knob_count > 0);
}

TEST(snapshot_restore) {
    struct ambience_effect *p = grids_effect(starfield(), 160, 80, 12, nullptr, 0);
    CHECK(starfield()->trigger(p->self, STR("shooting-star")));
    starfield()->step(p->self);
    CHECK(timer(p, shooting) > 0);

    struct ambience_effect *restored = grids_effect(starfield(), 160, 80, 7, nullptr, 0);
    CHECK(grids_snapshot_round_trip(p, restored));
    EXPECT_EQ(timer(restored, shooting), timer(p, shooting));
    EXPECT_EQ(ambience_proc_value(restored->self, shooting_dir, 0), ambience_proc_value(p->self, shooting_dir, 0));
    CHECK(ambience_grid_equal(starfield()->frame(p->self), starfield()->frame(restored->self)));
    ambience_effect_drop(p);
    ambience_effect_drop(restored);
}

TEST(persisted_round_trip_mid_burst) {
    struct ambience_effect *p = grids_effect(starfield(), 96, 48, 5, nullptr, 0);
    CHECK(starfield()->trigger(p->self, STR("twinkle-burst")));
    grids_steps(p, 3);
    struct ambience_effect *restored = grids_effect(starfield(), 96, 48, 9, nullptr, 0);
    CHECK(grids_persisted_round_trip(p, restored));
    EXPECT_EQ(timer(restored, burst), timer(p, burst));
    grids_steps(p, 5);
    grids_steps(restored, 5);
    CHECK(ambience_grid_equal(starfield()->frame(p->self), starfield()->frame(restored->self)));
    ambience_effect_drop(p);
    ambience_effect_drop(restored);
}

// An intro stops an ending, an ending stops an intro, and either clears the accents; an unknown
// event is refused.
TEST(intro_and_ending_replace_each_other) {
    struct ambience_effect *e = grids_effect(starfield(), 64, 32, 3, nullptr, 0);
    CHECK(starfield()->trigger(e->self, STR("shooting-star")));
    CHECK(starfield()->trigger(e->self, STR("ending")));
    EXPECT_EQ(timer(e, shooting), 0);
    EXPECT_EQ(timer(e, ending), 76); // 60 fade and 16 linger
    EXPECT_EQ(starfield()->lifecycle(e->self), ambience_lifecycle_ending);
    CHECK(starfield()->trigger(e->self, STR("intro")));
    EXPECT_EQ(timer(e, ending), 0);
    EXPECT_EQ(timer(e, intro), 50);
    EXPECT_EQ(starfield()->lifecycle(e->self), ambience_lifecycle_intro);
    CHECK(!starfield()->trigger(e->self, STR("supernova")));
    ambience_effect_drop(e);
}

TEST(frames_hash_to_what_the_go_painted) {
    static const struct grids_setting chance[] = {
        {"shooting_star_p", 0.01}, {"twinkle_burst_p", 0.02}, {"layers", 4}, {"drift", -0.2}};
    static const struct grids_setting shaped[] = {{"lmin", 0.9}, {"lmax", 0.3}, {"size", 2.5}, {"hue_sp", 0}, {"ending_linger", 0}};
    static const struct grids_setting dense[] = {{"density", 0.6}, {"layers", 1}, {"hue", 250}};
    static const struct grids_case cases[] = {
        {0x5f890ce2f8cc357aU, 1, nullptr, 0, nullptr, nullptr, 160, 80, 20, 0, 0},
        {0xe508ce864f1091fbU, 1, nullptr, 0, "shooting-star", "twinkle-burst", 320, 180, 277, 260, 270},
        {0x57b66fde7238b444U, 42, chance, 4, "intro", nullptr, 384, 216, 5000, 4980, 0},
        {0x80964b90334ca843U, 7, shaped, 5, "ending", nullptr, 97, 55, 3000, 2950, 0},
        {0xd99e36eb5d491adaU, 3, dense, 3, "shooting-star", nullptr, 1920, 1080, 600, 590, 0},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        EXPECT_EQ(grids_case_hash(starfield(), &cases[i]), cases[i].hash);
    }
}
