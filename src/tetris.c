// Tetris: tetrominoes falling slowly into a well and settling where they land. Lines never clear,
// so the well fills until a piece cannot spawn (or the fill passes a threshold), the lose state
// holds, and an intro empties the well again (the Go's sim/tetris.go, painted as the Go's
// Tetris.GridCopy paints it). The piece sequence comes from its own mulberry32 state, the one the
// snapshot carries; the general generator only rolls lulls, hue jitter and starting debris.
#include <string.h>

#include "ambience_internal.h"

// The well's limits (settle keeps the board inside them), so the cells live in the effect.
enum : uint8_t { tetris_max_w = 24, tetris_max_h = 32 };
static constexpr int tetris_max_cells = 768; // 24 by 32

struct tetris_settings {
    int intro_dur;
    double intro_h;
    int intro_first;
    int ending_dur;
    int ending_linger;
    int board_w;
    int board_h;
    int fall_every;
    int spawn_pause;
    int lock_delay;
    double hue;
    double hue_sp;
    double sat;
    double lmin;
    double lmax;
    double ghost;
    double lull_p;
    int lull_dur;
    double fill_thresh;
};

#define TETRIS_KNOB(store, field, ...) AMBIENCE_KNOB_AS(store, struct tetris_settings, field, #field, __VA_ARGS__)

static const struct ambience_knob tetris_knobs[] = {
    TETRIS_KNOB(int, intro_dur, "intro dur", spawn, "introduction", int, 10, 240, 5, 60, "intro",
                "Ticks of the opening before the steady cadence begins."),
    TETRIS_KNOB(double, intro_h, "starting stack", spawn, "introduction", float, 0, 0.85, 0.02, 0, "",
                "Fraction of the well filled with random debris when the intro fires."),
    TETRIS_KNOB(int, intro_first, "first wait", spawn, "introduction", int, 1, 60, 1, 8, "",
                "Ticks before the first piece spawns after the intro begins."),
    TETRIS_KNOB(int, ending_dur, "ending dur", end, "ending", int, 10, 240, 5, 80, "ending",
                "Ticks the lose-state holds before the well clears and the intro fires."),
    TETRIS_KNOB(int, ending_linger, "ending linger", end, "ending", int, 0, 240, 5, 60, "",
                "Extra still ticks after the lose-state before the well resets."),
    TETRIS_KNOB(double, fill_thresh, "fill thresh", end, "lose state", float, 0.4, 1, 0.02, 0.85, "",
                "Lose when this fraction of the well is filled (in addition to the spawn-blocked check)."),
    TETRIS_KNOB(int, board_w, "board w", lever, "well", int, 6, 24, 1, 10, "", "Width of the playfield in cells."),
    TETRIS_KNOB(int, board_h, "board h", lever, "well", int, 10, 32, 1, 20, "", "Height of the playfield in cells."),
    TETRIS_KNOB(int, fall_every, "fall 1/", lever, "cadence", int, 1, 80, 1, 14, "",
                "Ticks between drops of one cell. Higher values make the descent more meditative."),
    TETRIS_KNOB(int, spawn_pause, "spawn pause", lever, "cadence", int, 1, 240, 1, 18, "new-piece",
                "Ticks of stillness between piece settle and the next spawn. Fire to skip the pause and spawn now."),
    TETRIS_KNOB(int, lock_delay, "lock delay", lever, "cadence", int, 1, 60, 1, 6, "",
                "Ticks the piece sits visible at its resting position before settling into the well."),
    TETRIS_KNOB(double, hue, "hue", lever, "color", float, 0, 360, 1, 200, "",
                "Base hue. Each piece type rotates around this anchor by a fixed offset."),
    TETRIS_KNOB(double, hue_sp, "hue spread", lever, "color", float, 0, 60, 1, 0, "",
                "Per-piece hue jitter applied around each piece type's anchor offset."),
    TETRIS_KNOB(double, sat, "saturation", lever, "color", float, 0.1, 1, 0.02, 0.55, "", "Saturation of the piece palette."),
    TETRIS_KNOB(double, lmin, "light min", lever, "color", float, 0.15, 0.75, 0.02, 0.4, "", "Lower bound of piece lightness."),
    TETRIS_KNOB(double, lmax, "light max", lever, "color", float, 0.3, 0.95, 0.02, 0.66, "", "Upper bound of piece lightness."),
    TETRIS_KNOB(double, ghost, "ghost", lever, "color", float, 0, 0.6, 0.02, 0, "",
                "Opacity of the resting-position outline drawn ahead of the falling piece."),
    TETRIS_KNOB(double, lull_p, "lull", event, "", float, 0, 0.05, 0.001, 0, "lull",
                "Per-spawn chance that the next pause is extended into a longer lull."),
    TETRIS_KNOB(int, lull_dur, "lull dur", event_mod, "lull", int, 30, 600, 5, 80, "",
                "Ticks added to the spawn pause when a lull fires."),
};

