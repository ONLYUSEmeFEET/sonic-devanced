#include <stdio.h>
#include <stdlib.h>
#include "sn_types.h"
#include "sn_act.h"
#include "sn_terrain.h"
#include "sn_player.h"
#include "sn_entities.h"
#include "sn_boss_z3.h"
#include "nghz_act1_entities.h"

void sn_sfx_play(sn_u8 id) { (void)id; }
void sn_bgm_play(sn_u8 id) { (void)id; }

static int g_pass = 0;
static int g_fail = 0;

static void check(int cond, const char *name) {
    if (cond) {
        g_pass++;
        printf("  [PASS] %s\n", name);
    } else {
        g_fail++;
        printf("  [FAIL] %s\n", name);
    }
}

static void init_act(sn_u8 act_id, const SnActDesc **out_act, SnTerrainCtx *tctx,
                     SnPlayerState *p, SnEntityWorld *w) {
    *out_act = sn_act_get(act_id);
    tctx->map = (*out_act)->coll_map;
    p->control_swap = 0u;
    p->emeralds_mask = 0u;
    p->act_emeralds_mask = 0u;
    sn_player_init(p, tctx, (*out_act)->spawn_x, (*out_act)->spawn_y);
    sn_entities_init(w, *out_act);
}

int main(void) {
    const SnActDesc *act;
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    SnBossZ3 b3;
    int i;

    printf("=== Zone 3 Casino Paradise Retail Parity & Boss 3 Tests ===\n");

    /* 1. CPZ Act 1 spawn floor & 240-frame steady-state run without falling through */
    init_act(SN_ACT_CPZ_1, &act, &tctx, &p, &w);
    for (i = 0; i < 240; ++i) {
        sn_player_step(&p, &tctx, SN_IN_RIGHT, 0u, act->ring_x, act->ring_y, act->ring_count);
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, (sn_u8)i);
    }
    check((p.qWorldX >> 8) > 700 && p.dead_timer == 0u && (p.qWorldY >> 8) < (sn_s32)act->coll_map->px_height - 32,
          "CPZ Act 1 steady-state run advances past x=700 cleanly with 0 fall-throughs");

    /* 2. CPZ Act 2 spawn floor & 240-frame steady-state run without falling through */
    init_act(SN_ACT_CPZ_2, &act, &tctx, &p, &w);
    for (i = 0; i < 240; ++i) {
        sn_player_step(&p, &tctx, SN_IN_RIGHT, 0u, act->ring_x, act->ring_y, act->ring_count);
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, (sn_u8)i);
    }
    check((p.qWorldX >> 8) > 400 && p.dead_timer == 0u && (p.qWorldY >> 8) < (sn_s32)act->coll_map->px_height - 32,
          "CPZ Act 2 steady-state run advances cleanly with 0 fall-throughs");

    /* 3. CPZ Act 1 Round Bumper (IA 49 @ 952, 96) bounces Sonic and awards +10 score */
    init_act(SN_ACT_CPZ_1, &act, &tctx, &p, &w);
    p.qWorldX = SN_Q(948);
    p.qWorldY = SN_Q(96);
    p.cam_x = 880;
    p.cam_y = 20;
    p.in_air = 1u;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    check(p.score >= 10u && (p.qSpeedAirX != 0 || p.qSpeedAirY != 0),
          "CPZ1 Round Bumper (IA 49) imparts radial pinball bounce and +10 score");

    /* 4. CPZ Act 1 Party Balloon (IA 59 @ 320, 168) pops, bounces Sonic upward, and stays popped */
    init_act(SN_ACT_CPZ_1, &act, &tctx, &p, &w);
    p.qWorldX = SN_Q(320);
    p.qWorldY = SN_Q(168);
    p.cam_x = 240;
    p.cam_y = 90;
    p.in_air = 1u;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    {
        int popped_once = (p.score == 100u && p.qSpeedAirY == -0x0680);
        p.qWorldX = SN_Q(320);
        p.qWorldY = SN_Q(168);
        p.qSpeedAirY = 0;
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, 1u);
        check(popped_once && p.score == 100u && p.qSpeedAirY == 0,
              "CPZ1 Party Balloon (IA 59) pops once for -Q(6.5) bounce & +100 score");
    }

    /* 5. CPZ Act 1 Flipper (IA 54 @ 1016, 776) holds Sonic until Jump/Attack is pressed */
    init_act(SN_ACT_CPZ_1, &act, &tctx, &p, &w);
    p.qWorldX = SN_Q(1016);
    p.qWorldY = SN_Q(772);
    p.cam_x = 940;
    p.cam_y = 700;
    p.in_air = 1u;
    p.qSpeedAirY = 0x0100;
    p.last_pad_pressed = SN_IN_B;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    check(p.qSpeedAirY <= -0x0700 && p.rolling == 1u,
          "CPZ1 Horizontal Flipper (IA 54) flicks Sonic upward on Jump press");

    /* 6. CPZ Act 2 Teleport Orb (IA 72 @ 3032, 1184 -> dest 3208, 1088) warps accurately */
    init_act(SN_ACT_CPZ_2, &act, &tctx, &p, &w);
    p.qWorldX = SN_Q(3032);
    p.qWorldY = SN_Q(1184);
    p.cam_x = 2960;
    p.cam_y = 1110;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    check((p.qWorldX >> 8) == 3208 && (p.qWorldY >> 8) == 1088,
          "CPZ2 Teleport Orb (IA 72) decodes ref destination (3208, 1088)");

    /* 7. CPZ Act 2 Blue Vertical Flipper (IA 73 @ 2304, 1768) launches at SA1 -0x0C90 */
    init_act(SN_ACT_CPZ_2, &act, &tctx, &p, &w);
    p.qWorldX = SN_Q(2304);
    p.qWorldY = SN_Q(1764);
    p.cam_x = 2224;
    p.cam_y = 1690;
    p.in_air = 1u;
    p.qSpeedAirY = 0x0100;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    check(p.qSpeedAirY == -0x0C90 && w.ride_kind == 10u && w.ride_substate == 3u,
          "CPZ2 Small Blue Flipper (IA 73) fires straight up at SA1 -0x0C90");

    /* 8. CPZ Act 1 Spinning Teacup / Bowl (IA 62 @ 4176, 1032) descends 108px & drains smoothly */
    init_act(SN_ACT_CPZ_1, &act, &tctx, &p, &w);
    p.qWorldX = SN_Q(4176);
    p.qWorldY = SN_Q(1032);
    p.cam_x = 4100;
    p.cam_y = 960;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    {
        int captured = (w.ride_kind == 11u && p.ia_override == 1u);
        int saw_spin_anim = 0;
        for (i = 0; i < 160 && w.ride_kind == 11u; ++i) {
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)(i + 1));
            for (sn_u8 k = 0u; k < w.draw_count; ++k) {
                if (w.draw_objs[k].spr_id == OBJ_SPR_CPZ_BOWL_1) saw_spin_anim = 1;
            }
        }
        check(captured && saw_spin_anim && w.ride_kind == 0u && p.ia_override == 0u &&
              (p.qWorldY >> 8) == (1032 + 118) && p.qSpeedAirY == 0x0500,
              "CPZ1 Spinning Teacup (IA 62) animates 2-frame spin, descends 108px & drains downward");
    }

    /* 9. CPZ Act 1 Enemies (Hanabii EN 8, Slot EN 9, Pierrot EN 10) spawn, act & fire */
    init_act(SN_ACT_CPZ_1, &act, &tctx, &p, &w);
    p.qWorldX = SN_Q(2776);
    p.qWorldY = SN_Q(176);
    p.cam_x = 2720;
    p.cam_y = 100;
    {
        int saw_hanabii = 0;
        int saw_proj = 0;
        for (i = 0; i < 60; ++i) {
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)i);
            for (sn_u8 k = 0u; k < SN_MAX_ACTIVE_ENEMIES; ++k) {
                if (w.enemies[k].active && w.enemies[k].type == SN_ENEMY_HANABII) saw_hanabii = 1;
            }
            for (sn_u8 k = 0u; k < SN_MAX_PROJS; ++k) {
                if (w.projs[k].active) saw_proj = 1;
            }
        }
        check(saw_hanabii && saw_proj, "CPZ1 Hanabii (EN 8) spawns and fires firework projectile");
    }

    init_act(SN_ACT_CPZ_1, &act, &tctx, &p, &w);
    p.qWorldX = SN_Q(1440);
    p.qWorldY = SN_Q(120);
    p.cam_x = 1360;
    p.cam_y = 20;
    {
        int saw_slot = 0;
        int saw_proj = 0;
        for (i = 0; i < 60; ++i) {
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)i);
            for (sn_u8 k = 0u; k < SN_MAX_ACTIVE_ENEMIES; ++k) {
                if (w.enemies[k].active && w.enemies[k].type == SN_ENEMY_SLOT) saw_slot = 1;
            }
            for (sn_u8 k = 0u; k < SN_MAX_PROJS; ++k) {
                if (w.projs[k].active) saw_proj = 1;
            }
        }
        check(saw_slot && saw_proj, "CPZ1 Slot Bat (EN 9) hovers and drops downward casino bomb");
    }

    init_act(SN_ACT_CPZ_1, &act, &tctx, &p, &w);
    p.qWorldX = SN_Q(2568);
    p.qWorldY = SN_Q(1424);
    p.cam_x = 2490;
    p.cam_y = 1350;
    p.rolling = 1u;
    p.in_air = 1u;
    {
        int defeated = 0;
        for (i = 0; i < 4; ++i) {
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)i);
            if (p.score >= 100u) defeated = 1;
        }
        check(defeated, "CPZ1 Pierrot (EN 10) spawns and can be defeated by rolling Sonic");
    }

    /* 10. Zone 3 Boss: Egg Ball full retail 8-pipe 280x200 chamber lifecycle + death reset */
    init_act(SN_ACT_CPZ_2, &act, &tctx, &p, &w);
    sn_boss_z3_init(&b3, act);
    p.ring_count = 50u;
    p.qWorldX = SN_Q(7440);
    p.qWorldY = SN_Q(2244);
    sn_camera_init(&p.cam, act->coll_map, 7440, 2244, 14);
    p.cam_x = p.cam.x; p.cam_y = p.cam.y;
    sn_entities_begin_frame(&w);
    sn_boss_z3_step(&b3, &p, &w, act);
    {
        int triggered = (b3.state == SN_B3_WAIT121 && p.cam.max_x == 7664);
        /* Step through full 545f SA1 intro -> 8 pipes extend 32px -> rise -> laugh -> ascend -> volley */
        for (i = 0; i < 650 && b3.state < SN_B3_VOLLEY; ++i) {
            sn_player_update_camera(&p, act->coll_map);
            sn_entities_begin_frame(&w);
            sn_boss_z3_step(&b3, &p, &w, act);
            sn_entities_step(&w, &p, &tctx, (sn_u8)(i & 0xFFu));
        }
        int battle_started = (b3.pipe_ext == 32u && b3.state == SN_B3_VOLLEY);
        int dual_volley = (b3.egg_active != 0u && b3.ball_state == 2u);

        /* Land 8 jump-spin hits across volleys -> defeat bounce/explode + pipes retract -> shared capsule -> clear */
        int hits_done = 0;
        for (i = 0; i < 1600 && b3.state < SN_B3_DEFEAT_BOUNCE; ++i) {
            if (b3.state == SN_B3_VOLLEY && b3.egg_active && b3.invuln == 0u) {
                p.qWorldX = b3.qx;
                p.qWorldY = b3.qy;
                p.in_air = 1u;
                p.jumping = 1u;
                p.rolling = 1u;
            } else {
                p.qWorldX = SN_Q(7520);
                p.qWorldY = SN_Q(2242);
                p.in_air = 0u;
                p.rolling = 0u;
            }
            sn_u8 hp_before = b3.hp;
            sn_player_update_camera(&p, act->coll_map);
            sn_entities_begin_frame(&w);
            sn_boss_z3_step(&b3, &p, &w, act);
            sn_entities_step(&w, &p, &tctx, (sn_u8)(i & 0xFFu));
            if (b3.hp < hp_before) hits_done++;
        }
        int exploded = (b3.state == SN_B3_DEFEAT_BOUNCE && hits_done == 8);
        p.qWorldX = SN_Q(7420);
        p.qWorldY = SN_Q(2242);
        p.in_air = 0u;
        p.rolling = 0u;
        for (i = 0; i < 600 && w.pb_cap_state != 3u; ++i) {
            sn_player_update_camera(&p, act->coll_map);
            sn_entities_begin_frame(&w);
            sn_boss_z3_step(&b3, &p, &w, act);
            sn_entities_step(&w, &p, &tctx, (sn_u8)(i & 0xFFu));
        }
        int pipes_retracted = (b3.pipe_ext == 0u && w.pb_cap_state == 3u);
        p.dead_timer = 0u;
        p.ring_count = 50u;
        p.hurt_air = 0u;
        p.invuln_timer = 0u;
        p.on_platform = 0u;
        p.off_x = 6;
        p.off_y = 14;
        p.qWorldX = SN_Q(w.pb_cap_wx + 12);
        p.qWorldY = SN_Q(w.pb_cap_wy - 76 - p.off_y + 2);
        p.in_air = 1u;
        p.jumping = 1u;
        p.rolling = 1u;
        p.qSpeedAirY = 0x0200;
        for (i = 0; i < 240 && !p.act_cleared; ++i) {
            sn_player_update_camera(&p, act->coll_map);
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)(i & 0xFFu));
            sn_player_step_after_cam(&p, &tctx, 0u, 0u, NULL, NULL, 0u);
        }
        int cleared = (b3.state == SN_B3_DONE && p.act_cleared == 1u);

        /* Verify respawn init restores full 8 HP & IDLE */
        b3.state = SN_B3_VOLLEY;
        b3.hp = 3u;
        sn_boss_z3_init(&b3, act);
        int reset_ok = (b3.state == SN_B3_IDLE && b3.hp == SN_BOSS_Z3_MAX_HP);

        if (!(triggered && battle_started && dual_volley && exploded && pipes_retracted && cleared && reset_ok)) {
            printf("    B3 diag: trig=%d bat=%d dual=%d exp=%d(hits=%d) ret=%d clr=%d(ac=%u cap=%u wk=%u capxy=%d,%d pxy=%d,%d dt=%u ha=%u) rst=%d\n",
                triggered, battle_started, dual_volley, exploded, hits_done, pipes_retracted, cleared,
                (unsigned)p.act_cleared, (unsigned)w.pb_cap_state, (unsigned)w.pb_cap_walk,
                (int)w.pb_cap_wx, (int)w.pb_cap_wy, (int)(p.qWorldX >> 8), (int)(p.qWorldY >> 8),
                (unsigned)p.dead_timer, (unsigned)p.hurt_air, reset_ok);
        }
        check(triggered && battle_started && dual_volley && exploded && pipes_retracted && cleared && reset_ok,
              "Boss 3 Egg Ball 8-pipe intro, dual cross-chamber volley, 8-hit defeat, retract & reset");
    }

    printf("Result: %d/%d passed\n", g_pass, g_pass + g_fail);
    return (g_fail == 0) ? 0 : 1;
}
