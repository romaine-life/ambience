// Paper lanterns (the Go's sim/paper_lanterns_test.go): the schema, a release pulse replayed from
// a snapshot, an ending that holds a dark sky, a persisted state restored, the intro's first
// lantern and cluster, and frames that hash to what the Go painted.
#include "grids.h"

static const struct ambience_effect_def *lanterns(void) {
    return &ambience_paper_lanterns;
}

// The head of src/paper_lanterns.c's struct paper_lanterns, as far as the tests read it.
struct lantern_view {
    double row, col, v_row, v_col;
    struct ambience_rgba color;
    double phase, sway, size;
    bool background;
    int fade_ticks, fade_total;
};

struct sky_view {
    int64_t tick;
    int intro_ticks, intro_total;
    bool intro_first_launched, intro_cluster_launched;
    int ending_ticks, ending_total;
    bool ended;
    int quiet_gap_ticks, wind_drift_ticks;
    double wind_shift;
    int release_queue, release_window_ticks;
    int next_lone_in, next_release_in;
    const struct lantern_view *lanterns;
    size_t lanterns_len;
};

static const struct sky_view *view(struct ambience_effect *e) {
    return e->self;
}

static bool fire(struct ambience_effect *e, const char *name) {
    return lanterns()->trigger(e->self, str_from(name));
}

static int filled(struct ambience_effect *e) {
    const struct ambience_grid *g = lanterns()->frame(e->self);
    return grids_count(g, 0, 0, g->w, g->h, grids_filled);
}

TEST(schema) {
    EXPECT_STR_EQ(lanterns()->name, STR("paper-lanterns"));
    CHECK(lanterns()->ending_terminal);
    static const char *const want[] = {"intro",      "ending",       "lantern-emit", "release-pulse",
                                       "wind-drift", "lantern-fade", "quiet-gap"};
    for (size_t w = 0; w < sizeof want / sizeof want[0]; w++) {
        bool found = false;
        for (size_t k = 0; k < lanterns()->knob_count; k++) {
            found = found || str_eq(lanterns()->knobs[k].trigger, str_from(want[w]));
        }
        CHECK(found);
    }
}

TEST(release_pulse_snapshot_replay) {
    static const struct grids_setting set[] = {{"release_min", 5}, {"release_max", 5}, {"release_window", 5},
                                               {"max", 20},         {"lone_every", 1000}, {"release_gap", 1000}};
    struct ambience_effect *src = grids_effect(lanterns(), 80, 42, 123, set, 6);
    CHECK(fire(src, "release-pulse"));
    grids_steps(src, 6);
    CHECK(view(src)->lanterns_len >= 5);
    CHECK(filled(src) >= 15);
    struct ambience_effect *dst = grids_effect(lanterns(), 80, 42, 999, nullptr, 0);
    CHECK(grids_snapshot_round_trip(src, dst));
    CHECK(ambience_grid_equal(lanterns()->frame(src->self), lanterns()->frame(dst->self)));
    grids_steps(src, 30);
    grids_steps(dst, 30);
    EXPECT_EQ(view(dst)->tick, view(src)->tick);
    CHECK(ambience_grid_equal(lanterns()->frame(src->self), lanterns()->frame(dst->self)));
    ambience_effect_drop(src);
    ambience_effect_drop(dst);
}

TEST(ending_holds_dark) {
    static const struct grids_setting set[] = {
        {"release_min", 6}, {"release_max", 6}, {"release_window", 1}, {"ending_stop", 0}, {"ending_tail", 25}};
    struct ambience_effect *e = grids_effect(lanterns(), 64, 36, 55, set, 5);
    CHECK(fire(e, "release-pulse"));
    grids_steps(e, 3);
    CHECK(filled(e) > 0);
    CHECK(fire(e, "ending"));
    EXPECT_EQ(lanterns()->lifecycle(e->self), ambience_lifecycle_ending);
    grids_steps(e, 35);
    EXPECT_EQ(lanterns()->lifecycle(e->self), ambience_lifecycle_ended);
    EXPECT_EQ(filled(e), 0);
    grids_steps(e, 20);
    EXPECT_EQ(lanterns()->lifecycle(e->self), ambience_lifecycle_ended);
    EXPECT_EQ(filled(e), 0);
    CHECK(fire(e, "intro"));
    EXPECT_EQ(lanterns()->lifecycle(e->self), ambience_lifecycle_intro);
    ambience_effect_drop(e);
}

