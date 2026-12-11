// What ambience's files share: the pixel grid, the seeded generator, an effect's log, its settings
// as a struct with a table of its fields, the bytes its snapshots are written in, and the table of
// calls every effect answers (the Go's effects.Runtime and sim.EffectSchema).
#ifndef AMBIENCE_INTERNAL_H
#define AMBIENCE_INTERNAL_H

// One result everywhere (kb c-world-ambience-port): a seed replays bit for bit on every PC, so no
// a*b+c is fused into one rounding on a machine that can. The transcendental functions are
// musl's, compiled from one pinned source (musl_math.h); <math.h>'s that are exact on every
// platform (floor, ceil, round, trunc, sqrt, fabs) are the C runtime's.
#pragma STDC FP_CONTRACT OFF

#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#include <musl_math.h>

#include "ambience.h"
#include "base.h"

// ---- the pixel grid (the Go's [][]sim.Pixel)

struct ambience_rgba {
    uint8_t r, g, b, a;
};

// A cell: filled or not, and its colour. An unfilled cell shows the layer under it.
struct ambience_pixel {
    bool filled;
    struct ambience_rgba c;
};

// w x h cells, row by row, from its allocator.
struct ambience_grid {
    struct allocator *a;
    int w, h;
    struct ambience_pixel *cells;
};

// A grid of w x h empty cells (each at least 1).
void ambience_grid_init(struct ambience_grid *g, struct allocator *a, int w, int h);
void ambience_grid_drop(struct ambience_grid *g);
// w x h empty cells again (each at least 1).
void ambience_grid_resize(struct ambience_grid *g, int w, int h);
// Every cell empty.
void ambience_grid_clear(struct ambience_grid *g);
// dst becomes src's size and cells.
void ambience_grid_copy(struct ambience_grid *dst, const struct ambience_grid *src);
bool ambience_grid_equal(const struct ambience_grid *a, const struct ambience_grid *b);

static inline struct ambience_pixel *ambience_cell(const struct ambience_grid *g, int x, int y) {
    return &g->cells[((size_t)y * (size_t)g->w) + (size_t)x];
}

// ---- the seeded generator (the Go's rngutil: splitmix64, bit for bit)

struct ambience_rng {
    uint64_t state;
};

// A generator from a seed; 0 is a fixed nonzero state.
struct ambience_rng ambience_rng_new(int64_t seed);
void ambience_rng_set_state(struct ambience_rng *r, uint64_t state);
// Folds delta into the state (entropy); a state of 0 becomes the fixed one.
void ambience_rng_mix(struct ambience_rng *r, int64_t delta);
uint64_t ambience_rng_u64(struct ambience_rng *r);
int64_t ambience_rng_int63(struct ambience_rng *r);
// 0..n-1; 0 when n <= 0.
int ambience_rng_intn(struct ambience_rng *r, int n);
// [0, 1).
double ambience_rng_float(struct ambience_rng *r);

// ---- an effect's log (the Go's sim.LogEntry): what happened, for the website's event log

struct ambience_log_entry {
    int64_t tick;
    str type; // a literal
    struct buf desc;
};

struct ambience_log {
    struct allocator *a;
    struct ambience_log_entry *items;
    size_t len, cap;
};

void ambience_log_init(struct ambience_log *log, struct allocator *a);
void ambience_log_drop(struct ambience_log *log);
[[gnu::format(printf, 4, 5)]] void ambience_log_add(struct ambience_log *log, int64_t tick, str type,
                                                    const char *format, ...);
// Empty again (the Go's DrainLog, with nobody reading).
void ambience_log_clear(struct ambience_log *log);
// Moves every entry of from onto the end of to, and empties from.
void ambience_log_move(struct ambience_log *to, struct ambience_log *from);

// ---- where an effect is in its arc (the Go's sim.Lifecycle)

enum ambience_lifecycle : uint8_t {
    ambience_lifecycle_intro,
    ambience_lifecycle_running,
    ambience_lifecycle_ending,
    ambience_lifecycle_ended,
};

str ambience_lifecycle_name(enum ambience_lifecycle l);

// ---- settings: a struct per effect, and a table of its fields (the Go's sim.Knob)

