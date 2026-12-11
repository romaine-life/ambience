// Dust (the Go's sim/dust_test.go): defaults filled in, a step painting the grid, a snapshot and a
// persisted state restored, drift carrying the motes in the air, a frame painted only when stale,
// and frames that hash to what the Go painted.
#include "grids.h"

static const struct ambience_effect_def *dust(void) {
    return &ambience_dust;
}

// The head of src/dust.c's struct dust, as far as the tests read it.
struct mote_view {
    double row, col, v_row, v_col;
    int life, max_life, trail;
    struct ambience_rgba color;
    bool background;
};

struct dust_view {
    int64_t tick;
    int gust_ticks, calm_ticks;
    double gust_center, gust_push;
    int intro_ticks, intro_total;
    int ending_ticks, ending_total, ending_fade;
    const struct mote_view *motes;
    size_t motes_len;
};

static const struct dust_view *view(struct ambience_effect *e) {
    return e->self;
}

static double setting(struct ambience_effect *e, const char *key) {
    double v = -1;
    (void)ambience_settings_get(dust()->knobs, dust()->knob_count, dust()->settings(e->self), str_from(key), &v);
    return v;
}

TEST(new_dust_applies_defaults) {
    struct ambience_effect *e = grids_effect(dust(), 24, 14, 1, nullptr, 0);
    EXPECT_EQ(setting(e, "drift"), 0.45);
    EXPECT_EQ(setting(e, "spawn"), 4);
    EXPECT_EQ(setting(e, "max"), 56);
    EXPECT_EQ(setting(e, "gust_dur"), 50);
    EXPECT_EQ(setting(e, "gust_front"), 18);
    EXPECT_EQ(setting(e, "intro_haze"), 0.12);
    EXPECT_EQ(setting(e, "ending_linger"), 20);
    EXPECT_EQ(setting(e, "gust_p"), 0); // a knob the Go leaves at zero
    ambience_effect_drop(e);
}

static const struct grids_setting busy[] = {
    {"spawn", 1}, {"burst", 2}, {"max", 16}, {"gust_p", 0}, {"calm_p", 0}};

TEST(step_paints_grid) {
    struct ambience_effect *e = grids_effect(dust(), 40, 20, 1, busy, 5);
    grids_steps(e, 8);
    CHECK(view(e)->motes_len > 0);
    const struct ambience_grid *g = dust()->frame(e->self);
    CHECK(grids_count(g, 0, 0, g->w, g->h, grids_filled) > 0);
    ambience_effect_drop(e);
}

static void same_dust(struct ambience_effect *a, struct ambience_effect *b) {
    EXPECT_EQ(view(b)->tick, view(a)->tick);
    EXPECT_EQ(view(b)->gust_ticks, view(a)->gust_ticks);
    EXPECT_EQ(view(b)->gust_push, view(a)->gust_push);
    EXPECT_EQ(view(b)->intro_ticks, view(a)->intro_ticks);
    EXPECT_EQ(view(b)->ending_ticks, view(a)->ending_ticks);
    EXPECT_EQ(view(b)->motes_len, view(a)->motes_len);
    for (size_t i = 0; i < view(a)->motes_len && i < view(b)->motes_len; i++) {
        EXPECT_EQ(view(b)->motes[i].col, view(a)->motes[i].col);
        EXPECT_EQ(view(b)->motes[i].v_row, view(a)->motes[i].v_row);
        EXPECT_EQ(view(b)->motes[i].life, view(a)->motes[i].life);
        EXPECT_EQ(view(b)->motes[i].color.g, view(a)->motes[i].color.g);
        EXPECT_EQ(view(b)->motes[i].background, view(a)->motes[i].background);
    }
}

TEST(snapshot_restore_round_trip) {
    static const struct grids_setting set[] = {{"spawn", 1}, {"burst", 2}, {"max", 18}, {"gust_p", 0}, {"calm_p", 0}};
    struct ambience_effect *src = grids_effect(dust(), 48, 24, 42, set, 5);
    grids_steps(src, 6);
    CHECK(dust()->trigger(src->self, STR("intro")));
    grids_steps(src, 1);
    struct ambience_effect *dst = grids_effect(dust(), 48, 24, 9, nullptr, 0);
    CHECK(grids_snapshot_round_trip(src, dst));
    same_dust(src, dst);
    CHECK(ambience_grid_equal(dust()->frame(src->self), dust()->frame(dst->self)));
    grids_steps(src, 120);
    grids_steps(dst, 120);
    same_dust(src, dst);
    CHECK(ambience_grid_equal(dust()->frame(src->self), dust()->frame(dst->self)));
    ambience_effect_drop(src);
    ambience_effect_drop(dst);
}

