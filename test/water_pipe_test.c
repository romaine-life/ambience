// Water pipe (the Go's sim/water_pipe_test.go): defaults applied, a steady pour painting and
// filling the basin, an overflowing pool spilling runoff, a dry-up slowing the pour, a snapshot and
// a persisted state restored, an ending draining toward its residue, and frames that hash to what
// the Go painted.
#include "grids.h"

static const struct ambience_effect_def *pipe(void) {
    return &ambience_water_pipe;
}

// The head of src/water_pipe.c's struct water_pipe, as far as the tests read it.
struct pipe_view {
    int64_t tick;
    int surge_ticks, dry_ticks;
    int intro_ticks, intro_total;
    int ending_ticks, ending_total, ending_fade;
    int ripple_cooldown;
    double fill;
    const void *droplets;
    size_t droplets_len, droplets_cap;
    const void *ripples;
    size_t ripples_len, ripples_cap;
    const void *runoff;
    size_t runoff_len, runoff_cap;
};

// The head of src/water_pipe.c's struct wp_settings, as far as the tests read it.
struct settings_view {
    int intro_dur;
    double intro_drip, intro_fill;
    int ending_dur, ending_linger;
    double ending_residue;
    double pipe_x, pipe_y, pipe_width, stream_width;
    double basin_y, basin_span, basin_depth, wall_thick;
};

static struct pipe_view *view(struct ambience_effect *e) {
    return e->self;
}

static bool fire(struct ambience_effect *e, const char *name) {
    return pipe()->trigger(e->self, str_from(name));
}

static void same_pipe(struct ambience_effect *a, struct ambience_effect *b) {
    const struct pipe_view *x = view(a);
    const struct pipe_view *y = view(b);
    EXPECT_EQ(y->tick, x->tick);
    EXPECT_EQ(y->surge_ticks, x->surge_ticks);
    EXPECT_EQ(y->dry_ticks, x->dry_ticks);
    EXPECT_EQ(y->intro_ticks, x->intro_ticks);
    EXPECT_EQ(y->ending_ticks, x->ending_ticks);
    EXPECT_EQ(y->ending_fade, x->ending_fade);
    EXPECT_EQ(y->ripple_cooldown, x->ripple_cooldown);
    EXPECT_EQ(y->fill, x->fill);
    EXPECT_EQ(y->droplets_len, x->droplets_len);
    EXPECT_EQ(y->ripples_len, x->ripples_len);
    EXPECT_EQ(y->runoff_len, x->runoff_len);
}

TEST(new_water_pipe_applies_defaults) {
    struct ambience_effect *e = grids_effect(pipe(), 80, 50, 1, nullptr, 0);
    CHECK(!pipe()->ending_terminal);
    const struct settings_view *s = pipe()->settings(e->self);
    CHECK(s->pipe_width > 0 && s->stream_width > 0);
    CHECK(s->basin_y > 0 && s->basin_span > 0 && s->basin_depth > 0);
    ambience_effect_drop(e);
}

TEST(step_paints_grid_and_fills) {
    static const struct grids_setting set[] = {{"inflow", 2}, {"basin_depth", 6}};
    struct ambience_effect *e = grids_effect(pipe(), 96, 56, 1, set, 2);
    grids_steps(e, 30);
    const struct ambience_grid *g = pipe()->frame(e->self);
    CHECK(grids_count(g, 0, 0, g->w, g->h, grids_filled) > 0);
    CHECK(view(e)->fill > 0);
    ambience_effect_drop(e);
}

TEST(overflow_spawns_runoff) {
    static const struct grids_setting set[] = {{"inflow", 3}, {"basin_depth", 4}};
    struct ambience_effect *e = grids_effect(pipe(), 96, 56, 7, set, 2);
    view(e)->fill = 1.2;
    bool saw = false;
    for (int i = 0; i < 60 && !saw; i++) {
        grids_steps(e, 1);
        saw = view(e)->runoff_len > 0;
    }
    CHECK(saw);
    ambience_effect_drop(e);
}

// The fill rises by the pour each tick (with no drain), so a dry-up shows as a smaller rise.
TEST(dry_up_reduces_flow) {
    static const struct grids_setting set[] = {{"inflow", 1}, {"dry_mult", 0.1}, {"dry_dur", 40}};
    struct ambience_effect *e = grids_effect(pipe(), 80, 48, 3, set, 3);
    grids_steps(e, 1);
    double before = view(e)->fill;
    grids_steps(e, 1);
    double baseline = view(e)->fill - before;
    CHECK(fire(e, "dry-up"));
    before = view(e)->fill;
    grids_steps(e, 1);
    CHECK(view(e)->fill - before < baseline);
    ambience_effect_drop(e);
}

