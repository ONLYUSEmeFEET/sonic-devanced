#include <stdio.h>
#include "src/core/sn_act.h"
#include "src/core/sn_terrain.h"
#include "src/core/sn_player.h"
#include "src/core/sn_entities.h"

void sn_sfx_play(sn_u8 id) { (void)id; }
int main(void) {
    SnTerrainCtx tctx;
    const SnActDesc *a1 = sn_act_get(SN_ACT_NGHZ_1);
    tctx.map = a1->coll_map;
    sn_div12_caches_clear(&tctx);

    printf("=== NGHZ1 Gamigami floor distances ===\n");
    for (int i = 0; i < a1->enemy_count; i++) {
        if (a1->enemy_type[i] == 2) {
            int ex = a1->enemy_x[i], ey = a1->enemy_y[i];
            int minx = ex + a1->enemy_d0[i] * 8;
            int maxx = minx + a1->enemy_d2[i] * 8;
            int d1 = sn_coll_raycast_3tile_rot(&tctx, ey, ex, 1, 1, NULL, SN_PROBE_HEIGHT_Y);
            int d0 = sn_coll_raycast_3tile_rot(&tctx, ey, ex, 0, 1, NULL, SN_PROBE_HEIGHT_Y);
            printf("  idx=%2d pos=(%d,%d) range=[%d..%d] d_l1=%d d_l0=%d\n", i, ex, ey, minx, maxx, d1, d0);
            for (int x = minx; x <= maxx; x += 16) {
                int rd1 = sn_coll_raycast_3tile_rot(&tctx, ey, x, 1, 1, NULL, SN_PROBE_HEIGHT_Y);
                int rd0 = sn_coll_raycast_3tile_rot(&tctx, ey, x, 0, 1, NULL, SN_PROBE_HEIGHT_Y);
                if (rd1 >= 24 || rd0 >= 24) {
                    printf("    x=%d: d_l1=%d d_l0=%d\n", x, rd1, rd0);
                }
            }
        }
    }

    printf("=== NGHZ1 Steep Slope Stress Probe ===\n");
    for (int start_x = 120; start_x < (int)a1->coll_map->px_width - 200; start_x += 240) {
        SnPlayerState p;
        sn_player_init(&p, &tctx, (sn_s16)start_x, 300);
        int found = 0;
        for (int y = 80; y < (int)a1->coll_map->px_height - 64; y += 24) {
            sn_u8 r = 0;
            int d = sn_coll_raycast_3tile_rot(&tctx, y, start_x, 1, 1, &r, SN_PROBE_HEIGHT_Y);
            if (d >= -8 && d <= 16 && (r <= 0x20 || r >= 0xE0)) {
                p.qWorldX = SN_Q(start_x);
                p.qWorldY = SN_Q(y + d - 14);
                p.in_air = 0; p.ground_mode = 0; p.rotation = r;
                found = 1;
                break;
            }
        }
        if (!found) continue;
        int stuck_frames = 0;
        int prev_x = p.qWorldX >> 8;
        for (int f = 0; f < 220; f++) {
            sn_player_step(&p, &tctx, SN_IN_RIGHT, 0, NULL, NULL, 0);
            int cur_x = p.qWorldX >> 8;
            if (p.pushing) {
                stuck_frames++;
                if (stuck_frames == 4) {
                    printf("  STUCK PUSH at (%d,%d) rot=0x%02X gm=%u in_air=%u layer=%u vg=%d\n",
                           cur_x, (int)(p.qWorldY >> 8), p.rotation, p.ground_mode, p.in_air, p.layer, p.qSpeedGround);
                }
            } else if (cur_x == prev_x && !p.in_air && f > 20) {
                stuck_frames++;
                if (stuck_frames == 8) {
                    printf("  STUCK ZERO-X at (%d,%d) rot=0x%02X gm=%u push=%u layer=%u vg=%d\n",
                           cur_x, (int)(p.qWorldY >> 8), p.rotation, p.ground_mode, p.pushing, p.layer, p.qSpeedGround);
                }
            } else {
                stuck_frames = 0;
            }
            prev_x = cur_x;
        }
    }
    return 0;
}

