// The procedural effects' shared parts (the Go's sim/modsmall_test.go, and the helpers of
// sim/procedural_renderers.go): mod_small bit for bit as fmod, the colour helpers, the phase
// clock, and named timers and values on the wire.
#include <test_harness.h>

#include <string.h>

#include "../src/ambience_internal.h"

static uint64_t bits(double v) {
    uint64_t b;
    memcpy(&b, &v, sizeof b);
    return b;
}

static bool same(double a, double b) {
    return bits(a) == bits(b) || (isnan(a) && isnan(b));
}

// Effects use mod_small for fmod on their per-pixel paths, so it must give the same pixels.
TEST(mod_small_matches_fmod) {
    static const double ms[] = {2, 360};
    for (size_t k = 0; k < 2; k++) {
        double m = ms[k];
        const double edges[] = {
            0,           -0.0,        m,         2 * m,           3 * m, nextafter(m, 0), nextafter(2 * m, 0),
            nextafter(3 * m, 0), -1, -m, 5 * m, (double)INFINITY, (double)NAN, 1e-300,
        };
        for (size_t i = 0; i < sizeof edges / sizeof edges[0]; i++) {
            CHECK(same(ambience_mod_small(edges[i], m), musl_fmod(edges[i], m)));
        }
        struct ambience_rng r = ambience_rng_new(12);
        for (int i = 0; i < 2000000; i++) {
            double v = ((ambience_rng_float(&r) * 5) - 1) * m;
            if (!same(ambience_mod_small(v, m), musl_fmod(v, m))) {
                CHECK(false);
            }
        }
    }
}

static bool rgb_is(struct ambience_rgba c, uint8_t r, uint8_t g, uint8_t b) {
    return c.r == r && c.g == g && c.b == b && c.a == 255;
}

TEST(hsl_colours) {
    CHECK(rgb_is(ambience_hsl_to_rgb(0, 1, 0.5), 255, 0, 0));
    CHECK(rgb_is(ambience_hsl_to_rgb(120, 1, 0.5), 0, 255, 0));
    CHECK(rgb_is(ambience_hsl_to_rgb(240, 1, 0.5), 0, 0, 255));
    CHECK(rgb_is(ambience_hsl_to_rgb(60, 1, 0.25), 128, 128, 0));
    CHECK(rgb_is(ambience_hsl_to_rgb(0, 0, 1), 255, 255, 255));
    // The renderer's hsl wraps the hue and clamps the rest.
    CHECK(rgb_is(ambience_hsl(-120, 2, 0.5), 0, 0, 255));
    CHECK(rgb_is(ambience_hsl(480, 1, -1), 0, 0, 0));
    CHECK(rgb_is(ambience_mix((struct ambience_rgba){0, 100, 200, 9}, (struct ambience_rgba){100, 0, 0, 9}, 0.5),
                 50, 50, 100));
}

TEST(phase_progress) {
    EXPECT_EQ(ambience_phase_progress(60, 60), 0.0);
    EXPECT_EQ(ambience_phase_progress(60, 1), 1.0);
    EXPECT_EQ(ambience_phase_progress(1, 5), 1.0);
    EXPECT_EQ(ambience_phase_progress(61, 31), 0.5);
}

TEST(jitter_stays_near_its_base) {
    struct ambience_rng r = ambience_rng_new(3);
    for (int i = 0; i < 10000; i++) {
        int n = ambience_jitter_int(&r, 100, 0.3);
        CHECK(n >= 70 && n <= 130);
    }
    EXPECT_EQ(ambience_jitter_int(&r, 0, 0.3), 1);
}

TEST(timers_count_down_and_values_fall_back) {
    struct ambience_proc p;
    ambience_proc_init(&p, alloc_heap(), 8, 4, 9);
    p.timers[2] = 2;
    ambience_proc_advance(&p);
    ambience_proc_advance(&p);
    ambience_proc_advance(&p);
    EXPECT_EQ(p.tick, 3);
    EXPECT_EQ(p.timers[2], 0);
    EXPECT_EQ(ambience_proc_value(&p, 1, 7.5), 7.5);
    ambience_proc_set(&p, 1, 0);
    EXPECT_EQ(ambience_proc_value(&p, 1, 7.5), 0.0);
    ambience_proc_unset(&p, 1);
    EXPECT_EQ(ambience_proc_value(&p, 1, 7.5), 7.5);
    ambience_proc_drop(&p);
}

TEST(state_on_the_wire) {
    struct ambience_proc a;
    ambience_proc_init(&a, alloc_heap(), 8, 4, 9);
    a.tick = 1234;
    a.timers[0] = 17;
    a.timers[7] = 3;
    ambience_proc_set(&a, 5, -2.25);
    (void)ambience_rng_u64(&a.rng);
    struct buf b;
    buf_init(&b, alloc_heap());
    ambience_proc_put(&a, ambience_lifecycle_intro, &b);

    struct ambience_proc c;
    ambience_proc_init(&c, alloc_heap(), 8, 4, 1);
    struct ambience_wire w = ambience_wire_over(buf_str(&b));
    ambience_proc_get(&c, &w);
    CHECK(!w.bad && w.at == b.len);
    EXPECT_EQ(c.tick, 1234);
    EXPECT_EQ(c.timers[0], 17);
    EXPECT_EQ(c.timers[7], 3);
    EXPECT_EQ(ambience_proc_value(&c, 5, 0), -2.25);
    EXPECT_EQ(ambience_proc_value(&c, 4, 8), 8.0);
    EXPECT_EQ(c.rng.state, a.rng.state);

    // Cut short, nothing changes.
    struct ambience_proc d;
    ambience_proc_init(&d, alloc_heap(), 8, 4, 1);
    uint64_t state = d.rng.state;
    w = ambience_wire_over((str){b.ptr, b.len - 1});
    ambience_proc_get(&d, &w);
    CHECK(w.bad);
    EXPECT_EQ(d.tick, 0);
    EXPECT_EQ(d.rng.state, state);
    buf_drop(&b);
    ambience_proc_drop(&a);
    ambience_proc_drop(&c);
    ambience_proc_drop(&d);
}
