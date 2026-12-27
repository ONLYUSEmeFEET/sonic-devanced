#include <stdio.h>
#include <stdlib.h>
#include "src/core/sn_act.h"
#include "src/core/sn_player.h"
#include "src/core/sn_entities.h"

static int g_pass = 0;
static int g_fail = 0;

static void check(int cond, const char *name, const char *detail) {
    if (cond) {
        printf("[PASS] %s (%s)\n", name, detail);
        g_pass++;
    } else {
        printf("[FAIL] %s (%s)\n", name, detail);
        g_fail++;
    }
}

static void step_both(SnPlayerState *p, SnEntityWorld *w, SnTerrainCtx *tctx,
                      sn_u8 held, sn_u8 pressed, sn_u8 tick) {
    const SnActDesc *act = w->act;
    sn_player_step(p, tctx, held, pressed, act->ring_x, act->ring_y, act->ring_count);
    sn_entities_begin_frame(w);
    sn_entities_step(w, p, tctx, tick);
}

static void test_conveyors(void) {
    const SnActDesc *act = sn_act_get(SN_ACT_SBZ_1);
    SnTerrainCtx tctx;
    SnPlayerState p = {0};
    SnEntityWorld w;
    sn_s32 x0, x1;
    int f;
    char buf[128];

    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);

    /* SBZ1 idx=23: pos=(3840, 752) d0=1 -> MUST push RIGHT (+0x00A0/f) */
    sn_player_init(&p, &tctx, 3900, 756);
    p.in_air = 0u;
    sn_entities_init(&w, act);
    x0 = p.qWorldX;
    for (f = 0; f < 20; ++f) {
        step_both(&p, &w, &tctx, 0u, 0u, (sn_u8)f);
    }
    x1 = p.qWorldX;
    snprintf(buf, sizeof(buf), "d0=1 dx=%.2f px", (double)(x1 - x0) / 256.0);
    check(x1 > x0 + SN_Q(8), "IA69_Conveyor_Right", buf);

    /* SBZ1 idx=24: pos=(3880, 656) d0=0 -> MUST push LEFT (-0x00A0/f) */
    sn_player_init(&p, &tctx, 3940, 660);
    p.in_air = 0u;
    sn_entities_init(&w, act);
    x0 = p.qWorldX;
    for (f = 0; f < 20; ++f) {
        step_both(&p, &w, &tctx, 0u, 0u, (sn_u8)f);
    }
    x1 = p.qWorldX;
    snprintf(buf, sizeof(buf), "d0=0 dx=%.2f px", (double)(x1 - x0) / 256.0);
    check(x1 < x0 - SN_Q(8), "IA69_Conveyor_Left", buf);
}

static void test_security_gate(void) {
    const SnActDesc *act = sn_act_get(SN_ACT_SBZ_1);
    SnTerrainCtx tctx;
    SnPlayerState p = {0};
    SnEntityWorld w;
    int f;
    sn_s16 max_x = 0;
    sn_s16 blocked_x = 0;
    char buf[128];

    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);

    /* SBZ1 idx=5: pos=(1720, 960) d0=1 u2=13 u3=6 -> stays open on left, closes AFTER passing right */
    sn_player_init(&p, &tctx, 1660, 992);
    sn_entities_init(&w, act);
    for (f = 0; f < 90; ++f) {
        step_both(&p, &w, &tctx, SN_IN_RIGHT, 0u, (sn_u8)f);
        if ((sn_s16)(p.qWorldX >> 8) > max_x) max_x = (sn_s16)(p.qWorldX >> 8);
    }
    snprintf(buf, sizeof(buf), "approach from 1660 -> passed gate to x=%d", (int)max_x);
    check(max_x > 1750, "IA77_SecurityGate_PassRight", buf);

    /* Now walk back LEFT: closed gate at x=1720 MUST block Sonic at >= 1730 */
    p.qWorldX = SN_Q(1760);
    p.qWorldY = SN_Q(992);
    p.qSpeedGround = 0;
    p.in_air = 0u;
    for (f = 0; f < 40; ++f) {
        step_both(&p, &w, &tctx, SN_IN_LEFT, 0u, (sn_u8)(60 + f));
    }
    blocked_x = (sn_s16)(p.qWorldX >> 8);
    snprintf(buf, sizeof(buf), "walk back left stopped at x=%d (gate=1720)", (int)blocked_x);
    check(blocked_x >= 1728, "IA77_SecurityGate_BlockReturn", buf);
}

