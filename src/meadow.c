// The meadow (ATT-33, ATT-43): at-terminal's dusk meadow as an effect. A dithered sky, drifting
// clouds, hills with copses, a winding path, flower beds, grass swaying in gusts, butterflies,
// pollen and dark foreground grass, painted in code; its palette keeps every pixel under a fifth
// of white's luminance so light text reads over it.
//
// The scene is a pure function of time, so its state is the tick alone: it steps at the world's 60
// ticks a second and moves in whole scene frames, settings.fps of them a second. A grid taller
// than the art height draws each art pixel as a square of cells, so the meadow keeps its 16-bit
// proportions on any grid.
//
// The painting is the Go's sim/meadow_paint.go line for line, itself scene.rs's: float32
// throughout, every float to int conversion saturating as Rust's `as` does (meadow_mi), so the
// pixels are the same.
#include <float.h>
#include <string.h>

#include "ambience_internal.h"

static constexpr int meadow_fps = 8;
static constexpr int meadow_art_height = 216;

struct meadow_settings {
    // Scene frames a second: slow, as a 16-bit game's idle scenery moved.
    int fps;
    // Scales the scene's clock: clouds, gusts, butterflies and pollen.
    double speed;
};

static const struct ambience_knob meadow_knobs[] = {
    {.key = AMBIENCE_S("fps"),
     .label = AMBIENCE_S("frame rate"),
     .slot = ambience_slot_lever,
     .group = AMBIENCE_S("motion"),
     .type = ambience_knob_int,
     .min = 4,
     .max = 15,
     .step = 1,
     .def = meadow_fps,
     .description = AMBIENCE_S("Scene frames a second: the meadow moves in steps, as a 16-bit game's idle scenery did."),
     .store = ambience_store_int,
     .offset = offsetof(struct meadow_settings, fps)},
    {.key = AMBIENCE_S("speed"),
     .label = AMBIENCE_S("speed"),
     .slot = ambience_slot_lever,
     .group = AMBIENCE_S("motion"),
     .type = ambience_knob_float,
     .min = 0.5,
     .max = 2,
     .step = 0.05,
     .def = 1,
     .description = AMBIENCE_S("How fast the meadow's clock runs: clouds, gusts through the grass, butterflies and pollen."),
     .store = ambience_store_double,
     .offset = offsetof(struct meadow_settings, speed)},
};

struct meadow {
    struct allocator *a;
    struct ambience_grid grid;
    struct ambience_rng rng;
    struct meadow_settings settings;
    int64_t tick;
    struct ambience_log log;

    uint8_t *art;
    size_t art_cap;
    int64_t painted_at; // the scene frame the grid shows; -1 when it must repaint
    struct meadow_settings painted_settings;
};

static void meadow_settle(void *settings) {
    struct meadow_settings *s = settings;
    if (s->fps <= 0) {
        s->fps = meadow_fps;
    }
    if (s->fps > 60) {
        s->fps = 60;
    }
    if (s->speed <= 0) {
        s->speed = 1;
    }
}

// ---- the painting

// Rust's `f32 as i32`: toward zero, saturating at the i32 range, NaN as 0.
static int meadow_mi(float f) {
    if (f != f) {
        return 0;
    }
    if (f >= (float)INT32_MAX) {
        return INT32_MAX;
    }
    if (f <= (float)INT32_MIN) {
        return INT32_MIN;
    }
    return (int)f;
}

static float meadow_sinf(float x) {
    return (float)musl_sin((double)x);
}
static float meadow_sqrtf(float x) {
    return (float)sqrt((double)x);
}
static float meadow_floorf(float x) {
    return (float)floor((double)x);
}
static float meadow_ceilf(float x) {
    return (float)ceil((double)x);
}
static float meadow_roundf(float x) {
    return (float)round((double)x);
}
static float meadow_absf(float x) {
    return (float)fabs((double)x);
}

static float meadow_clampf(float x, float lo, float hi) {
    if (x < lo) {
        return lo;
    }
    if (x > hi) {
        return hi;
    }
    return x;
}

// Rust's f32::rem_euclid.
static float meadow_rem_euclidf(float a, float b) {
    float r = (float)musl_fmod((double)a, (double)b);
    if (r < 0) {
        return r + meadow_absf(b);
    }
    return r;
}