// The pieces, 1 to 7; 0 is an empty cell.
enum : uint8_t { tetris_i = 1, tetris_o, tetris_t, tetris_s, tetris_z, tetris_j, tetris_l, tetris_kinds };

// Each piece's (row, col) cells per rotation, from the top left of its box.
static const int8_t tetris_shapes[tetris_kinds][4][4][2] = {
    [tetris_i] = {{{0, 0}, {0, 1}, {0, 2}, {0, 3}}, {{0, 0}, {1, 0}, {2, 0}, {3, 0}}},
    [tetris_o] = {{{0, 0}, {0, 1}, {1, 0}, {1, 1}}},
    [tetris_t] = {{{0, 0}, {0, 1}, {0, 2}, {1, 1}},
                  {{0, 0}, {1, 0}, {1, 1}, {2, 0}},
                  {{0, 1}, {1, 0}, {1, 1}, {1, 2}},
                  {{0, 1}, {1, 0}, {1, 1}, {2, 1}}},
    [tetris_s] = {{{0, 1}, {0, 2}, {1, 0}, {1, 1}}, {{0, 0}, {1, 0}, {1, 1}, {2, 1}}},
    [tetris_z] = {{{0, 0}, {0, 1}, {1, 1}, {1, 2}}, {{0, 1}, {1, 0}, {1, 1}, {2, 0}}},
    [tetris_j] = {{{0, 0}, {1, 0}, {1, 1}, {1, 2}},
                  {{0, 0}, {0, 1}, {1, 0}, {2, 0}},
                  {{0, 0}, {0, 1}, {0, 2}, {1, 2}},
                  {{0, 1}, {1, 1}, {2, 0}, {2, 1}}},
    [tetris_l] = {{{0, 2}, {1, 0}, {1, 1}, {1, 2}},
                  {{0, 0}, {1, 0}, {2, 0}, {2, 1}},
                  {{0, 0}, {0, 1}, {0, 2}, {1, 0}},
                  {{0, 0}, {0, 1}, {1, 1}, {2, 1}}},
};

static const int tetris_rotations[tetris_kinds] = {
    [tetris_i] = 2, [tetris_o] = 1, [tetris_t] = 4, [tetris_s] = 2, [tetris_z] = 2, [tetris_j] = 4, [tetris_l] = 4};

// Each piece's hue from the base, so the base is the I piece's (cyan in the classic palette).
static const double tetris_piece_hues[tetris_kinds] = {
    [tetris_o] = -120, [tetris_t] = 105, [tetris_s] = -60, [tetris_z] = 180, [tetris_j] = 45, [tetris_l] = -150};

static const char tetris_names[tetris_kinds] = {'?', 'I', 'O', 'T', 'S', 'Z', 'J', 'L'};

struct tetris_piece {
    uint8_t kind;
    int rotation, row, col;
    double hue;
    bool locking;
    int lock_tick;
};

// The well and its counters first: the tests read them.
struct tetris {
    int64_t tick;
    uint32_t seq_state;
    int board_w, board_h;
    uint8_t next_kind;
    int piece_index;
    int intro_ticks, intro_total, intro_first_wait;
    int ending_ticks, ending_total, ending_fade;
    int fall_timer, spawn_pause, lull_pause;
    bool has_active;
    struct tetris_piece active;
    uint8_t cells[tetris_max_cells];
    double hues[tetris_max_cells];
    struct allocator *a;
    int w, h;
    struct ambience_grid grid;
    struct ambience_rng rng;
    struct tetris_settings settings;
    struct ambience_log log;
};