static void test_hook_rails(void) {
    const SnActDesc *act = sn_act_get(SN_ACT_SBZ_1);
    SnTerrainCtx tctx;
    SnPlayerState p = {0};
    SnEntityWorld w;
    int f, grabbed = 0, released = 0;
    sn_s16 min_x = 32767, max_x = 0, end_x = 0, end_y = 0;
    char buf[128];

    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);

    /* Type 1: SBZ1 idx=0 pos=(288, 96) d0=1 -> travels 480 px right & 240 px down */
    sn_player_init(&p, &tctx, 288, 128);
    p.qSpeedGround = 0x0300;
    sn_entities_init(&w, act);
    for (f = 0; f < 140; ++f) {
        step_both(&p, &w, &tctx, 0u, 0u, (sn_u8)f);
        if (w.ride_kind == 1u) grabbed = 1;
        if (grabbed && w.ride_kind == 0u && !released) {
            released = 1;
            end_x = (sn_s16)(p.qWorldX >> 8);
            end_y = (sn_s16)(p.qWorldY >> 8);
            break;
        }
    }
    snprintf(buf, sizeof(buf), "grabbed=%d rel=%d end=(%d,%d) exp~(762,362)", grabbed, released, (int)end_x, (int)end_y);
    check(grabbed && released && end_x >= 750 && end_x <= 780 && end_y >= 340 && end_y <= 385,
          "IA75_HookRail_Type1_480px", buf);

    /* Type 0 Switchback: SBZ1 idx=1 pos=(768, 480) d0=0 -> goes left -244px then reverses right */
    sn_player_init(&p, &tctx, 768, 512);
    p.qSpeedGround = 0x0300;
    sn_entities_init(&w, act);
    grabbed = 0;
    released = 0;
    for (f = 0; f < 260; ++f) {
        step_both(&p, &w, &tctx, 0u, 0u, (sn_u8)f);
        if (w.ride_kind == 6u) {
            sn_s16 cx = (sn_s16)(p.qWorldX >> 8);
            grabbed = 1;
            if (cx < min_x) min_x = cx;
            if (cx > max_x) max_x = cx;
        }
        if (grabbed && w.ride_kind == 0u && !released) {
            released = 1;
            end_x = (sn_s16)(p.qWorldX >> 8);
            end_y = (sn_s16)(p.qWorldY >> 8);
            break;
        }
    }
    snprintf(buf, sizeof(buf), "grabbed=%d rel=%d min_x=%d end=(%d,%d)", grabbed, released, (int)min_x, (int)end_x, (int)end_y);
    check(grabbed && released && min_x <= 530 && end_x >= 755 && end_y >= 730,
          "IA75_HookRail_Type0_Switchback", buf);
}

static void test_swinging_hook(void) {
    const SnActDesc *act = sn_act_get(SN_ACT_SBZ_1);
    SnTerrainCtx tctx;
    SnPlayerState p = {0};
    SnEntityWorld w;
    int f, grabbed = 0, stayed = 1;
    char buf[128];

    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);

    /* SBZ1 idx=34: pos=(4592, 480) d0=1 (180-deg phase) */
    sn_player_init(&p, &tctx, 4592, 528);
    sn_entities_init(&w, act);
    for (f = 0; f < 70; ++f) {
        step_both(&p, &w, &tctx, 0u, 0u, (sn_u8)f);
        if (w.ride_kind == 2u) grabbed = 1;
        else if (grabbed) stayed = 0; /* must NOT auto-drop before Jump! */
    }
    snprintf(buf, sizeof(buf), "grabbed=%d stayed_70f=%d", grabbed, stayed);
    check(grabbed && stayed, "IA76_SwingingHook_HoldUntilJump", buf);

    /* Press Jump + Right -> must launch vy=-0x0500, vx=+0x0200 */
    step_both(&p, &w, &tctx, SN_IN_RIGHT | SN_IN_B, SN_IN_B, 70u);
    snprintf(buf, sizeof(buf), "ride=%u vy=%d vx=%d", (unsigned)w.ride_kind, (int)p.qSpeedAirY, (int)p.qSpeedAirX);
    check(w.ride_kind == 0u && p.ia_override == 0u && p.qSpeedAirY == -0x0500 && p.qSpeedAirX == 0x0200,
          "IA76_SwingingHook_JumpDismount", buf);
}

