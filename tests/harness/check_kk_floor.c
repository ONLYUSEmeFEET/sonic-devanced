
#include <stdio.h>
#include "sn_terrain.h"
#include "nghz_act1_coll.h"
int main(void) {
    SnTerrainCtx ctx = { &g_nghz1_coll_map };
    int kk[][2] = {{7616,1040},{7888,1256},{8784,1248},{8936,1296}};
    for (int i=0;i<4;i++) {
        int x=kk[i][0], y0=kk[i][1];
        printf("KeroKero (%d,%d):\n", x, y0);
        for (int dy = -24; dy <= 32; dy += 8) {
            int y = y0 + dy;
            int h0 = sn_coll_height_y(&ctx, y, x, 0);
            int h1 = sn_coll_height_y(&ctx, y, x, 1);
            int r0 = sn_coll_raycast_3tile_rot(&ctx, y, x, 0, 1, (sn_u8*)0, SN_PROBE_HEIGHT_Y);
            int r1 = sn_coll_raycast_3tile_rot(&ctx, y, x, 1, 1, (sn_u8*)0, SN_PROBE_HEIGHT_Y);
            printf("  y=%4d (dy=%+3d): h0=%+2d h1=%+2d | ray3 L0=%+3d L1=%+3d\n", y, dy, h0, h1, r0, r1);
        }
    }
    return 0;
}

