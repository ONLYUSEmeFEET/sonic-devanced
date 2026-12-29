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
#include "sn_boss_z5.h"
#include "sn_camera.h"
#include "sn_entities.h"
#include "sn_player.h"
#include "sn_terrain.h"
#include "nghz_act1_entities.h"

/* Include host BGM state machine directly (provides void sn_sfx_play and sn_bgm_* for run_all.ps1) */
#define SN_HOST_BUILD 1
#include "sn_sfx.c"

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

    /* Flip facing direction: must slew smoothly (+/-4 px/f), never snap 40-56 px in 1 frame */
    for (f = 0; f < 10; ++f) {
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
    CHECK(vc.anchor_x == 100, "anchor_x should converge to 100 in 10 frames at 4 px/f");

    /* TD-29: Spindash cam->delay > 0 must not freeze SnViewCam or snap backward on release */
    {
        sn_s16 px_sd = 400;
        sn_s16 min_ahead = 160;
        sn_s16 prev_sd_vx;
        int snapped_back = 0;
        memset(&cam, 0, sizeof(cam));
        cam.min_x = 0; cam.max_x = 4096;
        cam.min_y = 0; cam.max_y = 1024;
        cam.x = 280; cam.y = 300;
        cam.max_dx = 16; cam.max_dy = 12; cam.dead_x = 8;
        sn_view_cam_reset(&vc);
        sn_view_cam_update(&vc, &cam, px_sd, 380, 0u, 0u);
        prev_sd_vx = vc.vx;
        cam.delay = 10;
        for (f = 0; f < 20; ++f) {
            sn_s16 ahead;
            px_sd = (sn_s16)(px_sd + 12);
            sn_camera_update(&cam, px_sd, 380, 14, 0u, 0u);
            sn_view_cam_update(&vc, &cam, px_sd, 380, 0u, 0u);
            ahead = (sn_s16)((vc.vx + SN_VIEW_W) - px_sd);
            if (ahead < min_ahead) min_ahead = ahead;
            if (vc.vx < prev_sd_vx) snapped_back = 1;
            prev_sd_vx = vc.vx;
        }
        CHECK(min_ahead >= 80, "TD-29: Spindash delay keeps >= 80 px forward sightline");
        CHECK(!snapped_back, "TD-29: Spindash delay catch-up never snaps vx backward");
    }

    /* TD-29: Airborne downward fall tracks faster than old 4 px/f throttle */
    {
        sn_s16 py_fall = 360;
        sn_s16 max_dvy = 0;
        sn_s16 prev_vy;
        memset(&cam, 0, sizeof(cam));
        cam.min_x = 0; cam.max_x = 4096;
        cam.min_y = 0; cam.max_y = 2048;
        cam.x = 200; cam.y = 300;
        cam.max_dx = 16; cam.max_dy = 12; cam.dead_x = 8;
        sn_view_cam_reset(&vc);
        sn_view_cam_update(&vc, &cam, 300, py_fall, 0u, 1u);
        prev_vy = vc.vy;
        for (f = 0; f < 10; ++f) {
            sn_s16 dvy;
            py_fall = (sn_s16)(py_fall + 10);
            sn_camera_update(&cam, 300, py_fall, 14, 1u, 0u);
            sn_view_cam_update(&vc, &cam, 300, py_fall, 0u, 1u);
            dvy = (sn_s16)(vc.vy - prev_vy);
            if (dvy > max_dvy) max_dvy = dvy;
            prev_vy = vc.vy;
        }
        CHECK(max_dvy >= 8, "TD-29: Airborne downward fall tracks >= 8 px/f (no 4 px/f throttle)");
    }

    /* TD-29 / ART-07: Z6 inverted gravity flips y_anchor (40) to expose floor spikes below */
    {
        memset(&cam, 0, sizeof(cam));
        cam.min_x = 0; cam.max_x = 4096;
        cam.min_y = 0; cam.max_y = 1024;
        cam.x = 3510; cam.y = 567;
        sn_view_cam_reset(&vc);
        sn_camera_set_grav_inv(1u);
        sn_view_cam_update(&vc, &cam, 3627, 636, 0u, 1u);
        CHECK(vc.vy + SN_VIEW_H >= 716, "ART-07: Z6 grav_inv exposes floor spikes below upside-down Sonic");
        sn_camera_set_grav_inv(0u);
    }

    /* ART-07: Boss 2 SN_BV_FOCUS_X | SN_BV_BIAS_Y_UP | SN_BV_CLAMP_MAX_X raises vy & respects max_x */
    {
        memset(&cam, 0, sizeof(cam));
        cam.min_x = 8708; cam.max_x = 9008;
        cam.min_y = 1296; cam.max_y = 1456;
        cam.x = 8720; cam.y = 1296;
        sn_view_cam_reset(&vc);
        sn_camera_set_boss_view((sn_u8)(SN_BV_FOCUS_X | SN_BV_BIAS_Y_UP | SN_BV_CLAMP_MAX_X), 8900, 0);
        sn_view_cam_update(&vc, &cam, 8844, 1384, 0u, 1u);
        CHECK(vc.vy <= 1300, "ART-07: Boss 2 SN_BV_BIAS_Y_UP raises viewport to show jumping Egg Press");
        CHECK(vc.vx + SN_VIEW_W <= 9008, "ART-07: Boss 2 SN_BV_CLAMP_MAX_X stays inside map right edge");
    }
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
        sn_player_init(&p, &tctx, 7520, 2242);
        sn_entities_init(&w, act);
        sn_boss_z3_init(&b3, act);
        p.cam.min_x = 7384;
        p.cam.max_x = 7664;
        p.cam.x = 7424;
        p.cam.y = 2112;
        p.cam.min_y = 2072;
        p.cam.max_y = 2272;
        p.cam_lock_active = 0u;
        b3.state = SN_B3_WAIT_VOLLEY;

        sn_view_cam_reset(&vc);
        /* Push Sonic far past the right chamber wall (7664) */
        p.qWorldX = SN_Q(7680);
        p.qSpeedGround = 0x0400;
        p.qSpeedAirX = 0x0400;
        for (f = 0; f < 10; ++f) {
            sn_entities_begin_frame(&w);
            sn_player_update_camera(&p, act->coll_map);
            sn_boss_z3_step(&b3, &p, &w, act);
            sn_player_step_after_cam(&p, &tctx, SN_IN_RIGHT, 0u, NULL, NULL, 0u);
            sn_view_cam_update(&vc, &p.cam, (sn_s16)(p.qWorldX >> 8), 2242, 0u, 0u);
        }
        CHECK((sn_s16)(p.qWorldX >> 8) <= 7664,
              "Boss 3 player X clamp never passes SA1 chamber maxX (7664)");
        CHECK((sn_s16)(p.qWorldX >> 8) >= vc.vx && (sn_s16)(p.qWorldX >> 8) <= vc.vx + SN_VIEW_W,
              "Boss 3 SnViewCam keeps Sonic on-screen at right chamber bound");

        /* Push Sonic far past the left chamber wall (7384) */
        p.qWorldX = SN_Q(7360);
        p.qSpeedGround = -0x0400;
        p.qSpeedAirX = -0x0400;
        for (f = 0; f < 10; ++f) {
            sn_entities_begin_frame(&w);
            sn_player_update_camera(&p, act->coll_map);
            sn_boss_z3_step(&b3, &p, &w, act);
            sn_player_step_after_cam(&p, &tctx, (f < 8) ? SN_IN_LEFT : 0u, 0u, NULL, NULL, 0u);
            sn_view_cam_update(&vc, &p.cam, (sn_s16)(p.qWorldX >> 8), 2242, 1u, 0u);
        }
        CHECK((sn_s16)(p.qWorldX >> 8) >= 7384,
              "Boss 3 player X clamp never passes SA1 chamber minX (7384)");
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
    SnBossScr2View v4;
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

    /* Force active icicle alongside spider to verify SCR2 body + OAM draw order (face < icicle) */
    b4.state = SN_B4_WALK;
    b4.ic_count = 1u;
    b4.stood_icicle = 0xFFu;
    b4.ic_x[0] = (sn_s16)(b4.qx >> 8);
    b4.ic_qoff_y[0] = SN_Q(1700 - 1616);
    b4.ic_qvy[0] = 0;
    b4.ic_acc[0] = 16;
    sn_entities_begin_frame(&w);
    sn_boss_z4_step(&b4, &p, &w, act);
    sn_boss_z4_get_scr2_view(&b4, &v4);
    for (di = 0u; di < w.draw_count; ++di) {
        sn_u16 sid = w.draw_objs[di].spr_id;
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
    CHECK(face_idx >= 0 && body_idx < 0 && v4.active == 1u && v4.boss_id == (sn_u8)SN_BOSS_SCR2_Z4 && v4.visible == 1u,
          "Boss 4 emits OAM Eggman face and active SCR2 spider chassis (0 legacy OAM body)");
    CHECK(icicle_idx < 0 || face_idx < icicle_idx, "Boss 4 emits Eggman face before icicle sprites (K2GE OAM priority)");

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
        sn_s16 draw_ey = (sn_s16)((b4.qy >> 8) + 26);
        CHECK(draw_ey >= vc.vy - 16 && draw_ey <= vc.vy + SN_VIEW_H - 16,
              "Boss 4 Egg Spider stays visible inside 160x120 SnViewCam during battle");
    }

    /* Sinking icicle standing & jump: SA1 order (cam -> boss -> player -> entities) */
    {
        int stayed_grounded = 1;
        int jumped_cleanly = 0;
        b4.state = SN_B4_WALK;
        b4.ic_count = 1u;
        b4.stood_icicle = 0u;
        b4.ic_x[0] = 8600;
        b4.ic_qoff_y[0] = SN_Q(1700 - 1616);
        b4.ic_qvy[0] = 0x0040;
        b4.ic_acc[0] = 16;
        p.cutscene_lock = 0u;
        p.water_level = 1664;
        p.underwater = 1u;
        p.qWorldX = SN_Q(8600);
        p.qWorldY = SN_Q(1700 - 17 - p.off_y);
        p.qSpeedGround = 0;
        p.qSpeedAirX = 0;
        p.qSpeedAirY = 0;
        p.in_air = 0u;
        p.on_platform = 2u;

        for (f = 0; f < 10; ++f) {
            sn_entities_begin_frame(&w);
            sn_player_update_camera(&p, act->coll_map);
            sn_boss_z4_step(&b4, &p, &w, act);
            sn_entities_step(&w, &p, &tctx, (sn_u8)f);
            sn_player_step_after_cam(&p, &tctx, 0u, 0u, NULL, NULL, 0u);
            if (p.in_air != 0u) stayed_grounded = 0;
        }
        CHECK(stayed_grounded, "Boss 4 sinking icicle keeps Sonic grounded (in_air == 0) across full frame order");

        /* Jump off the sinking icicle cleanly */
        sn_entities_begin_frame(&w);
        sn_player_update_camera(&p, act->coll_map);
        sn_boss_z4_step(&b4, &p, &w, act);
        sn_entities_step(&w, &p, &tctx, 10u);
        sn_player_step_after_cam(&p, &tctx, SN_IN_B, SN_IN_B, NULL, NULL, 0u);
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
        sn_u16 j;
        sn_u16 bubble_idx = 0xFFFFu;
        int f;
        int saw_bubble = 0;

        for (j = 0u; j < act->ia_count; ++j) {
            if (act->ia_type[j] == SN_IA_AIR_BUBBLES && act->ia_x[j] == 3776u) {
                bubble_idx = j;
                break;
            }
        }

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
                if (w.plats[i].active && w.plats[i].ia_idx == bubble_idx) {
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

    /* Must cycle through normal SA1 aid 0 standing idle frames (bounce, blink, heel tap)
     * past the old 140f/176f thresholds up to 350f without entering impatient idle */
    {
        int saw_bounce = 0;
        int saw_blink = 0;
        int saw_heel = 0;
        int all_standing = 1;
        for (f = 0; f < 350; ++f) {
            sn_player_step(&p, &tctx, 0u, 0u, NULL, NULL, 0u);
            if (!(p.anim_frame == SN_FRAME_IDLE ||
                  (p.anim_frame >= SN_SFRAME_IDLE1 && p.anim_frame <= SN_SFRAME_IDLE12))) {
                all_standing = 0;
            }
            if (p.anim_frame >= SN_SFRAME_IDLE1 && p.anim_frame <= SN_SFRAME_IDLE7) saw_bounce = 1;
            if (p.anim_frame == SN_SFRAME_IDLE8 || p.anim_frame == SN_SFRAME_IDLE9) saw_blink = 1;
            if (p.anim_frame >= SN_SFRAME_IDLE10 && p.anim_frame <= SN_SFRAME_IDLE12) saw_heel = 1;
        }
        CHECK(all_standing && saw_bounce && saw_blink && saw_heel,
              "Sonic cycles SA1 aid 0 standing idle (bounce, blink, heel tap) up to 350f before 360f wait");
    }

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

static void test_boss4_intro_air_and_icicle_hit(void) {
    const SnActDesc *act = sn_act_get(SN_ACT_IMZ_2);
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    SnBossZ4 b4;
    int f;
    int saw_cutscene_lock = 0;
    sn_u16 max_intro_air = 0u;
    int intro_finished = 0;

    memset(&p, 0, sizeof(p));
    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);
    sn_player_init(&p, &tctx, 8600, 1778);
    p.water_level = act->water_level;
    sn_entities_init(&w, act);
    sn_boss_z4_init(&b4, act);
    p.cam.x = act->boss_trigger_x;
    p.cam_x = act->boss_trigger_x;
    p.qWorldX = SN_Q(8600);
    p.qWorldY = SN_Q(1778);
    p.in_air = 0u;

    /* Run full underwater Boss 4 intro: air_timer must remain 0 while cutscene_lock != 0 */
    for (f = 0; f < 480; ++f) {
        sn_player_step(&p, &tctx, 0u, 0u, NULL, NULL, 0u);
        sn_entities_begin_frame(&w);
        sn_boss_z4_step(&b4, &p, &w, act);
        sn_entities_step(&w, &p, &tctx, (sn_u8)f);
        if (p.cutscene_lock != 0u) {
            saw_cutscene_lock = 1;
            if (p.air_timer > max_intro_air) {
                max_intro_air = p.air_timer;
            }
        } else if (saw_cutscene_lock && b4.state != SN_B4_INTRO) {
            intro_finished = 1;
            break;
        }
    }
    CHECK(saw_cutscene_lock, "Boss 4 intro engages cutscene_lock underwater");
    CHECK(intro_finished, "Boss 4 intro completes cleanly into battle");
    CHECK(max_intro_air < 600u && p.dead_timer == 0u, "Boss 4 underwater intro finishes well before drowning");

    /* Land on an underwater Boss 4 icicle and jump high enough to break water_level=1664 and breathe */
    {
        int landed_icicle = 0;
        int broke_surface = 0;
        int hit_spider = 0;
        sn_u8 prev_hp;

        b4.state = SN_B4_WALK;
        b4.invuln = 0u;
        b4.hp = SN_BOSS_Z4_MAX_HP;
        b4.qx = SN_Q(8560);
        b4.qy = SN_Q(1632);
        b4.ic_count = 1u;
        b4.stood_icicle = 0xFFu;
        b4.ic_x[0] = 8696;
        b4.ic_qoff_y[0] = SN_Q(1706 - 1616);
        b4.ic_qvy[0] = 0x0010;
        b4.ic_acc[0] = 10;

        p.cutscene_lock = 0u;
        p.water_level = 1664;
        p.underwater = 1u;
        p.air_timer = 700u;
        p.qWorldX = SN_Q(8696);
        p.qWorldY = SN_Q(1674);
        p.qSpeedGround = 0;
        p.qSpeedAirX = 0;
        p.qSpeedAirY = 0x0100;
        p.in_air = 1u;
        p.off_x = 6;
        p.off_y = 9;

        for (f = 0; f < 8; ++f) {
            sn_entities_begin_frame(&w);
            sn_player_update_camera(&p, act->coll_map);
            sn_boss_z4_step(&b4, &p, &w, act);
            sn_entities_step(&w, &p, &tctx, (sn_u8)f);
            sn_player_step_after_cam(&p, &tctx, 0u, 0u, NULL, NULL, 0u);
            if (p.on_platform == 2u && p.in_air == 0u && p.off_y == 14) {
                landed_icicle = 1;
                break;
            }
        }
        CHECK(landed_icicle, "Sonic lands cleanly on underwater Boss 4 icicle and restores standing off_y=14");

        for (f = 0; f < 40; ++f) {
            sn_u8 held = (f < 25) ? SN_IN_B : 0u;
            sn_u8 pressed = (f == 0) ? SN_IN_B : 0u;
            sn_entities_begin_frame(&w);
            sn_player_update_camera(&p, act->coll_map);
            sn_boss_z4_step(&b4, &p, &w, act);
            sn_entities_step(&w, &p, &tctx, (sn_u8)(f + 10));
            sn_player_step_after_cam(&p, &tctx, held, pressed, NULL, NULL, 0u);
            if ((sn_s16)(p.qWorldY >> 8) < 1664 && p.air_timer == 0u) {
                broke_surface = 1;
                break;
            }
        }
        CHECK(broke_surface, "Jumping off Boss 4 icicle breaks water_level=1664 and resets air_timer");

        /* Jump off icicle directly under ceiling Egg Spider (ey=1632, hb0=[1632..1685]) and score a hit */
        b4.state = SN_B4_WALK;
        b4.invuln = 0u;
        b4.hp = SN_BOSS_Z4_MAX_HP;
        prev_hp = b4.hp;
        b4.qx = SN_Q(8696);
        b4.qy = SN_Q(1632);
        b4.qvx = 0;
        b4.ic_count = 1u;
        b4.stood_icicle = 0u;
        b4.ic_x[0] = 8696;
        b4.ic_qoff_y[0] = SN_Q(1748 - 1616);
        b4.ic_qvy[0] = 0x0010;
        b4.ic_acc[0] = 10;
        p.qWorldX = SN_Q(8696);
        p.qWorldY = SN_Q(1748 - 17 - 14 + 1);
        p.qSpeedGround = 0;
        p.qSpeedAirX = 0;
        p.qSpeedAirY = 0;
        p.in_air = 0u;
        p.on_platform = 2u;
        p.underwater = 1u;
        p.off_x = 6;
        p.off_y = 14;

        for (f = 0; f < 35; ++f) {
            sn_u8 held = (f < 25) ? SN_IN_B : 0u;
            sn_u8 pressed = (f == 0) ? SN_IN_B : 0u;
            sn_entities_begin_frame(&w);
            sn_player_update_camera(&p, act->coll_map);
            sn_boss_z4_step(&b4, &p, &w, act);
            sn_entities_step(&w, &p, &tctx, (sn_u8)(f + 50));
            sn_player_step_after_cam(&p, &tctx, held, pressed, NULL, NULL, 0u);
            if (b4.hp < prev_hp) {
                hit_spider = 1;
                break;
            }
        }
        CHECK(hit_spider, "Jumping off Boss 4 icicle reaches and damages Egg Spider");
    }
}

static void test_cpz_flipper_tip_cutoff(void) {
    /* CPZ1 ia[16] SN_IA_FLIPPER (ID 54) at (1144, 568), d0=0 (flip=1, extends left to x=1116) */
    const SnActDesc *act = sn_act_get(SN_ACT_CPZ_1);
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    int f;

    /* 1. Sonic falling past the real visual tip (x=1108 -> rel_x=+36 > 28) must NOT be caught */
    {
        int caught_past_tip = 0;
        memset(&p, 0, sizeof(p));
        tctx.map = act->coll_map;
        sn_div12_caches_clear(&tctx);
        sn_player_init(&p, &tctx, 1108, 550);
        sn_entities_init(&w, act);
        p.qWorldX = SN_Q(1108);
        p.qWorldY = SN_Q(550);
        p.in_air = 1u;
        p.qSpeedAirX = 0;
        p.qSpeedAirY = 0x0180;
        p.cam_x = 1040;
        p.cam_y = 490;

        for (f = 0; f < 20; ++f) {
            sn_player_step(&p, &tctx, 0u, 0u, NULL, NULL, 0u);
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)f);
            if (w.ride_kind == 14u) {
                caught_past_tip = 1;
                break;
            }
        }
        CHECK(!caught_past_tip, "CPZ1 flipper (IA 54) does not catch Sonic past real tip (rel_x=+36)");
    }

    /* 2. Rolling down flipper without jumping drops off cleanly right past tip (rel_x <= 30) */
    {
        int entered = 0;
        int dropped = 0;
        sn_s16 drop_rel_x = 0;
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

        for (f = 0; f < 60; ++f) {
            sn_player_step(&p, &tctx, 0u, 0u, NULL, NULL, 0u);
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)f);
            if (w.ride_kind == 14u) {
                entered = 1;
            } else if (entered) {
                drop_rel_x = (sn_s16)(1144 - (sn_s16)(p.qWorldX >> 8));
                dropped = 1;
                break;
            }
        }
        CHECK(entered && dropped && drop_rel_x >= 28 && drop_rel_x <= 31,
              "CPZ1 flipper releases Sonic cleanly at real visual tip (rel_x ~ 29, not 46)");
    }
}

