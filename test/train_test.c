// Train (the Go's sim/train_test.go): its knobs, a pass and a quiet gap restored from a snapshot, an
// express cancelling a pass, an ending clearing the line, and frames that hash to what the Go painted.
#include "grids.h"

static const struct ambience_effect_def *train(void) {
    return &ambience_train;
}

// The slots of src/train.c's enums.
enum { intro = 0, ending = 1, pass = 2, express = 3, quiet = 4, pass_total = 0, pass_dir = 1, express_dir = 3 };

static int32_t timer(struct ambience_effect *e, int slot) {
    return ((const struct ambience_proc *)e->self)->timers[slot];
}

TEST(schema) {
    EXPECT_STR_EQ(train()->name, STR("train"));
    CHECK(train()->knob_count > 0);
}

TEST(snapshot_restore) {
    struct ambience_effect *t = grids_effect(train(), 160, 80, 41, nullptr, 0);
    CHECK(train()->trigger(t->self, STR("pass")));
    CHECK(train()->trigger(t->self, STR("quiet-gap")));
    train()->step(t->self);
    CHECK(timer(t, pass) > 0);
    CHECK(timer(t, quiet) > 0);
    CHECK(ambience_proc_value(t->self, pass_total, 0) > 0);
    double dir = ambience_proc_value(t->self, pass_dir, 0);
    CHECK(dir == 1 || dir == -1);

    struct ambience_effect *restored = grids_effect(train(), 160, 80, 9, nullptr, 0);
    CHECK(grids_snapshot_round_trip(t, restored));
    EXPECT_EQ(timer(restored, pass), timer(t, pass));
    EXPECT_EQ(timer(restored, quiet), timer(t, quiet));
    EXPECT_EQ(ambience_proc_value(restored->self, pass_dir, 0), dir);
    grids_steps(t, 40);
    grids_steps(restored, 40);
    CHECK(ambience_grid_equal(train()->frame(t->self), train()->frame(restored->self)));
    ambience_effect_drop(t);
    ambience_effect_drop(restored);
}

TEST(express_cancels_pass) {
    struct ambience_effect *t = grids_effect(train(), 160, 80, 17, nullptr, 0);
    CHECK(train()->trigger(t->self, STR("pass")));
    CHECK(train()->trigger(t->self, STR("express")));
    EXPECT_EQ(timer(t, pass), 0);
    CHECK(timer(t, express) > 0);
    EXPECT_EQ(ambience_proc_value(t->self, pass_dir, 0), 0.0);
    ambience_effect_drop(t);
}

// An ending clears the line: no train, no gap, and their values gone; an unknown event is refused.
TEST(an_ending_clears_the_line) {
    struct ambience_effect *t = grids_effect(train(), 96, 48, 2, nullptr, 0);
    CHECK(train()->trigger(t->self, STR("express")));
    CHECK(train()->trigger(t->self, STR("quiet-gap")));
    CHECK(train()->trigger(t->self, STR("ending")));
    EXPECT_EQ(timer(t, express), 0);
    EXPECT_EQ(timer(t, quiet), 0);
    EXPECT_EQ(timer(t, ending), 94); // 70 fade and 24 linger
    EXPECT_EQ(ambience_proc_value(t->self, express_dir, 0), 0.0);
    EXPECT_EQ(train()->lifecycle(t->self), ambience_lifecycle_ending);
    CHECK(!train()->trigger(t->self, STR("derail")));
    ambience_effect_drop(t);
}

TEST(frames_hash_to_what_the_go_painted) {
    static const struct grids_setting chance[] = {{"pass_p", 0.01}, {"express_p", 0.01}, {"quiet_p", 0.01}, {"smoke", 1}};
    static const struct grids_setting shaped[] = {{"cars", 8},        {"train_height", 10}, {"lmin", 0.9}, {"lmax", 0.3},
                                                  {"track_y", 0.55}, {"horizon", 0.8},     {"hue", 0}};
    static const struct grids_setting long_tail[] = {{"cue_lead", 0}, {"tail_linger", 60}, {"loco_len", 14}, {"car_len", 3}};
    static const struct grids_case cases[] = {
        {0x01cf47e4f552c2b5U, 1, nullptr, 0, "ending", nullptr, 160, 80, 20, 15, 0},
        {0xbc5f9a052545d7c8U, 1, nullptr, 0, "pass", nullptr, 320, 180, 277, 200, 0},
        {0x869716b12ef25b17U, 42, chance, 4, "express", nullptr, 384, 216, 5000, 4930, 0},
        {0x823a08a4e6a659c0U, 7, shaped, 7, "intro", "express", 97, 55, 3000, 2960, 2990},
        {0x4508e785f1fb10a5U, 3, long_tail, 4, "pass", nullptr, 1920, 1080, 600, 448, 0},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        EXPECT_EQ(grids_case_hash(train(), &cases[i]), cases[i].hash);
    }
}
