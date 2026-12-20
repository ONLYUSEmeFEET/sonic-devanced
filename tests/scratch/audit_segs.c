#include <stdio.h>
#include "core/sn_types.h"
#include "core/sn_terrain.h"
#include "core/sn_player.h"
#include "core/sn_entities.h"
#include "core/sn_act.h"

void sn_sfx_play(sn_u8 id) { (void)id; }
void sn_bgm_play(sn_u8 id) { (void)id; }

static void dump_segments(sn_u8 act_id) {
    const SnActDesc *act = sn_act_get(act_id);
    const SnCollisionMap *m = act->coll_map;
    SnTerrainCtx tctx; SnPlayerState p; SnEntityWorld es;
    tctx.map = m; sn_div12_caches_clear(&tctx);
    printf("=== ACT %u Segment Walk (starting on layer 1 vs layer 0) ===\n", act_id+1);
    for (int sx = 96; sx < (int)m->px_width - 300; sx += 500) {
        int y0 = -1, y1 = -1;
        for (int y = 64; y < (int)m->px_height - 48; y += 8) {
            if (y0 < 0 && sn_coll_height_y(&tctx, y, sx, 0u) != 0) y0 = y;
            if (y1 < 0 && sn_coll_height_y(&tctx, y, sx, 1u) != 0) y1 = y;
        }
        printf("  sx=%5d: front_y=%4d back_y=%4d", sx, y0, y1);
        /* Drop from highest floor - 24 on layer 1 */
        int top = (y0 > 0 && (y1 < 0 || y0 < y1)) ? y0 : y1;
        if (top > 0) {
            p.control_swap = 0; p.emeralds_mask = 0;
            sn_player_init(&p, &tctx, (sn_s16)sx, (sn_s16)(top - 24));
            sn_entities_init(&es, act);
            int fell_past = 0;
            for (int f = 0; f < 140; f++) {
                sn_entities_begin_frame(&es);
                sn_player_step(&p, &tctx, SN_IN_RIGHT, 0, act->ring_x, act->ring_y, act->ring_count);
                sn_entities_step(&es, &p, &tctx, (sn_u8)f);
                if (p.dead_timer == 1u) { fell_past = 1; break; }
            }
            printf(" -> run_l1 end=(%5d,%4d) lyr=%u dead=%d", SN_I(p.qWorldX), SN_I(p.qWorldY), p.layer, fell_past);
        }
        printf("\n");
    }
}

int main(void) {
    dump_segments(0);
    dump_segments(1);
    return 0;
}
