// Distant storm (the Go's sim/distant_storm_test.go): its knobs and events, a flash with its
// afterglow tail, the other events, a quiet horizon holding off lightning, a cloud drift restored
// from a snapshot, an intro that resets events, a frame painted on both sides of the horizon, and
// frames that hash to what the Go painted.
#include "grids.h"

static const struct ambience_effect_def *storm(void) {
    return &ambience_distant_storm;
}

// The slots of src/distant_storm.c's enums.
enum { intro = 0, lightning = 2, afterglow = 3, cloud_drift = 4, thunder = 5, quiet = 6 };
enum { lightning_gain = 0, cloud_drift_bias = 5 };

static int32_t timer(struct ambience_effect *e, int slot) {
    return ((const struct ambience_proc *)e->self)->timers[slot];
}

TEST(schema) {
    EXPECT_STR_EQ(storm()->name, STR("distant-storm"));
    CHECK(storm()->knob_count > 0);
    static const char *const want[] = {"lightning-flash", "afterglow", "cloud-drift", "distant-thunder",
                                       "quiet-horizon",   "intro",     "ending"};
    for (size_t w = 0; w < sizeof want / sizeof want[0]; w++) {
        bool found = false;
        for (size_t k = 0; k < storm()->knob_count; k++) {
            found = found || str_eq(storm()->knobs[k].trigger, str_from(want[w]));
        }
        CHECK(found);
    }
    // The rain-storm knobs it was split from are gone.
    for (size_t k = 0; k < storm()->knob_count; k++) {
        str key = storm()->knobs[k].key;
        CHECK(!str_eq(key, STR("rain_shaft")) && !str_eq(key, STR("squall_p")) && !str_eq(key, STR("calm_p")));
    }
}

TEST(a_flash_leaves_an_afterglow) {
    struct ambience_effect *e = grids_effect(storm(), 160, 80, 13, nullptr, 0);
    CHECK(storm()->trigger(e->self, STR("lightning-flash")));
    CHECK(timer(e, lightning) > 0);
    CHECK(timer(e, afterglow) > 0);
    CHECK(ambience_proc_value(e->self, lightning_gain, 0) > 1);
    ambience_effect_drop(e);
}

TEST(the_other_events) {
    struct ambience_effect *e = grids_effect(storm(), 160, 80, 21, nullptr, 0);
    CHECK(storm()->trigger(e->self, STR("afterglow")));
    CHECK(storm()->trigger(e->self, STR("cloud-drift")));
    CHECK(storm()->trigger(e->self, STR("distant-thunder")));
    CHECK(storm()->trigger(e->self, STR("quiet-horizon")));
    CHECK(timer(e, afterglow) > 0);
    CHECK(timer(e, cloud_drift) > 0);
    CHECK(timer(e, thunder) > 0);
    CHECK(timer(e, quiet) > 0);
    CHECK(!storm()->trigger(e->self, STR("squall")));
    CHECK(!storm()->trigger(e->self, STR("calm")));
    CHECK(!storm()->trigger(e->self, STR("lightning")));
    ambience_effect_drop(e);
}

TEST(a_quiet_horizon_holds_off_lightning) {
    static const struct grids_setting set[] = {{"lightning_p", 1}, {"quiet_horizon_dur", 20}};
    struct ambience_effect *e = grids_effect(storm(), 160, 80, 34, set, 2);
    CHECK(storm()->trigger(e->self, STR("quiet-horizon")));
    grids_steps(e, 5);
    EXPECT_EQ(timer(e, lightning), 0);
    ambience_effect_drop(e);
}

