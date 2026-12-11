// Rain (the Go's sim/rain_test.go): a drop's cues moving together with its size, the overlay a
// near subset of the field, the defaults and an ending's kept zeros, a grid cleared and a drop
// streaked each tick, the sheet and front plane filling the field with no drops, the intro ramping
// the layers and resetting the weather, the ending keeping what falls and narrowing to its lane,
// state restored through a snapshot and a persisted state, a speed lever rescaling falling drops,
// and frames that hash to what the Go painted. The Go's hslToRGB anchors are proc_test's
// hsl_colours; its front-plane wind check reads constants the goldens pin.
#include "grids.h"

static const struct ambience_effect_def *rain(void) {
    return &ambience_rain;
}

// src/rain.c's struct rn_drop.
struct drop_view {
    double row, col;
    struct ambience_rgba color;
    double v_row, v_col;
    int streak_len;
    bool background;
    double depth;
    int width_cells;
    double d_mm;
};

// The head of src/rain.c's struct rain, as far as the tests read it.
struct rain_view {
    int64_t tick;
    int downpour_ticks;
    double downpour_mult;
    int calm_ticks, gust_ticks;
    double gust_wind;
    int intro_ticks, intro_total;
    int ending_ticks, ending_total, ending_fade;
    int ending_splash_left, ending_splash_total;
    struct drop_view *drops;
    size_t drops_len, drops_cap;
    void *splashes;
    size_t splashes_len, splashes_cap;
    struct allocator *a;
    int w, h;
    struct ambience_grid grid;
};

// The head of src/rain.c's struct rn_settings, as far as the tests read it.
struct settings_view {
    double wind, wind_jit, speed, speed_jit;
    int intro_style, intro_dur;
    double intro_sparse, intro_open;
    int intro_seed;
    int ending_style, ending_dur, ending_linger, ending_splashes;
    int streak;
    double fade, drop_width;
    int spawn, burst;
    double hue, hue_sp, sat, lmin, lmax;
    int layers;
    double lbal, overlay;
    double sheet, sheet_alpha;
    int sheet_len;
    double sheet_speed, front, front_alpha;
    int front_len;
    double front_speed;
};

static struct rain_view *view(struct ambience_effect *e) {
    return e->self;
}

static bool fire(struct ambience_effect *e, const char *name) {
    return rain()->trigger(e->self, str_from(name));
}

static int lit(const struct ambience_grid *g) {
    return grids_count(g, 0, 0, g->w, g->h, grids_filled);
}

static int lit_frame(struct ambience_effect *e) {
    return lit(rain()->frame(e->self));
}

// Puts one red drop at (row, col) moving (v_row, v_col), and with splash a splash, in place of
// what falls, through the persisted state as the Go's tests append to r.drops; the counters are
// zeroed and the generator kept.
static void inject(struct ambience_effect *e, double row, double col, double v_row, double v_col, int streak,
                   bool splash) {
    struct buf b;
    buf_init(&b, alloc_heap());
    ambience_put_i64(&b, view(e)->tick);
    ambience_put_i32(&b, 0);
    ambience_put_f64(&b, 0);
    ambience_put_i32(&b, 0);
    ambience_put_i32(&b, 0);
    ambience_put_f64(&b, 0);
    for (int i = 0; i < 4; i++) {
        ambience_put_i32(&b, 0);
    }
    ambience_put_u8(&b, 0);
    for (int i = 0; i < 3; i++) {
        ambience_put_i32(&b, 0);
    }
    ambience_put_u64(&b, 0);
    ambience_put_u32(&b, 1);
    ambience_put_f64(&b, row);
    ambience_put_f64(&b, col);
    ambience_put_u8(&b, 255);
    ambience_put_u8(&b, 100);
    ambience_put_u8(&b, 100);
    ambience_put_f64(&b, v_row);
    ambience_put_f64(&b, v_col);
    ambience_put_i32(&b, streak);
    ambience_put_u8(&b, 0);
    ambience_put_f64(&b, 0);
    ambience_put_i32(&b, 0);
    ambience_put_f64(&b, 0);
    ambience_put_u32(&b, splash ? 1 : 0);
    if (splash) {
        int32_t fields[] = {3, 3, 0, 4, 2};
        for (size_t i = 0; i < 5; i++) {
            ambience_put_i32(&b, fields[i]);
        }
        for (int i = 0; i < 3; i++) {
            ambience_put_u8(&b, 200);
        }
    }
    struct ambience_wire in = ambience_wire_over(buf_str(&b));
    struct error err;
    if (rain()->restore_persisted(e->self, &in, &err) != status_ok || in.bad) {
        fault("inject: the state didn't read");
    }
    buf_drop(&b);
}

