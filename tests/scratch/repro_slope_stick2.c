#include <stdio.h>
#include "src/core/sn_act.h"
#include "src/core/sn_terrain.h"
#include "src/core/sn_player.h"
void sn_sfx_play(sn_u8 id) { (void)id; }

int main(void) {
    SnTerrainCtx tctx;
    int acts[3] = { SN_ACT_NGHZ_1, SN_ACT_NGHZ_2, SN_ACT_CPZ_1 };
    const char *names[3] = { "NGHZ1", "NGHZ2", "CPZ1" };

    /* First check NGHZ2 Gamigami idx=12 and idx=14 floor distances */
    const SnActDesc *a2 = sn_act_get(SN_ACT_NGHZ_2);
    tctx.map = a2->coll_map;
    sn_div12_caches_clear(&tctx);
    printf("=== NGHZ2 Gamigami floor distances ===\n");
    for (int i = 0; i < a2->enemy_count; i++) {
        if (a2->enemy_type[i] == 2) {
            int ex = a2->enemy_x[i], ey = a2->enemy_y[i];
            int d1 = sn_coll_raycast_3tile_rot(&tctx, ey, ex, 1, 1, NULL, SN_PROBE_HEIGHT_Y);
            int d0 = sn_coll_raycast_3tile_rot(&tctx, ey, ex, 0, 1, NULL, SN_PROBE_HEIGHT_Y);
            int real_y = ey;
            for (int y = ey; y < ey + 80; y += 8) {
                int dd = sn_coll_raycast_3tile_rot(&tctx, y, ex, 1, 1, NULL, SN_PROBE_HEIGHT_Y);
                if (dd >= -8 && dd < 16) { real_y = y + dd; break; }
            }
            printf("  NGHZ2 Gamigami idx=%d pos=(%d,%d) d_l1=%d d_l0=%d real_floor_y=%d (gap=%d px)\n",
                   i, ex, ey, d1, d0, real_y, real_y - ey);
        }
    }

    /* Now scan steep curves (rot 0xC0..0xE4) across NGHZ1, NGHZ2, CPZ1 and test Sonic walking/landing on them */
    for (int ai = 0; ai < 3; ai++) {
        const SnActDesc *act = sn_act_get((sn_u8)acts[ai]);
        tctx.map = act->coll_map;
        sn_div12_caches_clear(&tctx);
        int bal_repro = 0, stuck_repro = 0;
        for (int x = 100; x < (int)act->coll_map->px_width - 100; x += 24) {
            for (int y = 64; y < (int)act->coll_map->px_height - 64; y += 24) {
                sn_u8 r = 0;
                int d = sn_coll_raycast_3tile_rot(&tctx, y, x, 1, 1, &r, SN_PROBE_HEIGHT_Y_ROT);
                if (d >= -4 && d <= 4 && r >= 0xC0 && r <= 0xE8) {
                    /* Test 1: drop Sonic onto this steep curve with small speed */
                    SnPlayerState p;
                    sn_player_init(&p, &tctx, (sn_s16)x, (sn_s16)(y + d - 20));
                    p.in_air = 1; p.qSpeedAirY = 0x0100; p.qSpeedAirX = 0x0080;
                    for (int f = 0; f < 40; f++) {
                        sn_player_step(&p, &tctx, SN_IN_RIGHT, 0, NULL, NULL, 0);
                    }
                    if (p.balancing || p.pushing || (p.in_air == 0 && p.rotation == 0 && (p.qWorldX>>8) == x)) {
                        if (bal_repro < 4) {
                            printf("  [%s] STUCK/BAL on steep tile (%d,%d) tile_rot=0x%02X -> pos=(%d,%d) p.rot=0x%02X gm=%u bal=%u push=%u vg=%d\n",
                                   names[ai], x, y+d, r, (int)(p.qWorldX>>8), (int)(p.qWorldY>>8),
                                   p.rotation, p.ground_mode, p.balancing, p.pushing, p.qSpeedGround);
                        }
                        bal_repro++;
                    }
                    /* Test 2: stand still on gentle/steep curve and hold RIGHT */
                    sn_player_init(&p, &tctx, (sn_s16)(x - 24), (sn_s16)(y + d - 14));
                    int sx0 = p.qWorldX >> 8;
                    for (int f = 0; f < 60; f++) {
                        sn_player_step(&p, &tctx, SN_IN_RIGHT, 0, NULL, NULL, 0);
                    }
                    if ((p.qWorldX >> 8) < sx0 + 20 && !p.in_air) {
                        if (stuck_repro < 4) {
                            printf("  [%s] CLIMB-STUCK starting (%d,%d) -> end=(%d,%d) p.rot=0x%02X gm=%u bal=%u push=%u vg=%d\n",
                                   names[ai], sx0, (int)(p.qWorldY>>8), (int)(p.qWorldX>>8), (int)(p.qWorldY>>8),
                                   p.rotation, p.ground_mode, p.balancing, p.pushing, p.qSpeedGround);
                        }
                        stuck_repro++;
                    }
                    x += 96;
                    break;
                }
            }
        }
        printf("[%s] Summary: steep_drop_stuck=%d, climb_stuck=%d\n", names[ai], bal_repro, stuck_repro);
    }
    return 0;
}
