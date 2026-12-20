#include <stdio.h>
#include "core/sn_types.h"
#include "core/sn_terrain.h"
#include "core/sn_player.h"
#include "core/sn_entities.h"
#include "core/sn_act.h"
void sn_sfx_play(sn_u8 id) { (void)id; }
void sn_bgm_play(sn_u8 id) { (void)id; }
int main(void) {
    const SnActDesc *act = sn_act_get(1);
    SnTerrainCtx tctx; SnPlayerState p; SnEntityWorld es;
    tctx.map = act->coll_map; sn_div12_caches_clear(&tctx);
    p.control_swap = 0; p.emeralds_mask = 0;
    sn_player_init(&p, &tctx, act->spawn_x, act->spawn_y);
    sn_entities_init(&es, act);
    for (int f = 0; f <= 420; f++) {
        sn_entities_begin_frame(&es);
        sn_player_step(&p, &tctx, SN_IN_RIGHT, 0, act->ring_x, act->ring_y, act->ring_count);
        sn_entities_step(&es, &p, &tctx, (sn_u8)f);
        int active_en = 0;
        for (int i = 0; i < SN_MAX_ACTIVE_ENEMIES; i++) if (es.enemies[i].active) active_en++;
        if (f % 30 == 0 || active_en > 0) {
            if (f % 15 == 0) {
                printf("f=%3d (0:%02d) pos=(%4d,%3d) cam=(%4d,%3d) rings=%u en=%d draws=%u",
                    f, f/60, SN_I(p.qWorldX), SN_I(p.qWorldY), p.cam_x, p.cam_y, p.ring_count, active_en, es.draw_count);
                for (int i = 0; i < SN_MAX_ACTIVE_ENEMIES; i++) {
                    if (es.enemies[i].active) {
                        printf(" [E%d t=%u (%d,%d) scr=(%d,%d)]", i, es.enemies[i].type, es.enemies[i].x, es.enemies[i].y,
                            es.enemies[i].x - p.cam_x, es.enemies[i].y - p.cam_y);
                    }
                }
                printf("\n");
            }
        }
    }
    return 0;
}