static double pearson(const double *xs, const double *ys, size_t n) {
    double sx = 0;
    double sy = 0;
    double sxx = 0;
    double syy = 0;
    double sxy = 0;
    for (size_t i = 0; i < n; i++) {
        sx += xs[i];
        sy += ys[i];
        sxx += xs[i] * xs[i];
        syy += ys[i] * ys[i];
        sxy += xs[i] * ys[i];
    }
    double num = (double)n * sxy - sx * sy;
    double den = sqrt(((double)n * sxx - sx * sx) * ((double)n * syy - sy * sy));
    return den == 0 ? 0 : num / den;
}

// A drop's cues move together, as in real rain: the faster (bigger, nearer) a drop, the wider,
// longer, brighter and nearer it is, and the speeds spread at least twofold. The drops are spawned
// across the screen by an intro's seed.
TEST(cues_move_together) {
    enum { n = 4000 };
    static const struct grids_setting set[] = {{"layers", 2}, {"intro_seed", n}, {"spawn", 1000000}};
    struct ambience_effect *e = grids_effect(rain(), 640, 360, 7, set, 3);
    CHECK(fire(e, "intro"));
    EXPECT_EQ(view(e)->drops_len, (size_t)n);
    static double speed[n], width[n], streak[n], bright[n], depth[n];
    double lo = 1e9;
    double hi = 0;
    for (size_t i = 0; i < n; i++) {
        const struct drop_view *d = &view(e)->drops[i];
        speed[i] = d->v_row;
        width[i] = d->width_cells;
        streak[i] = d->streak_len;
        bright[i] = 0.299 * d->color.r + 0.587 * d->color.g + 0.114 * d->color.b;
        depth[i] = d->depth;
        lo = fmin(lo, d->v_row);
        hi = fmax(hi, d->v_row);
    }
    CHECK(hi / lo >= 2.0);
    CHECK(pearson(speed, width, n) >= 0.2);
    CHECK(pearson(speed, streak, n) >= 0.3);
    CHECK(pearson(speed, bright, n) >= 0.15);
    CHECK(pearson(speed, depth, n) <= -0.2);
    ambience_effect_drop(e);
}

// With the overlay at 0 its grid is empty while the field rains; at 1 it holds drops, each of its
// cells there in the field at least as bright.
TEST(overlay_is_a_near_subset_of_the_field) {
    static const struct grids_setting off_set[] = {{"overlay", 0}, {"spawn", 1}, {"burst", 4}};
    struct ambience_effect *off = grids_effect(rain(), 80, 45, 7, off_set, 3);
    grids_steps(off, 200);
    EXPECT_EQ(lit(rain()->overlay(off->self)), 0);
    CHECK(lit_frame(off) > 0);
    ambience_effect_drop(off);

    static const struct grids_setting on_set[] = {{"overlay", 1}, {"spawn", 1}, {"burst", 4}};
    struct ambience_effect *on = grids_effect(rain(), 80, 45, 7, on_set, 3);
    grids_steps(on, 200);
    const struct ambience_grid *ov = rain()->overlay(on->self);
    const struct ambience_grid *field = rain()->frame(on->self);
    CHECK(lit(ov) > 0);
    for (int y = 0; y < ov->h; y++) {
        for (int x = 0; x < ov->w; x++) {
            const struct ambience_pixel *o = ambience_cell(ov, x, y);
            if (!o->filled) {
                continue;
            }
            const struct ambience_pixel *m = ambience_cell(field, x, y);
            CHECK(m->filled && m->c.r >= o->c.r && m->c.g >= o->c.g && m->c.b >= o->c.b);
        }
    }
    ambience_effect_drop(on);
}

