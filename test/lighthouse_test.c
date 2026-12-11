// Lighthouse (the Go's sim/lighthouse_test.go and its parts of sim/gridcopy_test.go): its knobs, a
// bright pass and thick fog restored from a snapshot, a beam cache that never changes a cell, a
// sweeping beam beside a dark tower, and frames that hash to what the Go painted.
#include "grids.h"

static const struct ambience_effect_def *lighthouse(void) {
    return &ambience_lighthouse;
}

TEST(schema) {
    EXPECT_STR_EQ(lighthouse()->name, STR("lighthouse"));
    CHECK(lighthouse()->knob_count > 0);
}

// The slots of src/lighthouse.c's enums.
static int32_t timer(struct ambience_effect *e, int slot) {
    return ((const struct ambience_proc *)e->self)->timers[slot];
}

enum { bright = 2, fog = 3, calm = 4, bright_gain = 0, fog_gain = 1 };

TEST(snapshot_restore) {
    struct ambience_effect *p = grids_effect(lighthouse(), 160, 80, 55, nullptr, 0);
    CHECK(lighthouse()->trigger(p->self, STR("bright-pass")));
    CHECK(lighthouse()->trigger(p->self, STR("fog-thicken")));
    lighthouse()->step(p->self);
    CHECK(timer(p, bright) > 0);
    CHECK(timer(p, fog) > 0);
    CHECK(ambience_proc_value(p->self, bright_gain, 0) > 1);
    CHECK(ambience_proc_value(p->self, fog_gain, 0) > 1);

    struct ambience_effect *restored = grids_effect(lighthouse(), 160, 80, 7, nullptr, 0);
    CHECK(grids_snapshot_round_trip(p, restored));
    EXPECT_EQ(timer(restored, bright), timer(p, bright));
    EXPECT_EQ(timer(restored, fog), timer(p, fog));
    EXPECT_EQ(ambience_proc_value(restored->self, bright_gain, 0), ambience_proc_value(p->self, bright_gain, 0));
    EXPECT_EQ(ambience_proc_value(restored->self, fog_gain, 0), ambience_proc_value(p->self, fog_gain, 0));
    CHECK(ambience_grid_equal(lighthouse()->frame(p->self), lighthouse()->frame(restored->self)));
    ambience_effect_drop(p);
    ambience_effect_drop(restored);
}

// Forty steps, each frame the same as a fresh lighthouse's (whose beam cache is empty) restored to
// the same state.
static void beam_matches_a_fresh_one(struct ambience_effect *l) {
    for (int i = 0; i < 40; i++) {
        lighthouse()->step(l->self);
        struct ambience_effect *fresh = grids_effect(lighthouse(), 16, 9, 99, nullptr, 0);
        CHECK(grids_snapshot_round_trip(l, fresh));
        CHECK(ambience_grid_equal(lighthouse()->frame(l->self), lighthouse()->frame(fresh->self)));
        ambience_effect_drop(fresh);
    }
}

// The beam cache never changes a cell: after the lamp moves (a resize, the tower's height, the
// horizon) each frame is still what an empty cache paints.
TEST(the_beam_cache_never_changes_a_cell) {
    struct ambience_effect *l = grids_effect(lighthouse(), 640, 360, 3, nullptr, 0);
    beam_matches_a_fresh_one(l);
    ambience_effect_resize(l, 320, 200);
    beam_matches_a_fresh_one(l);
    alignas(max_align_t) unsigned char s[1024];
    memcpy(s, lighthouse()->settings(l->self), lighthouse()->settings_size);
    CHECK(ambience_settings_set(lighthouse()->knobs, lighthouse()->knob_count, s, STR("tower_height"), 40));
    CHECK(ambience_settings_set(lighthouse()->knobs, lighthouse()->knob_count, s, STR("horizon"), 0.6));
    ambience_effect_configure(l, s);
    beam_matches_a_fresh_one(l);
    ambience_effect_resize(l, 640, 360);
    beam_matches_a_fresh_one(l);
    ambience_effect_drop(l);
}

static bool beam(const struct ambience_pixel *p) {
    return p->filled && grids_brightness(p) > 50;
}

static bool tower(const struct ambience_pixel *p) {
    return p->filled && grids_brightness(p) < 45 && p->c.b >= p->c.r;
}

TEST(a_sweeping_beam_beside_a_tower) {
    struct ambience_effect *e = grids_effect(lighthouse(), 160, 80, 1, nullptr, 0);
    grids_steps(e, 20);
    const struct ambience_grid *g = lighthouse()->frame(e->self);
    EXPECT_GE(grids_count(g, g->w / 5, 0, g->w, g->h * 2 / 3, beam), 120);
    EXPECT_GE(grids_count(g, g->w / 10, g->h / 2, g->w / 4, g->h, tower), 80);
    ambience_effect_drop(e);
}

// Fog and calm end each other.
TEST(fog_and_calm_take_turns) {
    struct ambience_effect *e = grids_effect(lighthouse(), 64, 36, 3, nullptr, 0);
    CHECK(lighthouse()->trigger(e->self, STR("fog-thicken")));
    CHECK(lighthouse()->trigger(e->self, STR("calm")));
    EXPECT_EQ(timer(e, fog), 0);
    EXPECT_EQ(ambience_proc_value(e->self, fog_gain, 0), 1.0);
    CHECK(lighthouse()->trigger(e->self, STR("fog-thicken")));
    EXPECT_EQ(timer(e, calm), 0);
    CHECK(!lighthouse()->trigger(e->self, STR("storm")));
    ambience_effect_drop(e);
}

TEST(frames_hash_to_what_the_go_painted) {
    static const struct grids_setting chance[] = {{"bright_pass_p", 0.01}, {"fog_thicken_p", 0.01}, {"calm_p", 0.01}};
    static const struct grids_setting shaped[] = {
        {"tower_height", 30}, {"horizon", 0.6}, {"beam_width", 0.45}, {"lmin", 0.9}, {"lmax", 0.3}};
    static const struct grids_case cases[] = {
        {0x3d4962342cf1e92fU, 1, nullptr, 0, nullptr, nullptr, 160, 80, 20, 0, 0},
        {0x15b4d2c1cfe237f5U, 1, nullptr, 0, "bright-pass", "fog-thicken", 320, 180, 277, 100, 150},
        {0x694900f4e88e26f6U, 42, chance, 3, "intro", nullptr, 384, 216, 5000, 0, 0},
        {0xd41dacaba4ac0b3bU, 7, shaped, 5, "ending", nullptr, 97, 55, 3000, 2900, 0},
        {0x1748636a792f45d4U, 3, nullptr, 0, "calm", nullptr, 1920, 1080, 600, 560, 0},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        EXPECT_EQ(grids_case_hash(lighthouse(), &cases[i]), cases[i].hash);
    }
}