static void tetris_settle(void *settings) {
    struct tetris_settings *s = settings;
    if (s->intro_dur == 0 && s->intro_h == 0 && s->intro_first == 0) {
        s->intro_dur = 60;
        s->intro_first = 8;
    } else {
        if (s->intro_dur <= 0) {
            s->intro_dur = 60;
        }
        if (s->intro_h < 0) {
            s->intro_h = 0;
        }
        if (s->intro_first <= 0) {
            s->intro_first = 8;
        }
    }
    if (s->intro_h > 0.85) {
        s->intro_h = 0.85;
    }
    if (s->ending_dur == 0 && s->ending_linger == 0) {
        s->ending_dur = 80;
        s->ending_linger = 60;
    } else {
        if (s->ending_dur <= 0) {
            s->ending_dur = 80;
        }
        if (s->ending_linger < 0) {
            s->ending_linger = 0;
        }
    }
    if (s->board_w <= 0) {
        s->board_w = 10;
    }
    if (s->board_h <= 0) {
        s->board_h = 20;
    }
    s->board_w = ambience_imax(6, ambience_imin(tetris_max_w, s->board_w));
    s->board_h = ambience_imax(10, ambience_imin(tetris_max_h, s->board_h));
    if (s->fall_every <= 0) {
        s->fall_every = 14;
    }
    if (s->spawn_pause <= 0) {
        s->spawn_pause = 18;
    }
    if (s->lock_delay <= 0) {
        s->lock_delay = 6;
    }
    if (s->hue == 0) {
        s->hue = 200;
    }
    if (s->hue_sp < 0) {
        s->hue_sp = 0;
    }
    if (s->sat <= 0) {
        s->sat = 0.55;
    }
    if (s->lmin <= 0) {
        s->lmin = 0.4;
    }
    if (s->lmax <= 0) {
        s->lmax = 0.66;
    }
    if (s->lmax < s->lmin) {
        double t = s->lmin;
        s->lmin = s->lmax;
        s->lmax = t;
    }
    if (s->ghost < 0) {
        s->ghost = 0;
    }
    if (s->ghost > 0.6) {
        s->ghost = 0.6;
    }
    if (s->lull_p < 0) {
        s->lull_p = 0;
    }
    if (s->lull_dur <= 0) {
        s->lull_dur = 80;
    }
    if (s->fill_thresh <= 0) {
        s->fill_thresh = 0.85;
    }
    if (s->fill_thresh > 1) {
        s->fill_thresh = 1;
    }
}

// A seed that is never 0, which would stall the sequence (the Go's tetrisSeqState).
static uint32_t tetris_seq_state(uint32_t seed) {
    return seed == 0 ? 0x9e3779b9U : seed;
}

// The next number of the piece sequence: mulberry32, as the browser's sim.js has it too.
static uint32_t tetris_seq_next(uint32_t *state) {
    *state += 0x6D2B79F5U;
    uint32_t z = *state;
    z = (z ^ (z >> 15)) * (z | 1);
    z ^= z + ((z ^ (z >> 7)) * (z | 61));
    return z ^ (z >> 14);
}

static uint8_t tetris_roll_kind(struct tetris *t) {
    return (uint8_t)(1 + (tetris_seq_next(&t->seq_state) % 7));
}

static int tetris_cell_index(const struct tetris *t, int row, int col) {
    return (row * t->board_w) + col;
}

static void tetris_clear_well(struct tetris *t) {
    memset(t->cells, 0, sizeof t->cells);
    memset(t->hues, 0, sizeof t->hues);
}

static double tetris_piece_hue(struct tetris *t, uint8_t kind) {
    if (kind == 0) {
        return t->settings.hue;
    }
    double base = t->settings.hue + tetris_piece_hues[kind];
    if (t->settings.hue_sp > 0) {
        base += (ambience_rng_float(&t->rng) * 2 - 1) * t->settings.hue_sp;
    }
    while (base < 0) {
        base += 360;
    }
    while (base >= 360) {
        base -= 360;
    }
    return base;
}

