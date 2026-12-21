/*
 * test_systemic_anomalies.c - Automated all-acts regression checks for:
 *   1. DV-002 SnViewCam smoothness (no 56 px 1-frame snap on turn reversal, strict box clamp)
 *   2. sn_player_add_score32 / sn_player_add_score exact arithmetic + 1UP threshold
 *   3. sn_player_clear_grinding layer restoration across jump/damage/detach
 *   4. Ring bitset capacity up to 512 rings (covers CPZ Act 2's 398 rings and future Z5+ acts)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sn_act.h"
#include "sn_boss_z3.h"
#include "sn_boss_z4.h"
#include "sn_camera.h"
#include "sn_entities.h"
#include "sn_player.h"
#include "sn_terrain.h"
#include "nghz_act1_entities.h"

static int g_fails = 0;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "[FAIL] %s (line %d)\n", (msg), __LINE__); \
        g_fails++; \
    } \
} while (0)

static void test_view_cam_smoothness(void) {
    SnCamera cam;
    SnViewCam vc;
    sn_s16 prev_vx;
    sn_s16 max_dvx = 0;
    int f;

    memset(&cam, 0, sizeof(cam));
    cam.x = 200;
    cam.y = 300;

    sn_view_cam_reset(&vc);
    sn_view_cam_update(&vc, &cam, 300, 380, 0u, 0u);
    CHECK(vc.vx >= cam.x && vc.vx <= cam.x + (SN_VIRT_W - SN_VIEW_W), "init vx inside DV-002 box");
    CHECK(vc.vy >= cam.y && vc.vy <= cam.y + (SN_VIRT_H - SN_VIEW_H), "init vy inside DV-002 box");
    prev_vx = vc.vx;

    /* Flip facing direction: must slew smoothly (+/-2 px/f), never snap 40-56 px in 1 frame */
    for (f = 0; f < 30; ++f) {
        sn_s16 dvx;
        sn_view_cam_update(&vc, &cam, 300, 380, 1u, 0u);
        dvx = (sn_s16)(vc.vx - prev_vx);
        if (dvx < 0) dvx = (sn_s16)(-dvx);
        if (dvx > max_dvx) max_dvx = dvx;
        CHECK(vc.vx >= cam.x && vc.vx <= cam.x + (SN_VIRT_W - SN_VIEW_W), "turn vx inside DV-002 box");
        CHECK(vc.vy >= cam.y && vc.vy <= cam.y + (SN_VIRT_H - SN_VIEW_H), "turn vy inside DV-002 box");
        prev_vx = vc.vx;
    }
    CHECK(max_dvx <= 4, "direction reversal slew must stay <= 4 px/frame");
    CHECK(vc.anchor_x == 100, "anchor_x should converge to 100 when facing left");
}

static void test_score_arithmetic(void) {
    SnPlayerState p;
    memset(&p, 0, sizeof(p));
    p.lives = 3u;
    p.next_1up_score = 50000UL;

    sn_player_add_score(&p, 100u);
    CHECK(p.score == 100UL, "badnik 100 pts");
    sn_player_add_score(&p, 200u);
    CHECK(p.score == 300UL, "badnik chain +200 = 300 pts");
    sn_player_add_score32(&p, 50000UL);
    CHECK(p.score == 50300UL, "time bonus +50000 = 50300 pts");
    CHECK(p.lives == 4u, "crossing 50000 awards 1UP");
    CHECK(p.next_1up_score == 100000UL, "next 1UP advances to 100000");

    sn_player_add_score32(&p, 999999UL);
    CHECK(p.score == 999999UL, "score clamps at 999999");
}

static void test_grind_rail_layer_restore(void) {
    SnPlayerState p;
    memset(&p, 0, sizeof(p));
    p.layer = 1u;
    p.grinding = 1u;
    p.layer ^= 1u; /* entered grind rail: layer 1 -> 0 */
    CHECK(p.layer == 0u, "grind rail start flips layer to 0");

    sn_player_clear_grinding(&p);
    CHECK(p.grinding == 0u && p.layer == 1u, "clear_grinding restores layer to 1");

    /* Idempotent when not grinding */
    sn_player_clear_grinding(&p);
    CHECK(p.layer == 1u, "clear_grinding is idempotent when already off rail");
}

static void test_all_acts_ring_capacity(void) {
    sn_u8 a;
    sn_u16 max_bits = (sn_u16)(SN_RING_BITS_BYTES * 8u);
    for (a = 0u; a < SN_ACT_COUNT; ++a) {
        const SnActDesc *act = sn_act_get(a);
        CHECK(act != NULL, "act descriptor present");
        if (act) {
            CHECK(act->ring_count <= max_bits, "act ring_count fits inside SN_RING_BITS_BYTES");
        }
    }
}

