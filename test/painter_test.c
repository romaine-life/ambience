// The painter (the Go's ambience-paint painter_test.go): every effect under the luminance cap, the
// cap itself, the grid that covers the window, and showing, switching, holding and resizing; then
// the painter on its own thread, its frames taken newest-wins.
#include <test_harness.h>

#include <string.h>

#include "../src/ambience_internal.h"
#include "platform.h"

// A painter core on a clock the test sets, keeping the frames it publishes.
struct recorder {
    uint64_t now;
    int frames;
    int w, h, scale;
    double brightest;
};

static uint64_t recorder_now(void *ctx) {
    return ((struct recorder *)ctx)->now;
}

static void recorder_publish(void *ctx, int w, int h, int scale, const uint8_t *px) {
    struct recorder *r = ctx;
    r->frames++;
    r->w = w;
    r->h = h;
    r->scale = scale;
    for (size_t i = 0; i + 3 < (size_t)w * (size_t)h * 4; i += 4) {
        double l = ambience_luminance(px[i], px[i + 1], px[i + 2]);
        r->brightest = l > r->brightest ? l : r->brightest;
    }
}

static void core_new(struct ambience_paint *p, struct recorder *r) {
    *r = (struct recorder){0};
    ambience_paint_init(p, alloc_heap(), 7, AMBIENCE_FPS);
    p->now = recorder_now;
    p->now_ctx = r;
    p->publish = recorder_publish;
    p->publish_ctx = r;
}

TEST(every_effect_stays_under_the_luminance_cap) {
    for (size_t i = 0; i < ambience_effects_len; i++) {
        struct ambience_paint p;
        struct recorder r;
        core_new(&p, &r);
        ambience_paint_size(&p, 1280, 720);
        ambience_paint_show(&p, ambience_effects[i]);
        // Five seconds, a frame each second.
        for (int s = 0; s < 5; s++) {
            ambience_paint_step(&p, AMBIENCE_TICK_RATE);
            ambience_paint_emit(&p);
        }
        EXPECT_EQ(r.frames, 6);
        EXPECT_LT(r.brightest, AMBIENCE_LUM_CAP);
        ambience_paint_drop(&p);
    }
}

TEST(dim_caps_bright_pixels_and_leaves_dark_ones) {
    uint8_t px[] = {
        255,  255,  255,  255, // white
        200,  100,  50,   255, // a bright orange
        0x3a, 0x45, 0x56, 255, // the meadow's sky at the horizon
        0,    0,    0,    0,   // nothing
    };
    ambience_dim(px, sizeof px);
    for (size_t i = 0; i < sizeof px; i += 4) {
        EXPECT_LT(ambience_luminance(px[i], px[i + 1], px[i + 2]), AMBIENCE_LUM_CAP);
    }
    static const uint8_t sky[] = {0x3a, 0x45, 0x56, 255};
    static const uint8_t none[] = {0, 0, 0, 0};
    CHECK(memcmp(&px[8], sky, 4) == 0);
    CHECK(memcmp(&px[12], none, 4) == 0);
    // The orange keeps its hue: its linear channels keep their ratios, to within a byte's rounding.
    double r = ambience_linear(px[4]);
    double g = ambience_linear(px[5]);
    double b = ambience_linear(px[6]);
    double want = ambience_linear(200) / ambience_linear(100);
    EXPECT_LT(fabs((r / g) - want) / want, 0.06);
    want = ambience_linear(100) / ambience_linear(50);
    EXPECT_LT(fabs((g / b) - want) / want, 0.06);
    EXPECT_GE(ambience_luminance(px[4], px[5], px[6]), AMBIENCE_LUM_CAP * 0.9);
}

