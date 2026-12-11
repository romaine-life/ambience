// Pond (the Go's sim/pond_test.go): the schema's triggers, ducks swimming and the grid painted, a
// dive's ripple, triggers and a snapshot restored, a persisted state restored mid-ending, the
// ripple cap, a new flock on a changed count, and frames that hash to what the Go painted.
#include "grids.h"

static const struct ambience_effect_def *pond(void) {
    return &ambience_pond;
}

// The head of src/pond.c's struct pond, as far as the tests read it.
struct duck_view {
    double cx, cy, radius, angle, angular_vel, hue;
    int dive_left, dive_total;
};

struct ripple_view {
    double x, y, radius;
    int life, max_life;
};

struct pond_view {
    int64_t tick;
    int intro_ticks, intro_total;
    int ending_ticks, ending_total, ending_fade;
    int gust_ticks;
    double gust_gain;
    int calm_ticks;
    int duck_count;
    struct duck_view ducks[12];
    const struct ripple_view *ripples;
    size_t ripples_len;
};

static const struct pond_view *view(struct ambience_effect *e) {
    return e->self;
}

static bool fire(struct ambience_effect *e, const char *name) {
    return pond()->trigger(e->self, str_from(name));
}

static void same_pond(struct ambience_effect *a, struct ambience_effect *b) {
    const struct pond_view *x = view(a);
    const struct pond_view *y = view(b);
    EXPECT_EQ(y->tick, x->tick);
    EXPECT_EQ(y->ending_ticks, x->ending_ticks);
    EXPECT_EQ(y->gust_ticks, x->gust_ticks);
    EXPECT_EQ(y->gust_gain, x->gust_gain);
    EXPECT_EQ(y->calm_ticks, x->calm_ticks);
    EXPECT_EQ(y->duck_count, x->duck_count);
    for (int i = 0; i < x->duck_count && i < y->duck_count; i++) {
        EXPECT_EQ(y->ducks[i].angle, x->ducks[i].angle);
        EXPECT_EQ(y->ducks[i].dive_left, x->ducks[i].dive_left);
    }
    EXPECT_EQ(y->ripples_len, x->ripples_len);
    for (size_t i = 0; i < x->ripples_len && i < y->ripples_len; i++) {
        EXPECT_EQ(y->ripples[i].x, x->ripples[i].x);
        EXPECT_EQ(y->ripples[i].life, x->ripples[i].life);
    }
}

TEST(schema_contains_triggers) {
    EXPECT_STR_EQ(pond()->name, STR("pond"));
    CHECK(!pond()->ending_terminal);
    static const char *const want[] = {"intro", "ending", "dive", "quack", "gust", "calm"};
    for (size_t w = 0; w < sizeof want / sizeof want[0]; w++) {
        bool found = false;
        for (size_t k = 0; k < pond()->knob_count; k++) {
            found = found || str_eq(pond()->knobs[k].trigger, str_from(want[w]));
        }
        CHECK(found);
    }
}

TEST(step_advances_ducks_and_paints_grid) {
    static const struct grids_setting set[] = {{"duck_count", 3}, {"circle_min", 5}, {"circle_max", 9},
                                               {"swim_speed", 0.08}, {"waterline", 0.4}, {"wake_rate", 1}};
    struct ambience_effect *e = grids_effect(pond(), 80, 50, 11, set, 6);
    double start[3];
    for (int i = 0; i < 3; i++) {
        start[i] = view(e)->ducks[i].angle;
    }
    const struct ambience_grid *g = pond()->frame(e->self);
    EXPECT_EQ(grids_count(g, 0, 0, g->w, g->h, grids_filled), 0); // nothing painted before a step
    grids_steps(e, 40);
    EXPECT_EQ(view(e)->duck_count, 3);
    int moved = 0;
    for (int i = 0; i < 3; i++) {
        moved += view(e)->ducks[i].angle != start[i] ? 1 : 0;
    }
    CHECK(moved > 0);
    CHECK(view(e)->ripples_len > 0);
    g = pond()->frame(e->self);
    CHECK(grids_count(g, 0, 0, g->w, g->h, grids_filled) > 0);
    ambience_effect_drop(e);
}

TEST(dive_trigger_emits_ripple) {
    static const struct grids_setting set[] = {{"duck_count", 2}, {"dive_dur", 12}};
    struct ambience_effect *e = grids_effect(pond(), 60, 40, 17, set, 2);
    CHECK(fire(e, "dive"));
    CHECK(view(e)->ripples_len > 0);
    int diving = 0;
    for (int i = 0; i < view(e)->duck_count; i++) {
        diving += view(e)->ducks[i].dive_left > 0 ? 1 : 0;
    }
    EXPECT_EQ(diving, 1);
    CHECK(fire(e, "dive"));
    CHECK(fire(e, "dive")); // both under: accepted, nothing to do
    grids_steps(e, 30);
    for (int i = 0; i < view(e)->duck_count; i++) {
        EXPECT_EQ(view(e)->ducks[i].dive_left, 0);
    }
    ambience_effect_drop(e);
}

