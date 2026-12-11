// Birds on a wire (the Go's sim/birds_on_a_wire_test.go): the schema's triggers, a bird landing,
// bobbing and lifting off, a flock takeoff and a quiet wire, a snapshot and a persisted state
// restored, an ending that holds an empty wire, and frames that hash to what the Go painted.
#include "grids.h"

static const struct ambience_effect_def *birds(void) {
    return &ambience_birds_on_a_wire;
}

// The head of src/birds_on_a_wire.c's struct birds_on_a_wire, as far as the tests read it.
enum : uint8_t { arriving, perched, departing, gone };

struct bird_view {
    int id;
    uint8_t state;
    double x, y, start_x, start_y, target_x, target_y;
    int wire, facing, age, t, duration;
    double phase;
    int bob_ticks, perched;
    int64_t depart_at;
};

struct birds_view {
    int64_t tick;
    int intro_ticks, intro_target;
    int ending_ticks, quiet_ticks;
    int arrival_ticks, takeoff_ticks;
    bool ended;
    int next_id;
    const struct bird_view *birds;
    size_t birds_len, birds_cap;
};

static const struct birds_view *view(struct ambience_effect *e) {
    return e->self;
}

static bool fire(struct ambience_effect *e, const char *name) {
    return birds()->trigger(e->self, str_from(name));
}

static int count_in(struct ambience_effect *e, uint8_t state) {
    int n = 0;
    for (size_t i = 0; i < view(e)->birds_len; i++) {
        n += view(e)->birds[i].state == state ? 1 : 0;
    }
    return n;
}

// Steps until at least want birds are in the state, at most max_ticks times.
static bool step_until(struct ambience_effect *e, uint8_t state, int want, int max_ticks) {
    for (int i = 0; i < max_ticks; i++) {
        if (count_in(e, state) >= want) {
            return true;
        }
        grids_steps(e, 1);
    }
    return count_in(e, state) >= want;
}

static void same_birds(struct ambience_effect *a, struct ambience_effect *b) {
    const struct birds_view *x = view(a);
    const struct birds_view *y = view(b);
    EXPECT_EQ(y->tick, x->tick);
    EXPECT_EQ(y->intro_ticks, x->intro_ticks);
    EXPECT_EQ(y->intro_target, x->intro_target);
    EXPECT_EQ(y->ending_ticks, x->ending_ticks);
    EXPECT_EQ(y->quiet_ticks, x->quiet_ticks);
    EXPECT_EQ(y->arrival_ticks, x->arrival_ticks);
    EXPECT_EQ(y->takeoff_ticks, x->takeoff_ticks);
    EXPECT_EQ(y->ended, x->ended);
    EXPECT_EQ(y->next_id, x->next_id);
    EXPECT_EQ(y->birds_len, x->birds_len);
    for (size_t i = 0; i < x->birds_len && i < y->birds_len; i++) {
        EXPECT_EQ(y->birds[i].id, x->birds[i].id);
        EXPECT_EQ(y->birds[i].state, x->birds[i].state);
        EXPECT_EQ(y->birds[i].x, x->birds[i].x);
        EXPECT_EQ(y->birds[i].y, x->birds[i].y);
        EXPECT_EQ(y->birds[i].bob_ticks, x->birds[i].bob_ticks);
        EXPECT_EQ(y->birds[i].depart_at, x->birds[i].depart_at);
    }
    CHECK(ambience_grid_equal(birds()->frame(a->self), birds()->frame(b->self)));
}

TEST(schema_contains_issue_events) {
    EXPECT_STR_EQ(birds()->name, STR("birds-on-a-wire"));
    CHECK(birds()->ending_terminal);
    static const char *const want[] = {"intro",          "ending",        "bird-land", "bird-bob",
                                       "single-takeoff", "flock-takeoff", "quiet-wire"};
    for (size_t w = 0; w < sizeof want / sizeof want[0]; w++) {
        bool found = false;
        for (size_t k = 0; k < birds()->knob_count; k++) {
            found = found || str_eq(birds()->knobs[k].trigger, str_from(want[w]));
        }
        CHECK(found);
    }
}

