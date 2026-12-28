/*
 * test_zone_audit_fixes.c - Regression assertions for Z1-Z4 audit fixes (#15-#25).
 * Covers Boss 1-4 state/physics/framing, gimmicks, interactables, enemies,
 * water exit guard, and arena boundary clamps.
 */
#include <stdio.h>
#include <string.h>
#include "sn_types.h"
#include "sn_act.h"
#include "sn_terrain.h"
#include "sn_camera.h"
#include "sn_player.h"
#include "sn_entities.h"
#include "sn_boss_z1.h"
#include "sn_boss_z2.h"
#include "sn_boss_z3.h"
#include "sn_boss_z4.h"
#include "nghz_act1_entities.h"
#include "cpz_act2_gfx.h"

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
    memset(tctx, 0, sizeof(*tctx));
    memset(p, 0, sizeof(*p));
    tctx->map = (*out_act)->coll_map;
    sn_div12_caches_clear(tctx);
    sn_player_init(p, tctx, (*out_act)->spawn_x, (*out_act)->spawn_y);
    p->water_level = (*out_act)->water_level;
    sn_entities_init(w, *out_act);
}

static int find_draw_idx(const SnEntityWorld *w, sn_u16 spr_id, sn_s16 near_x, sn_s16 near_y) {
    sn_u8 i;
    for (i = 0u; i < w->draw_count; ++i) {
        sn_s16 dx = (sn_s16)(w->draw_objs[i].x - near_x);
        sn_s16 dy = (sn_s16)(w->draw_objs[i].y - near_y);
        if (w->draw_objs[i].spr_id == spr_id &&
            dx >= -40 && dx <= 40 && dy >= -40 && dy <= 40) {
            return (int)i;
        }
    }
    return -1;
}

static void test_z1_fixes(void) {
    const SnActDesc *act;
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    SnBossZ1 b1;
    int idx;
    int d_idx;

    printf("[Z1]\n");

    /* 1. Boss 1 SN_BOSS_INTRO_FLEE unlocks cutscene_lock once past SN_VIRT_W+64 and does not re-lock */
    init_act(SN_ACT_NGHZ_2, &act, &tctx, &p, &w);
    sn_boss_z1_init(&b1, act);
    b1.state = SN_BOSS_INTRO_FLEE;
    b1.intro_done = 0u;
    b1.qx = SN_Q(400);
    b1.x = (sn_s16)(10544 + 400);
    b1.y = 648;
    p.cam.x = (sn_s16)(b1.x - (SN_VIRT_W + 70));
    p.cam_x = p.cam.x;
    p.qWorldX = SN_Q(10544);
    p.qSpeedGround = 0x0300;
    p.cutscene_lock = 1u;
    sn_entities_begin_frame(&w);
    sn_boss_z1_step(&b1, &p, &w, act);
    check(b1.intro_done == 1u && p.cutscene_lock == 0u,
          "Z1 Boss 1 INTRO_FLEE unlocks cutscene_lock once past SN_VIRT_W+64");
    /* Move camera forward; intro must NOT re-lock */
    p.cam.x = (sn_s16)(b1.x - 100);
    p.cam_x = p.cam.x;
    p.qSpeedGround = 0x0300;
    sn_entities_begin_frame(&w);
    sn_boss_z1_step(&b1, &p, &w, act);
    check(p.cutscene_lock == 0u && p.qSpeedGround == 0x0300,
          "Z1 Boss 1 INTRO_FLEE does not re-lock cutscene_lock or zero speed");

    /* 2. Horizontal springs (IA 10 and IA 11) do NOT set control_lock */
    init_act(SN_ACT_SBZ_2, &act, &tctx, &p, &w);
    p.qWorldX = SN_Q(3456); p.qWorldY = SN_Q(728); /* IA 10 @ 3456, 728 */
    p.cam_x = 3380; p.cam_y = 650;
    p.control_lock = 0u;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    check(p.qSpeedAirX < -0x0400 && p.control_lock == 0u,
          "Z1/Z2 IA 10 left spring launches left without control_lock");

    init_act(SN_ACT_SBZ_2, &act, &tctx, &p, &w);
    /* SA1 sub_80228D0 + Coll_Player_Spring_Sideways: IA 11 (anim_0455 v2 hb -2,-29,16,0) launches only
     * from its RIGHT face (I(qWorldX) > worldX, qSpeedAirX <= 0); stand Sonic against that face. */
    p.qWorldX = SN_Q(432 + 16 + 11); p.qWorldY = SN_Q(1784 - 14); /* IA 11 @ 432, 1784 */
    p.cam_x = 360; p.cam_y = 1710;
    p.control_lock = 0u;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    check(p.qSpeedAirX > 0x0400 && p.control_lock == 0u,
          "Z1/Z2 IA 11 right spring launches right without control_lock");

    /* 3. IA 34 shrinks hitbox (6,9) & sets control_lock=30, cleared by IA 35 */
    {
        static const sn_u16 s_ix[2] = { 200u, 300u };
        static const sn_u16 s_iy[2] = { 200u, 200u };
        static const sn_u8  s_it[2] = { SN_IA_FORCE_SPIN, SN_IA_MINILOOP_BASE };
        static const sn_s8  s_d0[2] = { -2, -2 };
        static const sn_s8  s_d1[2] = { -2, -2 };
        static const sn_u8  s_d2[2] = { 6u, 6u };
        static const sn_u8  s_d3[2] = { 6u, 6u };
        SnActDesc syn;
        init_act(SN_ACT_NGHZ_1, &act, &tctx, &p, &w);
        syn = *act;
        syn.ia_x = s_ix; syn.ia_y = s_iy; syn.ia_type = s_it;
        syn.ia_d0 = s_d0; syn.ia_d1 = s_d1; syn.ia_d2 = s_d2; syn.ia_d3 = s_d3;
        syn.ia_count = 2u;
        sn_entities_init(&w, &syn);
        p.qWorldX = SN_Q(200); p.qWorldY = SN_Q(200);
        p.cam_x = 120; p.cam_y = 120;
        p.in_air = 1u; p.rolling = 0u; p.off_x = 6; p.off_y = 14; p.control_lock = 0u;
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, 0u);
        check(p.rolling == 1u && p.off_x == 6 && p.off_y == 9 && p.control_lock == 30u,
              "Z1 IA 34 shrinks hitbox (6,9), rolls airborne, and sets control_lock=30");
        p.qWorldX = SN_Q(300); p.qWorldY = SN_Q(200);
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, 1u);
        check(p.control_lock == 0u,
              "Z1 IA 35 clears control_lock set by IA 34");
    }

    /* 4. IA 5 extended spike is solid (lands on top rather than falling through) */
    init_act(SN_ACT_SBZ_2, &act, &tctx, &p, &w);
    p.qWorldX = SN_Q(848); p.qWorldY = SN_Q(1568 - 20); /* IA 5 @ 848, 1568 */
    p.cam_x = 760; p.cam_y = 1500;
    p.in_air = 1u; p.qSpeedAirY = 0x0100; p.invinc_timer = 120u; p.ring_count = 5u;
    w.stage_time = 64UL; /* SA1 spikes.c sub_8020F2C: solid window is (gStageTime & 127) in 64..123 */
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 64u);
    check(p.on_platform == 1u && p.in_air == 0u,
          "Z1/Z2 IA 5 extended spike is solid on top");

    /* 5. IA 2, IA 6, IA 9 set V-flip (hflip & 0x02u) */
    init_act(SN_ACT_CPZ_1, &act, &tctx, &p, &w);
    p.qWorldX = SN_Q(2648); p.qWorldY = SN_Q(528); /* IA 2 @ 2648, 528 */
    p.cam_x = 2560; p.cam_y = 450;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    d_idx = find_draw_idx(&w, OBJ_SPR_SPIKES_UP, 2648, 528);
    check(d_idx >= 0 && (w.draw_objs[d_idx].hflip & 0x02u) != 0u,
          "Z1/Z3 IA 2 downward spikes set V-flip (hflip & 0x02u)");

    init_act(SN_ACT_CPZ_1, &act, &tctx, &p, &w);
    p.qWorldX = SN_Q(2808); p.qWorldY = SN_Q(864); /* IA 6 @ 2808, 864 */
    p.cam_x = 2720; p.cam_y = 780;
    w.stage_time = 64UL; /* SA1 spikes.c sub_8021208: visible when (gStageTime & 127) >= 60 */
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 64u);
    d_idx = find_draw_idx(&w, OBJ_SPR_SPIKES_UP, 2808, 864);
    check(d_idx >= 0 && (w.draw_objs[d_idx].hflip & 0x02u) != 0u,
          "Z1/Z3 IA 6 hiding downward spikes set V-flip (hflip & 0x02u)");

    init_act(SN_ACT_CPZ_2, &act, &tctx, &p, &w);
    p.qWorldX = SN_Q(5152); p.qWorldY = SN_Q(480); /* IA 9 @ 5152, 480 */
    p.cam_x = 5070; p.cam_y = 400;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    d_idx = find_draw_idx(&w, OBJ_SPR_SPRING_UP, 5152, 480);
    if (d_idx < 0) d_idx = find_draw_idx(&w, OBJ_SPR_SPRING_UP_EXT, 5152, 480);
    check(d_idx >= 0 && (w.draw_objs[d_idx].hflip & 0x02u) != 0u,
          "Z1/Z3 IA 9 downward spring sets V-flip (hflip & 0x02u)");

    (void)idx;
}

