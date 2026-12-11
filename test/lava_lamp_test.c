// Lava lamp (the Go's sim/lava_lamp_test.go): the schema's triggers, a blob rising and flattening
// at the top, a small frame showing the bottle, glow and blobs, blobs splitting and merging, a
// snapshot and a persisted state restored (a small bottle's small blobs kept small), an ending that
// holds every blob on the base, and frames that hash to what the Go painted.
#include "grids.h"

static const struct ambience_effect_def *lamp(void) {
    return &ambience_lava_lamp;
}

// The head of src/lava_lamp.c's struct lava_lamp, as far as the tests read it.
enum : uint8_t { base, rising, falling, surface };

struct blob_view {
    int id;
    double x, y, vx, vy, r;
    uint8_t mode;
    double phase;
    int rest_ticks, surface_ticks;
    double hue_offset;
    int age;
};

struct lamp_view {
    int64_t tick;
    int intro_ticks, intro_total;
    bool intro_first_launched;
    int ending_ticks, ending_total;
    bool ended;
    int quiet_ticks;
    int next_id;
    size_t blobs_len;
    struct blob_view blobs[9];
};

static const struct lamp_view *view(struct ambience_effect *e) {
    return e->self;
}

static bool fire(struct ambience_effect *e, const char *name) {
    return lamp()->trigger(e->self, str_from(name));
}

static int count_in(struct ambience_effect *e, uint8_t mode) {
    int n = 0;
    for (size_t i = 0; i < view(e)->blobs_len; i++) {
        n += view(e)->blobs[i].mode == mode ? 1 : 0;
    }
    return n;
}

static void same_lamp(struct ambience_effect *a, struct ambience_effect *b) {
    const struct lamp_view *x = view(a);
    const struct lamp_view *y = view(b);
    EXPECT_EQ(y->tick, x->tick);
    EXPECT_EQ(y->intro_ticks, x->intro_ticks);
    EXPECT_EQ(y->intro_first_launched, x->intro_first_launched);
    EXPECT_EQ(y->ending_ticks, x->ending_ticks);
    EXPECT_EQ(y->ended, x->ended);
    EXPECT_EQ(y->quiet_ticks, x->quiet_ticks);
    EXPECT_EQ(y->next_id, x->next_id);
    EXPECT_EQ(y->blobs_len, x->blobs_len);
    for (size_t i = 0; i < x->blobs_len && i < y->blobs_len; i++) {
        EXPECT_EQ(y->blobs[i].id, x->blobs[i].id);
        EXPECT_EQ(y->blobs[i].mode, x->blobs[i].mode);
        EXPECT_EQ(y->blobs[i].x, x->blobs[i].x);
        EXPECT_EQ(y->blobs[i].y, x->blobs[i].y);
        EXPECT_EQ(y->blobs[i].r, x->blobs[i].r);
        EXPECT_EQ(y->blobs[i].rest_ticks, x->blobs[i].rest_ticks);
    }
    CHECK(ambience_grid_equal(lamp()->frame(a->self), lamp()->frame(b->self)));
}

static bool bottle_pixel(const struct ambience_pixel *p) {
    return p->filled && grids_brightness(p) > 28 && grids_brightness(p) < 150;
}

static bool warm_pixel(const struct ambience_pixel *p) {
    return p->filled && p->c.r > 95 && p->c.g > 28 && p->c.r > p->c.b + 35;
}

static bool blob_pixel(const struct ambience_pixel *p) {
    return p->filled && p->c.r > 85 && p->c.r > p->c.g + 12 && p->c.r > p->c.b + 25;
}

TEST(schema_contains_triggers) {
    EXPECT_STR_EQ(lamp()->name, STR("lava-lamp"));
    CHECK(lamp()->ending_terminal);
    static const char *const want[] = {"intro",      "ending",      "blob-rise", "blob-merge",
                                       "blob-split", "surface-pop", "quiet-flow"};
    for (size_t w = 0; w < sizeof want / sizeof want[0]; w++) {
        bool found = false;
        for (size_t k = 0; k < lamp()->knob_count; k++) {
            found = found || str_eq(lamp()->knobs[k].trigger, str_from(want[w]));
        }
        CHECK(found);
    }
}