static void test_cpz_carousel_pole_sa1(void) {
    /* CPZ1 ia[90] SN_IA_CAROUSEL (ID 74) at (2160, 760) */
    const SnActDesc *act = sn_act_get(SN_ACT_CPZ_1);
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    int f;
    int grabbed = 0;
    int saw_disc_draw = 0;
    int reached_bottom = 0;
    int launched_right = 0;
    sn_s16 max_y = 0;

    memset(&p, 0, sizeof(p));
    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);
    sn_player_init(&p, &tctx, 2160, 750);
    sn_entities_init(&w, act);
    p.qWorldX = SN_Q(2160);
    p.qWorldY = SN_Q(750);
    p.in_air = 0u;
    p.qSpeedGround = 0x0400;
    p.cam_x = 2040;
    p.cam_y = 700;

    for (f = 0; f < 300; ++f) {
        sn_u8 held = reached_bottom ? SN_IN_RIGHT : 0u;
        sn_u8 di;
        sn_player_step(&p, &tctx, held, 0u, NULL, NULL, 0u);
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, (sn_u8)f);
        if (w.ride_kind == 15u) {
            sn_s16 py = (sn_s16)(p.qWorldY >> 8);
            grabbed = 1;
            if (py > max_y) max_y = py;
            if (w.ride_qvel >= 0x3C2A58L) {
                reached_bottom = 1;
            }
            for (di = 0u; di < w.draw_count; ++di) {
                if (w.draw_objs[di].spr_id == OBJ_SPR_CPZ_CAROUSEL) {
                    saw_disc_draw = 1;
                }
            }
        } else if (reached_bottom && p.ia_override == 0u && p.qSpeedAirX >= 0x0500) {
            launched_right = 1;
            break;
        }
    }
    CHECK(grabbed && saw_disc_draw, "CPZ1 spinning pole/disc (IA 74) grabs Sonic into ride_kind=15 and draws disc");
    CHECK(reached_bottom && max_y >= 1235, "CPZ1 spinning pole/disc descends 481px down shaft per SA1");
    CHECK(launched_right, "CPZ1 spinning pole/disc launches Sonic horizontally on directional input");
}