TEST(snapshot_restore) {
    struct ambience_effect *p = grids_effect(storm(), 160, 80, 91, nullptr, 0);
    CHECK(storm()->trigger(p->self, STR("cloud-drift")));
    CHECK(storm()->trigger(p->self, STR("lightning-flash")));
    storm()->step(p->self);
    CHECK(timer(p, cloud_drift) > 0);

    struct ambience_effect *restored = grids_effect(storm(), 160, 80, 7, nullptr, 0);
    CHECK(grids_snapshot_round_trip(p, restored));
    EXPECT_EQ(timer(restored, cloud_drift), timer(p, cloud_drift));
    EXPECT_EQ(ambience_proc_value(restored->self, cloud_drift_bias, 0), ambience_proc_value(p->self, cloud_drift_bias, 0));
    CHECK(ambience_grid_equal(storm()->frame(p->self), storm()->frame(restored->self)));
    ambience_effect_drop(p);
    ambience_effect_drop(restored);
}

TEST(an_intro_resets_events) {
    struct ambience_effect *e = grids_effect(storm(), 160, 80, 5, nullptr, 0);
    CHECK(storm()->trigger(e->self, STR("cloud-drift")));
    CHECK(storm()->trigger(e->self, STR("distant-thunder")));
    CHECK(storm()->trigger(e->self, STR("quiet-horizon")));
    CHECK(storm()->trigger(e->self, STR("intro")));
    CHECK(timer(e, intro) > 0);
    EXPECT_EQ(timer(e, cloud_drift), 0);
    EXPECT_EQ(timer(e, thunder), 0);
    EXPECT_EQ(timer(e, quiet), 0);
    ambience_effect_drop(e);
}

TEST(paints_both_sides_of_the_horizon) {
    struct ambience_effect *e = grids_effect(storm(), 40, 20, 1, nullptr, 0);
    const struct ambience_grid *g = storm()->frame(e->self);
    EXPECT_EQ(g->w, 40);
    EXPECT_EQ(g->h, 20);
    int horizon = 14; // floor(20 * 0.72)
    EXPECT_GE(grids_count(g, 0, 0, g->w, horizon, grids_filled), 1);
    EXPECT_GE(grids_count(g, 0, horizon, g->w, g->h, grids_filled), 1);
    ambience_effect_drop(e);
}

// The flash's defaults are what the Go's storm runs with (5 ticks, x2.5), not its schema's.
TEST(the_flash_defaults_are_what_runs) {
    struct ambience_effect *e = grids_effect(storm(), 16, 9, 1, nullptr, 0);
    double v = 0;
    CHECK(ambience_settings_get(storm()->knobs, storm()->knob_count, storm()->settings(e->self), STR("lightning_dur"), &v));
    EXPECT_EQ(v, 5.0);
    CHECK(ambience_settings_get(storm()->knobs, storm()->knob_count, storm()->settings(e->self), STR("lightning_mult"), &v));
    EXPECT_EQ(v, 2.5);
    ambience_effect_drop(e);
}

TEST(frames_hash_to_what_the_go_painted) {
    static const struct grids_setting chance[] = {
        {"lightning_p", 0.01}, {"afterglow_p", 0.01}, {"cloud_drift_p", 0.01}, {"distant_thunder_p", 0.01}, {"quiet_horizon_p", 0.005}};
    static const struct grids_setting shaped[] = {{"horizon", 0.6}, {"cloud_height", 0.5}, {"lmin", 0.9}, {"lmax", 0.3}};
    static const struct grids_case cases[] = {
        {0xc8980fca85a9b6ebU, 1, nullptr, 0, nullptr, nullptr, 160, 80, 20, 0, 0},
        {0x62c36e4b3ab96b24U, 1, nullptr, 0, "lightning-flash", "distant-thunder", 320, 180, 277, 100, 150},
        {0x67edbc4efe386d56U, 42, chance, 5, "intro", nullptr, 384, 216, 5000, 0, 0},
        {0x6d0bd8e6a4d2bb37U, 7, shaped, 4, "ending", nullptr, 97, 55, 3000, 2900, 0},
        {0xa76177580027ece0U, 3, nullptr, 0, "cloud-drift", "lightning-flash", 1920, 1080, 600, 540, 598},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        EXPECT_EQ(grids_case_hash(storm(), &cases[i]), cases[i].hash);
    }
}
