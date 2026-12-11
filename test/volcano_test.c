// Volcano (the Go's sim/volcano_test.go): its knobs, an eruption and a flare restored from a
// snapshot, a smolder ending an eruption, an ending quieting the mountain, and frames that hash to
// what the Go painted.
#include "grids.h"

static const struct ambience_effect_def *volcano(void) {
    return &ambience_volcano;
}

// The slots of src/volcano.c's enums.
enum { ending = 1, eruption = 2, smolder = 3, flare = 4, eruption_gain = 0, eruption_seed = 1, flare_gain = 2 };

static int32_t timer(struct ambience_effect *e, int slot) {
    return ((const struct ambience_proc *)e->self)->timers[slot];
}

TEST(schema) {
    EXPECT_STR_EQ(volcano()->name, STR("volcano"));
    CHECK(volcano()->knob_count > 0);
}

TEST(snapshot_restore) {
    struct ambience_effect *p = grids_effect(volcano(), 160, 80, 18, nullptr, 0);
    CHECK(volcano()->trigger(p->self, STR("eruption")));
    CHECK(volcano()->trigger(p->self, STR("flare")));
    volcano()->step(p->self);
    CHECK(timer(p, eruption) > 0);
    CHECK(timer(p, flare) > 0);

    struct ambience_effect *restored = grids_effect(volcano(), 160, 80, 7, nullptr, 0);
    CHECK(grids_snapshot_round_trip(p, restored));
    EXPECT_EQ(timer(restored, eruption), timer(p, eruption));
    EXPECT_EQ(timer(restored, flare), timer(p, flare));
    EXPECT_EQ(ambience_proc_value(restored->self, eruption_seed, 0), ambience_proc_value(p->self, eruption_seed, 0));
    EXPECT_EQ(ambience_proc_value(restored->self, flare_gain, 0), ambience_proc_value(p->self, flare_gain, 0));
    grids_steps(p, 10);
    grids_steps(restored, 10);
    CHECK(ambience_grid_equal(volcano()->frame(p->self), volcano()->frame(restored->self)));
    ambience_effect_drop(p);
    ambience_effect_drop(restored);
}

// A smolder ends an eruption and its gain; an eruption ends a smolder.
TEST(a_smolder_ends_an_eruption) {
    struct ambience_effect *e = grids_effect(volcano(), 64, 40, 4, nullptr, 0);
    CHECK(volcano()->trigger(e->self, STR("eruption")));
    CHECK(ambience_proc_value(e->self, eruption_gain, 0) > 1);
    CHECK(volcano()->trigger(e->self, STR("smolder")));
    EXPECT_EQ(timer(e, eruption), 0);
    EXPECT_EQ(ambience_proc_value(e->self, eruption_gain, 0), 1.0);
    CHECK(volcano()->trigger(e->self, STR("eruption")));
    EXPECT_EQ(timer(e, smolder), 0);
    ambience_effect_drop(e);
}

TEST(an_ending_quiets_the_mountain) {
    struct ambience_effect *e = grids_effect(volcano(), 64, 40, 5, nullptr, 0);
    CHECK(volcano()->trigger(e->self, STR("eruption")));
    CHECK(volcano()->trigger(e->self, STR("flare")));
    CHECK(volcano()->trigger(e->self, STR("ending")));
    EXPECT_EQ(timer(e, eruption), 0);
    EXPECT_EQ(timer(e, flare), 0);
    EXPECT_EQ(timer(e, ending), 92); // 70 fade and 22 linger
    EXPECT_EQ(ambience_proc_value(e->self, flare_gain, 0), 1.0);
    EXPECT_EQ(volcano()->lifecycle(e->self), ambience_lifecycle_ending);
    CHECK(!volcano()->trigger(e->self, STR("tsunami")));
    ambience_effect_drop(e);
}

TEST(frames_hash_to_what_the_go_painted) {
    static const struct grids_setting chance[] = {{"eruption_p", 0.005}, {"smolder_p", 0.01}, {"flare_p", 0.01}, {"slope_jitter", 4}};
    static const struct grids_setting shaped[] = {{"lmin", 0.9},       {"lmax", 0.4},         {"cone_height", 44},
                                                  {"cone_width", 70},  {"crater_width", 18}, {"hue", 0}};
    static const struct grids_setting tall[] = {{"eruption_height", 60}, {"smoke", 0.9}, {"smoke_height", 40}};
    static const struct grids_case cases[] = {
        {0xaada29263b84582fU, 1, nullptr, 0, nullptr, nullptr, 160, 80, 20, 0, 0},
        {0x67a2bf095f27861cU, 1, nullptr, 0, "eruption", "flare", 320, 180, 277, 230, 270},
        {0x466a7397a56934e7U, 42, chance, 4, "intro", nullptr, 384, 216, 5000, 4980, 0},
        {0x54e62ca1bafa295dU, 7, shaped, 6, "smolder", "ending", 97, 55, 3000, 2950, 2990},
        {0x837116610343803fU, 3, tall, 3, "eruption", nullptr, 1920, 1080, 600, 560, 0},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        EXPECT_EQ(grids_case_hash(volcano(), &cases[i]), cases[i].hash);
    }
}
