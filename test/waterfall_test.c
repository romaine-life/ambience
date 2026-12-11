// Waterfall (the Go's sim/waterfall_test.go): defaults applied, a step painting the grid, a
// snapshot and a persisted state restored, the sheet's wobble drifting down, a new speed carried
// to what is moving, and frames that hash to what the Go painted.
#include "grids.h"

static const struct ambience_effect_def *waterfall(void) {
    return &ambience_waterfall;
}

// The head of src/waterfall.c's struct waterfall, as far as the tests read it.
struct mist_view {
    double row, col, v_row, v_col;
    int life, max_life;
    struct ambience_rgba color;
};

struct ripple_view {
    double col, radius, speed;
    int life, max_life;
    double strength;
};

struct waterfall_view {
    int64_t tick;
    int surge_ticks, calm_ticks, mist_burst_ticks;
    int intro_ticks, intro_total;
    int ending_ticks, ending_total, ending_fade;
    int ripple_cooldown;
    const struct mist_view *mists;
    size_t mists_len, mists_cap;
    const struct ripple_view *ripples;
    size_t ripples_len, ripples_cap;
};

// The head of src/waterfall.c's struct wf_settings, as far as the tests read it.
struct settings_view {
    int intro_dur;
    double intro_trickle, intro_mist;
    int ending_dur, ending_linger;
    double ending_mist;
    double width, wobble, speed, pool_y, pool_span;
    int mist_spawn, mist_max, ripple_every, ripple_max;
};

static struct waterfall_view *view(struct ambience_effect *e) {
    return e->self;
}

static bool fire(struct ambience_effect *e, const char *name) {
    return waterfall()->trigger(e->self, str_from(name));
}

static void same_waterfall(struct ambience_effect *a, struct ambience_effect *b) {
    const struct waterfall_view *x = view(a);
    const struct waterfall_view *y = view(b);
    EXPECT_EQ(y->tick, x->tick);
    EXPECT_EQ(y->surge_ticks, x->surge_ticks);
    EXPECT_EQ(y->intro_ticks, x->intro_ticks);
    EXPECT_EQ(y->ending_ticks, x->ending_ticks);
    EXPECT_EQ(y->ripple_cooldown, x->ripple_cooldown);
    EXPECT_EQ(y->mists_len, x->mists_len);
    for (size_t i = 0; i < x->mists_len && i < y->mists_len; i++) {
        EXPECT_EQ(y->mists[i].row, x->mists[i].row);
        EXPECT_EQ(y->mists[i].color.b, x->mists[i].color.b);
    }
    EXPECT_EQ(y->ripples_len, x->ripples_len);
    for (size_t i = 0; i < x->ripples_len && i < y->ripples_len; i++) {
        EXPECT_EQ(y->ripples[i].radius, x->ripples[i].radius);
    }
}

static const struct grids_setting lively[] = {
    {"mist_spawn", 1}, {"mist_max", 12}, {"ripple_every", 1}, {"ripple_max", 6}};

TEST(new_waterfall_applies_defaults) {
    struct ambience_effect *e = grids_effect(waterfall(), 20, 12, 1, nullptr, 0);
    CHECK(!waterfall()->ending_terminal);
    EXPECT_STR_EQ(waterfall()->name, STR("waterfall"));
    const struct settings_view *s = waterfall()->settings(e->self);
    CHECK(s->width > 0);
    CHECK(s->pool_y > 0 && s->pool_span > 0);
    CHECK(s->mist_spawn > 0 && s->ripple_every > 0);
    struct ambience_effect *b = grids_effect(waterfall(), 20, 12, 1, nullptr, 0);
    grids_steps(e, 10);
    grids_steps(b, 10);
    same_waterfall(e, b);
    CHECK(view(e)->ripples_len > 0); // ripples every 8 ticks by default, the first at once
    ambience_effect_drop(b);
    ambience_effect_drop(e);
}