TEST(new_rain_applies_defaults) {
    struct ambience_effect *e = grids_effect(rain(), 10, 10, 1, nullptr, 0);
    CHECK(rain()->fresh_join);
    EXPECT_EQ(rain()->grid_height, 180);
    CHECK(!rain()->ending_terminal);
    const struct settings_view *s = rain()->settings(e->self);
    CHECK(s->fade > 0 && s->hue > 0 && s->streak > 0 && s->layers > 0 && s->lbal > 0);
    CHECK(s->speed >= 1.5 && s->speed <= 2.0);
    EXPECT_EQ(s->spawn, 3);
    EXPECT_EQ(s->burst, 4);
    CHECK(s->front_speed >= 40);
    ambience_effect_drop(e);
}

TEST(ending_defaults_still_allow_explicit_zero_knobs) {
    static const struct grids_setting set[] = {{"ending_dur", 25}};
    struct ambience_effect *e = grids_effect(rain(), 10, 10, 1, set, 1);
    const struct settings_view *s = rain()->settings(e->self);
    EXPECT_EQ(s->ending_dur, 25);
    EXPECT_EQ(s->ending_linger, 0);
    EXPECT_EQ(s->ending_splashes, 0);
    ambience_effect_drop(e);
}

TEST(step_clears_grid_each_tick) {
    static const struct grids_setting set[] = {{"spawn", 1000000}};
    struct ambience_effect *e = grids_effect(rain(), 10, 10, 1, set, 1);
    *ambience_cell(&view(e)->grid, 3, 3) = (struct ambience_pixel){true, {255, 100, 100, 255}};
    grids_steps(e, 1);
    CHECK(!ambience_cell(rain()->frame(e->self), 3, 3)->filled);
    ambience_effect_drop(e);
}

TEST(step_paints_drop_head_and_trail) {
    static const struct grids_setting set[] = {{"speed", 1}, {"streak", 4}, {"fade", 0.9}, {"spawn", 1000000}};
    struct ambience_effect *e = grids_effect(rain(), 20, 20, 1, set, 4);
    inject(e, 0, 10, 1, 0, 4, false);
    grids_steps(e, 1);
    const struct ambience_grid *g = rain()->frame(e->self);
    CHECK(grids_count(g, 10, 0, 11, g->h, grids_filled) >= 2);
    ambience_effect_drop(e);
}

TEST(fast_drop_paints_contiguous_trail) {
    static const struct grids_setting set[] = {{"speed", 3}, {"streak", 5}, {"fade", 0.9}, {"spawn", 1000000}};
    struct ambience_effect *e = grids_effect(rain(), 20, 20, 1, set, 4);
    inject(e, 0, 10, 3, 0, 5, false);
    grids_steps(e, 1);
    for (int y = 0; y <= 3; y++) {
        CHECK(ambience_cell(rain()->frame(e->self), 10, y)->filled);
    }
    ambience_effect_drop(e);
}

TEST(default_rain_builds_a_fuller_field) {
    static const struct grids_setting set[] = {
        {"sheet", 0.6}, {"sheet_alpha", 0.3}, {"sheet_len", 11}, {"sheet_speed", 1.2}};
    struct ambience_effect *e = grids_effect(rain(), 160, 80, 2, set, 4);
    grids_steps(e, 160);
    CHECK(lit_frame(e) >= 1000);
    ambience_effect_drop(e);
}

TEST(sheet_builds_texture_without_drops) {
    static const struct grids_setting set[] = {
        {"spawn", 1}, {"sheet", 0.8}, {"sheet_alpha", 0.5}, {"sheet_len", 10}, {"sheet_speed", 1.5}};
    struct ambience_effect *e = grids_effect(rain(), 80, 40, 2, set, 5);
    view(e)->calm_ticks = 2;
    grids_steps(e, 1);
    CHECK(lit_frame(e) >= 300);
    EXPECT_EQ(view(e)->drops_len, 0);
    ambience_effect_drop(e);
}