static int meadow_absi(int x) {
    return x < 0 ? -x : x;
}
static int meadow_mini(int a, int b) {
    return a < b ? a : b;
}
static int meadow_maxi(int a, int b) {
    return a > b ? a : b;
}
// Rust's f32::min and f32::max.
static float meadow_minf(float a, float b) {
    return b < a ? b : a;
}
static float meadow_maxf(float a, float b) {
    return b > a ? b : a;
}

// How many grid cells one art pixel covers for a grid height cells tall: a whole number, so every
// art pixel is the same square.
static int meadow_scale_for(int height) {
    return meadow_maxi(meadow_mi(meadow_roundf((float)height / (float)meadow_art_height)), 1);
}

typedef uint8_t meadow_rgb[3];

// The palette: dusky, low and cool. Sky top to horizon, then the hills and the meadow.
static const meadow_rgb meadow_sky[5] = {
    {0x14, 0x1c, 0x33}, {0x1a, 0x26, 0x40}, {0x22, 0x31, 0x4b}, {0x2d, 0x3c, 0x52}, {0x3a, 0x45, 0x56},
};
static const meadow_rgb meadow_cloud_light = {0x4e, 0x58, 0x6c};
static const meadow_rgb meadow_cloud_mid = {0x3f, 0x48, 0x5d};
static const meadow_rgb meadow_cloud_shade = {0x31, 0x3a, 0x50};
static const meadow_rgb meadow_far_hill = {0x1f, 0x33, 0x3c};
static const meadow_rgb meadow_far_hill_light = {0x26, 0x3b, 0x42};
static const meadow_rgb meadow_near_hill = {0x17, 0x2e, 0x2a};
static const meadow_rgb meadow_near_hill_lit = {0x1d, 0x37, 0x2e};
static const meadow_rgb meadow_tree_dark = {0x0f, 0x22, 0x1e};
static const meadow_rgb meadow_tree = {0x16, 0x2e, 0x25};
static const meadow_rgb meadow_tree_light = {0x20, 0x3d, 0x2c};
static const meadow_rgb meadow_trunk = {0x22, 0x1b, 0x1a};
static const meadow_rgb meadow_grass_dark = {0x14, 0x29, 0x1d};
static const meadow_rgb meadow_grass = {0x27, 0x47, 0x2e};
static const meadow_rgb meadow_grass_light = {0x33, 0x57, 0x35};
static const meadow_rgb meadow_pollen = {0x5c, 0x62, 0x55};
static const meadow_rgb meadow_fringe = {0x0c, 0x1a, 0x13};
static const meadow_rgb meadow_path = {0x3a, 0x34, 0x2c};
static const meadow_rgb meadow_path_edge = {0x2c, 0x2e, 0x26};
static const meadow_rgb meadow_path_pebble = {0x48, 0x42, 0x38};

static const meadow_rgb meadow_ground[4] = {
    {0x1d, 0x36, 0x27}, {0x1a, 0x31, 0x24}, {0x17, 0x2c, 0x21}, {0x13, 0x25, 0x1c},
};
static const meadow_rgb meadow_flowers[4] = {
    {0x6b, 0x4f, 0x63}, {0x6e, 0x66, 0x47}, {0x5d, 0x63, 0x6e}, {0x6a, 0x52, 0x48},
};
static const meadow_rgb meadow_butterflies[3] = {
    {0x80, 0x7a, 0x56}, {0x72, 0x78, 0x84}, {0x86, 0x6c, 0x7a},
};

// A 4x4 ordered-dither threshold, 0..16: two neighbouring colours mixed in a fixed pattern.
static const uint8_t meadow_bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};

static uint8_t meadow_bayer_at(int x, int y) {
    return meadow_bayer[y & 3][x & 3];
}

// A stable pseudo-random number in 0..1 for an integer coordinate: the same place is always the
// same tuft, flower or tree.
static float meadow_hash(int x, int y, uint32_t salt) {
    uint32_t h = ((uint32_t)x * 0x8da6b343U) + ((uint32_t)y * 0xd8163841U) + (salt * 0xcb1ab31fU);
    h ^= h >> 13;
    h *= 0x5bd1e995U;
    h ^= h >> 15;
    return (float)(h & 0x00ffffffU) / (float)0x01000000;
}

// One frame's art pixels being painted, RGBA8 row by row.
struct meadow_canvas {
    int w, h;
    uint8_t *px;
};

static void meadow_set(struct meadow_canvas *c, int x, int y, const meadow_rgb col) {
    if (x < 0 || y < 0 || x >= c->w || y >= c->h) {
        return;
    }
    size_t i = (((size_t)y * (size_t)c->w) + (size_t)x) * 4;
    c->px[i] = col[0];
    c->px[i + 1] = col[1];
    c->px[i + 2] = col[2];
    c->px[i + 3] = 0xff;
}

