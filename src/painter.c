// The painter: paint.c's core on a thread of its own, told what to do through a queue and handing
// frames back through a newest-wins slot. Three buffers: the newest frame, the one the window
// holds, and one the thread paints the next frame into, so neither side ever waits on the other's
// copy and a slow window only skips frames.
#include <string.h>

#include "ambience_internal.h"
#include "platform/core.h"
#include "platform/thread.h"

enum painter_command_kind : uint8_t {
    painter_command_size,
    painter_command_show,
    painter_command_hold,
    painter_command_resume,
    painter_command_stop,
};

struct painter_command {
    enum painter_command_kind kind;
    uint32_t w, h;
    const struct ambience_effect_def *def;
};

struct painter_frame {
    uint8_t *pixels;
    size_t cap;
    uint32_t w, h, scale;
    uint64_t number;
};

struct ambience_painter {
    struct allocator *a;
    struct platform_thread *thread;
    struct platform_queue *commands;
    void (*ready)(void *ctx);
    void *ctx;

    // The slot, under mu: which buffer holds the newest frame and which the window holds (-1 for
    // none), and the number of the last frame taken.
    struct platform_mutex mu;
    struct painter_frame frames[3];
    int newest;
    int held;
    uint64_t taken;

    // The painter thread's own.
    struct ambience_paint paint;
    uint64_t painted;
};

static uint64_t painter_now(void *ctx) {
    (void)ctx;
    return platform_timer_ms();
}

// A frame painted: copied into the buffer neither the slot's newest nor the window's, which only
// this thread writes, then made the newest, and the window told.
static void painter_publish(void *ctx, int w, int h, int scale, const uint8_t *pixels) {
    struct ambience_painter *p = ctx;
    platform_mutex_lock(&p->mu);
    int into = 0;
    while (into == p->newest || into == p->held) {
        into++;
    }
    platform_mutex_unlock(&p->mu);

    struct painter_frame *f = &p->frames[into];
    size_t n = (size_t)w * (size_t)h * 4;
    if (f->cap < n) {
        if (f->pixels != nullptr) {
            ALLOC_DROP(p->a, f->pixels, f->cap);
        }
        f->pixels = ALLOC(p->a, uint8_t, n);
        f->cap = n;
    }
    memcpy(f->pixels, pixels, n);
    f->w = (uint32_t)w;
    f->h = (uint32_t)h;
    f->scale = (uint32_t)scale;
    f->number = ++p->painted;

    platform_mutex_lock(&p->mu);
    p->newest = into;
    platform_mutex_unlock(&p->mu);
    if (p->ready != nullptr) {
        p->ready(p->ctx);
    }
}

// Applies a command; false for stop.
static bool painter_apply(struct ambience_painter *p, const struct painter_command *c) {
    switch (c->kind) {
    case painter_command_size:
        ambience_paint_size(&p->paint, (int)c->w, (int)c->h);
        return true;
    case painter_command_show:
        ambience_paint_show(&p->paint, c->def);
        return true;
    case painter_command_hold:
        ambience_paint_hold(&p->paint);
        return true;
    case painter_command_resume:
        ambience_paint_resume(&p->paint);
        return true;
    case painter_command_stop:
        return false;
    }
    return false;
}

// The thread: while an effect moves, waits for a command until the next frame falls due, then
// steps and paints it; held, or with nothing shown, waits for a command alone.
static void painter_run(void *arg) {
    struct ambience_painter *p = arg;
    for (;;) {
        struct painter_command c;
        if (!ambience_paint_moving(&p->paint)) {
            if (!platform_queue_recv(p->commands, &c) || !painter_apply(p, &c)) {
                return;
            }
            continue;
        }
        uint64_t now = platform_timer_ms();
        uint64_t at = ambience_paint_next_frame_at(&p->paint);
        switch (platform_queue_recv_ms(p->commands, &c, at > now ? at - now : 0)) {
        case platform_recv_got:
            if (!painter_apply(p, &c)) {
                return;
            }
            break;
        case platform_recv_timeout:
            ambience_paint_advance(&p->paint);
            ambience_paint_emit(&p->paint);
            break;
        case platform_recv_closed:
            return;
        }
    }
}

static void painter_free(struct ambience_painter *p) {
    ambience_paint_drop(&p->paint);
    for (int i = 0; i < 3; i++) {
        if (p->frames[i].pixels != nullptr) {
            ALLOC_DROP(p->a, p->frames[i].pixels, p->frames[i].cap);
        }
    }
    platform_queue_unref(p->commands);
    platform_mutex_finish(&p->mu);
    ALLOC_DROP(p->a, p, 1);
}

STATUS enum status ambience_painter_start(struct allocator *a, uint64_t seed, void (*ready)(void *ctx), void *ctx,
                                          struct ambience_painter **out, struct error *err) {
    struct ambience_painter *p = ALLOC_ZEROED(a, struct ambience_painter, 1);
    p->a = a;
    p->ready = ready;
    p->ctx = ctx;
    p->newest = -1;
    p->held = -1;
    platform_mutex_init(&p->mu);
    p->commands = platform_queue_new(a, sizeof(struct painter_command));
    if (seed == 0) {
        seed = (uint64_t)platform_unix_ns();
    }
    ambience_paint_init(&p->paint, a, seed, AMBIENCE_FPS);
    p->paint.now = painter_now;
    p->paint.publish = painter_publish;
    p->paint.publish_ctx = p;
    if (platform_thread_start(painter_run, p, 0, "ambience painter", &p->thread, err) != status_ok) {
        painter_free(p);
        return status_failed;
    }
    *out = p;
    return status_ok;
}

static void painter_send(struct ambience_painter *p, struct painter_command c) {
    // The thread ends only on stop, so the queue is open while the painter is.
    (void)platform_queue_send(p->commands, &c);
}

void ambience_painter_size(struct ambience_painter *p, uint32_t width, uint32_t height) {
    if (width < 1 || height < 1 || width > INT32_MAX || height > INT32_MAX) {
        return;
    }
    painter_send(p, (struct painter_command){.kind = painter_command_size, .w = width, .h = height});
}

bool ambience_painter_show(struct ambience_painter *p, str name) {
    const struct ambience_effect_def *def = ambience_effect_find(name);
    if (def == nullptr) {
        return false;
    }
    painter_send(p, (struct painter_command){.kind = painter_command_show, .def = def});
    return true;
}

void ambience_painter_hold(struct ambience_painter *p) {
    painter_send(p, (struct painter_command){.kind = painter_command_hold});
}

void ambience_painter_resume(struct ambience_painter *p) {
    painter_send(p, (struct painter_command){.kind = painter_command_resume});
}

void ambience_painter_stop(struct ambience_painter *p) {
    painter_send(p, (struct painter_command){.kind = painter_command_stop});
    platform_queue_close(p->commands);
    platform_thread_join(p->thread);
    painter_free(p);
}

bool ambience_painter_take(struct ambience_painter *p, struct ambience_frame *out) {
    platform_mutex_lock(&p->mu);
    bool got = p->newest >= 0 && p->frames[p->newest].number > p->taken;
    if (got) {
        p->held = p->newest;
        const struct painter_frame *f = &p->frames[p->held];
        p->taken = f->number;
        *out = (struct ambience_frame){
            .width = f->w, .height = f->h, .scale = f->scale, .number = f->number, .pixels = f->pixels};
    }
    platform_mutex_unlock(&p->mu);
    return got;
}
