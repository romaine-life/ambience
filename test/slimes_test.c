// Slimes (the Go's sim/slimes_test.go): the schema's triggers, a hop landing and settling, the
// meadow painted, an intro resetting the row, events restored from a snapshot and a persisted
// state, and frames that hash to what the Go painted.
#include "grids.h"

static const struct ambience_effect_def *slimes(void) {
    return &ambience_slimes;
}

// The head of src/slimes.c's struct slimes, as far as the tests read it.
struct slime_view {
    double col, row, v_col, v_row;
    uint8_t stage;
    int phase, phase_t;
    double size, hue, home_col;
};

struct slimes_view {
    const struct slime_view *list;
    size_t count;
    int intro_ticks, intro_total;
    int ending_ticks, ending_total, ending_fade;
    int wave_ticks, wave_total, calm_ticks, big_hop_ticks;
};

enum { sitting, hopping, squashing };

static const struct slimes_view *view(struct ambience_effect *e) {
    return e->self;
}

TEST(schema_contains_triggers) {
    EXPECT_STR_EQ(slimes()->name, STR("slimes"));
    static const char *const want[] = {"hop", "wave", "calm", "big-hop", "intro", "ending"};
    for (size_t w = 0; w < sizeof want / sizeof want[0]; w++) {
        bool found = false;
        for (size_t k = 0; k < slimes()->knob_count; k++) {
            found = found || str_eq(slimes()->knobs[k].trigger, str_from(want[w]));
        }
        CHECK(found);
    }
}

TEST(hop_flow) {
    static const struct grids_setting set[] = {{"slime_count", 5}, {"hop_power", 2}, {"gravity", 0.25}, {"squash_dur", 4}};
    struct ambience_effect *e = grids_effect(slimes(), 120, 60, 1, set, 4);
    CHECK(slimes()->trigger(e->self, STR("hop")));
    int hopper = -1;
    for (size_t i = 0; i < view(e)->count; i++) {
        if (view(e)->list[i].stage == hopping) {
            hopper = (int)i;
            break;
        }
    }
    CHECK(hopper >= 0);
    grids_steps(e, 60); // long enough to land and finish the squash
    EXPECT_EQ(view(e)->list[hopper].stage, sitting);
    ambience_effect_drop(e);
}

TEST(step_paints_grid) {
    static const struct grids_setting set[] = {{"slime_count", 4}, {"hop_p", 0}, {"baseline", 0.7}};
    struct ambience_effect *e = grids_effect(slimes(), 80, 40, 9, set, 3);
    grids_steps(e, 4);
    const struct ambience_grid *g = slimes()->frame(e->self);
    EXPECT_EQ(g->h, 40);
    CHECK(grids_count(g, 0, 0, g->w, g->h, grids_filled) > 0);
    ambience_effect_drop(e);
}

TEST(intro_resets_and_shrinks) {
    static const struct grids_setting set[] = {{"slime_count", 4}, {"intro_dur", 20}, {"intro_growth", 0.2}};
    struct ambience_effect *e = grids_effect(slimes(), 80, 40, 3, set, 3);
    CHECK(slimes()->trigger(e->self, STR("hop")));
    CHECK(slimes()->trigger(e->self, STR("intro")));
    for (size_t i = 0; i < view(e)->count; i++) {
        EXPECT_EQ(view(e)->list[i].stage, sitting);
    }
    CHECK(view(e)->intro_ticks > 0);
    EXPECT_EQ(slimes()->lifecycle(e->self), ambience_lifecycle_intro);
    ambience_effect_drop(e);
}