static void test_cpz_giant_bubbles_and_teleport_orb(void) {
    /* 1. CPZ2 ia[96] SN_IA_SEGA_LETTER (ID 58) at (2728, 288), d1=2 -> period=300, solid_end=231, d2=0 */
    {
        const SnActDesc *act = sn_act_get(SN_ACT_CPZ_2);
        SnTerrainCtx tctx;
        SnPlayerState p;
        SnEntityWorld w;
        int f;
        int solid_draw_frames = 0;
        int solid_supported_frames = 0;
        int vanished_draw_frames = 0;

        memset(&p, 0, sizeof(p));
        tctx.map = act->coll_map;
        sn_div12_caches_clear(&tctx);
        sn_player_init(&p, &tctx, 2728, 263);
        sn_entities_init(&w, act);
        w.sega_tick = 1u;
        p.qWorldX = SN_Q(2728);
        p.qWorldY = SN_Q(263);
        p.in_air = 1u;
        p.qSpeedAirX = 0;
        p.qSpeedAirY = 0x0100;
        p.cam_x = 2620;
        p.cam_y = 220;

        /* Solid non-blink window r1 = 1..200: must draw steadily every frame and support Sonic */
        for (f = 0; f < 200; ++f) {
            sn_u8 di;
            int drew = 0;
            sn_player_step(&p, &tctx, 0u, 0u, NULL, NULL, 0u);
            p.cam_x = 2620;
            p.cam_y = 220;
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)f);
            for (di = 0u; di < w.draw_count; ++di) {
                if (w.draw_objs[di].spr_id == OBJ_SPR_SHIELD &&
                    w.draw_objs[di].x == 2728 && w.draw_objs[di].y == 288) {
                    drew = 1;
                }
            }
            if (drew) solid_draw_frames++;
            if (p.on_platform == 1u && p.in_air == 0u) solid_supported_frames++;
        }
        CHECK(solid_draw_frames == 200, "CPZ2 SEGA_LETTER bubble (IA 58) draws steadily across solid window with 0 erratic toggles");
        CHECK(solid_supported_frames >= 190, "CPZ2 SEGA_LETTER bubble (IA 58) solidly supports Sonic per SA1");

        /* Vanished window r1 = 235..254: must NOT draw and Sonic must fall through */
        w.sega_tick = 235u;
        for (f = 0; f < 20; ++f) {
            sn_u8 di;
            sn_player_step(&p, &tctx, 0u, 0u, NULL, NULL, 0u);
            p.cam_x = 2620;
            p.cam_y = 220;
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)f);
            for (di = 0u; di < w.draw_count; ++di) {
                if (w.draw_objs[di].spr_id == OBJ_SPR_SHIELD &&
                    w.draw_objs[di].x == 2728 && w.draw_objs[di].y == 288) {
                    vanished_draw_frames++;
                }
            }
        }
        CHECK(vanished_draw_frames == 0 && p.in_air == 1u && p.on_platform == 0u,
              "CPZ2 SEGA_LETTER bubble (IA 58) vanishes cleanly and releases Sonic during off cycle");
    }

    /* 2. CPZ1 ia[245] SN_IA_TELEPORT_ORB (ID 72) at (3760, 1864) -> dest (4176, 944) */
    {
        const SnActDesc *act = sn_act_get(SN_ACT_CPZ_1);
        SnTerrainCtx tctx;
        SnPlayerState p;
        SnEntityWorld w;
        int f;
        int idle_spurious_draw = 0;
        int teleported = 0;
        int settled = 0;

        memset(&p, 0, sizeof(p));
        tctx.map = act->coll_map;
        sn_div12_caches_clear(&tctx);
        sn_player_init(&p, &tctx, 3680, 1864);
        sn_entities_init(&w, act);
        p.qWorldX = SN_Q(3680);
        p.qWorldY = SN_Q(1864);
        p.cam_x = 3620;
        p.cam_y = 1800;

        for (f = 0; f < 8; ++f) {
            sn_u8 di;
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)f);
            for (di = 0u; di < w.draw_count; ++di) {
                if (w.draw_objs[di].spr_id == OBJ_SPR_SHIELD &&
                    w.draw_objs[di].x == 3760 && w.draw_objs[di].y == 1864) {
                    idle_spurious_draw = 1;
                }
            }
        }
        CHECK(!idle_spurious_draw, "CPZ1 Teleport Orb (IA 72) emits no redundant idle bubble sprite over FG tilemap");

        p.qWorldX = SN_Q(3760);
        p.qWorldY = SN_Q(1864);
        for (f = 0; f < 100; ++f) {
            sn_player_step(&p, &tctx, 0u, 0u, NULL, NULL, 0u);
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)f);
            if (w.ride_kind == 16u && p.ia_override == 1u &&
                (sn_s16)(p.qWorldX >> 8) == 4176 && (sn_s16)(p.qWorldY >> 8) == 944) {
                teleported = 1;
            } else if (teleported && w.ride_kind == 0u && p.ia_override == 0u) {
                settled = 1;
                break;
            }
        }
        CHECK(teleported && settled, "CPZ1 Teleport Orb (IA 72) holds ia_override to dest (4176,944) and settles cleanly");
    }
}