TEST(grid_covers_the_window_at_a_whole_scale) {
    static const struct {
        const char *effect;
        int sw, sh, w, h, scale;
    } cases[] = {
        {"meadow", 1920, 1080, 384, 216, 5},
        {"meadow", 1921, 1080, 385, 216, 5},
        {"meadow", 2560, 1440, 366, 206, 7},
        {"rain", 1920, 1080, 320, 180, 6},
        {"aurora", 1920, 1080, 384, 216, 5},
        {"meadow", 100, 50, 100, 50, 1},
    };
    struct ambience_paint p;
    struct recorder r;
    core_new(&p, &r);
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        const struct ambience_effect_def *def = ambience_effect_find(str_from(cases[i].effect));
        CHECK(def != nullptr);
        p.screen_w = cases[i].sw;
        p.screen_h = cases[i].sh;
        int w, h, scale;
        ambience_paint_grid(&p, def, &w, &h, &scale);
        EXPECT_EQ(w, cases[i].w);
        EXPECT_EQ(h, cases[i].h);
        EXPECT_EQ(scale, cases[i].scale);
        CHECK(w * scale >= cases[i].sw && h * scale >= cases[i].sh);
    }
    ambience_paint_drop(&p);
}

static int64_t shown_tick(const struct ambience_paint *p) {
    return p->shown->e->def->tick(p->shown->e->self);
}

TEST(show_waits_for_a_size_and_resumes_where_it_stood) {
    struct ambience_paint p;
    struct recorder r;
    core_new(&p, &r);
    const struct ambience_effect_def *meadow = ambience_effect_find(STR("meadow"));
    ambience_paint_show(&p, meadow);
    EXPECT_EQ(r.frames, 0); // nothing painted before the window's size is known
    ambience_paint_size(&p, 1920, 1080);
    EXPECT_EQ(r.frames, 1);
    EXPECT_EQ(r.w, 384);
    EXPECT_EQ(r.scale, 5);
    ambience_paint_step(&p, 500);
    int64_t tick = shown_tick(&p);

    // Rain, at its own height (180 rows, scale 6); the meadow waits while it shows.
    ambience_paint_show(&p, ambience_effect_find(STR("rain")));
    EXPECT_EQ(r.frames, 2);
    EXPECT_EQ(r.w, 320);
    EXPECT_EQ(r.h, 180);
    EXPECT_EQ(r.scale, 6);
    ambience_paint_step(&p, 30);

    // Showing the meadow again keeps its simulation and paints once.
    ambience_paint_show(&p, meadow);
    EXPECT_EQ(shown_tick(&p), tick);
    EXPECT_EQ(r.frames, 3);

    // Held, a resize paints one frame at the new size from where it stands, and stays held.
    ambience_paint_hold(&p);
    CHECK(!ambience_paint_moving(&p));
    EXPECT_EQ(r.frames, 3);
    ambience_paint_size(&p, 800, 600);
    EXPECT_EQ(r.frames, 4);
    EXPECT_EQ(r.w, 800 / 3 + 1);
    CHECK(!ambience_paint_moving(&p));
    EXPECT_EQ(shown_tick(&p), tick);

    // A size of nothing is ignored.
    ambience_paint_size(&p, 0, 600);
    EXPECT_EQ(r.frames, 4);

    ambience_paint_resume(&p);
    CHECK(ambience_paint_moving(&p));
    ambience_paint_drop(&p);
}

// The clock: the ticks owed by the time elapsed, a second's at most, and frames due 12 a second.
TEST(the_clock_steps_what_it_owes) {
    struct ambience_paint p;
    struct recorder r;
    core_new(&p, &r);
    r.now = 1000;
    ambience_paint_size(&p, 320, 180);
    ambience_paint_show(&p, ambience_effect_find(STR("meadow")));
    EXPECT_EQ(ambience_paint_next_frame_at(&p), 1000 + 1000 / AMBIENCE_FPS);
    r.now = 1000 + 250;
    ambience_paint_advance(&p);
    EXPECT_EQ(shown_tick(&p), 15);
    EXPECT_EQ(p.frames_due, 3);
    // The PC asleep for a minute: a second's ticks, then on from now.
    r.now = 1000 + 60250;
    ambience_paint_advance(&p);
    EXPECT_EQ(shown_tick(&p), 15 + AMBIENCE_TICK_RATE);
    EXPECT_EQ(p.frames_due, 60250 * AMBIENCE_FPS / 1000);
    // Resumed after a hold, the clock starts again from now.
    ambience_paint_hold(&p);
    r.now = 999999;
    ambience_paint_resume(&p);
    EXPECT_EQ(p.clock_start, 999999);
    EXPECT_EQ(p.frames_due, 0);
    ambience_paint_drop(&p);
}

