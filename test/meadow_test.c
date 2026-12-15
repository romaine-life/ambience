// The meadow (the Go's sim/meadow_test.go): its settings, its scale, frames that are a pure
// function of the tick, painted under the luminance cap, and a snapshot that restores the same
// scene. Its frames hash to what the Go painted, so the port paints the same pixels.
#include <test_harness.h>

#include <string.h>

#include "../src/ambience_internal.h"

static const struct ambience_effect_def *meadow(void) {
    return &ambience_meadow;
}

// A meadow of w x h cells with fps and speed set (0 for the defaults).
static struct ambience_effect *meadow_new(int w, int h, int64_t seed, int fps, double speed) {
    struct ambience_effect *e = ambience_effect_new(alloc_heap(), meadow(), w, h, seed, nullptr);
    alignas(max_align_t) unsigned char s[64];
    if (meadow()->settings_size > sizeof s) {
        fault("meadow_test: the meadow's settings don't fit the test's");
    }
    memcpy(s, meadow()->settings(e->self), meadow()->settings_size);
    if (!ambience_settings_set(meadow()->knobs, meadow()->knob_count, s, STR("fps"), fps) ||
        !ambience_settings_set(meadow()->knobs, meadow()->knob_count, s, STR("speed"), speed)) {
        fault("meadow_test: the meadow has no fps or speed");
    }
    ambience_effect_configure(e, s);
    return e;
}

static void steps(struct ambience_effect *e, int n) {
    for (int i = 0; i < n; i++) {
        e->def->step(e->self);
    }
}

// FNV-1a over every cell's RGBA, as the Go program that printed the golden values hashed them.
static uint64_t grid_hash(const struct ambience_grid *g) {
    uint64_t h = 14695981039346656037U;
    for (int y = 0; y < g->h; y++) {
        for (int x = 0; x < g->w; x++) {
            const struct ambience_pixel *p = ambience_cell(g, x, y);
            const uint8_t b[4] = {p->c.r, p->c.g, p->c.b, p->c.a};
            for (int i = 0; i < 4; i++) {
                h ^= b[i];
                h *= 1099511628211U;
            }
        }
    }
    return h;
}

TEST(settings_default_to_the_scene) {
    EXPECT_STR_EQ(meadow()->name, STR("meadow"));
    CHECK(meadow()->knob_count > 0);
    struct ambience_effect *e = meadow_new(32, 18, 1, 0, 0);
    double fps = 0;
    double speed = 0;
    const void *s = meadow()->settings(e->self);
    CHECK(ambience_settings_get(meadow()->knobs, meadow()->knob_count, s, STR("fps"), &fps));
    CHECK(ambience_settings_get(meadow()->knobs, meadow()->knob_count, s, STR("speed"), &speed));
    EXPECT_EQ(fps, 8.0);
    EXPECT_EQ(speed, 1.0);
    ambience_effect_drop(e);
}

// The Go's meadow at these sizes, ticks and settings, seed 1, hashed (the values it printed).
TEST(frames_hash_to_what_the_go_painted) {
    static const struct {
        int w, h, ticks, fps;
        double speed;
        uint64_t hash;
    } cases[] = {
        {320, 180, 277, 0, 0, 0xdfd410aa13e50babU},
        {640, 360, 1000, 12, 1.5, 0xf722d38c81093525U},
        {97, 55, 5000, 0, 0, 0xa34602d742e99337U},
        {384, 216, 123457, 0, 0, 0xcbee48006154295eU},
        {2560, 1440, 36000, 15, 0.5, 0x8b807166aabc6065U},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        struct ambience_effect *e = meadow_new(cases[i].w, cases[i].h, 1, cases[i].fps, cases[i].speed);
        steps(e, cases[i].ticks);
        EXPECT_EQ(grid_hash(meadow()->frame(e->self)), cases[i].hash);
        ambience_effect_drop(e);
    }
}

TEST(frame_is_opaque_and_the_same_every_time) {
    struct ambience_effect *a = meadow_new(320, 180, 1, 0, 0);
    struct ambience_effect *b = meadow_new(320, 180, 2, 0, 0);
    steps(a, 277);
    steps(b, 277);
    const struct ambience_grid *ga = meadow()->frame(a->self);
    CHECK(ambience_grid_equal(ga, meadow()->frame(b->self)));
    for (int y = 0; y < ga->h; y++) {
        for (int x = 0; x < ga->w; x++) {
            CHECK(ambience_cell(ga, x, y)->filled && ambience_cell(ga, x, y)->c.a == 0xff);
        }
    }
    ambience_effect_drop(a);
    ambience_effect_drop(b);
}

TEST(moves_in_whole_scene_frames) {
    struct ambience_effect *m = meadow_new(320, 180, 1, 0, 0);
    struct ambience_grid first;
    ambience_grid_init(&first, alloc_heap(), 1, 1);
    ambience_grid_copy(&first, meadow()->frame(m->self));
    // 60 ticks a second at 8 scene frames a second: ticks 0..7 are frame 0.
    steps(m, 7);
    CHECK(ambience_grid_equal(&first, meadow()->frame(m->self)));
    steps(m, 4 * 60);
    CHECK(!ambience_grid_equal(&first, meadow()->frame(m->self)));
    ambience_grid_drop(&first);
    ambience_effect_drop(m);
}