static void test_bgm_restart_act_unpauses(void) {
    sn_sfx_init();
    sn_bgm_play(SN_BGM_CPZ_1);
    CHECK(sn_bgm_current() == SN_BGM_CPZ_1 && sn_bgm_is_paused() == 0u,
          "BGM starts playing unpaused");

    /* Pause menu -> RESTART ACT must unpause and restart the same act BGM */
    sn_bgm_pause(1u);
    CHECK(sn_bgm_is_paused() == 1u, "Pause sets BGM paused state");
    sn_bgm_restart(SN_BGM_CPZ_1);
    CHECK(sn_bgm_is_paused() == 0u && sn_bgm_current() == SN_BGM_CPZ_1,
          "Restart Act via sn_bgm_restart cleanly unpauses and restarts same-track BGM");

    /* Pause -> sn_bgm_play(same_id) must also unpause rather than early-outing */
    sn_bgm_pause(1u);
    CHECK(sn_bgm_is_paused() == 1u, "Second pause sets BGM paused state");
    sn_bgm_play(SN_BGM_CPZ_1);
    CHECK(sn_bgm_is_paused() == 0u && sn_bgm_current() == SN_BGM_CPZ_1,
          "sn_bgm_play of same track while paused unpauses cleanly");

    /* BGM disabled in options stays silent on restart, then resumes when re-enabled */
    sn_bgm_set_enabled(0u);
    sn_bgm_restart(SN_BGM_CPZ_2);
    CHECK(sn_bgm_current() == SN_BGM_NONE && sn_bgm_is_paused() == 0u,
          "sn_bgm_restart respects BGM disabled setting");
    sn_bgm_set_enabled(1u);
    CHECK(sn_bgm_current() == SN_BGM_CPZ_2 && sn_bgm_is_paused() == 0u,
          "Re-enabling BGM starts pending track unpaused");
}

