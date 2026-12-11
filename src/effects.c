// The list of effects: one place every effect is named, sorted by name (the Go's effects.All).
#include <string.h>

#include "ambience_internal.h"

const struct ambience_effect_def *const ambience_effects[] = {
    &ambience_aurora,
    &ambience_autumn_leaves,
    &ambience_beach,
    &ambience_birds_on_a_wire,
    &ambience_bog,
    &ambience_burning_trees,
    &ambience_campfire,
    &ambience_cave_crystals,
    &ambience_constellations,
    &ambience_cottage_chimney,
    &ambience_crystal_ball,
    &ambience_distant_storm,
    &ambience_dust,
    &ambience_fireflies,
    &ambience_lava_lamp,
    &ambience_lighthouse,
    &ambience_magic_portal,
    &ambience_meadow,
    &ambience_mysterious_man,
    &ambience_paper_lanterns,
    &ambience_pond,
    &ambience_rain,
    &ambience_rain_on_window,
    &ambience_rowboat,
    &ambience_sand,
    &ambience_slimes,
    &ambience_snow,
    &ambience_snow_globe,
    &ambience_spider_web,
    &ambience_starfield,
    &ambience_tetris,
    &ambience_train,
    &ambience_underwater,
    &ambience_volcano,
    &ambience_water_pipe,
    &ambience_waterfall,
    &ambience_wheat_field,
    &ambience_windmill,
};

const size_t ambience_effects_len = sizeof ambience_effects / sizeof ambience_effects[0];

static bool effects_same(str a, str b) {
    return a.len == b.len && (a.len == 0 || memcmp(a.ptr, b.ptr, a.len) == 0);
}

const struct ambience_effect_def *ambience_effect_find(str name) {
    for (size_t i = 0; i < ambience_effects_len; i++) {
        if (effects_same(ambience_effects[i]->name, name)) {
            return ambience_effects[i];
        }
    }
    return nullptr;
}

size_t ambience_effect_count(void) {
    return ambience_effects_len;
}

str ambience_effect_name(size_t i) {
    return i < ambience_effects_len ? ambience_effects[i]->name : STR("");
}

bool ambience_effect_exists(str name) {
    return ambience_effect_find(name) != nullptr;
}
