// Rain on window (the Go's sim/rain_on_window_test.go): the schema's triggers, drops formed,
// merged and sent running, drops growing and running of themselves, a snapshot and a persisted
// state restored, an ending that holds a dim empty pane, and frames that hash to what the Go
// painted.
#include "grids.h"

static const struct ambience_effect_def *pane(void) {
    return &ambience_rain_on_window;
}

// The head of src/rain_on_window.c's struct rain_on_window, as far as the tests read it.
struct drop_view {
    double x, y, mass, radius, vx, vy;
    bool falling;
    int age;
};

struct track_view {
    double x, y0, y1, width, skew;
    int life, max_life;
};

struct pane_view {
    int64_t tick;
    int intro_ticks, intro_total;
    int ending_ticks, ending_total;
    bool ended;
    int quiet_ticks, gust_ticks;
    double gust_wind;
    int gust_bias;
    const struct drop_view *drops;
    size_t drops_len, drops_cap;
    const struct track_view *tracks;
    size_t tracks_len, tracks_cap;
};

static const struct pane_view *view(struct ambience_effect *e) {
    return e->self;
}

static bool fire(struct ambience_effect *e, const char *name) {
    return pane()->trigger(e->self, str_from(name));
}

static bool any_falling(struct ambience_effect *e) {
    for (size_t i = 0; i < view(e)->drops_len; i++) {
        if (view(e)->drops[i].falling) {
            return true;
        }
    }
    return false;
}

// The Go's rainWindowBrightness: the mean channel over the filled cells.
static double brightness(struct ambience_effect *e) {
    const struct ambience_grid *g = pane()->frame(e->self);
    double sum = 0;
    int count = 0;
    for (int y = 0; y < g->h; y++) {
        for (int x = 0; x < g->w; x++) {
            const struct ambience_pixel *p = ambience_cell(g, x, y);
            if (p->filled) {
                sum += (double)p->c.r + (double)p->c.g + (double)p->c.b;
                count += 3;
            }
        }
    }
    return count == 0 ? 0 : sum / count;
}

static void same_pane(struct ambience_effect *a, struct ambience_effect *b) {
    const struct pane_view *x = view(a);
    const struct pane_view *y = view(b);
    EXPECT_EQ(y->tick, x->tick);
    EXPECT_EQ(y->intro_ticks, x->intro_ticks);
    EXPECT_EQ(y->ending_ticks, x->ending_ticks);
    EXPECT_EQ(y->ended, x->ended);
    EXPECT_EQ(y->quiet_ticks, x->quiet_ticks);
    EXPECT_EQ(y->gust_ticks, x->gust_ticks);
    EXPECT_EQ(y->gust_wind, x->gust_wind);
    EXPECT_EQ(y->gust_bias, x->gust_bias);
    EXPECT_EQ(y->drops_len, x->drops_len);
    for (size_t i = 0; i < x->drops_len && i < y->drops_len; i++) {
        EXPECT_EQ(y->drops[i].x, x->drops[i].x);
        EXPECT_EQ(y->drops[i].y, x->drops[i].y);
        EXPECT_EQ(y->drops[i].mass, x->drops[i].mass);
        EXPECT_EQ(y->drops[i].falling, x->drops[i].falling);
    }
    EXPECT_EQ(y->tracks_len, x->tracks_len);
    for (size_t i = 0; i < x->tracks_len && i < y->tracks_len; i++) {
        EXPECT_EQ(y->tracks[i].y1, x->tracks[i].y1);
        EXPECT_EQ(y->tracks[i].life, x->tracks[i].life);
    }
    CHECK(ambience_grid_equal(pane()->frame(a->self), pane()->frame(b->self)));
}

TEST(schema_contains_issue_events) {
    EXPECT_STR_EQ(pane()->name, STR("rain-on-window"));
    CHECK(pane()->ending_terminal);
    static const char *const want[] = {"drop-form", "drop-merge", "drop-fall", "wind-gust",
                                       "quiet-pane", "intro",      "ending"};
    for (size_t w = 0; w < sizeof want / sizeof want[0]; w++) {
        bool found = false;
        for (size_t k = 0; k < pane()->knob_count; k++) {
            found = found || str_eq(pane()->knobs[k].trigger, str_from(want[w]));
        }
        CHECK(found);
    }
}

TEST(events_form_merge_and_fall) {
    static const struct grids_setting set[] = {
        {"nucleation", 0.01}, {"grow", 0.08}, {"critical", 1.0}, {"merge", 1.6}, {"fall_speed", 0.7}};
    struct ambience_effect *e = grids_effect(pane(), 64, 40, 12, set, 5);
    CHECK(fire(e, "drop-form"));
    size_t formed = view(e)->drops_len;
    CHECK(formed >= 2);
    CHECK(fire(e, "drop-merge"));
    CHECK(view(e)->drops_len < formed);
    CHECK(fire(e, "drop-fall"));
    grids_steps(e, 6);
    CHECK(any_falling(e));
    CHECK(view(e)->tracks_len > 0);
    ambience_effect_drop(e);
}

TEST(droplets_naturally_grow_and_fall) {
    static const struct grids_setting set[] = {{"nucleation", 0.75}, {"grow", 0.16},        {"critical", 0.7},
                                               {"merge", 1.35},      {"fall_speed", 0.62}, {"max_drops", 80}};
    struct ambience_effect *e = grids_effect(pane(), 64, 40, 99, set, 6);
    grids_steps(e, 40);
    CHECK(view(e)->drops_len > 0);
    CHECK(any_falling(e));
    CHECK(view(e)->tracks_len > 0);
    ambience_effect_drop(e);
}

