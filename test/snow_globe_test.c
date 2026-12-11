// Snow globe (the Go's sim/snow_globe_test.go): its knobs and terminal ending, a frame with content
// that the scene knob changes, a shake restored from a snapshot and replayed, a persisted round trip
// into an ending that holds until an intro, its dev events and autonomous shake, and frames that
// hash to what the Go painted.
#include "grids.h"

static const struct ambience_effect_def *globe(void) {
    return &ambience_snow_globe;
}

// The slots of src/snow_globe.c's enums.
enum { swirl = 3 };

static int32_t timer(struct ambience_effect *e, int slot) {
    return ((const struct ambience_proc *)e->self)->timers[slot];
}

static enum ambience_lifecycle lifecycle(struct ambience_effect *e) {
    return globe()->lifecycle(e->self);
}

static int filled(const struct ambience_grid *g) {
    return grids_count(g, 0, 0, g->w, g->h, grids_filled);
}

TEST(schema_has_the_lifecycle_and_shake_triggers) {
    EXPECT_STR_EQ(globe()->name, STR("snow-globe"));
    CHECK(globe()->ending_terminal);
    static const char *const want[] = {"intro", "ending", "shake"};
    for (size_t w = 0; w < sizeof want / sizeof want[0]; w++) {
        bool found = false;
        for (size_t k = 0; k < globe()->knob_count; k++) {
            found = found || str_eq(globe()->knobs[k].trigger, str_from(want[w]));
        }
        CHECK(found);
    }
}

TEST(a_frame_has_content_and_the_scene_changes_it) {
    static const struct grids_setting beacon[] = {{"scene", 3}};
    struct ambience_effect *cabin = grids_effect(globe(), 64, 40, 11, nullptr, 0);
    struct ambience_effect *lighthouse = grids_effect(globe(), 64, 40, 11, beacon, 1);
    EXPECT_GE(filled(globe()->frame(cabin->self)), 400);
    CHECK(!ambience_grid_equal(globe()->frame(cabin->self), globe()->frame(lighthouse->self)));
    ambience_effect_drop(cabin);
    ambience_effect_drop(lighthouse);
}

// Whether a and b snapshot to the same bytes.
static bool same_snapshot(struct ambience_effect *a, struct ambience_effect *b) {
    struct buf sa;
    struct buf sb;
    buf_init(&sa, alloc_heap());
    buf_init(&sb, alloc_heap());
    ambience_effect_snapshot(a, &sa);
    ambience_effect_snapshot(b, &sb);
    bool same = sa.len == sb.len && memcmp(sa.ptr, sb.ptr, sa.len) == 0;
    buf_drop(&sa);
    buf_drop(&sb);
    return same;
}

TEST(snapshot_restore_round_trip) {
    static const struct grids_setting set[] = {
        {"settleRate", 1.2}, {"snowVolume", 0.9}, {"shakeCadence", 35}, {"swirlTurbulence", 1.4}, {"scene", 2}};
    struct ambience_effect *a = grids_effect(globe(), 64, 40, 42, set, 5);
    CHECK(globe()->trigger(a->self, STR("shake")));
    grids_steps(a, 12);
    struct ambience_effect *b = grids_effect(globe(), 64, 40, 7, set, 5);
    CHECK(grids_snapshot_round_trip(a, b));
    CHECK(same_snapshot(a, b));
    CHECK(ambience_grid_equal(globe()->frame(a->self), globe()->frame(b->self)));
    grids_steps(a, 30);
    grids_steps(b, 30);
    CHECK(same_snapshot(a, b));
    CHECK(ambience_grid_equal(globe()->frame(a->self), globe()->frame(b->self)));
    ambience_effect_drop(a);
    ambience_effect_drop(b);
}

TEST(persisted_round_trip_and_a_terminal_ending) {
    static const struct grids_setting set[] = {{"endingDur", 120}};
    struct ambience_effect *a = grids_effect(globe(), 64, 40, 88, set, 1);
    CHECK(globe()->trigger(a->self, STR("shake")));
    grids_steps(a, 20);
    struct ambience_effect *b = grids_effect(globe(), 64, 40, 1, set, 1);
    CHECK(grids_persisted_round_trip(a, b));
    CHECK(globe()->trigger(b->self, STR("ending")));
    EXPECT_EQ(lifecycle(b), ambience_lifecycle_ending);
    for (int i = 0; i < 700 && lifecycle(b) != ambience_lifecycle_ended; i++) {
        globe()->step(b->self);
    }
    EXPECT_EQ(lifecycle(b), ambience_lifecycle_ended);
    grids_steps(b, 20);
    EXPECT_EQ(lifecycle(b), ambience_lifecycle_ended);
    CHECK(filled(globe()->frame(b->self)) > 0);
    // An ended globe can't be shaken, but an intro starts it again, and its ended state survives a
    // snapshot.
    CHECK(!globe()->trigger(b->self, STR("shake")));
    struct ambience_effect *c = grids_effect(globe(), 64, 40, 2, set, 1);
    CHECK(grids_snapshot_round_trip(b, c));
    EXPECT_EQ(lifecycle(c), ambience_lifecycle_ended);
    CHECK(globe()->trigger(b->self, STR("intro")));
    EXPECT_EQ(lifecycle(b), ambience_lifecycle_intro);
    ambience_effect_drop(a);
    ambience_effect_drop(b);
    ambience_effect_drop(c);
}

TEST(dev_events_and_an_autonomous_shake) {
    static const struct grids_setting set[] = {{"shakeCadence", 5}};
    struct ambience_effect *g = grids_effect(globe(), 48, 32, 99, set, 1);
    static const char *const events[] = {"shake", "settle", "still", "swirl"};
    for (size_t i = 0; i < sizeof events / sizeof events[0]; i++) {
        CHECK(globe()->trigger(g->self, str_from(events[i])));
    }
    CHECK(!globe()->trigger(g->self, STR("nope")));
    ambience_effect_drop(g);

    g = grids_effect(globe(), 48, 32, 99, set, 1);
    bool shook = false;
    for (int i = 0; i < 700 && !shook; i++) {
        shook = timer(g, swirl) > 0;
        globe()->step(g->self);
    }
    CHECK(shook);
    ambience_effect_drop(g);
}

TEST(frames_hash_to_what_the_go_painted) {
    static const struct grids_setting pine[] = {{"scene", 1}};
    static const struct grids_setting busy[] = {{"shakeCadence", 5}, {"scene", 2}, {"swirlTurbulence", 2.2}};
    static const struct grids_setting beacon[] = {{"scene", 3}, {"snowVolume", 1.35}, {"settleRate", 0.5}, {"endingDur", 120}};
    static const struct grids_setting calm[] = {{"swirlTurbulence", 0.35}};
    static const struct grids_case cases[] = {
        {0xc15ff22500ccbee4U, 1, nullptr, 0, nullptr, nullptr, 160, 80, 20, 0, 0},
        {0x046f885e3c509877U, 1, pine, 1, "shake", nullptr, 320, 180, 277, 100, 0},
        {0x773667ce858c19a4U, 42, busy, 3, "intro", nullptr, 384, 216, 5000, 4950, 0},
        {0xb849ee0420d75f27U, 7, beacon, 4, "shake", "ending", 97, 55, 3000, 2700, 2800},
        {0xf0c8c60d61f3eb6bU, 3, calm, 1, "shake", nullptr, 1920, 1080, 600, 400, 0},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        EXPECT_EQ(grids_case_hash(globe(), &cases[i]), cases[i].hash);
    }
}