static void test_swing_rope(void) {
    const SnActDesc *act = sn_act_get(SN_ACT_SBZ_1);
    SnTerrainCtx tctx;
    SnPlayerState p = {0};
    SnEntityWorld w;
    int f, grabbed = 0;
    sn_s16 x_start = 0, x_slide = 0;
    char buf[128];

    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);

    /* SBZ1 idx=19: pos=(3304, 768) d0=-17 d1=0 u2=35 u3=2 -> [3168..3448], overhead bar Sonic jumps into */
    sn_player_init(&p, &tctx, 3200, 770);
    p.qWorldY = SN_Q(772);
    p.in_air = 1u;
    p.qSpeedAirX = 0x0300;
    p.qSpeedAirY = -0x0100;
    p.qSpeedGround = 0x0300;
    sn_entities_init(&w, act);
    for (f = 0; f < 25; ++f) {
        step_both(&p, &w, &tctx, SN_IN_RIGHT, 0u, (sn_u8)f);
        if (w.ride_kind == 5u && !grabbed) {
            grabbed = 1;
            x_start = (sn_s16)(p.qWorldX >> 8);
        }
    }
    x_slide = (sn_s16)(p.qWorldX >> 8);
    snprintf(buf, sizeof(buf), "grabbed=%d slide %d->%d", grabbed, (int)x_start, (int)x_slide);
    check(grabbed && w.ride_kind == 5u && x_slide > x_start + 30, "IA78_SwingRope_Slide", buf);

    /* Press Jump + Up -> MUST launch -Q(6.75) = -0x06C0 */
    step_both(&p, &w, &tctx, SN_IN_UP | SN_IN_B, SN_IN_B, 25u);
    snprintf(buf, sizeof(buf), "ride=%u vy=%d", (unsigned)w.ride_kind, (int)p.qSpeedAirY);
    check(w.ride_kind == 0u && p.ia_override == 0u && p.qSpeedAirY == -0x06C0,
          "IA78_SwingRope_JumpUpLaunch", buf);
}

static void test_steam_exhaust(void) {
    const SnActDesc *act = sn_act_get(SN_ACT_SBZ_2);
    SnTerrainCtx tctx;
    SnPlayerState p = {0};
    SnEntityWorld w;
    int f;
    sn_s16 min_y = 32767;
    char buf[128];

    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);

    /* SBZ2 idx=0: pos=(240, 1640) -> lid lifts Sonic ~84 px to y ~ 1540 */
    sn_player_init(&p, &tctx, 240, 1624);
    sn_entities_init(&w, act);
    w.steam_tick = 155u; /* 5 frames before burst */
    for (f = 0; f < 60; ++f) {
        step_both(&p, &w, &tctx, 0u, 0u, (sn_u8)f);
        if ((sn_s16)(p.qWorldY >> 8) < min_y) min_y = (sn_s16)(p.qWorldY >> 8);
    }
    snprintf(buf, sizeof(buf), "base=1624 -> peak_y=%d (lift=%d px)", (int)min_y, (int)(1624 - min_y));
    check(min_y <= 1545 && p.on_platform == 1u, "IA79_SteamExhaust_84pxLift", buf);

    /* Steam hazard underneath active lid (steam_tick=20, lid is ~70px up, Sonic at y=1630) */
    sn_player_init(&p, &tctx, 240, 1630);
    p.ring_count = 5u;
    sn_entities_init(&w, act);
    w.steam_tick = 20u;
    step_both(&p, &w, &tctx, 0u, 0u, 20u);
    snprintf(buf, sizeof(buf), "hurt_air=%u rings=%u", (unsigned)p.hurt_air, (unsigned)p.ring_count);
    check(p.hurt_air == 1u && p.ring_count == 0u, "IA79_SteamExhaust_SteamHazard", buf);
}

static void test_crane_claw(void) {
    const SnActDesc *act = sn_act_get(SN_ACT_SBZ_1);
    SnTerrainCtx tctx;
    SnPlayerState p = {0};
    SnEntityWorld w;
    int f, grabbed = 0, released = 0;
    sn_s16 min_y = 32767, end_x = 0, end_y = 0;
    char buf[128];

    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);

    /* SBZ1 idx=88: pos=(7800, 352) u2=30 -> snaps to iy+104 (456), lifts 48 px to iy+56 (408), carries 240 px right to x=8040 */
    sn_player_init(&p, &tctx, 7800, 400);
    sn_entities_init(&w, act);
    for (f = 0; f < 200; ++f) {
        step_both(&p, &w, &tctx, 0u, 0u, (sn_u8)f);
        if (w.ride_kind == 3u) {
            grabbed = 1;
            if ((sn_s16)(p.qWorldY >> 8) < min_y) min_y = (sn_s16)(p.qWorldY >> 8);
        }
        if (grabbed && w.ride_kind == 0u && !released) {
            released = 1;
            end_x = (sn_s16)(p.qWorldX >> 8);
            end_y = (sn_s16)(p.qWorldY >> 8);
            break;
        }
    }
    snprintf(buf, sizeof(buf), "grabbed=%d rel=%d min_y=%d end=(%d,%d)", grabbed, released, (int)min_y, (int)end_x, (int)end_y);
    check(grabbed && released && min_y >= 406 && min_y <= 410 && end_x >= 8035 && end_x <= 8045,
          "IA80_CraneClaw_LiftAndCarry", buf);
}

