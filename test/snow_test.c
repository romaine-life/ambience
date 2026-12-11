// Snow (the Go's sim/snow_test.go and its parts of sim/gridcopy_test.go): its knobs, a snapshot
// with running timers restored, a visible frame with ground and dark trees, events and their log,
// the intro and ending arcs, and frames that hash to what the Go painted.
#include "grids.h"

static const struct ambience_effect_def *snow(void) {
    return &ambience_snow;
}

TEST(schema) {
    EXPECT_STR_EQ(snow()->name, STR("snow"));
    CHECK(snow()->knob_count > 0);
    struct ambience_effect *e = grids_effect(snow(), 16, 9, 1, nullptr, 0);
    double v = 0;
    CHECK(ambience_settings_get(snow()->knobs, snow()->knob_count, snow()->settings(e->self), STR("density"), &v));
    EXPECT_EQ(v, 0.32);
    ambience_effect_drop(e);
}

static int32_t intro_timer(struct ambience_effect *e) {
    return ((const struct ambience_proc *)e->self)->timers[0];
}

TEST(snapshot_restore) {
    struct ambience_effect *p = grids_effect(snow(), 160, 80, 42, nullptr, 0);
    CHECK(snow()->trigger(p->self, STR("gust")));
    CHECK(snow()->trigger(p->self, STR("intro")));
    snow()->step(p->self);
    EXPECT_EQ(snow()->tick(p->self), 1);
    CHECK(intro_timer(p) > 0);
    EXPECT_EQ(snow()->lifecycle(p->self), ambience_lifecycle_intro);

    struct ambience_effect *restored = grids_effect(snow(), 160, 80, 7, nullptr, 0);
    CHECK(grids_snapshot_round_trip(p, restored));
    EXPECT_EQ(snow()->tick(restored->self), 1);
    EXPECT_EQ(intro_timer(restored), intro_timer(p));
    CHECK(ambience_grid_equal(snow()->frame(p->self), snow()->frame(restored->self)));
    ambience_effect_drop(p);
    ambience_effect_drop(restored);
}

TEST(persisted_state_round_trip) {
    struct ambience_effect *a = grids_effect(snow(), 96, 54, 99, nullptr, 0);
    snow()->trigger(a->self, STR("calm"));
    grids_steps(a, 333);
    snow()->entropy(a->self, 4242);
    struct ambience_effect *b = grids_effect(snow(), 40, 20, 1, nullptr, 0);
    CHECK(grids_persisted_round_trip(a, b));
    EXPECT_EQ(b->w, 96);
    EXPECT_EQ(snow()->tick(b->self), 333);
    CHECK(ambience_grid_equal(snow()->frame(a->self), snow()->frame(b->self)));
    ambience_effect_drop(a);
    ambience_effect_drop(b);
}

TEST(a_cut_snapshot_is_refused) {
    struct ambience_effect *a = grids_effect(snow(), 32, 18, 1, nullptr, 0);
    struct buf snap;
    buf_init(&snap, alloc_heap());
    ambience_effect_snapshot(a, &snap);
    str cut = buf_str(&snap);
    cut.len -= 5;
    struct error err;
    CHECK(ambience_effect_restore(a, cut, &err) == status_failed);
    EXPECT_CONTAINS(error_text(&err), "snow");
    buf_drop(&snap);
    ambience_effect_drop(a);
}

static bool snow_ground(const struct ambience_pixel *p) {
    return p->filled && p->c.b >= p->c.r && grids_brightness(p) > 30 && grids_brightness(p) < 110;
}

static bool very_dark_blue(const struct ambience_pixel *p) {
    return p->filled && p->c.b >= p->c.r && grids_brightness(p) < 45;
}

TEST(frame_is_visible_with_ground_and_trees) {
    struct ambience_effect *e = grids_effect(snow(), 160, 80, 1, nullptr, 0);
    grids_steps(e, 1);
    const struct ambience_grid *g = snow()->frame(e->self);
    EXPECT_GE(grids_count(g, 0, 0, g->w, g->h, grids_filled), 1000);
    grids_steps(e, 19);
    g = snow()->frame(e->self);
    EXPECT_GE(grids_count(g, 0, g->h * 4 / 5, g->w, g->h, snow_ground), 1000);
    EXPECT_GE(grids_count(g, 0, g->h / 2, g->w, g->h * 4 / 5, very_dark_blue), 100);
    ambience_effect_drop(e);
}