// Every pixel stays under a fifth of white's luminance, so light text reads over it.
TEST(stays_dark_enough_for_light_text) {
    struct ambience_effect *m = meadow_new(384, 216, 1, 0, 0);
    steps(m, 100 * 60 / 8);
    const struct ambience_grid *g = meadow()->frame(m->self);
    double brightest = 0;
    for (int y = 0; y < g->h; y++) {
        for (int x = 0; x < g->w; x++) {
            const struct ambience_pixel *p = ambience_cell(g, x, y);
            double l = ambience_luminance(p->c.r, p->c.g, p->c.b);
            brightest = l > brightest ? l : brightest;
        }
    }
    EXPECT_LT(brightest, AMBIENCE_LUM_CAP);
    ambience_effect_drop(m);
}

// 360 rows is scale 2: the 640x360 grid shows the 320x180 meadow, each art pixel a 2x2 square.
TEST(tall_grid_draws_art_pixels_as_squares) {
    struct ambience_effect *big = meadow_new(640, 360, 1, 0, 0);
    struct ambience_effect *small = meadow_new(320, 180, 1, 0, 0);
    const struct ambience_grid *gb = meadow()->frame(big->self);
    const struct ambience_grid *gs = meadow()->frame(small->self);
    for (int y = 0; y < gb->h; y++) {
        for (int x = 0; x < gb->w; x++) {
            const struct ambience_pixel *p = ambience_cell(gb, x, y);
            const struct ambience_pixel *q = ambience_cell(gs, x / 2, y / 2);
            CHECK(p->filled == q->filled && memcmp(&p->c, &q->c, sizeof p->c) == 0);
        }
    }
    ambience_effect_drop(big);
    ambience_effect_drop(small);
}

// The scale for each window height, as the Go's meadowScaleFor.
TEST(scale_is_a_whole_number_near_a_16_bit_screen) {
    static const int cases[][2] = {{1080, 5}, {1440, 7}, {2160, 10}, {100, 1}, {216, 1}, {360, 2}};
    struct ambience_paint p;
    ambience_paint_init(&p, alloc_heap(), 1, AMBIENCE_FPS);
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        p.screen_w = 1000;
        p.screen_h = cases[i][0];
        int w, h, scale;
        ambience_paint_grid(&p, meadow(), &w, &h, &scale);
        EXPECT_EQ(scale, cases[i][1]);
    }
    ambience_paint_drop(&p);
}

TEST(tiny_sizes_paint) {
    static const int sizes[][2] = {{1, 1}, {2, 3}, {7, 1}, {1, 9}, {0, 0}};
    for (size_t i = 0; i < sizeof sizes / sizeof sizes[0]; i++) {
        struct ambience_effect *m = meadow_new(sizes[i][0], sizes[i][1], 1, 0, 0);
        steps(m, 1);
        const struct ambience_grid *g = meadow()->frame(m->self);
        CHECK(g->w >= 1 && g->h >= 1);
        ambience_effect_drop(m);
    }
}

TEST(snapshot_round_trip) {
    struct ambience_effect *a = meadow_new(96, 54, 99, 12, 1.5);
    steps(a, 500);
    meadow()->entropy(a->self, 12345);
    struct ambience_effect *b = meadow_new(96, 54, 1, 12, 1.5);

    struct buf snap;
    buf_init(&snap, alloc_heap());
    ambience_effect_snapshot(a, &snap);
    struct error err;
    CHECK(ambience_effect_restore(b, buf_str(&snap), &err) == status_ok);
    struct buf again;
    buf_init(&again, alloc_heap());
    ambience_effect_snapshot(b, &again);
    EXPECT_BYTES_EQ(again.ptr, again.len, snap.ptr, snap.len);
    CHECK(ambience_grid_equal(meadow()->frame(a->self), meadow()->frame(b->self)));
    EXPECT_EQ(meadow()->lifecycle(a->self), ambience_lifecycle_running);

    // Cut short, it is refused and says so.
    str cut = buf_str(&snap);
    cut.len -= 3;
    CHECK(ambience_effect_restore(b, cut, &err) == status_failed);
    EXPECT_CONTAINS(error_text(&err), "meadow");
    buf_drop(&again);
    buf_drop(&snap);
    ambience_effect_drop(a);
    ambience_effect_drop(b);
}

TEST(persisted_state_round_trip) {
    struct ambience_effect *a = meadow_new(96, 54, 99, 10, 0.75);
    steps(a, 777);
    struct ambience_effect *b = meadow_new(40, 20, 1, 0, 0);
    struct buf saved;
    buf_init(&saved, alloc_heap());
    ambience_effect_persist(a, &saved);
    struct error err;
    CHECK(ambience_effect_restore_persisted(b, buf_str(&saved), &err) == status_ok);
    EXPECT_EQ(b->w, 96);
    EXPECT_EQ(b->h, 54);
    EXPECT_EQ(meadow()->tick(b->self), 777);
    CHECK(ambience_grid_equal(meadow()->frame(a->self), meadow()->frame(b->self)));
    buf_drop(&saved);
    ambience_effect_drop(a);
    ambience_effect_drop(b);
}
