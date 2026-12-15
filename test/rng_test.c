// The seeded generator is the Go's rngutil (splitmix64) bit for bit: the values here are what the
// Go printed for the same calls, so a seed replays the same world on either.
#include <test_harness.h>

#include "../src/ambience_internal.h"

TEST(draws_match_the_go) {
    struct ambience_rng r = ambience_rng_new(42);
    EXPECT_EQ(ambience_rng_u64(&r), 0xbdd732262feb6e95U);
    EXPECT_EQ(ambience_rng_u64(&r), 0x28efe333b266f103U);
    EXPECT_EQ(ambience_rng_int63(&r), 2569641874231381929);
    EXPECT_EQ(ambience_rng_intn(&r, 1000), 764);
    EXPECT_EQ(ambience_rng_float(&r), 0.038030168540246212);
}

TEST(entropy_mixes_as_the_go_does) {
    struct ambience_rng r = ambience_rng_new(42);
    for (int i = 0; i < 5; i++) {
        (void)ambience_rng_u64(&r);
    }
    ambience_rng_mix(&r, -7);
    EXPECT_EQ(r.state, 0xe8ea9f60838b936aU);
    EXPECT_EQ(ambience_rng_u64(&r), 0x30a2cb56b627fbbfU);
}

TEST(seed_zero_is_the_fixed_state) {
    struct ambience_rng r = ambience_rng_new(0);
    EXPECT_EQ(r.state, 0x9e3779b97f4a7c15U);
    EXPECT_EQ(ambience_rng_intn(&r, 0), 0);
    EXPECT_EQ(ambience_rng_intn(&r, -3), 0);
}