TEST(land_bob_and_single_takeoff) {
    static const struct grids_setting set[] = {{"arrival_every", 900}, {"takeoff_every", 900}, {"max_birds", 6}};
    struct ambience_effect *e = grids_effect(birds(), 96, 54, 12, set, 3);
    CHECK(fire(e, "bird-land"));
    CHECK(step_until(e, perched, 1, 220));
    CHECK(fire(e, "bird-bob"));
    bool bobbing = false;
    for (size_t i = 0; i < view(e)->birds_len; i++) {
        bobbing = bobbing || (view(e)->birds[i].state == perched && view(e)->birds[i].bob_ticks > 0);
    }
    CHECK(bobbing);
    CHECK(fire(e, "single-takeoff"));
    CHECK(count_in(e, departing) > 0);
    ambience_effect_drop(e);
}

TEST(flock_and_quiet_wire) {
    static const struct grids_setting set[] = {
        {"max_birds", 8}, {"arrival_every", 900}, {"takeoff_every", 900}, {"pair_chance", -1}};
    struct ambience_effect *e = grids_effect(birds(), 120, 64, 44, set, 4);
    for (int i = 0; i < 5; i++) {
        CHECK(fire(e, "bird-land"));
    }
    CHECK(step_until(e, perched, 5, 260));
    CHECK(fire(e, "flock-takeoff"));
    CHECK(count_in(e, departing) >= 2);
    CHECK(step_until(e, perched, 2, 260));
    CHECK(fire(e, "quiet-wire"));
    CHECK(view(e)->quiet_ticks > 0);
    CHECK(view(e)->arrival_ticks > 900);
    ambience_effect_drop(e);
}

// The empty wire's events are taken and logged, and a full wire's landing is too.
TEST(events_on_an_empty_or_full_wire_are_logged) {
    static const struct grids_setting set[] = {{"max_birds", 1}, {"pair_chance", -1}};
    struct ambience_effect *e = grids_effect(birds(), 96, 54, 5, set, 2);
    static const char *const names[] = {"bird-bob", "single-takeoff", "flock-takeoff"};
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
        size_t logged = birds()->log(e->self)->len;
        CHECK(fire(e, names[i]));
        CHECK(birds()->log(e->self)->len > logged);
    }
    CHECK(fire(e, "bird-land"));
    EXPECT_EQ(view(e)->birds_len, 1);
    size_t logged = birds()->log(e->self)->len;
    CHECK(fire(e, "bird-land"));
    EXPECT_EQ(view(e)->birds_len, 1);
    CHECK(birds()->log(e->self)->len > logged);
    ambience_effect_drop(e);
}

TEST(snapshot_round_trip) {
    static const struct grids_setting set[] = {
        {"arrival_every", 900}, {"takeoff_every", 900}, {"pair_chance", -1}, {"wire_count", 2}};
    struct ambience_effect *a = grids_effect(birds(), 96, 54, 99, set, 4);
    for (int i = 0; i < 3; i++) {
        CHECK(fire(a, "bird-land"));
    }
    grids_steps(a, 90);
    CHECK(fire(a, "quiet-wire"));
    grids_steps(a, 12);
    CHECK(!fire(a, "nonsense"));
    struct ambience_effect *b = grids_effect(birds(), 96, 54, 1, set, 4);
    CHECK(grids_snapshot_round_trip(a, b));
    same_birds(a, b);
    grids_steps(a, 30);
    grids_steps(b, 30);
    same_birds(a, b);
    ambience_effect_drop(a);
    ambience_effect_drop(b);
}

