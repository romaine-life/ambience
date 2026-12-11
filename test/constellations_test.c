// Constellations (the Go's sim/constellations_test.go): the schema, a drawn figure painting lines,
// a snapshot and a persisted state restored, an ending that holds the sky dim, the triggers, and
// frames that hash to what the Go painted.
#include "grids.h"

static const struct ambience_effect_def *constellations(void) {
    return &ambience_constellations;
}

// The head of src/constellations.c's struct constellations, as far as the tests read it.
struct figure_view {
    int set, figure;
    uint64_t seed;
    double scale, offset_x, offset_y, rotation;
    int point_count, edge_count;
    double points[8][2];
    int edges[8][2];
    uint8_t phase;
    int phase_ticks, phase_total;
    int draw_ticks, hold_ticks, dissolve_ticks;
    double progress, fade;
    int shimmer_ticks, shimmer_total;
};

struct sky_view {
    int64_t tick;
    int intro_ticks, intro_total;
    int ending_ticks, ending_total;
    bool ended;
    int quiet_ticks;
    uint64_t sky_seed;
    bool has_figure;
    struct figure_view figure;
};

static const struct sky_view *view(struct ambience_effect *e) {
    return e->self;
}

// Cells brighter than 410 over their three channels (the Go's countConstellationBrightPixels).
static bool bright(const struct ambience_pixel *p) {
    return p->filled && (int)p->c.r + p->c.g + p->c.b > 410;
}

static void same_sky(struct ambience_effect *a, struct ambience_effect *b) {
    EXPECT_EQ(view(b)->tick, view(a)->tick);
    EXPECT_EQ(view(b)->sky_seed, view(a)->sky_seed);
    EXPECT_EQ(view(b)->has_figure, view(a)->has_figure);
    EXPECT_EQ(view(b)->figure.figure, view(a)->figure.figure);
    EXPECT_EQ(view(b)->figure.seed, view(a)->figure.seed);
    EXPECT_EQ(view(b)->figure.phase, view(a)->figure.phase);
    EXPECT_EQ(view(b)->figure.phase_ticks, view(a)->figure.phase_ticks);
    EXPECT_EQ(view(b)->figure.progress, view(a)->figure.progress);
    EXPECT_EQ(view(b)->figure.shimmer_ticks, view(a)->figure.shimmer_ticks);
}

TEST(schema) {
    EXPECT_STR_EQ(constellations()->name, STR("constellations"));
    CHECK(constellations()->ending_terminal);
    static const char *const keys[] = {"twinkle", "starRate", "drawChance", "figureShimmer", "figureSet"};
    for (size_t w = 0; w < sizeof keys / sizeof keys[0]; w++) {
        bool found = false;
        for (size_t k = 0; k < constellations()->knob_count; k++) {
            found = found || str_eq(constellations()->knobs[k].key, str_from(keys[w]));
        }
        CHECK(found);
    }
}

TEST(figure_draw_paints_lines) {
    static const struct grids_setting set[] = {{"figureSet", 1}};
    struct ambience_effect *e = grids_effect(constellations(), 96, 54, 42, set, 1);
    CHECK(constellations()->trigger(e->self, STR("figure-draw")));
    grids_steps(e, 260);
    CHECK(view(e)->has_figure);
    CHECK(view(e)->figure.progress >= 1);
    const struct ambience_grid *g = constellations()->frame(e->self);
    CHECK(grids_count(g, 0, 0, g->w, g->h, bright) >= 30);
    ambience_effect_drop(e);
}

TEST(snapshot_restore_round_trip) {
    static const struct grids_setting set[] = {{"figureSet", 3}};
    struct ambience_effect *src = grids_effect(constellations(), 96, 54, 12, set, 1);
    CHECK(constellations()->trigger(src->self, STR("figure-draw")));
    CHECK(constellations()->trigger(src->self, STR("shimmer")));
    grids_steps(src, 25);
    struct ambience_effect *dst = grids_effect(constellations(), 96, 54, 99, nullptr, 0);
    CHECK(grids_snapshot_round_trip(src, dst)); // which reads back the same snapshot
    same_sky(src, dst);
    CHECK(ambience_grid_equal(constellations()->frame(src->self), constellations()->frame(dst->self)));
    grids_steps(src, 20);
    grids_steps(dst, 20);
    same_sky(src, dst);
    CHECK(ambience_grid_equal(constellations()->frame(src->self), constellations()->frame(dst->self)));
    ambience_effect_drop(src);
    ambience_effect_drop(dst);
}

