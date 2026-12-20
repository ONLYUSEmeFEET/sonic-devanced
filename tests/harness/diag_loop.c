#include <stdio.h>
#include "src/core/sn_terrain.h"
#include "src/core/sn_player.h"
#include "src/core/sn_entities.h"
#include "build/gen_assets/nghz_act1_coll.h"
#include "build/gen_assets/nghz_act1_gfx.h"

int main(void) {
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    int f;
    tctx.map = &g_nghz1_coll_map;
    sn_div12_caches_clear(&tctx);
    p.control_swap = 0u;
    p.emeralds_mask = 0u;
    sn_player_init(&p, &tctx, 112, 430);
    sn_entities_init(&w);
    for (f = 0; f < 1000; ++f) {
        sn_player_step(&p, &tctx, SN_IN_RIGHT, 0u, g_nghz1_ring_spawn_x, g_nghz1_ring_spawn_y, NGHZ1_RING_SPAWN_COUNT);
        sn_entities_step(&w, &p, &tctx, (sn_u8)f);
        if (f >= 660 && f <= 840 && (f % 4 == 0 || p.ground_mode != 0u)) {
            printf("f=%3d x=%4d y=%4d lyr=%u mode=%u rot=%3u spd=%5d air=%u hurt=%u rng=%u\n",
                   f, (int)(p.qWorldX >> 8), (int)(p.qWorldY >> 8),
                   p.layer, p.ground_mode, p.rotation, p.qSpeedGround, p.in_air, p.hurt_air, p.ring_count);
        }
    }
    return 0;
}
