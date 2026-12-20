#include <stdio.h>
#include "core/sn_types.h"
#include "core/sn_terrain.h"
#include "core/sn_player.h"
#include "core/sn_entities.h"
#include "core/sn_act.h"

void sn_sfx_play(sn_u8 id) { (void)id; }
void sn_bgm_play(sn_u8 id) { (void)id; }

/* Test dropping Sonic from y=40 down to bottom at every 64px across Act 1 & Act 2 on BOTH layers,
   AND test walking/jumping/springing from every 512px checkpoint across both acts! */
static void scan_act(sn_u8 act_id) {
    const SnActDesc *act = sn_act_get(act_id);
    const SnCollisionMap *m = act->coll_map;
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld es;
    tctx.map = m;
    sn_div12_caches_clear(&tctx);

    printf("=== ACT %u: Full-Stage Fall-Through Scan ===\n", act_id + 1);
    int fall_same = 0, fall_other = 0, fall_plat = 0;

    /* A. Drop test from high speed (vy = +7.5 px/f) onto every solid floor in the stage */
    for (int x = 64; x < (int)m->px_width - 64; x += 64) {
        for (int lyr = 0; lyr <= 1; lyr++) {
            /* Find highest solid tile on this layer at x */
            int surf_y = -1;
            for (int y = 48; y < (int)m->px_height - 48; y += 4) {
                if (sn_coll_height_y(&tctx, y, x, (sn_u32)lyr) != 0) {
                    surf_y = y;
                    break;
                }
            }
            if (surf_y < 80) continue;
            /* Drop Sonic from surf_y - 40 at terminal velocity vy = +0x0800 (+8 px/f) */
            p.control_swap = 0; p.emeralds_mask = 0;
            sn_player_init(&p, &tctx, (sn_s16)x, (sn_s16)(surf_y - 40));
            sn_entities_init(&es, act);
            p.layer = (sn_u8)lyr;
            p.in_air = 1u;
            p.qSpeedAirX = 0;
            p.qSpeedAirY = 0x0780;
            int landed = 0;
            for (int f = 0; f < 16; f++) {
                sn_entities_begin_frame(&es);
                sn_player_step(&p, &tctx, 0, 0, act->ring_x, act->ring_y, act->ring_count);
                sn_entities_step(&es, &p, &tctx, (sn_u8)f);
                if (!p.in_air) { landed = 1; break; }
            }
            if (!landed && SN_I(p.qWorldY) > surf_y + 24) {
                sn_u16 tid = sn_coll_get_tile(&tctx, x, surf_y, (sn_u32)lyr);
                sn_s32 hy = sn_coll_height_y(&tctx, surf_y, x, (sn_u32)lyr);
                if (fall_same < 15) {
                    printf("  [FAST-FALL TUNNEL] act=%u x=%5d lyr=%d surf_y=%4d end_y=%4d tid=%u hy=%d\n",
                        act_id+1, x, lyr, surf_y, SN_I(p.qWorldY), (unsigned)(tid & 0x3FFu), (int)hy);
                }
                fall_same++;
            }
        }
    }

    /* B. Segment walk-right + jump tests starting every 600 px on layer 1 (spawn layer) */
    for (int sx = 96; sx < (int)m->px_width - 300; sx += 600) {
        int sy = -1;
        for (int y = 64; y < (int)m->px_height - 64; y += 8) {
            if (sn_coll_height_y(&tctx, y, sx, 1u) != 0 || sn_coll_height_y(&tctx, y, sx, 0u) != 0) {
                sy = y - 20;
                break;
            }
        }
        if (sy < 32) continue;
        p.control_swap = 0; p.emeralds_mask = 0;
        sn_player_init(&p, &tctx, (sn_s16)sx, (sn_s16)sy);
        sn_entities_init(&es, act);
        for (int f = 0; f < 220; f++) {
            sn_entities_begin_frame(&es);
            sn_player_step(&p, &tctx, SN_IN_RIGHT, (f == 60 || f == 130) ? SN_IN_B : 0u,
                           act->ring_x, act->ring_y, act->ring_count);
            sn_entities_step(&es, &p, &tctx, (sn_u8)f);
            if (p.dead_timer == 1u) {
                sn_s16 cx = SN_I(p.qWorldX);
                sn_u8 ol = (sn_u8)(1u - p.layer);
                int has_other = 0;
                for (int ty = 100; ty < (int)m->px_height - 32; ty += 16) {
                    if (sn_coll_height_y(&tctx, ty, cx, ol) != 0) { has_other = ty; break; }
                }
                printf("  [PIT DEATH] act=%u seg_sx=%5d dead_x=%5d lyr=%u other_lyr_floor=%d\n",
                    act_id+1, sx, cx, p.layer, has_other);
                if (has_other) fall_other++;
                break;
            }
        }
    }
    printf("  SUMMARY ACT %u: fast_fall_tunnels=%d, wrong_layer_pit_deaths=%d\n",
        act_id+1, fall_same, fall_other);
}

int main(void) {
    scan_act(0);
    scan_act(1);
    return 0;
}