static bool tetris_can_place(const struct tetris *t, uint8_t kind, int rot, int row, int col) {
    if (kind >= tetris_kinds || rot < 0 || rot >= tetris_rotations[kind]) {
        return false;
    }
    for (int k = 0; k < 4; k++) {
        int r = row + tetris_shapes[kind][rot][k][0];
        int c = col + tetris_shapes[kind][rot][k][1];
        if (r < 0) {
            continue;
        }
        if (r >= t->board_h || c < 0 || c >= t->board_w) {
            return false;
        }
        if (t->cells[tetris_cell_index(t, r, c)] != 0) {
            return false;
        }
    }
    return true;
}

// How wide a piece's box is in a rotation.
static int tetris_shape_width(uint8_t kind, int rot) {
    int w = 0;
    for (int k = 0; k < 4; k++) {
        w = ambience_imax(w, tetris_shapes[kind][rot][k][1] + 1);
    }
    return w;
}

// The queued piece into the top of the well at a column and rotation from the sequence; false when
// it cannot fit (the lose state).
static bool tetris_spawn_next(struct tetris *t) {
    uint8_t kind = t->next_kind;
    if (kind == 0 || kind >= tetris_kinds) {
        kind = tetris_roll_kind(t);
    }
    t->next_kind = tetris_roll_kind(t);
    t->piece_index++;
    int rot = 0;
    if (tetris_rotations[kind] > 1) {
        rot = (int)(tetris_seq_next(&t->seq_state) % (uint32_t)tetris_rotations[kind]);
    }
    int max_col = ambience_imax(t->board_w - tetris_shape_width(kind, rot), 0);
    int col = 0;
    if (max_col > 0) {
        col = (int)(tetris_seq_next(&t->seq_state) % (uint32_t)(max_col + 1));
    }
    if (!tetris_can_place(t, kind, rot, 0, col)) {
        t->has_active = false;
        return false;
    }
    t->active = (struct tetris_piece){.kind = kind, .rotation = rot, .col = col, .hue = tetris_piece_hue(t, kind)};
    t->has_active = true;
    t->fall_timer = 0;
    return true;
}

static void tetris_lock_active(struct tetris *t) {
    if (!t->has_active) {
        return;
    }
    const struct tetris_piece *p = &t->active;
    t->has_active = false;
    if (p->kind >= tetris_kinds || p->rotation < 0 || p->rotation >= tetris_rotations[p->kind]) {
        return;
    }
    for (int k = 0; k < 4; k++) {
        int r = p->row + tetris_shapes[p->kind][p->rotation][k][0];
        int c = p->col + tetris_shapes[p->kind][p->rotation][k][1];
        if (r < 0 || r >= t->board_h || c < 0 || c >= t->board_w) {
            continue;
        }
        int i = tetris_cell_index(t, r, c);
        t->cells[i] = p->kind;
        t->hues[i] = p->hue;
    }
}

static double tetris_fill_ratio(const struct tetris *t) {
    int n = t->board_w * t->board_h;
    if (n <= 0) {
        return 0;
    }
    int filled = 0;
    for (int i = 0; i < n; i++) {
        filled += t->cells[i] != 0;
    }
    return (double)filled / (double)n;
}

// Random debris in the bottom rows, each row with a hole or two, so the scene starts with
// something standing.
static void tetris_fill_starting_stack(struct tetris *t, double height) {
    int rows = (int)round(height * (double)t->board_h);
    if (rows <= 0) {
        return;
    }
    rows = ambience_imin(rows, t->board_h - 3);
    for (int r = t->board_h - rows; r < t->board_h; r++) {
        int holes = 1 + ambience_rng_intn(&t->rng, 2);
        bool hole[tetris_max_w] = {0};
        for (int h = 0; h < holes; h++) {
            hole[ambience_rng_intn(&t->rng, t->board_w)] = true;
        }
        for (int c = 0; c < t->board_w; c++) {
            if (hole[c]) {
                continue;
            }
            uint8_t kind = (uint8_t)(1 + ambience_rng_intn(&t->rng, 7));
            int i = tetris_cell_index(t, r, c);
            t->cells[i] = kind;
            t->hues[i] = tetris_piece_hue(t, kind);
        }
    }
}

