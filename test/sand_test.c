// Sand (the Go's sim/sand_test.go): defaults applied, a steady pour growing the pile, the events
// recognized, a snapshot and a persisted state restored, the pile kept on a same-size resize and
// emptied on a new size, an ending draining toward its residue, and frames that hash to what the
// Go painted.
#include "grids.h"

static const struct ambience_effect_def *sand(void) {
    return &ambience_sand;
}

// The head of src/sand.c's struct sand, as far as the tests read it.
struct sand_view {
    int64_t tick;
    int surge_ticks, calm_ticks;
    int intro_ticks, intro_total;
    int ending_ticks, ending_total, ending_fade;
    const double *pile;
    size_t pile_len, pile_cap;
    int pile_left;
    const void *grains;
    size_t grains_len, grains_cap;
};

// The head of src/sand.c's struct sd_settings, as far as the tests read it.
struct settings_view {
    int intro_dur;
    double intro_trickle, intro_pile;
    int ending_dur, ending_linger;
    double ending_residue;
    double pipe_x, pipe_y, pipe_width, stream_spread;
    double container_y, container_span, container_depth, wall_thick;
    double emit_rate, gravity, drag, spread, splatter_p;
    int grain_max;
    double repose;
    int settle;
};

static const struct sand_view *view(struct ambience_effect *e) {
    return e->self;
}

static bool fire(struct ambience_effect *e, const char *name) {
    return sand()->trigger(e->self, str_from(name));
}

static double pile_max(struct ambience_effect *e) {
    double most = 0;
    for (size_t i = 0; i < view(e)->pile_len; i++) {
        most = view(e)->pile[i] > most ? view(e)->pile[i] : most;
    }
    return most;
}

static double pile_sum(struct ambience_effect *e) {
    double sum = 0;
    for (size_t i = 0; i < view(e)->pile_len; i++) {
        sum += view(e)->pile[i];
    }
    return sum;
}

static void same_sand(struct ambience_effect *a, struct ambience_effect *b) {
    const struct sand_view *x = view(a);
    const struct sand_view *y = view(b);
    EXPECT_EQ(y->tick, x->tick);
    EXPECT_EQ(y->surge_ticks, x->surge_ticks);
    EXPECT_EQ(y->calm_ticks, x->calm_ticks);
    EXPECT_EQ(y->intro_ticks, x->intro_ticks);
    EXPECT_EQ(y->ending_ticks, x->ending_ticks);
    EXPECT_EQ(y->ending_fade, x->ending_fade);
    EXPECT_EQ(y->pile_left, x->pile_left);
    EXPECT_EQ(y->pile_len, x->pile_len);
    for (size_t i = 0; i < x->pile_len && i < y->pile_len; i++) {
        EXPECT_EQ(y->pile[i], x->pile[i]);
    }
    EXPECT_EQ(y->grains_len, x->grains_len);
}

TEST(new_sand_applies_defaults) {
    struct ambience_effect *e = grids_effect(sand(), 80, 50, 1, nullptr, 0);
    CHECK(!sand()->ending_terminal);
    const struct settings_view *s = sand()->settings(e->self);
    CHECK(s->pipe_width > 0 && s->stream_spread > 0);
    CHECK(s->container_y > 0 && s->container_span > 0 && s->container_depth > 0);
    CHECK(s->emit_rate > 0 && s->repose > 0 && s->settle > 0);
    ambience_effect_drop(e);
}

TEST(step_grows_pile) {
    static const struct grids_setting set[] = {{"emit_rate", 2.4}, {"grain_max", 160}};
    struct ambience_effect *e = grids_effect(sand(), 96, 56, 1, set, 2);
    grids_steps(e, 200);
    CHECK(pile_max(e) > 0);
    const struct ambience_grid *g = sand()->frame(e->self);
    CHECK(grids_count(g, 0, 0, g->w, g->h, grids_filled) > 0);
    ambience_effect_drop(e);
}

TEST(trigger_events_are_recognized) {
    struct ambience_effect *e = grids_effect(sand(), 64, 48, 3, nullptr, 0);
    static const char *const names[] = {"surge", "calm", "intro", "ending"};
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
        CHECK(fire(e, names[i]));
    }
    CHECK(!fire(e, "nope"));
    ambience_effect_drop(e);
}

// A restored snapshot is painted at once and goes on the same way.
TEST(snapshot_round_trip) {
    static const struct grids_setting set[] = {{"emit_rate", 1.6}, {"splatter_p", 0.5}};
    struct ambience_effect *a = grids_effect(sand(), 72, 48, 9, set, 2);
    grids_steps(a, 60);
    CHECK(fire(a, "surge"));
    grids_steps(a, 5);
    struct ambience_effect *b = grids_effect(sand(), 72, 48, 1, set, 2);
    CHECK(grids_snapshot_round_trip(a, b));
    same_sand(a, b);
    CHECK(ambience_grid_equal(sand()->frame(a->self), sand()->frame(b->self)));
    grids_steps(a, 40);
    grids_steps(b, 40);
    same_sand(a, b);
    CHECK(ambience_grid_equal(sand()->frame(a->self), sand()->frame(b->self)));
    ambience_effect_drop(a);
    ambience_effect_drop(b);
}

