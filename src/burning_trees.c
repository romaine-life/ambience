// Burning trees: a row of trees along the soil where single trees catch, burn, gutter and go to
// ash, fire passing to their neighbours, with flares and lulls, an intro that regrows the row and
// an ending that clears it and starts over (the Go's sim/burning_trees.go, painted as the Go's
// BurningTrees.GridCopy paints it: trunks and canopies coloured by each tree's state).
#include <string.h>

#include "ambience_internal.h"

struct bt_settings {
    int intro_dur;
    double intro_growth;
    int ending_dur, ending_linger;
    double ending_ash;
    int tree_count;
    double tree_width, tree_min_h, tree_max_h, baseline, canopy;
    int ignite_dur, burn_dur, ash_dur;
    double spread_p, flame_h, flicker, ember_rate, glow, smoke;
    double canopy_hue, flame_hue, hue_sp, sat, lmin, lmax;
    double ignite_p, flare_p, lull_p;
    int flare_dur;
    double flare_mult;
    int lull_dur;
    double lull_mult;
};

#define BT_KNOB(store, field, ...) AMBIENCE_KNOB_AS(store, struct bt_settings, field, #field, __VA_ARGS__)

static const struct ambience_knob bt_knobs[] = {
    BT_KNOB(int, intro_dur, "intro dur", spawn, "introduction", int, 10, 240, 5, 60, "intro",
            "Ticks spent growing the row from sprouts into readable trees before fire is allowed."),
    BT_KNOB(double, intro_growth, "intro growth", spawn, "introduction", float, 0.02, 0.6, 0.02, 0.18, "",
            "Starting canopy fraction during the intro before each tree finishes growing in."),
    BT_KNOB(int, ending_dur, "ending dur", end, "ending", int, 10, 240, 5, 80, "ending",
            "Ticks spent extinguishing remaining flames and dimming the grove."),
    BT_KNOB(int, ending_linger, "ending linger", end, "ending", int, 0, 160, 5, 30, "",
            "Extra still ticks after the flames are out so charred stumps can hold the frame."),
    BT_KNOB(double, ending_ash, "ending ash", end, "ending", float, 0, 1, 0.05, 0.35, "",
            "Fraction of ash silhouettes that linger into the outro instead of dropping straight to soil."),
    BT_KNOB(int, tree_count, "tree count", lever, "grove", int, 3, 24, 1, 9, "",
            "Number of trees in the row. Lower values read as a copse; higher values read as a tree line."),
    BT_KNOB(double, tree_width, "tree width", lever, "grove", float, 4, 14, 0.5, 7, "",
            "Horizontal cells each tree occupies in the row."),
    BT_KNOB(double, tree_min_h, "min height", lever, "grove", float, 4, 24, 0.5, 8, "",
            "Minimum tree height in pixels above the soil."),
    BT_KNOB(double, tree_max_h, "max height", lever, "grove", float, 6, 32, 0.5, 16, "",
            "Maximum tree height in pixels above the soil."),
    BT_KNOB(double, baseline, "baseline", lever, "grove", float, 0.5, 0.95, 0.01, 0.86, "",
            "Vertical position of the soil line as a fraction of the frame height."),
    BT_KNOB(double, canopy, "canopy", lever, "grove", float, 0.2, 1, 0.02, 0.62, "",
            "How dense the canopy reads; lower values feel sparse and skeletal."),
    BT_KNOB(int, ignite_dur, "ignite dur", lever, "fire", int, 8, 120, 2, 30, "",
            "Ticks a tree spends in the early igniting phase before the full burn takes hold."),
    BT_KNOB(int, burn_dur, "burn dur", lever, "fire", int, 60, 600, 10, 220, "",
            "Ticks each tree stays in the bright burning phase before the canopy is consumed."),
    BT_KNOB(int, ash_dur, "ash dur", lever, "fire", int, 20, 300, 5, 80, "",
            "Ticks the dim guttering ashing phase lasts before only the bare stump remains."),
    BT_KNOB(double, spread_p, "spread", lever, "fire", float, 0, 0.06, 0.001, 0.012, "",
            "Per-tick chance per burning tree of igniting an adjacent neighbor."),
    BT_KNOB(double, flame_h, "flame height", lever, "fire", float, 3, 22, 0.5, 9, "",
            "How tall the flame plume rises above each burning tree's canopy."),
    BT_KNOB(double, flicker, "flicker", lever, "fire", float, 0.1, 1.4, 0.05, 0.7, "",
            "Side-to-side and height variation inside the flame body."),
    BT_KNOB(double, ember_rate, "embers", lever, "fire", float, 0, 1, 0.02, 0.32, "",
            "How many embers rise from each burning tree."),
    BT_KNOB(double, glow, "glow", lever, "fire", float, 0.05, 1, 0.02, 0.45, "",
            "Strength of the warm light cast around each burning tree."),
    BT_KNOB(double, smoke, "smoke", lever, "fire", float, 0, 1, 0.02, 0.45, "",
            "How much smoke trails up from burning and ashing trees."),
    BT_KNOB(double, canopy_hue, "canopy hue", lever, "color", float, 60, 200, 1, 118, "",
            "Base canopy hue for healthy trees. Lower values lean yellow-green; higher lean blue-green."),
    BT_KNOB(double, flame_hue, "flame hue", lever, "color", float, 0, 60, 1, 22, "",
            "Base flame hue. Lower values lean redder; higher values lean orange-yellow."),
    BT_KNOB(double, hue_sp, "hue spread", lever, "color", float, 0, 40, 1, 14, "",
            "Variation across canopy and flame tones between trees."),
    BT_KNOB(double, sat, "saturation", lever, "color", float, 0.2, 1, 0.02, 0.62, "", "Overall scene saturation."),
    BT_KNOB(double, lmin, "light min", lever, "color", float, 0.05, 0.5, 0.01, 0.18, "",
            "Minimum lightness used for ash, charred trunks, and the outer flame edge."),
    BT_KNOB(double, lmax, "light max", lever, "color", float, 0.45, 1, 0.01, 0.82, "",
            "Maximum lightness used for sunlit canopies and the hottest flame cores."),
    BT_KNOB(double, ignite_p, "ignite", event, "", float, 0, 0.02, 0.0005, 0, "ignite",
            "Per-tick chance of a fresh tree catching fire on its own."),
    BT_KNOB(double, flare_p, "flare", event, "", float, 0, 0.02, 0.0005, 0, "flare",
            "Per-tick chance of the active flames briefly intensifying together."),
    BT_KNOB(double, lull_p, "lull", event, "", float, 0, 0.02, 0.0005, 0, "lull",
            "Per-tick chance of the active flames briefly dropping into a calmer burn."),
    BT_KNOB(int, flare_dur, "flare dur", event_mod, "flare", int, 8, 160, 4, 36, "",
            "Duration of a brighter flare across active flames."),
    BT_KNOB(double, flare_mult, "flare x", event_mod, "flare", float, 1.05, 3, 0.05, 1.7, "",
            "Brightness multiplier applied while a flare is active."),
    BT_KNOB(int, lull_dur, "lull dur", event_mod, "lull", int, 10, 220, 5, 60, "",
            "Duration of the calmer lower-flame window."),
    BT_KNOB(double, lull_mult, "lull x", event_mod, "lull", float, 0.1, 1, 0.05, 0.55, "",
            "Brightness multiplier applied while a lull is active."),
};