// A persisted state restored mid-ending is painted on the next frame, before any step.
TEST(persisted_round_trip_mid_ending) {
    static const struct grids_setting set[] = {{"gust_p", 0.02}, {"calm_p", 0.02}, {"drift", -0.9}};
    struct ambience_effect *src = grids_effect(dust(), 64, 32, 5, set, 3);
    grids_steps(src, 200);
    CHECK(dust()->trigger(src->self, STR("ending")));
    grids_steps(src, 30);
    struct ambience_effect *dst = grids_effect(dust(), 64, 32, 1, nullptr, 0);
    CHECK(grids_persisted_round_trip(src, dst));
    EXPECT_EQ(dust()->lifecycle(dst->self), ambience_lifecycle_ending);
    CHECK(ambience_grid_equal(dust()->frame(src->self), dust()->frame(dst->self)));
    grids_steps(src, 100);
    grids_steps(dst, 100);
    EXPECT_EQ(dust()->lifecycle(dst->self), ambience_lifecycle_running);
    same_dust(src, dst);
    CHECK(ambience_grid_equal(dust()->frame(src->self), dust()->frame(dst->self)));
    ambience_effect_drop(src);
    ambience_effect_drop(dst);
}

// A new drift moves the motes already in the air by the change, less in the background layer.
TEST(drift_carries_the_motes_in_the_air) {
    struct ambience_effect *e = grids_effect(dust(), 40, 20, 3, busy, 5);
    grids_steps(e, 20);
    CHECK(view(e)->motes_len > 0);
    double before = view(e)->motes[0].v_col;
    bool bg = view(e)->motes[0].background;
    static const struct grids_setting faster[] = {{"spawn", 1}, {"burst", 2}, {"max", 16}, {"drift", 1.45}};
    struct ambience_effect *t = grids_effect(dust(), 40, 20, 3, faster, 4);
    dust()->configure(e->self, dust()->settings(t->self));
    EXPECT_EQ(view(e)->motes[0].v_col, before + (1.45 - 0.45) * (bg ? 0.72 : 1.0));
    ambience_effect_drop(t);
    ambience_effect_drop(e);
}

// Nothing is painted before the first step (the Go's grid starts clean), and a frame repaints
// only after a step.
TEST(the_grid_is_painted_once_stale) {
    struct ambience_effect *e = grids_effect(dust(), 30, 20, 2, busy, 5);
    const struct ambience_grid *g = dust()->frame(e->self);
    EXPECT_EQ(grids_count(g, 0, 0, g->w, g->h, grids_filled), 0);
    grids_steps(e, 10);
    g = dust()->frame(e->self);
    int painted = grids_count(g, 0, 0, g->w, g->h, grids_filled);
    CHECK(painted > 0);
    EXPECT_EQ(grids_count(dust()->frame(e->self), 0, 0, g->w, g->h, grids_filled), painted);
    ambience_effect_drop(e);
}

TEST(triggers) {
    struct ambience_effect *e = grids_effect(dust(), 40, 20, 4, nullptr, 0);
    CHECK(dust()->trigger(e->self, STR("gust")));
    CHECK(view(e)->gust_ticks > 0 && view(e)->gust_push != 0);
    CHECK(dust()->trigger(e->self, STR("calm")));
    CHECK(view(e)->calm_ticks > 0);
    CHECK(dust()->trigger(e->self, STR("intro")));
    EXPECT_EQ(dust()->lifecycle(e->self), ambience_lifecycle_intro);
    EXPECT_EQ(view(e)->calm_ticks, 0);
    CHECK(dust()->trigger(e->self, STR("ending")));
    EXPECT_EQ(dust()->lifecycle(e->self), ambience_lifecycle_ending);
    EXPECT_EQ(view(e)->ending_total, 80); // 60 fading and 20 lingering
    CHECK(!dust()->trigger(e->self, STR("nope")));
    ambience_effect_drop(e);
}

TEST(frames_hash_to_what_the_go_painted) {
    static const struct grids_setting thick[] = {{"gust_p", 0.01}, {"calm_p", 0.01}, {"spawn", 1}, {"burst", 6},
                                                 {"max", 160},     {"trail", 8},     {"fade", 1.4}};
    static const struct grids_setting west[] = {{"drift", -1.8}, {"wander", 1},  {"layers", 1}, {"hue", 70},
                                                {"hue_sp", 40},  {"lmin", 0.9},  {"lmax", 0.2}, {"gust_front", 60}};
    static const struct grids_setting still[] = {{"drift", 0.01},       {"intro_dur", 30}, {"ending_linger", 5},
                                                 {"ending_residue", 0.5}, {"gust_p", 0.02}, {"gust_mult", 4}};
    static const struct grids_setting wide[] = {{"spawn", 1}, {"burst", 8}, {"max", 400}, {"gust_p", 0.02}, {"lbal", 0.9}};
    static const struct grids_case cases[] = {
        {0xa9f0efcc21cf7a7aU, 1, nullptr, 0, "gust", nullptr, 160, 80, 20, 5, 0},
        {0x50db3194ea59e875U, 1, thick, 7, "calm", "gust", 320, 180, 900, 850, 880},
        {0x28d50a2764048493U, 42, west, 8, "intro", "ending", 384, 216, 5000, 4900, 4960},
        {0x42facf3da74d350dU, 7, still, 6, "ending", "intro", 97, 55, 3000, 2950, 2990},
        {0x0fb817e1769e4fe2U, 3, wide, 5, "intro", "gust", 1920, 1080, 600, 100, 590},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        EXPECT_EQ(grids_case_hash(dust(), &cases[i]), cases[i].hash);
    }
}
