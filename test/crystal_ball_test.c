// Crystal ball (the Go's sim/crystal_ball_test.go): the schema's knobs and triggers, a frame that
// reads as an orb and changes with the hue, visions and glows that pass, a snapshot and a persisted
// state restored, an ending that holds the orb dark until an intro, and frames that hash to what
// the Go painted.
#include "grids.h"

static const struct ambience_effect_def *crystal_ball(void) {
    return &ambience_crystal_ball;
}

// The sum of every channel of every cell (the Go's crystalBallFrameBrightness).
static int64_t brightness(struct ambience_effect *e) {
    const struct ambience_grid *g = crystal_ball()->frame(e->self);
    int64_t total = 0;
    for (int y = 0; y < g->h; y++) {
        for (int x = 0; x < g->w; x++) {
            const struct ambience_pixel *p = ambience_cell((struct ambience_grid *)g, x, y);
            total += (int64_t)p->c.r + p->c.g + p->c.b;
        }
    }
    return total;
}

TEST(schema_contains_issue_knobs_and_triggers) {
    EXPECT_STR_EQ(crystal_ball()->name, STR("crystal-ball"));
    CHECK(crystal_ball()->ending_terminal);
    static const char *const keys[] = {"swirl", "mistRate", "visionChance", "glowPulse", "hue"};
    static const char *const triggers[] = {"intro", "ending", "vision-form", "glow-pulse", "swirl"};
    for (size_t w = 0; w < 5; w++) {
        bool key = false;
        bool trigger = false;
        for (size_t k = 0; k < crystal_ball()->knob_count; k++) {
            key = key || str_eq(crystal_ball()->knobs[k].key, str_from(keys[w]));
            trigger = trigger || str_eq(crystal_ball()->knobs[k].trigger, str_from(triggers[w]));
        }
        CHECK(key);
        CHECK(trigger);
    }
}

TEST(frame_reads_as_orb_and_hue_changes_frame) {
    static const struct grids_setting violet_set[] = {{"hue", 276}};
    static const struct grids_setting emerald_set[] = {{"hue", 142}};
    struct ambience_effect *violet = grids_effect(crystal_ball(), 64, 40, 11, violet_set, 1);
    const struct ambience_grid *g = crystal_ball()->frame(violet->self);
    EXPECT_EQ(grids_count(g, 0, 0, g->w, g->h, grids_filled), 2560); // every cell of 64 by 40: a full backing scene
    CHECK(brightness(violet) >= 26000);
    struct ambience_effect *emerald = grids_effect(crystal_ball(), 64, 40, 11, emerald_set, 1);
    CHECK(!ambience_grid_equal(crystal_ball()->frame(violet->self), crystal_ball()->frame(emerald->self)));
    ambience_effect_drop(violet);
    ambience_effect_drop(emerald);
}

TEST(vision_and_glow_are_transient) {
    static const struct grids_setting set[] = {{"visionChance", 0.0001}, {"glowPulse", 1.1}};
    struct ambience_effect *e = grids_effect(crystal_ball(), 64, 40, 21, set, 2);
    int64_t baseline = brightness(e);
    CHECK(crystal_ball()->trigger(e->self, STR("vision-form")));
    CHECK(crystal_ball()->trigger(e->self, STR("glow-pulse")));
    grids_steps(e, 45);
    CHECK(brightness(e) > baseline);
    grids_steps(e, 420);
    EXPECT_EQ(crystal_ball()->lifecycle(e->self), ambience_lifecycle_running);
    ambience_effect_drop(e);
}

TEST(snapshot_restore_round_trip) {
    static const struct grids_setting set[] = {
        {"swirl", 1.15}, {"mistRate", 0.92}, {"visionChance", 0.0004}, {"glowPulse", 0.95}, {"hue", 226}};
    struct ambience_effect *src = grids_effect(crystal_ball(), 72, 42, 42, set, 5);
    grids_steps(src, 18);
    CHECK(crystal_ball()->trigger(src->self, STR("vision-form")));
    CHECK(crystal_ball()->trigger(src->self, STR("swirl")));
    grids_steps(src, 11);
    struct ambience_effect *dst = grids_effect(crystal_ball(), 72, 42, 7, nullptr, 0);
    CHECK(grids_snapshot_round_trip(src, dst));
    CHECK(ambience_grid_equal(crystal_ball()->frame(src->self), crystal_ball()->frame(dst->self)));
    grids_steps(src, 30);
    grids_steps(dst, 30);
    CHECK(ambience_grid_equal(crystal_ball()->frame(src->self), crystal_ball()->frame(dst->self)));
    struct ambience_effect *again = grids_effect(crystal_ball(), 72, 42, 3, nullptr, 0);
    CHECK(grids_snapshot_round_trip(dst, again)); // the replayed state reads back the same
    ambience_effect_drop(src);
    ambience_effect_drop(dst);
    ambience_effect_drop(again);
}

