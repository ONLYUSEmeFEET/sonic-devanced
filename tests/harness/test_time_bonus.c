#include <stdio.h>
#include "sn_types.h"
#include "sn_player.h"
#include "sn_time_bonus_table.h"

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
    sn_u8 i;
    char label[64];

    /* Verify every extracted SA1 Europe ROM tier boundary and default tier */
    check_u32("0:00 -> default", sn_calc_time_bonus(0u), SN_TIME_BONUS_DEFAULT);
    check_u32("below fastest tier -> default",
              sn_calc_time_bonus((sn_u16)(k_sn_time_bonus_min_secs[SN_TIME_BONUS_TIER_COUNT - 1u] - 1u)),
              SN_TIME_BONUS_DEFAULT);

    for (i = 0u; i < SN_TIME_BONUS_TIER_COUNT; ++i) {
        sn_u16 thr = k_sn_time_bonus_min_secs[i];
        sn_u32 pts = k_sn_time_bonus_points[i];
        snprintf(label, sizeof(label), "tier[%u] at %us", (unsigned)i, (unsigned)thr);
        check_u32(label, sn_calc_time_bonus(thr), pts);

        snprintf(label, sizeof(label), "tier[%u] at %us (+1s)", (unsigned)i, (unsigned)(thr + 1u));
        check_u32(label, sn_calc_time_bonus((sn_u16)(thr + 1u)), pts);

        if (i + 1u < SN_TIME_BONUS_TIER_COUNT) {
            sn_u32 next_pts = k_sn_time_bonus_points[i + 1u];
            snprintf(label, sizeof(label), "tier[%u] at %us (-1s -> tier[%u])",
                     (unsigned)i, (unsigned)(thr - 1u), (unsigned)(i + 1u));
            check_u32(label, sn_calc_time_bonus((sn_u16)(thr - 1u)), next_pts);
        }
    }

    check_u32("9:59 -> top cap tier (0)", sn_calc_time_bonus(599u), k_sn_time_bonus_points[0]);

    /* Verify Act Clear time + ring bonus tally and 1-UP score thresholds */
    p.score = 0UL;
    p.next_1up_score = 50000UL;
    p.lives = 3u;
    sn_player_add_score(&p, 100u);
    check_u32("add_score 100 no 1up", (sn_u32)p.lives, 3u);
    {
        sn_u32 tb = sn_calc_time_bonus(25u);
        sn_u32 rb = 50UL * 100UL;
        sn_player_add_score32(&p, tb + rb);
        check_u32("add_score32 time+ring tally", p.score, 100UL + tb + rb);
    }
    check_u32("1up awarded", (sn_u32)p.lives, 4u);
    check_u32("next_1up_score", p.next_1up_score, 100000UL);

    return g_fail ? 1 : 0;
}
