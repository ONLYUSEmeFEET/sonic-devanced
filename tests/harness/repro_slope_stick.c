#include <stdio.h>
#include "src/core/sn_act.h"
#include "src/core/sn_terrain.h"
#include "src/core/sn_player.h"
void sn_sfx_play(sn_u8 id) { (void)id; }

/* Reproduce Screenshot 1 (0:52): landing or running onto a steep curved slope (0xC0..0xDF)
 * and verify why Sonic got stuck standing upright & pushing midway up the steep grass curve! */
int main(void) {
    SnTerrainCtx tctx;
    const SnActDesc *a1 = sn_act_get(SN_ACT_NGHZ_1);
    tctx.map = a1->coll_map;
    sn_div12_caches_clear(&tctx);

    /* Find every tile in NGHZ1 with rot in 0xC0..0xDF (steep right-facing upward curve) */
    int found = 0;
    for (int x = 100; x < (int)a1->coll_map->px_width - 100; x += 16) {
        for (int y = 64; y < (int)a1->coll_map->px_height - 64; y += 16) {
            sn_u8 r = 0;
            int d = sn_coll_raycast_3tile_rot(&tctx, y, x, 1, 1, &r, SN_PROBE_HEIGHT_Y_ROT);
            if (d >= -4 && d <= 4 && r >= 0xC2 && r <= 0xDF && !(r & 1)) {
                /* Drop Sonic from 8px above onto this steep curve and hold RIGHT */
                SnPlayerState p;
                sn_player_init(&p, &tctx, (sn_s16)x, (sn_s16)(y + d - 22));
                p.in_air = 1; p.qSpeedAirY = 0x0100; p.qSpeedAirX = 0x0100;
                int pushed = 0;
                for (int f = 0; f < 30; f++) {
                    sn_player_step(&p, &tctx, SN_IN_RIGHT, 0, NULL, NULL, 0);
                    if (p.pushing) pushed++;
                }
                if (pushed >= 3) {
                    printf("REPRO STUCK PUSH on steep curve (%d,%d) tile_rot=0x%02X -> end=(%d,%d) p.rot=0x%02X gm=%u push_frames=%d\n",
                           x, y + d, r, (int)(p.qWorldX>>8), (int)(p.qWorldY>>8), p.rotation, p.ground_mode, pushed);
                    found++;
                    if (found >= 8) return 0;
                }
                x += 64;
                break;
            }
        }
    }
    printf("Total repros found: %d\n", found);
    return 0;
}