// Bands of the sky colours from the top to the horizon, each band dithered into the next.
static void meadow_paint_sky(struct meadow_canvas *c, int horizon) {
    float span = (float)meadow_maxi(horizon + 6, 1);
    for (int y = 0; y < c->h; y++) {
        float pos = meadow_clampf((float)y / span, 0, 1) * (float)(5 - 1);
        int band = meadow_mini(meadow_maxi(meadow_mi(meadow_floorf(pos)), 0), 5 - 2);
        uint8_t mix = (uint8_t)meadow_mini(meadow_maxi(meadow_mi((pos - (float)band) * 16.0f), 0), 255);
        for (int x = 0; x < c->w; x++) {
            meadow_set(c, x, y, meadow_bayer_at(x, y) < mix ? meadow_sky[band + 1] : meadow_sky[band]);
        }
    }
}

struct meadow_puff {
    float dx, dy, r;
};

static void meadow_cloud(struct meadow_canvas *c, float cloud_x, float cloud_y, const struct meadow_puff puffs[5]) {
    float x0 = FLT_MAX;
    float x1 = -FLT_MAX;
    float y0 = FLT_MAX;
    for (int k = 0; k < 5; k++) {
        x0 = meadow_minf(x0, puffs[k].dx - puffs[k].r);
        x1 = meadow_maxf(x1, puffs[k].dx + puffs[k].r);
        y0 = meadow_minf(y0, puffs[k].dy - puffs[k].r);
    }
    int base = meadow_mi(meadow_roundf(cloud_y));
    for (int y = meadow_mi(meadow_floorf(cloud_y + y0)); y <= base; y++) {
        for (int x = meadow_mi(meadow_floorf(cloud_x + x0)); x <= meadow_mi(meadow_ceilf(cloud_x + x1)); x++) {
            float px = (float)x + 0.5f - cloud_x;
            float py = (float)y + 0.5f - cloud_y;
            // How deep inside the nearest puff, and whether the pixel up and to the left is
            // outside: lit edges face the sun, top left.
            bool inside = false;
            bool lit = false;
            for (int k = 0; k < 5; k++) {
                const struct meadow_puff *p = &puffs[k];
                float d = meadow_sqrtf(((px - p->dx) * (px - p->dx)) + ((py - p->dy) * (py - p->dy)));
                if (d <= p->r) {
                    inside = true;
                    float lx = px - 1.5f - p->dx;
                    float ly = py - 1.5f - p->dy;
                    if (meadow_sqrtf((lx * lx) + (ly * ly)) > p->r - 0.5f && py < p->dy) {
                        lit = true;
                    }
                }
            }
            if (!inside) {
                continue;
            }
            // The bottom row or two in shade, lit edges light, and the rows over them dithered
            // into the shade.
            const uint8_t *col = meadow_cloud_mid;
            if (base - y <= 1 || (!lit && base - y <= 3 && meadow_bayer_at(x, y) < 8)) {
                col = meadow_cloud_shade;
            } else if (lit) {
                col = meadow_cloud_light;
            }
            meadow_set(c, x, y, col);
        }
    }
}

// Drifting right at their own slow speeds and wrapping round, the higher ones slower, as if
// further away.
static void meadow_paint_clouds(struct meadow_canvas *c, int horizon, float t) {
    float wrap = (float)c->w + 80.0f;
    for (int i = 0; i < 6; i++) {
        float height = meadow_hash(i, 0, 11);
        float y = 8.0f + (height * ((float)horizon * 0.55f));
        // Art pixels a second: well under one, so a cloud steps a pixel at a time every few
        // seconds.
        float speed = 0.12f + (0.25f * (y / (float)horizon));
        float start = meadow_hash(i, 1, 11) * wrap;
        float x = meadow_rem_euclidf(start + (t * speed), wrap) - 40.0f;
        float size = 0.7f + (meadow_hash(i, 2, 11) * 0.8f);
        struct meadow_puff puffs[5];
        for (int k = 0; k < 5; k++) {
            float dx = (((float)k - 2.0f) * 6.0f * size) + ((meadow_hash(i, k + 10, 11) - 0.5f) * 4.0f);
            float r = (4.0f + (meadow_hash(i, k + 20, 11) * 4.0f)) * size *
                      (1.0f - ((float)meadow_absi(k - 2) * 0.18f));
            puffs[k] = (struct meadow_puff){dx, -r * 0.45f, r};
        }
        meadow_cloud(c, x, y, puffs);
    }
}

