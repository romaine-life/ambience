// The seeded generator every effect draws from: the Go's rngutil, splitmix64 bit for bit, so a
// seed gives the same simulation here as it did there.
#include "ambience_internal.h"

// The state a zero seed or a zeroed state becomes.
static constexpr uint64_t rng_default_state = 0x9e3779b97f4a7c15U;

struct ambience_rng ambience_rng_new(int64_t seed) {
    struct ambience_rng r = {0};
    ambience_rng_set_state(&r, (uint64_t)seed);
    return r;
}

void ambience_rng_set_state(struct ambience_rng *r, uint64_t state) {
    r->state = state == 0 ? rng_default_state : state;
}

void ambience_rng_mix(struct ambience_rng *r, int64_t delta) {
    r->state ^= (uint64_t)delta;
    if (r->state == 0) {
        r->state = rng_default_state;
    }
}

uint64_t ambience_rng_u64(struct ambience_rng *r) {
    r->state += 0x9e3779b97f4a7c15U;
    uint64_t z = r->state;
    z = (z ^ (z >> 30U)) * 0xbf58476d1ce4e5b9U;
    z = (z ^ (z >> 27U)) * 0x94d049bb133111ebU;
    return z ^ (z >> 31U);
}

int64_t ambience_rng_int63(struct ambience_rng *r) {
    return (int64_t)(ambience_rng_u64(r) >> 1U);
}

int ambience_rng_intn(struct ambience_rng *r, int n) {
    if (n <= 0) {
        return 0;
    }
    return (int)(ambience_rng_u64(r) % (uint64_t)n);
}

double ambience_rng_float(struct ambience_rng *r) {
    return (double)(ambience_rng_u64(r) >> 11U) * (1.0 / 9007199254740992.0);
}
