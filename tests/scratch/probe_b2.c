#include <stdio.h>
#include "sn_types.h"
#include "sn_act.h"
#include "sn_terrain.h"
#include "sn_player.h"
#include "sn_entities.h"
#include "sn_boss_z2.h"

void sn_sfx_play(sn_u8 id) { (void)id; }
void sn_bgm_play(sn_u8 id) { (void)id; }

int main(void) {
    const SnActDesc *act = sn_act_get(SN_ACT_SBZ_2);
    SnTerrainCtx tctx; SnPlayerState p; SnEntityWorld w; SnBossZ2 b2;
    int f;
    tctx.map = act->coll_map;
    p.control_swap = 0; p.emeralds_mask = 0;
    sn_player_init(&p, &tctx, 8704, 1424);
    sn_entities_init(&w, act);
    sn_boss_z2_init(&b2, act);
    for (f = 0; f < 180; f++) {
        sn_player_step(&p, &tctx, SN_IN_RIGHT, 0u, 0, 0, 0);
        sn_entities_begin_frame(&w);
        sn_boss_z2_step(&b2, &p, &w, act);
        sn_entities_mark_prio_end(&w);
        sn_entities_step(&w, &p, &tctx, SN_IN_RIGHT);
        if (f % 15 == 0 || f == 179) {
            printf("f=%3d px=%d py=%d qg=%d air=%d lock=%d b2_st=%d b2_xy=(%d,%d) cam=(%d,%d)\n",
                f, (int)(p.qWorldX >> 8), (int)(p.qWorldY >> 8), (int)p.qSpeedGround, p.in_air, p.cam_lock_active,
                b2.state, (int)(b2.qx >> 8), (int)(b2.qy >> 8), p.cam_x, p.cam_y);
        }
    }
    return 0;
}