// A tree's stage: healthy, catching, in full flame, guttering, and a burnt stump.
enum bt_stage : uint8_t { bt_alive, bt_igniting, bt_burning, bt_ashing, bt_ash };

struct bt_tree {
    uint8_t stage;
    int phase_left, phase_total;
};

// Its row and lifecycle counters first: the tests read them.
struct burning_trees {
    struct bt_tree *trees;
    size_t count;
    int intro_ticks, intro_total;
    int ending_ticks, ending_total, ending_fade;
    int flare_ticks;
    double flare_gain;
    int lull_ticks;
    struct allocator *a;
    int w, h;
    struct ambience_grid grid;
    struct ambience_rng rng;
    struct bt_settings settings;
    int64_t tick;
    struct ambience_log log;
};

static void bt_settle(void *settings) {
    struct bt_settings *s = settings;
    if (s->intro_dur == 0 && s->intro_growth == 0) {
        s->intro_dur = 60;
        s->intro_growth = 0.18;
    } else {
        if (s->intro_dur <= 0) {
            s->intro_dur = 60;
        }
        if (s->intro_growth < 0) {
            s->intro_growth = 0;
        }
    }
    s->intro_growth = ambience_clamp01(s->intro_growth);
    if (s->ending_dur == 0 && s->ending_linger == 0 && s->ending_ash == 0) {
        s->ending_dur = 80;
        s->ending_linger = 30;
        s->ending_ash = 0.35;
    } else {
        if (s->ending_dur <= 0) {
            s->ending_dur = 80;
        }
        if (s->ending_linger < 0) {
            s->ending_linger = 0;
        }
        if (s->ending_ash < 0) {
            s->ending_ash = 0;
        }
    }
    s->ending_ash = ambience_clamp01(s->ending_ash);
    if (s->tree_count <= 0) {
        s->tree_count = 9;
    }
    if (s->tree_count > 24) {
        s->tree_count = 24;
    }
    if (s->tree_width <= 0) {
        s->tree_width = 7;
    }
    if (s->tree_min_h <= 0) {
        s->tree_min_h = 8;
    }
    if (s->tree_max_h <= 0) {
        s->tree_max_h = 16;
    }
    if (s->tree_max_h < s->tree_min_h) {
        double t = s->tree_min_h;
        s->tree_min_h = s->tree_max_h;
        s->tree_max_h = t;
    }
    if (s->baseline <= 0) {
        s->baseline = 0.86;
    }
    if (s->canopy <= 0) {
        s->canopy = 0.62;
    }
    if (s->ignite_dur <= 0) {
        s->ignite_dur = 30;
    }
    if (s->burn_dur <= 0) {
        s->burn_dur = 220;
    }
    if (s->ash_dur <= 0) {
        s->ash_dur = 80;
    }
    if (s->spread_p < 0) {
        s->spread_p = 0;
    }
    if (s->flame_h <= 0) {
        s->flame_h = 9;
    }
    if (s->flicker <= 0) {
        s->flicker = 0.7;
    }
    if (s->ember_rate < 0) {
        s->ember_rate = 0;
    }
    if (s->glow <= 0) {
        s->glow = 0.45;
    }
    if (s->smoke < 0) {
        s->smoke = 0;
    }
    if (s->canopy_hue == 0) {
        s->canopy_hue = 118;
    }
    if (s->flame_hue == 0) {
        s->flame_hue = 22;
    }
    if (s->hue_sp < 0) {
        s->hue_sp = 0;
    }
    if (s->sat <= 0) {
        s->sat = 0.62;
    }
    if (s->lmin <= 0) {
        s->lmin = 0.18;
    }
    if (s->lmax <= 0) {
        s->lmax = 0.82;
    }
    if (s->lmax < s->lmin) {
        double t = s->lmin;
        s->lmin = s->lmax;
        s->lmax = t;
    }
    if (s->ignite_p < 0) {
        s->ignite_p = 0;
    }
    if (s->flare_p < 0) {
        s->flare_p = 0;
    }
    if (s->lull_p < 0) {
        s->lull_p = 0;
    }
    if (s->flare_dur <= 0) {
        s->flare_dur = 36;
    }
    if (s->flare_mult <= 0) {
        s->flare_mult = 1.7;
    }
    if (s->lull_dur <= 0) {
        s->lull_dur = 60;
    }
    if (s->lull_mult <= 0) {
        s->lull_mult = 0.55;
    }
}

