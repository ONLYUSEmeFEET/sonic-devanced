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
    printf("Frame   0 (spawn): x=%d y=%d rot=%u in_air=%u cam=(%d,%d) anchor=%d rings=%u\n",
           (int)(p.qWorldX>>8), (int)(p.qWorldY>>8), p.rotation, p.in_air, p.cam_x, p.cam_y, p.cam_anchor_x, p.ring_count);

    int fell = 0;
    for (int f = 1; f <= 480; ++f) {
        sn_u8 held = 0, press = 0;
        if (f <= 240) {
            held = SN_IN_RIGHT;
            if (f == 90 || f == 170) press = SN_IN_JUMP;
            if ((f >= 90 && f < 110) || (f >= 170 && f < 190)) held |= SN_IN_JUMP;
        } else if (f <= 360) {
            held = SN_IN_LEFT;
        } else if (f == 390) {
            held = SN_IN_DOWN; press = SN_IN_JUMP;
        } else if (f > 390 && f < 410) {
            held = SN_IN_DOWN;
            if (f == 400) press = SN_IN_JUMP;
        } else if (f >= 410) {
            held = SN_IN_RIGHT;
        }
        sn_player_step(&p, &tctx, held, press, g_nghz1_ring_spawn_x, g_nghz1_ring_spawn_y, NGHZ1_RING_SPAWN_COUNT, 120);
        if ((p.qWorldY >> 8) > 1200) fell++;
        if (f == 120 || f == 240 || f == 360 || f == 420 || f == 480) {
            printf("Frame %3d: x=%4d y=%3d spd=%5d rot=%3u air=%u roll=%u frm=%2u cam=(%4d,%3d) anchor=%3d rings=%u\n",
                   f, (int)(p.qWorldX>>8), (int)(p.qWorldY>>8), (int)p.qSpeedGround, p.rotation,
                   p.in_air, p.rolling, p.anim_frame, p.cam_x, p.cam_y, p.cam_anchor_x, p.ring_count);
        }
    }
    if (fell > 0 || p.ring_count == 0 || (p.qWorldX >> 8) < 400) {
        fprintf(stderr, "FAIL: fell=%d rings=%u x=%d\n", fell, p.ring_count, (int)(p.qWorldX>>8));
        return 1;
    }
    printf("P3 SIM STEADY-STATE CHECK: PASS (rings=%u, fell=%d)\n", p.ring_count, fell);
    return 0;
}