// A persisted pour restored mid-ending is painted at the next step, and drains the same way.
TEST(persisted_round_trip_mid_ending) {
    static const struct grids_setting set[] = {{"ending_dur", 30}, {"ending_linger", 20}, {"emit_rate", 3}};
    struct ambience_effect *a = grids_effect(sand(), 80, 50, 5, set, 3);
    grids_steps(a, 150);
    CHECK(fire(a, "ending"));
    grids_steps(a, 10);
    struct ambience_effect *b = grids_effect(sand(), 80, 50, 2, set, 3);
    CHECK(grids_persisted_round_trip(a, b));
    EXPECT_EQ(sand()->lifecycle(b->self), ambience_lifecycle_ending);
    same_sand(a, b);
    const struct ambience_grid *g = sand()->frame(b->self);
    EXPECT_EQ(grids_count(g, 0, 0, g->w, g->h, grids_filled), 0);
    grids_steps(a, 50);
    grids_steps(b, 50);
    EXPECT_EQ(sand()->lifecycle(b->self), ambience_lifecycle_running);
    same_sand(a, b);
    CHECK(ambience_grid_equal(sand()->frame(a->self), sand()->frame(b->self)));
    ambience_effect_drop(a);
    ambience_effect_drop(b);
}

// The same size keeps the pile; a new one starts it over for the container's new columns.
TEST(resize_keeps_pile_at_same_size) {
    struct ambience_effect *e = grids_effect(sand(), 96, 56, 4, nullptr, 0);
    grids_steps(e, 200);
    double before = pile_sum(e);
    CHECK(before > 0);
    ambience_effect_resize(e, 96, 56);
    EXPECT_EQ(pile_sum(e), before);
    ambience_effect_resize(e, 120, 70);
    EXPECT_EQ(pile_sum(e), 0);
    CHECK(view(e)->pile_len > 0);
    ambience_effect_drop(e);
}

// The ending tapers the pour off and drains the pile toward its residue; then the pour comes back.
TEST(ending_drains_pile_then_pour_returns) {
    static const struct grids_setting set[] = {
        {"ending_dur", 40}, {"ending_linger", 40}, {"ending_residue", 0.1}, {"emit_rate", 3}};
    struct ambience_effect *e = grids_effect(sand(), 96, 56, 6, set, 4);
    grids_steps(e, 300);
    double full = pile_sum(e);
    CHECK(fire(e, "ending"));
    grids_steps(e, 80);
    CHECK(pile_sum(e) < full * 0.5);
    EXPECT_EQ(sand()->lifecycle(e->self), ambience_lifecycle_running);
    size_t grains = view(e)->grains_len;
    grids_steps(e, 30);
    CHECK(view(e)->grains_len > grains);
    ambience_effect_drop(e);
}

TEST(frames_hash_to_what_the_go_painted) {
    static const struct grids_setting busy[] = {{"surge_p", 0.01}, {"calm_p", 0.01}, {"splatter_p", 0.6},
                                                {"spread", 0.2},   {"drag", 0.1},    {"grain_max", 200}};
    static const struct grids_setting dune[] = {
        {"hue", 20},         {"hue_sp", 25},     {"sat", 0.9},           {"lmin", 0.9},
        {"lmax", 0.3},       {"pipe_x", 0.3},    {"pipe_width", 12},     {"container_span", 0.7},
        {"container_depth", 30}, {"wall_thick", 3}, {"repose", 0.6},    {"settle", 16}};
    static const struct grids_setting drain[] = {
        {"ending_dur", 40}, {"ending_linger", 30}, {"ending_residue", 0.1}, {"emit_rate", 4}, {"gravity", 0.2}};
    static const struct grids_setting heap[] = {
        {"intro_dur", 200}, {"intro_trickle", 0.3}, {"intro_pile", 0.6}, {"emit_rate", 5}, {"grain_max", 320}};
    static const struct grids_case cases[] = {
        {0x283c63dc51e84c08U, 1, nullptr, 0, "surge", nullptr, 160, 80, 20, 2, 0},
        {0x061348c1e576305dU, 1, busy, 6, "calm", "surge", 320, 180, 900, 700, 850},
        {0x8199b5b165f1f5b4U, 42, dune, 12, "intro", "ending", 384, 216, 5000, 4950, 4990},
        {0xad4b131dc7bdc257U, 7, drain, 5, "ending", "surge", 97, 55, 3000, 2900, 2950},
        {0x10eea1fad28cad84U, 3, heap, 5, "intro", "ending", 1920, 1080, 600, 50, 560},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        EXPECT_EQ(grids_case_hash(sand(), &cases[i]), cases[i].hash);
    }
}
