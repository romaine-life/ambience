// Tetris (the Go's sim/tetris_test.go): the defaults, a piece settling, a full well ending the
// scene, the well restored from a snapshot and a persisted state, the triggers, and frames that
// hash to what the Go painted.
#include "grids.h"

static const struct ambience_effect_def *tetris(void) {
    return &ambience_tetris;
}

// The head of src/tetris.c's struct tetris, as far as the tests read it.
struct tetris_piece_view {
    uint8_t kind;
    int rotation, row, col;
    double hue;
    bool locking;
    int lock_tick;
};

struct tetris_view {
    int64_t tick;
    uint32_t seq_state;
    int board_w, board_h;
    uint8_t next_kind;
    int piece_index;
    int intro_ticks, intro_total, intro_first_wait;
    int ending_ticks, ending_total, ending_fade;
    int fall_timer, spawn_pause, lull_pause;
    bool has_active;
    struct tetris_piece_view active;
    uint8_t cells[768];
};

static const struct tetris_view *view(struct ambience_effect *e) {
    return e->self;
}

static double setting(struct ambience_effect *e, const char *key) {
    double v = -1; // what an unknown key reads as
    (void)ambience_settings_get(tetris()->knobs, tetris()->knob_count, tetris()->settings(e->self), str_from(key), &v);
    return v;
}

static bool any_settled(struct ambience_effect *e) {
    for (int i = 0; i < view(e)->board_w * view(e)->board_h; i++) {
        if (view(e)->cells[i] != 0) {
            return true;
        }
    }
    return false;
}

TEST(new_tetris_applies_defaults) {
    struct ambience_effect *e = ambience_effect_new(alloc_heap(), tetris(), 160, 80, 1, nullptr);
    EXPECT_EQ(setting(e, "board_w"), 10.0);
    EXPECT_EQ(setting(e, "board_h"), 20.0);
    EXPECT_EQ(setting(e, "fall_every"), 14.0);
    EXPECT_EQ(setting(e, "spawn_pause"), 18.0);
    EXPECT_EQ(setting(e, "intro_dur"), 60.0);
    EXPECT_EQ(setting(e, "ending_dur"), 80.0);
    EXPECT_EQ(setting(e, "ending_linger"), 60.0);
    ambience_effect_drop(e);
}

TEST(step_eventually_spawns_and_settles) {
    static const struct grids_setting set[] = {{"fall_every", 1}, {"spawn_pause", 1}, {"lock_delay", 1}, {"intro_first", 1}};
    struct ambience_effect *e = grids_effect(tetris(), 160, 80, 42, set, 4);
    bool settled = false;
    for (int i = 0; i < 600 && !settled; i++) {
        grids_steps(e, 1);
        settled = any_settled(e);
    }
    CHECK(settled);
    ambience_effect_drop(e);
}

TEST(lose_state_triggers_ending) {
    static const struct grids_setting set[] = {{"fall_every", 1}, {"fill_thresh", 0.05}}; // the first piece tips it
    struct ambience_effect *e = grids_effect(tetris(), 160, 80, 7, set, 2);
    bool ended = false;
    for (int i = 0; i < 800 && !ended; i++) {
        grids_steps(e, 1);
        ended = view(e)->ending_ticks > 0;
    }
    CHECK(ended);
    EXPECT_EQ(tetris()->lifecycle(e->self), ambience_lifecycle_ending);
    ambience_effect_drop(e);
}

// A spawn that cannot fit is the other way to lose: a well filled to the top.
TEST(a_blocked_spawn_ends_the_scene) {
    static const struct grids_setting set[] = {{"fall_every", 1}, {"spawn_pause", 1}, {"lock_delay", 1}, {"fill_thresh", 1}};
    struct ambience_effect *e = grids_effect(tetris(), 160, 80, 5, set, 4);
    bool ended = false;
    for (int i = 0; i < 20000 && !ended; i++) {
        grids_steps(e, 1);
        ended = view(e)->ending_ticks > 0;
    }
    CHECK(ended);
    CHECK(!view(e)->has_active);
    ambience_effect_drop(e);
}