static void tetris_start_intro(struct tetris *t) {
    tetris_clear_well(t);
    t->has_active = false;
    t->spawn_pause = t->settings.intro_first;
    t->lull_pause = 0;
    t->fall_timer = 0;
    t->intro_total = t->settings.intro_dur;
    if (t->intro_total <= 0) {
        t->intro_total = 60;
    }
    t->intro_ticks = t->intro_total;
    t->intro_first_wait = t->settings.intro_first;
    t->ending_ticks = 0;
    t->ending_total = 0;
    t->ending_fade = 0;
    if (t->settings.intro_h > 0) {
        tetris_fill_starting_stack(t, t->settings.intro_h);
    }
    t->next_kind = tetris_roll_kind(t);
}

static void tetris_start_ending(struct tetris *t) {
    t->has_active = false;
    t->spawn_pause = 0;
    t->lull_pause = 0;
    t->fall_timer = 0;
    t->intro_ticks = 0;
    t->intro_total = 0;
    t->ending_fade = t->settings.ending_dur;
    if (t->ending_fade <= 0) {
        t->ending_fade = 80;
    }
    t->ending_total = t->ending_fade + ambience_imax(t->settings.ending_linger, 0);
    if (t->ending_total < 1) {
        t->ending_total = t->ending_fade;
    }
    t->ending_ticks = t->ending_total;
}

static void tetris_init(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings) {
    struct tetris *t = self;
    t->a = a;
    t->w = w;
    t->h = h;
    ambience_grid_init(&t->grid, a, w, h);
    t->rng = ambience_rng_new(seed);
    memcpy(&t->settings, settings, sizeof t->settings);
    ambience_log_init(&t->log, a);
    t->seq_state = tetris_seq_state((uint32_t)((uint64_t)seed ^ (uint64_t)(seed >> 32)));
    t->board_w = t->settings.board_w;
    t->board_h = t->settings.board_h;
    t->spawn_pause = t->settings.intro_first;
    t->next_kind = tetris_roll_kind(t);
}

static void tetris_drop(void *self) {
    struct tetris *t = self;
    ambience_grid_drop(&t->grid);
    ambience_log_drop(&t->log);
}

static void tetris_resize(void *self, int w, int h) {
    struct tetris *t = self;
    if (w <= 0 || h <= 0) {
        return;
    }
    t->w = w;
    t->h = h;
}

static void tetris_step(void *self) {
    struct tetris *t = self;
    const struct tetris_settings *c = &t->settings;
    t->tick++;
    if (t->ending_ticks > 0) {
        t->ending_ticks--;
        if (t->ending_ticks == 0) {
            tetris_start_intro(t);
            ambience_log_add(&t->log, t->tick, STR("intro"), "auto-restart (dur=%d, fill=%.0f%%)", t->intro_total,
                             c->intro_h * 100);
        }
        return;
    }
    if (t->intro_ticks > 0) {
        t->intro_ticks--;
    }
    if (!t->has_active) {
        if (t->lull_pause > 0) {
            t->lull_pause--;
            return;
        }
        if (t->spawn_pause > 0) {
            t->spawn_pause--;
            return;
        }
        if (!tetris_spawn_next(t)) {
            tetris_start_ending(t);
            ambience_log_add(&t->log, t->tick, STR("ending"), "spawn blocked — well full");
        }
        return;
    }
    struct tetris_piece *p = &t->active;
    if (p->locking) {
        p->lock_tick++;
        if (p->lock_tick < c->lock_delay) {
            return;
        }
        tetris_lock_active(t);
        t->fall_timer = 0;
        t->spawn_pause = c->spawn_pause;
        if (c->lull_p > 0 && ambience_rng_float(&t->rng) < c->lull_p) {
            t->lull_pause = c->lull_dur;
            ambience_log_add(&t->log, t->tick, STR("lull"), "rolled (+%d ticks)", c->lull_dur);
        }
        if (tetris_fill_ratio(t) >= c->fill_thresh) {
            tetris_start_ending(t);
            ambience_log_add(&t->log, t->tick, STR("ending"), "fill %.0f%% reached threshold", tetris_fill_ratio(t) * 100);
        }
        return;
    }
    t->fall_timer++;
    if (t->fall_timer < c->fall_every) {
        return;
    }
    t->fall_timer = 0;
    if (tetris_can_place(t, p->kind, p->rotation, p->row + 1, p->col)) {
        p->row++;
        return;
    }
    p->locking = true;
    p->lock_tick = 0;
}