static void bt_set_trees(struct burning_trees *b, struct bt_tree *trees, size_t count) {
    if (b->trees != nullptr) {
        ALLOC_DROP(b->a, b->trees, b->count);
    }
    b->trees = trees;
    b->count = count;
}

// Every tree healthy again, as many as the settings say (the Go's resetTreesLocked).
static void bt_reset_trees(struct burning_trees *b) {
    size_t n = (size_t)ambience_imax(b->settings.tree_count, 1);
    struct bt_tree *trees = ALLOC(b->a, struct bt_tree, n);
    memset(trees, 0, n * sizeof *trees);
    bt_set_trees(b, trees, n);
}

static void bt_init(void *self, struct allocator *a, int w, int h, int64_t seed, const void *settings) {
    struct burning_trees *b = self;
    b->a = a;
    b->w = w;
    b->h = h;
    ambience_grid_init(&b->grid, a, w, h);
    b->rng = ambience_rng_new(seed);
    memcpy(&b->settings, settings, sizeof b->settings);
    ambience_log_init(&b->log, a);
    bt_reset_trees(b);
}

static void bt_drop(void *self) {
    struct burning_trees *b = self;
    ambience_grid_drop(&b->grid);
    bt_set_trees(b, nullptr, 0);
    ambience_log_drop(&b->log);
}

