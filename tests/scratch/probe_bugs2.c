#include <stdio.h>
#include "src/core/sn_act.h"
#include "src/core/sn_terrain.h"
#include "src/core/sn_player.h"
#include "src/core/sn_entities.h"
void sn_sfx_play(sn_u8 id) { (void)id; }

static void dump_patch(SnTerrainCtx *tctx, int x0, int x1, int y0, int y1) {
    printf("--- Patch x=%d..%d y=%d..%d ---\n", x0, x1, y0, y1);
    for (int x = x0; x <= x1; x += 8) {
        printf("x=%4d: ", x);
        for (int layer = 1; layer >= 0; layer--) {
            sn_u8 r = 0;
            int d = sn_coll_raycast_3tile_rot(tctx, y0, x, (sn_u32)layer, 1, &r, SN_PROBE_HEIGHT_Y);
            printf("L%d(d=%3d,r=0x%02X) ", layer, d, r);
        }
        printf("\n");
    }
}

int main(void) {
    SnTerrainCtx tctx;
    const SnActDesc *a1 = sn_act_get(SN_ACT_NGHZ_1);
    tctx.map = a1->coll_map;
    sn_div12_caches_clear(&tctx);

    /* Find where Gamigami idx=2 (2232, 416) floor actually is */
    printf("=== Floor below Gamigami idx=2 (2232, 416) ===\n");
    for (int y = 416; y <= 500; y += 8) {
        int d1 = sn_coll_raycast_3tile_rot(&tctx, y, 2232, 1, 1, NULL, SN_PROBE_HEIGHT_Y);
        int d0 = sn_coll_raycast_3tile_rot(&tctx, y, 2232, 0, 1, NULL, SN_PROBE_HEIGHT_Y);
        printf("  y=%d: d_l1=%d d_l0=%d\n", y, d1, d0);
    }

    /* Dump all NGHZ1 springs (IA 8) and nearby walls */
    printf("=== NGHZ1 Springs (IA 8) ===\n");
    for (int i = 0; i < a1->ia_count; i++) {
        if (a1->ia_type[i] == SN_IA_SPRING_UP) {
            printf("  idx=%3d SPRING_UP (%d,%d)\n", i, a1->ia_x[i], a1->ia_y[i]);
        }
    }

    /* Trace player running right around (2863,372) and (8054,1186) */
    printf("=== Trace (2780..2900) ===\n");
    dump_patch(&tctx, 2800, 2888, 380, 440);
    printf("=== Trace (8000..8080) ===\n");
    dump_patch(&tctx, 8000, 8080, 1180, 1220);

    /* Find ALL places in NGHZ1 where running right with speed 0..top_spd gets stuck on steep slopes */
    printf("=== Steep upward ramp transitions (0xE8..0xC0) in NGHZ1 ===\n");
    for (int x = 100; x < (int)a1->coll_map->px_width - 100; x += 24) {
        for (int y = 100; y < (int)a1->coll_map->px_height - 100; y += 32) {
            sn_u8 r = 0;
            int d = sn_coll_raycast_3tile_rot(&tctx, y, x, 1, 1, &r, SN_PROBE_HEIGHT_Y);
            if (d >= -8 && d <= 8 && r >= 0xC4 && r <= 0xE4) {
                /* check right 32px for vertical cliff or spring */
                sn_u8 r2 = 0;
                int d2 = sn_coll_raycast_3tile_rot(&tctx, y - 32, x + 24, 1, 1, &r2, SN_PROBE_HEIGHT_Y);
                if (d2 < 0) {
                    printf("  Steep ramp->wall at (%d,%d) r=0x%02X\n", x, y + d, r);
                    x += 96;
                    break;
                }
            }
        }
    }
    return 0;
}