TEST(persisted_round_trip_and_terminal_ending) {
    static const struct grids_setting set[] = {{"figureSet", 2}};
    struct ambience_effect *src = grids_effect(constellations(), 80, 48, 77, set, 1);
    CHECK(constellations()->trigger(src->self, STR("figure-draw")));
    grids_steps(src, 12);
    struct ambience_effect *dst = grids_effect(constellations(), 80, 48, 1, nullptr, 0);
    CHECK(grids_persisted_round_trip(src, dst));
    CHECK(constellations()->trigger(dst->self, STR("ending")));
    EXPECT_EQ(constellations()->lifecycle(dst->self), ambience_lifecycle_ending);
    grids_steps(dst, 240);
    EXPECT_EQ(constellations()->lifecycle(dst->self), ambience_lifecycle_ended);
    CHECK(!view(dst)->has_figure);
    grids_steps(dst, 30);
    EXPECT_EQ(constellations()->lifecycle(dst->self), ambience_lifecycle_ended);
    CHECK(constellations()->trigger(dst->self, STR("intro")));
    EXPECT_EQ(constellations()->lifecycle(dst->self), ambience_lifecycle_intro);
    ambience_effect_drop(src);
    ambience_effect_drop(dst);
}

// A figure dissolves on its own after drawing and holding, and the quiet sky clears one at once.
TEST(figures_pass_and_the_sky_quiets) {
    struct ambience_effect *e = grids_effect(constellations(), 64, 36, 5, nullptr, 0);
    CHECK(constellations()->trigger(e->self, STR("figure-draw")));
    int life = view(e)->figure.draw_ticks + view(e)->figure.hold_ticks + view(e)->figure.dissolve_ticks;
    grids_steps(e, life + 2);
    CHECK(!view(e)->has_figure);
    CHECK(constellations()->trigger(e->self, STR("shimmer"))); // starts a figure when there is none
    CHECK(view(e)->has_figure && view(e)->figure.shimmer_ticks > 0);
    CHECK(constellations()->trigger(e->self, STR("quiet-sky")));
    CHECK(!view(e)->has_figure);
    EXPECT_EQ(view(e)->quiet_ticks, 600);
    CHECK(constellations()->trigger(e->self, STR("dissolve")));
    CHECK(!constellations()->trigger(e->self, STR("nope")));
    ambience_effect_drop(e);
}

TEST(frames_hash_to_what_the_go_painted) {
    static const struct grids_setting winter[] = {{"figureSet", 1}, {"twinkle", 1.2}, {"figureShimmer", 1.4}};
    static const struct grids_setting busy[] = {{"drawChance", 0.003}, {"starRate", 1.2}, {"figureSet", 3}};
    static const struct grids_setting clamped[] = {{"figureSet", 9}, {"twinkle", -1}, {"starRate", 0.01}};
    static const struct grids_setting summer[] = {{"figureSet", 2}, {"drawChance", 0.002}};
    static const struct grids_case cases[] = {
        {0xc2089b6798bb1290U, 1, nullptr, 0, "figure-draw", nullptr, 160, 80, 20, 5, 0},
        {0x3a893667b3f813bfU, 1, winter, 3, "figure-draw", "shimmer", 320, 180, 900, 500, 800},
        {0xe5e4cd172767e58dU, 42, busy, 3, "intro", "ending", 384, 216, 5000, 100, 4900},
        {0x3f239e12ad81b498U, 7, clamped, 3, "figure-draw", "quiet-sky", 97, 55, 3000, 2500, 2900},
        {0x220f7eb1a4acb08bU, 3, summer, 2, "shimmer", "dissolve", 1920, 1080, 600, 300, 590},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        EXPECT_EQ(grids_case_hash(constellations(), &cases[i]), cases[i].hash);
    }
}