static void bt_resize(void *self, int w, int h) {
    struct burning_trees *b = self;
    b->w = w;
    b->h = h;
}

// A healthy tree at random; false when none is.
static bool bt_pick_healthy(struct burning_trees *b, size_t *out) {
    int healthy = 0;
    for (size_t i = 0; i < b->count; i++) {
        healthy += b->trees[i].stage == bt_alive;
    }
    if (healthy == 0) {
        return false;
    }
    int pick = ambience_rng_intn(&b->rng, healthy);
    for (size_t i = 0; i < b->count; i++) {
        if (b->trees[i].stage == bt_alive && pick-- == 0) {
            *out = i;
            return true;
        }
    }
    return false;
}

static void bt_ignite(struct burning_trees *b, size_t i) {
    if (i >= b->count || b->trees[i].stage != bt_alive) {
        return;
    }
    int dur = ambience_jitter_int(&b->rng, b->settings.ignite_dur, 0.25);
    b->trees[i] = (struct bt_tree){.stage = bt_igniting, .phase_left = dur, .phase_total = dur};
}

static void bt_start_flare(struct burning_trees *b, const char *verb) {
    int dur = ambience_jitter_int(&b->rng, b->settings.flare_dur, 0.3);
    b->flare_ticks = dur;
    b->flare_gain = fmax(1, b->settings.flare_mult * (0.85 + ambience_rng_float(&b->rng) * 0.3));
    ambience_log_add(&b->log, b->tick, STR("flare"), "%s (dur=%d, x%.2f)", verb, dur, b->flare_gain);
}

static void bt_start_lull(struct burning_trees *b, const char *verb) {
    int dur = ambience_jitter_int(&b->rng, b->settings.lull_dur, 0.3);
    b->lull_ticks = dur;
    ambience_log_add(&b->log, b->tick, STR("lull"), "%s (dur=%d, x%.2f)", verb, dur, b->settings.lull_mult);
}

static void bt_start_intro(struct burning_trees *b) {
    bt_reset_trees(b);
    b->intro_total = b->settings.intro_dur;
    if (b->intro_total <= 0) {
        b->intro_total = 60;
    }
    b->intro_ticks = b->intro_total;
    b->ending_ticks = 0;
    b->ending_total = 0;
    b->ending_fade = 0;
    b->flare_ticks = 0;
    b->flare_gain = 1;
    b->lull_ticks = 0;
}

static void bt_start_ending(struct burning_trees *b) {
    b->flare_ticks = 0;
    b->flare_gain = 1;
    b->lull_ticks = 0;
    b->intro_ticks = 0;
    b->intro_total = 0;
    b->ending_fade = b->settings.ending_dur;
    if (b->ending_fade <= 0) {
        b->ending_fade = 80;
    }
    int linger = ambience_imax(b->settings.ending_linger, 0);
    b->ending_total = b->ending_fade + linger;
    if (b->ending_total < 1) {
        b->ending_total = b->ending_fade;
    }
    b->ending_ticks = b->ending_total;
}

static void bt_advance_trees(struct burning_trees *b) {
    for (size_t i = 0; i < b->count; i++) {
        struct bt_tree *t = &b->trees[i];
        if (t->stage == bt_alive) {
            continue;
        }
        if (t->phase_left > 0) {
            t->phase_left--;
        }
        if (t->phase_left > 0) {
            continue;
        }
        int dur;
        switch (t->stage) {
        case bt_igniting:
            dur = ambience_jitter_int(&b->rng, b->settings.burn_dur, 0.2);
            *t = (struct bt_tree){.stage = bt_burning, .phase_left = dur, .phase_total = dur};
            break;
        case bt_burning:
            dur = ambience_jitter_int(&b->rng, b->settings.ash_dur, 0.25);
            *t = (struct bt_tree){.stage = bt_ashing, .phase_left = dur, .phase_total = dur};
            break;
        case bt_ashing:
            *t = (struct bt_tree){.stage = bt_ash};
            break;
        default:
            break;
        }
    }
}

