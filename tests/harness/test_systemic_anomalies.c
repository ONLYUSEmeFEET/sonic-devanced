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

    if (g_fails > 0) {
        fprintf(stderr, "test_systemic_anomalies: %d failure(s)\n", g_fails);
        return 1;
    }
    printf("test_systemic_anomalies: PASS\n");
    return 0;
}
