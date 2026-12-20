#include <stdio.h>
#include "src/core/sn_player.h"
#include "build/gen_assets/nghz_act1_coll.h"
#include "build/gen_assets/nghz_act1_gfx.h"

int main(void) {
    SnTerrainCtx tctx;
    SnPlayerState p;
    tctx.map = &g_nghz1_coll_map;
    sn_div12_caches_clear(&tctx);
    sn_player_init(&p, &tctx, 112, 430, 120);
    for (int f = 1; f <= 200; ++f) {
        sn_player_step(&p, &tctx, SN_IN_RIGHT, 0, g_nghz1_ring_spawn_x, g_nghz1_ring_spawn_y, NGHZ1_RING_SPAWN_COUNT, 120);
        if (f >= 55 && f <= 115 && (f % 5 == 0)) {
            printf("f=%3d x=%4d y=%3d spd=%5d airX=%5d airY=%5d rot=%3u air=%u rings=%u\n",
                   f, (int)(p.qWorldX>>8), (int)(p.qWorldY>>8), (int)p.qSpeedGround, (int)p.qSpeedAirX, (int)p.qSpeedAirY,
                   p.rotation, p.in_air, p.ring_count);
        }
    }
    return 0;
}