// Each burning tree may pass its fire to a neighbour, likeliest mid-burn.
static void bt_roll_spread(struct burning_trees *b) {
    for (size_t i = 0; i < b->count; i++) {
        if (b->trees[i].stage != bt_burning) {
            continue;
        }
        double progress = 0.5;
        if (b->trees[i].phase_total > 0) {
            progress = ambience_phase_progress(b->trees[i].phase_total, b->trees[i].phase_left);
        }
        double envelope = musl_sin(progress * AMBIENCE_PI);
        if (envelope <= 0) {
            continue;
        }
        if (ambience_rng_float(&b->rng) >= b->settings.spread_p * envelope) {
            continue;
        }
        ptrdiff_t neighbours[2] = {(ptrdiff_t)i - 1, (ptrdiff_t)i + 1};
        if (ambience_rng_float(&b->rng) < 0.5) {
            neighbours[0] = (ptrdiff_t)i + 1;
            neighbours[1] = (ptrdiff_t)i - 1;
        }
        for (int k = 0; k < 2; k++) {
            ptrdiff_t n = neighbours[k];
            if (n < 0 || n >= (ptrdiff_t)b->count || b->trees[n].stage != bt_alive) {
                continue;
            }
            bt_ignite(b, (size_t)n);
            ambience_log_add(&b->log, b->tick, STR("ignite"), "tree %d (spread)", (int)n + 1);
            break;
        }
    }
}

static void bt_step(void *self) {
    struct burning_trees *b = self;
    const struct bt_settings *s = &b->settings;
    b->tick++;
    if (b->count != (size_t)s->tree_count) {
        bt_reset_trees(b);
    }
    if (b->ending_ticks > 0) {
        b->ending_ticks--;
        if (b->ending_ticks == 0) {
            bt_start_intro(b);
            ambience_log_add(&b->log, b->tick, STR("intro"), "auto-restart (dur=%d, growth=%.2f)", b->intro_total,
                             s->intro_growth);
        }
    } else if (b->intro_ticks > 0) {
        b->intro_ticks--;
    }
    if (b->flare_ticks > 0) {
        b->flare_ticks--;
        if (b->flare_ticks == 0) {
            b->flare_gain = 1;
        }
    }
    if (b->lull_ticks > 0) {
        b->lull_ticks--;
    }
    bt_advance_trees(b);
    if (b->ending_ticks > 0 || b->intro_ticks > 0) {
        return;
    }
    size_t i;
    if (s->ignite_p > 0 && ambience_rng_float(&b->rng) < s->ignite_p && bt_pick_healthy(b, &i)) {
        bt_ignite(b, i);
        ambience_log_add(&b->log, b->tick, STR("ignite"), "tree %d (rolled)", (int)i + 1);
    }
    if (s->flare_p > 0 && ambience_rng_float(&b->rng) < s->flare_p) {
        bt_start_flare(b, "started");
    }
    if (s->lull_p > 0 && ambience_rng_float(&b->rng) < s->lull_p) {
        bt_start_lull(b, "started");
    }
    if (s->spread_p > 0) {
        bt_roll_spread(b);
    }
}

static void bt_put_pixel(struct ambience_grid *g, int x, int y, struct ambience_rgba c) {
    if (x < 0 || x >= g->w || y < 0 || y >= g->h) {
        return;
    }
    *ambience_cell(g, x, y) = (struct ambience_pixel){.filled = true, .c = c};
}

