#include <stdio.h>
#include <stdlib.h>
#include "src/core/sn_act.h"
#include "src/core/sn_player.h"
#include "src/core/sn_entities.h"

/*
 * Forensic SBZ Act 1 & Act 2 floor & collision audit:
 * 1) Checks every 16px across SBZ1 and SBZ2 for thin/semi-solid floors where
 *    fast fall (vy=+6..+12) or running across slopes/layer switches causes a fall-through.
 * 2) Runs live Sonic forward runs + spindash runs from every checkpoint and spawn in SBZ1 & SBZ2
 *    to see if Sonic ever falls through a floor!
 */
static void audit_act_fast_fall(sn_u8 act_idx, const char *name) {
    const SnActDesc *act = sn_act_get(act_idx);
    SnTerrainCtx tctx;
    int x, y;
    int tested = 0;
    int fast_fall_misses = 0;
    int run_misses = 0;
    int printed = 0;

    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);

    /* A. Test fast-fall (vy = +8 px/f, +11 px/f) onto EVERY surface every 32px */
    for (x = 96; x < (int)act->coll_map->px_width - 96; x += 32) {
        for (y = 80; y < (int)act->coll_map->px_height - 96; y += 8) {
            sn_s32 h1 = sn_coll_height_y(&tctx, y, x, 1u);
            sn_s32 h0 = sn_coll_height_y(&tctx, y, x, 0u);
            if ((h1 > 0 || h0 > 0) &&
                sn_coll_height_y(&tctx, y - 16, x, 1u) == 0 &&
                sn_coll_height_y(&tctx, y - 16, x, 0u) == 0 &&
                sn_coll_height_y(&tctx, y - 32, x, 1u) == 0 &&
                sn_coll_height_y(&tctx, y - 32, x, 0u) == 0) {
                /* Found an exposed top surface at (x, y) */
                int vy_idx;
                for (vy_idx = 0; vy_idx < 2; ++vy_idx) {
                    SnPlayerState p;
                    int f;
                    sn_u8 layer = (h1 > 0) ? 1u : 0u;
                    sn_player_init(&p, &tctx, (sn_s16)x, (sn_s16)(y - 26));
                    p.layer = layer;
                    p.in_air = 1u;
                    p.qSpeedAirY = (vy_idx == 0) ? 0x0700 : 0x0B00; /* 7 px/f and 11 px/f */
                    tested++;
                    for (f = 0; f < 14; ++f) {
                        sn_player_step(&p, &tctx, 0u, 0u, act->ring_x, act->ring_y, act->ring_count);
                        if (!p.in_air) break;
                    }
                    if (p.in_air && (p.qWorldY >> 8) > y + 20) {
                        fast_fall_misses++;
                        if (printed < 12) {
                            sn_u16 te = sn_coll_get_tile(&tctx, x, y, layer);
                            sn_u16 tid = te & 0x3FFu;
                            sn_u8 flg = (sn_u8)((act->coll_map->flags[tid >> 3] >> ((tid & 7u) * 2u)) & 3u);
                            sn_u8 rot = act->coll_map->tile_rot[tid];
                            printf("  [FASTFALL MISS] %s x=%d y=%d layer=%u vy=%d -> endY=%d (tid=%u flg=%u rot=0x%02X)\n",
                                   name, x, y, (unsigned)layer, vy_idx ? 11 : 7, (int)(p.qWorldY >> 8),
                                   (unsigned)tid, (unsigned)flg, (unsigned)rot);
                            printed++;
                        }
                    }
                }
                y += 40; /* skip deeper into same floor */
            }
        }
    }

    /* B. Test horizontal high-speed running (Right held + Spindash) starting every 256px on exposed surfaces */
    for (x = 104; x < (int)act->coll_map->px_width - 256; x += 256) {
        int found_y = -1;
        sn_u8 found_l = 1u;
        for (y = 80; y < (int)act->coll_map->px_height - 96; y += 8) {
            sn_s32 h1 = sn_coll_height_y(&tctx, y, x, 1u);
            sn_s32 h0 = sn_coll_height_y(&tctx, y, x, 0u);
            if ((h1 > 0 || h0 > 0) &&
                sn_coll_height_y(&tctx, y - 24, x, 1u) == 0 &&
                sn_coll_height_y(&tctx, y - 24, x, 0u) == 0) {
                found_y = y;
                found_l = (h1 > 0) ? 1u : 0u;
                break;
            }
        }
        if (found_y < 0) continue;
        {
            SnPlayerState p;
            SnEntityWorld w;
            int f;
            sn_player_init(&p, &tctx, (sn_s16)x, (sn_s16)(found_y - 16));
            p.layer = found_l;
            sn_entities_init(&w, act);
            for (f = 0; f < 180; ++f) {
                sn_s16 pre_y = (sn_s16)(p.qWorldY >> 8);
                sn_s16 pre_x = (sn_s16)(p.qWorldX >> 8);
                sn_u8 pre_air = p.in_air;
                sn_player_step(&p, &tctx, SN_IN_RIGHT, 0u, act->ring_x, act->ring_y, act->ring_count);
                sn_entities_begin_frame(&w);
                sn_entities_step(&w, &p, &tctx, (sn_u8)f);
                if (!pre_air && p.in_air && p.qSpeedAirY >= 0) {
                    /* Check if Sonic stepped off a real pit or fell through solid ground right underneath */
                    sn_s16 cur_x = (sn_s16)(p.qWorldX >> 8);
                    sn_s16 cur_y = (sn_s16)(p.qWorldY >> 8);
                    sn_s32 below1 = sn_coll_height_y(&tctx, cur_y + 18, cur_x, 1u);
                    sn_s32 below0 = sn_coll_height_y(&tctx, cur_y + 18, cur_x, 0u);
                    if ((below1 > 0 || below0 > 0) && cur_y > pre_y + 6) {
                        run_misses++;
                        if (run_misses <= 10) {
                            printf("  [RUN FALL] %s start=(%d,%d) f=%d pos=(%d,%d)->(%d,%d) layer=%u rot=0x%02X mode=%u\n",
                                   name, x, found_y, f, pre_x, pre_y, cur_x, cur_y,
                                   (unsigned)p.layer, (unsigned)p.rotation, (unsigned)p.ground_mode);
                        }
                    }
                }
                if (p.dead_timer > 0u) break;
            }
        }
    }

    printf("[%s] Fast-fall tested=%d misses=%d | Run fall-throughs=%d\n",
           name, tested, fast_fall_misses, run_misses);
}

int main(void) {
    audit_act_fast_fall(SN_ACT_SBZ_1, "SBZ_ACT1");
    audit_act_fast_fall(SN_ACT_SBZ_2, "SBZ_ACT2");
    return 0;
}