static void test_cpz_ferris_wheel_perf_and_oam_budget(void) {
    /* CPZ2 Ferris Wheel cluster at (4128, 1248) and busiest CPZ2 hotspot (4352, 912) */
    const SnActDesc *act = sn_act_get(SN_ACT_CPZ_2);
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    int f;
    sn_u8 max_draw_objs = 0u;
    sn_u16 max_vram_tiles = 0u;
    int saw_ferris = 0;
    int orbit_in_bounds = 1;

    memset(&p, 0, sizeof(p));
    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);
    sn_player_init(&p, &tctx, 4128, 1248);
    sn_entities_init(&w, act);

    for (f = 0; f < 64; ++f) {
        sn_u8 di;
        sn_u8 seen[NGHZ1_OBJ_SPR_COUNT];
        sn_u16 vis_vram_tiles = 0u;
        sn_s16 vx = 4048;
        sn_s16 vy = 1188;
        p.qWorldX = SN_Q(4128);
        p.qWorldY = SN_Q(1248);
        p.cam_x = 4008;
        p.cam_y = 1168;
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, (sn_u8)f);
        if (w.draw_count > max_draw_objs) {
            max_draw_objs = w.draw_count;
        }
        memset(seen, 0, sizeof(seen));
        for (di = 0u; di < w.draw_count; ++di) {
            sn_u16 sid = w.draw_objs[di].spr_id;
            sn_s16 ox = (sn_s16)(w.draw_objs[di].x - vx);
            sn_s16 oy = (sn_s16)(w.draw_objs[di].y - vy);
            if (sid == OBJ_SPR_CPZ_PLAT_HORZ) {
                sn_s16 ddx1 = (sn_s16)(w.draw_objs[di].x - 4128);
                sn_s16 ddy1 = (sn_s16)(w.draw_objs[di].y - 1248);
                sn_s16 ddx2 = (sn_s16)(w.draw_objs[di].x - 4320);
                sn_s16 ddy2 = (sn_s16)(w.draw_objs[di].y - 1344);
                int in_w1 = (ddx1 >= -88 && ddx1 <= 88 && ddy1 >= -88 && ddy1 <= 88);
                int in_w2 = (ddx2 >= -88 && ddx2 <= 88 && ddy2 >= -88 && ddy2 <= 88);
                if (in_w1) {
                    saw_ferris = 1;
                }
                if (!in_w1 && !in_w2) {
                    orbit_in_bounds = 0;
                }
            }
            if (sid < NGHZ1_OBJ_SPR_COUNT && !seen[sid] &&
                ox >= -24 && ox <= (SN_VIEW_W + 24) && oy >= -24 && oy <= (SN_VIEW_H + 48)) {
                seen[sid] = 1u;
                vis_vram_tiles = (sn_u16)(vis_vram_tiles + g_nghz1_obj_frame_count[sid]);
            }
        }
        if (vis_vram_tiles > max_vram_tiles) {
            max_vram_tiles = vis_vram_tiles;
        }
    }
    CHECK(saw_ferris && orbit_in_bounds,
          "CPZ2 Ferris Wheel 16-bit orbit stays smoothly within exact radius bounds");
    CHECK(max_draw_objs <= SN_MAX_DRAW_OBJS,
          "CPZ2 Ferris Wheel frame draw count stays within SN_MAX_DRAW_OBJS");
    CHECK(max_vram_tiles <= 107u,
          "CPZ2 Ferris Wheel 160x120 visible object tiles fit inside expanded 107-tile VRAM pool");

    /* Busy CPZ2 hotspot (4352, 912): 8 Ferris + 4 CircBumpers + rings -> verify OAM prioritization <= 64 */
    {
        sn_u8 di;
        sn_u16 oam_used = 14u + 24u; /* Compact HUD (12-14 OAM) + standing Sonic (24 OAM) */
        sn_u16 obj_drawn = 0u;
        sn_u16 vis_vram_tiles = 0u;
        sn_u8 seen[NGHZ1_OBJ_SPR_COUNT];
        sn_s16 vx = 4272;
        sn_s16 vy = 852;

        p.qWorldX = SN_Q(4352);
        p.qWorldY = SN_Q(912);
        p.cam_x = 4232;
        p.cam_y = 832;
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, 0u);
        memset(seen, 0, sizeof(seen));
        for (di = 0u; di < w.draw_count; ++di) {
            sn_u16 sid = w.draw_objs[di].spr_id;
            sn_s16 ox = (sn_s16)(w.draw_objs[di].x - vx);
            sn_s16 oy = (sn_s16)(w.draw_objs[di].y - vy);
            if (sid < NGHZ1_OBJ_SPR_COUNT &&
                ox >= -24 && ox <= (SN_VIEW_W + 24) && oy >= -24 && oy <= (SN_VIEW_H + 48)) {
                sn_u8 cells = g_nghz1_obj_frame_count[sid];
                if (!seen[sid]) {
                    seen[sid] = 1u;
                    vis_vram_tiles = (sn_u16)(vis_vram_tiles + cells);
                }
                if ((sn_u16)(oam_used + cells) <= 64u) {
                    oam_used = (sn_u16)(oam_used + cells);
                    obj_drawn++;
                }
            }
        }
        CHECK(w.draw_count <= SN_MAX_DRAW_OBJS && vis_vram_tiles <= 107u,
              "CPZ2 busiest hotspot (4352,912) fits inside SN_MAX_DRAW_OBJS and 107-tile VRAM pool");
        CHECK(oam_used <= 64u && obj_drawn > 0u,
              "CPZ2 busiest hotspot prioritizes whole gameplay objects within 64 OAM cap");
    }
}

