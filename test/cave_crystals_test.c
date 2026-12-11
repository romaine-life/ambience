// Cave crystals (the Go's sim/cave_crystals_test.go): the schema's triggers, nuclei seeding and
// growing to their cap, an intro reseeding the floor, the field's cap, a snapshot and a persisted
// state restored, an ending holding back new nuclei, a painted frame, and frames that hash to what
// the Go painted.
#include "grids.h"

static const struct ambience_effect_def *cave(void) {
    return &ambience_cave_crystals;
}

// The head of src/cave_crystals.c's struct cave_crystals, as far as the tests read it.
struct crystal_view {
    int col, growth, variant;
    double hue_offset;
    int sparkle_ticks;
    bool big;
};

struct cave_view {
    int64_t tick;
    int intro_ticks, intro_total;
    int ending_ticks, ending_total, ending_fade;
    int quiet_ticks;
    int count;
    struct crystal_view crystals[120];
};

static const struct cave_view *view(struct ambience_effect *e) {
    return e->self;
}

static bool cave_trigger(struct ambience_effect *e, const char *name) {
    return cave()->trigger(e->self, str_from(name));
}

TEST(schema_contains_triggers) {
    EXPECT_STR_EQ(cave()->name, STR("cave-crystals"));
    CHECK(!cave()->ending_terminal);
    static const char *const want[] = {"intro",       "ending",        "nucleus-spawn", "growth-pulse",
                                       "crystal-pop", "sparkle-burst", "quiet-cave"};
    for (size_t w = 0; w < sizeof want / sizeof want[0]; w++) {
        bool found = false;
        for (size_t k = 0; k < cave()->knob_count; k++) {
            found = found || str_eq(cave()->knobs[k].trigger, str_from(want[w]));
        }
        CHECK(found);
    }
}

TEST(nucleus_spawn_seeds) {
    static const struct grids_setting set[] = {{"max_crystals", 4}, {"max_growth", 3}};
    struct ambience_effect *e = grids_effect(cave(), 160, 80, 1, set, 2);
    CHECK(cave_trigger(e, "nucleus-spawn"));
    EXPECT_EQ(view(e)->count, 1);
    EXPECT_EQ(view(e)->crystals[0].growth, 0);
    ambience_effect_drop(e);
}

TEST(growth_pulse_advances_to_the_cap) {
    static const struct grids_setting set[] = {{"max_crystals", 4}, {"max_growth", 3}};
    struct ambience_effect *e = grids_effect(cave(), 160, 80, 2, set, 2);
    CHECK(cave_trigger(e, "nucleus-spawn"));
    for (int i = 0; i < 3; i++) {
        CHECK(cave_trigger(e, "growth-pulse"));
    }
    EXPECT_EQ(view(e)->crystals[0].growth, 3);
    CHECK(cave_trigger(e, "growth-pulse")); // accepted, and skipped
    EXPECT_EQ(view(e)->crystals[0].growth, 3);
    ambience_effect_drop(e);
}

TEST(intro_resets_the_field) {
    static const struct grids_setting set[] = {
        {"max_crystals", 6}, {"max_growth", 2}, {"intro_burst", 2}, {"intro_growth", 0.5}};
    struct ambience_effect *e = grids_effect(cave(), 160, 80, 3, set, 4);
    CHECK(cave_trigger(e, "nucleus-spawn"));
    CHECK(cave_trigger(e, "nucleus-spawn"));
    CHECK(cave_trigger(e, "growth-pulse"));
    CHECK(cave_trigger(e, "intro"));
    CHECK(view(e)->intro_ticks > 0);
    EXPECT_EQ(cave()->lifecycle(e->self), ambience_lifecycle_intro);
    EXPECT_EQ(view(e)->count, 2);
    for (int i = 0; i < view(e)->count; i++) {
        EXPECT_EQ(view(e)->crystals[i].growth, 1); // 0.5 of max_growth
    }
    ambience_effect_drop(e);
}