static void test_monitor_side_attack_break(void) {
    const SnActDesc *act = sn_act_get(SN_ACT_NGHZ_1);
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    sn_s16 mx = (sn_s16)act->item_x[0];
    sn_s16 my = (sn_s16)act->item_y[0];

    memset(&p, 0, sizeof(p));
    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);
    sn_player_init(&p, &tctx, (sn_s16)(mx + 20), (sn_s16)(my - 14));
    sn_entities_init(&w, act);

    /* Attacking (rolling/somersault) from the side at dx=+20 must break monitor 0 */
    p.rolling = 1u;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    CHECK((w.item_broken[0] & 1u) != 0u, "monitor breaks from side attack at dx=+20");
}

static void test_sbz_pipe_networks_enter_and_exit(void) {
    /* Verify both SBZ Act 1 vertical pipe entrances (ia[46] & ia[79]) enter and exit cleanly */
    static const sn_s16 k_pipes[2][3] = {
        { 5230, 456, 5540 }, /* ia[46] -> ia[51] exit near x=5544 */
        { 6770, 890, 6810 }  /* ia[79] -> ia[78] exit near x=6792 */
    };
    int k;
    const SnActDesc *act = sn_act_get(SN_ACT_SBZ_1);
    for (k = 0; k < 2; ++k) {
        SnTerrainCtx tctx;
        SnPlayerState p;
        SnEntityWorld w;
        int entered = 0;
        int exited = 0;
        int f;

        memset(&p, 0, sizeof(p));
        tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);
        sn_player_init(&p, &tctx, k_pipes[k][0], k_pipes[k][1]);
        sn_entities_init(&w, act);

        for (f = 0; f < 140; ++f) {
            sn_player_step(&p, &tctx, SN_IN_RIGHT, 0u, act->ring_x, act->ring_y, act->ring_count);
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)f);
            if (w.ride_kind == 4u) entered = 1;
            if (entered && w.ride_kind == 0u && (sn_s16)(p.qWorldX >> 8) >= k_pipes[k][2]) {
                exited = 1;
                break;
            }
        }
        CHECK(entered, "SBZ1 vertical pipe entered cleanly");
        CHECK(exited, "SBZ1 vertical pipe exited cleanly without getting stuck");
    }
}

static void test_sbz1_region_boundary_ring_collect(void) {
    /* SBZ1 ring 129 at (5832, 768) sits on y%256==0 region seam; must collect at y=750 just like GBA */
    const SnActDesc *act = sn_act_get(SN_ACT_SBZ_1);
    SnTerrainCtx tctx;
    SnPlayerState p;

    memset(&p, 0, sizeof(p));
    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);
    sn_player_init(&p, &tctx, 5832, 750);
    p.qWorldX = SN_Q(5832);
    p.qWorldY = SN_Q(750);
    sn_player_collect_rings(&p, act->ring_x, act->ring_y, act->ring_count);
    CHECK(p.ring_count >= 2u, "SBZ1 y=768 region-seam ring collects immediately at y=750");
}

static void test_all_zones_late_act_rings_and_sbz2_pipes(void) {
    /* Verify CPZ Act 2 late-act ring 397 (>352 old cap) is collectible, and SBZ2 vertical pipes enter/exit */
    {
        const SnActDesc *act = sn_act_get(SN_ACT_CPZ_2);
        SnTerrainCtx tctx;
        SnPlayerState p;
        sn_u16 last_idx = (sn_u16)(act->ring_count - 1u);
        sn_s16 rx = (sn_s16)act->ring_x[last_idx];
        sn_s16 ry = (sn_s16)act->ring_y[last_idx];

        memset(&p, 0, sizeof(p));
        tctx.map = act->coll_map;
        sn_div12_caches_clear(&tctx);
        sn_player_init(&p, &tctx, rx, (sn_s16)(ry - 8));
        p.qWorldX = SN_Q(rx);
        p.qWorldY = SN_Q(ry - 8);
        sn_player_collect_rings(&p, act->ring_x, act->ring_y, act->ring_count);
        CHECK(p.ring_count >= 1u, "CPZ2 late-act ring (>352) collects cleanly");
    }
    {
        /* SBZ Act 2 first vertical pipe entrance ia[28] at (1704, 416) -> exit ia[32] at (1792, 224) */
        const SnActDesc *act = sn_act_get(SN_ACT_SBZ_2);
        SnTerrainCtx tctx;
        SnPlayerState p;
        SnEntityWorld w;
        int entered = 0;
        int exited = 0;
        int f;

        memset(&p, 0, sizeof(p));
        tctx.map = act->coll_map;
        sn_div12_caches_clear(&tctx);
        sn_player_init(&p, &tctx, 1680, 360);
        sn_entities_init(&w, act);
        for (f = 0; f < 140; ++f) {
            sn_player_step(&p, &tctx, SN_IN_RIGHT, 0u, act->ring_x, act->ring_y, act->ring_count);
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)f);
            if (w.ride_kind == 4u) entered = 1;
            if (entered && w.ride_kind == 0u && (sn_s16)(p.qWorldX >> 8) >= 1790) {
                exited = 1;
                break;
            }
        }
        CHECK(entered, "SBZ2 vertical pipe ia[28] entered cleanly");
        CHECK(exited, "SBZ2 vertical pipe ia[28] exited cleanly");
    }
}