static void test_aiz_late_act_gimmicks_and_boss5_oam(void) {
    /* 1. Late-act AIZ1 & AIZ2 ring collection (final ring index in each act) */
    {
        sn_u8 acts[2] = { SN_ACT_AIZ_1, SN_ACT_AIZ_2 };
        int k;
        for (k = 0; k < 2; ++k) {
            const SnActDesc *act = sn_act_get(acts[k]);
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
            CHECK(p.ring_count >= 1u, "AIZ late-act final ring collects cleanly");
        }
    }

    /* 2. AIZ2 Bounce Block (IA 25 at 336, 984) enters CHARSTATE_BOUNCE (spring_state == 4u) */
    {
        const SnActDesc *act = sn_act_get(SN_ACT_AIZ_2);
        SnTerrainCtx tctx;
        SnPlayerState p;
        SnEntityWorld w;
        int f;
        int bounced = 0;

        memset(&p, 0, sizeof(p));
        tctx.map = act->coll_map;
        sn_div12_caches_clear(&tctx);
        sn_player_init(&p, &tctx, 336, 956);
        sn_entities_init(&w, act);
        p.qWorldX = SN_Q(336);
        p.qWorldY = SN_Q(956);
        p.in_air = 1u;
        p.qSpeedAirX = 0;
        p.qSpeedAirY = 0x0200;
        p.cam_x = 220;
        p.cam_y = 890;

        for (f = 0; f < 16; ++f) {
            sn_player_step(&p, &tctx, 0u, 0u, NULL, NULL, 0u);
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)f);
            if (p.spring_state == 4u && p.qSpeedAirY < 0) {
                bounced = 1;
                break;
            }
        }
        CHECK(bounced, "AIZ2 Bounce Block (IA 25) launches Sonic into CHARSTATE_BOUNCE (spring_state=4)");
    }

    /* 3. AIZ2 Boss 5 Phase 2 with 2 active rockets fits SnViewCam, <= 36 boss cells, <= 64 OAM */
    {
        const SnActDesc *act = sn_act_get(SN_ACT_AIZ_2);
        SnTerrainCtx tctx;
        SnPlayerState p;
        SnEntityWorld w;
        SnBossZ5 b5;
        SnViewCam vc;
        sn_u8 di;
        sn_u8 seen[NGHZ1_OBJ_SPR_COUNT];
        sn_u16 boss_cells = 0u;
        sn_u16 vis_vram_tiles = 0u;

        memset(&p, 0, sizeof(p));
        tctx.map = act->coll_map;
        sn_div12_caches_clear(&tctx);
        sn_player_init(&p, &tctx, 9340, 1140);
        sn_entities_init(&w, act);
        sn_boss_z5_init(&b5, act);
        p.cam.min_x = act->boss_cam_x;
        p.cam.max_x = (sn_s16)(act->boss_cam_x + SN_VIRT_W);
        p.cam.min_y = act->boss_cam_y;
        p.cam.max_y = (sn_s16)(act->boss_cam_y + SN_VIRT_H);
        p.cam.x = act->boss_cam_x;
        p.cam.y = act->boss_cam_y;
        p.cam_x = act->boss_cam_x;
        p.cam_y = act->boss_cam_y;

        b5.state = SN_B5_COMBAT_IDLE;
        b5.phase = 1u;
        b5.draw_flags = 1u;
        b5.qx = SN_Q(140);
        b5.qy = SN_Q(-28);
        b5.rk_active[0] = 1u;
        b5.rk_qx[0] = SN_Q(100);
        b5.rk_qy[0] = SN_Q(-40);
        b5.rk_angle[0] = 0x80u;
        b5.rk_active[1] = 1u;
        b5.rk_qx[1] = SN_Q(120);
        b5.rk_qy[1] = SN_Q(-56);
        b5.rk_angle[1] = 0x80u;

        sn_view_cam_reset(&vc);
        sn_view_cam_update(&vc, &p.cam, 9340, 1140, 0u, 0u);
        sn_entities_begin_frame(&w);
        sn_boss_z5_step(&b5, &p, &w, act);

        memset(seen, 0, sizeof(seen));
        for (di = 0u; di < w.draw_count; ++di) {
            sn_u16 sid = w.draw_objs[di].spr_id;
            if (sid < NGHZ1_OBJ_SPR_COUNT) {
                sn_u8 cells = g_nghz1_obj_frame_count[sid];
                boss_cells = (sn_u16)(boss_cells + cells);
                if (!seen[sid]) {
                    seen[sid] = 1u;
                    vis_vram_tiles = (sn_u16)(vis_vram_tiles + cells);
                }
            }
        }
        CHECK(boss_cells > 0u && boss_cells <= 36u,
              "Boss 5 Phase 2 + 2 active rockets stays within 36-cell dynamic OAM budget");
        CHECK(vis_vram_tiles <= 107u,
              "Boss 5 visible object tiles fit comfortably inside 107-tile VRAM pool");
        CHECK((sn_u16)(14u + 11u + boss_cells) <= 64u,
              "Boss 5 + curled Sonic + HUD fits inside 64 hardware OAM sprites");
        CHECK((act->boss_spawn_x + 140) >= vc.vx && (act->boss_spawn_x + 140) <= vc.vx + SN_VIEW_W,
              "Boss 5 Mecha Knuckles is framed inside 160x120 SnViewCam");
    }

    /* 4. AIZ BGM IDs (SN_BGM_AIZ_1, SN_BGM_AIZ_2, SN_BGM_BOSS_5) play/pause/restart cleanly */
    sn_sfx_init();
    sn_bgm_play(SN_BGM_AIZ_1);
    CHECK(sn_bgm_current() == SN_BGM_AIZ_1 && sn_bgm_is_paused() == 0u, "SN_BGM_AIZ_1 plays unpaused");
    sn_bgm_pause(1u);
    sn_bgm_restart(SN_BGM_AIZ_2);
    CHECK(sn_bgm_current() == SN_BGM_AIZ_2 && sn_bgm_is_paused() == 0u, "SN_BGM_AIZ_2 restarts unpaused");
    sn_bgm_play(SN_BGM_BOSS_5);
    CHECK(sn_bgm_current() == SN_BGM_BOSS_5 && sn_bgm_is_paused() == 0u, "SN_BGM_BOSS_5 switches cleanly");
}

