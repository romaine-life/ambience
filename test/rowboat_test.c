// Rowboat (the Go's sim/rowboat_test.go and its parts of sim/gridcopy_test.go): its knobs, a wake
// and drift restored from a snapshot, a brown boat on blue water, and frames that hash to what the
// Go painted.
#include "grids.h"

static const struct ambience_effect_def *rowboat(void) {
    return &ambience_rowboat;
}

TEST(schema) {
    EXPECT_STR_EQ(rowboat()->name, STR("rowboat"));
    CHECK(rowboat()->knob_count > 0);
}

// The slots of src/rowboat.c's enums.
static int32_t timer(struct ambience_effect *e, int slot) {
    return ((const struct ambience_proc *)e->self)->timers[slot];
}

enum { wake = 2, drift = 3, wake_gain = 0, drift_push = 1 };

TEST(snapshot_restore) {
    struct ambience_effect *p = grids_effect(rowboat(), 160, 80, 66, nullptr, 0);
    CHECK(rowboat()->trigger(p->self, STR("wake")));
    CHECK(rowboat()->trigger(p->self, STR("drift")));
    rowboat()->step(p->self);
    CHECK(timer(p, wake) > 0);
    CHECK(timer(p, drift) > 0);
    CHECK(ambience_proc_value(p->self, wake_gain, 0) > 1);
    CHECK(ambience_proc_value(p->self, drift_push, 0) != 0);

    struct ambience_effect *restored = grids_effect(rowboat(), 160, 80, 7, nullptr, 0);
    CHECK(grids_snapshot_round_trip(p, restored));
    EXPECT_EQ(timer(restored, wake), timer(p, wake));
    EXPECT_EQ(timer(restored, drift), timer(p, drift));
    EXPECT_EQ(ambience_proc_value(restored->self, wake_gain, 0), ambience_proc_value(p->self, wake_gain, 0));
    EXPECT_EQ(ambience_proc_value(restored->self, drift_push, 0), ambience_proc_value(p->self, drift_push, 0));
    CHECK(ambience_grid_equal(rowboat()->frame(p->self), rowboat()->frame(restored->self)));
    ambience_effect_drop(p);
    ambience_effect_drop(restored);
}

static bool boat_brown(const struct ambience_pixel *p) {
    return p->filled && p->c.r > 70 && p->c.g > 35 && p->c.g < 90 && p->c.b < 60;
}

static bool blue(const struct ambience_pixel *p) {
    return p->filled && p->c.b > p->c.r + 8 && p->c.g >= p->c.r;
}

TEST(a_brown_boat_on_blue_water) {
    struct ambience_effect *e = grids_effect(rowboat(), 160, 80, 1, nullptr, 0);
    grids_steps(e, 20);
    const struct ambience_grid *g = rowboat()->frame(e->self);
    EXPECT_GE(grids_count(g, g->w / 4, g->h / 2, g->w / 2, g->h * 2 / 3, boat_brown), 20);
    EXPECT_GE(grids_count(g, 0, g->h / 2, g->w, g->h, blue), 1200);
    ambience_effect_drop(e);
}

// A drift's push goes when it ends.
TEST(a_drift_ends) {
    struct ambience_effect *e = grids_effect(rowboat(), 64, 36, 4, nullptr, 0);
    CHECK(rowboat()->trigger(e->self, STR("drift")));
    grids_steps(e, timer(e, drift));
    EXPECT_EQ(ambience_proc_value(e->self, drift_push, 1), 0.0);
    CHECK(!rowboat()->trigger(e->self, STR("storm")));
    ambience_effect_drop(e);
}

TEST(frames_hash_to_what_the_go_painted) {
    static const struct grids_setting chance[] = {{"wake_p", 0.01}, {"drift_p", 0.01}, {"calm_p", 0.01}};
    static const struct grids_setting shaped[] = {
        {"boat_height", 1}, {"boat_len", 24}, {"waterline", 0.76}, {"lmin", 0.9}, {"lmax", 0.3}};
    static const struct grids_setting tall[] = {{"boat_height", 8}, {"ripple", 0.8}};
    static const struct grids_case cases[] = {
        {0xfd3654169a756e04U, 1, nullptr, 0, nullptr, nullptr, 160, 80, 20, 0, 0},
        {0x961594de91341c4bU, 1, nullptr, 0, "wake", "drift", 320, 180, 277, 100, 150},
        {0x6493ea988985d8d0U, 42, chance, 3, "intro", nullptr, 384, 216, 5000, 4980, 0},
        {0xbf0d273f7f51ed95U, 7, shaped, 5, "ending", nullptr, 97, 55, 3000, 2950, 0},
        {0x82fb8788eefe9f95U, 3, tall, 2, "drift", "calm", 1920, 1080, 600, 560, 580},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        EXPECT_EQ(grids_case_hash(rowboat(), &cases[i]), cases[i].hash);
    }
}
