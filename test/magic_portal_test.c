// Magic portal (the Go's sim/magic_portal_test.go): the schema's triggers, an ending that holds a
// dark gate, a surge that brightens and settles back, a snapshot and a persisted state restored,
// the ember cap, a shifted rune kept on the ring when the runes are cut, and frames that hash to
// what the Go painted.
#include "grids.h"

static const struct ambience_effect_def *portal(void) {
    return &ambience_magic_portal;
}

// The head of src/magic_portal.c's struct magic_portal, as far as the tests read it.
struct ember_view {
    double x, y, vx, vy;
    int age, life;
    double hue_offset;
};

struct portal_view {
    int64_t tick;
    int intro_ticks, intro_total;
    int ending_ticks, ending_total;
    int final_surge_ticks, final_surge_total;
    int surge_ticks, surge_total;
    int pulse_ticks, pulse_total;
    int quiet_ticks;
    int rune_shift_ticks, rune_shift_total;
    int shifted_rune;
    int64_t last_pulse_beat;
    bool gate_dark;
    int ember_count;
    struct ember_view embers[160];
};

static const struct portal_view *view(struct ambience_effect *e) {
    return e->self;
}

static bool fire(struct ambience_effect *e, const char *name) {
    return portal()->trigger(e->self, str_from(name));
}

// The Go's magicPortalFrameBrightness: every channel of every cell, summed.
static int64_t brightness(struct ambience_effect *e) {
    const struct ambience_grid *g = portal()->frame(e->self);
    int64_t total = 0;
    for (int y = 0; y < g->h; y++) {
        for (int x = 0; x < g->w; x++) {
            const struct ambience_pixel *p = ambience_cell(g, x, y);
            total += (int64_t)p->c.r + p->c.g + p->c.b;
        }
    }
    return total;
}

static void same_portal(struct ambience_effect *a, struct ambience_effect *b) {
    const struct portal_view *x = view(a);
    const struct portal_view *y = view(b);
    EXPECT_EQ(y->tick, x->tick);
    EXPECT_EQ(y->ending_ticks, x->ending_ticks);
    EXPECT_EQ(y->pulse_ticks, x->pulse_ticks);
    EXPECT_EQ(y->quiet_ticks, x->quiet_ticks);
    EXPECT_EQ(y->rune_shift_ticks, x->rune_shift_ticks);
    EXPECT_EQ(y->shifted_rune, x->shifted_rune);
    EXPECT_EQ(y->last_pulse_beat, x->last_pulse_beat);
    EXPECT_EQ(y->gate_dark, x->gate_dark);
    EXPECT_EQ(y->ember_count, x->ember_count);
    for (int i = 0; i < x->ember_count && i < y->ember_count; i++) {
        EXPECT_EQ(y->embers[i].x, x->embers[i].x);
        EXPECT_EQ(y->embers[i].age, x->embers[i].age);
    }
    CHECK(ambience_grid_equal(portal()->frame(a->self), portal()->frame(b->self)));
}

TEST(schema_contains_triggers) {
    EXPECT_STR_EQ(portal()->name, STR("magic-portal"));
    CHECK(portal()->ending_terminal);
    static const char *const want[] = {"pulse", "power-surge", "ember-burst", "rune-shift", "quiet-gate", "intro",
                                       "ending"};
    for (size_t w = 0; w < sizeof want / sizeof want[0]; w++) {
        bool found = false;
        for (size_t k = 0; k < portal()->knob_count; k++) {
            found = found || str_eq(portal()->knobs[k].trigger, str_from(want[w]));
        }
        CHECK(found);
    }
}

TEST(ending_terminal_gate_dark) {
    static const struct grids_setting set[] = {
        {"ending_dur", 24}, {"final_surge_dur", 10}, {"ember_tail", 12}, {"ember_life", 12}, {"burst_embers", 6}};
    struct ambience_effect *e = grids_effect(portal(), 96, 54, 3, set, 5);
    grids_steps(e, 8);
    int64_t before = brightness(e);
    CHECK(before >= 40000);
    CHECK(fire(e, "ending"));
    EXPECT_EQ(portal()->lifecycle(e->self), ambience_lifecycle_ending);
    grids_steps(e, 80);
    CHECK(view(e)->gate_dark);
    EXPECT_EQ(portal()->lifecycle(e->self), ambience_lifecycle_ended);
    int64_t after = brightness(e);
    CHECK(after < before / 4);
    grids_steps(e, 24);
    CHECK(view(e)->gate_dark);
    EXPECT_EQ(brightness(e), after);
    CHECK(fire(e, "intro"));
    EXPECT_EQ(portal()->lifecycle(e->self), ambience_lifecycle_intro);
    ambience_effect_drop(e);
}

TEST(power_surge_returns_to_baseline) {
    static const struct grids_setting set[] = {
        {"pulse_period", 1000}, {"surge_dur", 24}, {"surge_mult", 2.4}, {"burst_embers", 5}, {"ember_life", 16}};
    struct ambience_effect *e = grids_effect(portal(), 96, 54, 5, set, 5);
    grids_steps(e, 60);
    int64_t baseline = brightness(e);
    CHECK(fire(e, "power-surge"));
    grids_steps(e, 12);
    CHECK(brightness(e) > baseline);
    grids_steps(e, 90);
    int64_t settled = brightness(e);
    int64_t off = settled > baseline ? settled - baseline : baseline - settled;
    CHECK((double)off <= (double)baseline * 0.12);
    CHECK(!view(e)->gate_dark);
    ambience_effect_drop(e);
}