// One cell of the well, a square of pixels.
struct tetris_pen {
    const struct tetris *t;
    struct ambience_grid *g;
    int cell, left, top;
};

static void tetris_paint_cell(const struct tetris_pen *pen, int row, int col, uint8_t kind, double hue) {
    const struct tetris *t = pen->t;
    if (row < 0 || row >= t->board_h || col < 0 || col >= t->board_w || kind == 0) {
        return;
    }
    struct ambience_rgba c = ambience_hsl_to_rgb(hue, t->settings.sat, (t->settings.lmin + t->settings.lmax) / 2);
    int x0 = pen->left + (col * pen->cell);
    int y0 = pen->top + (row * pen->cell);
    for (int py = 0; py < pen->cell; py++) {
        for (int px = 0; px < pen->cell; px++) {
            int x = x0 + px;
            int y = y0 + py;
            if (x >= 0 && x < pen->g->w && y >= 0 && y < pen->g->h) {
                *ambience_cell(pen->g, x, y) = (struct ambience_pixel){.filled = true, .c = c};
            }
        }
    }
}

// The well centred, its cells sized to fit the height with a cell's margin above and below, and
// the falling piece in its type's own hue.
static const struct ambience_grid *tetris_frame(void *self) {
    struct tetris *t = self;
    if (t->grid.w != t->w || t->grid.h != t->h) {
        ambience_grid_resize(&t->grid, t->w, t->h);
    } else {
        ambience_grid_clear(&t->grid);
    }
    if (t->w <= 0 || t->h <= 0 || t->board_w <= 0 || t->board_h <= 0) {
        return &t->grid;
    }
    int cell = ambience_imax(t->h / (t->board_h + 2), 1);
    int board_px_w = t->board_w * cell;
    int board_px_h = t->board_h * cell;
    struct tetris_pen pen = {
        .t = t,
        .g = &t->grid,
        .cell = cell,
        .left = (t->w - board_px_w) / 2,
        .top = (t->h - board_px_h) / 2,
    };
    for (int row = 0; row < t->board_h; row++) {
        for (int col = 0; col < t->board_w; col++) {
            int i = tetris_cell_index(t, row, col);
            if (t->cells[i] != 0) {
                tetris_paint_cell(&pen, row, col, t->cells[i], t->hues[i]);
            }
        }
    }
    const struct tetris_piece *p = &t->active;
    if (t->has_active && p->kind < tetris_kinds && p->rotation >= 0 && p->rotation < tetris_rotations[p->kind]) {
        double hue = musl_fmod(t->settings.hue + tetris_piece_hues[p->kind], 360);
        for (int k = 0; k < 4; k++) {
            tetris_paint_cell(&pen, p->row + tetris_shapes[p->kind][p->rotation][k][0],
                              p->col + tetris_shapes[p->kind][p->rotation][k][1], p->kind, hue);
        }
    }
    return &t->grid;
}

static bool tetris_trigger(void *self, str name) {
    struct tetris *t = self;
    if (str_eq(name, STR("intro"))) {
        tetris_start_intro(t);
        ambience_log_add(&t->log, t->tick, STR("intro"), "started (dur=%d, fill=%.0f%%)", t->intro_total,
                         t->settings.intro_h * 100);
    } else if (str_eq(name, STR("ending"))) {
        tetris_start_ending(t);
        ambience_log_add(&t->log, t->tick, STR("ending"), "started (fade=%d, linger=%d)", t->ending_fade,
                         t->ending_total - t->ending_fade);
    } else if (str_eq(name, STR("new-piece"))) {
        t->spawn_pause = 0;
        t->lull_pause = 0;
        if (tetris_spawn_next(t)) {
            ambience_log_add(&t->log, t->tick, STR("new-piece"), "%c @ col %d", tetris_names[t->active.kind], t->active.col);
        }
    } else if (str_eq(name, STR("lull"))) {
        t->lull_pause = t->settings.lull_dur;
        ambience_log_add(&t->log, t->tick, STR("lull"), "queued (+%d ticks)", t->settings.lull_dur);
    } else {
        return false;
    }
    return true;
}

