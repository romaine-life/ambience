// Cottage chimney (the Go's sim/cottage_chimney_test.go): the schema's events, a default frame with
// a lit window and smoke, a snapshot and a persisted state restored, an ending that holds dark,
// the intro holding the first puff for the lamp, the caps on puffs and embers, and frames that
// hash to what the Go painted.
#include "grids.h"

static const struct ambience_effect_def *cottage(void) {
    return &ambience_cottage_chimney;
}

// The head of src/cottage_chimney.c's struct cottage, as far as the tests read it.
struct puff_view {
    double x, y, vx, vy;
    int age, life;
    double size, phase;
};

struct ember_view {
    double x, y, vx, vy;
    int age, life;
    double phase;
};

struct cottage_view {
    struct ambience_proc p;
    bool ended;
    int puff_count, ember_count;
    struct puff_view puffs[80];
    struct ember_view embers[24];
};

static const struct cottage_view *view(struct ambience_effect *e) {
    return e->self;
}

static bool fire(struct ambience_effect *e, const char *name) {
    return cottage()->trigger(e->self, str_from(name));
}

// The Go's countWarmWindowPixels.
static bool warm(const struct ambience_pixel *p) {
    return p->filled && p->c.r > 115 && p->c.g > 75 && p->c.b < 95;
}

// The Go's countUpperSmokePixels' test, counted over the upper half.
static bool smoky(const struct ambience_pixel *p) {
    return p->filled && p->c.b >= p->c.r && p->c.b >= p->c.g && p->c.r > 24 && p->c.g > 28;
}

static int count(struct ambience_effect *e, bool upper_half, bool (*pred)(const struct ambience_pixel *)) {
    const struct ambience_grid *g = cottage()->frame(e->self);
    return grids_count(g, 0, 0, g->w, upper_half ? g->h / 2 : g->h, pred);
}

static void same_cottage(struct ambience_effect *a, struct ambience_effect *b) {
    const struct cottage_view *x = view(a);
    const struct cottage_view *y = view(b);
    EXPECT_EQ(y->p.tick, x->p.tick);
    EXPECT_EQ(y->p.rng.state, x->p.rng.state);
    EXPECT_EQ(y->p.has_value, x->p.has_value);
    for (int i = 0; i < AMBIENCE_PROC_SLOTS; i++) {
        EXPECT_EQ(y->p.timers[i], x->p.timers[i]);
    }
    EXPECT_EQ(y->ended, x->ended);
    EXPECT_EQ(y->puff_count, x->puff_count);
    for (int i = 0; i < x->puff_count && i < y->puff_count; i++) {
        EXPECT_EQ(y->puffs[i].x, x->puffs[i].x);
        EXPECT_EQ(y->puffs[i].age, x->puffs[i].age);
    }
    EXPECT_EQ(y->ember_count, x->ember_count);
    for (int i = 0; i < x->ember_count && i < y->ember_count; i++) {
        EXPECT_EQ(y->embers[i].y, x->embers[i].y);
    }
    CHECK(ambience_grid_equal(cottage()->frame(a->self), cottage()->frame(b->self)));
}

TEST(schema_contains_events) {
    EXPECT_STR_EQ(cottage()->name, STR("cottage-chimney"));
    CHECK(cottage()->ending_terminal);
    static const char *const want[] = {"puff-emit", "wind-gust", "lamp-flicker", "embers", "quiet-night", "intro",
                                       "ending"};
    for (size_t w = 0; w < sizeof want / sizeof want[0]; w++) {
        bool found = false;
        for (size_t k = 0; k < cottage()->knob_count; k++) {
            found = found || str_eq(cottage()->knobs[k].trigger, str_from(want[w]));
        }
        CHECK(found);
    }
}

TEST(default_frame_has_window_and_smoke) {
    struct ambience_effect *e = grids_effect(cottage(), 96, 54, 12, nullptr, 0);
    grids_steps(e, 90);
    CHECK(view(e)->puff_count > 0);
    CHECK(count(e, false, warm) >= 6);
    CHECK(count(e, true, smoky) >= 12);
    ambience_effect_drop(e);
}

static const struct grids_setting breezy[] = {
    {"puff_every", 18}, {"puff_life", 120}, {"wind", 0.08}, {"window_hue", 42}, {"window_glow", 0.7}};

TEST(snapshot_round_trip) {
    struct ambience_effect *a = grids_effect(cottage(), 80, 48, 99, breezy, 5);
    CHECK(fire(a, "puff-emit"));
    CHECK(fire(a, "wind-gust"));
    CHECK(fire(a, "embers"));
    CHECK(fire(a, "lamp-flicker"));
    grids_steps(a, 25);
    struct ambience_effect *b = grids_effect(cottage(), 80, 48, 1, breezy, 5);
    CHECK(grids_snapshot_round_trip(a, b));
    same_cottage(a, b);
    grids_steps(a, 30);
    grids_steps(b, 30);
    same_cottage(a, b);
    ambience_effect_drop(a);
    ambience_effect_drop(b);
}