static void test_pipe_network(sn_u8 act_idx, const char *name,
                              sn_s16 sx, sn_s16 sy, sn_s16 exp_ex, sn_s16 exp_ey, int exp_dir_x) {
    const SnActDesc *act = sn_act_get(act_idx);
    SnTerrainCtx tctx;
    SnPlayerState p = {0};
    SnEntityWorld w;
    int f, entered = 0, exited = 0;
    sn_s16 exit_vx = 0, exit_x = 0, exit_y = 0;
    char buf[128];

    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);
    sn_player_init(&p, &tctx, sx, sy);
    sn_entities_init(&w, act);
    for (f = 0; f < 260; ++f) {
        step_both(&p, &w, &tctx, 0u, 0u, (sn_u8)f);
        if (w.ride_kind == 4u) entered = 1;
        if (entered && w.ride_kind == 8u && !exited) {
            exited = 1;
            exit_x = (sn_s16)(p.qWorldX >> 8);
            exit_y = (sn_s16)(p.qWorldY >> 8);
            exit_vx = p.qSpeedAirX;
            break;
        }
    }
    snprintf(buf, sizeof(buf), "in=%d out=%d at=(%d,%d) exp=(%d,%d) vx=%d",
             entered, exited, (int)exit_x, (int)exit_y, (int)exp_ex, (int)exp_ey, (int)exit_vx);
    check(entered && exited &&
          abs((int)exit_x - (int)exp_ex) <= 24 && abs((int)exit_y - (int)exp_ey) <= 24 &&
          ((exp_dir_x > 0 && exit_vx > 0x0500) || (exp_dir_x < 0 && exit_vx < -0x0500)),
          name, buf);
}

static void test_drop_chute(sn_u8 act_idx, const char *name, sn_s16 sx, sn_s16 sy, sn_s16 exp_end_y) {
    const SnActDesc *act = sn_act_get(act_idx);
    SnTerrainCtx tctx;
    SnPlayerState p = {0};
    SnEntityWorld w;
    int f, entered = 0, exited = 0;
    sn_s16 end_y = 0;
    char buf[128];

    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);
    sn_player_init(&p, &tctx, sx, sy);
    sn_entities_init(&w, act);
    for (f = 0; f < 100; ++f) {
        step_both(&p, &w, &tctx, 0u, 0u, (sn_u8)f);
        if (w.ride_kind == 10u && w.ride_substate == 4u) entered = 1;
        if (entered && w.ride_kind == 0u && !exited) {
            exited = 1;
            end_y = (sn_s16)(p.qWorldY >> 8);
            break;
        }
    }
    snprintf(buf, sizeof(buf), "in=%d out=%d end_y=%d exp=%d", entered, exited, (int)end_y, (int)exp_end_y);
    check(entered && exited && abs((int)end_y - (int)exp_end_y) <= 12, name, buf);
}

static void test_crumble_wide_landing(void) {
    const SnActDesc *act = sn_act_get(SN_ACT_SBZ_1);
    SnTerrainCtx tctx;
    SnPlayerState p = {0};
    SnEntityWorld w;
    int f, landed = 0;
    char buf[128];

    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);

    /* SBZ1 idx=20: IA 24 crumble block at (3616, 1024), 64px wide -> outer edge +26px MUST catch fast fall! */
    sn_player_init(&p, &tctx, 3642, 980);
    p.in_air = 1u;
    p.qSpeedAirY = 0x0700;
    sn_entities_init(&w, act);
    for (f = 0; f < 12; ++f) {
        step_both(&p, &w, &tctx, 0u, 0u, (sn_u8)f);
        if (p.on_platform) { landed = 1; break; }
    }
    snprintf(buf, sizeof(buf), "landed=%d y=%d", landed, (int)(p.qWorldY >> 8));
    check(landed && (p.qWorldY >> 8) == 1008, "IA24_SBZ_Crumble_WideFastFall", buf);
}

