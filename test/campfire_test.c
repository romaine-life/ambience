// Campfire (the Go's sim/campfire_test.go and its parts of sim/gridcopy_test.go): its knobs, a
// crackle and lull restored from a snapshot, a central flame in a dark surround, and frames that
// hash to what the Go painted.
#include "grids.h"

static const struct ambience_effect_def *campfire(void) {
    return &ambience_campfire;
}

TEST(schema) {
    EXPECT_STR_EQ(campfire()->name, STR("campfire"));
    CHECK(campfire()->knob_count > 0);
}

// The slots of src/campfire.c's enums.
static int32_t timer(struct ambience_effect *e, int slot) {
    return ((const struct ambience_proc *)e->self)->timers[slot];
}

enum { crackle = 2, lull = 3, crackle_gain = 0 };

TEST(snapshot_restore) {
    struct ambience_effect *p = grids_effect(campfire(), 160, 80, 33, nullptr, 0);
    CHECK(campfire()->trigger(p->self, STR("crackle")));
    CHECK(campfire()->trigger(p->self, STR("lull")));
    campfire()->step(p->self);
    CHECK(timer(p, crackle) > 0);
    CHECK(timer(p, lull) > 0);
    CHECK(ambience_proc_value(p->self, crackle_gain, 0) > 1);

    struct ambience_effect *restored = grids_effect(campfire(), 160, 80, 7, nullptr, 0);
    CHECK(grids_snapshot_round_trip(p, restored));
    EXPECT_EQ(timer(restored, crackle), timer(p, crackle));
    EXPECT_EQ(timer(restored, lull), timer(p, lull));
    EXPECT_EQ(ambience_proc_value(restored->self, crackle_gain, 0), ambience_proc_value(p->self, crackle_gain, 0));
    CHECK(ambience_grid_equal(campfire()->frame(p->self), campfire()->frame(restored->self)));
    ambience_effect_drop(p);
    ambience_effect_drop(restored);
}

static bool fire(const struct ambience_pixel *p) {
    return p->filled && p->c.r > 120 && p->c.g > 35 && p->c.b < 150;
}

TEST(a_central_flame_in_the_dark) {
    struct ambience_effect *e = grids_effect(campfire(), 160, 80, 1, nullptr, 0);
    grids_steps(e, 20);
    const struct ambience_grid *g = campfire()->frame(e->self);
    EXPECT_GE(grids_count(g, (g->w / 2) - 18, g->h * 2 / 3, (g->w / 2) + 18, g->h, fire), 30);
    EXPECT_GE(grids_count(g, 0, 0, g->w, g->h, grids_very_dark), 1000);
    ambience_effect_drop(e);
}

// The crackle's gain goes back to 1 when it ends.
TEST(a_crackle_ends) {
    struct ambience_effect *e = grids_effect(campfire(), 64, 36, 4, nullptr, 0);
    CHECK(campfire()->trigger(e->self, STR("crackle")));
    grids_steps(e, timer(e, crackle));
    EXPECT_EQ(ambience_proc_value(e->self, crackle_gain, 0), 1.0);
    ambience_effect_drop(e);
}

TEST(frames_hash_to_what_the_go_painted) {
    static const struct grids_setting chance[] = {{"crackle_p", 0.01}, {"lull_p", 0.01}};
    static const struct grids_setting shaped[] = {{"flame_width", 17}, {"flame_height", 22}, {"lmin", 0.9}, {"lmax", 0.3}};
    static const struct grids_case cases[] = {
        {0xf2b1c0c404c2b7abU, 1, nullptr, 0, nullptr, nullptr, 160, 80, 20, 0, 0},
        {0xbf0bbf8be89f62deU, 1, nullptr, 0, "crackle", "lull", 320, 180, 277, 100, 150},
        {0x428115024e730c1bU, 42, chance, 2, "intro", nullptr, 384, 216, 5000, 0, 0},
        {0x5a2d972c1ede7d8bU, 7, shaped, 4, "ending", nullptr, 97, 55, 3000, 2900, 0},
        {0xfc9378df6713502eU, 3, nullptr, 0, "crackle", nullptr, 1920, 1080, 600, 580, 0},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        EXPECT_EQ(grids_case_hash(campfire(), &cases[i]), cases[i].hash);
    }
}