static void test_z2_fixes(void) {
    const SnActDesc *act;
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    SnBossZ2 b2;
    sn_s16 dist_x = -72;
    sn_s16 expected_vx;

    printf("[Z2]\n");

    /* 1. Boss 2 horizontal hop speed matches (p->qWorldX - b2.qx) / 72 (no clamp in SA1) */
    init_act(SN_ACT_SBZ_2, &act, &tctx, &p, &w);
    sn_boss_z2_init(&b2, act);
    b2.state = SN_B2_COIL;
    b2.hp = 8u;
    b2.hits = 0u;
    b2.body_var = 1u;
    b2.body_prev_var = 1u;
    b2.body_anim_over = 1u;
    b2.high_cnt = 0u;
    b2.qdx = SN_Q(8960 - 9008);
    b2.qdy = 0;
    b2.qx = SN_Q(8960);
    b2.qy = SN_Q(1440);
    p.qWorldX = SN_Q(8960 + dist_x);
    p.qWorldY = SN_Q(1440 - 14);
    sn_camera_init(&p.cam, act->coll_map, 8880, 1424, 14);
    p.cam_x = p.cam.x; p.cam_y = p.cam.y;
    expected_vx = (sn_s16)(((sn_s32)dist_x * 256) / 72);
    sn_entities_begin_frame(&w);
    sn_boss_z2_step(&b2, &p, &w, act);
    check(b2.state == SN_B2_HOP && b2.qvx == expected_vx,
          "Z2 Boss 2 hop qvx matches (dist_x * 256) / 72");

    /* 2. Hitting Boss 2 to 4 HP (airborne) sets high_cnt=1 and High-Jump Slam uses qvy=-0x0A00 */
    b2.state = SN_B2_COIL;
    b2.hp = 5u;
    b2.hits = 3u;
    b2.invuln = 0u;
    b2.body_var = 0u;
    b2.body_prev_var = 0u;
    b2.body_anim_over = 0u;
    b2.hb_valid = 1u;
    b2.hb0_l = -19; b2.hb0_t = -65; b2.hb0_r = 20; b2.hb0_b = -30;
    b2.hb1_l = -16; b2.hb1_t = -30; b2.hb1_r = 16; b2.hb1_b = 2;
    b2.qdx = SN_Q(8920 - 9008);
    b2.qdy = 0;
    b2.qx = SN_Q(8920);
    b2.qy = SN_Q(1440);
    p.qWorldX = SN_Q(8920);
    p.qWorldY = SN_Q(1440 - 48);
    p.rolling = 1u;
    p.in_air = 1u;
    p.qSpeedAirY = 0x0200;
    sn_entities_begin_frame(&w);
    sn_boss_z2_step(&b2, &p, &w, act);
    check(b2.hp == 4u && b2.high_cnt == 1u,
          "Z2 Boss 2 drop to 4 HP sets high_cnt = 1u");

    b2.state = SN_B2_COIL;
    b2.body_var = 1u;
    b2.body_prev_var = 1u;
    b2.body_anim_over = 1u;
    b2.invuln = 0u;
    p.qWorldX = SN_Q(8850);
    p.qWorldY = SN_Q(1440 - 14);
    p.rolling = 0u;
    sn_entities_begin_frame(&w);
    sn_boss_z2_step(&b2, &p, &w, act);
    check(b2.state == SN_B2_HIGH_JUMP && b2.qvy == -0x0A00,
          "Z2 Boss 2 High-Jump Slam uses qvy = -0x0A00");

    /* 3. Boss 2 arena uses SA1 300px scrolling bounds (8708..9008), not static 240px cam_lock */
    sn_boss_z2_init(&b2, act);
    p.qWorldX = SN_Q(8780);
    p.qWorldY = SN_Q(1424);
    sn_camera_init(&p.cam, act->coll_map, 8780, 1424, 14);
    sn_entities_begin_frame(&w);
    sn_boss_z2_step(&b2, &p, &w, act);
    check(p.cam.pan_min_x == 8708 && p.cam.max_x == 9008 && p.cam_lock_active == 0u,
          "Z2 Boss 2 uses SA1 300px scrolling camera bounds (8708..9008)");

    /* 4. IA 79 closed steam lid keeps SA1 hitbox (lid_y - 21) and aligns sprite draw Y (lid_y - 14) */
    init_act(SN_ACT_SBZ_2, &act, &tctx, &p, &w);
    w.steam_tick = 0u; /* closed lid at lid_y = iy (1640) */
    p.qWorldX = SN_Q(240);
    p.qWorldY = SN_Q(1640 - 20 - 14); /* feet right at SA1 lid_top+1 = 1620 */
    p.cam_x = 160; p.cam_y = 1560;
    p.in_air = 1u; p.qSpeedAirY = 0x0080; p.off_x = 6; p.off_y = 14;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    {
        int ld = find_draw_idx(&w, OBJ_SPR_SBZ_STEAM_LID, 240, 1640 - 14);
        check(p.on_platform == 1u && (p.qWorldY >> 8) == (1640 - 20 - 14) &&
              ld >= 0 && w.draw_objs[ld].y == (1640 - 14),
              "Z2 IA 79 closed steam lid uses SA1 hitbox (lid_y-21) with aligned draw Y (lid_y-14)");
    }
}

