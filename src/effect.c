// One effect's simulation behind the calls every effect answers, with what goes around them: its
// settings settled before it sees them, and its state in an envelope with its tick, grid size and
// settings (the Go's per-effect runtimes in effects/, one here for all).
#include <string.h>

#include "ambience_internal.h"

static int at_least_1(int v) {
    return v < 1 ? 1 : v;
}

struct ambience_effect *ambience_effect_new(struct allocator *a, const struct ambience_effect_def *def, int w, int h,
                                            int64_t seed, const void *settings) {
    struct ambience_effect *e = ALLOC(a, struct ambience_effect, 1);
    *e = (struct ambience_effect){.def = def, .a = a, .w = at_least_1(w), .h = at_least_1(h)};
    e->self = alloc_grab_zeroed(a, 1, def->size, alignof(max_align_t), ALLOC_SITE);
    unsigned char *s = alloc_grab_zeroed(a, 1, def->settings_size, alignof(max_align_t), ALLOC_SITE);
    if (settings != nullptr) {
        memcpy(s, settings, def->settings_size);
    } else if (!def->bare_zero) {
        ambience_settings_defaults(def->knobs, def->knob_count, s);
    }
    if (def->settle != nullptr) {
        def->settle(s);
    }
    def->init(e->self, a, e->w, e->h, seed, s);
    alloc_drop(a, s, 1, def->settings_size, alignof(max_align_t), ALLOC_SITE);
    return e;
}

void ambience_effect_drop(struct ambience_effect *e) {
    if (e == nullptr) {
        return;
    }
    e->def->drop(e->self);
    alloc_drop(e->a, e->self, 1, e->def->size, alignof(max_align_t), ALLOC_SITE);
    ALLOC_DROP(e->a, e, 1);
}

void ambience_effect_resize(struct ambience_effect *e, int w, int h) {
    e->w = at_least_1(w);
    e->h = at_least_1(h);
    e->def->resize(e->self, e->w, e->h);
}

void ambience_effect_configure(struct ambience_effect *e, const void *settings) {
    unsigned char *s = alloc_grab(e->a, 1, e->def->settings_size, alignof(max_align_t), ALLOC_SITE);
    memcpy(s, settings, e->def->settings_size);
    if (e->def->settle != nullptr) {
        e->def->settle(s);
    }
    e->def->configure(e->self, s);
    alloc_drop(e->a, s, 1, e->def->settings_size, alignof(max_align_t), ALLOC_SITE);
}

// The envelope's settings, read into a settings struct (the current ones under them) and applied.
static void envelope_configure(struct ambience_effect *e, struct ambience_wire *in) {
    unsigned char *s = alloc_grab(e->a, 1, e->def->settings_size, alignof(max_align_t), ALLOC_SITE);
    memcpy(s, e->def->settings(e->self), e->def->settings_size);
    ambience_settings_get_wire(e->def->knobs, e->def->knob_count, s, in);
    if (!in->bad) {
        ambience_effect_configure(e, s);
    }
    alloc_drop(e->a, s, 1, e->def->settings_size, alignof(max_align_t), ALLOC_SITE);
}

static void envelope_put(struct ambience_effect *e, struct buf *out, void (*state)(void *self, struct buf *out)) {
    ambience_put_i32(out, e->w);
    ambience_put_i32(out, e->h);
    ambience_settings_put(e->def->knobs, e->def->knob_count, e->def->settings(e->self), out);
    struct buf inner;
    buf_init(&inner, e->a);
    state(e->self, &inner);
    ambience_put_str(out, buf_str(&inner));
    buf_drop(&inner);
}

// The state is the effect's persisted state when persisted, else its snapshot.
STATUS static enum status envelope_restore(struct ambience_effect *e, struct ambience_wire *in, bool persisted,
                                           struct error *err) {
    int w = ambience_get_i32(in);
    int h = ambience_get_i32(in);
    envelope_configure(e, in);
    str state = ambience_get_str(in);
    if (ambience_wire_check(in, e->def->name, err) != status_ok) {
        return status_failed;
    }
    if (state.len == 0) {
        return status_ok;
    }
    if (w > 0 && h > 0 && (w != e->w || h != e->h)) {
        ambience_effect_resize(e, w, h);
    }
    struct ambience_wire inner = ambience_wire_over(state);
    enum status restored = persisted ? e->def->restore_persisted(e->self, &inner, err)
                                     : e->def->restore(e->self, &inner, err);
    if (restored != status_ok) {
        return status_failed;
    }
    return ambience_wire_check(&inner, e->def->name, err);
}

void ambience_effect_snapshot(struct ambience_effect *e, struct buf *out) {
    ambience_put_i64(out, e->def->tick(e->self));
    envelope_put(e, out, e->def->snapshot);
}

STATUS enum status ambience_effect_restore(struct ambience_effect *e, str data, struct error *err) {
    struct ambience_wire in = ambience_wire_over(data);
    (void)ambience_get_i64(&in); // the tick: the state carries its own
    return envelope_restore(e, &in, false, err);
}

void ambience_effect_persist(struct ambience_effect *e, struct buf *out) {
    envelope_put(e, out, e->def->persist);
}

STATUS enum status ambience_effect_restore_persisted(struct ambience_effect *e, str data, struct error *err) {
    struct ambience_wire in = ambience_wire_over(data);
    return envelope_restore(e, &in, true, err);
}