TEST(blob_rise_and_surface_pop) {
    static const struct grids_setting set[] = {{"min_blobs", 3}, {"max_blobs", 4}};
    struct ambience_effect *e = grids_effect(lamp(), 120, 70, 1, set, 2);
    CHECK(fire(e, "blob-rise"));
    CHECK(count_in(e, rising) > 0);
    CHECK(fire(e, "surface-pop"));
    CHECK(count_in(e, surface) > 0);
    ambience_effect_drop(e);
}

// The bottle 48 x 28: centre 24.96, top 1.96, bottom 24.64, body 8.4.
TEST(low_resolution_frame_shows_bottle_glow_and_blobs) {
    static const struct grids_setting set[] = {{"min_blobs", 3}, {"max_blobs", 5}};
    struct ambience_effect *e = grids_effect(lamp(), 48, 28, 2, set, 2);
    grids_steps(e, 12);
    const struct ambience_grid *g = lamp()->frame(e->self);
    int x0 = 12;
    int x1 = 38;
    CHECK(grids_count(g, x0, 1 - 2, x1, 24 + 4, bottle_pixel) >= 180);
    CHECK(grids_count(g, x0, 24 - 5, x1, 28, warm_pixel) >= 22);
    CHECK(grids_count(g, x0, 1, x1, 24, blob_pixel) >= 40);
    CHECK(count_in(e, rising) + count_in(e, falling) + count_in(e, surface) >= 2);
    ambience_effect_drop(e);
}

// A large moving blob splits in two, and the two closest blobs become one.
TEST(split_and_merge) {
    static const struct grids_setting set[] = {
        {"min_blobs", 3}, {"max_blobs", 6}, {"blob_min", 9}, {"blob_max", 14}, {"split_min", 6}};
    struct ambience_effect *e = grids_effect(lamp(), 320, 180, 4, set, 5);
    CHECK(fire(e, "blob-rise"));
    size_t before = view(e)->blobs_len;
    CHECK(fire(e, "blob-split"));
    EXPECT_EQ(view(e)->blobs_len, before + 1);
    CHECK(fire(e, "blob-merge"));
    EXPECT_EQ(view(e)->blobs_len, before);
    ambience_effect_drop(e);
}

// A full lamp takes no split, and a split with no large moving blob is logged and skipped.
TEST(split_skipped_when_full_or_small) {
    static const struct grids_setting set[] = {{"min_blobs", 3}, {"max_blobs", 3}, {"split_min", 16}};
    struct ambience_effect *e = grids_effect(lamp(), 120, 70, 6, set, 3);
    size_t before = view(e)->blobs_len;
    size_t logged = lamp()->log(e->self)->len;
    CHECK(fire(e, "blob-split"));
    EXPECT_EQ(view(e)->blobs_len, before);
    CHECK(lamp()->log(e->self)->len > logged);
    ambience_effect_drop(e);
}

static const struct grids_setting quiet_set[] = {{"min_blobs", 3}, {"max_blobs", 5}};

TEST(snapshot_round_trip) {
    struct ambience_effect *a = grids_effect(lamp(), 96, 54, 0x5151, quiet_set, 2);
    CHECK(fire(a, "blob-rise"));
    CHECK(fire(a, "quiet-flow"));
    grids_steps(a, 30);
    CHECK(!fire(a, "nonsense"));
    struct ambience_effect *b = grids_effect(lamp(), 96, 54, 999, quiet_set, 2);
    CHECK(grids_snapshot_round_trip(a, b));
    same_lamp(a, b);
    for (int i = 0; i < 40; i++) {
        grids_steps(a, 1);
        grids_steps(b, 1);
    }
    same_lamp(a, b);
    ambience_effect_drop(a);
    ambience_effect_drop(b);
}

// A small bottle's new blobs are under blob_min; restored, they stay that small (the Go's restore
// raised them to blob_min).
TEST(small_bottle_round_trip_keeps_small_blobs) {
    struct ambience_effect *a = grids_effect(lamp(), 48, 27, 11, nullptr, 0);
    CHECK(fire(a, "intro"));
    grids_steps(a, 20);
    const struct settings_view {
        int intro_dur, intro_first, ending_dur, ending_settle;
        double ending_glow;
        int min_blobs, max_blobs;
        double blob_min;
    } *s = lamp()->settings(a->self);
    CHECK(view(a)->blobs[0].r < s->blob_min);
    struct ambience_effect *b = grids_effect(lamp(), 16, 9, 2, nullptr, 0);
    CHECK(grids_snapshot_round_trip(a, b));
    same_lamp(a, b);
    grids_steps(a, 30);
    grids_steps(b, 30);
    same_lamp(a, b);
    ambience_effect_drop(a);
    ambience_effect_drop(b);
}