// A rolling line: a few sine waves summed, for a hill's outline at x.
static float meadow_ridge(float x, const float waves[3][3]) {
    float sum = 0;
    for (int i = 0; i < 3; i++) {
        sum += waves[i][0] * meadow_sinf((x * waves[i][1]) + waves[i][2]);
    }
    return sum;
}

static const float meadow_far_waves[3][3] = {{5.0f, 0.031f, 0.4f}, {2.5f, 0.083f, 1.9f}, {1.0f, 0.21f, 0.7f}};
static const float meadow_near_waves[3][3] = {{4.0f, 0.022f, 2.6f}, {2.0f, 0.061f, 0.3f}, {0.8f, 0.17f, 4.1f}};

// A soft blue-green line just above the horizon.
static void meadow_paint_far_hills(struct meadow_canvas *c, int horizon) {
    for (int x = 0; x < c->w; x++) {
        int top = meadow_mi(meadow_roundf((float)horizon - 10.0f - meadow_ridge((float)x, meadow_far_waves)));
        for (int y = top; y <= horizon + 2; y++) {
            meadow_set(c, x, y, y - top < 2 ? meadow_far_hill_light : meadow_far_hill);
        }
    }
}

// A short trunk under a canopy lit from the top left.
static void meadow_paint_tree(struct meadow_canvas *c, int x, int ground, float r) {
    int trunk = meadow_mi(meadow_roundf(r * 0.6f)) + 1;
    for (int y = ground - trunk; y <= ground; y++) {
        meadow_set(c, x, y, meadow_trunk);
    }
    float cy = (float)(ground - trunk) - (r * 0.7f);
    int ri = meadow_mi(meadow_ceilf(r)) + 1;
    for (int dy = -ri; dy <= ri; dy++) {
        for (int dx = -ri; dx <= ri; dx++) {
            float fx = (float)dx;
            float fy = (float)dy;
            // A canopy a little wider than tall.
            float q = fx / 1.15f;
            float d = meadow_sqrtf((q * q) + (fy * fy));
            if (d > r) {
                continue;
            }
            int px = x + dx;
            int py = meadow_mi(meadow_roundf(cy)) + dy;
            bool light = fx + fy < -r * 0.5f;
            bool dark = fx + fy > r * 0.45f || (d > r - 0.8f && fy > 0.0f);
            const uint8_t *col = meadow_tree;
            if (light && meadow_bayer_at(px, py) < 10) {
                col = meadow_tree_light;
            } else if (dark) {
                col = meadow_tree_dark;
            }
            meadow_set(c, px, py, col);
        }
    }
}

static int meadow_near_top(int horizon, int x) {
    return meadow_mi(meadow_roundf((float)horizon - 2.0f - meadow_ridge((float)x, meadow_near_waves)));
}

// Darker, with round trees standing on them.
static void meadow_paint_near_hills(struct meadow_canvas *c, int horizon) {
    for (int x = 0; x < c->w; x++) {
        int top = meadow_near_top(horizon, x);
        for (int y = top; y <= horizon + 6; y++) {
            meadow_set(c, x, y, y - top < 1 ? meadow_near_hill_lit : meadow_near_hill);
        }
    }
    // Trees in copses: one copse of one to five trees in each 70-pixel stretch that gets one,
    // open ground between, the middle ones taller.
    constexpr int stretch = 70;
    for (int i = 0; i <= c->w / stretch; i++) {
        if (meadow_hash(i, 0, 31) < 0.35f) {
            continue;
        }
        int count = 1 + meadow_mi(meadow_hash(i, 1, 31) * 5.0f);
        int start = (i * stretch) + meadow_mi(meadow_hash(i, 2, 31) * (float)(stretch - (count * 7)));
        for (int k = 0; k < count; k++) {
            int x = start + (k * 6) + meadow_mi(meadow_hash(i, k + 10, 31) * 3.0f);
            float middle = 1.0f - (meadow_absf((((float)k + 0.5f) / (float)count) - 0.5f) * 2.0f);
            float r = 2.5f + (middle * 2.5f) + (meadow_hash(i, k + 20, 31) * 1.5f);
            meadow_paint_tree(c, x, meadow_near_top(horizon, x) + 1, r);
        }
    }
}