// A restored snapshot is painted at once and goes on the same way.
TEST(snapshot_round_trip) {
    static const struct grids_setting set[] = {{"inflow", 1.5}, {"splatter_p", 1}};
    struct ambience_effect *a = grids_effect(pipe(), 80, 48, 42, set, 2);
    grids_steps(a, 12);
    CHECK(fire(a, "surge"));
    CHECK(fire(a, "intro"));
    grids_steps(a, 5);
    CHECK(!fire(a, "nonsense"));
    struct ambience_effect *b = grids_effect(pipe(), 80, 48, 9, set, 2);
    CHECK(grids_snapshot_round_trip(a, b));
    same_pipe(a, b);
    CHECK(ambience_grid_equal(pipe()->frame(a->self), pipe()->frame(b->self)));
    grids_steps(a, 40);
    grids_steps(b, 40);
    same_pipe(a, b);
    CHECK(ambience_grid_equal(pipe()->frame(a->self), pipe()->frame(b->self)));
    ambience_effect_drop(a);
    ambience_effect_drop(b);
}

// An overflowing pool persisted mid-ending is painted at the next step, and drains the same way.
TEST(persisted_round_trip_mid_ending) {
    static const struct grids_setting set[] = {{"ending_dur", 30}, {"ending_linger", 20}, {"inflow", 3}};
    struct ambience_effect *a = grids_effect(pipe(), 80, 48, 5, set, 3);
    grids_steps(a, 150);
    CHECK(view(a)->runoff_len > 0);
    CHECK(fire(a, "ending"));
    grids_steps(a, 10);
    struct ambience_effect *b = grids_effect(pipe(), 80, 48, 2, set, 3);
    CHECK(grids_persisted_round_trip(a, b));
    EXPECT_EQ(pipe()->lifecycle(b->self), ambience_lifecycle_ending);
    same_pipe(a, b);
    const struct ambience_grid *g = pipe()->frame(b->self);
    EXPECT_EQ(grids_count(g, 0, 0, g->w, g->h, grids_filled), 0);
    grids_steps(a, 50);
    grids_steps(b, 50);
    EXPECT_EQ(pipe()->lifecycle(b->self), ambience_lifecycle_running);
    same_pipe(a, b);
    CHECK(ambience_grid_equal(pipe()->frame(a->self), pipe()->frame(b->self)));
    ambience_effect_drop(a);
    ambience_effect_drop(b);
}

// The ending tapers the pour to a trickle and the pool settles toward its residue; then the pour
// comes back and the pool fills again.
TEST(ending_drains_toward_residue_then_pour_returns) {
    static const struct grids_setting set[] = {
        {"ending_dur", 40}, {"ending_linger", 40}, {"ending_residue", 0.2}, {"inflow", 3}};
    struct ambience_effect *e = grids_effect(pipe(), 96, 56, 6, set, 4);
    grids_steps(e, 200);
    CHECK(view(e)->fill > 1);
    CHECK(fire(e, "ending"));
    grids_steps(e, 80);
    EXPECT_EQ(pipe()->lifecycle(e->self), ambience_lifecycle_running);
    double drained = view(e)->fill;
    CHECK(drained < 1);
    grids_steps(e, 30);
    CHECK(view(e)->fill > drained);
    ambience_effect_drop(e);
}

TEST(frames_hash_to_what_the_go_painted) {
    static const struct grids_setting busy[] = {{"surge_p", 0.01},     {"dry_p", 0.01},     {"splatter_p", 1},
                                                {"droplet_max", 96},   {"ripple_every", 2}, {"ripple_max", 16},
                                                {"drain", 0.2}};
    static const struct grids_setting wide[] = {
        {"hue", 230},         {"hue_sp", 40},        {"sat", 0.9},          {"lmin", 0.8},
        {"lmax", 0.2},        {"pipe_x", 0.7},       {"pipe_width", 14},    {"stream_width", 8},
        {"basin_span", 0.6},  {"basin_depth", 20},   {"wall_thick", 3},     {"inflow", 3},
        {"overflow_speed", 2}, {"overflow_fade", 0.005}};
    static const struct grids_setting drain[] = {
        {"ending_dur", 40}, {"ending_linger", 30}, {"ending_residue", 0.5}, {"inflow", 2}, {"pipe_hue", 300}};
    static const struct grids_setting full[] = {
        {"intro_dur", 200}, {"intro_drip", 0.3}, {"intro_fill", 0.9}, {"inflow", 2.5}, {"splatter_p", 0.8}};
    static const struct grids_case cases[] = {
        {0xb09e59c335ee7755U, 1, nullptr, 0, "surge", nullptr, 160, 80, 20, 2, 0},
        {0x0ee677dda4c0b8e6U, 1, busy, 7, "dry-up", "surge", 320, 180, 900, 700, 850},
        {0xe8b6451d140c0b56U, 42, wide, 14, "intro", "ending", 384, 216, 5000, 4950, 4990},
        {0x08b9329a9d01fc53U, 7, drain, 5, "ending", "surge", 97, 55, 3000, 2900, 2950},
        {0x7e7127eba7b0f98eU, 3, full, 5, "intro", "ending", 1920, 1080, 600, 50, 560},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        EXPECT_EQ(grids_case_hash(pipe(), &cases[i]), cases[i].hash);
    }
}