// The intro launches its first lantern on its delay and then its cluster, and once it ends the
// schedules take over.
TEST(intro_launches_first_then_cluster) {
    static const struct grids_setting set[] = {{"intro_dur", 60}, {"intro_first", 5}, {"intro_cluster", 20}};
    struct ambience_effect *e = grids_effect(lanterns(), 64, 36, 8, set, 3);
    CHECK(fire(e, "intro"));
    grids_steps(e, 5);
    EXPECT_EQ(view(e)->lanterns_len, 0U);
    grids_steps(e, 1);
    CHECK(view(e)->intro_first_launched);
    EXPECT_EQ(view(e)->lanterns_len, 1U);
    grids_steps(e, 15);
    CHECK(view(e)->intro_cluster_launched);
    CHECK(view(e)->release_queue > 0 || view(e)->lanterns_len > 1);
    grids_steps(e, 40);
    EXPECT_EQ(lanterns()->lifecycle(e->self), ambience_lifecycle_running);
    CHECK(view(e)->next_lone_in > 0 && view(e)->next_release_in > 0);
    ambience_effect_drop(e);
}

// A persisted sky restored mid-release, with a wind drift and a fading lantern, carries on the
// same way.
TEST(persisted_round_trip) {
    static const struct grids_setting set[] = {{"emit_p", 0.02}, {"fade_p", 0.01}, {"lone_every", 20}};
    struct ambience_effect *src = grids_effect(lanterns(), 72, 40, 31, set, 3);
    grids_steps(src, 300);
    CHECK(fire(src, "wind-drift"));
    CHECK(fire(src, "lantern-fade"));
    CHECK(fire(src, "release-pulse"));
    grids_steps(src, 4);
    struct ambience_effect *dst = grids_effect(lanterns(), 72, 40, 2, nullptr, 0);
    CHECK(grids_persisted_round_trip(src, dst));
    EXPECT_EQ(view(dst)->lanterns_len, view(src)->lanterns_len);
    EXPECT_EQ(view(dst)->wind_shift, view(src)->wind_shift);
    EXPECT_EQ(view(dst)->release_queue, view(src)->release_queue);
    CHECK(ambience_grid_equal(lanterns()->frame(src->self), lanterns()->frame(dst->self)));
    grids_steps(src, 200);
    grids_steps(dst, 200);
    EXPECT_EQ(view(dst)->lanterns_len, view(src)->lanterns_len);
    CHECK(ambience_grid_equal(lanterns()->frame(src->self), lanterns()->frame(dst->self)));
    ambience_effect_drop(src);
    ambience_effect_drop(dst);
}

TEST(quiet_gap_and_fade_triggers) {
    struct ambience_effect *e = grids_effect(lanterns(), 64, 36, 9, nullptr, 0);
    CHECK(fire(e, "lantern-fade")); // accepted with no lantern to fade
    CHECK(fire(e, "lantern-emit"));
    CHECK(fire(e, "lantern-fade"));
    EXPECT_EQ(view(e)->lanterns[0].fade_total, 95);
    CHECK(fire(e, "release-pulse"));
    CHECK(fire(e, "quiet-gap"));
    CHECK(view(e)->quiet_gap_ticks > 0);
    EXPECT_EQ(view(e)->release_queue, 0);
    CHECK(!fire(e, "nope"));
    ambience_effect_drop(e);
}

TEST(frames_hash_to_what_the_go_painted) {
    static const struct grids_setting lively[] = {{"emit_p", 0.02}, {"release_p", 0.003}, {"wind_drift_p", 0.004},
                                                  {"fade_p", 0.01}, {"lone_every", 20},   {"size", 3.2}};
    static const struct grids_setting quiet[] = {{"quiet_gap_p", 0.002}, {"release_p", 0.005}, {"max", 300},
                                                 {"layers", 1},          {"hue", 200},         {"hue_sp", 40},
                                                 {"lmin", 0.9},          {"lmax", 0.3}};
    static const struct grids_setting gusty[] = {{"ending_stop", 40}, {"ending_tail", 60}, {"wind", -2},
                                                 {"wind_jit", 1},     {"rise_jit", 2},     {"fade_start", 0.95}};
    static const struct grids_setting festival[] = {{"release_min", 12}, {"release_max", 30}, {"release_window", 5},
                                                    {"release_gap", 60}, {"rise", 0.4},       {"intro_first", 1},
                                                    {"intro_cluster", 2}, {"intro_dur", 40}};
    static const struct grids_case cases[] = {
        {0x7f9428496e39f6dbU, 1, nullptr, 0, "release-pulse", nullptr, 160, 80, 20, 2, 0},
        {0xb0a96ef0176c3da6U, 1, lively, 6, "wind-drift", "lantern-fade", 320, 180, 900, 700, 890},
        {0x59eec138ee2ced3fU, 42, quiet, 8, "intro", "release-pulse", 384, 216, 5000, 4700, 4990},
        {0x5fb865d66cc45ec5U, 7, gusty, 6, "release-pulse", "ending", 97, 55, 3000, 2920, 2930},
        {0xb5007c644945afacU, 3, festival, 8, "intro", "quiet-gap", 1920, 1080, 600, 50, 580},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        EXPECT_EQ(grids_case_hash(lanterns(), &cases[i]), cases[i].hash);
    }
}