// How far a blade's tip leans at x and time t: a slow gust rolling across the meadow, -1, 0 or 1.
static int meadow_sway(int x, int y, float t) {
    float wave = meadow_sinf((t * 1.4f) - ((float)x * 0.06f) + ((float)y * 0.03f)) +
                 (0.5f * meadow_sinf((t * 0.6f) - ((float)x * 0.021f)));
    if (wave > 0.85f) {
        return 1;
    }
    if (wave < -0.95f) {
        return -1;
    }
    return 0;
}

// Smooth noise in 0..1: hashed lattice values blended with a smoothstep.
static float meadow_noise(float x, float y, uint32_t salt) {
    float x0 = meadow_floorf(x);
    float y0 = meadow_floorf(y);
    float fx = x - x0;
    float fy = y - y0;
    float sx = fx * fx * (3.0f - (2.0f * fx));
    float sy = fy * fy * (3.0f - (2.0f * fy));
    int ix = meadow_mi(x0);
    int iy = meadow_mi(y0);
    float a = meadow_hash(ix, iy, salt);
    float b = meadow_hash(ix + 1, iy, salt);
    float cc = meadow_hash(ix, iy + 1, salt);
    float d = meadow_hash(ix + 1, iy + 1, salt);
    float top = a + ((b - a) * sx);
    float bottom = cc + ((d - cc) * sx);
    return top + ((bottom - top) * sy);
}

// The ground at (x, depth), depth 0 at the horizon to 1 at the bottom: patches flattened by
// distance, as ground seen at a low angle is.
static float meadow_ground_patch(int x, float depth) {
    float stretch = 0.25f + (depth * 0.75f);
    return (meadow_noise((float)x / (34.0f * stretch), depth * 9.0f, 81) * 0.7f) +
           (meadow_noise((float)x / (11.0f * stretch), depth * 26.0f, 83) * 0.3f);
}

// The path's middle and half-width at depth: it comes in wide at the bottom and wanders off,
// narrowing, towards the hills.
static void meadow_path_at(int w, float depth, float *middle, float *half) {
    *middle = (float)w * (0.62f + (0.12f * meadow_sinf((depth * 4.2f) + 0.8f)) - (0.08f * depth));
    *half = 1.0f + (depth * depth * 16.0f);
}

// A stem tall high and a small head.
static void meadow_paint_flower(struct meadow_canvas *c, int x, int ground, int tall, const meadow_rgb col, int lean) {
    for (int k = 0; k < tall; k++) {
        meadow_set(c, x + (k * 2 >= tall ? lean : 0), ground - k, meadow_grass);
    }
    int hx = x + lean;
    int hy = ground - tall;
    meadow_set(c, hx, hy, col);
    if (tall >= 4) {
        meadow_set(c, hx - 1, hy, col);
        meadow_set(c, hx + 1, hy, col);
        meadow_set(c, hx, hy - 1, col);
    }
}

// blades blades tall pixels high from (x, ground), their tips leaning lean.
static void meadow_paint_tuft(struct meadow_canvas *c, int x, int ground, int blades, int tall, int lean) {
    for (int b = 0; b < blades; b++) {
        int bx = x + b - (blades / 2);
        int h = tall - meadow_absi(b - (blades / 2));
        for (int k = 0; k < meadow_maxi(h, 1); k++) {
            // The upper half leans; the tip catches the light.
            int dx = k * 2 >= h ? lean : 0;
            const uint8_t *col = meadow_grass;
            if (k == h - 1) {
                col = meadow_grass_light;
            } else if (k == 0) {
                col = meadow_grass_dark;
            }
            meadow_set(c, bx + dx, ground - k, col);
        }
    }
}

static float meadow_depth_of(int y, int top, float span) {
    return meadow_clampf((float)(y - top) / span, 0, 1);
}