// A persisted wire restored mid-ending empties and holds the same way.
TEST(persisted_round_trip_mid_ending) {
    static const struct grids_setting set[] = {
        {"ending_dur", 40}, {"outro_every", 6}, {"residual_life", 30}, {"arrival_every", 20}};
    struct ambience_effect *a = grids_effect(birds(), 96, 54, 6, set, 4);
    grids_steps(a, 400);
    CHECK(view(a)->birds_len > 0);
    CHECK(fire(a, "ending"));
    grids_steps(a, 10);
    struct ambience_effect *b = grids_effect(birds(), 96, 54, 8, set, 4);
    CHECK(grids_persisted_round_trip(a, b));
    EXPECT_EQ(birds()->lifecycle(b->self), ambience_lifecycle_ending);
    same_birds(a, b);
    grids_steps(a, 60);
    grids_steps(b, 60);
    EXPECT_EQ(birds()->lifecycle(b->self), ambience_lifecycle_ended);
    same_birds(a, b);
    ambience_effect_drop(a);
    ambience_effect_drop(b);
}

TEST(ending_holds_empty_wire) {
    static const struct grids_setting set[] = {{"ending_dur", 24},     {"outro_every", 4},     {"residual_life", 8},
                                               {"arrival_every", 900}, {"takeoff_every", 900}, {"pair_chance", -1}};
    struct ambience_effect *e = grids_effect(birds(), 96, 54, 77, set, 6);
    for (int i = 0; i < 4; i++) {
        (void)fire(e, "bird-land");
    }
    CHECK(step_until(e, perched, 4, 260));
    CHECK(fire(e, "ending"));
    EXPECT_EQ(birds()->lifecycle(e->self), ambience_lifecycle_ending);
    grids_steps(e, 80);
    EXPECT_EQ(birds()->lifecycle(e->self), ambience_lifecycle_ended);
    EXPECT_EQ(view(e)->birds_len, 0);
    grids_steps(e, 20);
    EXPECT_EQ(birds()->lifecycle(e->self), ambience_lifecycle_ended);
    EXPECT_EQ(view(e)->birds_len, 0);
    CHECK(fire(e, "intro"));
    EXPECT_EQ(birds()->lifecycle(e->self), ambience_lifecycle_intro);
    ambience_effect_drop(e);
}

TEST(frames_hash_to_what_the_go_painted) {
    static const struct grids_setting busy[] = {{"arrival_every", 40}, {"takeoff_every", 150}, {"bob_chance", 0.02},
                                                {"wire_count", 2},      {"max_birds", 30},      {"pair_chance", 0.8}};
    static const struct grids_setting night[] = {{"sky_hue", 220},      {"sky_sat", 0.3},  {"top_light", 0.08},
                                                 {"horizon_light", 0.4}, {"horizon_y", 0.6}, {"wire_y", 0.3},
                                                 {"wire_sag", 9},        {"perch_spacing", 3}};
    static const struct grids_setting short_end[] = {
        {"ending_dur", 60}, {"outro_every", 10}, {"residual_life", 30}, {"arrival_every", 30}, {"pair_chance", -1}};
    static const struct grids_setting crowd[] = {
        {"intro_dur", 200}, {"intro_land_every", 10}, {"intro_target", 20}, {"flock_chance", -1}};
    static const struct grids_case cases[] = {
        {0xf9b865d56bbe1c6aU, 1, nullptr, 0, "bird-land", nullptr, 160, 80, 20, 2, 0},
        {0x06d475d52db3ad1dU, 1, busy, 6, "flock-takeoff", "bird-bob", 320, 180, 900, 700, 850},
        {0x5b8964780fcc3269U, 42, night, 8, "intro", "single-takeoff", 384, 216, 5000, 4950, 4990},
        {0xba92e6edd48610d8U, 7, short_end, 5, "quiet-wire", "ending", 97, 55, 3000, 2900, 2950},
        {0xb27c5d41ffc3998eU, 3, crowd, 4, "intro", "quiet-wire", 1920, 1080, 600, 50, 560},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        EXPECT_EQ(grids_case_hash(birds(), &cases[i]), cases[i].hash);
    }
}