TEST(snapshot_round_trip) {
    static const struct grids_setting set[] = {{"slime_count", 6}, {"hop_power", 1.5}, {"gravity", 0.2}, {"squash_dur", 6},
                                               {"wave_dur", 40},   {"calm_dur", 50},   {"big_hop_dur", 30}};
    struct ambience_effect *s = grids_effect(slimes(), 96, 48, 17, set, 7);
    grids_steps(s, 8);
    CHECK(slimes()->trigger(s->self, STR("wave")));
    CHECK(slimes()->trigger(s->self, STR("calm")));
    CHECK(slimes()->trigger(s->self, STR("big-hop")));
    CHECK(!slimes()->trigger(s->self, STR("nonsense")));
    CHECK(view(s)->wave_ticks > 0 && view(s)->calm_ticks > 0 && view(s)->big_hop_ticks > 0);

    struct ambience_effect *restored = grids_effect(slimes(), 96, 48, 0, nullptr, 0);
    CHECK(grids_snapshot_round_trip(s, restored));
    EXPECT_EQ(slimes()->tick(restored->self), slimes()->tick(s->self));
    EXPECT_EQ(view(restored)->wave_ticks, view(s)->wave_ticks);
    EXPECT_EQ(view(restored)->calm_ticks, view(s)->calm_ticks);
    EXPECT_EQ(view(restored)->big_hop_ticks, view(s)->big_hop_ticks);
    EXPECT_EQ(view(restored)->count, view(s)->count);
    grids_steps(s, 200);
    grids_steps(restored, 200);
    CHECK(ambience_grid_equal(slimes()->frame(s->self), slimes()->frame(restored->self)));
    ambience_effect_drop(s);
    ambience_effect_drop(restored);
}

TEST(persisted_round_trip) {
    static const struct grids_setting set[] = {{"hop_p", 0.03}, {"wave_p", 0.01}, {"hop_fwd", 0.5}, {"hue_sp", 30}};
    struct ambience_effect *a = grids_effect(slimes(), 120, 60, 21, set, 4);
    grids_steps(a, 300);
    CHECK(slimes()->trigger(a->self, STR("ending")));
    grids_steps(a, 20);
    struct ambience_effect *b = grids_effect(slimes(), 120, 60, 6, nullptr, 0);
    CHECK(grids_persisted_round_trip(a, b));
    EXPECT_EQ(slimes()->lifecycle(b->self), ambience_lifecycle_ending);
    grids_steps(a, 300);
    grids_steps(b, 300);
    CHECK(ambience_grid_equal(slimes()->frame(a->self), slimes()->frame(b->self)));
    ambience_effect_drop(a);
    ambience_effect_drop(b);
}

TEST(frames_hash_to_what_the_go_painted) {
    static const struct grids_setting drift[] = {{"hop_p", 0.01},   {"hop_fwd", 0.4}, {"hop_jit", 0.3},   {"size_jit", 0.25},
                                                 {"grass_dens", 0.45}, {"hue_sp", 20}, {"drift_home", 0.05}};
    static const struct grids_setting busy[] = {{"hop_p", 0.02},    {"wave_p", 0.005}, {"calm_p", 0.005},   {"big_hop_p", 0.005},
                                                {"grass_dens", 1},  {"grass_h", 6},    {"slime_count", 24}, {"hop_fwd", 1}};
    static const struct grids_setting shaped[] = {
        {"baseline", 0.4}, {"lmin", 0.9},     {"lmax", 0.3},     {"slime_hue", 0},  {"meadow_hue", 0},  {"sky_hue", 0},
        {"calm_mult", 2},  {"slime_size", 6}, {"hop_p", 0.05},   {"squash_dur", 30}, {"grass_dens", 0.6}};
    static const struct grids_setting tall[] = {
        {"slime_count", 3}, {"hop_p", 0.03}, {"gravity", 0.05}, {"hop_power", 3}, {"grass_dens", 0.5}};
    static const struct grids_case cases[] = {
        {0xcc93c2b6cf0f8e25U, 1, nullptr, 0, "hop", nullptr, 160, 80, 20, 5, 0},
        {0x325371b935813effU, 1, drift, 7, "wave", "big-hop", 320, 180, 900, 800, 850},
        {0x77f56b19c0b34dfaU, 42, busy, 8, "ending", nullptr, 384, 216, 5000, 4900, 0},
        {0xa11e0230b1c927c3U, 7, shaped, 11, "ending", "hop", 97, 55, 3000, 2800, 2975},
        {0x94518709068c8df8U, 3, tall, 5, "intro", "wave", 1920, 1080, 600, 100, 560},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        EXPECT_EQ(grids_case_hash(slimes(), &cases[i]), cases[i].hash);
    }
}