static void test_sbz1_crane_claw_pit_escape(void) {
    const SnActDesc *act = sn_act_get(SN_ACT_SBZ_1);
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    int f;
    int saw_claw_draw = 0;
    int grabbed = 0;
    int cleared_wall = 0;
    sn_s16 min_y = 9999;

    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);
    sn_player_init(&p, &tctx, 7800, 514);
    sn_entities_init(&w, act);
    p.in_air = 0u;
    sn_player_update_camera(&p, act->coll_map);

    /* Standing on y=528 floor: Crane Claw at (7800,352) must be visible on screen */
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    {
        sn_u8 di;
        for (di = 0u; di < w.draw_count; ++di) {
            if (w.draw_objs[di].spr_id == OBJ_SPR_SBZ_CRANE_CLAW) {
                saw_claw_draw = 1;
            }
        }
    }
    CHECK(saw_claw_draw, "SBZ1 Crane Claw (7800,352) is visible while standing on y=528 pit floor");

    /* Jump from y=528 floor: must grab Crane Claw, lift to y=408, and carry past x=7968 wall */
    for (f = 0; f < 220; ++f) {
        sn_u8 held = (f >= 2 && f <= 45) ? SN_IN_B : 0u;
        sn_u8 pressed = (f == 2) ? SN_IN_B : 0u;
        sn_s16 cur_x;
        sn_s16 cur_y;
        sn_player_step(&p, &tctx, held, pressed, act->ring_x, act->ring_y, act->ring_count);
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, (sn_u8)f);
        cur_x = (sn_s16)(p.qWorldX >> 8);
        cur_y = (sn_s16)(p.qWorldY >> 8);
        if (w.ride_kind == 3u) {
            grabbed = 1;
            if (cur_y < min_y) min_y = cur_y;
        }
        if (grabbed && w.ride_kind == 0u && cur_x >= 8030) {
            cleared_wall = 1;
            break;
        }
    }
    CHECK(grabbed, "SBZ1 Crane Claw grabbed when jumping from y=528 pit floor");
    CHECK(min_y <= 410, "SBZ1 Crane Claw lifted Sonic up to y=408 (matching GBA SA1)");
    CHECK(cleared_wall, "SBZ1 Crane Claw carried Sonic past x=7968 wall to x>=8030");
}

static void test_view_cam_look_and_boss_box(void) {
    SnCamera cam;
    SnViewCam vc;
    int f;

    memset(&cam, 0, sizeof(cam));
    cam.min_x = 0;
    cam.max_x = 4096;
    cam.min_y = 0;
    cam.max_y = 1024;
    cam.x = 400;
    cam.y = 300;

    sn_view_cam_reset(&vc);
    sn_camera_set_look_dir(0);
    sn_view_cam_update(&vc, &cam, 500, 380, 0u, 0u);
    {
        sn_s16 base_vy = vc.vy;
        for (f = 0; f < 70; ++f) {
            sn_camera_set_look_dir(-1);
            sn_view_cam_update(&vc, &cam, 500, 380, 0u, 0u);
        }
        CHECK(vc.look_y == -56, "SnViewCam hold Up reaches -56 px look_y");
        CHECK(vc.vy < base_vy - 40, "SnViewCam hold Up pans viewport upward");
        CHECK(cam.y == 300, "SnViewCam hold Up never mutates SnCamera.y");

        for (f = 0; f < 25; ++f) {
            sn_camera_set_look_dir(0);
            sn_view_cam_update(&vc, &cam, 500, 380, 0u, 0u);
        }
        CHECK(vc.look_y == 0, "SnViewCam releasing Up smoothly returns look_y to 0");

        for (f = 0; f < 70; ++f) {
            sn_camera_set_look_dir(1);
            sn_view_cam_update(&vc, &cam, 500, 380, 0u, 0u);
        }
        CHECK(vc.look_y == 56, "SnViewCam hold Down reaches +56 px look_y");
        sn_camera_set_look_dir(0);
    }

    /* Boss 3 (CPZ2) pipe chamber: Sonic clamped strictly inside pipe spawners [cx+12 .. cx+148] */
    {
        const SnActDesc *act = sn_act_get(SN_ACT_CPZ_2);
        SnTerrainCtx tctx;
        SnPlayerState p;
        SnEntityWorld w;
        SnBossZ3 b3;

        memset(&p, 0, sizeof(p));
        tctx.map = act->coll_map;
        sn_div12_caches_clear(&tctx);
        sn_player_init(&p, &tctx, 7540, 1180);
        sn_entities_init(&w, act);
        sn_boss_z3_init(&b3, act);
        p.cam.min_x = 7464;
        p.cam.max_x = 7680;
        p.cam.x = 7464;
        p.cam.y = 1040;
        p.cam.min_y = 1040;
        p.cam.max_y = 1200;
        p.cam_lock_active = 1u;
        p.cam_lock_x = 7464;
        b3.state = SN_B3_WAIT_VOLLEY;

        sn_view_cam_reset(&vc);
        /* Push Sonic far past the right pipe spawner (cx + 148 = 7612) */
        p.qWorldX = SN_Q(7664);
        p.qSpeedGround = 0x0400;
        p.qSpeedAirX = 0x0400;
        for (f = 0; f < 10; ++f) {
            sn_entities_begin_frame(&w);
            sn_boss_z3_step(&b3, &p, &w, act);
            sn_view_cam_update(&vc, &p.cam, (sn_s16)(p.qWorldX >> 8), 1180, 0u, 0u);
        }
        CHECK((sn_s16)(p.qWorldX >> 8) <= 7464 + SN_VIEW_W - 12,
              "Boss 3 player X clamp never passes right pipe spawner (cx+148)");
        CHECK((sn_s16)(p.qWorldX >> 8) >= vc.vx + 8 && (sn_s16)(p.qWorldX >> 8) <= vc.vx + SN_VIEW_W - 8,
              "Boss 3 SnViewCam keeps Sonic on-screen at right pipe clamp");

        /* Push Sonic far past the left pipe spawner (cx + 12 = 7476) */
        p.qWorldX = SN_Q(7440);
        p.qSpeedGround = -0x0400;
        p.qSpeedAirX = -0x0400;
        for (f = 0; f < 10; ++f) {
            sn_entities_begin_frame(&w);
            sn_boss_z3_step(&b3, &p, &w, act);
            sn_view_cam_update(&vc, &p.cam, (sn_s16)(p.qWorldX >> 8), 1180, 1u, 0u);
        }
        CHECK((sn_s16)(p.qWorldX >> 8) >= 7464 + 12,
              "Boss 3 player X clamp never passes left pipe spawner (cx+12)");
        CHECK(vc.vx + SN_VIEW_W <= (sn_s16)act->coll_map->px_width,
              "Boss 3 SnViewCam never exceeds map right edge");
    }
}

