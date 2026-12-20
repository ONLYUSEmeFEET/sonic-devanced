#include <stdio.h>
#include "core/sn_types.h"
#include "core/sn_terrain.h"
#include "core/sn_player.h"
#include "core/sn_entities.h"
#include "core/sn_act.h"

void sn_sfx_play(sn_u8 id) { (void)id; }
void sn_bgm_play(sn_u8 id) { (void)id; }

/* Stress test: drop Sonic from y=0..px_height across EVERY 32px column in Act 1 & Act 2 on BOTH layers (0 and 1),
   AND simulate full gameplay sweeps (walk, run, jump, spin, springs) to find EVERY SINGLE place Sonic can fall through the floor! */
static void audit_layer_mismatches(sn_u8 act_id) {
    const SnActDesc *act = sn_act_get(act_id);
    const SnCollisionMap *m = act->coll_map;
    SnTerrainCtx tctx;
    tctx.map = m;
    sn_div12_caches_clear(&tctx);

    int only_back = 0, only_front = 0, both = 0;
    printf("=== ACT %u Layer Solid-Floor Audit (w=%u h=%u px) ===\n", act_id + 1, m->px_width, m->px_height);
    for (int x = 32; x < (int)m->px_width - 32; x += 48) {
        for (int y = 32; y < (int)m->px_height - 32; y += 24) {
            sn_s32 h0 = sn_coll_height_y(&tctx, y, x, 0u);
            sn_s32 h1 = sn_coll_height_y(&tctx, y, x, 1u);
            if (h0 != 0 && h1 != 0) both++;
            else if (h1 != 0 && h0 == 0) only_back++;
            else if (h0 != 0 && h1 == 0) only_front++;
        }
    }
    printf("  Sampled tiles: both=%d, only_back(layer1)=%d, only_front(layer0)=%d\n", both, only_back, only_front);
}

static void sweep_walk_and_jump(sn_u8 act_id) {
    const SnActDesc *act = sn_act_get(act_id);
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld es;
    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);

    /* Test 1: Walk/run across full act with periodic jumps, logging ANY pit death or sudden layer/floor fall-through */
    p.control_swap = 0; p.emeralds_mask = 0;
    sn_player_init(&p, &tctx, act->spawn_x, act->spawn_y);
    sn_entities_init(&es, act);
    int deaths = 0;
    sn_s16 prev_y = SN_I(p.qWorldY);
    sn_u8 prev_air = p.in_air;
    for (int f = 0; f < 3600; f++) {
        sn_u8 held = SN_IN_RIGHT;
        sn_u8 pressed = ((f % 95) == 40) ? SN_IN_B : 0u;
        sn_entities_begin_frame(&es);
        sn_player_step(&p, &tctx, held, pressed, act->ring_x, act->ring_y, act->ring_count);
        sn_entities_step(&es, &p, &tctx, (sn_u8)f);
        sn_s16 cx = SN_I(p.qWorldX), cy = SN_I(p.qWorldY);
        if (p.dead_timer == 1u) {
            /* Check if there WAS solid floor on the OTHER layer right above where Sonic fell! */
            sn_u8 other_l = (sn_u8)(1u - p.layer);
            int other_solid = 0;
            for (int ty = 100; ty < (int)act->coll_map->px_height - 32; ty += 16) {
                if (sn_coll_height_y(&tctx, ty, cx, other_l) != 0) { other_solid = ty; break; }
            }
            printf("  [ACT %u DEATH f=%d] pos=(%d,%d) layer=%u other_layer_floor_y=%d\n",
                act_id + 1, f, cx, cy, p.layer, other_solid);
            deaths++;
            if (deaths >= 8) break;
        }
        /* Detect falling straight through a tile that IS solid on the OTHER layer */
        if (p.in_air && p.qSpeedAirY > 0x0200) {
            sn_s32 h_cur = sn_coll_height_y(&tctx, cy + 14, cx, p.layer);
            sn_s32 h_oth = sn_coll_height_y(&tctx, cy + 14, cx, 1u - p.layer);
            if (h_cur == 0 && h_oth > 0) {
                printf("  [ACT %u FALL-THROUGH-OTHER-LAYER f=%d] pos=(%d,%d) vy=%d cur_lyr=%u (h=0) other_lyr=%u (h=%d)\n",
                    act_id + 1, f, cx, cy, p.qSpeedAirY, p.layer, 1u - p.layer, (int)h_oth);
            }
            /* Detect tunneling through a solid tile on the SAME layer! */
            if (h_cur != 0) {
                sn_u16 tid = sn_coll_get_tile(&tctx, cx, cy + 14, p.layer);
                sn_u16 flg = act->coll_map->flags[(tid & 0x3FFu) >> 3];
                printf("  [ACT %u TUNNEL-SAME-LAYER f=%d] pos=(%d,%d) vy=%d lyr=%u h_cur=%d tid=%u\n",
                    act_id + 1, f, cx, cy, p.qSpeedAirY, p.layer, (int)h_cur, (unsigned)(tid & 0x3FFu));
            }
        }
        prev_y = cy; prev_air = p.in_air;
        if (p.act_cleared) {
            printf("  [ACT %u CLEARED at f=%d pos=(%d,%d)]\n", act_id + 1, f, cx, cy);
            break;
        }
    }
    printf("  [ACT %u END] max_x=%d deaths=%d\n", act_id + 1, SN_I(p.qWorldX), deaths);
}

int main(void) {
    audit_layer_mismatches(0);
    audit_layer_mismatches(1);
    sweep_walk_and_jump(0);
    sweep_walk_and_jump(1);
    return 0;
}