// ---- the painter on its thread

struct waiter {
    struct platform_mutex mu;
    struct platform_cond cond;
    int ready;
};

static void waiter_ready(void *ctx) {
    struct waiter *w = ctx;
    platform_mutex_lock(&w->mu);
    w->ready++;
    platform_cond_signal(&w->cond);
    platform_mutex_unlock(&w->mu);
}

// Waits for the ready count to pass seen, at most 10 s; the count.
static int waiter_wait(struct waiter *w, int seen) {
    platform_mutex_lock(&w->mu);
    while (w->ready <= seen) {
        if (!platform_cond_wait_ms(&w->cond, &w->mu, 10000)) {
            break;
        }
    }
    int n = w->ready;
    platform_mutex_unlock(&w->mu);
    return n;
}

TEST(the_thread_paints_and_the_window_takes_the_newest) {
    struct waiter w = {0};
    platform_mutex_init(&w.mu);
    platform_cond_init(&w.cond);
    struct ambience_painter *p;
    struct error err;
    CHECK(ambience_painter_start(alloc_heap(), 0, waiter_ready, &w, &p, &err) == status_ok);

    struct ambience_frame f;
    CHECK(!ambience_painter_take(p, &f)); // nothing painted yet
    CHECK(!ambience_painter_show(p, STR("no-such-effect")));
    CHECK(ambience_painter_show(p, STR("meadow")));
    ambience_painter_size(p, 640, 360);

    int seen = waiter_wait(&w, 0);
    CHECK(seen > 0);
    CHECK(ambience_painter_take(p, &f));
    // 360 rows is scale 2 for the meadow.
    EXPECT_EQ(f.width, 320u);
    EXPECT_EQ(f.height, 180u);
    EXPECT_EQ(f.scale, 2u);
    CHECK(f.pixels != nullptr);
    uint64_t first = f.number;

    // It moves on its own clock: the next ready is a newer frame.
    seen = waiter_wait(&w, seen);
    CHECK(ambience_painter_take(p, &f));
    CHECK(f.number > first);
    double brightest = 0;
    for (size_t i = 0; i < (size_t)f.width * f.height * 4; i += 4) {
        double l = ambience_luminance(f.pixels[i], f.pixels[i + 1], f.pixels[i + 2]);
        brightest = l > brightest ? l : brightest;
        CHECK(f.pixels[i + 3] == 0xff);
    }
    EXPECT_LT(brightest, AMBIENCE_LUM_CAP);

    // Held and resized: one frame at the new size.
    ambience_painter_hold(p);
    ambience_painter_size(p, 1920, 1080);
    for (int tries = 0; tries < 100; tries++) {
        seen = waiter_wait(&w, seen);
        if (ambience_painter_take(p, &f) && f.width == 384) {
            break;
        }
    }
    EXPECT_EQ(f.width, 384u);
    EXPECT_EQ(f.scale, 5u);
    ambience_painter_resume(p);
    ambience_painter_stop(p);
    platform_cond_finish(&w.cond);
    platform_mutex_finish(&w.mu);
}

TEST(stop_with_nothing_shown) {
    struct ambience_painter *p;
    struct error err;
    CHECK(ambience_painter_start(alloc_heap(), 3, nullptr, nullptr, &p, &err) == status_ok);
    ambience_painter_size(p, 64, 36);
    ambience_painter_hold(p);
    ambience_painter_stop(p);
}
