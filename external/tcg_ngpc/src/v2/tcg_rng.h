/*
 * tcg_rng.h - Lifted EU Sonic Advance Tiny Chao Garden PRNG functions.
 * Strict C89 (-std=c89 -pedantic).
 */
#ifndef TCG_V2_RNG_H
#define TCG_V2_RNG_H

/* @va 0x02001154 @status AB_PASS */
unsigned long tcg_v2_rng_get_state(const unsigned long *rng_state);

/* @va 0x02001160 @status AB_PASS */
void tcg_v2_rng_seed(unsigned long *rng_state, unsigned long seed);

/* @va 0x0200116C @status AB_PASS */
unsigned short tcg_v2_rng_next(unsigned long *rng_state);

#endif /* TCG_V2_RNG_H */
