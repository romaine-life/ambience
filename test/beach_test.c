// Beach (the Go's sim/beach_test.go and its parts of sim/gridcopy_test.go): its knobs, a foam
// burst and high tide restored from a snapshot, sky over ocean over sand with a foam line, and
// frames that hash to what the Go painted.
#include "grids.h"

static const struct ambience_effect_def *beach(void) {
    return &ambience_beach;
}

TEST(schema) {
    EXPECT_STR_EQ(beach()->name, STR("beach"));
    CHECK(beach()->knob_count > 0);
}

// The slots of src/beach.c's enums.
static int32_t timer(struct ambience_effect *e, int slot) {
    return ((const struct ambience_proc *)e->self)->timers[slot];
}

enum { high_tide = 2, foam_burst = 4, tide_bias = 0 };

TEST(snapshot_restore) {
    struct ambience_effect *p = grids_effect(beach(), 160, 80, 91, nullptr, 0);
    CHECK(beach()->trigger(p->self, STR("foam-burst")));
    CHECK(beach()->trigger(p->self, STR("high-tide")));
    beach()->step(p->self);
    CHECK(timer(p, foam_burst) > 0);
    CHECK(timer(p, high_tide) > 0);

    struct ambience_effect *restored = grids_effect(beach(), 160, 80, 7, nullptr, 0);
    CHECK(grids_snapshot_round_trip(p, restored));
    EXPECT_EQ(timer(restored, foam_burst), timer(p, foam_burst));
    EXPECT_EQ(ambience_proc_value(restored->self, tide_bias, 0), ambience_proc_value(p->self, tide_bias, 0));
    CHECK(ambience_grid_equal(beach()->frame(p->self), beach()->frame(restored->self)));
    ambience_effect_drop(p);
    ambience_effect_drop(restored);
}

static bool warm_sky(const struct ambience_pixel *p) {
    return p->filled && p->c.r > p->c.b && p->c.g > p->c.b && grids_brightness(p) > 110;
}

static bool blue(const struct ambience_pixel *p) {
    return p->filled && p->c.b > p->c.r + 8 && p->c.g >= p->c.r;
}

static bool sand(const struct ambience_pixel *p) {
    return p->filled && p->c.r > 120 && p->c.g > 90 && p->c.b < 180 && p->c.r >= p->c.b + 20 && p->c.g >= p->c.b + 8;
}

static bool bright(const struct ambience_pixel *p) {
    return p->filled && grids_brightness(p) > 150;
}

TEST(sky_ocean_sand_and_foam) {
    struct ambience_effect *e = grids_effect(beach(), 160, 80, 1, nullptr, 0);
    grids_steps(e, 20);
    const struct ambience_grid *g = beach()->frame(e->self);
    EXPECT_GE(grids_count(g, 0, 0, g->w, g->h / 3, warm_sky), 1000);
    EXPECT_GE(grids_count(g, 0, g->h / 3, g->w, g->h * 2 / 3, blue), 1200);
    EXPECT_GE(grids_count(g, 0, g->h * 2 / 3, g->w, g->h, sand), 1200);
    EXPECT_GE(grids_count(g, 0, g->h / 2, g->w, g->h * 3 / 4, bright), 80);
    ambience_effect_drop(e);
}

// A high tide ends a low one, and the bias goes when both have.
TEST(tides_take_turns) {
    struct ambience_effect *e = grids_effect(beach(), 64, 36, 3, nullptr, 0);
    CHECK(beach()->trigger(e->self, STR("low-tide")));
    CHECK(ambience_proc_value(e->self, tide_bias, 0) < 0);
    CHECK(beach()->trigger(e->self, STR("high-tide")));
    EXPECT_EQ(timer(e, 3), 0);
    CHECK(ambience_proc_value(e->self, tide_bias, 0) > 0);
    grids_steps(e, timer(e, high_tide));
    EXPECT_EQ(ambience_proc_value(e->self, tide_bias, 1), 0.0);
    ambience_effect_drop(e);
}

TEST(frames_hash_to_what_the_go_painted) {
    static const struct grids_setting chance[] = {{"high_tide_p", 0.01}, {"low_tide_p", 0.01}, {"foam_burst_p", 0.01}};
    static const struct grids_setting shaped[] = {{"slope", -0.3}, {"wave_amp", 5}, {"lmin", 0.9}, {"lmax", 0.3}};
    static const struct grids_case cases[] = {
        {0x7edf8f2bf071b4a1U, 1, nullptr, 0, nullptr, nullptr, 160, 80, 20, 0, 0},
        {0xc668ff38f1437b44U, 1, nullptr, 0, "foam-burst", "high-tide", 320, 180, 277, 100, 150},
        {0x56ef648f5c764a11U, 42, chance, 3, "intro", nullptr, 384, 216, 5000, 0, 0},
        {0xc487504b222312ccU, 7, shaped, 4, "ending", nullptr, 97, 55, 3000, 2900, 0},
        {0x5bcdec3f4d07e49bU, 3, nullptr, 0, "low-tide", nullptr, 1920, 1080, 600, 560, 0},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        EXPECT_EQ(grids_case_hash(beach(), &cases[i]), cases[i].hash);
    }
}
