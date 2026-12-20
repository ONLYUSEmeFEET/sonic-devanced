
#include <stdio.h>
#include "sn_terrain.h"
#include "nghz_act1_coll.h"
#include "nghz_act2_coll.h"
int main(void) {
    SnTerrainCtx ctx = { &g_nghz1_coll_map };
    int sp[][2] = {{6432,1184},{8352,1304},{10464,1112}};
    for (int i=0;i<3;i++) {
        int x=sp[i][0], y=sp[i][1];
        int d0 = sn_coll_probe_1tile(&ctx, y, x+16, 0, 1, SN_PROBE_HEIGHT_Y);
        int d1 = sn_coll_probe_1tile(&ctx, y, x+16, 1, 1, SN_PROBE_HEIGHT_Y);
        int w0 = sn_coll_probe_1tile(&ctx, y-12, x+6, 0, -1, SN_PROBE_HEIGHT_X);
        int w1 = sn_coll_probe_1tile(&ctx, y-12, x+6, 1, -1, SN_PROBE_HEIGHT_X);
        printf("SpringR (%d,%d): floor@x+16 L0=%d(y=%d) L1=%d(y=%d) | leftwall@x+6 L0=%d L1=%d\n", x,y,d0,y+d0,d1,y+d1,w0,w1);
    }
    int kk[][2] = {{7616,1040},{7888,1256},{8784,1248},{8936,1296},{9112,1320},{9784,1008},{9864,1296}};
    for (int i=0;i<7;i++) {
        int x=kk[i][0], y=kk[i][1];
        int d0 = sn_coll_probe_1tile(&ctx, y, x, 0, 1, SN_PROBE_HEIGHT_Y);
        int d1 = sn_coll_probe_1tile(&ctx, y, x, 1, 1, SN_PROBE_HEIGHT_Y);
        int d0m = sn_coll_probe_1tile(&ctx, y-16, x, 0, 1, SN_PROBE_HEIGHT_Y);
        int d1m = sn_coll_probe_1tile(&ctx, y-16, x, 1, 1, SN_PROBE_HEIGHT_Y);
        printf("KeroKero (%d,%d): @y L0=%d L1=%d | @y-16 L0=%d(y=%d) L1=%d(y=%d)\n", x,y,d0,d1,d0m,y-16+d0m,d1m,y-16+d1m);
    }
    return 0;
}
