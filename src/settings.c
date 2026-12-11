// An effect's settings: a struct of its own, read and written through a table of its fields (the
// Go read them through reflection and JSON). The painter takes the table's defaults; the website
// builds its knobs and presets from it.
#include <string.h>

#include "ambience_internal.h"

str ambience_slot_name(enum ambience_knob_slot slot) {
    switch (slot) {
    case ambience_slot_none:
        return STR("");
    case ambience_slot_spawn:
        return STR("spawn");
    case ambience_slot_lever:
        return STR("lever");
    case ambience_slot_event:
        return STR("event");
    case ambience_slot_event_mod:
        return STR("event-mod");
    case ambience_slot_end:
        return STR("end");
    }
    return STR("");
}

static double field_read(const struct ambience_knob *k, const void *settings) {
    const unsigned char *at = &((const unsigned char *)settings)[k->offset];
    switch (k->store) {
    case ambience_store_double: {
        double v;
        memcpy(&v, at, sizeof v);
        return v;
    }
    case ambience_store_int: {
        int v;
        memcpy(&v, at, sizeof v);
        return v;
    }
    case ambience_store_bool: {
        bool v;
        memcpy(&v, at, sizeof v);
        return v ? 1 : 0;
    }
    }
    return 0;
}

static void field_write(const struct ambience_knob *k, void *settings, double value) {
    unsigned char *at = &((unsigned char *)settings)[k->offset];
    switch (k->store) {
    case ambience_store_double:
        memcpy(at, &value, sizeof value);
        return;
    case ambience_store_int: {
        // As Go's int(f): toward zero, a value past int's range held at its end.
        int v = value != value ? 0 : value >= 2147483647.0 ? 2147483647 : value <= -2147483648.0 ? -2147483647 - 1 : (int)value;
        memcpy(at, &v, sizeof v);
        return;
    }
    case ambience_store_bool: {
        bool v = value != 0;
        memcpy(at, &v, sizeof v);
        return;
    }
    }
}

void ambience_settings_defaults(const struct ambience_knob *knobs, size_t count, void *settings) {
    for (size_t i = 0; i < count; i++) {
        field_write(&knobs[i], settings, knobs[i].def);
    }
}

static const struct ambience_knob *knob_named(const struct ambience_knob *knobs, size_t count, str key) {
    for (size_t i = 0; i < count; i++) {
        if (str_eq(knobs[i].key, key)) {
            return &knobs[i];
        }
    }
    return nullptr;
}

bool ambience_settings_get(const struct ambience_knob *knobs, size_t count, const void *settings, str key,
                           double *out) {
    const struct ambience_knob *k = knob_named(knobs, count, key);
    if (k == nullptr) {
        return false;
    }
    *out = field_read(k, settings);
    return true;
}

bool ambience_settings_set(const struct ambience_knob *knobs, size_t count, void *settings, str key, double value) {
    const struct ambience_knob *k = knob_named(knobs, count, key);
    if (k == nullptr) {
        return false;
    }
    field_write(k, settings, value);
    return true;
}

// The settings on the wire: each field of the table as a double, in the table's order.
void ambience_settings_put(const struct ambience_knob *knobs, size_t count, const void *settings, struct buf *out) {
    ambience_put_u32(out, (uint32_t)count);
    for (size_t i = 0; i < count; i++) {
        ambience_put_f64(out, field_read(&knobs[i], settings));
    }
}

void ambience_settings_get_wire(const struct ambience_knob *knobs, size_t count, void *settings,
                                struct ambience_wire *in) {
    size_t n = ambience_get_count(in, 8);
    if (n != count) {
        in->bad = true;
        return;
    }
    for (size_t i = 0; i < count; i++) {
        field_write(&knobs[i], settings, ambience_get_f64(in));
    }
}