TEST(trigger_event_and_snapshot_round_trip) {
    static const struct grids_setting set[] = {{"duck_count", 2}, {"gust_dur", 30}, {"calm_dur", 40}, {"dive_dur", 18}};
    struct ambience_effect *src = grids_effect(pond(), 64, 40, 23, set, 4);
    grids_steps(src, 5);
    CHECK(fire(src, "gust"));
    CHECK(fire(src, "calm"));
    CHECK(fire(src, "quack"));
    CHECK(!fire(src, "nonsense"));
    CHECK(view(src)->gust_ticks > 0 && view(src)->calm_ticks > 0);
    struct ambience_effect *dst = grids_effect(pond(), 64, 40, 9, set, 4);
    CHECK(grids_snapshot_round_trip(src, dst));
    same_pond(src, dst);
    CHECK(ambience_grid_equal(pond()->frame(src->self), pond()->frame(dst->self)));
    grids_steps(src, 60);
    grids_steps(dst, 60);
    same_pond(src, dst);
    CHECK(ambience_grid_equal(pond()->frame(src->self), pond()->frame(dst->self)));
    ambience_effect_drop(src);
    ambience_effect_drop(dst);
}

// A persisted pond restored mid-ending settles and carries on the same way; it is painted at the
// next step, as in the Go.
TEST(persisted_round_trip_mid_ending) {
    static const struct grids_setting set[] = {{"ending_dur", 30}, {"ending_linger", 10}, {"quack_p", 0.02}};
    struct ambience_effect *src = grids_effect(pond(), 64, 40, 5, set, 3);
    grids_steps(src, 100);
    CHECK(fire(src, "ending"));
    grids_steps(src, 12);
    struct ambience_effect *dst = grids_effect(pond(), 64, 40, 2, set, 3);
    CHECK(grids_persisted_round_trip(src, dst));
    EXPECT_EQ(pond()->lifecycle(dst->self), ambience_lifecycle_ending);
    same_pond(src, dst);
    grids_steps(src, 50);
    grids_steps(dst, 50);
    EXPECT_EQ(pond()->lifecycle(dst->self), ambience_lifecycle_running);
    same_pond(src, dst);
    CHECK(ambience_grid_equal(pond()->frame(src->self), pond()->frame(dst->self)));
    ambience_effect_drop(src);
    ambience_effect_drop(dst);
}

// The pond keeps at most 240 ripples, dropping the oldest.
TEST(ripples_cap_at_240) {
    static const struct grids_setting set[] = {{"quack_burst", 6}, {"ripple_life", 80}};
    struct ambience_effect *e = grids_effect(pond(), 400, 60, 4, set, 2);
    for (int i = 0; i < 50; i++) {
        CHECK(fire(e, "quack"));
    }
    EXPECT_EQ(view(e)->ripples_len, 240U);
    EXPECT_EQ(view(e)->ripples[239].max_life, 80 + 5 * 4);
    ambience_effect_drop(e);
}

// A changed duck count hatches a new flock; a change elsewhere keeps the ducks.
TEST(configure_respawns_on_flock_change) {
    struct ambience_effect *e = grids_effect(pond(), 64, 40, 6, nullptr, 0);
    EXPECT_EQ(view(e)->duck_count, 3);
    double angle = view(e)->ducks[0].angle;
    static const struct grids_setting hue[] = {{"water_hue", 210}};
    struct ambience_effect *t = grids_effect(pond(), 64, 40, 6, hue, 1);
    pond()->configure(e->self, pond()->settings(t->self));
    EXPECT_EQ(view(e)->ducks[0].angle, angle);
    static const struct grids_setting more[] = {{"duck_count", 7}};
    struct ambience_effect *u = grids_effect(pond(), 64, 40, 6, more, 1);
    pond()->configure(e->self, pond()->settings(u->self));
    EXPECT_EQ(view(e)->duck_count, 7);
    ambience_effect_drop(u);
    ambience_effect_drop(t);
    ambience_effect_drop(e);
}

TEST(frames_hash_to_what_the_go_painted) {
    static const struct grids_setting busy[] = {{"dive_p", 0.01},     {"quack_p", 0.01},   {"gust_p", 0.004},
                                                {"calm_p", 0.004},    {"duck_count", 8},   {"hue_sp", 20}};
    static const struct grids_setting wavy[] = {{"waterline", 0.3}, {"wave_amp", 3},      {"wave_freq", 0.4},
                                                {"ripple_life", 80}, {"wake_rate", 1},    {"circle_max", 30},
                                                {"swim_speed", 0.2}, {"lmin", 0.9},       {"lmax", 0.2}};
    static const struct grids_setting settle[] = {{"ending_dur", 40},  {"ending_linger", 30}, {"ending_fade", 0.5},
                                                  {"calm_mult", 0.1},  {"gust_mult", 3}};
    static const struct grids_setting flock[] = {
        {"duck_count", 12}, {"quack_burst", 6}, {"dive_dur", 90}, {"quack_p", 0.02}};
    static const struct grids_case cases[] = {
        {0xf4befc834375095cU, 1, nullptr, 0, "quack", nullptr, 160, 80, 20, 2, 0},
        {0xfc19e80d04ad8c47U, 1, busy, 6, "dive", "gust", 320, 180, 900, 700, 850},
        {0x99e3fee7339032ffU, 42, wavy, 9, "intro", "quack", 384, 216, 5000, 4950, 4990},
        {0xe494bd8cfc6326ebU, 7, settle, 5, "ending", "calm", 97, 55, 3000, 2950, 2960},
        {0x4b92ff1c8e58d31dU, 3, flock, 4, "dive", "ending", 1920, 1080, 600, 100, 560},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        EXPECT_EQ(grids_case_hash(pond(), &cases[i]), cases[i].hash);
    }
}