TEST(events_log_and_run_out) {
    struct ambience_effect *e = grids_effect(snow(), 64, 36, 5, nullptr, 0);
    struct ambience_log *log = snow()->log(e->self);
    CHECK(snow()->trigger(e->self, STR("gust")));
    CHECK(snow()->trigger(e->self, STR("calm")));
    CHECK(!snow()->trigger(e->self, STR("downpour")));
    CHECK_EQ(log->len, 2u);
    EXPECT_STR_EQ(log->items[0].type, STR("gust"));
    EXPECT_CONTAINS(buf_str(&log->items[0].desc), "triggered (dur=");
    EXPECT_CONTAINS(buf_str(&log->items[0].desc), "push=");
    EXPECT_STR_EQ(log->items[1].type, STR("calm"));
    // A gust lasts at most its duration and 30% more; then its push is gone.
    grids_steps(e, 55 * 13 / 10 + 2);
    EXPECT_EQ(ambience_proc_value(e->self, 0, -1), 0.0);
    ambience_effect_drop(e);
}

TEST(intro_and_ending_arcs) {
    struct ambience_effect *e = grids_effect(snow(), 64, 36, 5, nullptr, 0);
    CHECK(snow()->trigger(e->self, STR("intro")));
    EXPECT_EQ(snow()->lifecycle(e->self), ambience_lifecycle_intro);
    grids_steps(e, 60);
    EXPECT_EQ(snow()->lifecycle(e->self), ambience_lifecycle_running);
    CHECK(snow()->trigger(e->self, STR("ending")));
    EXPECT_EQ(snow()->lifecycle(e->self), ambience_lifecycle_ending);
    struct ambience_log *log = snow()->log(e->self);
    EXPECT_CONTAINS(buf_str(&log->items[log->len - 1].desc), "started (fade=70, linger=22)");
    grids_steps(e, 70 + 22);
    EXPECT_EQ(snow()->lifecycle(e->self), ambience_lifecycle_running);
    ambience_effect_drop(e);
}

TEST(settings_settle_into_range) {
    struct grids_setting bad[] = {{"density", -1}, {"layers", 0}, {"lmin", 0.9}, {"lmax", 0.3}, {"hue_sp", -4}};
    struct ambience_effect *e = grids_effect(snow(), 16, 9, 1, bad, sizeof bad / sizeof bad[0]);
    const void *s = snow()->settings(e->self);
    double v = 0;
    CHECK(ambience_settings_get(snow()->knobs, snow()->knob_count, s, STR("density"), &v));
    EXPECT_EQ(v, 0.32);
    CHECK(ambience_settings_get(snow()->knobs, snow()->knob_count, s, STR("layers"), &v));
    EXPECT_EQ(v, 3.0);
    CHECK(ambience_settings_get(snow()->knobs, snow()->knob_count, s, STR("lmin"), &v));
    EXPECT_EQ(v, 0.3);
    CHECK(ambience_settings_get(snow()->knobs, snow()->knob_count, s, STR("lmax"), &v));
    EXPECT_EQ(v, 0.9);
    CHECK(ambience_settings_get(snow()->knobs, snow()->knob_count, s, STR("hue_sp"), &v));
    EXPECT_EQ(v, 0.0);
    ambience_effect_drop(e);
}

// The Go's snow in these cases, hashed (the values it printed): events from triggers and from
// chance, settings off their defaults, and a large grid.
TEST(frames_hash_to_what_the_go_painted) {
    static const struct grids_setting chance[] = {{"gust_p", 0.01}, {"calm_p", 0.01}};
    static const struct grids_setting shaped[] = {{"layers", 4}, {"size", 2}, {"drift", -0.3}};
    static const struct grids_case cases[] = {
        {0x65f280c4b966e5beU, 1, nullptr, 0, nullptr, nullptr, 160, 80, 20, 0, 0},
        {0x4dd089965ded4e6eU, 1, nullptr, 0, "gust", "calm", 320, 180, 277, 100, 150},
        {0x4b23fb497214c71eU, 42, chance, 2, "intro", nullptr, 384, 216, 5000, 0, 0},
        {0xee48c47e7ea38c99U, 7, shaped, 3, "ending", nullptr, 97, 55, 3000, 2900, 0},
        {0xeb9c0fc33953694bU, 3, nullptr, 0, nullptr, nullptr, 1920, 1080, 600, 0, 0},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        EXPECT_EQ(grids_case_hash(snow(), &cases[i]), cases[i].hash);
    }
}
