// An effect's log: what happened in its simulation, for the website's event log (the Go's
// sim.LogEntry and each effect's DrainLog).
#include "ambience_internal.h"

void ambience_log_init(struct ambience_log *log, struct allocator *a) {
    *log = (struct ambience_log){.a = a};
}

void ambience_log_clear(struct ambience_log *log) {
    for (size_t i = 0; i < log->len; i++) {
        buf_drop(&log->items[i].desc);
    }
    log->len = 0;
}

void ambience_log_drop(struct ambience_log *log) {
    ambience_log_clear(log);
    if (log->items != nullptr) {
        ALLOC_DROP(log->a, log->items, log->cap);
    }
    log->items = nullptr;
    log->cap = 0;
}

static struct ambience_log_entry *log_push(struct ambience_log *log) {
    if (log->len == log->cap) {
        size_t cap = log->cap == 0 ? 8 : log->cap * 2;
        log->items = log->items == nullptr ? ALLOC(log->a, struct ambience_log_entry, cap)
                                           : ALLOC_RESIZE(log->a, log->items, log->cap, cap);
        log->cap = cap;
    }
    return &log->items[log->len++];
}

void ambience_log_add(struct ambience_log *log, int64_t tick, str type, const char *format, ...) {
    struct ambience_log_entry *e = log_push(log);
    e->tick = tick;
    e->type = type;
    buf_init(&e->desc, log->a);
    va_list args;
    va_start(args, format);
    buf_vformat(&e->desc, format, args);
    va_end(args);
}

void ambience_log_move(struct ambience_log *to, struct ambience_log *from) {
    for (size_t i = 0; i < from->len; i++) {
        struct ambience_log_entry *e = log_push(to);
        *e = (struct ambience_log_entry){.tick = from->items[i].tick, .type = from->items[i].type};
        buf_init(&e->desc, to->a);
        buf_put(&e->desc, buf_str(&from->items[i].desc));
    }
    ambience_log_clear(from);
}

str ambience_lifecycle_name(enum ambience_lifecycle l) {
    switch (l) {
    case ambience_lifecycle_intro:
        return STR("intro");
    case ambience_lifecycle_running:
        return STR("running");
    case ambience_lifecycle_ending:
        return STR("ending");
    case ambience_lifecycle_ended:
        return STR("ended");
    }
    return STR("running");
}