static void test_boss4_draw_and_breathing(void) {
    const SnActDesc *act = sn_act_get(SN_ACT_IMZ_2);
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    SnBossZ4 b4;
    SnViewCam vc;
    int f;
    int face_idx = -1;
    int body_idx = -1;
    int icicle_idx = -1;
    sn_u8 di;

    memset(&p, 0, sizeof(p));
    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);
    sn_player_init(&p, &tctx, 8600, 1770);
    p.water_level = act->water_level;
    sn_entities_init(&w, act);
    sn_boss_z4_init(&b4, act);

    /* Trigger Boss 4 intro (cam.x >= 8448, origin 8816,1616) and verify Egg Spider is framed */
    p.qWorldX = SN_Q(8600);
    p.qWorldY = SN_Q(1778);
    sn_player_update_camera(&p, act->coll_map);
    sn_view_cam_reset(&vc);
    for (f = 0; f < 200; ++f) {
        sn_entities_begin_frame(&w);
        sn_boss_z4_step(&b4, &p, &w, act);
        sn_player_update_camera(&p, act->coll_map);
        sn_view_cam_update(&vc, &p.cam, (sn_s16)(p.qWorldX >> 8), (sn_s16)(p.qWorldY >> 8), 0u, 0u);
    }
    CHECK(b4.state != SN_B4_IDLE, "Boss 4 activates in IMZ2 boss chamber");
    {
        sn_s16 ey = (sn_s16)(b4.qy >> 8);
        CHECK(ey >= vc.vy - 16 && ey <= vc.vy + SN_VIEW_H,
              "Boss 4 Egg Spider is framed inside 160x120 SnViewCam during intro");
    }

    /* Force active icicle alongside spider to verify OAM draw order: face < body < icicle */
    b4.state = SN_B4_WALK;
    b4.ic_active[0] = 1u;
    b4.ic_x[0] = (sn_s16)(b4.qx >> 8);
    b4.ic_qy[0] = SN_Q(1700);
    b4.ic_qvy[0] = 0;
    sn_entities_begin_frame(&w);
    sn_boss_z4_step(&b4, &p, &w, act);
    for (di = 0u; di < w.draw_count; ++di) {
        sn_u8 sid = w.draw_objs[di].spr_id;
        if (face_idx < 0 && (sid == OBJ_SPR_BOSS4_EGGMAN || sid == OBJ_SPR_BOSS4_EGG_LAUGH || sid == OBJ_SPR_BOSS4_EGG_HURT)) {
            face_idx = (int)di;
        }
        if (body_idx < 0 && (sid == OBJ_SPR_BOSS4_BODY || sid == OBJ_SPR_BOSS4_WALK0 || sid == OBJ_SPR_BOSS4_WALK1 || sid == OBJ_SPR_BOSS4_SHAKE)) {
            body_idx = (int)di;
        }
        if (icicle_idx < 0 && sid == OBJ_SPR_BOSS4_ICICLE) {
            icicle_idx = (int)di;
        }
    }
    CHECK(face_idx >= 0 && body_idx >= 0, "Boss 4 emits both Eggman face and spider body sprites");
    CHECK(face_idx < body_idx, "Boss 4 emits Eggman face before spider body (K2GE OAM priority)");
    CHECK(icicle_idx < 0 || body_idx < icicle_idx, "Boss 4 emits spider before icicle sprites");

    /* Battle visibility: with Sonic standing on floor y=1792, Egg Spider stays clearly on-screen */
    b4.state = SN_B4_WALK;
    p.cutscene_lock = 0u;
    p.qWorldX = SN_Q(8600);
    p.qWorldY = SN_Q(1778);
    p.in_air = 0u;
    for (f = 0; f < 30; ++f) {
        sn_entities_begin_frame(&w);
        sn_boss_z4_step(&b4, &p, &w, act);
        sn_player_update_camera(&p, act->coll_map);
        sn_view_cam_update(&vc, &p.cam, (sn_s16)(p.qWorldX >> 8), (sn_s16)(p.qWorldY >> 8), 0u, 0u);
    }
    {
        sn_s16 ey = (sn_s16)(b4.qy >> 8);
        CHECK(ey >= vc.vy && ey <= vc.vy + SN_VIEW_H - 16,
              "Boss 4 Egg Spider stays visible inside 160x120 SnViewCam during battle");
    }

    /* Sinking icicle standing & jump: sn_player_step -> sn_boss_z4_step -> sn_entities_step */
    {
        int stayed_grounded = 1;
        int jumped_cleanly = 0;
        b4.state = SN_B4_WALK;
        b4.ic_active[0] = 1u;
        b4.ic_x[0] = 8600;
        b4.ic_qy[0] = SN_Q(1700);
        b4.ic_qvy[0] = 0x0040;
        p.cutscene_lock = 0u;
        p.water_level = 1664;
        p.underwater = 1u;
        p.qWorldX = SN_Q(8600);
        p.qWorldY = SN_Q(1700 - 10 - p.off_y);
        p.qSpeedGround = 0;
        p.qSpeedAirX = 0;
        p.qSpeedAirY = 0;
        p.in_air = 0u;
        p.on_platform = 2u;

        for (f = 0; f < 10; ++f) {
            sn_player_step(&p, &tctx, 0u, 0u, NULL, NULL, 0u);
            sn_entities_begin_frame(&w);
            sn_boss_z4_step(&b4, &p, &w, act);
            sn_entities_step(&w, &p, &tctx, (sn_u8)f);
            if (p.in_air != 0u) stayed_grounded = 0;
        }
        CHECK(stayed_grounded, "Boss 4 sinking icicle keeps Sonic grounded (in_air == 0) across full frame order");

        /* Jump off the sinking icicle cleanly */
        sn_player_step(&p, &tctx, SN_IN_B, SN_IN_B, NULL, NULL, 0u);
        sn_entities_begin_frame(&w);
        sn_boss_z4_step(&b4, &p, &w, act);
        sn_entities_step(&w, &p, &tctx, 10u);
        if (p.in_air == 1u && p.qSpeedAirY < -0x0200) {
            jumped_cleanly = 1;
        }
        CHECK(jumped_cleanly, "Sonic can jump cleanly off a sinking Boss 4 icicle");
    }

    /* Breathing test: jumping off underwater icicle at y=1688 breaks water_level=1664 and resets air_timer */
    p.cutscene_lock = 0u;
    p.water_level = 1664;
    p.qWorldX = SN_Q(8600);
    p.qWorldY = SN_Q(1688);
    p.in_air = 0u;
    p.underwater = 1u;
    p.air_timer = 900u;
    p.qSpeedGround = 0;
    p.qSpeedAirX = 0;
    p.qSpeedAirY = 0;
    {
        int breathed = 0;
        for (f = 0; f < 40; ++f) {
            sn_u8 held = (f < 25) ? SN_IN_B : 0u;
            sn_u8 pressed = (f == 0) ? SN_IN_B : 0u;
            sn_player_step(&p, &tctx, held, pressed, NULL, NULL, 0u);
            if (p.air_timer == 0u && (sn_s16)(p.qWorldY >> 8) < 1664) {
                breathed = 1;
                break;
            }
        }
        CHECK(breathed, "Boss 4 underwater jump from icicle (y=1688) breaks water_level=1664 and resets air_timer");
    }
}