TEST(caps_at_max_crystals) {
    static const struct grids_setting set[] = {{"max_crystals", 3}, {"max_growth", 2}};
    struct ambience_effect *e = grids_effect(cave(), 80, 40, 4, set, 2);
    for (int i = 0; i < 10; i++) {
        CHECK(cave_trigger(e, "nucleus-spawn"));
    }
    EXPECT_EQ(view(e)->count, 3);
    ambience_effect_drop(e);
}

static void same_field(struct ambience_effect *a, struct ambience_effect *b) {
    EXPECT_EQ(view(b)->tick, view(a)->tick);
    EXPECT_EQ(view(b)->count, view(a)->count);
    EXPECT_EQ(view(b)->ending_ticks, view(a)->ending_ticks);
    EXPECT_EQ(view(b)->quiet_ticks, view(a)->quiet_ticks);
    for (int i = 0; i < view(a)->count && i < view(b)->count; i++) {
        EXPECT_EQ(view(b)->crystals[i].col, view(a)->crystals[i].col);
        EXPECT_EQ(view(b)->crystals[i].growth, view(a)->crystals[i].growth);
        EXPECT_EQ(view(b)->crystals[i].variant, view(a)->crystals[i].variant);
        EXPECT_EQ(view(b)->crystals[i].hue_offset, view(a)->crystals[i].hue_offset);
        EXPECT_EQ(view(b)->crystals[i].sparkle_ticks, view(a)->crystals[i].sparkle_ticks);
        EXPECT_EQ(view(b)->crystals[i].big, view(a)->crystals[i].big);
    }
}

TEST(snapshot_restore_round_trip) {
    static const struct grids_setting set[] = {{"max_crystals", 4}, {"max_growth", 3}};
    struct ambience_effect *src = grids_effect(cave(), 120, 60, 5, set, 2);
    CHECK(cave_trigger(src, "nucleus-spawn"));
    CHECK(cave_trigger(src, "growth-pulse"));
    CHECK(cave_trigger(src, "nucleus-spawn"));
    CHECK(cave_trigger(src, "crystal-pop"));
    grids_steps(src, 5);
    struct ambience_effect *dst = grids_effect(cave(), 120, 60, 99, set, 2);
    CHECK(grids_snapshot_round_trip(src, dst));
    EXPECT_EQ(view(dst)->count, 3);
    same_field(src, dst);
    CHECK(ambience_grid_equal(cave()->frame(src->self), cave()->frame(dst->self)));
    grids_steps(src, 300);
    grids_steps(dst, 300);
    same_field(src, dst);
    CHECK(ambience_grid_equal(cave()->frame(src->self), cave()->frame(dst->self)));
    ambience_effect_drop(src);
    ambience_effect_drop(dst);
}

// A persisted field restored mid-ending finishes it the same way, then runs the 60-tick intro
// that restarts it.
TEST(persisted_round_trip_through_the_ending) {
    static const struct grids_setting set[] = {{"nucleus_p", 0.02}, {"growth_p", 0.05}, {"ending_dur", 40}};
    struct ambience_effect *src = grids_effect(cave(), 96, 48, 8, set, 3);
    grids_steps(src, 400);
    CHECK(view(src)->count > 0);
    CHECK(cave_trigger(src, "ending"));
    grids_steps(src, 10);
    struct ambience_effect *dst = grids_effect(cave(), 96, 48, 1, nullptr, 0);
    CHECK(grids_persisted_round_trip(src, dst));
    EXPECT_EQ(cave()->lifecycle(dst->self), ambience_lifecycle_ending);
    grids_steps(src, 30);
    grids_steps(dst, 30);
    EXPECT_EQ(cave()->lifecycle(dst->self), ambience_lifecycle_intro);
    grids_steps(src, 70);
    grids_steps(dst, 70);
    EXPECT_EQ(cave()->lifecycle(dst->self), ambience_lifecycle_running);
    same_field(src, dst);
    CHECK(ambience_grid_equal(cave()->frame(src->self), cave()->frame(dst->self)));
    ambience_effect_drop(src);
    ambience_effect_drop(dst);
}