TEST(step_paints_grid) {
    static const struct grids_setting set[] = {{"mist_spawn", 1}, {"mist_max", 8}, {"ripple_every", 1}, {"ripple_max", 4}};
    struct ambience_effect *e = grids_effect(waterfall(), 48, 28, 1, set, 4);
    const struct ambience_grid *g = waterfall()->frame(e->self);
    EXPECT_EQ(grids_count(g, 0, 0, g->w, g->h, grids_filled), 0); // nothing painted before a step
    grids_steps(e, 6);
    g = waterfall()->frame(e->self);
    CHECK(grids_count(g, 0, 0, g->w, g->h, grids_filled) > 0);
    ambience_effect_drop(e);
}

TEST(snapshot_restore_round_trip) {
    struct ambience_effect *a = grids_effect(waterfall(), 48, 30, 42, lively, 4);
    grids_steps(a, 8);
    CHECK(fire(a, "surge"));
    CHECK(fire(a, "intro"));
    CHECK(!fire(a, "nonsense"));
    struct ambience_effect *b = grids_effect(waterfall(), 48, 30, 9, nullptr, 0);
    waterfall()->configure(b->self, waterfall()->settings(a->self));
    CHECK(grids_snapshot_round_trip(a, b));
    same_waterfall(a, b); // a's frame is from before the triggers; b's is painted at the restore
    grids_steps(a, 40);
    grids_steps(b, 40);
    same_waterfall(a, b);
    CHECK(ambience_grid_equal(waterfall()->frame(a->self), waterfall()->frame(b->self)));
    ambience_effect_drop(a);
    ambience_effect_drop(b);
}

// A persisted fall restored mid-ending goes on the same way; it is painted at the next step, as in
// the Go.
TEST(persisted_round_trip_mid_ending) {
    static const struct grids_setting set[] = {{"ending_dur", 30}, {"ending_linger", 20}, {"mist_burst_p", 0.02}};
    struct ambience_effect *a = grids_effect(waterfall(), 64, 40, 5, set, 3);
    grids_steps(a, 100);
    CHECK(fire(a, "ending"));
    grids_steps(a, 35);
    struct ambience_effect *b = grids_effect(waterfall(), 64, 40, 2, set, 3);
    CHECK(grids_persisted_round_trip(a, b));
    EXPECT_EQ(waterfall()->lifecycle(b->self), ambience_lifecycle_ending);
    same_waterfall(a, b);
    const struct ambience_grid *g = waterfall()->frame(b->self);
    EXPECT_EQ(grids_count(g, 0, 0, g->w, g->h, grids_filled), 0);
    grids_steps(a, 30);
    grids_steps(b, 30);
    EXPECT_EQ(waterfall()->lifecycle(b->self), ambience_lifecycle_running);
    same_waterfall(a, b);
    CHECK(ambience_grid_equal(waterfall()->frame(a->self), waterfall()->frame(b->self)));
    ambience_effect_drop(a);
    ambience_effect_drop(b);
}

// The sheet's horizontal centre on each row above the foam, NaN where a row is empty.
static void sheet_centers(struct ambience_effect *e, int64_t tick, double *centers, int rows) {
    view(e)->tick = tick - 1;
    grids_steps(e, 1);
    const struct ambience_grid *g = waterfall()->frame(e->self);
    for (int y = 0; y < rows; y++) {
        double sum = 0;
        double count = 0;
        for (int x = 0; x < g->w; x++) {
            if (ambience_cell(g, x, y)->filled) {
                sum += x;
                count++;
            }
        }
        centers[y] = count == 0 ? NAN : sum / count;
    }
}

// The Go's bestWaterfallCenterShift: the row shift that best lines the later centres up with the
// earlier ones.
static int best_shift(const double *before, const double *after, int rows, int max_shift) {
    int best = 0;
    double best_score = INFINITY;
    for (int shift = -max_shift; shift <= max_shift; shift++) {
        double score = 0;
        int pairs = 0;
        for (int y = 0; y < rows; y++) {
            int y2 = y + shift;
            if (y2 < 0 || y2 >= rows || isnan(before[y]) || isnan(after[y2])) {
                continue;
            }
            double diff = before[y] - after[y2];
            score += diff * diff;
            pairs++;
        }
        if (pairs > 0 && score / pairs < best_score) {
            best_score = score / pairs;
            best = shift;
        }
    }
    return best;
}