static void test_layer_toggle_offset(void) {
    const SnActDesc *act = sn_act_get(SN_ACT_SBZ_2);
    SnTerrainCtx tctx;
    SnPlayerState p = {0};
    SnEntityWorld w;
    char buf[128];

    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);

    /* SBZ2 idx=16: IA 17 at (1312, 800) d2=3, d3=3 -> box X=[1312..1336], Y=[800..824].
     * SA1 toggle_player_layer.c ignores unused d0=-1 (no offset). */
    sn_player_init(&p, &tctx, 1306, 808);
    p.qWorldY = SN_Q(808); /* keep inside Y=[800..824] (avoid init floor snap to 826) */
    p.layer = 1u;
    sn_entities_init(&w, act);
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    if (p.layer == 1u) {
        sn_player_init(&p, &tctx, 1312, 808);
        p.qWorldY = SN_Q(808);
        p.layer = 1u;
        sn_entities_init(&w, act);
        sn_entities_begin_frame(&w);
        sn_entities_step(&w, &p, &tctx, 0u);
        snprintf(buf, sizeof(buf), "layer=%u at x=1312 (ignored unused d0=-1)", (unsigned)p.layer);
        check(p.layer == 0u, "IA17_NoUnusedOffsetD0_SBZ2", buf);
    } else {
        snprintf(buf, sizeof(buf), "layer=%u unexpectedly changed at x=1306 (ix=1312, d0=-1)", (unsigned)p.layer);
        check(0, "IA17_NoUnusedOffsetD0_SBZ2", buf);
    }
}

static void test_z1_loops_regression(void) {
    const SnActDesc *act = sn_act_get(SN_ACT_NGHZ_1);
    SnTerrainCtx tctx;
    SnPlayerState p = {0};
    SnEntityWorld w;
    int f, saw_m3 = 0, saw_m2 = 0, saw_m1 = 0, fell = 0;
    char buf[128];

    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);
    sn_player_init(&p, &tctx, 2740, 350);
    p.qSpeedGround = 0x0800;
    sn_entities_init(&w, act);
    for (f = 0; f < 140; ++f) {
        step_both(&p, &w, &tctx, SN_IN_RIGHT, 0u, (sn_u8)f);
        if (p.ground_mode == 3u) saw_m3 = 1;
        if (p.ground_mode == 2u) saw_m2 = 1;
        if (p.ground_mode == 1u) saw_m1 = 1;
        if (p.dead_timer > 0u) { fell = 1; break; }
    }
    snprintf(buf, sizeof(buf), "end=(%d,%d) m3=%d m2=%d m1=%d fell=%d",
             (int)(p.qWorldX>>8), (int)(p.qWorldY>>8), saw_m3, saw_m2, saw_m1, fell);
    check(!fell && saw_m3 && saw_m2 && saw_m1 && (p.qWorldX >> 8) > 3000,
          "Z1_NGHZ1_Loop1_NoRegression", buf);
}

int main(void) {
    test_conveyors();
    test_security_gate();
    test_hook_rails();
    test_swinging_hook();
    test_swing_rope();
    test_steam_exhaust();
    test_crane_claw();

    /* ALL 5 SBZ Pipe Networks (2 in SBZ1, 3 in SBZ2) */
    test_pipe_network(SN_ACT_SBZ_1, "Pipe_SBZ1_Net1_Right", 5256, 512, 5544, 224, +1);
    test_pipe_network(SN_ACT_SBZ_1, "Pipe_SBZ1_Net2_Right", 6792, 944, 6792, 560, +1);
    test_pipe_network(SN_ACT_SBZ_2, "Pipe_SBZ2_Net1_Right", 1704, 416, 1792, 224, +1);
    test_pipe_network(SN_ACT_SBZ_2, "Pipe_SBZ2_Net2_Right", 6384, 848, 6304, 608, +1);
    test_pipe_network(SN_ACT_SBZ_2, "Pipe_SBZ2_Net3_Left",  6792, 1136, 7416, 656, -1);

    /* ALL 5 SBZ Drop Chutes (1 in SBZ1, 4 in SBZ2) */
    test_drop_chute(SN_ACT_SBZ_1, "DropChute_SBZ1_1", 5824, 352, 608);
    test_drop_chute(SN_ACT_SBZ_2, "DropChute_SBZ2_1", 3232, 592, 1000);
    test_drop_chute(SN_ACT_SBZ_2, "DropChute_SBZ2_2", 3352, 592, 808);
    test_drop_chute(SN_ACT_SBZ_2, "DropChute_SBZ2_3", 6544, 688, 808);
    test_drop_chute(SN_ACT_SBZ_2, "DropChute_SBZ2_4", 6584, 688, 1096);

    test_crumble_wide_landing();
    test_layer_toggle_offset();
    test_z1_loops_regression();

    printf("\nSUMMARY: %d PASS, %d FAIL\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
