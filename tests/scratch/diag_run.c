#include <stdio.h>
#include "src/core/sn_terrain.h"
#include "src/core/sn_player.h"
#include "build/gen_assets/nghz_act1_coll.h"
#include "build/gen_assets/nghz_act1_gfx.h"

int main(void) {
    SnTerrainCtx tctx;
    SnPlayerState p;
    int f;
    tctx.map = &g_nghz1_coll_map;
    sn_div12_caches_clear(&tctx);
    sn_player_init(&p, &tctx, 112, 430, 120);
    for (f = 0; f <= 420; ++f) {
        sn_player_step(&p, &tctx, SN_IN_RIGHT, 0,
                       g_nghz1_ring_spawn_x, g_nghz1_ring_spawn_y,
                       NGHZ1_RING_SPAWN_COUNT, 120);
        if (f % 15 == 0) {
            printf("f=%3d x=%4d y=%4d air=%d spd=%5d rot=%3u rings=%u\n",
                   f, (int)(p.qWorldX >> 8), (int)(p.qWorldY >> 8),
                   p.in_air, p.qSpeedGround, p.rotation, p.ring_count);
        }
    }
    return 0;
}