// A persisted night restored mid-ending, with final puffs still to go, ends the same way.
TEST(persisted_round_trip_mid_ending) {
    static const struct grids_setting set[] = {{"ending_dur", 40}, {"ending_tail", 20}, {"final_puffs", 6}};
    struct ambience_effect *a = grids_effect(cottage(), 80, 48, 3, set, 3);
    grids_steps(a, 120);
    CHECK(fire(a, "ending"));
    grids_steps(a, 10);
    struct ambience_effect *b = grids_effect(cottage(), 80, 48, 8, set, 3);
    CHECK(grids_persisted_round_trip(a, b));
    EXPECT_EQ(cottage()->lifecycle(b->self), ambience_lifecycle_ending);
    same_cottage(a, b);
    grids_steps(a, 60);
    grids_steps(b, 60);
    EXPECT_EQ(cottage()->lifecycle(b->self), ambience_lifecycle_ended);
    same_cottage(a, b);
    ambience_effect_drop(a);
    ambience_effect_drop(b);
}

TEST(ending_holds_dark) {
    static const struct grids_setting set[] = {{"ending_dur", 8}, {"ending_tail", 8}, {"final_puffs", 1}};
    struct ambience_effect *e = grids_effect(cottage(), 96, 54, 44, set, 3);
    CHECK(fire(e, "ending"));
    EXPECT_EQ(cottage()->lifecycle(e->self), ambience_lifecycle_ending);
    grids_steps(e, 30);
    EXPECT_EQ(cottage()->lifecycle(e->self), ambience_lifecycle_ended);
    EXPECT_EQ(view(e)->puff_count, 0);
    EXPECT_EQ(count(e, false, warm), 0);
    grids_steps(e, 20);
    EXPECT_EQ(cottage()->lifecycle(e->self), ambience_lifecycle_ended);
    EXPECT_EQ(view(e)->puff_count, 0);
    CHECK(fire(e, "intro"));
    EXPECT_EQ(cottage()->lifecycle(e->self), ambience_lifecycle_intro);
    ambience_effect_drop(e);
}

// The intro holds the first puff until the lamp is mostly lit, even with no delay set.
TEST(intro_waits_for_the_lamp) {
    static const struct grids_setting set[] = {{"intro_dur", 60}, {"first_puff_delay", 0}};
    struct ambience_effect *e = grids_effect(cottage(), 96, 54, 5, set, 2);
    CHECK(fire(e, "intro"));
    EXPECT_EQ(view(e)->puff_count, 0);
    grids_steps(e, 25);
    EXPECT_EQ(view(e)->puff_count, 0); // the lamp is under 0.58 until about halfway
    grids_steps(e, 20);
    CHECK(view(e)->puff_count > 0);
    ambience_effect_drop(e);
}

// At most 80 puffs and 24 embers are in the air, the oldest going first.
TEST(puffs_and_embers_cap) {
    static const struct grids_setting set[] = {{"puff_life", 320}};
    struct ambience_effect *e = grids_effect(cottage(), 96, 54, 6, set, 1);
    for (int i = 0; i < 100; i++) {
        CHECK(fire(e, "embers"));
    }
    EXPECT_EQ(view(e)->puff_count, 80);
    EXPECT_EQ(view(e)->ember_count, 24);
    ambience_effect_drop(e);
}

TEST(frames_hash_to_what_the_go_painted) {
    static const struct grids_setting lively[] = {{"gust_p", 0.004}, {"flicker_p", 0.004}, {"ember_p", 0.004},
                                                  {"quiet_p", 0.002}, {"wander", 0.9},      {"plume_width", 34}};
    static const struct grids_setting west[] = {{"wind", -0.18},     {"puff_every", 12}, {"puff_size", 5},
                                                {"smoke_sat", 0.42}, {"sky_light", 0.16}, {"window_glow", 1}};
    static const struct grids_setting last[] = {
        {"ending_dur", 40}, {"ending_tail", 30}, {"final_puffs", 8}, {"quiet_mult", 0.1}};
    static const struct grids_setting quick[] = {
        {"first_puff_delay", 0}, {"intro_dur", 20}, {"rise", 0.32}, {"puff_scatter", 2.2}};
    static const struct grids_case cases[] = {
        {0x61217e6261b01925U, 1, nullptr, 0, "embers", nullptr, 160, 80, 20, 2, 0},
        {0xf7d185ce92ce9849U, 1, lively, 6, "wind-gust", "lamp-flicker", 320, 180, 900, 700, 880},
        {0x048063eeef6a14e9U, 42, west, 6, "intro", "embers", 384, 216, 5000, 4950, 4990},
        {0xe0cc9b8b73596998U, 7, last, 4, "quiet-night", "ending", 97, 55, 3000, 2900, 2950},
        {0xd0184a3e30ce4291U, 3, quick, 4, "intro", "puff-emit", 1920, 1080, 600, 50, 590},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        EXPECT_EQ(grids_case_hash(cottage(), &cases[i]), cases[i].hash);
    }
}