// How the website's dev panel reads a knob's range.
enum ambience_knob_type : uint8_t {
    ambience_knob_float,
    ambience_knob_int,
};

// The knob's role in the five-slot template: when it applies, which groups the panel. none is a
// setting that is no knob: kept, snapshotted and restored, but not on the panel.
enum ambience_knob_slot : uint8_t {
    ambience_slot_none,
    ambience_slot_spawn,
    ambience_slot_lever,
    ambience_slot_event,
    ambience_slot_event_mod,
    ambience_slot_end,
};

// What the field is in the settings struct.
enum ambience_field_store : uint8_t {
    ambience_store_double,
    ambience_store_int,
    ambience_store_bool,
};

// A literal as a str in a static table's initializer, where STR's compound literal isn't constant.
#define AMBIENCE_S(literal) {(literal), sizeof(literal) - 1}

struct ambience_knob {
    str key;         // the field's name on the wire and in the website's query
    str label;       // for a person
    str group;       // a sub-label within the slot ("motion"); empty for none
    str description; // a short blurb, the panel's tooltip
    str trigger;     // an event the panel can fire at once; empty for none
    double min, max, step, def;
    size_t offset; // offsetof the field in the settings struct
    enum ambience_knob_slot slot;
    enum ambience_knob_type type;
    enum ambience_field_store store;
};

str ambience_slot_name(enum ambience_knob_slot slot);
// Every field of the table at its default.
void ambience_settings_defaults(const struct ambience_knob *knobs, size_t count, void *settings);
// The field named key as a double; false when the table has none.
bool ambience_settings_get(const struct ambience_knob *knobs, size_t count, const void *settings, str key,
                           double *out);
// Sets the field named key (an int truncated toward zero, a bool nonzero); false when none.
bool ambience_settings_set(const struct ambience_knob *knobs, size_t count, void *settings, str key, double value);
// The settings on the wire (each field as a double, in the table's order), and back.
void ambience_settings_put(const struct ambience_knob *knobs, size_t count, const void *settings, struct buf *out);
struct ambience_wire;
void ambience_settings_get_wire(const struct ambience_knob *knobs, size_t count, void *settings,
                                struct ambience_wire *in);

// ---- the bytes snapshots are written in: little-endian, fixed widths, read back in order

void ambience_put_u8(struct buf *b, uint8_t v);
void ambience_put_bool(struct buf *b, bool v);
void ambience_put_u32(struct buf *b, uint32_t v);
void ambience_put_i32(struct buf *b, int32_t v);
void ambience_put_u64(struct buf *b, uint64_t v);
void ambience_put_i64(struct buf *b, int64_t v);
void ambience_put_f64(struct buf *b, double v);
void ambience_put_f32(struct buf *b, float v);
// A length, then the bytes.
void ambience_put_str(struct buf *b, str s);

// A reader over snapshot bytes. A read past the end gives zero and marks it bad, so a restore reads
// on and checks once, at the end.
struct ambience_wire {
    str data;
    size_t at;
    bool bad;
};

struct ambience_wire ambience_wire_over(str data);
uint8_t ambience_get_u8(struct ambience_wire *w);
bool ambience_get_bool(struct ambience_wire *w);
uint32_t ambience_get_u32(struct ambience_wire *w);
int32_t ambience_get_i32(struct ambience_wire *w);
uint64_t ambience_get_u64(struct ambience_wire *w);
int64_t ambience_get_i64(struct ambience_wire *w);
double ambience_get_f64(struct ambience_wire *w);
float ambience_get_f32(struct ambience_wire *w);
// The next length-prefixed run of bytes, pointing into the data.
str ambience_get_str(struct ambience_wire *w);
// A count of items each at least item_bytes long, refused (0, and bad) when the rest can't hold
// them, so a bad count never allocates.
size_t ambience_get_count(struct ambience_wire *w, size_t item_bytes);
// Whether every read was in the data; err says what of names was cut short.
STATUS enum status ambience_wire_check(const struct ambience_wire *w, str what, struct error *err);

// ---- an effect: its definition and the calls it answers

