// Burning trees (the Go's sim/burning_trees_test.go): a tree catching and burning to ash, an intro
// regrowing the row, the schema's triggers, a snapshot and a persisted state restored, an ending
// starting the row over, the defaults the Go runs with, and frames that hash to what the Go
// painted.
#include "grids.h"

static const struct ambience_effect_def *burning_trees(void) {
    return &ambience_burning_trees;
}

// The head of src/burning_trees.c's struct burning_trees, as far as the tests read it.
struct bt_tree_view {
    uint8_t stage;
    int phase_left, phase_total;
};

struct bt_view {
    const struct bt_tree_view *trees;
    size_t count;
    int intro_ticks;
};

enum { alive, igniting, burning, ashing, ash };

static const struct bt_tree_view *trees(struct ambience_effect *e, size_t *count) {
    const struct bt_view *v = e->self;
    *count = v->count;
    return v->trees;
}

static int intro_ticks(struct ambience_effect *e) {
    return ((const struct bt_view *)e->self)->intro_ticks;
}

TEST(ignition_flow) {
    static const struct grids_setting set[] = {{"tree_count", 6}, {"ignite_dur", 4}, {"burn_dur", 6}, {"ash_dur", 3}};
    struct ambience_effect *e = grids_effect(burning_trees(), 160, 80, 1, set, 4);
    CHECK(burning_trees()->trigger(e->self, STR("ignite")));
    size_t n;
    const struct bt_tree_view *t = trees(e, &n);
    EXPECT_EQ(n, (size_t)6);
    int lit = -1;
    for (size_t i = 0; i < n; i++) {
        if (t[i].stage == igniting) {
            lit = (int)i;
            break;
        }
    }
    CHECK(lit >= 0);
    grids_steps(e, 30);
    t = trees(e, &n);
    EXPECT_EQ(t[lit].stage, ash);
    ambience_effect_drop(e);
}

TEST(intro_resets_row) {
    static const struct grids_setting set[] = {{"tree_count", 4}};
    struct ambience_effect *e = grids_effect(burning_trees(), 160, 80, 7, set, 1);
    CHECK(burning_trees()->trigger(e->self, STR("ignite")));
    CHECK(burning_trees()->trigger(e->self, STR("intro")));
    size_t n;
    const struct bt_tree_view *t = trees(e, &n);
    for (size_t i = 0; i < n; i++) {
        EXPECT_EQ(t[i].stage, alive);
    }
    CHECK(intro_ticks(e) > 0);
    EXPECT_EQ(burning_trees()->lifecycle(e->self), ambience_lifecycle_intro);
    ambience_effect_drop(e);
}

TEST(schema_contains_triggers) {
    EXPECT_STR_EQ(burning_trees()->name, STR("burning-trees"));
    static const char *const want[] = {"ignite", "flare", "lull", "intro", "ending"};
    for (size_t w = 0; w < sizeof want / sizeof want[0]; w++) {
        bool found = false;
        for (size_t k = 0; k < burning_trees()->knob_count; k++) {
            found = found || str_eq(burning_trees()->knobs[k].trigger, str_from(want[w]));
        }
        CHECK(found);
    }
    CHECK(!burning_trees()->trigger(nullptr, STR("gust")));
}

TEST(snapshot_and_persisted_restore) {
    static const struct grids_setting set[] = {{"spread_p", 0.05}, {"ignite_p", 0.01}, {"tree_count", 12}};
    struct ambience_effect *a = grids_effect(burning_trees(), 120, 60, 21, set, 3);
    CHECK(burning_trees()->trigger(a->self, STR("ignite")));
    CHECK(burning_trees()->trigger(a->self, STR("flare")));
    grids_steps(a, 140);
    struct ambience_effect *b = grids_effect(burning_trees(), 40, 30, 5, nullptr, 0);
    CHECK(grids_snapshot_round_trip(a, b));
    EXPECT_EQ(b->w, 120);
    struct ambience_effect *c = grids_effect(burning_trees(), 120, 60, 6, nullptr, 0);
    CHECK(grids_persisted_round_trip(a, c));
    grids_steps(a, 200);
    grids_steps(b, 200);
    grids_steps(c, 200);
    CHECK(ambience_grid_equal(burning_trees()->frame(a->self), burning_trees()->frame(b->self)));
    CHECK(ambience_grid_equal(burning_trees()->frame(a->self), burning_trees()->frame(c->self)));
    ambience_effect_drop(a);
    ambience_effect_drop(b);
    ambience_effect_drop(c);
}

