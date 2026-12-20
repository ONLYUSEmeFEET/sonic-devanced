#include <stdio.h>
#include "src/core/sn_terrain.h"
#include "src/core/sn_act.h"
#include "src/core/sn_player.h"
#include "src/core/sn_entities.h"
#include "src/core/sn_boss_z1.h"
#include "build/gen_assets/nghz_act1_gfx.h"
#include "build/gen_assets/nghz_act1_entities.h"

static void step_all(SnPlayerState *p, SnTerrainCtx *t, SnEntityWorld *w, SnBossZ1 *b,
                     const SnActDesc *act, sn_u8 held, sn_u8 pressed, sn_u8 tick) {
    sn_player_step(p, t, held, pressed, act->ring_x, act->ring_y, act->ring_count);
    sn_entities_begin_frame(w);
    sn_boss_z1_step(b, p, w, act);
    sn_entities_mark_prio_end(w);
    sn_entities_step(w, p, t, tick);
}

int main(void) {
    SnTerrainCtx  tctx;
    SnPlayerState p;
    SnEntityWorld w;
    SnBossZ1      boss;
    const SnActDesc *act1 = sn_act_get(SN_ACT_NGHZ_1);
    const SnActDesc *act2 = sn_act_get(SN_ACT_NGHZ_2);
    int f;

    /* 1. Verify O(1) sn_fast_div12_q matches exact / 12 for all 0..1919 */
    for (int v = 0; v < 1920; ++v) {
        if (sn_fast_div12_q((sn_u16)v) != (sn_u8)(v / 12)) {
            printf("FAIL: sn_fast_div12_q(%d) = %u != %d\n", v, sn_fast_div12_q((sn_u16)v), v / 12);
            return 1;
        }
    }

    /* 2. Test Act 1: animations, visible badniks + VRAM/OAM budgets, grind rail non-teleport */
    p.control_swap = 0u;
    p.emeralds_mask = 0u;
    tctx.map = act1->coll_map;
    sn_div12_caches_clear(&tctx);
    sn_player_init(&p, &tctx, act1->spawn_x, act1->spawn_y);
    sn_entities_init(&w, act1);
    sn_boss_z1_init(&boss, act1);

    /* Check Look Up, Skid, and Air Rise/Fall animations */
    step_all(&p, &tctx, &w, &boss, act1, SN_IN_UP, 0u, 0u);
    int saw_lookup = (p.anim_frame == SN_FRAME_LOOKUP);
    for (f = 0; f < 40; ++f) step_all(&p, &tctx, &w, &boss, act1, SN_IN_RIGHT, 0u, (sn_u8)f);
    step_all(&p, &tctx, &w, &boss, act1, SN_IN_LEFT, 0u, 41u);
    int saw_skid = (p.anim_frame == SN_FRAME_SKID);

    /* Run across Act 1 early-mid section and check badnik visibility + peak obj VRAM tiles */
    int saw_badnik_on_scr = 0;
    int max_obj_vram = 0;
    int badnik_anim_seen = 0;
    for (f = 0; f < 900; ++f) {
        step_all(&p, &tctx, &w, &boss, act1, SN_IN_RIGHT, 0u, (sn_u8)f);
        int uniq_tiles = 0;
        sn_u32 seen = 0u;
        for (sn_u8 d = 0u; d < w.draw_count; ++d) {
            sn_u8 sid = w.draw_objs[d].spr_id;
            if (sid < NGHZ1_OBJ_SPR_COUNT) {
                sn_u32 bit = (sn_u32)1u << sid;
                if ((seen & bit) == 0u) {
                    seen |= bit;
                    uniq_tiles += g_nghz1_obj_frame_count[sid];
                }
            }
            if ((sid >= OBJ_SPR_KIKI && sid <= OBJ_SPR_KEROKERO) ||
                (sid >= OBJ_SPR_BUZZER_1 && sid <= OBJ_SPR_KEROKERO_1)) {
                sn_s16 ox = w.draw_objs[d].x - p.cam_x;
                sn_s16 oy = w.draw_objs[d].y - p.cam_y;
                if (ox >= 0 && ox < 160 && oy >= 0 && oy < 152) {
                    saw_badnik_on_scr++;
                }
                if (sid >= OBJ_SPR_BUZZER_1 && sid <= OBJ_SPR_KEROKERO_1) {
                    badnik_anim_seen = 1;
                }
            }
        }
        if (uniq_tiles > max_obj_vram) max_obj_vram = uniq_tiles;
    }

    /* Test Act 1 late sloped grind rail ia[96] (9968, 632) -> must NOT teleport to Goal Ring 12184! */
    p.qWorldX = SN_Q(9964);
    p.qWorldY = SN_Q(624);
    p.cam_x = 9916;
    p.cam_y = 540;
    p.layer = 1u;
    p.qSpeedGround = 0x0480;
    p.qSpeedAirX = 0x0480;
    p.qSpeedAirY = 0;
    p.in_air = 0u;
    p.grinding = 0u;
    int saw_grind = 0;
    for (f = 0; f < 160; ++f) {
        step_all(&p, &tctx, &w, &boss, act1, SN_IN_RIGHT, 0u, (sn_u8)f);
        if (p.grinding) saw_grind = 1;
    }
    int grind_end_x = (int)(p.qWorldX >> 8);
    int grind_end_y = (int)(p.qWorldY >> 8);
    int grind_teleported = (p.act_cleared != 0u || grind_end_x >= 12000);
    printf("Act1: lookup=%d skid=%d badnik_frames=%d badnik_anim=%d max_obj_vram=%d/48 | grind=%d end=(%d,%d) teleport=%d\n",
           saw_lookup, saw_skid, saw_badnik_on_scr, badnik_anim_seen, max_obj_vram,
           saw_grind, grind_end_x, grind_end_y, grind_teleported);
    if (!saw_lookup || !saw_skid || saw_badnik_on_scr < 10 || !badnik_anim_seen ||
        max_obj_vram > 48 || !saw_grind || grind_teleported) {
        printf("FAIL: Act 1 parity check failed\n");
        return 2;
    }

    /* 3. Test Act 2: NO floor fall-through across x=112..1550 (early hills + waterfall arch) AND Water Bridge! */
    tctx.map = act2->coll_map;
    sn_div12_caches_clear(&tctx);
    sn_player_init(&p, &tctx, act2->spawn_x, act2->spawn_y);
    sn_entities_init(&w, act2);
    sn_boss_z1_init(&boss, act2);

    int a2_max_x = 0;
    int a2_fell_through = 0;
    int a2_max_y_hills = 0;
    int a2_badnik_seen = 0;
    int a2_max_obj_vram = 0;
    for (f = 0; f < 400; ++f) {
        step_all(&p, &tctx, &w, &boss, act2, SN_IN_RIGHT, 0u, (sn_u8)f);
        int px = (int)(p.qWorldX >> 8);
        int py = (int)(p.qWorldY >> 8);
        if (px > a2_max_x) a2_max_x = px;
        if (px >= 350 && px <= 900 && py > a2_max_y_hills) a2_max_y_hills = py;
        if (py > 820 && px < 1100) a2_fell_through = 1;
        int uniq_tiles = 0;
        sn_u32 seen = 0u;
        for (sn_u8 d = 0u; d < w.draw_count; ++d) {
            sn_u8 sid = w.draw_objs[d].spr_id;
            if (sid < NGHZ1_OBJ_SPR_COUNT) {
                sn_u32 bit = (sn_u32)1u << sid;
                if ((seen & bit) == 0u) { seen |= bit; uniq_tiles += g_nghz1_obj_frame_count[sid]; }
            }
            if ((sid >= OBJ_SPR_KIKI && sid <= OBJ_SPR_KEROKERO) ||
                (sid >= OBJ_SPR_BUZZER_1 && sid <= OBJ_SPR_KEROKERO_1)) {
                a2_badnik_seen++;
            }
        }
        if (uniq_tiles > a2_max_obj_vram) a2_max_obj_vram = uniq_tiles;
    }

    /* Check Act 2 416px Water Bridge at x=1976..2392, y=808 */
    p.qWorldX = SN_Q(1990);
    p.qWorldY = SN_Q(790);
    p.qSpeedGround = 0x0400;
    p.qSpeedAirX = 0x0400;
    p.qSpeedAirY = 0;
    p.in_air = 0u;
    int bridge_fell = 0;
    for (f = 0; f < 110; ++f) {
        step_all(&p, &tctx, &w, &boss, act2, SN_IN_RIGHT, 0u, (sn_u8)f);
        if ((p.qWorldY >> 8) > 830) bridge_fell = 1;
    }
    int bridge_end_x = (int)(p.qWorldX >> 8);
    printf("Act2: max_x=%d hills_max_y=%d fell=%d badnik_frames=%d max_obj_vram=%d/48 | bridge_end_x=%d bridge_fell=%d\n",
           a2_max_x, a2_max_y_hills, a2_fell_through, a2_badnik_seen, a2_max_obj_vram,
           bridge_end_x, bridge_fell);
    if (a2_fell_through || a2_max_x < 1200 || a2_max_y_hills > 760 ||
        a2_max_obj_vram > 48 || bridge_fell || bridge_end_x < 2350) {
        printf("FAIL: Act 2 collision/bridge parity check failed\n");
        return 3;
    }

    /* 4. Test Boss 1 direct launch (10520, 730, 50 rings) -> 8 hits -> Victory + Emerald #2 */
    sn_player_init(&p, &tctx, 10520, 730);
    p.ring_count = 50u;
    sn_entities_init(&w, act2);
    sn_boss_z1_init(&boss, act2);
    int hits = 0, saw_slam = 0;
    for (f = 0; f < 2600 && !p.act_cleared; ++f) {
        sn_u8 held = 0u, pressed = 0u;
        if (!p.cam_lock_active) {
            held = ((p.qWorldX >> 8) < 10790) ? SN_IN_RIGHT : 0u;
        } else if (boss.state == SN_BOSS_INTRO) {
            if ((p.qWorldX >> 8) > 10836) held = SN_IN_LEFT;
        } else if (boss.state >= SN_BOSS_PATROL && boss.state <= SN_BOSS_RECOVER) {
            if (boss.state == SN_BOSS_SLAM) saw_slam = 1;
            sn_s16 px = (sn_s16)(p.qWorldX >> 8);
            sn_s16 d = boss.x - px;
            if (saw_slam && boss.invuln == 0u &&
                (boss.state == SN_BOSS_RECOVER || boss.state == SN_BOSS_PATROL)) {
                if (d < -6) held = SN_IN_LEFT;
                else if (d > 6) held = SN_IN_RIGHT;
                if (!p.in_air && d > -38 && d < 38) { pressed = SN_IN_B; held |= SN_IN_B; }
                if (p.in_air && p.attack_kind == SN_ATK_NONE && d > -28 && d < 28) pressed |= SN_IN_A;
            } else {
                if (px < boss.x && boss.x - px < 58) held = SN_IN_LEFT;
                else if (px >= boss.x && px - boss.x < 58) held = SN_IN_RIGHT;
                if (((boss.state == SN_BOSS_WINDUP && boss.timer <= 8u) || boss.state == SN_BOSS_SLAM) && !p.in_air) {
                    pressed = SN_IN_B; held |= SN_IN_B;
                }
                if (p.in_air && p.qSpeedAirY < 0) held |= SN_IN_B;
            }
        }
        sn_u8 prev_hp = boss.hp;
        step_all(&p, &tctx, &w, &boss, act2, held, pressed, (sn_u8)f);
        if (boss.hp < prev_hp) hits++;
    }
    step_all(&p, &tctx, &w, &boss, act2, 0u, 0u, 0u);
    int saw_victory = (p.anim_frame == SN_FRAME_VICTORY);
    printf("BossZ1: hits=%d rings=%u clear=%u em=%u mask=0x%02X victory_anim=%d\n",
           hits, p.ring_count, p.act_cleared, p.emerald_awarded, p.emeralds_mask, saw_victory);
    if (hits != 8 || !p.act_cleared || !p.emerald_awarded || !saw_victory) {
        printf("FAIL: Boss 1 parity check failed\n");
        return 4;
    }

    printf("PASS: Zone 1 Full Parity & Performance Stress Test!\n");
    return 0;
}
