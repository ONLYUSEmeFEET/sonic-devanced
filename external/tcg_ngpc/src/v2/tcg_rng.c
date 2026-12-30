/*
 * tcg_rng.c - Lifted EU Sonic Advance Tiny Chao Garden PRNG functions.
 * Verified against build/oracle/sa1eu_tcg.gba (Ghidra EU project sa1eu-tcg).
 * Global state in EU IWRAM: gRngState @ 0x03000840 (u32).
 * Strict C89 (-std=c89 -pedantic).
 */
#include "tcg_rng.h"

/*
 * @va 0x02001154
 * @status AB_PASS
 * EU RngGetState: returns *gRngState (0x03000840).
 */
unsigned long tcg_v2_rng_get_state(const unsigned long *rng_state) {
    return (*rng_state) & 0xFFFFFFFFul;
}

/*
 * @va 0x02001160
 * @status AB_PASS
 * EU RngSeed: writes seed to *gRngState (0x03000840).
 */
void tcg_v2_rng_seed(unsigned long *rng_state, unsigned long seed) {
    *rng_state = seed & 0xFFFFFFFFul;
}

/*
 * Helper returning unsigned long so NgpCraft TLCS-900 codegen preserves
 * full 32-bit unsigned multiply width (C9H_mullu) instead of narrowing
 * to the caller's 16-bit return type.
 */
static unsigned long tcg_v2_rng_lcg_step(unsigned long s) {
    return (s * 0x41C64E6Dul + 0x00003039ul) & 0xFFFFFFFFul;
}

/*
 * @va 0x0200116C
 * @status AB_PASS
 * EU RngNext: advances 32-bit LCG (s * 0x41C64E6D + 0x00003039)
 * and returns (s & 0x7FFFFFFF) >> 16.
 */
unsigned short tcg_v2_rng_next(unsigned long *rng_state) {
    unsigned long s;
    s = tcg_v2_rng_lcg_step(*rng_state);
    *rng_state = s;
    return (unsigned short)((s & 0x7FFFFFFFul) >> 16);
}