static void test_z3_fixes(void) {
    const SnActDesc *act;
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    SnBossZ3 b3;
    int i, hit_node, d_idx;
    sn_s16 x0, y0, x1, y1;

    printf("[Z3]\n");

    /* 1. IA 73 blue flipper launches at -0x0C90 in ride_kind=10u & reaches CPZ1 IA 65 @ (2704,1520) */
    init_act(SN_ACT_CPZ_1, &act, &tctx, &p, &w);
    /* SA1 flipper_small_blue.c keeps qWorldX from capture; IA 65 (Task_MarbleTrack_Dir) captures only
     * within worldX +/- 8, so enter the IA 73 flipper inside that column (IA 65 @ 2704). */
    p.qWorldX = SN_Q(2700); p.qWorldY = SN_Q(1960); /* IA 73 @ 2688, 1960 */
    p.cam_x = 2600; p.cam_y = 1880;
    p.in_air = 1u; p.qSpeedAirY = 0x0100;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    check(w.ride_kind == 10u && w.ride_substate == 3u && p.qSpeedAirY == -0x0C90,
          "Z3 CPZ1 IA 73 launches at -0x0C90 in ride_kind=10u");
    hit_node = 0;
    for (i = 0; i < 90; ++i) {
        p.cam_x = (sn_s16)((p.qWorldX >> 8) - 120);
        p.cam_y = (sn_s16)((p.qWorldY >> 8) - 80);
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, (sn_u8)i);
        if (w.ride_kind == 10u && w.ride_substate != 3u) {
            hit_node = 1;
            break;
        }
    }
    check(hit_node == 1, "Z3 CPZ1 IA 73 reaches IA 65 marble track node");

    /* CPZ2 IA 73 @ (2304, 1768) -> IA 65 @ (2304, 1288) */
    init_act(SN_ACT_CPZ_2, &act, &tctx, &p, &w);
    p.qWorldX = SN_Q(2304); p.qWorldY = SN_Q(1768);
    p.cam_x = 2200; p.cam_y = 1690;
    p.in_air = 1u; p.qSpeedAirY = 0x0100;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    hit_node = 0;
    for (i = 0; i < 100; ++i) {
        p.cam_x = (sn_s16)((p.qWorldX >> 8) - 120);
        p.cam_y = (sn_s16)((p.qWorldY >> 8) - 80);
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, (sn_u8)i);
        if (w.ride_kind == 10u && w.ride_substate != 3u) {
            hit_node = 1;
            break;
        }
    }
    check(hit_node == 1, "Z3 CPZ2 IA 73 reaches IA 65 marble track node");

    /* 2. IA 65 (#248 @ 3792,456) -> IA 66 (#252 @ 3856,488) -> IA 65 (#250 @ 3840,1056) chain */
    init_act(SN_ACT_CPZ_1, &act, &tctx, &p, &w);
    w.ride_kind = 10u;
    w.ride_substate = 3u;
    w.ride_ia_idx = 200u;
    w.ride_node_order = 30u; /* < IA 65 #248 (31) < IA 66 #252 (32) < IA 65 #250 (33) */
    w.ride_ox = 3792; w.ride_oy = 456; w.ride_qacc = 60;
    p.ia_override = 1u;
    p.qWorldX = SN_Q(3792); p.qWorldY = SN_Q(456);
    p.qSpeedAirX = 0; p.qSpeedAirY = 0;
    p.cam_x = 3700; p.cam_y = 380;
    {
        int saw_drop = 0;
        int saw_exit = 0;
        for (i = 0; i < 180; ++i) {
            p.cam_x = (sn_s16)((p.qWorldX >> 8) - 120);
            p.cam_y = (sn_s16)((p.qWorldY >> 8) - 80);
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)i);
            if (w.ride_kind == 10u && w.ride_substate == 4u) {
                saw_drop = 1;
            } else if (saw_drop && w.ride_kind == 10u && w.ride_substate != 4u) {
                saw_exit = 1;
                break;
            }
        }
        check(saw_drop == 1,
              "Z3 CPZ1 IA 65 hands off into IA 66 drop chute (substate=4)");
        /* SA1 Task_MarbleTrack_Unk: no X centering outside ZONE_2; IA 65 #248 leaves Sonic at x=3844,
         * inside IA 65 #250's worldX +/- 8 capture column (3840), so the chain continues at order 33. */
        check(saw_exit == 1,
              "Z3 CPZ1 IA 66 drop chute clears IA 2 spike and hands off cleanly to IA 65");
    }

    /* 3. IA 107 waits for DPAD and fires SA1 vectors (no auto-fire) */
    init_act(SN_ACT_CPZ_1, &act, &tctx, &p, &w);
    p.qWorldX = SN_Q(1744); p.qWorldY = SN_Q(1192); /* IA 107 d0=0 */
    p.cam_x = 1660; p.cam_y = 1110;
    p.last_pad_held = 0u; p.last_pad_pressed = 0u;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    check(w.ride_kind == 12u, "Z3 IA 107 captures player into launcher state");
    for (i = 0; i < 15; ++i) {
        p.last_pad_held = 0u; p.last_pad_pressed = 0u;
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, (sn_u8)(i + 1));
    }
    check(w.ride_kind == 12u && p.qSpeedAirX == 0 && p.qSpeedAirY == 0,
          "Z3 IA 107 waits without auto-firing when no DPAD held");
    p.last_pad_held = SN_IN_RIGHT; p.last_pad_pressed = SN_IN_RIGHT;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 20u);
    check(w.ride_kind == 0u && p.qSpeedAirX == 0x0900 && p.qSpeedAirY == 0,
          "Z3 IA 107 (d0=0) fires SA1 RIGHT vector (0x0900, 0)");

    /* 4. IA 71 wall bumper sets both X and Y (CPZ1 IA 71 #159 @ 2880, 2112 d0=3) */
    init_act(SN_ACT_CPZ_1, &act, &tctx, &p, &w);
    p.qWorldX = SN_Q(2888); p.qWorldY = SN_Q(2120);
    p.cam_x = 2800; p.cam_y = 2040;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    check(p.qSpeedAirX == 0x0500 && p.qSpeedAirY == 0x0600,
          "Z3 IA 71 (d0=3) sets both X (+0x0500) and Y (+0x0600)");

    /* 5. IA 49 linear bumper moves and IA 50 orbits at max(d2,d3)*8 */
    init_act(SN_ACT_CPZ_1, &act, &tctx, &p, &w);
    p.cam_x = 1720; p.cam_y = 180;
    w.stage_time = 0u;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    d_idx = find_draw_idx(&w, OBJ_SPR_CPZ_BUMPER_RND, 1808, 264);
    x0 = (d_idx >= 0) ? w.draw_objs[d_idx].x : 0;
    y0 = (d_idx >= 0) ? w.draw_objs[d_idx].y : 0;
    w.stage_time = 64u; /* sin/cos quarter period */
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 64u);
    d_idx = find_draw_idx(&w, OBJ_SPR_CPZ_BUMPER_RND, 1808, 264 + 48);
    x1 = (d_idx >= 0) ? w.draw_objs[d_idx].x : 0;
    y1 = (d_idx >= 0) ? w.draw_objs[d_idx].y : 0;
    check(d_idx >= 0 && (x0 != x1 || y0 != y1) && (y1 - y0 >= 32),
          "Z3 IA 49 linear bumper oscillates vertically (d3=6 -> 48 px amp)");

    init_act(SN_ACT_CPZ_1, &act, &tctx, &p, &w);
    p.cam_x = 2260; p.cam_y = 1540; /* IA 50 #104 @ 2360,1616 d2=6,d3=2 -> rad=48 */
    w.stage_time = 0u;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    d_idx = -1;
    for (i = 0; i < (int)w.draw_count; ++i) {
        if (w.draw_objs[i].spr_id == OBJ_SPR_CPZ_BUMPER_RND &&
            w.draw_objs[i].x >= 2300 && w.draw_objs[i].x <= 2420 &&
            w.draw_objs[i].y >= 1560 && w.draw_objs[i].y <= 1672) {
            d_idx = i;
            break;
        }
    }
    x0 = (d_idx >= 0) ? w.draw_objs[d_idx].x : 0;
    y0 = (d_idx >= 0) ? w.draw_objs[d_idx].y : 0;
    w.stage_time = 85u;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 85u);
    d_idx = -1;
    for (i = 0; i < (int)w.draw_count; ++i) {
        if (w.draw_objs[i].spr_id == OBJ_SPR_CPZ_BUMPER_RND &&
            w.draw_objs[i].x >= 2300 && w.draw_objs[i].x <= 2420 &&
            w.draw_objs[i].y >= 1560 && w.draw_objs[i].y <= 1672) {
            d_idx = i;
            break;
        }
    }
    x1 = (d_idx >= 0) ? w.draw_objs[d_idx].x : 0;
    y1 = (d_idx >= 0) ? w.draw_objs[d_idx].y : 0;
    {
        sn_s32 r2 = (sn_s32)(x0 - 2360) * (x0 - 2360) + (sn_s32)(y0 - 1616) * (y0 - 1616);
        check(d_idx >= 0 && r2 >= 44 * 44 && r2 <= 52 * 52 && (x0 != x1 || y0 != y1),
              "Z3 IA 50 circular bumper orbits at radius max(d2,d3)*8 (48 px)");
    }

    /* 6. IA 54 requires Jump/Attack press */
    init_act(SN_ACT_CPZ_1, &act, &tctx, &p, &w);
    p.qWorldX = SN_Q(1016); p.qWorldY = SN_Q(772); /* IA 54 @ 1016, 776 */
    p.cam_x = 940; p.cam_y = 700;
    p.in_air = 1u; p.qSpeedAirY = 0x0100; p.last_pad_pressed = 0u;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    check(p.on_platform == 1u && p.qSpeedAirY == 0,
          "Z3 IA 54 holds Sonic on sloped flipper without Jump press");
    p.last_pad_pressed = SN_IN_B;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 1u);
    check(p.in_air == 1u && p.qSpeedAirY <= -0x0700,
          "Z3 IA 54 launches upward when Jump is pressed");

    /* 7. IA 58 grants 0 rings and 0 score */
    init_act(SN_ACT_CPZ_1, &act, &tctx, &p, &w);
    p.qWorldX = SN_Q(2056); p.qWorldY = SN_Q(72); /* IA 58 @ 2056, 72 */
    p.cam_x = 1980; p.cam_y = 0;
    p.ring_count = 0u; p.score = 0u;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    check(p.ring_count == 0u && p.score == 0u,
          "Z3 IA 58 SEGA letter grants 0 rings and 0 score");

    /* 8. IA 64 d0!=0 blocks upward movement */
    init_act(SN_ACT_CPZ_1, &act, &tctx, &p, &w);
    p.qWorldX = SN_Q(1376); p.qWorldY = SN_Q(896); /* IA 64 d0=1 @ 1376, 880 */
    p.cam_x = 1300; p.cam_y = 800;
    p.in_air = 1u; p.qSpeedAirY = -0x0400;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    d_idx = find_draw_idx(&w, OBJ_SPR_CPZ_GATE_H, 1376, 880);
    check(p.qSpeedAirY == 0 && (p.qWorldY >> 8) == 880 + 28 &&
          d_idx >= 0 && (w.draw_objs[d_idx].hflip & 0x02u) != 0u,
          "Z3 IA 64 (d0!=0) blocks upward velocity and sets V-flip");

    /* 9. Boss 3 pipes use full retail 56x32/32x56 SCR1 tables (0 OAM) and stay steady-camera centered */
    init_act(SN_ACT_CPZ_2, &act, &tctx, &p, &w);
    sn_boss_z3_init(&b3, act);
    b3.state = SN_B3_VOLLEY;
    b3.pipe_active = 2u;
    b3.pipe_delay = 0u;
    b3.pipe_ext = 32u;
    b3.qx = SN_Q(7384); /* far-left edge while Sonic is on right */
    b3.qy = SN_Q(2150);
    b3.qvx = 0x01E9;
    b3.qvy = 0;
    p.cam.min_x = 7384; p.cam.max_x = 7664;
    p.cam.min_y = 2072; p.cam.max_y = 2272;
    p.cam.x = 7424; p.cam.y = 2112;
    p.cam_x = 7424; p.cam_y = 2112;
    p.qWorldX = SN_Q(7540); p.qWorldY = SN_Q(2242);
    {
        SnViewCam vc;
        sn_s16 vx_before;
        sn_s16 vx_after_turn;
        int f_cam;
        int zero_pipe_oam = 1;
        sn_u8 di;
        sn_view_cam_reset(&vc);
        for (f_cam = 0; f_cam < 20; ++f_cam) {
            sn_entities_begin_frame(&w);
            sn_boss_z3_step(&b3, &p, &w, act);
            sn_view_cam_update(&vc, &p.cam, (sn_s16)(p.qWorldX >> 8), (sn_s16)(p.qWorldY >> 8), 0u, 0u);
        }
        vx_before = vc.vx;
        for (di = 0u; di < w.draw_count; ++di) {
            if (w.draw_objs[di].spr_id == OBJ_SPR_BOSS3_PIPE || w.draw_objs[di].spr_id == OBJ_SPR_BOSS3_PIPE_V) {
                zero_pipe_oam = 0;
            }
        }
        /* Turning left/right in Boss 3 must NOT swing SnViewCam away from Sonic */
        for (f_cam = 0; f_cam < 20; ++f_cam) {
            b3.qx = SN_Q(7384);
            sn_entities_begin_frame(&w);
            sn_boss_z3_step(&b3, &p, &w, act);
            sn_view_cam_update(&vc, &p.cam, (sn_s16)(p.qWorldX >> 8), (sn_s16)(p.qWorldY >> 8), 1u, 0u);
        }
        vx_after_turn = vc.vx;
        check(zero_pipe_oam && CPZ2_BOSS3_PIPE_TILE_COUNT > 0u && CPZ2_BOSS3_PIPE_VRAM_BASE == 166u &&
              (CPZ2_BOSS3_PIPE_VRAM_BASE + CPZ2_BOSS3_PIPE_TILE_COUNT) <= 203u &&
              g_cpz_act2_boss3_pipe_h_map[0] != 0u && g_cpz_act2_boss3_pipe_v_map[0] != 0u &&
              vc.anchor_x == 80 && vx_before == vx_after_turn && vx_before == 7460,
              "Z3 Boss 3 uses full-scale SCR1 pipes (0 OAM) and steady Sonic-centered SnViewCam");
    }

    b3.state = SN_B3_VOLLEY;
    b3.ball_state = 2u;
    b3.ball_qx = SN_Q(7664 + 40); /* outside SA1 qUnk70 > +Q(32) chamber bound */
    b3.ball_qy = SN_Q(2256 - 43);
    b3.ball_qvx = 0x01E9; b3.ball_qvy = 0;
    sn_entities_begin_frame(&w);
    sn_boss_z3_step(&b3, &p, &w, act);
    check(b3.ball_state == 1u,
          "Z3 Boss 3 Spike Ball despawns to idle past SA1 +Q(32) chamber bound");

    /* 9b. Invincibility emits crisp white 1-cell sparkles (never OBJ_SPR_EXPLOSION_3) */
    init_act(SN_ACT_NGHZ_1, &act, &tctx, &p, &w);
    p.invinc_timer = 120u;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    {
        int white_sparkles = 0;
        int bad_expl = 0;
        sn_u8 di;
        for (di = 0u; di < w.draw_count; ++di) {
            if (w.draw_objs[di].spr_id == OBJ_SPR_INVINC_SPARKLE_0 ||
                w.draw_objs[di].spr_id == OBJ_SPR_INVINC_SPARKLE_1) {
                white_sparkles++;
            } else if (w.draw_objs[di].spr_id == OBJ_SPR_EXPLOSION_3) {
                bad_expl++;
            }
        }
        check(white_sparkles == 4 && bad_expl == 0,
              "Invincibility emits 4 orbiting 1-cell white sparkles and zero OBJ_SPR_EXPLOSION_3");
    }

    /* 9c. Boss Capsule has zero invisible solid air above button (wy-33) and triggers cleanly on top button */
    init_act(SN_ACT_NGHZ_2, &act, &tctx, &p, &w);
    w.pb_cap_state = 3u;
    w.pb_cap_wx = 1000;
    w.pb_cap_wy = 500;
    p.cam.x = 880;
    p.cam_x = 880;
    p.qWorldX = SN_Q(1000);
    p.qWorldY = SN_Q(500 - 50 - 14); /* 17px above button top: old -53/-76 hitbox blocked here! */
    p.in_air = 1u;
    p.qSpeedAirY = 0x0100;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    {
        int air_clear = (p.on_platform == 0u && w.pb_cap_state == 3u);
        p.qWorldX = SN_Q(1000);
        p.qWorldY = SN_Q(500 - 33 - 14 + 2); /* right on top activation button */
        p.in_air = 1u;
        p.qSpeedAirY = 0x0200;
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, 1u);
        check(air_clear && w.pb_cap_state == 4u && w.pb_cap_walk == 1u,
              "Boss Capsule has no invisible hitbox above wy-33 and activates cleanly on top button");
    }

    /* 9d. CPZ Vertical Flipper (IA 56) draws vertical sprite and kicks +/-Q(10) horizontally along ground */
    init_act(SN_ACT_CPZ_1, &act, &tctx, &p, &w);
    p.qWorldX = SN_Q(2368 + 8); p.qWorldY = SN_Q(1744 + 16); /* IA 56 #110 @ (2368, 1744), grounded right */
    p.cam_x = 2280; p.cam_y = 1680;
    p.in_air = 0u; p.qSpeedGround = -0x0100;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    {
        int kicked_r = (p.qSpeedGround == 0x0A00 && p.in_air == 0u && p.facing_left == 0u);
        int drew_kick = 0;
        sn_u8 di;
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, 1u);
        for (di = 0u; di < w.draw_count; ++di) {
            if (w.draw_objs[di].spr_id == OBJ_SPR_CPZ_FLIPPER_V_KICK) drew_kick = 1;
        }
        check(kicked_r && drew_kick,
              "Z3 IA 56 Vertical Flipper kicks grounded Sonic +Q(10) horizontally and animates vertical kick");
    }

    /* 9e. Act Clear runs normal Walk/Run while decelerating, then 6-frame aid 22 spin into peace-sign hold */
    init_act(SN_ACT_NGHZ_1, &act, &tctx, &p, &w);
    p.act_cleared = 1u;
    p.cutscene_lock = 1u;
    p.in_air = 0u;
    p.qSpeedGround = 0x0280;
    sn_player_step_after_cam(&p, &tctx, 0u, 0u, NULL, NULL, 0u);
    {
        sn_u8 frame_run = p.anim_frame;
        sn_u8 saw_spin = 0u;
        sn_u8 frame_hold;
        int f_clr;
        for (f_clr = 0; f_clr < 120; ++f_clr) {
            sn_player_step_after_cam(&p, &tctx, 0u, 0u, NULL, NULL, 0u);
            if (p.anim_frame >= SN_FRAME_VICTORY_SPIN0 && p.anim_frame <= SN_FRAME_VICTORY_SPIN5) {
                saw_spin = 1u;
            }
        }
        frame_hold = p.anim_frame;
        check((frame_run >= SN_FRAME_WALK0 && frame_run <= SN_FRAME_RUN0 + 3u) &&
              saw_spin == 1u &&
              (frame_hold == SN_FRAME_VICTORY0 || frame_hold == SN_FRAME_VICTORY1) &&
              p.qSpeedGround == 0,
              "Act Clear plays Walk/Run deceleration then 6-frame spin-in into SA1 peace-sign victory pose");
    }

    /* 10. EN 10 Pierrot shield bounces attacking Sonic on lower half */
    init_act(SN_ACT_CPZ_1, &act, &tctx, &p, &w);
    p.cam_x = 2460; p.cam_y = 1350;
    p.qWorldX = SN_Q(2568 - 40); p.qWorldY = SN_Q(1424); /* spawn EN 10 #3 @ (2568,1424) */
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    w.enemies[0].active = 1u;
    w.enemies[0].type = SN_ENEMY_PIERROT;
    w.enemies[0].x = 2568; w.enemies[0].y = 1424;
    p.qWorldX = SN_Q(2568 - 4); p.qWorldY = SN_Q(1424); /* lower half: py >= e->y - 10 */
    p.rolling = 1u; p.in_air = 0u; p.facing_left = 0u;
    p.qSpeedGround = 0x0300; p.qSpeedAirX = 0x0300;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 1u);
    check(w.enemies[0].active == 1u && p.qSpeedGround == -0x0300 && p.facing_left == 1u,
          "Z3 EN 10 Pierrot lower-half shield bounces attacking Sonic without dying");
}