static void test_cpz_rod_and_tri_bumper(void) {
    /* 1. CPZ1 ia[25] SN_IA_RED_FLAG at (1336, 1392), d1=0 (launch right) */
    {
        const SnActDesc *act = sn_act_get(SN_ACT_CPZ_1);
        SnTerrainCtx tctx;
        SnPlayerState p;
        SnEntityWorld w;
        int grabbed = 0;
        int launched = 0;
        int f;

        memset(&p, 0, sizeof(p));
        tctx.map = act->coll_map;
        sn_div12_caches_clear(&tctx);
        sn_player_init(&p, &tctx, 1332, 1384);
        sn_entities_init(&w, act);
        p.qWorldX = SN_Q(1332);
        p.qWorldY = SN_Q(1384);
        p.in_air = 0u;
        p.facing_left = 0u;
        p.qSpeedGround = 0x0400;
        p.cam_x = 1220;
        p.cam_y = 1310;

        for (f = 0; f < 24; ++f) {
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)f);
            if (w.ride_kind == 13u) grabbed = 1;
            if (grabbed && w.ride_kind == 0u && (p.qSpeedGround >= 0x0A00 || p.qSpeedAirX >= 0x0A00)) {
                launched = 1;
                break;
            }
        }
        CHECK(grabbed, "CPZ1 red flag / orange rod (IA 42) grabs Sonic when running past");
        CHECK(launched, "CPZ1 red flag / orange rod launches Sonic at +Q(10.5) after spin");
    }

    /* 2. CPZ2 ia[27] SN_IA_BUMPER_TRI_BIG at (1152, 1152), d0=0, d1=0 */
    {
        const SnActDesc *act = sn_act_get(SN_ACT_CPZ_2);
        SnTerrainCtx tctx;
        SnPlayerState p;
        SnEntityWorld w;

        memset(&p, 0, sizeof(p));
        tctx.map = act->coll_map;
        sn_div12_caches_clear(&tctx);
        sn_player_init(&p, &tctx, 1140, 1148);
        sn_entities_init(&w, act);
        p.qWorldX = SN_Q(1140);
        p.qWorldY = SN_Q(1148);
        p.in_air = 1u;
        p.qSpeedAirX = 0x0200;
        p.qSpeedAirY = 0x0100;
        p.cam_x = 1040;
        p.cam_y = 1080;

        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, 0u);
        CHECK(p.score >= 10UL && (p.qSpeedAirX != 0x0200 || p.qSpeedAirY != 0x0100),
              "CPZ2 triangle bumper (IA 53) bounces Sonic cleanly and awards +10 score");
    }
}

