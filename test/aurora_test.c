// Aurora (the Go's sim/aurora_test.go and its parts of sim/gridcopy_test.go): its knobs, a shift
// restored from a snapshot, green bands over a dark sky, and frames that hash to what the Go
// painted.
#include "grids.h"

static const struct ambience_effect_def *aurora(void) {
    return &ambience_aurora;
}

TEST(schema) {
    EXPECT_STR_EQ(aurora()->name, STR("aurora"));
    CHECK(aurora()->knob_count > 0);
}

// The timer and value slots of a shift (src/aurora.c's enums).
static int32_t shift_timer(struct ambience_effect *e) {
    return ((const struct ambience_proc *)e->self)->timers[3];
}

static double shift_push(struct ambience_effect *e) {
    return ambience_proc_value(e->self, 1, 0);
}

TEST(snapshot_restore) {
    struct ambience_effect *p = grids_effect(aurora(), 160, 80, 77, nullptr, 0);
    CHECK(aurora()->trigger(p->self, STR("shift")));
    aurora()->step(p->self);
    CHECK(shift_timer(p) > 0);
    CHECK(shift_push(p) != 0);

    struct ambience_effect *restored = grids_effect(aurora(), 160, 80, 7, nullptr, 0);
    CHECK(grids_snapshot_round_trip(p, restored));
    EXPECT_EQ(shift_timer(restored), shift_timer(p));
    EXPECT_EQ(shift_push(restored), shift_push(p));
    CHECK(ambience_grid_equal(aurora()->frame(p->self), aurora()->frame(restored->self)));
    ambience_effect_drop(p);
    ambience_effect_drop(restored);
}

static bool greenish_bright(const struct ambience_pixel *p) {
    return p->filled && p->c.g > p->c.r + 20 && p->c.g > p->c.b - 10 && grids_brightness(p) > 70;
}

TEST(green_bands_over_a_dark_sky) {
    struct ambience_effect *e = grids_effect(aurora(), 160, 80, 1, nullptr, 0);
    grids_steps(e, 1);
    const struct ambience_grid *g = aurora()->frame(e->self);
    EXPECT_GE(grids_count(g, 0, 0, g->w, g->h, grids_filled), 1000);
    grids_steps(e, 19);
    g = aurora()->frame(e->self);
    EXPECT_GE(grids_count(g, 0, 0, g->w, g->h / 2, greenish_bright), 400);
    EXPECT_GE(grids_count(g, 0, 0, g->w, g->h, grids_very_dark), 1000);
    ambience_effect_drop(e);
}

TEST(frames_hash_to_what_the_go_painted) {
    static const struct grids_setting chance[] = {{"brighten_p", 0.01}, {"shift_p", 0.01}, {"fade_p", 0.01}};
    static const struct grids_setting shaped[] = {{"bands", 5}, {"thickness", 14}, {"drift", -0.3}};
    static const struct grids_case cases[] = {
        {0x6be2bf80b0ae2bf0U, 1, nullptr, 0, nullptr, nullptr, 160, 80, 20, 0, 0},
        {0x3196551685b23fbaU, 1, nullptr, 0, "brighten", "shift", 320, 180, 277, 100, 150},
        {0xaa8e30fe77e57b0dU, 42, chance, 3, "intro", nullptr, 384, 216, 5000, 0, 0},
        {0x593afa220928770bU, 7, shaped, 3, "ending", nullptr, 97, 55, 3000, 2900, 0},
        {0x56b47fe000b9ba50U, 3, nullptr, 0, "fade", nullptr, 1920, 1080, 600, 590, 0},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        EXPECT_EQ(grids_case_hash(aurora(), &cases[i]), cases[i].hash);
    }
}
