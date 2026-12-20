
#include <stdio.h>
#include "sn_terrain.h"
#include "nghz_act1_coll.h"
int main(void) {
    SnTerrainCtx ctx = { &g_nghz1_coll_map };
    for (int x = 3728; x <= 4256; x += 64) {
        int y = 728 + (x - 3728);
        int h0 = 0, h1 = 0, y0 = -1, y1 = -1;
        for (int dy = -48; dy <= 48; dy += 4) {
            if (y0 < 0 && sn_coll_height_y(&ctx, y + dy, x, 0) > 0) { y0 = y + dy; h0 = sn_coll_height_y(&ctx, y + dy, x, 0); }
            if (y1 < 0 && sn_coll_height_y(&ctx, y + dy, x, 1) > 0) { y1 = y + dy; h1 = sn_coll_height_y(&ctx, y + dy, x, 1); }
        }
        printf("x=%4d est_y=%4d | L0_y=%4d(h=%d) L1_y=%4d(h=%d)\n", x, y, y0, h0, y1, h1);
    }
    return 0;
}