TEST(front_plane_builds_streaks_without_drops) {
    static const struct grids_setting set[] = {
        {"spawn", 1000000}, {"front", 0.8}, {"front_alpha", 0.7}, {"front_len", 24}, {"front_speed", 54}};
    struct ambience_effect *e = grids_effect(rain(), 80, 40, 2, set, 5);
    view(e)->calm_ticks = 2;
    grids_steps(e, 4);
    CHECK(lit_frame(e) >= 50);
    EXPECT_EQ(view(e)->drops_len, 0);
    ambience_effect_drop(e);
}

// The columns the front plane lights, by a bit each.
static void lit_columns(struct ambience_effect *e, bool *cols, int *count) {
    const struct ambience_grid *g = rain()->frame(e->self);
    *count = 0;
    for (int x = 0; x < g->w; x++) {
        cols[x] = grids_count(g, x, 0, x + 1, g->h, grids_filled) > 0;
        *count += cols[x] ? 1 : 0;
    }
}

TEST(front_plane_does_not_reuse_one_path_set) {
    static const struct grids_setting set[] = {
        {"spawn", 1000000}, {"front", 0.7}, {"front_alpha", 0.8}, {"front_len", 20}, {"front_speed", 30}};
    struct ambience_effect *e = grids_effect(rain(), 120, 60, 2, set, 5);
    view(e)->calm_ticks = 20;
    grids_steps(e, 6);
    bool first[120];
    bool second[120];
    int first_n = 0;
    int second_n = 0;
    lit_columns(e, first, &first_n);
    grids_steps(e, 8);
    lit_columns(e, second, &second_n);
    CHECK(first_n >= 4 && second_n >= 4);
    CHECK(memcmp(first, second, sizeof first) != 0);
    ambience_effect_drop(e);
}

// Right after the intro fires the field is near empty, not a storm; near its end it is far fuller.
TEST(intro_ramps_the_procedural_layers) {
    static const struct grids_setting set[] = {{"sheet", 0.8},       {"sheet_alpha", 0.6}, {"front", 0.4},
                                               {"front_alpha", 0.6}, {"spawn", 100000},    {"intro_dur", 60}};
    struct ambience_effect *e = grids_effect(rain(), 80, 45, 11, set, 6);
    CHECK(fire(e, "intro"));
    int at_trigger = lit_frame(e);
    grids_steps(e, 5);
    int early = lit_frame(e);
    while (view(e)->tick < 58) {
        grids_steps(e, 1);
    }
    int late = lit_frame(e);
    CHECK(at_trigger <= 40);
    CHECK(late > early * 3);
    ambience_effect_drop(e);
}

TEST(intro_resets_the_weather_and_seeds_leading_drops) {
    static const struct grids_setting set[] = {{"spawn", 1000},      {"intro_style", 1}, {"intro_dur", 40},
                                               {"intro_open", 0.1},  {"intro_sparse", 6}, {"intro_seed", 5}};
    struct ambience_effect *e = grids_effect(rain(), 40, 20, 7, set, 6);
    inject(e, 2, 20, 1, 0, 3, true);
    struct rain_view *v = view(e);
    v->downpour_ticks = 9;
    v->calm_ticks = 7;
    v->gust_ticks = 5;
    v->gust_wind = 1.5;
    v->ending_ticks = 11;
    v->ending_total = 20;
    v->ending_fade = 12;
    v->ending_splash_left = 2;
    v->ending_splash_total = 3;
    CHECK(fire(e, "intro"));
    EXPECT_EQ(v->intro_ticks, 40);
    EXPECT_EQ(v->intro_total, 40);
    CHECK(v->downpour_ticks == 0 && v->calm_ticks == 0 && v->gust_ticks == 0 && v->gust_wind == 0);
    CHECK(v->ending_ticks == 0 && v->ending_total == 0 && v->ending_fade == 0);
    CHECK(v->ending_splash_left == 0 && v->ending_splash_total == 0);
    EXPECT_EQ(v->splashes_len, 0);
    EXPECT_EQ(v->drops_len, 5);
    for (size_t i = 0; i < v->drops_len; i++) {
        CHECK(v->drops[i].col >= 0 && v->drops[i].col <= 4); // within the leading curtain
    }
    ambience_effect_drop(e);
}

