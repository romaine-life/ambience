// The list of effects (the Go's effects_test.go): sorted by name, each name once, each effect
// built, stepped, resized and painted at its new size; and the names the window reads.
#include <ammon_test.h>

#include <string.h>

#include "../src/ambience_internal.h"

static int name_compare(str a, str b) {
    size_t n = a.len < b.len ? a.len : b.len;
    int c = n == 0 ? 0 : memcmp(a.ptr, b.ptr, n);
    if (c != 0) {
        return c;
    }
    return a.len < b.len ? -1 : a.len > b.len ? 1 : 0;
}

TEST(sorted_unique_and_builds_every_effect) {
    CHECK(ambience_effects_len > 0);
    for (size_t i = 1; i < ambience_effects_len; i++) {
        // Strictly after the one before: sorted, and no name twice.
        CHECK(name_compare(ambience_effects[i - 1]->name, ambience_effects[i]->name) < 0);
    }
    for (size_t i = 0; i < ambience_effects_len; i++) {
        const struct ambience_effect_def *def = ambience_effects[i];
        CHECK(def->knob_count == 0 || def->knobs != nullptr);
        struct ambience_effect *e = ambience_effect_new(alloc_heap(), def, 32, 18, 1, nullptr);
        def->step(e->self);
        ambience_effect_resize(e, 40, 20);
        const struct ambience_grid *g = def->frame(e->self);
        EXPECT_EQ(g->w, 40);
        EXPECT_EQ(g->h, 20);
        if (def->overlay != nullptr) {
            const struct ambience_grid *o = def->overlay(e->self);
            EXPECT_EQ(o->w, 40);
            EXPECT_EQ(o->h, 20);
        }
        ambience_effect_drop(e);
    }
    CHECK(ambience_effect_find(STR("does-not-exist")) == nullptr);
}

TEST(the_window_reads_the_names) {
    EXPECT_EQ(ambience_effect_count(), ambience_effects_len);
    for (size_t i = 0; i < ambience_effect_count(); i++) {
        str name = ambience_effect_name(i);
        CHECK(ambience_effect_exists(name));
        CHECK(ambience_effect_find(name) == ambience_effects[i]);
    }
    EXPECT_STR_EQ(ambience_effect_name(ambience_effect_count()), STR(""));
    CHECK(ambience_effect_exists(STR("meadow")));
    CHECK(!ambience_effect_exists(STR("meadow ")));
    CHECK(!ambience_effect_exists(STR("")));
}

// Every event a knob names fires and is logged, and an unknown one doesn't; then the effect's
// snapshot and its restart-safe state each restore the same frame in another of its kind.
TEST(every_event_fires_and_restores) {
    for (size_t i = 0; i < ambience_effects_len; i++) {
        const struct ambience_effect_def *def = ambience_effects[i];
        struct ambience_effect *e = ambience_effect_new(alloc_heap(), def, 48, 27, 11, nullptr);
        CHECK(!def->trigger(e->self, STR("no-such-event")));
        for (size_t k = 0; k < def->knob_count; k++) {
            str trigger = def->knobs[k].trigger;
            if (trigger.len == 0) {
                continue;
            }
            size_t logged = def->log(e->self)->len;
            CHECK(def->trigger(e->self, trigger));
            CHECK(def->log(e->self)->len > logged);
            for (int t = 0; t < 7; t++) {
                def->step(e->self);
            }
        }
        def->entropy(e->self, 987654321);

        struct buf b;
        buf_init(&b, alloc_heap());
        struct error err;
        ambience_effect_snapshot(e, &b);
        struct ambience_effect *snap = ambience_effect_new(alloc_heap(), def, 16, 9, 2, nullptr);
        CHECK(ambience_effect_restore(snap, buf_str(&b), &err) == status_ok);
        b.len = 0;
        ambience_effect_persist(e, &b);
        struct ambience_effect *saved = ambience_effect_new(alloc_heap(), def, 16, 9, 3, nullptr);
        CHECK(ambience_effect_restore_persisted(saved, buf_str(&b), &err) == status_ok);
        for (int t = 0; t < 30; t++) {
            def->step(e->self);
            def->step(snap->self);
            def->step(saved->self);
        }
        CHECK(ambience_grid_equal(def->frame(e->self), def->frame(snap->self)));
        CHECK(ambience_grid_equal(def->frame(e->self), def->frame(saved->self)));
        EXPECT_EQ(def->tick(snap->self), def->tick(e->self));
        buf_drop(&b);
        ambience_effect_drop(e);
        ambience_effect_drop(snap);
        ambience_effect_drop(saved);
    }
}

// Each effect's settings go on the wire and come back as they were.
TEST(settings_round_trip_on_the_wire) {
    for (size_t i = 0; i < ambience_effects_len; i++) {
        const struct ambience_effect_def *def = ambience_effects[i];
        struct ambience_effect *e = ambience_effect_new(alloc_heap(), def, 16, 9, 1, nullptr);
        struct buf b;
        buf_init(&b, alloc_heap());
        ambience_settings_put(def->knobs, def->knob_count, def->settings(e->self), &b);
        unsigned char *s = alloc_grab_zeroed(alloc_heap(), 1, def->settings_size, alignof(max_align_t), ALLOC_SITE);
        struct ambience_wire w = ambience_wire_over(buf_str(&b));
        ambience_settings_get_wire(def->knobs, def->knob_count, s, &w);
        CHECK(!w.bad && w.at == b.len);
        for (size_t k = 0; k < def->knob_count; k++) {
            double want = 0;
            double got = 0;
            CHECK(ambience_settings_get(def->knobs, def->knob_count, def->settings(e->self), def->knobs[k].key, &want));
            CHECK(ambience_settings_get(def->knobs, def->knob_count, s, def->knobs[k].key, &got));
            EXPECT_EQ(got, want);
        }
        alloc_drop(alloc_heap(), s, 1, def->settings_size, alignof(max_align_t), ALLOC_SITE);
        buf_drop(&b);
        ambience_effect_drop(e);
    }
}
