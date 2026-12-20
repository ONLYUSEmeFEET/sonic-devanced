#include <stdio.h>
#include "src/core/sn_act.h"
#include "src/core/sn_terrain.h"
#include "src/core/sn_player.h"
void sn_sfx_play(sn_u8 id) { (void)id; }

static void trace_spot(SnTerrainCtx *tctx, const char *label, int sx, int sy, sn_u8 layer) {
    SnPlayerState p;
    sn_player_init(&p, tctx, (sn_s16)sx, (sn_s16)sy);
    p.layer = layer;
    printf("=== %s start=(%d,%d) L%u ===\n", label, sx, sy, layer);
    for (int f = 0; f < 90; f++) {
        sn_player_step(&p, tctx, SN_IN_RIGHT, 0, NULL, NULL, 0);
        if (f % 5 == 0 || p.pushing || p.ground_mode != 0) {
            printf("  f=%2d pos=(%4d,%4d) rot=0x%02X gm=%u air=%u push=%u L%u vg=%4d vx=%4d vy=%4d\n",
                   f, (int)(p.qWorldX>>8), (int)(p.qWorldY>>8), p.rotation, p.ground_mode,
                   p.in_air, p.pushing, p.layer, p.qSpeedGround, p.qSpeedAirX, p.qSpeedAirY);
        }
    }
}

int main(void) {
    SnTerrainCtx tctx;
    const SnActDesc *a1 = sn_act_get(SN_ACT_NGHZ_1);
    tctx.map = a1->coll_map;
    sn_div12_caches_clear(&tctx);

    /* Inspect terrain around all 4 NGHZ1 up-springs */
    int spx[4] = {2704, 8048, 9296, 10392};
    int spy[4] = { 368, 1304, 1136,   848};
    for (int i = 0; i < 4; i++) {
        printf("--- Around Spring %d (%d,%d) ---\n", i, spx[i], spy[i]);
        for (int x = spx[i] - 120; x <= spx[i] + 120; x += 16) {
            /* scan down from spy-40 to spy+120 to find top surface on L1 and L0 */
            int fy1 = -1, fy0 = -1;
            sn_u8 r1 = 0, r0 = 0;
            for (int y = spy[i] - 40; y <= spy[i] + 120; y += 8) {
                if (fy1 < 0) {
                    int d = sn_coll_raycast_3tile_rot(&tctx, y, x, 1, 1, &r1, SN_PROBE_HEIGHT_Y);
                    if (d >= -8 && d < 16) fy1 = y + d;
                }
                if (fy0 < 0) {
                    int d = sn_coll_raycast_3tile_rot(&tctx, y, x, 0, 1, &r0, SN_PROBE_HEIGHT_Y);
                    if (d >= -8 && d < 16) fy0 = y + d;
                }
            }
            printf("  x=%5d: L1(y=%4d r=0x%02X) L0(y=%4d r=0x%02X)\n", x, fy1, r1, fy0, r0);
        }
    }

    /* Trace running right into Spring 0 (2704,368) area and Spring 3 (10392,848) area */
    trace_spot(&tctx, "Near Spring 0 (x=2704)", 2720, 350, 1);
    trace_spot(&tctx, "Left of Spring 3 (x=10250)", 10250, 910, 1);
    return 0;
}