TEST(snapshot_round_trip) {
    static const struct grids_setting set[] = {{"pulse_period", 80}, {"burst_embers", 9}, {"quiet_dur", 40}};
    struct ambience_effect *a = grids_effect(portal(), 90, 50, 11, set, 3);
    grids_steps(a, 12);
    CHECK(fire(a, "pulse"));
    CHECK(fire(a, "rune-shift"));
    CHECK(fire(a, "quiet-gate"));
    CHECK(!fire(a, "nonsense"));
    grids_steps(a, 6);
    struct ambience_effect *b = grids_effect(portal(), 90, 50, 99, nullptr, 0);
    portal()->configure(b->self, portal()->settings(a->self));
    CHECK(grids_snapshot_round_trip(a, b));
    same_portal(a, b);
    grids_steps(a, 12);
    grids_steps(b, 12);
    same_portal(a, b);
    ambience_effect_drop(a);
    ambience_effect_drop(b);
}

// A persisted gate restored mid-ending decays and goes dark the same way.
TEST(persisted_round_trip_mid_ending) {
    static const struct grids_setting set[] = {{"ending_dur", 40}, {"ember_tail", 20}, {"burst_p", 0.02}};
    struct ambience_effect *a = grids_effect(portal(), 80, 48, 4, set, 3);
    grids_steps(a, 300);
    CHECK(fire(a, "ending"));
    grids_steps(a, 10);
    struct ambience_effect *b = grids_effect(portal(), 80, 48, 8, set, 3);
    CHECK(grids_persisted_round_trip(a, b));
    EXPECT_EQ(portal()->lifecycle(b->self), ambience_lifecycle_ending);
    same_portal(a, b);
    grids_steps(a, 60);
    grids_steps(b, 60);
    EXPECT_EQ(portal()->lifecycle(b->self), ambience_lifecycle_ended);
    same_portal(a, b);
    ambience_effect_drop(a);
    ambience_effect_drop(b);
}

// At most 160 embers are in the air, the oldest going first.
TEST(embers_cap_at_160) {
    static const struct grids_setting set[] = {{"burst_embers", 80}, {"ember_life", 360}};
    struct ambience_effect *e = grids_effect(portal(), 96, 54, 6, set, 2);
    for (int i = 0; i < 5; i++) {
        CHECK(fire(e, "ember-burst"));
    }
    EXPECT_EQ(view(e)->ember_count, 160);
    ambience_effect_drop(e);
}

// Cutting the runes keeps a shifted rune on the ring.
TEST(configure_keeps_shifted_rune_on_ring) {
    static const struct grids_setting many[] = {{"rune_count", 32}};
    struct ambience_effect *e = grids_effect(portal(), 96, 54, 7, many, 1);
    for (int i = 0; i < 64 && view(e)->shifted_rune < 6; i++) {
        CHECK(fire(e, "rune-shift"));
    }
    CHECK(view(e)->shifted_rune >= 6);
    static const struct grids_setting few[] = {{"rune_count", 6}};
    struct ambience_effect *t = grids_effect(portal(), 96, 54, 7, few, 1);
    portal()->configure(e->self, portal()->settings(t->self));
    EXPECT_EQ(view(e)->shifted_rune, 5);
    ambience_effect_drop(t);
    ambience_effect_drop(e);
}

TEST(frames_hash_to_what_the_go_painted) {
    static const struct grids_setting busy[] = {{"surge_p", 0.003},  {"burst_p", 0.01},    {"shift_p", 0.01},
                                                {"quiet_p", 0.002},  {"rune_count", 20},   {"ring_width", 4}};
    static const struct grids_setting violet[] = {{"hue", 300},         {"sat", 0.5},        {"lmin", 0.9},
                                                  {"lmax", 0.2},        {"pulse_period", 90}, {"ember_rate", 9}};
    static const struct grids_setting decay[] = {
        {"ending_dur", 40}, {"ember_tail", 30}, {"quiet_mult", 0.1}, {"ring_scale", 1.5}};
    static const struct grids_setting wake[] = {
        {"intro_resolve", 30}, {"intro_full", 90}, {"burst_embers", 60}, {"ember_life", 300}};
    static const struct grids_case cases[] = {
        {0x525e770466b36702U, 1, nullptr, 0, "ember-burst", nullptr, 160, 80, 20, 2, 0},
        {0x6c8e3c1d4c4e6916U, 1, busy, 6, "rune-shift", "power-surge", 320, 180, 900, 850, 880},
        {0x619047eb4b65edebU, 42, violet, 6, "intro", "rune-shift", 384, 216, 5000, 4950, 4990},
        {0x6e3940766c5ae0f9U, 7, decay, 4, "quiet-gate", "ending", 97, 55, 3000, 2900, 2950},
        {0xe021054b48598f06U, 3, wake, 4, "intro", "ending", 1920, 1080, 600, 50, 560},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        EXPECT_EQ(grids_case_hash(portal(), &cases[i]), cases[i].hash);
    }
}