TEST(persisted_round_trip_and_terminal_ending) {
    static const struct grids_setting set[] = {{"mistRate", 1.1}};
    struct ambience_effect *ball = grids_effect(crystal_ball(), 64, 40, 88, set, 1);
    CHECK(crystal_ball()->trigger(ball->self, STR("glow-pulse")));
    grids_steps(ball, 20);
    struct ambience_effect *restored = grids_effect(crystal_ball(), 64, 40, 1, set, 1);
    CHECK(grids_persisted_round_trip(ball, restored));
    int64_t before = brightness(restored);
    CHECK(crystal_ball()->trigger(restored->self, STR("ending")));
    EXPECT_EQ(crystal_ball()->lifecycle(restored->self), ambience_lifecycle_ending);
    for (int i = 0; i < 420 && crystal_ball()->lifecycle(restored->self) != ambience_lifecycle_ended; i++) {
        grids_steps(restored, 1);
    }
    EXPECT_EQ(crystal_ball()->lifecycle(restored->self), ambience_lifecycle_ended);
    int64_t after = brightness(restored);
    CHECK(after < before / 2);
    grids_steps(restored, 30);
    EXPECT_EQ(crystal_ball()->lifecycle(restored->self), ambience_lifecycle_ended);
    EXPECT_EQ(brightness(restored), after); // held dark
    CHECK(crystal_ball()->trigger(restored->self, STR("intro")));
    EXPECT_EQ(crystal_ball()->lifecycle(restored->self), ambience_lifecycle_intro);
    ambience_effect_drop(ball);
    ambience_effect_drop(restored);
}

TEST(dev_triggers) {
    struct ambience_effect *e = grids_effect(crystal_ball(), 48, 32, 99, nullptr, 0);
    static const char *const events[] = {"intro", "vision-form", "glow-pulse", "swirl", "clear", "ending"};
    for (size_t i = 0; i < sizeof events / sizeof events[0]; i++) {
        CHECK(crystal_ball()->trigger(e->self, str_from(events[i])));
    }
    CHECK(!crystal_ball()->trigger(e->self, STR("nope")));
    ambience_effect_drop(e);
}

TEST(frames_hash_to_what_the_go_painted) {
    static const struct grids_setting tuned[] = {
        {"swirl", 1.15}, {"mistRate", 0.92}, {"visionChance", 0.0004}, {"glowPulse", 0.95}, {"hue", 226}};
    static const struct grids_setting busy[] = {{"visionChance", 0.003}, {"mistRate", 1.45}};
    static const struct grids_setting clamped[] = {{"hue", 142}, {"swirl", 3}, {"mistRate", 0.05}, {"glowPulse", 2}};
    static const struct grids_setting warm[] = {{"hue", 20}, {"visionChance", 0.004}};
    static const struct grids_case cases[] = {
        {0xe160a327e3a8cc8aU, 1, nullptr, 0, "glow-pulse", nullptr, 160, 80, 20, 5, 0},
        {0xded7bd87f2359254U, 1, tuned, 5, "vision-form", "swirl", 320, 180, 900, 800, 850},
        {0x490de897ade191a2U, 42, busy, 2, "clear", "ending", 384, 216, 5000, 4700, 4800},
        {0x68661e819fc2e8d1U, 7, clamped, 4, "ending", "intro", 97, 55, 3000, 2000, 2950},
        {0x74b13231cc0a27cbU, 3, warm, 2, "intro", "vision-form", 1920, 1080, 600, 100, 500},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        EXPECT_EQ(grids_case_hash(crystal_ball(), &cases[i]), cases[i].hash);
    }
}