TEST(ending_starts_without_a_hard_reset) {
    static const struct grids_setting set[] = {
        {"spawn", 1000}, {"ending_style", 3}, {"ending_dur", 30}, {"ending_linger", 15}, {"ending_splashes", 4}};
    struct ambience_effect *e = grids_effect(rain(), 40, 20, 11, set, 5);
    inject(e, 2, 20, 1, 0, 3, true);
    struct rain_view *v = view(e);
    v->downpour_ticks = 9;
    v->calm_ticks = 7;
    v->gust_ticks = 5;
    v->gust_wind = 1.5;
    v->intro_ticks = 13;
    v->intro_total = 20;
    CHECK(fire(e, "ending"));
    EXPECT_EQ(v->ending_ticks, 45);
    EXPECT_EQ(v->ending_total, 45);
    EXPECT_EQ(v->ending_fade, 30);
    EXPECT_EQ(v->ending_splash_left, 4);
    EXPECT_EQ(v->ending_splash_total, 4);
    CHECK(v->downpour_ticks == 0 && v->calm_ticks == 0 && v->gust_ticks == 0 && v->gust_wind == 0);
    CHECK(v->intro_ticks == 0 && v->intro_total == 0);
    EXPECT_EQ(v->drops_len, 1);
    EXPECT_EQ(v->splashes_len, 1);
    ambience_effect_drop(e);
}

// A left-lane ending's drops fall in a lane narrowing from the left edge: each new drop (still at
// its first tick's row) within the lane's width at that point of the fade.
TEST(ending_lane_narrows) {
    static const struct grids_setting set[] = {{"spawn", 1}, {"ending_style", 1}, {"ending_dur", 400}};
    struct ambience_effect *e = grids_effect(rain(), 40, 20, 5, set, 3);
    CHECK(fire(e, "ending"));
    struct rain_view *v = view(e);
    int late = 0;
    for (int t = 0; t < 400; t++) {
        int elapsed = v->ending_total - v->ending_ticks;
        double fade = fmin(1, (double)elapsed / 399.0);
        double lane = fmax(1, (1 - fade) * 40);
        grids_steps(e, 1);
        for (size_t i = 0; i < v->drops_len; i++) {
            const struct drop_view *d = &v->drops[i];
            if (d->row == d->v_row) { // spawned this tick
                CHECK(d->col >= 0 && d->col <= lane);
                late += fade >= 0.8 ? 1 : 0;
            }
        }
    }
    CHECK(late > 0);
    ambience_effect_drop(e);
}

static void same_rain(struct ambience_effect *a, struct ambience_effect *b) {
    const struct rain_view *x = view(a);
    const struct rain_view *y = view(b);
    EXPECT_EQ(y->tick, x->tick);
    EXPECT_EQ(y->downpour_ticks, x->downpour_ticks);
    EXPECT_EQ(y->calm_ticks, x->calm_ticks);
    EXPECT_EQ(y->gust_ticks, x->gust_ticks);
    EXPECT_EQ(y->gust_wind, x->gust_wind);
    EXPECT_EQ(y->intro_ticks, x->intro_ticks);
    EXPECT_EQ(y->intro_total, x->intro_total);
    EXPECT_EQ(y->ending_ticks, x->ending_ticks);
    EXPECT_EQ(y->ending_total, x->ending_total);
    EXPECT_EQ(y->ending_fade, x->ending_fade);
    EXPECT_EQ(y->ending_splash_left, x->ending_splash_left);
    EXPECT_EQ(y->ending_splash_total, x->ending_splash_total);
    EXPECT_EQ(y->drops_len, x->drops_len);
    EXPECT_EQ(y->splashes_len, x->splashes_len);
}

