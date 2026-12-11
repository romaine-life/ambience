// Spider web (the Go's sim/spider_web_test.go): the schema, a default frame that reads as a dewy
// web, a snapshot and a persisted state restored, an ending that holds a still web, a wrap-catch
// that starts the spider and logs, the beads following the glint rate, and frames that hash to
// what the Go painted.
#include "grids.h"

static const struct ambience_effect_def *web(void) {
    return &ambience_spider_web;
}

// The head of src/spider_web.c's struct spider_web, as far as the tests read it.
struct droplet_view {
    int ring, spoke;
    double offset, size, phase;
    int glint_ticks;
};

struct web_view {
    int64_t tick;
    int droplet_count;
    struct droplet_view droplets[84];
    double spider_angle, spider_radius;
    double move_from_a, move_from_r, move_to_a, move_to_r;
    int move_ticks, move_total;
    int wrap_ticks, wrap_total;
    int intro_ticks, intro_total;
    int ending_ticks, ending_total;
    int sway_ticks, sway_total;
    double sway_amp, sway_dir;
    bool ended;
};

static const struct web_view *view(struct ambience_effect *e) {
    return e->self;
}

static bool fire(struct ambience_effect *e, const char *name) {
    return web()->trigger(e->self, str_from(name));
}

// The Go's countSpiderWebBrightPixels: channels summing to 330 or more.
static bool bright(const struct ambience_pixel *p) {
    return p->filled && (int)p->c.r + (int)p->c.g + (int)p->c.b >= 330;
}

static void same_web(struct ambience_effect *a, struct ambience_effect *b) {
    const struct web_view *x = view(a);
    const struct web_view *y = view(b);
    EXPECT_EQ(y->tick, x->tick);
    EXPECT_EQ(y->droplet_count, x->droplet_count);
    for (int i = 0; i < x->droplet_count && i < y->droplet_count; i++) {
        EXPECT_EQ(y->droplets[i].ring, x->droplets[i].ring);
        EXPECT_EQ(y->droplets[i].spoke, x->droplets[i].spoke);
        EXPECT_EQ(y->droplets[i].phase, x->droplets[i].phase);
        EXPECT_EQ(y->droplets[i].glint_ticks, x->droplets[i].glint_ticks);
    }
    EXPECT_EQ(y->spider_angle, x->spider_angle);
    EXPECT_EQ(y->spider_radius, x->spider_radius);
    EXPECT_EQ(y->move_to_a, x->move_to_a);
    EXPECT_EQ(y->move_ticks, x->move_ticks);
    EXPECT_EQ(y->wrap_ticks, x->wrap_ticks);
    EXPECT_EQ(y->ending_ticks, x->ending_ticks);
    EXPECT_EQ(y->sway_ticks, x->sway_ticks);
    EXPECT_EQ(y->sway_amp, x->sway_amp);
    EXPECT_EQ(y->ended, x->ended);
}

TEST(schema_contains_required_knobs_and_lifecycle) {
    EXPECT_STR_EQ(web()->name, STR("spider-web"));
    CHECK(web()->ending_terminal);
    static const char *const keys[] = {"dropletShimmer", "glintRate", "moveChance", "webSway",
                                       "palette",        "introDur",  "endingDur"};
    for (size_t w = 0; w < sizeof keys / sizeof keys[0]; w++) {
        bool found = false;
        for (size_t k = 0; k < web()->knob_count; k++) {
            found = found || str_eq(web()->knobs[k].key, str_from(keys[w]));
        }
        CHECK(found);
    }
    static const char *const triggers[] = {"intro", "ending", "glint", "reposition", "web-sway"};
    for (size_t w = 0; w < sizeof triggers / sizeof triggers[0]; w++) {
        bool found = false;
        for (size_t k = 0; k < web()->knob_count; k++) {
            found = found || str_eq(web()->knobs[k].trigger, str_from(triggers[w]));
        }
        CHECK(found);
    }
}

TEST(default_frame_reads_as_dewy_web) {
    struct ambience_effect *e = grids_effect(web(), 80, 48, 12, nullptr, 0);
    const struct ambience_grid *g = web()->frame(e->self);
    EXPECT_EQ(g->w, 80);
    EXPECT_EQ(g->h, 48);
    CHECK(grids_count(g, 0, 0, g->w, g->h, bright) >= 45);
    CHECK(view(e)->droplet_count >= 30);
    ambience_effect_drop(e);
}

static const struct grids_setting lively[] = {{"glintRate", 1.2}, {"dropletShimmer", 1.4}, {"webSway", 1.1}};

TEST(snapshot_round_trip_replays_frame) {
    struct ambience_effect *a = grids_effect(web(), 80, 48, 99, lively, 3);
    CHECK(fire(a, "glint"));
    CHECK(fire(a, "web-sway"));
    CHECK(fire(a, "wrap-catch"));
    grids_steps(a, 9);
    struct ambience_effect *b = grids_effect(web(), 80, 48, 1, lively, 3);
    CHECK(grids_snapshot_round_trip(a, b));
    same_web(a, b);
    CHECK(ambience_grid_equal(web()->frame(a->self), web()->frame(b->self)));
    for (int i = 0; i < 20; i++) {
        grids_steps(a, 1);
        grids_steps(b, 1);
        same_web(a, b);
        CHECK(ambience_grid_equal(web()->frame(a->self), web()->frame(b->self)));
    }
    ambience_effect_drop(a);
    ambience_effect_drop(b);
}