struct ambience_effect_def {
    str name;
    // The grid height its motion and sizes are calibrated at (rain's 180), or 0 for none, which
    // the painter draws at the meadow's art height.
    int grid_height;
    // Its look has no coupling to a past it missed (rain): it starts from its intro.
    bool fresh_join;
    // Its ending holds a terminal look (lifecycle ended) until an intro, rather than resuming.
    bool ending_terminal;
    // Given no settings, it starts from all zeros, as the Go's config struct does, for settle to fill
    // (its withDefaults): a knob the Go leaves at zero then runs at zero, whatever its schema's
    // default, which the dev panel and the scenes go by.
    bool bare_zero;
    const struct ambience_knob *knobs;
    size_t knob_count;
    size_t settings_size;
    size_t size; // of the effect's own state, allocated zeroed and handed to each call as self
    // Puts a settings struct in range (the Go's withDefaults); nullptr when it needs nothing.
    // Settled settings settle to themselves: a restore and a client's config settle them again.
    void (*settle)(void *settings);

    // A simulation of w x h cells (each at least 1), seeded, with settings already settled.
    void (*init)(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings);
    void (*drop)(void *self);
    void (*resize)(void *self, int w, int h);
    void (*step)(void *self);
    // The grid as of now, painted if it must be; the effect's own, valid until its next call.
    const struct ambience_grid *(*frame)(void *self);
    // The near layer drawn over the frame (only rain has one); nullptr for none.
    const struct ambience_grid *(*overlay)(void *self);
    // Fires the named event; false when the effect has no such event.
    bool (*trigger)(void *self, str name);
    // Its settings now, and new ones (settled).
    const void *(*settings)(void *self);
    void (*configure)(void *self, const void *settings);
    // Its state as the website's wire carries it, and back.
    void (*snapshot)(void *self, struct buf *out);
    STATUS enum status (*restore)(void *self, struct ambience_wire *in, struct error *err);
    // Its restart-safe state, and back.
    void (*persist)(void *self, struct buf *out);
    STATUS enum status (*restore_persisted)(void *self, struct ambience_wire *in, struct error *err);
    // Folds entropy into its generator.
    void (*entropy)(void *self, int64_t delta);
    int64_t (*tick)(void *self);
    enum ambience_lifecycle (*lifecycle)(void *self);
    struct ambience_log *(*log)(void *self);
};

