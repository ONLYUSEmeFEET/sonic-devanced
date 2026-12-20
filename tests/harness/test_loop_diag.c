#include <stdio.h>
#include "core/sn_types.h"
#include "core/sn_terrain.h"
#include "core/sn_player.h"
#include "core/sn_entities.h"
#include "core/sn_act.h"

void sn_sfx_play(sn_u8 id) { (void)id; }
void sn_bgm_play(sn_u8 id) { (void)id; }

static void trace_range(const char *label, sn_u8 act_id, sn_s16 sx, sn_s16 sy, sn_s16 vg, int frames) {
    const SnActDesc *act = sn_act_get(act_id);
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld es;
    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);
    sn_player_init(&p, &tctx, sx, sy);
    sn_entities_init(&es, act);
    p.qSpeedGround = vg;
    p.qSpeedAirX = vg;
    p.in_air = 0;
    printf("=== %s ===\n", label);
    for (int f = 0; f < frames; f++) {
        sn_player_step(&p, &tctx, SN_IN_RIGHT, 0, act->ring_x, act->ring_y, act->ring_count);
        sn_entities_step(&es, &p, &tctx, (sn_u8)f);
        if (f % 3 == 0 || p.ground_mode != 0 || p.in_air) {
            printf("f=%3d pos=(%5d,%4d) vg=%5d vx=%5d vy=%5d rot=0x%02X m=%u l=%u air=%u\n",
                f, SN_I(p.qWorldX), SN_I(p.qWorldY),
                p.qSpeedGround, p.qSpeedAirX, p.qSpeedAirY,
                p.rotation, p.ground_mode, p.layer, p.in_air);
        }
    }
}

int main(void) {
    /* What happens if player enters Act 1 Loop 1 starting from standstill at x=2780 (typical player)? */
    trace_range("ACT1 Loop1 from standstill (2780,380)", 0, 2780, 380, 0, 120);
    /* What happens at Act 1 x=2400..2700 (the first curve/quarterpipe)? */
    trace_range("ACT1 x=2350..2750 (2350,430)", 0, 2350, 430, 0x0480, 120);
    return 0;
}