static void test_imz_bubbles_and_diag_spring(void) {
    /* 1. IMZ1 ia[29] SN_IA_AIR_BUBBLES at (3776, 1728): slot recycling when SN_MAX_PLATS is full */
    {
        const SnActDesc *act = sn_act_get(SN_ACT_IMZ_1);
        SnTerrainCtx tctx;
        SnPlayerState p;
        SnEntityWorld w;
        sn_u8 i;
        int f;
        int saw_bubble = 0;

        memset(&p, 0, sizeof(p));
        tctx.map = act->coll_map;
        sn_div12_caches_clear(&tctx);
        sn_player_init(&p, &tctx, 3776, 1720);
        sn_entities_init(&w, act);

        /* Pre-fill all SN_MAX_PLATS with far-away entries */
        for (i = 0u; i < SN_MAX_PLATS; ++i) {
            w.plats[i].active = 1u;
            w.plats[i].ia_idx = (sn_u16)i;
            w.plats[i].state = 0u;
            w.plats[i].timer = 0u;
            w.plats[i].fall_y = 0;
        }

        p.qWorldX = SN_Q(3776);
        p.qWorldY = SN_Q(1720);
        p.cam_x = 3660;
        p.cam_y = 1640;
        p.water_level = act->water_level;
        p.underwater = 1u;

        for (f = 0; f < 160; ++f) {
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)f);
            for (i = 0u; i < SN_MAX_PLATS; ++i) {
                if (w.plats[i].active && w.plats[i].ia_idx == 29u) {
                    saw_bubble = 1;
                }
            }
        }
        CHECK(saw_bubble, "IMZ1 air bubbles (IA 94) recycle far-off platform slot and keep spawning");
    }

    /* 2. IMZ1 ia[25] SN_IA_SPRING_BIG_UPRIGHT at (3552, 1016): upper hitbox triggers cleanly */
    {
        const SnActDesc *act = sn_act_get(SN_ACT_IMZ_1);
        SnTerrainCtx tctx;
        SnPlayerState p;
        SnEntityWorld w;

        memset(&p, 0, sizeof(p));
        tctx.map = act->coll_map;
        sn_div12_caches_clear(&tctx);
        sn_player_init(&p, &tctx, 3552, 998);
        sn_entities_init(&w, act);
        p.qWorldX = SN_Q(3552);
        p.qWorldY = SN_Q(998);
        p.in_air = 1u;
        p.qSpeedAirX = 0x0200;
        p.qSpeedAirY = 0x0100;
        p.cam_x = 3440;
        p.cam_y = 940;

        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, 0u);
        CHECK(p.qSpeedAirY <= -0x0400 && p.qSpeedAirX >= 0x0400,
              "IMZ1 diagonal snow-cliff spring (IA 13) launches Sonic at upper hitbox y=iy-18");
    }
}