// Each tree a trunk and a diamond of canopy above the soil: green alive, flame-coloured while it
// burns, grey once it is ash.
static const struct ambience_grid *bt_frame(void *self) {
    struct burning_trees *b = self;
    const struct bt_settings *s = &b->settings;
    if (b->grid.w != b->w || b->grid.h != b->h) {
        ambience_grid_resize(&b->grid, b->w, b->h);
    } else {
        ambience_grid_clear(&b->grid);
    }
    if (b->count == 0) {
        return &b->grid;
    }
    int base = (int)round((double)(b->h - 1) * s->baseline);
    if (base < 1) {
        base = b->h - 1;
    }
    double tree_step = (double)b->w / (double)(b->count + 1);
    const struct ambience_rgba trunk_col = {96, 68, 38, 255};
    const struct ambience_rgba ash_col = {74, 66, 58, 255};
    struct ambience_rgba alive_col = ambience_hsl_to_rgb(s->canopy_hue, s->sat, s->lmin + (s->lmax - s->lmin) * 0.45);
    for (size_t i = 0; i < b->count; i++) {
        uint8_t stage = b->trees[i].stage;
        int cx = (int)round((double)(i + 1) * tree_step);
        int h = ambience_imax((int)round(s->tree_min_h + (s->tree_max_h - s->tree_min_h) * 0.55), 3);
        int half = ambience_imax((int)round(s->tree_width * (double)b->w / 160), 2);
        int trunk = h / 3;
        int canopy_top = base - h;
        int trunk_top = base - trunk;
        for (int y = trunk_top; y <= base && y >= 0 && y < b->h; y++) {
            bt_put_pixel(&b->grid, cx, y, trunk_col);
        }
        int middle = (canopy_top + trunk_top) / 2; // in whole cells, as the Go's ints divide
        for (int y = canopy_top; y <= trunk_top && y >= 0 && y < b->h; y++) {
            int width = half - (int)(fabs((double)(y - middle)) * (double)half /
                                     fmax(1, (double)(trunk_top - canopy_top)));
            width = ambience_imax(width, 1);
            for (int x = cx - width; x <= cx + width; x++) {
                switch (stage) {
                case bt_alive:
                    bt_put_pixel(&b->grid, x, y, alive_col);
                    break;
                case bt_igniting:
                case bt_burning:
                    bt_put_pixel(&b->grid, x, y,
                                 ambience_hsl_to_rgb(s->flame_hue + (double)((x + y) % 5) * s->hue_sp / 5, s->sat, s->lmax));
                    break;
                case bt_ashing:
                case bt_ash:
                    bt_put_pixel(&b->grid, x, y, ash_col);
                    break;
                default:
                    break;
                }
            }
        }
    }
    return &b->grid;
}

static bool bt_trigger(void *self, str name) {
    struct burning_trees *b = self;
    if (str_eq(name, STR("ignite"))) {
        size_t i;
        if (!bt_pick_healthy(b, &i)) {
            ambience_log_add(&b->log, b->tick, STR("ignite"), "skipped (no healthy trees)");
            return true;
        }
        bt_ignite(b, i);
        ambience_log_add(&b->log, b->tick, STR("ignite"), "tree %d (of %d)", (int)i + 1, (int)b->count);
    } else if (str_eq(name, STR("flare"))) {
        bt_start_flare(b, "triggered");
    } else if (str_eq(name, STR("lull"))) {
        bt_start_lull(b, "triggered");
    } else if (str_eq(name, STR("intro"))) {
        bt_start_intro(b);
        ambience_log_add(&b->log, b->tick, STR("intro"), "started (dur=%d, growth=%.2f)", b->intro_total,
                         b->settings.intro_growth);
    } else if (str_eq(name, STR("ending"))) {
        bt_start_ending(b);
        ambience_log_add(&b->log, b->tick, STR("ending"), "started (fade=%d, linger=%d)", b->ending_fade,
                         b->ending_total - b->ending_fade);
    } else {
        return false;
    }
    return true;
}

static const void *bt_get_settings(void *self) {
    struct burning_trees *b = self;
    return &b->settings;
}

// New settings; a new tree count starts the row over.
static void bt_configure(void *self, const void *settings) {
    struct burning_trees *b = self;
    const struct bt_settings *s = settings;
    bool regrow = s->tree_count != b->settings.tree_count;
    memcpy(&b->settings, s, sizeof b->settings);
    if (regrow) {
        bt_reset_trees(b);
    }
}

static enum ambience_lifecycle bt_lifecycle(void *self) {
    struct burning_trees *b = self;
    if (b->intro_ticks > 0) {
        return ambience_lifecycle_intro;
    }
    if (b->ending_ticks > 0) {
        return ambience_lifecycle_ending;
    }
    return ambience_lifecycle_running;
}

// The bytes a tree takes on the wire.
static constexpr size_t bt_tree_wire_bytes = 1 + 4 + 4;