TEST(ending_halts_new_nuclei) {
    static const struct grids_setting set[] = {{"max_crystals", 8}, {"max_growth", 2}, {"nucleus_p", 1}};
    struct ambience_effect *e = grids_effect(cave(), 120, 60, 6, set, 3);
    CHECK(cave_trigger(e, "ending"));
    int before = view(e)->count;
    grids_steps(e, 20);
    EXPECT_EQ(view(e)->count, before);
    ambience_effect_drop(e);
}

TEST(a_frame_has_content) {
    static const struct grids_setting set[] = {
        {"max_crystals", 4}, {"max_growth", 2}, {"intro_burst", 2}, {"intro_growth", 1}};
    struct ambience_effect *e = grids_effect(cave(), 48, 24, 7, set, 4);
    CHECK(cave_trigger(e, "intro"));
    const struct ambience_grid *g = cave()->frame(e->self);
    EXPECT_EQ(g->w, 48);
    EXPECT_EQ(g->h, 24);
    CHECK(grids_count(g, 0, 0, g->w, g->h, grids_filled) > 0);
    ambience_effect_drop(e);
}

// A tightened max_growth trims grown crystals, and a smaller field drops the newest.
TEST(configure_trims_the_field) {
    static const struct grids_setting set[] = {{"max_crystals", 6}, {"max_growth", 4}};
    struct ambience_effect *e = grids_effect(cave(), 80, 40, 9, set, 2);
    for (int i = 0; i < 6; i++) {
        CHECK(cave_trigger(e, "crystal-pop"));
    }
    EXPECT_EQ(view(e)->crystals[0].growth, 3); // round(4 * 0.85)
    static const struct grids_setting tighter[] = {{"max_crystals", 4}, {"max_growth", 2}};
    struct ambience_effect *t = grids_effect(cave(), 80, 40, 9, tighter, 2);
    cave()->configure(e->self, cave()->settings(t->self));
    EXPECT_EQ(view(e)->count, 4);
    EXPECT_EQ(view(e)->crystals[0].growth, 2);
    ambience_effect_drop(t);
    ambience_effect_drop(e);
}

TEST(frames_hash_to_what_the_go_painted) {
    static const struct grids_setting busy[] = {{"nucleus_p", 0.02},   {"growth_p", 0.05}, {"burst_p", 0.01},
                                                {"floor_jitter", 2.5}, {"ambient", 0.3},   {"hue_sp", 30}};
    static const struct grids_setting grove[] = {
        {"nucleus_p", 0.02},   {"growth_p", 0.05}, {"pop_p", 0.005},       {"quiet_p", 0.01},
        {"max_crystals", 120}, {"max_growth", 8},  {"crystal_height", 14}, {"crystal_width", 5},
        {"intro_burst", 12},   {"intro_growth", 0.5}};
    static const struct grids_setting odd[] = {{"hue", 359},           {"lmin", 0.9},         {"lmax", 0.3},
                                               {"sat", 1},             {"baseline", 0.6},     {"ending_dim", 0.5},
                                               {"ending_linger", 40}, {"max_crystals", 200}, {"max_growth", 20}};
    static const struct grids_setting wide[] = {{"nucleus_p", 0.02}, {"growth_p", 0.05},  {"floor_jitter", 4},
                                                {"ambient", 0.5},    {"intro_burst", 24}, {"intro_growth", 0.3},
                                                {"intro_dur", 240}};
    static const struct grids_case cases[] = {
        {0x64a06b2e04868f35U, 1, nullptr, 0, "nucleus-spawn", "growth-pulse", 160, 80, 20, 3, 5},
        {0xedafa9ffc7912600U, 1, busy, 6, "sparkle-burst", "crystal-pop", 320, 180, 900, 880, 890},
        {0xb3ef3f9770a33251U, 42, grove, 10, "intro", "ending", 384, 216, 5000, 100, 4950},
        {0x5b40b99e060f9075U, 7, odd, 9, "ending", "quiet-cave", 97, 55, 3000, 2900, 2950},
        {0xb4a616425af7754fU, 3, wide, 7, "intro", "crystal-pop", 1920, 1080, 600, 450, 460},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        EXPECT_EQ(grids_case_hash(cave(), &cases[i]), cases[i].hash);
    }
}
