
#include <stdio.h>
#include "sn_terrain.h"
#include "nghz_act1_coll.h"
#include "nghz_act2_coll.h"
static void sim_snap(const char *tag, const SnCollisionMap *m, int x, int y0) {
    SnTerrainCtx ctx = { m };
    int y = y0;
    printf("%s (%d,%d): ", tag, x, y0);
    for (int f = 0; f < 10; f++) {
        sn_s32 d = sn_coll_probe_1tile(&ctx, y, x, 1u, 1, SN_PROBE_HEIGHT_Y);
        if (d < -8 || d > 12) {
            sn_s32 d0 = sn_coll_probe_1tile(&ctx, y, x, 0u, 1, SN_PROBE_HEIGHT_Y);
            if (d0 >= -8 && d0 <= 12) d = d0;
        }
        if (d >= -8 && d <= 12) y += d;
        printf("%d(d=%d) ", y, (int)d);
    }
    printf("\n");
}
int main(void) {
    sim_snap("A1_K0", &g_nghz1_coll_map, 7616, 1040);
    sim_snap("A1_K1", &g_nghz1_coll_map, 7888, 1256);
    sim_snap("A1_K2", &g_nghz1_coll_map, 8784, 1248);
    sim_snap("A2_K0", &g_nghz2_coll_map, 3168, 776);
    sim_snap("A2_K1", &g_nghz2_coll_map, 7112, 752);
    return 0;
}
