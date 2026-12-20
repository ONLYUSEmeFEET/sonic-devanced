#include <stdio.h>
#include "sn_types.h"
#include "sn_player.h"

static int g_fail = 0;

static void check_u32(const char *name, sn_u32 got, sn_u32 want) {
    if (got == want) {
        printf("[PASS] %s (%lu)\n", name, (unsigned long)got);
    } else {
        printf("[FAIL] %s: got %lu, want %lu\n", name, (unsigned long)got, (unsigned long)want);
        g_fail++;
    }
}

int main(void) {
    SnPlayerState p;

    /* ref: sa2-main stage_results.c:259-279 tiers (unverified; extract by script in Phase 6) */
    check_u32("0:00 -> 80000", sn_calc_time_bonus(0u),   80000UL);
    check_u32("0:29 -> 80000", sn_calc_time_bonus(29u),  80000UL);
    check_u32("0:30 -> 50000", sn_calc_time_bonus(30u),  50000UL);
    check_u32("0:49 -> 50000", sn_calc_time_bonus(49u),  50000UL);
    check_u32("0:50 -> 10000", sn_calc_time_bonus(50u),  10000UL);
    check_u32("1:00 -> 5000",  sn_calc_time_bonus(60u),  5000UL);
    check_u32("1:30 -> 4000",  sn_calc_time_bonus(90u),  4000UL);
    check_u32("2:00 -> 3000",  sn_calc_time_bonus(120u), 3000UL);
    check_u32("3:00 -> 2000",  sn_calc_time_bonus(180u), 2000UL);
    check_u32("4:00 -> 1000",  sn_calc_time_bonus(240u), 1000UL);
    check_u32("5:00 -> 500",   sn_calc_time_bonus(300u), 500UL);
    check_u32("6:00 -> 0",     sn_calc_time_bonus(360u), 0UL);

    p.score = 0UL;
    p.next_1up_score = 50000UL;
    p.lives = 3u;
    sn_player_add_score(&p, 100u);
    check_u32("add_score 100 no 1up", (sn_u32)p.lives, 3u);
    sn_player_add_score32(&p, 80000UL);
    check_u32("add_score32 80000", p.score, 80100UL);
    check_u32("1up awarded", (sn_u32)p.lives, 4u);
    check_u32("next_1up_score", p.next_1up_score, 100000UL);

    return g_fail ? 1 : 0;
}