static void test_steep_slope_facing_anim(void) {
    const SnActDesc *act = sn_act_get(SN_ACT_CPZ_1);
    SnTerrainCtx tctx;
    SnPlayerState p;

    memset(&p, 0, sizeof(p));
    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);
    sn_player_init(&p, &tctx, act->spawn_x, act->spawn_y);

    /* Steep downhill slope (ground_mode=1, rot=0x26): must NOT use 90-deg WALL_RUN frames */
    p.in_air = 0u;
    p.rolling = 0u;
    p.ground_mode = 1u;
    p.rotation = 0x26u;
    p.qSpeedGround = 0x0500;
    sn_player_step(&p, &tctx, SN_IN_RIGHT, 0u, NULL, NULL, 0u);
    CHECK(p.anim_frame < SN_FRAME_WALL_RUN0 || p.anim_frame > (SN_FRAME_WALL_RUN0 + 3u),
          "Steep slope rot=0x26 does not emit backwards 90-deg WALL_RUN frame");

    /* Steep uphill/downhill slope (ground_mode=3, rot=0xD8): must NOT use WALL_RUN frames */
    p.in_air = 0u;
    p.rolling = 0u;
    p.ground_mode = 3u;
    p.rotation = 0xD8u;
    p.qSpeedGround = 0x0500;
    sn_player_step(&p, &tctx, SN_IN_RIGHT, 0u, NULL, NULL, 0u);
    CHECK(p.anim_frame < SN_FRAME_WALL_RUN0 || p.anim_frame > (SN_FRAME_WALL_RUN0 + 3u),
          "Steep slope rot=0xD8 does not emit backwards 90-deg WALL_RUN frame");
}

static void test_imz2_rising_ice_platform_ground_and_jump(void) {
    /* IMZ2 ia[127] SN_IA_UNDERWATER_LAVA_PLAT (ID 98) at (6216, 1824) */
    const SnActDesc *act = sn_act_get(SN_ACT_IMZ_2);
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    int f;
    int grounded_frames = 0;
    int jumped_cleanly = 0;

    memset(&p, 0, sizeof(p));
    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);
    sn_player_init(&p, &tctx, 6216, 1796);
    sn_entities_init(&w, act);
    p.water_level = act->water_level;
    p.qWorldX = SN_Q(6216);
    p.qWorldY = SN_Q(1800);
    p.in_air = 1u;
    p.qSpeedAirX = 0;
    p.qSpeedAirY = 0x0100;
    p.cam_x = 6100;
    p.cam_y = 1740;

    /* Land on center of rising ice platform and verify Sonic stays grounded */
    for (f = 0; f < 25; ++f) {
        sn_player_step(&p, &tctx, 0u, 0u, NULL, NULL, 0u);
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, (sn_u8)f);
        if (p.on_platform == 1u && p.in_air == 0u) {
            grounded_frames++;
        }
    }
    CHECK(grounded_frames >= 10 && p.in_air == 0u && p.on_platform == 1u,
          "Z4 rising ice platform keeps Sonic grounded (in_air == 0) at center");

    /* Jump cleanly from center of rising ice platform */
    sn_player_step(&p, &tctx, SN_IN_B, SN_IN_B, NULL, NULL, 0u);
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 25u);
    if (p.in_air == 1u && p.qSpeedAirY <= -0x0280) {
        jumped_cleanly = 1;
    }
    CHECK(jumped_cleanly, "Sonic jumps cleanly from center of Z4 rising ice platform");
}

static void test_cpz_pinball_flipper_launch(void) {
    /* CPZ1 ia[16] SN_IA_FLIPPER (ID 54) at (1144, 568), d0=0 (flip=1, extends left) */
    const SnActDesc *act = sn_act_get(SN_ACT_CPZ_1);
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    int f;
    int rode_flipper = 0;
    int strong_launch = 0;

    memset(&p, 0, sizeof(p));
    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);
    sn_player_init(&p, &tctx, 1124, 550);
    sn_entities_init(&w, act);
    p.qWorldX = SN_Q(1124);
    p.qWorldY = SN_Q(550);
    p.in_air = 1u;
    p.qSpeedAirX = 0;
    p.qSpeedAirY = 0x0180;
    p.cam_x = 1040;
    p.cam_y = 490;

    for (f = 0; f < 16; ++f) {
        sn_player_step(&p, &tctx, 0u, 0u, NULL, NULL, 0u);
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, (sn_u8)f);
        if (w.ride_kind == 14u) {
            rode_flipper = 1;
            break;
        }
    }
    CHECK(rode_flipper, "CPZ1 pinball flipper (IA 54) catches Sonic in ride_kind 14");

    /* Press Jump on the flipper: must launch with SA1 flipper velocity (stronger than -0x0640 normal jump) */
    sn_player_step(&p, &tctx, SN_IN_B, SN_IN_B, NULL, NULL, 0u);
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 20u);
    if (p.in_air == 1u && p.qSpeedAirY <= -0x07C0 && p.jumping == 0u) {
        strong_launch = 1;
    }
    CHECK(strong_launch, "CPZ1 pinball flipper launches Sonic with strong SA1 velocity (<= -0x07C0, no jump-cut)");
}