static const void *tetris_get_settings(void *self) {
    struct tetris *t = self;
    return &t->settings;
}

// New settings; a new board size empties the well.
static void tetris_configure(void *self, const void *settings) {
    struct tetris *t = self;
    const struct tetris_settings *next = settings;
    if (next->board_w != t->board_w || next->board_h != t->board_h) {
        t->board_w = next->board_w;
        t->board_h = next->board_h;
        tetris_clear_well(t);
        t->has_active = false;
        t->spawn_pause = next->intro_first;
        t->fall_timer = 0;
    }
    memcpy(&t->settings, next, sizeof t->settings);
}

static enum ambience_lifecycle tetris_lifecycle(void *self) {
    struct tetris *t = self;
    if (t->intro_ticks > 0) {
        return ambience_lifecycle_intro;
    }
    if (t->ending_ticks > 0) {
        return ambience_lifecycle_ending;
    }
    return ambience_lifecycle_running;
}

// The Go's TetrisState, as both the snapshot and the persisted state carry it, and the general
// generator too, which the Go's leaves out: without it a replica restored from a snapshot drew
// different debris at the next auto-restart with a starting stack, or rolled different lulls.
static void tetris_put(void *self, struct buf *out) {
    struct tetris *t = self;
    int n = t->board_w * t->board_h;
    ambience_put_i64(out, t->tick);
    ambience_put_i32(out, t->board_w);
    ambience_put_i32(out, t->board_h);
    ambience_put_u32(out, (uint32_t)n);
    for (int i = 0; i < n; i++) {
        ambience_put_u8(out, t->cells[i]);
    }
    ambience_put_u32(out, (uint32_t)n);
    for (int i = 0; i < n; i++) {
        ambience_put_f64(out, t->hues[i]);
    }
    ambience_put_u8(out, t->has_active);
    if (t->has_active) {
        ambience_put_u8(out, t->active.kind);
        ambience_put_i32(out, t->active.rotation);
        ambience_put_i32(out, t->active.row);
        ambience_put_i32(out, t->active.col);
        ambience_put_f64(out, t->active.hue);
        ambience_put_u8(out, t->active.locking);
        ambience_put_i32(out, t->active.lock_tick);
    }
    ambience_put_u8(out, t->next_kind);
    ambience_put_i32(out, t->fall_timer);
    ambience_put_i32(out, t->spawn_pause);
    ambience_put_i32(out, t->lull_pause);
    ambience_put_i32(out, t->piece_index);
    ambience_put_i32(out, t->intro_ticks);
    ambience_put_i32(out, t->intro_total);
    ambience_put_i32(out, t->intro_first_wait);
    ambience_put_i32(out, t->ending_ticks);
    ambience_put_i32(out, t->ending_total);
    ambience_put_i32(out, t->ending_fade);
    ambience_put_u8(out, tetris_lifecycle(t));
    ambience_put_u32(out, t->seq_state);
    ambience_put_u64(out, t->rng.state);
}

