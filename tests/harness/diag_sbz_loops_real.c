#include <stdio.h>
#include "src/core/sn_act.h"
#include "src/core/sn_player.h"
#include "src/core/sn_entities.h"

static int trace_sbz_loop(sn_u8 act_idx, const char *label, sn_s16 sx, sn_s16 sy, sn_s16 init_spd, int verbose) {
    const SnActDesc *act = sn_act_get(act_idx);
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    int f, max_x = 0;
    int saw_m3 = 0, saw_m2 = 0, saw_m1 = 0;

    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);
    sn_player_init(&p, &tctx, sx, sy);
    p.qSpeedGround = init_spd;
    sn_entities_init(&w, act);

    for (f = 0; f < 300; ++f) {
        sn_player_step(&p, &tctx, SN_IN_RIGHT, 0u, act->ring_x, act->ring_y, act->ring_count);
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, (sn_u8)f);
        if ((p.qWorldX >> 8) > max_x) max_x = (int)(p.qWorldX >> 8);
        if (p.ground_mode == 3u) saw_m3 = 1;
        if (p.ground_mode == 2u) saw_m2 = 1;
        if (p.ground_mode == 1u) saw_m1 = 1;
        if (verbose && f >= 75 && f < 240) {
            printf("  f=%3d pos=(%4d,%4d) L=%u m=%u air=%u rot=0x%02X vg=%4d vx=%4d vy=%4d\n",
                   f, (int)(p.qWorldX>>8), (int)(p.qWorldY>>8), (unsigned)p.layer,
                   (unsigned)p.ground_mode, (unsigned)p.in_air, (unsigned)p.rotation,
                   (int)p.qSpeedGround, (int)p.qSpeedAirX, (int)p.qSpeedAirY);
        }
    }
    int end_x = (int)(p.qWorldX >> 8);
    int ok = (end_x > sx + 550 && saw_m2);
    printf("[%s] %s spd=0x%04X start=(%d,%d) -> end=(%d,%d) max_x=%d L=%u m3=%d m2=%d m1=%d\n",
           ok ? "PASS" : "STUCK", label, (unsigned)init_spd, (int)sx, (int)sy,
           end_x, (int)(p.qWorldY>>8), max_x, (unsigned)p.layer, saw_m3, saw_m2, saw_m1);
    return ok ? 0 : 1;
}

int main(void) {
    int fails = 0;
    fails += trace_sbz_loop(SN_ACT_SBZ_1, "SBZ1_Loop1_NormalRun", 1900, 880, 0x0480, 0);
    fails += trace_sbz_loop(SN_ACT_SBZ_1, "SBZ1_Loop1_Spindash",  1900, 880, 0x0680, 0);
    fails += trace_sbz_loop(SN_ACT_SBZ_1, "SBZ1_Loop3_NormalRun", 5950, 768, 0x0480, 1);
    fails += trace_sbz_loop(SN_ACT_SBZ_1, "SBZ1_Loop4_NormalRun", 8450, 768, 0x0480, 0);
    fails += trace_sbz_loop(SN_ACT_SBZ_2, "SBZ2_Loop3_NormalRun", 2320, 292, 0x0480, 0);
    fails += trace_sbz_loop(SN_ACT_SBZ_2, "SBZ2_Loop4_NormalRun", 2320, 628, 0x0480, 0);
    printf("\nLOOP SUMMARY: %d FAIL\n", fails);
    return fails ? 1 : 0;
}