// Ground in light and dark patches with a dirt path through it, then tufts of grass and beds of
// flowers, larger towards the bottom as if nearer.
static void meadow_paint_field(struct meadow_canvas *c, int horizon, float t) {
    int top = horizon + 3;
    float span = (float)meadow_maxi(c->h - top, 1);
    for (int y = top; y < c->h; y++) {
        float depth = meadow_depth_of(y, top, span);
        float middle, half;
        meadow_path_at(c->w, depth, &middle, &half);
        for (int x = 0; x < c->w; x++) {
            float bayer = (float)meadow_bayer_at(x, y) / 16.0f;
            float edge = half - meadow_absf((float)x - middle);
            if (edge >= 0.0f) {
                // Dirt, its rim dithered into the grass.
                const uint8_t *col = meadow_path;
                if (edge < 1.0f && bayer < 0.5f) {
                    col = meadow_path_edge;
                } else if (meadow_hash(x, y, 89) < 0.06f) {
                    col = meadow_path_pebble;
                }
                meadow_set(c, x, y, col);
                continue;
            }
            // Further is hazier: the far ground leans to the lighter tones.
            float patch = meadow_ground_patch(x, depth) + ((1.0f - depth) * 0.12f);
            int tone = meadow_mi(meadow_clampf((patch * 2.6f) + (bayer * 0.55f) - 0.3f, 0.0f, 3.0f));
            meadow_set(c, x, y, meadow_ground[3 - meadow_mini(tone, 3)]);
        }
    }
    // Tufts on a grid that gets coarser with nearness, painted far to near so nearer ones overlap;
    // thicker on the lighter, lusher patches.
    int y = top + 1;
    while (y < c->h + 6) {
        float depth = meadow_depth_of(y, top, span);
        int cell_w = 5 + meadow_mi(depth * 7.0f);
        int row = y;
        int cx = meadow_mi(-(meadow_hash(row, 0, 41) * (float)cell_w));
        while (cx < c->w + cell_w) {
            int x = cx + meadow_mi(meadow_hash(cx, row, 47) * (float)cell_w);
            cx += cell_w;
            float middle, half;
            meadow_path_at(c->w, depth, &middle, &half);
            if (meadow_absf((float)x - middle) <= half) {
                continue;
            }
            float lush = meadow_ground_patch(x, depth);
            float bed = meadow_noise((float)x / 18.0f, depth * 7.0f, 91);
            float roll = meadow_hash(x, row, 43);
            if (bed > 0.66f && roll < (bed - 0.66f) * 2.2f) {
                int n = 4;
                int at = meadow_maxi(meadow_mi(meadow_noise((float)x / 40.0f, depth * 3.0f, 59) * (float)n), 0) % n;
                meadow_paint_flower(c, x, y, 1 + meadow_mi(depth * 4.0f), meadow_flowers[at], meadow_sway(x, y, t));
            } else if (roll < 0.15f + (lush * 0.45f)) {
                int blades = 1 + meadow_mi(depth * 3.0f);
                if (lush > 0.6f) {
                    blades++;
                }
                int tall = 1 + meadow_mi(depth * 5.0f) + meadow_mi(meadow_hash(x, row, 53) * 2.0f);
                meadow_paint_tuft(c, x, y, blades, tall, meadow_sway(x, y, t));
            }
        }
        y += 2 + meadow_mi(depth * 4.0f);
    }
}

// The foreground: tall dark blades along the bottom edge, nearest of all, swaying wider than the
// meadow behind them.
static void meadow_paint_fringe(struct meadow_canvas *c, float t) {
    int x = meadow_mi(-(meadow_hash(0, 0, 97) * 3.0f));
    while (x < c->w + 2) {
        int tall = 4 + meadow_mi(meadow_noise((float)x / 9.0f, 0.0f, 99) * 9.0f) + meadow_mi(meadow_hash(x, 1, 97) * 3.0f);
        int lean = meadow_sway(x, c->h, t);
        for (int k = 0; k < tall; k++) {
            // The top third leans, the tip twice as far as the rest.
            int dx = 0;
            if (k * 3 >= tall * 2) {
                dx = k == tall - 1 ? lean * 2 : lean;
            }
            meadow_set(c, x + dx, c->h - 1 - k, k >= tall - 2 ? meadow_grass_dark : meadow_fringe);
        }
        x += 1 + meadow_mi(meadow_hash(x, 2, 97) * 3.0f);
    }
}