TEST(persisted_round_trip) {
    static const struct grids_setting set[] = {
        {"speed", 1.2}, {"streak", 4}, {"fade", 0.9}, {"spawn", 2}, {"burst", 2}, {"splash_p", 0.2}};
    struct ambience_effect *a = grids_effect(rain(), 20, 20, 42, set, 6);
    grids_steps(a, 10);
    CHECK(view(a)->drops_len > 0);
    struct ambience_effect *b = grids_effect(rain(), 20, 20, 1, nullptr, 0);
    CHECK(grids_persisted_round_trip(a, b));
    same_rain(a, b);
    CHECK(ambience_grid_equal(rain()->frame(a->self), rain()->frame(b->self)));
    grids_steps(a, 30);
    grids_steps(b, 30);
    same_rain(a, b);
    CHECK(ambience_grid_equal(rain()->frame(a->self), rain()->frame(b->self)));
    ambience_effect_drop(a);
    ambience_effect_drop(b);
}

TEST(persisted_state_keeps_intro_progress) {
    static const struct grids_setting set[] = {{"spawn", 1000}, {"intro_dur", 30}, {"intro_seed", 2}};
    struct ambience_effect *a = grids_effect(rain(), 20, 20, 9, set, 3);
    CHECK(fire(a, "intro"));
    grids_steps(a, 1);
    struct ambience_effect *b = grids_effect(rain(), 20, 20, 1, nullptr, 0);
    CHECK(grids_persisted_round_trip(a, b));
    EXPECT_EQ(rain()->lifecycle(b->self), ambience_lifecycle_intro);
    same_rain(a, b);
    ambience_effect_drop(a);
    ambience_effect_drop(b);
}

TEST(persisted_state_keeps_ending_progress) {
    static const struct grids_setting set[] = {
        {"spawn", 1000}, {"ending_dur", 24}, {"ending_linger", 10}, {"ending_splashes", 5}};
    struct ambience_effect *a = grids_effect(rain(), 20, 20, 15, set, 4);
    CHECK(fire(a, "ending"));
    grids_steps(a, 12);
    struct ambience_effect *b = grids_effect(rain(), 20, 20, 1, nullptr, 0);
    CHECK(grids_persisted_round_trip(a, b));
    EXPECT_EQ(rain()->lifecycle(b->self), ambience_lifecycle_ending);
    same_rain(a, b);
    grids_steps(a, 30);
    grids_steps(b, 30);
    EXPECT_EQ(rain()->lifecycle(b->self), ambience_lifecycle_running);
    same_rain(a, b);
    CHECK(ambience_grid_equal(rain()->frame(a->self), rain()->frame(b->self)));
    ambience_effect_drop(a);
    ambience_effect_drop(b);
}

// A restored snapshot is painted at once, overlay and all, and goes on the same way.
TEST(snapshot_round_trip) {
    static const struct grids_setting set[] = {{"sheet", 0.6},   {"front", 0.35}, {"overlay", 0.6},
                                               {"gust_p", 0.01}, {"splash_p", 0.05}, {"hue_drift", 20}};
    struct ambience_effect *a = grids_effect(rain(), 96, 54, 3, set, 6);
    grids_steps(a, 120);
    CHECK(fire(a, "downpour"));
    CHECK(fire(a, "gust"));
    CHECK(fire(a, "splash"));
    grids_steps(a, 5);
    CHECK(!fire(a, "nonsense"));
    struct ambience_effect *b = grids_effect(rain(), 96, 54, 8, set, 6);
    CHECK(grids_snapshot_round_trip(a, b));
    same_rain(a, b);
    CHECK(ambience_grid_equal(rain()->frame(a->self), rain()->frame(b->self)));
    CHECK(ambience_grid_equal(rain()->overlay(a->self), rain()->overlay(b->self)));
    grids_steps(a, 60);
    grids_steps(b, 60);
    same_rain(a, b);
    CHECK(ambience_grid_equal(rain()->frame(a->self), rain()->frame(b->self)));
    ambience_effect_drop(a);
    ambience_effect_drop(b);
}

