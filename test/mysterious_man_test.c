// Mysterious man (the Go's sim/mysterious_man_test.go and its parts of sim/gridcopy_test.go): its
// knobs, an inhale and exhale restored from a snapshot, an ember beside a black figure, and frames
// that hash to what the Go painted.
#include "grids.h"

static const struct ambience_effect_def *man(void) {
    return &ambience_mysterious_man;
}

TEST(schema) {
    EXPECT_STR_EQ(man()->name, STR("mysterious-man"));
    CHECK(man()->knob_count > 0);
}

// The slots of src/mysterious_man.c's enums.
static int32_t timer(struct ambience_effect *e, int slot) {
    return ((const struct ambience_proc *)e->self)->timers[slot];
}

enum { intro = 0, inhale = 2, exhale = 3, flick = 5, inhale_gain = 0, flick_gain = 5 };

TEST(snapshot_restore) {
    struct ambience_effect *p = grids_effect(man(), 160, 80, 21, nullptr, 0);
    CHECK(man()->trigger(p->self, STR("inhale")));
    CHECK(man()->trigger(p->self, STR("exhale")));
    man()->step(p->self);
    CHECK(timer(p, inhale) > 0);
    CHECK(timer(p, exhale) > 0);

    struct ambience_effect *restored = grids_effect(man(), 160, 80, 7, nullptr, 0);
    CHECK(grids_snapshot_round_trip(p, restored));
    EXPECT_EQ(timer(restored, inhale), timer(p, inhale));
    EXPECT_EQ(timer(restored, exhale), timer(p, exhale));
    CHECK(ambience_grid_equal(man()->frame(p->self), man()->frame(restored->self)));
    ambience_effect_drop(p);
    ambience_effect_drop(restored);
}

static bool ember(const struct ambience_pixel *p) {
    return p->filled && p->c.r > 120 && p->c.r >= p->c.b + 20 && p->c.g >= p->c.b;
}

static bool almost_black(const struct ambience_pixel *p) {
    return p->filled && grids_brightness(p) < 18;
}

TEST(an_ember_beside_a_black_figure) {
    struct ambience_effect *e = grids_effect(man(), 160, 80, 1, nullptr, 0);
    grids_steps(e, 20);
    const struct ambience_grid *g = man()->frame(e->self);
    EXPECT_GE(grids_count(g, g->w / 2, g->h / 2, g->w * 2 / 3, g->h * 3 / 4, ember), 2);
    EXPECT_GE(grids_count(g, (g->w / 2) - 20, g->h / 3, (g->w / 2) + 20, g->h * 4 / 5, almost_black), 200);
    ambience_effect_drop(e);
}

// An intro stops a flick, and brightens nothing until the figure starts to show.
TEST(an_intro_stops_the_events) {
    struct ambience_effect *e = grids_effect(man(), 64, 36, 4, nullptr, 0);
    CHECK(man()->trigger(e->self, STR("lighter-flick")));
    CHECK(man()->trigger(e->self, STR("inhale")));
    CHECK(ambience_proc_value(e->self, flick_gain, 0) > 1);
    CHECK(man()->trigger(e->self, STR("intro")));
    CHECK(timer(e, intro) > 0);
    EXPECT_EQ(timer(e, flick), 0);
    EXPECT_EQ(timer(e, inhale), 0);
    EXPECT_EQ(ambience_proc_value(e->self, flick_gain, 0), 1.0);
    EXPECT_EQ(ambience_proc_value(e->self, inhale_gain, 0), 1.0);
    CHECK(!man()->trigger(e->self, STR("cough")));
    ambience_effect_drop(e);
}

TEST(frames_hash_to_what_the_go_painted) {
    static const struct grids_setting chance[] = {
        {"inhale_p", 0.01}, {"exhale_p", 0.01}, {"ash_fall_p", 0.01}, {"lighter_flick_p", 0.005}};
    static const struct grids_setting shaped[] = {{"figure_x", 0.7}, {"ember_x", 0.4},  {"hat", 0},
                                                  {"smoke_drift", -0.5}, {"lmin", 0.9}, {"lmax", 0.3}};
    static const struct grids_setting tall[] = {{"figure_height", 48}, {"smoke_density", 1}};
    static const struct grids_case cases[] = {
        {0xdf272e5b6bad5190U, 1, nullptr, 0, nullptr, nullptr, 160, 80, 20, 0, 0},
        {0x6e54fb468526fd78U, 1, nullptr, 0, "inhale", "lighter-flick", 320, 180, 277, 100, 270},
        {0x208579b8a7e2e64bU, 42, chance, 4, "intro", nullptr, 384, 216, 5000, 4950, 0},
        {0x1242f9bcbfb7066dU, 7, shaped, 6, "ending", nullptr, 97, 55, 3000, 2950, 0},
        {0xc8037e9bb45f552fU, 3, tall, 2, "exhale", nullptr, 1920, 1080, 600, 560, 0},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        EXPECT_EQ(grids_case_hash(man(), &cases[i]), cases[i].hash);
    }
}
