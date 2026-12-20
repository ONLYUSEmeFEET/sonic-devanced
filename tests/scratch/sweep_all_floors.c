#include <stdio.h>
#include <string.h>
#include "src/core/sn_act.h"
#include "src/core/sn_player.h"
#include "src/core/sn_entities.h"
#include "src/audio/sn_sfx.h"

void sn_sfx_init(void) {}
void sn_sfx_play(sn_u8 id) { (void)id; }
void sn_sfx_step(void) {}

int main(void) {
    int total_falls = 0;
    for (int a = 0; a < 2; ++a) {
        const SnActDesc *act = sn_act_get((sn_u8)a);
        SnTerrainCtx tctx;
        SnPlayerState p;
        SnEntityWorld w;
        int tested = 0, unexpected_falls = 0;
        tctx.map = act->coll_map;
        sn_div12_caches_clear(&tctx);
        for (int x = 96; x < (int)act->coll_map->px_width - 96; x += 64) {
            int top_y = -1;
            for (int y = 48; y < (int)act->coll_map->px_height - 48; y += 8) {
                sn_u8 r0 = 0, r1 = 0;
                sn_s32 h0 = sn_coll_height_y_rot(&tctx, y, x, 0u, &r0);
                sn_s32 h1 = sn_coll_height_y_rot(&tctx, y, x, 1u, &r1);
                if ((h0 != 0 && (r0 < 0x38u || r0 > 0xC8u)) ||
                    (h1 != 0 && (r1 < 0x38u || r1 > 0xC8u))) {
                    top_y = y;
                    break;
                }
            }
            if (top_y < 64) continue;
            for (int start_layer = 0; start_layer <= 1; ++start_layer) {
                int landed = 0;
                memset(&p, 0, sizeof(p));
                memset(&w, 0, sizeof(w));
                sn_player_init(&p, &tctx, (sn_s16)x, (sn_s16)(top_y - 36));
                sn_entities_init(&w, act);
                p.layer = (sn_u8)start_layer;
                p.in_air = 1u;
                p.qSpeedAirY = 0x0200;
                p.ring_count = 10u;
                tested++;
                for (int f = 0; f < 90; ++f) {
                    sn_player_step(&p, &tctx, 0u, 0u, 0, 0, 0);
                    if (!p.in_air) { landed = 1; break; }
                    if (p.dead_timer > 0u) break;
                }
                if (!landed && ((int)(p.qWorldY >> 8) > (int)act->coll_map->px_height - 32 || p.dead_timer > 0u)) {
                    unexpected_falls++;
                    total_falls++;
                    if (unexpected_falls <= 10) {
                        printf("  [FALL] Act %d x=%d top_y=%d start_layer=%d end_y=%d\n",
                               a + 1, x, top_y, start_layer, (int)(p.qWorldY >> 8));
                    }
                }
            }
        }
        printf("Act %d Full-Map Wrong-Layer Drop Sweep: %d drops tested, %d pit fall-throughs\n",
               a + 1, tested, unexpected_falls);
    }
    return total_falls ? 1 : 0;
}