// The sheet's bend drifts down the fall. Painted by a whole step here, so the rows the foam and
// rising mist reach are left out (the pool's surface is row 28).
TEST(sheet_wobble_drifts_downward) {
    static const struct grids_setting set[] = {{"width", 6},       {"wobble", 4.5},  {"speed", 1},
                                               {"pool_y", 0.8},    {"mist_spawn", 99}, {"mist_max", 1},
                                               {"ripple_every", 99}, {"ripple_max", 1}};
    enum : uint8_t { rows = 24 };
    double before[rows];
    double after[rows];
    struct ambience_effect *a = grids_effect(waterfall(), 72, 36, 1, set, 8);
    struct ambience_effect *b = grids_effect(waterfall(), 72, 36, 1, set, 8);
    sheet_centers(a, 0, before, rows);
    sheet_centers(b, 15, after, rows);
    CHECK(best_shift(before, after, rows, 6) > 0);
    ambience_effect_drop(a);
    ambience_effect_drop(b);
}

// A new flow speed scales the mist's speed with it, and the ripples' partly.
TEST(configure_carries_speed_to_what_is_moving) {
    struct ambience_effect *e = grids_effect(waterfall(), 48, 30, 3, lively, 4);
    grids_steps(e, 12);
    CHECK(view(e)->mists_len > 0 && view(e)->ripples_len > 0);
    double v_row = view(e)->mists[0].v_row;
    double speed = view(e)->ripples[0].speed;
    static const struct grids_setting fast[] = {
        {"mist_spawn", 1}, {"mist_max", 12}, {"ripple_every", 1}, {"ripple_max", 6}, {"speed", 2}};
    struct ambience_effect *t = grids_effect(waterfall(), 48, 30, 3, fast, 5);
    waterfall()->configure(e->self, waterfall()->settings(t->self));
    EXPECT_EQ(view(e)->mists[0].v_row, v_row * 2);
    EXPECT_EQ(view(e)->ripples[0].speed, speed * (0.7 + 0.3 * 2.0));
    ambience_effect_drop(t);
    ambience_effect_drop(e);
}

TEST(frames_hash_to_what_the_go_painted) {
    static const struct grids_setting busy[] = {
        {"surge_p", 0.01}, {"calm_p", 0.01}, {"mist_burst_p", 0.01}, {"mist_max", 120}, {"ripple_max", 24}};
    static const struct grids_setting teal[] = {{"hue", 170},  {"lmin", 0.9},  {"lmax", 0.3},  {"width", 18},
                                                {"wobble", -1}, {"speed", 2.2}, {"pool_y", 0.5}};
    static const struct grids_setting thin[] = {
        {"ending_dur", 40}, {"ending_linger", 30}, {"ending_mist", 0.6}, {"mist_spawn", 1}};
    static const struct grids_setting wide[] = {
        {"intro_dur", 200}, {"intro_trickle", 0.3}, {"pool_span", 0.7}, {"ripple_every", 2}};
    static const struct grids_case cases[] = {
        {0xaa0573c6b04deb9cU, 1, nullptr, 0, "surge", nullptr, 160, 80, 20, 2, 0},
        {0x3d38f9dd8d29f6e5U, 1, busy, 5, "mist-burst", "calm", 320, 180, 900, 700, 850},
        {0x97cc6db5b1df406dU, 42, teal, 7, "intro", "surge", 384, 216, 5000, 4950, 4990},
        {0xdb9baf082a98bc40U, 7, thin, 4, "ending", "mist-burst", 97, 55, 3000, 2950, 2960},
        {0xafa5ce8918afe6faU, 3, wide, 4, "intro", "ending", 1920, 1080, 600, 50, 560},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        EXPECT_EQ(grids_case_hash(waterfall(), &cases[i]), cases[i].hash);
    }
}