// The Go's BurningTreesState, as both the snapshot and the persisted state carry it.
static void bt_put(void *self, struct buf *out) {
    struct burning_trees *b = self;
    ambience_put_i64(out, b->tick);
    ambience_put_u32(out, (uint32_t)b->count);
    for (size_t i = 0; i < b->count; i++) {
        ambience_put_u8(out, b->trees[i].stage);
        ambience_put_i32(out, b->trees[i].phase_left);
        ambience_put_i32(out, b->trees[i].phase_total);
    }
    ambience_put_i32(out, b->intro_ticks);
    ambience_put_i32(out, b->intro_total);
    ambience_put_i32(out, b->ending_ticks);
    ambience_put_i32(out, b->ending_total);
    ambience_put_i32(out, b->ending_fade);
    ambience_put_u8(out, bt_lifecycle(b));
    ambience_put_i32(out, b->flare_ticks);
    ambience_put_f64(out, b->flare_gain);
    ambience_put_i32(out, b->lull_ticks);
    ambience_put_u64(out, b->rng.state);
}

// Reads what bt_put wrote, applying it only when all of it was there; a row of no trees is a
// fresh row (the lifecycle is derived, so it is read past).
STATUS static enum status bt_restore(void *self, struct ambience_wire *in, struct error *err) {
    (void)err;
    struct burning_trees *b = self;
    int64_t tick = ambience_get_i64(in);
    size_t n = ambience_get_count(in, bt_tree_wire_bytes);
    struct bt_tree *trees = n == 0 ? nullptr : ALLOC(b->a, struct bt_tree, n);
    for (size_t i = 0; i < n; i++) {
        trees[i].stage = ambience_get_u8(in);
        trees[i].phase_left = ambience_get_i32(in);
        trees[i].phase_total = ambience_get_i32(in);
    }
    int intro_ticks = ambience_get_i32(in);
    int intro_total = ambience_get_i32(in);
    int ending_ticks = ambience_get_i32(in);
    int ending_total = ambience_get_i32(in);
    int ending_fade = ambience_get_i32(in);
    (void)ambience_get_u8(in);
    int flare_ticks = ambience_get_i32(in);
    double flare_gain = ambience_get_f64(in);
    int lull_ticks = ambience_get_i32(in);
    uint64_t state = ambience_get_u64(in);
    if (in->bad) {
        if (trees != nullptr) {
            ALLOC_DROP(b->a, trees, n);
        }
        return status_ok; // the envelope's check says what was cut short
    }
    b->tick = tick;
    if (n > 0) {
        bt_set_trees(b, trees, n);
    } else {
        bt_reset_trees(b);
    }
    b->intro_ticks = intro_ticks;
    b->intro_total = intro_total;
    b->ending_ticks = ending_ticks;
    b->ending_total = ending_total;
    b->ending_fade = ending_fade;
    b->flare_ticks = flare_ticks;
    b->flare_gain = flare_gain;
    b->lull_ticks = lull_ticks;
    if (state != 0) {
        ambience_rng_set_state(&b->rng, state);
    }
    return status_ok;
}

static void bt_entropy(void *self, int64_t delta) {
    struct burning_trees *b = self;
    ambience_rng_mix(&b->rng, delta);
}

static int64_t bt_tick(void *self) {
    struct burning_trees *b = self;
    return b->tick;
}

static struct ambience_log *bt_log(void *self) {
    struct burning_trees *b = self;
    return &b->log;
}

const struct ambience_effect_def ambience_burning_trees = {
    .name = AMBIENCE_S("burning-trees"),
    .bare_zero = true,
    .knobs = bt_knobs,
    .knob_count = sizeof bt_knobs / sizeof bt_knobs[0],
    .settings_size = sizeof(struct bt_settings),
    .size = sizeof(struct burning_trees),
    .settle = bt_settle,
    .init = bt_init,
    .drop = bt_drop,
    .resize = bt_resize,
    .step = bt_step,
    .frame = bt_frame,
    .trigger = bt_trigger,
    .settings = bt_get_settings,
    .configure = bt_configure,
    .snapshot = bt_put,
    .restore = bt_restore,
    .persist = bt_put,
    .restore_persisted = bt_restore,
    .entropy = bt_entropy,
    .tick = bt_tick,
    .lifecycle = bt_lifecycle,
    .log = bt_log,
};
