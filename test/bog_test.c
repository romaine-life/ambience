// Bog (the Go's sim/bog_test.go): the schema's triggers, bubbles rising and painting, a bubble
// popping into a ripple, events restored from a snapshot, a frame painted only when stale, and
// frames that hash to what the Go painted.
#include "grids.h"

static const struct ambience_effect_def *bog(void) {
    return &ambience_bog;
}

// The head of src/bog.c's struct bog, as far as the tests read it.
struct bubble_view {
    double row, col, base_col, v_row, radius, phase, wobble;
};

struct bog_view {
    int64_t tick;
    int gush_ticks, calm_ticks, surge_ticks;
    const struct bubble_view *bubbles;
    size_t bubbles_len, bubbles_cap;
    const void *ripples;
    size_t ripples_len;
};

static const struct bog_view *view(struct ambience_effect *e) {
    return e->self;
}

TEST(schema_contains_triggers) {
    EXPECT_STR_EQ(bog()->name, STR("bog"));
    static const char *const want[] = {"bubble-burst", "calm", "surge"};
    for (size_t w = 0; w < sizeof want / sizeof want[0]; w++) {
        bool found = false;
        for (size_t k = 0; k < bog()->knob_count; k++) {
            found = found || str_eq(bog()->knobs[k].trigger, str_from(want[w]));
        }
        CHECK(found);
    }
}

TEST(step_spawns_bubbles_and_paints_grid) {
    static const struct grids_setting set[] = {{"spawn", 1}, {"max", 12},  {"rise", 0.6},
                                               {"wobble", 0.5}, {"size", 1.5}, {"surface", 0.35}};
    struct ambience_effect *e = grids_effect(bog(), 60, 40, 7, set, 6);
    grids_steps(e, 30);
    CHECK(view(e)->bubbles_len > 0);
    int rising = 0;
    for (size_t i = 0; i < view(e)->bubbles_len; i++) {
        rising += view(e)->bubbles[i].row < 39 - 0.5;
    }
    CHECK(rising > 0);
    const struct ambience_grid *g = bog()->frame(e->self);
    CHECK(grids_count(g, 0, 0, g->w, g->h, grids_filled) > 0);
    ambience_effect_drop(e);
}

TEST(bubble_pop_at_surface_emits_ripple) {
    static const struct grids_setting set[] = {{"spawn", 1}, {"max", 6}, {"rise", 1.5},
                                               {"wobble", 0}, {"size", 1.5}, {"surface", 0.5}};
    struct ambience_effect *e = grids_effect(bog(), 40, 30, 11, set, 6);
    grids_steps(e, 80);
    CHECK(view(e)->ripples_len > 0);
    ambience_effect_drop(e);
}

TEST(trigger_event_and_snapshot_round_trip) {
    static const struct grids_setting set[] = {{"spawn", 1},  {"max", 8},       {"rise", 0.4},
                                               {"wobble", 0.3}, {"size", 1.5},  {"surface", 0.4},
                                               {"gush_dur", 20}, {"calm_dur", 40}, {"surge_dur", 30}};
    struct ambience_effect *b = grids_effect(bog(), 48, 32, 23, set, 9);
    grids_steps(b, 6);
    CHECK(bog()->trigger(b->self, STR("bubble-burst")));
    CHECK(bog()->trigger(b->self, STR("calm")));
    CHECK(bog()->trigger(b->self, STR("surge")));
    CHECK(!bog()->trigger(b->self, STR("nonsense")));
    CHECK(view(b)->gush_ticks > 0 && view(b)->calm_ticks > 0 && view(b)->surge_ticks > 0);

    struct ambience_effect *restored = grids_effect(bog(), 48, 32, 9, nullptr, 0);
    CHECK(grids_snapshot_round_trip(b, restored));
    EXPECT_EQ(view(restored)->tick, view(b)->tick);
    EXPECT_EQ(view(restored)->gush_ticks, view(b)->gush_ticks);
    EXPECT_EQ(view(restored)->calm_ticks, view(b)->calm_ticks);
    EXPECT_EQ(view(restored)->surge_ticks, view(b)->surge_ticks);
    EXPECT_EQ(view(restored)->bubbles_len, view(b)->bubbles_len);
    CHECK(ambience_grid_equal(bog()->frame(b->self), bog()->frame(restored->self)));
    grids_steps(b, 50);
    grids_steps(restored, 50);
    CHECK(ambience_grid_equal(bog()->frame(b->self), bog()->frame(restored->self)));
    ambience_effect_drop(b);
    ambience_effect_drop(restored);
}

// Nothing is painted before the first step (the Go's grid starts clean), and a persisted state
// waits for a step.
TEST(the_grid_is_painted_once_stale) {
    struct ambience_effect *e = grids_effect(bog(), 30, 20, 2, nullptr, 0);
    const struct ambience_grid *g = bog()->frame(e->self);
    EXPECT_EQ(grids_count(g, 0, 0, g->w, g->h, grids_filled), 0);
    grids_steps(e, 3);
    g = bog()->frame(e->self);
    EXPECT_EQ(grids_count(g, 0, 0, g->w, g->h, grids_filled), 600); // every cell

    struct ambience_effect *p = grids_effect(bog(), 30, 20, 4, nullptr, 0);
    CHECK(grids_persisted_round_trip(e, p));
    g = bog()->frame(p->self);
    EXPECT_EQ(grids_count(g, 0, 0, g->w, g->h, grids_filled), 0);
    grids_steps(e, 1);
    grids_steps(p, 1);
    CHECK(ambience_grid_equal(bog()->frame(e->self), bog()->frame(p->self)));
    ambience_effect_drop(e);
    ambience_effect_drop(p);
}

TEST(frames_hash_to_what_the_go_painted) {
    static const struct grids_setting schema[] = {{"depth_dim", 0.55}, {"mist", 0.28}, {"wobble", 1.2}};
    static const struct grids_setting busy[] = {{"gush_p", 0.01}, {"calm_p", 0.01}, {"surge_p", 0.01}, {"size", 3},
                                                {"max", 96},      {"spawn", 1},     {"mist", 1},       {"wobble", 3}};
    static const struct grids_setting shaped[] = {{"surface", 0.55}, {"lmin", 0.9},     {"lmax", 0.3}, {"water_hue", 0},
                                                  {"mist_hue", 0},   {"calm_mult", 2}, {"size", 2.5}, {"spawn", 1}};
    static const struct grids_setting fast[] = {{"rise", 0.5}, {"size", 2.2}, {"depth_dim", 1}, {"spawn", 1}, {"max", 96}};
    static const struct grids_case cases[] = {
        {0xfbbc5d8ac42c9dd7U, 1, nullptr, 0, nullptr, nullptr, 160, 80, 20, 0, 0},
        {0x6648e68a0fa35aa4U, 1, schema, 3, "bubble-burst", "surge", 320, 180, 900, 850, 880},
        {0x56da2d325e6a2c53U, 42, busy, 8, "calm", nullptr, 384, 216, 5000, 4980, 0},
        {0xa2180e314488aacaU, 7, shaped, 8, "bubble-burst", "calm", 97, 55, 3000, 2950, 2990},
        {0xf5653155b84c1cc0U, 3, fast, 5, "surge", nullptr, 1920, 1080, 600, 500, 0},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        EXPECT_EQ(grids_case_hash(bog(), &cases[i]), cases[i].hash);
    }
}