// Butterflies wandering over the meadow on slow looping paths, wings beating a few times a second.
static void meadow_paint_butterflies(struct meadow_canvas *c, int horizon, uint64_t frame, float t) {
    int count = meadow_mini(meadow_maxi(c->w / 110, 2), 5);
    float low = (float)horizon + 6.0f;
    float high = (float)c->h - 6.0f;
    for (int i = 0; i < count; i++) {
        int seed = (i * 7) + 3;
        float fx = 0.05f + (0.04f * meadow_hash(seed, 0, 61));
        float fy = 0.11f + (0.07f * meadow_hash(seed, 1, 61));
        float cx = meadow_hash(seed, 2, 61) * (float)c->w;
        float x = cx + (meadow_sinf((t * fx) + (meadow_hash(seed, 3, 61) * 6.3f)) * (float)c->w * 0.18f) +
                  (meadow_sinf(t * fx * 2.7f) * 6.0f);
        float mid = (low + high) * 0.5f;
        float y = mid + (meadow_sinf((t * fy) + (meadow_hash(seed, 4, 61) * 6.3f)) * (high - low) * 0.4f) +
                  (meadow_sinf((t * 3.1f) + (float)i) * 1.5f);
        int bx = meadow_mi(meadow_roundf(x));
        int by = meadow_mi(meadow_roundf(y));
        const uint8_t *col = meadow_butterflies[i % 3];
        // Wings open on even beats, folded on odd: two frames, as sprites had.
        bool open = ((frame / 2) + (uint64_t)i) % 2 == 0;
        meadow_set(c, bx, by, meadow_trunk);
        if (open) {
            static const int wings[4][2] = {{-1, -1}, {1, -1}, {-1, 0}, {1, 0}};
            for (int k = 0; k < 4; k++) {
                meadow_set(c, bx + wings[k][0], by + wings[k][1], col);
            }
        } else {
            meadow_set(c, bx, by - 1, col);
        }
    }
}

// Single specks drifting up and across the meadow.
static void meadow_paint_pollen(struct meadow_canvas *c, int horizon, float t) {
    int count = meadow_maxi(c->w / 30, 4);
    float span = (float)(c->h - horizon + 20);
    for (int i = 0; i < count; i++) {
        float x0 = meadow_hash(i, 0, 71) * (float)c->w;
        float rise = 0.6f + (meadow_hash(i, 1, 71) * 0.8f);
        float y = (float)c->h - meadow_rem_euclidf((meadow_hash(i, 2, 71) * span) + (t * rise), span);
        float x = x0 + (meadow_sinf((t * 0.3f) + (float)i) * 4.0f) + (t * 0.4f);
        x = meadow_rem_euclidf(x, (float)c->w);
        meadow_set(c, meadow_mi(meadow_roundf(x)), meadow_mi(meadow_roundf(y)), meadow_pollen);
    }
}

// Paints frame number frame at time t seconds of a w x h art-pixel scene into px (w*h*4 bytes).
// The horizon is laid out from the height, the meadow from the left edge, so a wider grid shows
// more of the same meadow rather than a different one.
static void meadow_paint(uint64_t frame, float t, int w, int h, uint8_t *px) {
    struct meadow_canvas c = {.w = w, .h = h, .px = px};
    int horizon = meadow_mi(meadow_roundf((float)h * 0.56f));
    meadow_paint_sky(&c, horizon);
    meadow_paint_clouds(&c, horizon, t);
    meadow_paint_far_hills(&c, horizon);
    meadow_paint_near_hills(&c, horizon);
    meadow_paint_field(&c, horizon, t);
    meadow_paint_butterflies(&c, horizon, frame, t);
    meadow_paint_fringe(&c, t);
    meadow_paint_pollen(&c, horizon, t);
}

// ---- the calls

static void meadow_init(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings) {
    struct meadow *m = self;
    m->a = a;
    m->rng = ambience_rng_new(seed);
    memcpy(&m->settings, settings, sizeof m->settings);
    m->painted_at = -1;
    ambience_grid_init(&m->grid, a, w, h);
    ambience_log_init(&m->log, a);
}

static void meadow_drop(void *self) {
    struct meadow *m = self;
    ambience_grid_drop(&m->grid);
    ambience_log_drop(&m->log);
    if (m->art != nullptr) {
        ALLOC_DROP(m->a, m->art, m->art_cap);
    }
}

static void meadow_resize(void *self, int w, int h) {
    struct meadow *m = self;
    if (w == m->grid.w && h == m->grid.h) {
        return;
    }
    ambience_grid_resize(&m->grid, w, h);
    m->painted_at = -1;
}

static void meadow_step(void *self) {
    struct meadow *m = self;
    m->tick++;
}

static void meadow_paint_grid(struct meadow *m, int64_t frame) {
    int scale = meadow_scale_for(m->grid.h);
    int aw = (m->grid.w + scale - 1) / scale;
    int ah = (m->grid.h + scale - 1) / scale;
    size_t need = (size_t)aw * (size_t)ah * 4;
    if (m->art_cap < need) {
        if (m->art != nullptr) {
            ALLOC_DROP(m->a, m->art, m->art_cap);
        }
        m->art = ALLOC(m->a, uint8_t, need);
        m->art_cap = need;
    }
    float t = (float)frame / (float)m->settings.fps;
    if (m->settings.speed != 1) {
        t *= (float)m->settings.speed;
    }
    meadow_paint((uint64_t)frame, t, aw, ah, m->art);
    for (int y = 0; y < m->grid.h; y++) {
        size_t row = (size_t)(y / scale) * (size_t)aw * 4;
        for (int x = 0; x < m->grid.w; x++) {
            size_t i = row + ((size_t)(x / scale) * 4);
            *ambience_cell(&m->grid, x, y) = (struct ambience_pixel){
                .filled = true,
                .c = {m->art[i], m->art[i + 1], m->art[i + 2], 0xff},
            };
        }
    }
    m->painted_at = frame;
    m->painted_settings = m->settings;
}