TEST(persisted_round_trip_mid_ending) {
    static const struct grids_setting set[] = {{"endingDur", 12}};
    struct ambience_effect *a = grids_effect(web(), 64, 40, 17, set, 1);
    CHECK(fire(a, "ending"));
    grids_steps(a, 5);
    struct ambience_effect *b = grids_effect(web(), 64, 40, 1, set, 1);
    CHECK(grids_persisted_round_trip(a, b));
    same_web(a, b);
    EXPECT_EQ(web()->lifecycle(b->self), ambience_lifecycle_ending);
    CHECK(ambience_grid_equal(web()->frame(a->self), web()->frame(b->self)));
    grids_steps(a, 40);
    grids_steps(b, 40);
    same_web(a, b);
    EXPECT_EQ(web()->lifecycle(b->self), ambience_lifecycle_ended);
    CHECK(ambience_grid_equal(web()->frame(a->self), web()->frame(b->self)));
    ambience_effect_drop(a);
    ambience_effect_drop(b);
}

TEST(ending_holds_terminal_stillness) {
    static const struct grids_setting set[] = {{"endingDur", 30}};
    struct ambience_effect *e = grids_effect(web(), 64, 40, 42, set, 1);
    CHECK(fire(e, "ending"));
    EXPECT_EQ(web()->lifecycle(e->self), ambience_lifecycle_ending);
    grids_steps(e, 35);
    EXPECT_EQ(web()->lifecycle(e->self), ambience_lifecycle_ended);
    uint64_t held = grids_hash(web()->frame(e->self));
    grids_steps(e, 20);
    EXPECT_EQ(web()->lifecycle(e->self), ambience_lifecycle_ended);
    EXPECT_EQ(grids_hash(web()->frame(e->self)), held);
    CHECK(!fire(e, "glint")); // the web's own events wait for the next intro
    CHECK(fire(e, "intro"));
    EXPECT_EQ(web()->lifecycle(e->self), ambience_lifecycle_intro);
    ambience_effect_drop(e);
}

TEST(wrap_catch_trigger_logs) {
    struct ambience_effect *e = grids_effect(web(), 64, 40, 7, nullptr, 0);
    struct ambience_log *log = web()->log(e->self);
    CHECK(fire(e, "wrap-catch"));
    CHECK(view(e)->wrap_ticks > 0 && view(e)->move_ticks > 0);
    CHECK(log->len > 0);
    EXPECT_STR_EQ(log->items[log->len - 1].type, STR("wrap-catch"));
    ambience_effect_drop(e);
}

// The beads thin out when the glint rate drops, and new ones hang where none was when it rises.
TEST(beads_follow_the_glint_rate) {
    struct ambience_effect *e = grids_effect(web(), 64, 40, 3, nullptr, 0);
    int before = view(e)->droplet_count;
    static const struct grids_setting sparse[] = {{"glintRate", 0.1}};
    struct ambience_effect *t = grids_effect(web(), 64, 40, 3, sparse, 1);
    web()->configure(e->self, web()->settings(t->self));
    CHECK(view(e)->droplet_count < before);
    EXPECT_EQ(view(e)->droplet_count, 29); // 84 x 0.34, rounded
    static const struct grids_setting dense[] = {{"glintRate", 1.8}};
    struct ambience_effect *u = grids_effect(web(), 64, 40, 3, dense, 1);
    web()->configure(e->self, web()->settings(u->self));
    EXPECT_EQ(view(e)->droplet_count, 66); // 84 x 0.78, rounded
    bool seen[8][12] = {0};
    for (int i = 0; i < view(e)->droplet_count; i++) {
        const struct droplet_view *d = &view(e)->droplets[i];
        CHECK(!seen[d->ring][d->spoke]);
        seen[d->ring][d->spoke] = true;
    }
    ambience_effect_drop(u);
    ambience_effect_drop(t);
    ambience_effect_drop(e);
}

TEST(frames_hash_to_what_the_go_painted) {
    static const struct grids_setting moon[] = {
        {"glintRate", 1.6}, {"moveChance", 0.15}, {"webSway", 1.7}, {"palette", 1}};
    static const struct grids_setting autumn[] = {{"palette", 2}, {"dropletShimmer", 2.4}, {"glintRate", 0.1}};
    static const struct grids_setting misty[] = {{"palette", 3}, {"introDur", 40}, {"endingDur", 60}};
    static const struct grids_setting calm[] = {{"webSway", 0.2}, {"moveChance", 0.16}};
    static const struct grids_case cases[] = {
        {0x49a2d2ff217229c2U, 1, nullptr, 0, "glint", nullptr, 160, 80, 20, 2, 0},
        {0x9ede0aec7c0df6e0U, 1, moon, 4, "wrap-catch", "web-sway", 320, 180, 900, 700, 850},
        {0xf1e379f8b5e95bd5U, 42, autumn, 3, "reposition", "ending", 384, 216, 5000, 4700, 4800},
        {0x9e0d53c392def937U, 7, misty, 3, "ending", "intro", 97, 55, 3000, 2900, 2990},
        {0xd2f74a92acc49eb4U, 3, calm, 2, "intro", "wrap-catch", 1920, 1080, 600, 50, 580},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        EXPECT_EQ(grids_case_hash(web(), &cases[i]), cases[i].hash);
    }
}