TEST(snapshot_round_trip) {
    static const struct grids_setting set[] = {{"fall_every", 1}};
    struct ambience_effect *a = grids_effect(tetris(), 160, 80, 1234, set, 1);
    grids_steps(a, 80);
    struct ambience_effect *b = grids_effect(tetris(), 160, 80, 0, nullptr, 0);
    CHECK(grids_snapshot_round_trip(a, b));
    EXPECT_EQ(view(b)->tick, view(a)->tick);
    EXPECT_EQ(view(b)->piece_index, view(a)->piece_index);
    EXPECT_EQ(view(b)->next_kind, view(a)->next_kind);
    EXPECT_EQ(view(b)->seq_state, view(a)->seq_state);
    CHECK(memcmp(view(b)->cells, view(a)->cells, sizeof view(a)->cells) == 0);
    EXPECT_EQ(view(b)->has_active, view(a)->has_active);
    if (view(a)->has_active) {
        EXPECT_EQ(view(b)->active.kind, view(a)->active.kind);
        EXPECT_EQ(view(b)->active.row, view(a)->active.row);
        EXPECT_EQ(view(b)->active.col, view(a)->active.col);
        EXPECT_EQ(view(b)->active.rotation, view(a)->active.rotation);
    }
    CHECK(ambience_grid_equal(tetris()->frame(a->self), tetris()->frame(b->self)));
    grids_steps(a, 400);
    grids_steps(b, 400);
    CHECK(ambience_grid_equal(tetris()->frame(a->self), tetris()->frame(b->self)));
    ambience_effect_drop(a);
    ambience_effect_drop(b);
}

// The general generator travels too (the Go's state leaves it out), so a replica restored mid-scene
// draws the same debris when the well fills and starts over.
TEST(persisted_round_trip_keeps_a_smaller_well) {
    static const struct grids_setting set[] = {{"board_w", 6}, {"board_h", 12}, {"fall_every", 1}, {"intro_h", 0.5}};
    struct ambience_effect *a = grids_effect(tetris(), 120, 60, 77, set, 4);
    CHECK(tetris()->trigger(a->self, STR("intro")));
    grids_steps(a, 40);
    struct ambience_effect *b = grids_effect(tetris(), 120, 60, 3, set, 4);
    CHECK(grids_persisted_round_trip(a, b));
    EXPECT_EQ(view(b)->board_w, 6);
    EXPECT_EQ(view(b)->board_h, 12);
    CHECK(any_settled(b)); // the starting stack came over
    int restarts = 0;
    for (int i = 0; i < 900; i++) { // long enough to fill the well and start over
        bool ending = view(a)->ending_ticks > 0;
        grids_steps(a, 1);
        grids_steps(b, 1);
        restarts += ending && view(a)->ending_ticks == 0;
    }
    CHECK(restarts > 0);
    CHECK(ambience_grid_equal(tetris()->frame(a->self), tetris()->frame(b->self)));
    ambience_effect_drop(a);
    ambience_effect_drop(b);
}

TEST(trigger_events) {
    struct ambience_effect *e = grids_effect(tetris(), 160, 80, 1, nullptr, 0);
    CHECK(tetris()->trigger(e->self, STR("intro")));
    CHECK(tetris()->trigger(e->self, STR("lull")));
    CHECK(tetris()->trigger(e->self, STR("new-piece")));
    CHECK(view(e)->has_active);
    CHECK(tetris()->trigger(e->self, STR("ending")));
    CHECK(!tetris()->trigger(e->self, STR("does-not-exist")));
    CHECK(tetris()->log(e->self)->len >= 4);
    ambience_effect_drop(e);
}

TEST(frames_hash_to_what_the_go_painted) {
    static const struct grids_setting quick[] = {
        {"fall_every", 2}, {"spawn_pause", 3}, {"lock_delay", 2}, {"intro_first", 1}, {"hue_sp", 30}};
    static const struct grids_setting busy[] = {{"fall_every", 1}, {"spawn_pause", 1}, {"lock_delay", 1}, {"lull_p", 0.02},
                                                {"fill_thresh", 0.5}, {"board_w", 24}, {"board_h", 32}};
    static const struct grids_setting small[] = {{"intro_h", 0.6}, {"board_w", 6}, {"board_h", 10}, {"lmin", 0.9},
                                                 {"lmax", 0.3},    {"hue", 10},    {"fall_every", 3}};
    static const struct grids_setting stacked[] = {{"intro_h", 0.4}, {"hue_sp", 20}, {"fall_every", 1}, {"spawn_pause", 2}};
    static const struct grids_case cases[] = {
        {0x473648b2a892ae45U, 1, nullptr, 0, "new-piece", nullptr, 160, 80, 20, 5, 0},
        {0xc8bfc9bebc416225U, 1, quick, 5, "lull", "new-piece", 320, 180, 900, 400, 850},
        {0x747b753d21a09365U, 42, busy, 7, "intro", nullptr, 384, 216, 5000, 3000, 0},
        {0xcfdcb89a0fc8e895U, 7, small, 7, "intro", "ending", 97, 55, 3000, 5, 2990},
        {0xe1ba35a316e1f1e4U, 3, stacked, 4, "intro", "new-piece", 1920, 1080, 600, 1, 590},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        EXPECT_EQ(grids_case_hash(tetris(), &cases[i]), cases[i].hash);
    }
}
