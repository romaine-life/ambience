// The bytes an effect's snapshot and restart-safe state are written in: little-endian fixed
// widths, read back in the order written. The website's JSON envelope (the Go's effects.Envelope)
// is the website's, after birth; inside the world a snapshot is these bytes.
#include <string.h>

#include "ambience_internal.h"

static void put_le(struct buf *b, uint64_t v, size_t bytes) {
    char out[8];
    for (size_t i = 0; i < bytes; i++) {
        out[i] = (char)(uint8_t)(v >> (8U * i));
    }
    buf_put(b, (str){out, bytes});
}

void ambience_put_u8(struct buf *b, uint8_t v) {
    put_le(b, v, 1);
}

void ambience_put_bool(struct buf *b, bool v) {
    put_le(b, v ? 1 : 0, 1);
}

void ambience_put_u32(struct buf *b, uint32_t v) {
    put_le(b, v, 4);
}

void ambience_put_i32(struct buf *b, int32_t v) {
    put_le(b, (uint32_t)v, 4);
}

void ambience_put_u64(struct buf *b, uint64_t v) {
    put_le(b, v, 8);
}

void ambience_put_i64(struct buf *b, int64_t v) {
    put_le(b, (uint64_t)v, 8);
}

void ambience_put_f64(struct buf *b, double v) {
    uint64_t bits;
    memcpy(&bits, &v, sizeof bits);
    put_le(b, bits, 8);
}

void ambience_put_f32(struct buf *b, float v) {
    uint32_t bits;
    memcpy(&bits, &v, sizeof bits);
    put_le(b, bits, 4);
}

void ambience_put_str(struct buf *b, str s) {
    ambience_put_u32(b, (uint32_t)s.len);
    buf_put(b, s);
}

struct ambience_wire ambience_wire_over(str data) {
    return (struct ambience_wire){.data = data};
}

static uint64_t get_le(struct ambience_wire *w, size_t bytes) {
    if (w->bad || w->data.len - w->at < bytes) {
        w->bad = true;
        return 0;
    }
    uint64_t v = 0;
    for (size_t i = 0; i < bytes; i++) {
        v |= (uint64_t)(uint8_t)w->data.ptr[w->at + i] << (8U * i);
    }
    w->at += bytes;
    return v;
}

uint8_t ambience_get_u8(struct ambience_wire *w) {
    return (uint8_t)get_le(w, 1);
}

bool ambience_get_bool(struct ambience_wire *w) {
    return get_le(w, 1) != 0;
}

uint32_t ambience_get_u32(struct ambience_wire *w) {
    return (uint32_t)get_le(w, 4);
}

int32_t ambience_get_i32(struct ambience_wire *w) {
    return (int32_t)(uint32_t)get_le(w, 4);
}

uint64_t ambience_get_u64(struct ambience_wire *w) {
    return get_le(w, 8);
}

int64_t ambience_get_i64(struct ambience_wire *w) {
    return (int64_t)get_le(w, 8);
}

double ambience_get_f64(struct ambience_wire *w) {
    uint64_t bits = get_le(w, 8);
    double v;
    memcpy(&v, &bits, sizeof v);
    return v;
}

float ambience_get_f32(struct ambience_wire *w) {
    uint32_t bits = (uint32_t)get_le(w, 4);
    float v;
    memcpy(&v, &bits, sizeof v);
    return v;
}

str ambience_get_str(struct ambience_wire *w) {
    size_t n = ambience_get_count(w, 1);
    if (w->bad) {
        return (str){"", 0};
    }
    str s = str_slice(w->data, w->at, n);
    w->at += n;
    return s;
}

size_t ambience_get_count(struct ambience_wire *w, size_t item_bytes) {
    uint32_t n = (uint32_t)get_le(w, 4);
    size_t rest = w->data.len - w->at;
    if (w->bad || (item_bytes > 0 && n > rest / item_bytes)) {
        w->bad = true;
        return 0;
    }
    return n;
}

STATUS enum status ambience_wire_check(const struct ambience_wire *w, str what, struct error *err) {
    if (w->bad) {
        error_set(err, "%.*s: the state is cut short or malformed", (int)what.len, what.ptr);
        return status_failed;
    }
    return status_ok;
}