TEST(an_ending_starts_the_row_over) {
    struct ambience_effect *e = grids_effect(burning_trees(), 80, 40, 3, nullptr, 0);
    CHECK(burning_trees()->trigger(e->self, STR("ignite")));
    CHECK(burning_trees()->trigger(e->self, STR("ending")));
    EXPECT_EQ(burning_trees()->lifecycle(e->self), ambience_lifecycle_ending);
    grids_steps(e, 110); // 80 fade and 30 linger
    EXPECT_EQ(burning_trees()->lifecycle(e->self), ambience_lifecycle_intro);
    EXPECT_EQ(intro_ticks(e), 60);
    size_t n;
    const struct bt_tree_view *t = trees(e, &n);
    for (size_t i = 0; i < n; i++) {
        EXPECT_EQ(t[i].stage, alive);
    }
    ambience_effect_drop(e);
}

// With no settings it runs as the Go runs an empty config: the fire never spreads, though the
// schema's default (what the panel and the scenes go by) says 0.012.
TEST(no_settings_run_as_the_gos_empty_config) {
    struct ambience_effect *e = ambience_effect_new(alloc_heap(), burning_trees(), 80, 40, 1, nullptr);
    double spread = -1;
    CHECK(ambience_settings_get(burning_trees()->knobs, burning_trees()->knob_count, burning_trees()->settings(e->self),
                                STR("spread_p"), &spread));
    EXPECT_EQ(spread, 0.0);
    double count = 0;
    CHECK(ambience_settings_get(burning_trees()->knobs, burning_trees()->knob_count, burning_trees()->settings(e->self),
                                STR("tree_count"), &count));
    EXPECT_EQ(count, 9.0);
    for (size_t k = 0; k < burning_trees()->knob_count; k++) {
        if (str_eq(burning_trees()->knobs[k].key, STR("spread_p"))) {
            EXPECT_EQ(burning_trees()->knobs[k].def, 0.012);
        }
    }
    ambience_effect_drop(e);
}

TEST(frames_hash_to_what_the_go_painted) {
    static const struct grids_setting spread[] = {{"spread_p", 0.05}, {"ignite_p", 0.01}};
    static const struct grids_setting busy[] = {
        {"ignite_p", 0.005}, {"flare_p", 0.01}, {"lull_p", 0.01}, {"spread_p", 0.03}, {"hue_sp", 20}};
    static const struct grids_setting shaped[] = {
        {"tree_count", 24}, {"tree_width", 14}, {"tree_min_h", 30}, {"tree_max_h", 4}, {"baseline", 0.5}, {"lmin", 0.9},
        {"lmax", 0.3},      {"canopy_hue", 0},  {"flame_hue", 0},   {"ignite_p", 0.02}, {"spread_p", 0.06}};
    static const struct grids_setting few[] = {{"tree_count", 3}, {"ignite_p", 0.02}, {"hue_sp", 40}};
    static const struct grids_case cases[] = {
        {0x46eeedd76d8ca43dU, 1, nullptr, 0, "ignite", nullptr, 160, 80, 20, 5, 0},
        {0xd787e03815850a86U, 1, spread, 2, "ignite", "flare", 320, 180, 600, 10, 300},
        {0x62ec029af933affeU, 42, busy, 5, "ending", nullptr, 384, 216, 5000, 4900, 0},
        {0xf03f4062e4d84e40U, 7, shaped, 11, "ending", "ignite", 97, 55, 3000, 2800, 2950},
        {0x1d41b40c75fdf06eU, 3, few, 3, "intro", "ignite", 1920, 1080, 600, 100, 500},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        EXPECT_EQ(grids_case_hash(burning_trees(), &cases[i]), cases[i].hash);
    }
}