// Reads what tetris_put wrote, applying it only when all of it was there. A well whose cell count
// does not match its board starts empty, as in the Go; a board past the well's limits keeps the
// current one, which no settled authority sends.
STATUS static enum status tetris_restore(void *self, struct ambience_wire *in, struct error *err) {
    (void)err;
    struct tetris *t = self;
    struct tetris *next = ALLOC(t->a, struct tetris, 1);
    memcpy(next, t, sizeof *next);
    next->tick = ambience_get_i64(in);
    int board_w = ambience_get_i32(in);
    int board_h = ambience_get_i32(in);
    if (board_w > 0 && board_h > 0 && board_w <= tetris_max_w && board_h <= tetris_max_h) {
        next->board_w = board_w;
        next->board_h = board_h;
    }
    int board_cells = next->board_w * next->board_h;
    size_t n = (size_t)board_cells;
    size_t cells = ambience_get_count(in, 1);
    for (size_t i = 0; i < cells; i++) {
        uint8_t v = ambience_get_u8(in);
        if (cells == n) {
            next->cells[i] = v;
        }
    }
    if (cells != n) {
        memset(next->cells, 0, sizeof next->cells);
    }
    size_t hues = ambience_get_count(in, sizeof(double));
    for (size_t i = 0; i < hues; i++) {
        double v = ambience_get_f64(in);
        if (hues == n) {
            next->hues[i] = v;
        }
    }
    if (hues != n) {
        memset(next->hues, 0, sizeof next->hues);
    }
    next->has_active = ambience_get_u8(in) != 0;
    if (next->has_active) {
        next->active.kind = ambience_get_u8(in);
        next->active.rotation = ambience_get_i32(in);
        next->active.row = ambience_get_i32(in);
        next->active.col = ambience_get_i32(in);
        next->active.hue = ambience_get_f64(in);
        next->active.locking = ambience_get_u8(in) != 0;
        next->active.lock_tick = ambience_get_i32(in);
        // A piece of no known type drops out rather than being drawn from outside the shapes.
        next->has_active = next->active.kind < tetris_kinds;
    }
    next->next_kind = ambience_get_u8(in);
    next->fall_timer = ambience_get_i32(in);
    next->spawn_pause = ambience_get_i32(in);
    next->lull_pause = ambience_get_i32(in);
    next->piece_index = ambience_get_i32(in);
    next->intro_ticks = ambience_get_i32(in);
    next->intro_total = ambience_get_i32(in);
    next->intro_first_wait = ambience_get_i32(in);
    next->ending_ticks = ambience_get_i32(in);
    next->ending_total = ambience_get_i32(in);
    next->ending_fade = ambience_get_i32(in);
    (void)ambience_get_u8(in); // the lifecycle: derived
    uint32_t seq = ambience_get_u32(in);
    uint64_t state = ambience_get_u64(in);
    if (!in->bad) {
        if (seq != 0) {
            next->seq_state = seq;
        }
        if (state != 0) {
            ambience_rng_set_state(&next->rng, state);
        }
        memcpy(t, next, sizeof *t);
    }
    ALLOC_DROP(t->a, next, 1);
    return status_ok; // when cut short, the envelope's check says so
}

// Entropy moves both generators: the general one and the piece sequence.
static void tetris_entropy(void *self, int64_t delta) {
    struct tetris *t = self;
    ambience_rng_mix(&t->rng, delta);
    t->seq_state ^= (uint32_t)((uint64_t)delta ^ (uint64_t)(delta >> 32));
    if (t->seq_state == 0) {
        t->seq_state = tetris_seq_state(1);
    }
}

static int64_t tetris_tick(void *self) {
    struct tetris *t = self;
    return t->tick;
}

static struct ambience_log *tetris_log(void *self) {
    struct tetris *t = self;
    return &t->log;
}

const struct ambience_effect_def ambience_tetris = {
    .name = AMBIENCE_S("tetris"),
    .bare_zero = true,
    .knobs = tetris_knobs,
    .knob_count = sizeof tetris_knobs / sizeof tetris_knobs[0],
    .settings_size = sizeof(struct tetris_settings),
    .size = sizeof(struct tetris),
    .settle = tetris_settle,
    .init = tetris_init,
    .drop = tetris_drop,
    .resize = tetris_resize,
    .step = tetris_step,
    .frame = tetris_frame,
    .trigger = tetris_trigger,
    .settings = tetris_get_settings,
    .configure = tetris_configure,
    .snapshot = tetris_put,
    .restore = tetris_restore,
    .persist = tetris_put,
    .restore_persisted = tetris_restore,
    .entropy = tetris_entropy,
    .tick = tetris_tick,
    .lifecycle = tetris_lifecycle,
    .log = tetris_log,
};