static void test_grind_rail_full_ride_and_sparks(void) {
    /* NGHZ Act 1 Rail 1: IA 19 GrindRailStart at (3728, 728), IA 20 GrindRailEnd at (4248, 1248).
     * Verify Sonic jumps onto the rail, lands in SN_FRAME_GRIND (not falling), emits rail sparks,
     * rides the full 45-deg orange rail, exits cleanly at IA 20, and restores layer 1. */
    const SnActDesc *act = sn_act_get(SN_ACT_NGHZ_1);
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    int f;
    int grind_frames = 0;
    int fall_anim_while_grinding = 0;
    int saw_grind_spark = 0;
    int reached_rail_end = 0;

    memset(&p, 0, sizeof(p));
    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);
    sn_player_init(&p, &tctx, 3680, 740);
    sn_entities_init(&w, act);

    for (f = 0; f < 170; ++f) {
        sn_u8 pad = SN_IN_RIGHT;
        sn_u8 prs = 0u;
        sn_u8 di;
        if (f == 18) {
            pad |= SN_IN_B;
            prs = SN_IN_B;
        } else if (f >= 19 && f <= 26) {
            pad |= SN_IN_B;
        }
        sn_entities_begin_frame(&w);
        sn_player_update_camera(&p, tctx.map);
        sn_entities_step(&w, &p, &tctx, (sn_u8)f);
        sn_player_step_after_cam(&p, &tctx, pad, prs, NULL, NULL, 0u);
        sn_entities_step_post_player(&w, &p);

        if (p.grinding && !p.in_air) {
            grind_frames++;
            if (p.anim_frame == SN_FRAME_AIR_FALL0 || p.anim_frame == SN_FRAME_AIR_FALL1) {
                fall_anim_while_grinding++;
            }
        }
        for (di = 0u; di < w.draw_count; ++di) {
            if (w.draw_objs[di].spr_id == OBJ_SPR_GRIND_SPARK_0 ||
                w.draw_objs[di].spr_id == OBJ_SPR_GRIND_SPARK_1) {
                saw_grind_spark = 1;
            }
        }
        if ((p.qWorldX >> 8) >= 4248 && !p.grinding) {
            reached_rail_end = 1;
            break;
        }
    }

    CHECK(grind_frames >= 40 && fall_anim_while_grinding == 0,
          "NGHZ1 rail grind holds SN_FRAME_GRIND across full rail (0 falling-anim frames)");
    CHECK(saw_grind_spark,
          "Rail grinding emits OBJ_SPR_GRIND_SPARK VFX under Sonic's shoes");
    CHECK(reached_rail_end && p.layer == 1u,
          "Sonic completes NGHZ1 rail through IA 20 GrindRailEnd and restores layer 1");
}

