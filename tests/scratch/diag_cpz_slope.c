#include <stdio.h>
#include "src/core/sn_act.h"
#include "src/core/sn_terrain.h"
#include "src/core/sn_player.h"
void sn_sfx_play(sn_u8 id) { (void)id; }
int main(void) {
    SnTerrainCtx tctx;
    SnPlayerState p;
    const SnActDesc *cpz1 = sn_act_get(SN_ACT_CPZ_1);
    tctx.map = cpz1->coll_map;
    sn_div12_caches_clear(&tctx);
    sn_player_init(&p, &tctx, 1348, 465);
    for (int f = 0; f < 120; f++) {
        sn_player_step(&p, &tctx, SN_IN_RIGHT, 0, NULL, NULL, 0);
        if (f % 10 == 0 || f > 105) printf("f=%3d pos=(%d,%d) rot=0x%02X gm=%u vg=%d air=%u push=%u\n",
            f, (int)(p.qWorldX>>8), (int)(p.qWorldY>>8), p.rotation, p.ground_mode, p.qSpeedGround, p.in_air, p.pushing);
    }
    return 0;
}