// A new speed rescales the drops already falling; a new size lets them go, the same size doesn't.
TEST(speed_lever_rescales_falling_drops_and_resize_lets_them_go) {
    static const struct grids_setting set[] = {{"spawn", 1}};
    struct ambience_effect *e = grids_effect(rain(), 80, 45, 4, set, 1);
    grids_steps(e, 30);
    struct rain_view *v = view(e);
    CHECK(v->drops_len > 0);
    double before = v->drops[0].v_row;
    struct settings_view s = *(const struct settings_view *)rain()->settings(e->self);
    alignas(max_align_t) unsigned char next[1024];
    memcpy(next, rain()->settings(e->self), rain()->settings_size);
    ((struct settings_view *)next)->speed = s.speed * 2;
    ambience_effect_configure(e, next);
    EXPECT_EQ(v->drops[0].v_row, before * 2);
    size_t n = v->drops_len;
    ambience_effect_resize(e, 80, 45);
    EXPECT_EQ(v->drops_len, n);
    ambience_effect_resize(e, 100, 50);
    EXPECT_EQ(v->drops_len, 0);
    EXPECT_EQ(lit_frame(e), 0);
    ambience_effect_drop(e);
}

TEST(frames_hash_to_what_the_go_painted) {
    static const struct grids_setting busy[] = {
        {"downpour_p", 0.002}, {"calm_p", 0.001},     {"gust_p", 0.002},    {"splash_p", 0.01},
        {"sheet", 0.6},        {"front", 0.35},       {"hue_drift", 20},    {"wind_drift", 0.4},
        {"speed_jit", 0.3},    {"wind_jit", 0.4},     {"wind", 0.3}};
    static const struct grids_setting bright[] = {
        {"hue", 30},   {"hue_sp", 40}, {"sat", 0.9},   {"lmin", 0.8},  {"lmax", 0.2},        {"layers", 1},
        {"streak", 16}, {"fade", 0.7}, {"spawn", 1},   {"burst", 8},   {"sheet", 1},         {"front", 1},
        {"intro_style", 2}, {"ending_style", 3}, {"overlay", 0.5}};
    static const struct grids_setting lane[] = {
        {"ending_style", 1}, {"ending_dur", 200}, {"ending_linger", 60}, {"ending_splashes", 8},
        {"splash_size", 7},  {"intro_style", 1},  {"intro_sparse", 12}};
    static const struct grids_setting tall[] = {
        {"sheet", 0.8}, {"front", 0.5}, {"drop_width", 5}, {"intro_dur", 200}, {"intro_style", 3},
        {"intro_seed", 12}, {"gust_str", 3}};
    static const struct grids_case cases[] = {
        {0x0652bdef3d478a9eU, 1, nullptr, 0, "gust", nullptr, 160, 80, 20, 2, 0},
        {0x322edd9421d0253cU, 1, busy, 11, "downpour", "splash", 320, 180, 900, 700, 850},
        {0x366fa5dc2d01ef25U, 42, bright, 15, "intro", "ending", 384, 216, 3000, 2900, 2990},
        {0x8d40f78ceff65de9U, 7, lane, 7, "intro", "ending", 97, 55, 3000, 100, 2800},
        {0xc9e3732b896fbf1cU, 3, tall, 7, "intro", "ending", 1920, 1080, 600, 50, 500},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        EXPECT_EQ(grids_case_hash(rain(), &cases[i]), cases[i].hash);
    }
}

// The overlay too: the near drops alone, as the Go's OverlayGridCopy drew them.
TEST(overlay_hashes_to_what_the_go_painted) {
    static const struct grids_setting set[] = {{"overlay", 0.4}, {"spawn", 1},   {"burst", 6},
                                               {"drop_width", 4}, {"wind", 0.4}, {"wind_jit", 0.5}};
    struct ambience_effect *e = grids_effect(rain(), 320, 180, 5, set, 6);
    for (int t = 0; t < 700; t++) {
        if (t == 300) {
            CHECK(fire(e, "gust"));
        }
        grids_steps(e, 1);
    }
    EXPECT_EQ(grids_hash(rain()->overlay(e->self)), 0x8fd8adfcb0d2a442U);
    ambience_effect_drop(e);
}