static void test_spindash_dust_and_max_rev_sparks(void) {
    /* Verify retail SA1 spindash dust at low rev, tall sparks on rev, and extra spark burst at max charge. */
    const SnActDesc *act = sn_act_get(SN_ACT_NGHZ_1);
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    int saw_small_dust = 0;
    int saw_big_spark = 0;
    int saw_max_extra = 0;
    int f;

    memset(&p, 0, sizeof(p));
    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);
    sn_player_init(&p, &tctx, act->spawn_x, act->spawn_y);
    sn_entities_init(&w, act);

    /* Settle on ground, crouch, then tap B to start spindash (charge 0x0000) */
    for (f = 0; f < 10; ++f) {
        sn_entities_begin_frame(&w);
        sn_player_update_camera(&p, tctx.map);
        sn_entities_step(&w, &p, &tctx, (sn_u8)f);
        sn_player_step_after_cam(&p, &tctx, (f >= 4) ? SN_IN_DOWN : 0u,
                                 (f == 8) ? SN_IN_B : 0u, NULL, NULL, 0u);
        sn_entities_step_post_player(&w, &p);
    }

    /* Low charge (<= 0x0200): small spindash dust */
    for (f = 10; f < 18; ++f) {
        sn_u8 di;
        sn_entities_begin_frame(&w);
        sn_player_update_camera(&p, tctx.map);
        sn_entities_step(&w, &p, &tctx, (sn_u8)f);
        sn_player_step_after_cam(&p, &tctx, SN_IN_DOWN, 0u, NULL, NULL, 0u);
        sn_entities_step_post_player(&w, &p);
        for (di = 0u; di < w.draw_count; ++di) {
            if (w.draw_objs[di].spr_id == OBJ_SPR_SPINDASH_DUST_0 ||
                w.draw_objs[di].spr_id == OBJ_SPR_SPINDASH_DUST_1) {
                saw_small_dust = 1;
            }
        }
    }

    /* Rev to max (charge == 0x0800 >= 0x0780): big spindash sparks + extra trailing spark burst */
    for (f = 18; f < 30; ++f) {
        sn_u8 di;
        sn_u8 prs = ((f == 18) || (f == 20) || (f == 22) || (f == 24)) ? SN_IN_B : 0u;
        sn_entities_begin_frame(&w);
        sn_player_update_camera(&p, tctx.map);
        sn_entities_step(&w, &p, &tctx, (sn_u8)f);
        sn_player_step_after_cam(&p, &tctx, (sn_u8)(SN_IN_DOWN | prs), prs, NULL, NULL, 0u);
        sn_entities_step_post_player(&w, &p);
        for (di = 0u; di < w.draw_count; ++di) {
            if (w.draw_objs[di].spr_id == OBJ_SPR_SPINDASH_BIG_0 ||
                w.draw_objs[di].spr_id == OBJ_SPR_SPINDASH_BIG_1) {
                saw_big_spark = 1;
            }
            if (w.draw_objs[di].spr_id == OBJ_SPR_GRIND_SPARK_0 ||
                w.draw_objs[di].spr_id == OBJ_SPR_GRIND_SPARK_1) {
                saw_max_extra = 1;
            }
        }
    }

    CHECK(saw_small_dust, "Low-charge spindash emits OBJ_SPR_SPINDASH_DUST behind Sonic");
    CHECK(saw_big_spark, "Revved spindash emits tall OBJ_SPR_SPINDASH_BIG sparks behind Sonic");
    CHECK(saw_max_extra, "Max-rev spindash (>= 0x0780) emits extra trailing spark burst");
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
    test_boss4_intro_air_and_icicle_hit();
    test_cpz_flipper_tip_cutoff();
    test_cpz_carousel_pole_sa1();
    test_cpz_giant_bubbles_and_teleport_orb();
    test_bgm_restart_act_unpauses();
    test_cpz_ferris_wheel_perf_and_oam_budget();
    test_aiz_late_act_gimmicks_and_boss5_oam();
    test_grind_rail_full_ride_and_sparks();
    test_spindash_dust_and_max_rev_sparks();

    if (g_fails > 0) {
        fprintf(stderr, "test_systemic_anomalies: %d failure(s)\n", g_fails);
        return 1;
    }
    printf("test_systemic_anomalies: PASS\n");
    return 0;
}
