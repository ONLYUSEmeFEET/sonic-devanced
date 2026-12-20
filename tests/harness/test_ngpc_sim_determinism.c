#include <stdio.h>
#include "sn_types.h"
#include "sn_act.h"
#include "sn_terrain.h"
#include "sn_player.h"
#include "sn_entities.h"
#include "sn_boss_z1.h"
#include "sn_boss_z2.h"
#include "sn_boss_z3.h"
#include "sn_boss_z4.h"

/*
 * Portable NGPC core determinism & steady-state verification across Zones 1-3:
 * Runs two independent 600-frame scripted runs per zone, hashing player + camera +
 * ring/score state on every frame and asserting 0 divergence and steady-state progress.
 */

static sn_u32 fnv_u32(sn_u32 h, sn_u32 v) {
    h ^= (v & 0xFFu);         h *= 16777619u;
    h ^= ((v >> 8) & 0xFFu);  h *= 16777619u;
    h ^= ((v >> 16) & 0xFFu); h *= 16777619u;
    h ^= ((v >> 24) & 0xFFu); h *= 16777619u;
    return h;
}

static sn_u32 run_act_script(sn_u8 act_id, sn_s16 *out_x120, sn_s16 *out_x600) {
    const SnActDesc *act = sn_act_get(act_id);
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    SnBossZ1 b1;
    SnBossZ2 b2;
    SnBossZ3 b3;
    SnBossZ4 b4;
    sn_u32 h = 2166136261u;
    sn_u16 f;

    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);
    sn_player_init(&p, &tctx, act->spawn_x, act->spawn_y);
    p.water_level = act->water_level;
    sn_entities_init(&w, act);
    sn_boss_z1_init(&b1, act);
    sn_boss_z2_init(&b2, act);
    sn_boss_z3_init(&b3, act);
    sn_boss_z4_init(&b4, act);

    for (f = 0u; f < 600u; ++f) {
        sn_u8 held = 0x08u; /* PAD_RIGHT */
        sn_u8 pressed = 0u;
        if (f == 90u || f == 240u || f == 420u) {
            held |= 0x20u;    /* PAD_B jump */
            pressed |= 0x20u;
        }
        sn_player_step(&p, &tctx, held, pressed, act->ring_x, act->ring_y, act->ring_count);
        sn_entities_begin_frame(&w);
        if (act->zone_id == SN_ZONE_IMZ)      sn_boss_z4_step(&b4, &p, &w, act);
        else if (act->zone_id == SN_ZONE_CPZ) sn_boss_z3_step(&b3, &p, &w, act);
        else if (act->zone_id == SN_ZONE_SBZ) sn_boss_z2_step(&b2, &p, &w, act);
        else                                  sn_boss_z1_step(&b1, &p, &w, act);
        sn_entities_mark_prio_end(&w);
        sn_entities_step(&w, &p, &tctx, (sn_u8)(f & 0xFFu));

        h = fnv_u32(h, (sn_u32)p.qWorldX);
        h = fnv_u32(h, (sn_u32)p.qWorldY);
        h = fnv_u32(h, (sn_u32)((sn_u16)p.qSpeedAirX | ((sn_u32)(sn_u16)p.qSpeedAirY << 16)));
        h = fnv_u32(h, (sn_u32)((sn_u16)p.cam_x | ((sn_u32)(sn_u16)p.cam_y << 16)));
        h = fnv_u32(h, (sn_u32)p.ring_count | ((sn_u32)p.rotation << 16) | ((sn_u32)p.anim_frame << 24));
        h = fnv_u32(h, p.score);

        if (f == 119u) *out_x120 = (sn_s16)(p.qWorldX >> 8);
        if (f == 599u) *out_x600 = (sn_s16)(p.qWorldX >> 8);
    }
    return h;
}

int main(void) {
    sn_u8 acts[5] = { SN_ACT_NGHZ_1, SN_ACT_SBZ_1, SN_ACT_CPZ_1, SN_ACT_IMZ_1, SN_ACT_IMZ_2 };
    const char *names[5] = { "NGHZ1", "SBZ1", "CPZ1", "IMZ1", "IMZ2" };
    int i;
    int fail = 0;

    for (i = 0; i < 5; ++i) {
        sn_s16 x120_a = 0, x600_a = 0;
        sn_s16 x120_b = 0, x600_b = 0;
        sn_u32 ha = run_act_script(acts[i], &x120_a, &x600_a);
        sn_u32 hb = run_act_script(acts[i], &x120_b, &x600_b);
        if (ha != hb || x120_a != x120_b || x600_a != x600_b) {
            printf("[FAIL] %s determinism mismatch: 0x%08X vs 0x%08X\n", names[i], ha, hb);
            fail++;
        } else if (x120_a <= 150 || x600_a <= x120_a) {
            printf("[FAIL] %s steady-state progress stalled: x120=%d x600=%d\n", names[i], x120_a, x600_a);
            fail++;
        } else {
            printf("[PASS] %s deterministic 600f sim_hash=0x%08X (x120=%d, x600=%d)\n",
                   names[i], ha, x120_a, x600_a);
        }
    }
    return fail ? 1 : 0;
}