// A knob of a settings struct, its field stored as a double, int or bool (store_), as the Go's
// config structs keep them.
#define AMBIENCE_KNOB_AS(store_, type_, field, key_, label_, slot_, group_, kind, min_, max_, step_, def_, trigger_, desc) \
    {.key = AMBIENCE_S(key_),                                                                                               \
     .label = AMBIENCE_S(label_),                                                                                           \
     .group = AMBIENCE_S(group_),                                                                                           \
     .description = AMBIENCE_S(desc),                                                                                       \
     .trigger = AMBIENCE_S(trigger_),                                                                                       \
     .min = (min_),                                                                                                         \
     .max = (max_),                                                                                                         \
     .step = (step_),                                                                                                       \
     .def = (def_),                                                                                                         \
     .offset = offsetof(type_, field),                                                                                      \
     .slot = ambience_slot_##slot_,                                                                                         \
     .type = ambience_knob_##kind,                                                                                          \
     .store = ambience_store_##store_}

// A knob of a settings struct whose fields are all doubles, as the procedural effects' are (the
// Go keeps their settings in a map of float64).
#define AMBIENCE_KNOB(type_, field, ...) AMBIENCE_KNOB_AS(double, type_, field, __VA_ARGS__)

// Room for at least need items in a list of items with cap places, from allocator a, doubling.
#define AMBIENCE_RESERVE(a, items, cap, need)                                              \
    do {                                                                                   \
        if ((size_t)(need) > (cap)) {                                                      \
            size_t room_ = (cap) == 0 ? 8 : (cap) * 2;                                     \
            while (room_ < (size_t)(need)) {                                               \
                room_ *= 2;                                                                \
            }                                                                              \
            (items) = (items) == nullptr ? ALLOC(a, typeof(*(items)), room_)               \
                                         : ALLOC_RESIZE(a, items, cap, room_);             \
            (cap) = room_;                                                                 \
        }                                                                                  \
    } while (0)

// ---- what the procedural effects share (the Go's ProceduralState and proceduralRenderState)

// The Go's math.Pi.
constexpr double AMBIENCE_PI = 3.14159265358979323846;

// Timer and value slots an effect may name (by its own enum). Distant storm names ten values; at
// most 32, a bit each in has_value.
constexpr int AMBIENCE_PROC_SLOTS = 16;
static_assert(AMBIENCE_PROC_SLOTS <= 32);

// A procedural effect's simulation: its grid, generator, log and tick, and named timers and values
// (the Go's Timers and Values maps). A running timer counts down a tick each step; a value is
// absent until set, and reads as a fallback while absent.
struct ambience_proc {
    struct allocator *a;
    struct ambience_grid grid;
    struct ambience_rng rng;
    struct ambience_log log;
    int64_t tick;
    int32_t timers[AMBIENCE_PROC_SLOTS];
    double values[AMBIENCE_PROC_SLOTS];
    uint32_t has_value; // a bit per value slot set
};

void ambience_proc_init(struct ambience_proc *p, struct allocator *a, int w, int h, int64_t seed);
void ambience_proc_drop(struct ambience_proc *p);
void ambience_proc_resize(struct ambience_proc *p, int w, int h);
// The tick on by one and every running timer down by one: the start of each Go Step.
void ambience_proc_advance(struct ambience_proc *p);
void ambience_proc_set(struct ambience_proc *p, int slot, double v);
void ambience_proc_unset(struct ambience_proc *p, int slot);
double ambience_proc_value(const struct ambience_proc *p, int slot, double fallback);
// The state on the wire: tick, lifecycle, timers, values, generator. A snapshot and the persisted
// state are the same bytes, as the Go's two structs hold the same fields.
void ambience_proc_put(const struct ambience_proc *p, enum ambience_lifecycle l, struct buf *out);
// Reads what put wrote; the lifecycle is read past (it follows from the timers), and a generator
// state of 0 leaves the generator as it is. Nothing changes when the bytes are cut short.
void ambience_proc_get(struct ambience_proc *p, struct ambience_wire *in);
// The calls that are the same for every procedural effect, whose state starts with its struct
// ambience_proc (self is the effect's own struct).
void ambience_proc_drop_self(void *self);
void ambience_proc_resize_self(void *self, int w, int h);
STATUS enum status ambience_proc_get_self(void *self, struct ambience_wire *in, struct error *err);
void ambience_proc_entropy_self(void *self, int64_t delta);
int64_t ambience_proc_tick_self(void *self);
struct ambience_log *ambience_proc_log_self(void *self);
// A whole number from a setting (the Go's intCfg).
int ambience_proc_int(double v);
// An ending's length: its fade and its linger (at least 0), at least 1.
int ambience_proc_ending_total(double dur, double linger);
// Paints c at (col, row) of g by each channel's brighter (the Go's paintMax): nothing off the grid
// or for black, c itself on an empty cell.
void ambience_paint_max(struct ambience_grid *g, int row, int col, struct ambience_rgba c);
// Whether a settings field is unset, for a settle to give it its default: 0, but not -0.0, which
// a settle puts where a set field comes to 0 (it paints as 0, and settling again keeps it).
bool ambience_unset(double v);
// v, with 0 as -0.0: a set field brought to 0, kept from being taken for unset.
double ambience_kept_zero(double v);
// The default of the knob at offset in a table, for a settle's fallbacks.
double ambience_knob_default(const struct ambience_knob *knobs, size_t count, size_t offset);
// base jittered by up to spread either way, at least 1 (the Go's jitterInt).
int ambience_jitter_int(struct ambience_rng *rng, int base, double spread);

// Painting a procedural frame onto the effect's grid, from its seed (the generator's state, so a
// frame is a function of the state) and tick.
struct ambience_canvas {
    struct ambience_grid *g;
    int w, h;
    int64_t tick;
    uint64_t seed;
};

// The grid emptied, for a frame painted from nothing.
struct ambience_canvas ambience_canvas_over(struct ambience_proc *p);
// A fixed pseudo-random number in [0, 1) for i, from the seed.
double ambience_canvas_hash(const struct ambience_canvas *c, int i);
void ambience_fill_rect(struct ambience_canvas *c, int x0, int y0, int w, int h, struct ambience_rgba col);
void ambience_fill_rect_alpha(struct ambience_canvas *c, int x0, int y0, int w, int h, struct ambience_rgba col,
                              double alpha);
void ambience_paint_px(struct ambience_canvas *c, int x, int y, struct ambience_rgba col);
void ambience_paint_px_alpha(struct ambience_canvas *c, int x, int y, struct ambience_rgba col, double alpha);
// Over the cell at (x, y), inside the grid: replaced when alpha is 1 or the cell empty, else mixed.
void ambience_blend(struct ambience_canvas *c, int x, int y, struct ambience_rgba col, double alpha);
// Every row from top's colour to bottom's.
void ambience_vertical_gradient(struct ambience_canvas *c, struct ambience_rgba top, struct ambience_rgba bottom);
// Stars: density of the cells above max_y, each one cell of col.
void ambience_star_speckles(struct ambience_canvas *c, double density, struct ambience_rgba col, int max_y);

static inline int ambience_imax(int a, int b) {
    return a > b ? a : b;
}
static inline int ambience_imin(int a, int b) {
    return a < b ? a : b;
}
static inline double ambience_dmax(double a, double b) {
    return a > b ? a : b;
}
static inline double ambience_dmin(double a, double b) {
    return a < b ? a : b;
}
double ambience_clamp01(double v);
// v mod m, bit for bit as fmod, quicker for v in [0, 3m).
double ambience_mod_small(double v, double m);
// v mod m in [0, m); 0 when m is 0.
double ambience_positive_mod(double v, double m);
// Hue in degrees, saturation and lightness in [0, 1].
struct ambience_rgba ambience_hsl_to_rgb(double h, double s, double l);
// hsl_to_rgb with the hue wrapped and the rest clamped (the renderer's hsl).
struct ambience_rgba ambience_hsl(double hue, double sat, double light);
struct ambience_rgba ambience_mix(struct ambience_rgba a, struct ambience_rgba b, double t);
// How far through a phase of total ticks with left to go, in [0, 1].
double ambience_phase_progress(int total, int left);

// Each effect's definition, in its own file.
extern const struct ambience_effect_def ambience_aurora;
extern const struct ambience_effect_def ambience_autumn_leaves;
extern const struct ambience_effect_def ambience_beach;
extern const struct ambience_effect_def ambience_birds_on_a_wire;
extern const struct ambience_effect_def ambience_bog;
extern const struct ambience_effect_def ambience_burning_trees;
extern const struct ambience_effect_def ambience_campfire;
extern const struct ambience_effect_def ambience_cave_crystals;
extern const struct ambience_effect_def ambience_constellations;
extern const struct ambience_effect_def ambience_cottage_chimney;
extern const struct ambience_effect_def ambience_crystal_ball;
extern const struct ambience_effect_def ambience_distant_storm;
extern const struct ambience_effect_def ambience_dust;
extern const struct ambience_effect_def ambience_fireflies;
extern const struct ambience_effect_def ambience_lava_lamp;
extern const struct ambience_effect_def ambience_lighthouse;
extern const struct ambience_effect_def ambience_magic_portal;
extern const struct ambience_effect_def ambience_meadow;
extern const struct ambience_effect_def ambience_mysterious_man;
extern const struct ambience_effect_def ambience_paper_lanterns;
extern const struct ambience_effect_def ambience_pond;
extern const struct ambience_effect_def ambience_rain;
extern const struct ambience_effect_def ambience_rain_on_window;
extern const struct ambience_effect_def ambience_rowboat;
extern const struct ambience_effect_def ambience_sand;
extern const struct ambience_effect_def ambience_slimes;
extern const struct ambience_effect_def ambience_snow;
extern const struct ambience_effect_def ambience_snow_globe;
extern const struct ambience_effect_def ambience_spider_web;
extern const struct ambience_effect_def ambience_starfield;
extern const struct ambience_effect_def ambience_tetris;
extern const struct ambience_effect_def ambience_train;
extern const struct ambience_effect_def ambience_underwater;
extern const struct ambience_effect_def ambience_volcano;
extern const struct ambience_effect_def ambience_water_pipe;
extern const struct ambience_effect_def ambience_waterfall;
extern const struct ambience_effect_def ambience_wheat_field;
extern const struct ambience_effect_def ambience_windmill;

// Every effect, sorted by name (the Go's effects.All).
extern const struct ambience_effect_def *const ambience_effects[];
extern const size_t ambience_effects_len;
// The effect of that name, or nullptr.
const struct ambience_effect_def *ambience_effect_find(str name);

// One effect's simulation, with what its calls need around them (the Go's effects runtimes).
struct ambience_effect {
    const struct ambience_effect_def *def;
    struct allocator *a;
    void *self;
    int w, h;
};

// A new simulation of w x h cells; settings nullptr for the defaults.
struct ambience_effect *ambience_effect_new(struct allocator *a, const struct ambience_effect_def *def, int w, int h,
                                            int64_t seed, const void *settings);
void ambience_effect_drop(struct ambience_effect *e);
void ambience_effect_resize(struct ambience_effect *e, int w, int h);
// The settings, settled, then given to the effect.
void ambience_effect_configure(struct ambience_effect *e, const void *settings);
// The envelope (the Go's effects.Envelope): tick, grid size, settings, then the effect's state.
void ambience_effect_snapshot(struct ambience_effect *e, struct buf *out);
STATUS enum status ambience_effect_restore(struct ambience_effect *e, str data, struct error *err);
// The restart-safe envelope (the Go's effects.PersistedState): grid size, settings, state.
void ambience_effect_persist(struct ambience_effect *e, struct buf *out);
STATUS enum status ambience_effect_restore_persisted(struct ambience_effect *e, str data, struct error *err);

// ---- the painter's core: one thread's state, driven by calls and a clock (the Go's painter)

struct ambience_scene {
    struct ambience_effect *e;
    int w, h, scale;
};

struct ambience_paint {
    struct allocator *a;
    uint64_t seed;
    int fps;
    // The clock, in milliseconds: platform_timer_ms, or a test's.
    uint64_t (*now)(void *ctx);
    void *now_ctx;
    // Called with each frame painted: width x height RGBA8 cells at scale.
    void (*publish)(void *ctx, int w, int h, int scale, const uint8_t *pixels);
    void *publish_ctx;

    int screen_w, screen_h;
    struct ambience_scene *scenes; // one per effect, by its index in ambience_effects; e nullptr until shown
    const struct ambience_effect_def *wanted;
    struct ambience_scene *shown;
    bool running;

    uint64_t clock_start;
    int64_t ticks_owed;
    int64_t frames_due;
    uint8_t *pixels;
    size_t pixels_cap;
};

// The brightest a pixel may be, as relative luminance: a fifth of white's.
constexpr double AMBIENCE_LUM_CAP = 0.2;

void ambience_paint_init(struct ambience_paint *p, struct allocator *a, uint64_t seed, int fps);
void ambience_paint_drop(struct ambience_paint *p);
// The window's size; a shown effect is refitted and painted at once.
void ambience_paint_size(struct ambience_paint *p, int w, int h);
// Shows def and sets it moving, making it once a size is known.
void ambience_paint_show(struct ambience_paint *p, const struct ambience_effect_def *def);
void ambience_paint_hold(struct ambience_paint *p);
void ambience_paint_resume(struct ambience_paint *p);
bool ambience_paint_moving(const struct ambience_paint *p);
// When the next frame falls due, on the clock.
uint64_t ambience_paint_next_frame_at(const struct ambience_paint *p);
// Steps the shown effect by the ticks the clock owes (at most a second's) and counts the frame.
void ambience_paint_advance(struct ambience_paint *p);
// Steps the shown effect n ticks.
void ambience_paint_step(struct ambience_paint *p, int64_t n);
// Paints the shown effect's frame and publishes it.
void ambience_paint_emit(struct ambience_paint *p);
// The grid an effect is drawn at for the window: enough cells to cover it at a whole scale.
void ambience_paint_grid(const struct ambience_paint *p, const struct ambience_effect_def *def, int *w, int *h,
                         int *scale);
// The luminance of an sRGB colour, and the cap applied to RGBA8 cells.
double ambience_luminance(uint8_t r, uint8_t g, uint8_t b);
double ambience_linear(uint8_t v);
void ambience_dim(uint8_t *px, size_t len);

#endif