// Paints the scene frame the tick falls in, if the grid doesn't already show it.
static const struct ambience_grid *meadow_frame(void *self) {
    struct meadow *m = self;
    int64_t frame = m->tick * m->settings.fps / 60;
    if (frame != m->painted_at || m->settings.fps != m->painted_settings.fps ||
        m->settings.speed != m->painted_settings.speed) {
        meadow_paint_grid(m, frame);
    }
    return &m->grid;
}

// The meadow has no events: it is the same quiet evening throughout.
static bool meadow_trigger(void *self, str name) {
    (void)self;
    (void)name;
    return false;
}

static const void *meadow_get_settings(void *self) {
    struct meadow *m = self;
    return &m->settings;
}

static void meadow_configure(void *self, const void *settings) {
    struct meadow *m = self;
    memcpy(&m->settings, settings, sizeof m->settings);
}

static void meadow_snapshot(void *self, struct buf *out) {
    struct meadow *m = self;
    ambience_put_i64(out, m->tick);
    ambience_put_u8(out, ambience_lifecycle_running);
    ambience_put_u64(out, m->rng.state);
}

STATUS static enum status meadow_restore(void *self, struct ambience_wire *in, struct error *err) {
    (void)err;
    struct meadow *m = self;
    int64_t tick = ambience_get_i64(in);
    (void)ambience_get_u8(in); // the lifecycle: always running
    uint64_t state = ambience_get_u64(in);
    if (in->bad) {
        return status_ok; // the envelope's check says what was cut short
    }
    m->tick = tick;
    if (state != 0) {
        ambience_rng_set_state(&m->rng, state);
    }
    return status_ok;
}

static void meadow_persist(void *self, struct buf *out) {
    struct meadow *m = self;
    ambience_put_i64(out, m->tick);
    ambience_put_u64(out, m->rng.state);
}

STATUS static enum status meadow_restore_persisted(void *self, struct ambience_wire *in, struct error *err) {
    (void)err;
    struct meadow *m = self;
    int64_t tick = ambience_get_i64(in);
    uint64_t state = ambience_get_u64(in);
    if (in->bad) {
        return status_ok;
    }
    m->tick = tick;
    if (state != 0) {
        ambience_rng_set_state(&m->rng, state);
    }
    return status_ok;
}

// The meadow draws nothing from its generator (the scene is a function of time); it is carried so
// snapshots and replays work as every effect's do.
static void meadow_entropy(void *self, int64_t delta) {
    struct meadow *m = self;
    ambience_rng_mix(&m->rng, delta);
}

static int64_t meadow_tick(void *self) {
    struct meadow *m = self;
    return m->tick;
}

static enum ambience_lifecycle meadow_lifecycle(void *self) {
    (void)self;
    return ambience_lifecycle_running;
}

static struct ambience_log *meadow_log(void *self) {
    struct meadow *m = self;
    return &m->log;
}

const struct ambience_effect_def ambience_meadow = {
    .name = AMBIENCE_S("meadow"),
    // Its sizes and speeds are art pixels at 216 rows.
    .grid_height = meadow_art_height,
    .knobs = meadow_knobs,
    .knob_count = sizeof meadow_knobs / sizeof meadow_knobs[0],
    .settings_size = sizeof(struct meadow_settings),
    .size = sizeof(struct meadow),
    .settle = meadow_settle,
    .init = meadow_init,
    .drop = meadow_drop,
    .resize = meadow_resize,
    .step = meadow_step,
    .frame = meadow_frame,
    .trigger = meadow_trigger,
    .settings = meadow_get_settings,
    .configure = meadow_configure,
    .snapshot = meadow_snapshot,
    .restore = meadow_restore,
    .persist = meadow_persist,
    .restore_persisted = meadow_restore_persisted,
    .entropy = meadow_entropy,
    .tick = meadow_tick,
    .lifecycle = meadow_lifecycle,
    .log = meadow_log,
};
