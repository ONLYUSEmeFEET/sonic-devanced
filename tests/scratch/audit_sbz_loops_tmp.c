#include <stdio.h>
#include "src/core/sn_act.h"
#include "src/core/sn_player.h"
#include "src/core/sn_entities.h"

static void test_loop(sn_u8 act_idx, const char *label, sn_s16 start_x, sn_s16 approx_y) {
    const SnActDesc *act = sn_act_get(act_idx);
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    int y, floor_y = -1;
    int f;
    int saw_m3 = 0, saw_m2 = 0, saw_m1 = 0, fell_pit = 0;

    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);
    for (y = approx_y - 120; y <= approx_y + 120; y += 8) {
        if (y < 16 || y >= (int)act->coll_map->px_height - 16) continue;
        if (sn_coll_height_y(&tctx, y, start_x, 1u) > 0 &&
            sn_coll_height_y(&tctx, y - 24, start_x, 1u) == 0) {
            floor_y = y;
            break;
        }
    }
    if (floor_y < 0) {
        printf("[SKIP] %s: no floor near (%d,%d)\n", label, (int)start_x, (int)approx_y);
        return;
    }

    sn_player_init(&p, &tctx, start_x, (sn_s16)(floor_y - 16));
    p.layer = 1u;
    p.qSpeedGround = 0x0800; /* fast run into loop */
    sn_entities_init(&w, act);
    for (f = 0; f < 140; ++f) {
        sn_player_step(&p, &tctx, SN_IN_RIGHT, 0u, act->ring_x, act->ring_y, act->ring_count);
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, (sn_u8)f);
        if (start_x == 5470 && f < 85) {
            printf("  f=%3d pos=(%4d,%4d) L=%u m=%u air=%u rot=0x%02X vg=%d vx=%d vy=%d\n",
                   f, (int)(p.qWorldX>>8), (int)(p.qWorldY>>8), (unsigned)p.layer,
                   (unsigned)p.ground_mode, (unsigned)p.in_air, (unsigned)p.rotation,
                   (int)p.qSpeedGround, (int)p.qSpeedAirX, (int)p.qSpeedAirY);
        }
        if (p.ground_mode == 3u) saw_m3 = 1;
        if (p.ground_mode == 2u) saw_m2 = 1;
        if (p.ground_mode == 1u) saw_m1 = 1;
        if (p.dead_timer > 0u || (p.qWorldY >> 8) > floor_y + 160) {
            fell_pit = 1;
            break;
        }
    }
    printf("[%s] %s start=(%d,%d) -> end=(%d,%d) L=%u m3=%d m2=%d m1=%d fell=%d\n",
           fell_pit ? "FAIL" : "INFO", label, (int)start_x, floor_y,
           (int)(p.qWorldX >> 8), (int)(p.qWorldY >> 8), (unsigned)p.layer,
           saw_m3, saw_m2, saw_m1, fell_pit);
}

int main(void) {
    /* SBZ Act 1 loops / layer-toggle corridors */
    test_loop(SN_ACT_SBZ_1, "SBZ1_Loop1", 2060, 860);
    test_loop(SN_ACT_SBZ_1, "SBZ1_Loop2", 5180, 740);
    test_loop(SN_ACT_SBZ_1, "SBZ1_Loop3", 6100, 760);
    test_loop(SN_ACT_SBZ_1, "SBZ1_Loop4", 8600, 800);
    test_loop(SN_ACT_SBZ_1, "SBZ1_Loop5", 8790, 960);

    /* SBZ Act 2 loops / layer-toggle corridors */
    test_loop(SN_ACT_SBZ_2, "SBZ2_Loop1", 1150, 1620);
    test_loop(SN_ACT_SBZ_2, "SBZ2_Loop2", 1340, 860);
    test_loop(SN_ACT_SBZ_2, "SBZ2_Loop3", 2450, 260);
    test_loop(SN_ACT_SBZ_2, "SBZ2_Loop4", 2450, 660);
    test_loop(SN_ACT_SBZ_2, "SBZ2_Loop5", 2640, 920);
    test_loop(SN_ACT_SBZ_2, "SBZ2_Loop6", 3500, 380);
    test_loop(SN_ACT_SBZ_2, "SBZ2_Loop7", 5470, 1120);
    test_loop(SN_ACT_SBZ_2, "SBZ2_Loop8", 6670, 760);
    test_loop(SN_ACT_SBZ_2, "SBZ2_Loop9", 7000, 960);
    return 0;
}