// A persisted lamp restored mid-ending cools and settles the same way.
TEST(persisted_round_trip_mid_ending) {
    static const struct grids_setting set[] = {{"ending_dur", 40}, {"ending_settle", 40}, {"min_blobs", 4}};
    struct ambience_effect *a = grids_effect(lamp(), 96, 54, 3, set, 3);
    grids_steps(a, 200);
    CHECK(fire(a, "ending"));
    grids_steps(a, 10);
    struct ambience_effect *b = grids_effect(lamp(), 96, 54, 8, set, 3);
    CHECK(grids_persisted_round_trip(a, b));
    EXPECT_EQ(lamp()->lifecycle(b->self), ambience_lifecycle_ending);
    same_lamp(a, b);
    grids_steps(a, 80);
    grids_steps(b, 80);
    EXPECT_EQ(lamp()->lifecycle(b->self), ambience_lifecycle_ended);
    same_lamp(a, b);
    ambience_effect_drop(a);
    ambience_effect_drop(b);
}

TEST(ending_holds_settled_base) {
    static const struct grids_setting set[] = {
        {"min_blobs", 3}, {"max_blobs", 3}, {"ending_dur", 8}, {"ending_settle", 8}};
    struct ambience_effect *e = grids_effect(lamp(), 120, 70, 7, set, 4);
    CHECK(fire(e, "blob-rise"));
    grids_steps(e, 10);
    CHECK(fire(e, "ending"));
    grids_steps(e, 40);
    EXPECT_EQ(lamp()->lifecycle(e->self), ambience_lifecycle_ended);
    EXPECT_EQ(count_in(e, base), (int)view(e)->blobs_len);
    for (int i = 0; i < 25; i++) {
        grids_steps(e, 1);
        EXPECT_EQ(lamp()->lifecycle(e->self), ambience_lifecycle_ended);
    }
    EXPECT_EQ(count_in(e, base), (int)view(e)->blobs_len);
    CHECK(fire(e, "intro"));
    EXPECT_EQ(lamp()->lifecycle(e->self), ambience_lifecycle_intro);
    ambience_effect_drop(e);
}

TEST(frames_hash_to_what_the_go_painted) {
    static const struct grids_setting busy[] = {{"blob_rise_p", 0.002},   {"merge_p", 0.0015},
                                                {"split_p", 0.0015},      {"surface_pop_p", 0.001},
                                                {"quiet_flow_p", 0.0008}};
    static const struct grids_setting green[] = {{"hue", 120},     {"hue_sp", 34},    {"sat", 0.5},
                                                 {"min_blobs", 6}, {"max_blobs", 8},  {"blob_min", 7},
                                                 {"blob_max", 15}, {"split_min", 6},  {"rise", 0.16},
                                                 {"fall", 0.13},   {"drift", 0.45}};
    static const struct grids_setting cool[] = {{"ending_dur", 40},
                                                {"ending_settle", 40},
                                                {"ending_glow", 0.3},
                                                {"detach_every", 80},
                                                {"surface_hold", 12}};
    static const struct grids_setting warm[] = {
        {"intro_dur", 200}, {"intro_first", 10}, {"merge_dist", 1.35}, {"viscosity", 0.12}};
    static const struct grids_case cases[] = {
        {0xc801c23a69800b30U, 1, nullptr, 0, "blob-rise", nullptr, 160, 80, 20, 2, 0},
        {0xe9ea090f9d5de40eU, 1, busy, 5, "blob-merge", "blob-split", 320, 180, 900, 700, 850},
        {0xf9418b2bf94aca06U, 42, green, 11, "intro", "surface-pop", 384, 216, 5000, 4950, 4990},
        {0xd09fb8b34f88669aU, 7, cool, 5, "quiet-flow", "ending", 97, 55, 3000, 2900, 2950},
        {0xea9977921dc7ce10U, 3, warm, 4, "intro", "ending", 1920, 1080, 600, 50, 560},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        EXPECT_EQ(grids_case_hash(lamp(), &cases[i]), cases[i].hash);
    }
}