static void test_sbz1_hooks_hang_pose_and_momentum(void) {
    const SnActDesc *act = sn_act_get(SN_ACT_SBZ_1);
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    int f;

    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);

    /* 1. First hook: SBZ1 idx=0 pos=(288, 96) d0=1 -> hanging pose (SN_FRAME_HANG0/1), not running */
    {
        int grabbed = 0;
        int all_hang_pose = 1;
        sn_player_init(&p, &tctx, 288, 128);
        p.qSpeedGround = 0x0300;
        sn_entities_init(&w, act);
        for (f = 0; f < 40; ++f) {
            sn_player_step(&p, &tctx, 0u, 0u, NULL, NULL, 0u);
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)f);
            if (w.ride_kind == 1u) {
                grabbed = 1;
                if (p.anim_frame != SN_FRAME_HANG0 && p.anim_frame != SN_FRAME_HANG1) {
                    all_hang_pose = 0;
                }
            }
        }
        CHECK(grabbed && all_hang_pose,
              "SBZ1 first hook puts Sonic in hanging pose (SN_FRAME_HANG0/1, not running)");
    }

    /* 2. Second hook: SBZ1 idx=1 pos=(768, 480) d0=0 -> faster entry travels further left */
    {
        sn_s16 min_x_slow = 9999;
        sn_s16 min_x_fast = 9999;

        sn_player_init(&p, &tctx, 768, 512);
        p.qSpeedGround = 0x0100;
        sn_entities_init(&w, act);
        for (f = 0; f < 260; ++f) {
            sn_player_step(&p, &tctx, 0u, 0u, NULL, NULL, 0u);
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)f);
            if (w.ride_kind == 6u) {
                sn_s16 cx = (sn_s16)(p.qWorldX >> 8);
                if (cx < min_x_slow) min_x_slow = cx;
            }
        }

        sn_player_init(&p, &tctx, 768, 512);
        p.qSpeedGround = 0x0500;
        sn_entities_init(&w, act);
        for (f = 0; f < 300; ++f) {
            sn_player_step(&p, &tctx, 0u, 0u, NULL, NULL, 0u);
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)f);
            if (w.ride_kind == 6u) {
                sn_s16 cx = (sn_s16)(p.qWorldX >> 8);
                if (cx < min_x_fast) min_x_fast = cx;
            }
        }
        CHECK(min_x_fast < min_x_slow - 20,
              "SBZ1 second hook travels further left with higher entry speed");
    }
}

static void test_sonic_idle_wait_timer(void) {
    const SnActDesc *act = sn_act_get(SN_ACT_NGHZ_1);
    SnTerrainCtx tctx;
    SnPlayerState p;
    int f;

    memset(&p, 0, sizeof(p));
    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);
    sn_player_init(&p, &tctx, act->spawn_x, act->spawn_y);

    /* Must stay in normal SN_FRAME_IDLE past the old 140f/176f thresholds up to 350f */
    for (f = 0; f < 350; ++f) {
        sn_player_step(&p, &tctx, 0u, 0u, NULL, NULL, 0u);
    }
    CHECK(p.anim_frame == SN_FRAME_IDLE,
          "Sonic stays in normal idle stance at 350 frames (SA1 wait is 360f)");

    /* Enter SN_FRAME_IDLE_EXCL at 360 frames (6.0s) */
    for (f = 0; f < 15; ++f) {
        sn_player_step(&p, &tctx, 0u, 0u, NULL, NULL, 0u);
    }
    CHECK(p.anim_frame == SN_FRAME_IDLE_EXCL,
          "Sonic enters impatient '!' waiting stance at 360+ frames");

    /* Enter foot-tap animation at 396+ frames */
    for (f = 0; f < 40; ++f) {
        sn_player_step(&p, &tctx, 0u, 0u, NULL, NULL, 0u);
    }
    CHECK(p.anim_frame == SN_FRAME_IDLE_TAP0 || p.anim_frame == SN_FRAME_IDLE_TAP1,
          "Sonic enters impatient foot-tap stance at 396+ frames");

    /* Input resets idle_timer back to 0 */
    sn_player_step(&p, &tctx, SN_IN_DOWN, SN_IN_DOWN, NULL, NULL, 0u);
    CHECK(p.idle_timer == 0u, "Button input resets idle_timer to 0");
}

int main(void) {
    test_view_cam_smoothness();
    test_score_arithmetic();
    test_grind_rail_layer_restore();
    test_all_acts_ring_capacity();
    test_monitor_side_attack_break();
    test_sbz_pipe_networks_enter_and_exit();
    test_sbz1_region_boundary_ring_collect();
    test_all_zones_late_act_rings_and_sbz2_pipes();
    test_sbz1_crane_claw_pit_escape();
    test_view_cam_look_and_boss_box();
    test_boss4_draw_and_breathing();
    test_cpz_rod_and_tri_bumper();
    test_imz_bubbles_and_diag_spring();
    test_steep_slope_facing_anim();
    test_imz2_rising_ice_platform_ground_and_jump();
    test_cpz_pinball_flipper_launch();
    test_sbz1_hooks_hang_pose_and_momentum();
    test_sonic_idle_wait_timer();

    if (g_fails > 0) {
        fprintf(stderr, "test_systemic_anomalies: %d failure(s)\n", g_fails);
        return 1;
    }
    printf("test_systemic_anomalies: PASS\n");
    return 0;
}