static const struct grids_setting round_trip_set[] = {
    {"nucleation", 0.4}, {"grow", 0.06}, {"critical", 1.1}, {"gust_dur", 80}, {"quiet_dur", 90}};

TEST(snapshot_round_trip) {
    struct ambience_effect *a = grids_effect(pane(), 72, 44, 123, round_trip_set, 5);
    static const char *const events[] = {"drop-form", "wind-gust", "quiet-pane", "drop-fall"};
    for (size_t i = 0; i < sizeof events / sizeof events[0]; i++) {
        CHECK(fire(a, events[i]));
    }
    CHECK(!fire(a, "nonsense"));
    grids_steps(a, 14);
    struct ambience_effect *b = grids_effect(pane(), 72, 44, 1, round_trip_set, 5);
    CHECK(grids_snapshot_round_trip(a, b));
    same_pane(a, b);
    for (int i = 0; i < 12; i++) {
        grids_steps(a, 1);
        grids_steps(b, 1);
    }
    same_pane(a, b);
    ambience_effect_drop(a);
    ambience_effect_drop(b);
}

// A persisted pane restored mid-ending drains and dims the same way.
TEST(persisted_round_trip_mid_ending) {
    static const struct grids_setting set[] = {{"ending_dur", 40}, {"track_life", 30}, {"nucleation", 0.4}};
    struct ambience_effect *a = grids_effect(pane(), 72, 44, 9, set, 3);
    grids_steps(a, 120);
    CHECK(fire(a, "ending"));
    grids_steps(a, 10);
    struct ambience_effect *b = grids_effect(pane(), 72, 44, 2, set, 3);
    CHECK(grids_persisted_round_trip(a, b));
    EXPECT_EQ(pane()->lifecycle(b->self), ambience_lifecycle_ending);
    same_pane(a, b);
    grids_steps(a, 40);
    grids_steps(b, 40);
    EXPECT_EQ(pane()->lifecycle(b->self), ambience_lifecycle_ended);
    same_pane(a, b);
    ambience_effect_drop(a);
    ambience_effect_drop(b);
}

TEST(ending_holds_terminal_dim_pane) {
    static const struct grids_setting set[] = {{"ending_dur", 8}, {"track_life", 40}};
    struct ambience_effect *e = grids_effect(pane(), 64, 40, 44, set, 2);
    double baseline = brightness(e);
    CHECK(fire(e, "drop-form"));
    CHECK(fire(e, "drop-fall"));
    CHECK(fire(e, "ending"));
    grids_steps(e, 16);
    EXPECT_EQ(pane()->lifecycle(e->self), ambience_lifecycle_ended);
    EXPECT_EQ(view(e)->drops_len, 0);
    EXPECT_EQ(view(e)->tracks_len, 0);
    CHECK(brightness(e) < baseline * 0.35);
    grids_steps(e, 12);
    EXPECT_EQ(pane()->lifecycle(e->self), ambience_lifecycle_ended);
    CHECK(fire(e, "intro"));
    EXPECT_EQ(pane()->lifecycle(e->self), ambience_lifecycle_intro);
    ambience_effect_drop(e);
}

// The pane keeps at most 260 tracks, the oldest going first.
TEST(tracks_cap_at_260) {
    static const struct grids_setting set[] = {{"nucleation", 0.7}, {"grow", 0.2}, {"critical", 0.65},
                                               {"max_drops", 260}, {"track_life", 480}};
    struct ambience_effect *e = grids_effect(pane(), 160, 90, 5, set, 5);
    size_t most = 0;
    for (int i = 0; i < 200; i++) {
        grids_steps(e, 1);
        most = view(e)->tracks_len > most ? view(e)->tracks_len : most;
    }
    EXPECT_EQ(most, 260);
    ambience_effect_drop(e);
}

TEST(frames_hash_to_what_the_go_painted) {
    static const struct grids_setting busy[] = {{"form_p", 0.004}, {"merge_p", 0.003}, {"fall_p", 0.003},
                                                {"gust_p", 0.002}, {"quiet_p", 0.002}, {"wind", 0.4},
                                                {"wind_jit", 0.3}};
    static const struct grids_setting street[] = {{"glow_hue", 220},     {"glow_sat", 0.3}, {"glow_light", 0.6},
                                                  {"glass_tint", 0.7},   {"frame", 0.3},    {"drop_contrast", 1},
                                                  {"max_drops", 260},    {"nucleation", 0.5}};
    static const struct grids_setting heavy[] = {
        {"ending_dur", 60}, {"track_life", 40}, {"grow", 0.1}, {"critical", 0.8}, {"merge", 1.6}};
    static const struct grids_setting storm[] = {{"intro_dur", 200}, {"intro_density", 0.9}, {"fall_speed", 1.5},
                                                 {"wind", -1},       {"gust_dur", 300},      {"gust_strength", 2}};
    static const struct grids_case cases[] = {
        {0x9fb1cc60d2f0c6ceU, 1, nullptr, 0, "drop-form", nullptr, 160, 80, 20, 2, 0},
        {0x70286f1d43574658U, 1, busy, 7, "drop-merge", "wind-gust", 320, 180, 900, 700, 850},
        {0xd8042b875fc8f362U, 42, street, 8, "intro", "drop-fall", 384, 216, 5000, 4950, 4990},
        {0xff1eb2453195d654U, 7, heavy, 5, "quiet-pane", "ending", 97, 55, 3000, 2900, 2950},
        {0x99a1b2789dd21085U, 3, storm, 6, "intro", "ending", 1920, 1080, 600, 50, 560},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        EXPECT_EQ(grids_case_hash(pane(), &cases[i]), cases[i].hash);
    }
}
