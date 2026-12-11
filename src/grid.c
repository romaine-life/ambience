// The pixel grid an effect paints (the Go's [][]sim.Pixel and its copies).
#include <string.h>

#include "ambience_internal.h"

static size_t grid_cells(int w, int h) {
    return (size_t)w * (size_t)h;
}

void ambience_grid_init(struct ambience_grid *g, struct allocator *a, int w, int h) {
    w = w < 1 ? 1 : w;
    h = h < 1 ? 1 : h;
    *g = (struct ambience_grid){.a = a, .w = w, .h = h};
    g->cells = ALLOC_ZEROED(a, struct ambience_pixel, grid_cells(w, h));
}

void ambience_grid_drop(struct ambience_grid *g) {
    if (g->cells != nullptr) {
        ALLOC_DROP(g->a, g->cells, grid_cells(g->w, g->h));
    }
    g->cells = nullptr;
    g->w = 0;
    g->h = 0;
}

void ambience_grid_resize(struct ambience_grid *g, int w, int h) {
    struct allocator *a = g->a;
    ambience_grid_drop(g);
    ambience_grid_init(g, a, w, h);
}

void ambience_grid_clear(struct ambience_grid *g) {
    memset(g->cells, 0, grid_cells(g->w, g->h) * sizeof g->cells[0]);
}

void ambience_grid_copy(struct ambience_grid *dst, const struct ambience_grid *src) {
    if (dst->cells == nullptr || dst->w != src->w || dst->h != src->h) {
        ambience_grid_resize(dst, src->w, src->h);
    }
    memcpy(dst->cells, src->cells, grid_cells(src->w, src->h) * sizeof src->cells[0]);
}

bool ambience_grid_equal(const struct ambience_grid *a, const struct ambience_grid *b) {
    if (a->w != b->w || a->h != b->h) {
        return false;
    }
    size_t n = grid_cells(a->w, a->h);
    for (size_t i = 0; i < n; i++) {
        const struct ambience_pixel *p = &a->cells[i];
        const struct ambience_pixel *q = &b->cells[i];
        if (p->filled != q->filled || p->c.r != q->c.r || p->c.g != q->c.g || p->c.b != q->c.b || p->c.a != q->c.a) {
            return false;
        }
    }
    return true;
}