static void test_z4_fixes(void) {
    const SnActDesc *act;
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    SnViewCam vc;
    int i, d_idx, popped;
    sn_s16 y0, y1;

    printf("[Z4]\n");

    /* 1. IA 81 decodes vertical axis (u3 > u2) using IMZ2 IA 81 #16 @ (1936,936) u2=2,u3=3 */
    init_act(SN_ACT_IMZ_2, &act, &tctx, &p, &w);
    p.cam_x = 1820; p.cam_y = 860;
    w.stage_time = 0u;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    d_idx = find_draw_idx(&w, OBJ_SPR_IMZ_SPR_PLAT, 1936, 936 + 16);
    y0 = (d_idx >= 0) ? w.draw_objs[d_idx].y : 0;
    w.stage_time = 64u;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 64u);
    d_idx = find_draw_idx(&w, OBJ_SPR_IMZ_SPR_PLAT, 1936, 936 + 16 + 24);
    y1 = (d_idx >= 0) ? w.draw_objs[d_idx].y : 0;
    check(d_idx >= 0 && y1 > y0 + 16,
          "Z4 IMZ2 IA 81 (u3 > u2) oscillates vertically");

    /* 2. IA 84 skating stone moves when stood on (IMZ1 IA 84 #24 @ 3480, 1504) */
    init_act(SN_ACT_IMZ_1, &act, &tctx, &p, &w);
    p.cam_x = 3380; p.cam_y = 1420;
    p.qWorldX = SN_Q(3480); p.qWorldY = SN_Q(1504 - 20);
    p.in_air = 1u; p.qSpeedAirY = 0x0100;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    check(w.stone_ia_idx != 0xFFFFu && w.stone_riding == 1u,
          "Z4 IMZ1 IA 84 captures player onto skating stone");
    {
        sn_s32 qx0 = w.stone_qx;
        for (i = 0; i < 12; ++i) {
            p.cam_x = (sn_s16)((p.qWorldX >> 8) - 120);
            p.cam_y = (sn_s16)((p.qWorldY >> 8) - 80);
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)(i + 1));
        }
        check(w.stone_qx != qx0 || w.stone_qy != SN_Q(1504),
              "Z4 IMZ1 IA 84 skating stone moves when stood on");
    }

    /* 3. IA 85 descends when stood on (IMZ1 #75 @ 5496, 1544) */
    init_act(SN_ACT_IMZ_1, &act, &tctx, &p, &w);
    p.cam_x = 5380; p.cam_y = 1460;
    p.qWorldX = SN_Q(5496); p.qWorldY = SN_Q(1544 - 16);
    p.in_air = 0u;
    for (i = 0; i < 10; ++i) {
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, (sn_u8)i);
    }
    check(w.plats[0].active && w.plats[0].fall_y > 0 && (p.qWorldY >> 8) > 1544 - 16,
          "Z4 IA 85 descends when stood on");

    /* 4. IA 89 rises when stood on (IMZ1 #35 @ 4088, 1608) */
    init_act(SN_ACT_IMZ_1, &act, &tctx, &p, &w);
    p.cam_x = 3980; p.cam_y = 1520;
    p.qWorldX = SN_Q(4088); p.qWorldY = SN_Q(1608 - 16);
    p.in_air = 0u;
    for (i = 0; i < 10; ++i) {
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, (sn_u8)i);
    }
    check(w.plats[0].active && w.plats[0].fall_y > 0 && (p.qWorldY >> 8) < 1608 - 16,
          "Z4 IA 89 rises when stood on");

    /* 5. IA 98 spurts upward with hazard (IMZ2 #51 @ 3816, 2208) */
    init_act(SN_ACT_IMZ_2, &act, &tctx, &p, &w);
    w.steam_tick = 15u; /* active spurt st=14 in [6..52] */
    p.cam_x = 3700; p.cam_y = 2080;
    p.qWorldX = SN_Q(3816); p.qWorldY = SN_Q(2200);
    p.ring_count = 5u; p.invinc_timer = 0u;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    check(p.hurt_air == 1u || p.invinc_timer > 0u,
          "Z4 IA 98 spurts upward with active steam hazard");

    /* 6. IA 94 air bubble rises above 127 px toward water_level and pops once on pickup */
    init_act(SN_ACT_IMZ_1, &act, &tctx, &p, &w);
    p.cam_x = 3660; p.cam_y = 1520; /* IA 94 #29 @ 3776, 1728, water_level=1546 */
    p.qWorldX = SN_Q(3680); p.qWorldY = SN_Q(1650);
    p.underwater = 1u; p.air_timer = 500u;
    for (i = 0; i < 270; ++i) { /* age advances past 255 -> rise > 127 px */
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, (sn_u8)i);
    }
    check(w.plats[0].active && w.plats[0].fall_y > 255 && w.plats[0].state == 0u,
          "Z4 IA 94 air bubble rises past 127 px without 8-bit wrap");
    /* Put Sonic on the bubble around age 100 on a fresh run to verify pop + cooldown */
    init_act(SN_ACT_IMZ_1, &act, &tctx, &p, &w);
    p.cam_x = 3660; p.cam_y = 1580;
    p.qWorldX = SN_Q(3680); p.qWorldY = SN_Q(1650);
    p.underwater = 1u; p.air_timer = 500u;
    for (i = 0; i < 100; ++i) {
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, (sn_u8)i);
    }
    p.qWorldX = SN_Q(3776); p.qWorldY = SN_Q(1724 - 50);
    p.air_timer = 600u;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 100u);
    popped = (w.plats[0].state == 1u && p.air_timer == 0u && w.plats[0].timer == 60u);
    /* Next frame stays popped (no double-pickup freeze spam) */
    p.air_timer = 50u;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 101u);
    check(popped && w.plats[0].state == 1u && p.air_timer == 50u,
          "Z4 IA 94 air bubble pops once with 60f cooldown (no double-pickup)");

    /* 7. IA 95 cleans up player air/roll state (IMZ1 #6 @ 1056, 632) */
    init_act(SN_ACT_IMZ_1, &act, &tctx, &p, &w);
    p.cam_x = 940; p.cam_y = 560;
    /* SA1 ice_block.c Coll_Player_Platform hb (-18,-38,18,1): feet 1 px into the top edge (y=594) */
    p.qWorldX = SN_Q(1056); p.qWorldY = SN_Q(632 - 38 - 14 + 1);
    p.in_air = 1u; p.qSpeedAirY = 0x0100;
    /* SA1 ice_block.c: CHARSTATE_SPINATTACK landing breaks the block, so land in a non-spin state */
    p.jumping = 1u; p.rolling = 0u; p.spring_state = 1u; p.hurt_air = 1u;
    p.rotation = 0x20u; p.ground_mode = 1u; p.qSpeedAirX = 0x0240;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    check(p.in_air == 0u && p.jumping == 0u && p.rolling == 0u &&
          p.spring_state == 0u && p.hurt_air == 0u && p.qSpeedGround == 0x0240,
          "Z4 IA 95 cleans up player air/roll/spring/hurt state on landing");

    /* 8. EN 19 Kuraa starts at timer=0 and uses ~500f cadence */
    init_act(SN_ACT_IMZ_1, &act, &tctx, &p, &w);
    p.cam_x = 5100; p.cam_y = 1860; /* EN 19 #8 @ 5216, 1936 */
    p.qWorldX = SN_Q(5140); p.qWorldY = SN_Q(1936);
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    check(w.enemies[0].active && w.enemies[0].type == SN_ENEMY_KURAA &&
          w.enemies[0].timer == 0u,
          "Z4 EN 19 Kuraa spawns with timer=0 per SA1");
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 1u);
    check(w.enemies[0].state == 1u && w.enemies[0].timer == 0u,
          "Z4 EN 19 Kuraa enters immediate zap (state=1) on first prescaler tick");
    for (i = 0; i < 120; ++i) {
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, (sn_u8)(i + 2));
    }
    check(w.enemies[0].state == 0u && w.enemies[0].timer == 250u,
          "Z4 EN 19 Kuraa resets to timer=250 (500f cadence with 2x prescaler)");

    /* 9. Water exit does not double downward qSpeedAirY */
    init_act(SN_ACT_IMZ_1, &act, &tctx, &p, &w);
    p.underwater = 1u;
    p.in_air = 1u;
    p.qWorldX = SN_Q(500);
    p.qWorldY = SN_Q(act->water_level - 10); /* exited above water_level */
    p.qSpeedAirY = 0x0200; /* falling downward */
    sn_player_step(&p, &tctx, 0u, 0u, NULL, NULL, 0u);
    check(p.underwater == 0u && p.qSpeedAirY < 0x0300,
          "Z4 water exit does not double downward qSpeedAirY");

    /* 10. Boss 4 SnViewCam Y bias raises vy to 1676 at floor */
    init_act(SN_ACT_IMZ_2, &act, &tctx, &p, &w);
    p.cam.min_x = 8496; p.cam.max_x = 8816;
    p.cam.min_y = 1616; p.cam.max_y = 1808;
    p.cam.pan_active = 0u;
    p.cam.x = 8576;
    p.cam.y = 1648;
    sn_view_cam_reset(&vc);
    sn_view_cam_update(&vc, &p.cam, 8640, (sn_s16)(act->boss_floor_y - 14), 0u, 0u);
    check(vc.vy == 1676,
          "Z4 Boss 4 SnViewCam Y bias raises vy to 1676 at floor");

    /* 11. Boss arena max_x clamp stays inside SBZ2_PX_WIDTH (9024) and CPZ2_PX_WIDTH (7680) */
    init_act(SN_ACT_SBZ_2, &act, &tctx, &p, &w);
    p.cam_lock_active = 1u;
    p.cam_lock_x = act->boss_cam_x;
    p.cam_lock_y = act->boss_cam_y;
    p.qWorldX = SN_Q(act->coll_map->px_width + 40);
    p.qWorldY = SN_Q(act->boss_floor_y - 14);
    sn_player_step(&p, &tctx, 0u, 0u, NULL, NULL, 0u);
    check((p.qWorldX >> 8) <= (sn_s32)act->coll_map->px_width - 16,
          "Z2 SBZ2 Boss arena player max_x clamps inside SBZ2_PX_WIDTH (9024)");

    init_act(SN_ACT_CPZ_2, &act, &tctx, &p, &w);
    p.cam_lock_active = 1u;
    p.cam_lock_x = act->boss_cam_x;
    p.cam_lock_y = act->boss_cam_y;
    p.qWorldX = SN_Q(act->coll_map->px_width + 40);
    p.qWorldY = SN_Q(act->boss_floor_y - 14);
    sn_player_step(&p, &tctx, 0u, 0u, NULL, NULL, 0u);
    check((p.qWorldX >> 8) <= (sn_s32)act->coll_map->px_width - 16,
          "Z3 CPZ2 Boss arena player max_x clamps inside CPZ2_PX_WIDTH (7680)");
}

int main(void) {
    printf("=== Zone 1-4 Audit Fixes Regression Suite ===\n");
    test_z1_fixes();
    test_z2_fixes();
    test_z3_fixes();
    test_z4_fixes();
    printf("Summary: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
