#include <stdio.h>
#include <string.h>
#include "src/core/sn_act.h"
#include "src/core/sn_player.h"
#include "src/core/sn_entities.h"
#include "src/audio/sn_sfx.h"
#include "gen_assets/nghz_act1_entities.h"

/* Stub SFX for x64 headless harness */
void sn_sfx_init(void) {}
void sn_sfx_play(sn_u8 id) { (void)id; }
void sn_sfx_step(void) {}

static int g_fails = 0;
#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        printf("  [FAIL] %s\n", msg); \
        g_fails++; \
    } else { \
        printf("  [PASS] %s\n", msg); \
    } \
} while (0)

static void setup_act(int act_idx, SnTerrainCtx *tctx, SnPlayerState *p, SnEntityWorld *w) {
    const SnActDesc *act = sn_act_get((sn_u8)act_idx);
    memset(tctx, 0, sizeof(*tctx));
    memset(p, 0, sizeof(*p));
    memset(w, 0, sizeof(*w));
    tctx->map = act->coll_map;
    sn_div12_caches_clear(tctx);
    sn_player_init(p, tctx, act->spawn_x, act->spawn_y);
    sn_entities_init(w, act);
}

static void step_world(SnTerrainCtx *tctx, SnPlayerState *p, SnEntityWorld *w,
                       sn_u8 held, sn_u8 pressed, sn_u8 tick) {
    const SnActDesc *act = w->act;
    sn_entities_begin_frame(w);
    sn_player_step(p, tctx, held, pressed, act->ring_x, act->ring_y, act->ring_count);
    sn_entities_step(w, p, tctx, tick);
}

static void snap_cam(SnPlayerState *p, sn_s16 x, sn_s16 y) {
    p->cam_x = (sn_s16)(x - 80);
    p->cam_y = (sn_s16)(y - 80);
    if (p->cam_x < 0) p->cam_x = 0;
    if (p->cam_y < 0) p->cam_y = 0;
}

int main(void) {
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;

    printf("=== 1. Single-Layer Floor Fall-Through & Continuity Tests ===\n");
    /* 1A. Act 2 front-only 2688px lower ground (x=6200, y=820) entered on WRONG layer=1 */
    {
        int f;
        int fell = 0;
        setup_act(1, &tctx, &p, &w);
        /* Place Sonic above Act 2 x=6200, y=820 on WRONG layer=1 (map_back is empty air there!) */
        p.qWorldX = SN_Q(6200);
        p.qWorldY = SN_Q(820);
        p.layer = 1u;
        p.in_air = 1u;
        p.ring_count = 10u; /* survive patrolling Gamigami at x=6376 */
        p.qSpeedAirY = 0x0200;
        snap_cam(&p, 6200, 820);
        for (f = 0; f < 180; ++f) {
            step_world(&tctx, &p, &w, SN_IN_RIGHT, 0u, (sn_u8)f);
            if (p.dead_timer > 0u) { fell = 1; break; }
        }
        printf("    Act 2 x=6200 lower wrong-layer drop: end=(%d,%d) layer=%u in_air=%u fell=%d\n",
               (int)(p.qWorldX >> 8), (int)(p.qWorldY >> 8), p.layer, p.in_air, fell);
        CHECK(!fell && p.layer == 0u && (p.qWorldX >> 8) > 6400,
              "Act 2 front-only x=6200 auto-switches layer 1->0 and stays grounded");
    }

    /* 1B. Act 2 x=5700 -> 6100 continuous ground run on lower path (below toggle box!) */
    {
        int f;
        int fell = 0;
        setup_act(1, &tctx, &p, &w);
        p.qWorldX = SN_Q(5660);
        p.qWorldY = SN_Q(1010);
        p.layer = 1u;
        p.in_air = 1u;
        for (f = 0; f < 220; ++f) {
            step_world(&tctx, &p, &w, SN_IN_RIGHT, 0u, (sn_u8)f);
            if (p.dead_timer > 0u) { fell = 1; break; }
        }
        printf("    Act 2 x=5660..6100 transition: end=(%d,%d) layer=%u fell=%d\n",
               (int)(p.qWorldX >> 8), (int)(p.qWorldY >> 8), p.layer, fell);
        CHECK(!fell && (p.qWorldX >> 8) > 5950,
              "Act 2 x=5660..6100 stays grounded across map_back->map_front seam");
    }

    /* 1C. Act 1 front-only bridge x=3900 with WRONG layer=1 */
    {
        int f;
        int landed = 0;
        setup_act(0, &tctx, &p, &w);
        p.qWorldX = SN_Q(3900);
        p.qWorldY = SN_Q(420);
        p.layer = 1u;
        p.in_air = 1u;
        p.qSpeedAirY = 0x0100;
        for (f = 0; f < 120; ++f) {
            step_world(&tctx, &p, &w, 0u, 0u, (sn_u8)f);
            if (!p.in_air) { landed = 1; break; }
        }
        printf("    Act 1 front-only x=3900 drop: end=(%d,%d) layer=%u landed=%d\n",
               (int)(p.qWorldX >> 8), (int)(p.qWorldY >> 8), p.layer, landed);
        CHECK(landed && p.layer == 0u,
              "Act 1 front-only x=3900 auto-switches layer 1->0 and lands");
    }

    /* 1D. Act 2 back-only x=1200 with WRONG layer=0 */
    {
        int f;
        int landed = 0;
        setup_act(1, &tctx, &p, &w);
        p.qWorldX = SN_Q(1200);
        p.qWorldY = SN_Q(700);
        p.layer = 0u;
        p.in_air = 1u;
        for (f = 0; f < 160; ++f) {
            step_world(&tctx, &p, &w, 0u, 0u, (sn_u8)f);
            if (!p.in_air) { landed = 1; break; }
        }
        printf("    Act 2 back-only x=1200 wrong-layer drop: end=(%d,%d) layer=%u landed=%d\n",
               (int)(p.qWorldX >> 8), (int)(p.qWorldY >> 8), p.layer, landed);
        CHECK(landed && p.layer == 1u,
              "Act 2 back-only x=1200 auto-switches layer 0->1 and lands");
    }

    printf("\n=== 2. Fast-Fall Semi-Solid Anti-Tunneling Test ===\n");
    {
        /* Act 2 MiniLoop 1 lip at x=2720, y=1152..1160 is a thin 16px semi-solid platform */
        int f;
        int landed_y = -1;
        setup_act(1, &tctx, &p, &w);
        p.qWorldX = SN_Q(2720);
        p.qWorldY = SN_Q(1110);
        p.layer = 1u;
        p.in_air = 1u;
        p.qSpeedAirY = 0x0800; /* terminal velocity +8 px/frame */
        for (f = 0; f < 30; ++f) {
            step_world(&tctx, &p, &w, 0u, 0u, (sn_u8)f);
            if (!p.in_air) { landed_y = (int)(p.qWorldY >> 8); break; }
        }
        printf("    Terminal-velocity semi-solid drop at x=2720: landed_y=%d\n", landed_y);
        CHECK(landed_y > 1125 && landed_y < 1165,
              "Terminal-velocity (+8 px/f) fast-fall lands on thin semi-solid without tunneling");
    }

    printf("\n=== 3. Act 2 MiniLoop 1 Traversal Test (x=2600 -> 2820) ===\n");
    {
        int f;
        int max_x = 0, min_y_after = 9999;
        setup_act(1, &tctx, &p, &w);
        p.qWorldX = SN_Q(2600);
        p.qWorldY = SN_Q(1186);
        p.layer = 1u;
        p.in_air = 0u;
        p.qSpeedGround = 0x0400;
        for (f = 0; f < 240; ++f) {
            step_world(&tctx, &p, &w, SN_IN_RIGHT, 0u, (sn_u8)f);
            if ((int)(p.qWorldX >> 8) > max_x) max_x = (int)(p.qWorldX >> 8);
            if (f > 20 && (int)(p.qWorldY >> 8) < min_y_after) min_y_after = (int)(p.qWorldY >> 8);
        }
        printf("    Act 2 MiniLoop 1: end=(%d,%d) max_x=%d min_y=%d\n",
               (int)(p.qWorldX >> 8), (int)(p.qWorldY >> 8), max_x, min_y_after);
        CHECK(min_y_after < 1070 && max_x > 2780,
              "Act 2 MiniLoop 1 rockets Sonic cleanly up over y=1056 cliff and continues right");
    }

    printf("\n=== 4. Vertical Moving Platform Ride Test ===\n");
    {
        /* Find first vertical moving SN_IA_PLATFORM_THIN in Act 1 or Act 2 */
        const SnActDesc *act = sn_act_get(0);
        sn_u16 pi = 0xFFFFu;
        sn_u16 i;
        int act_used = 0;
        for (i = 0u; i < act->ia_count; ++i) {
            if (act->ia_type[i] == SN_IA_PLATFORM_THIN && act->ia_d3[i] > 2u && act->ia_d2[i] <= act->ia_d3[i]) {
                pi = i; break;
            }
        }
        if (pi == 0xFFFFu) {
            act_used = 1;
            act = sn_act_get(1);
            for (i = 0u; i < act->ia_count; ++i) {
                if (act->ia_type[i] == SN_IA_PLATFORM_THIN && act->ia_d3[i] > 2u && act->ia_d2[i] <= act->ia_d3[i]) {
                    pi = i; break;
                }
            }
        }
        if (pi != 0xFFFFu) {
            int f, drops = 0;
            setup_act(act_used, &tctx, &p, &w);
            p.qWorldX = SN_Q(act->ia_x[pi]);
            p.qWorldY = SN_Q(act->ia_y[pi] - 24);
            p.in_air = 1u;
            p.qSpeedAirY = 0x0100;
            for (f = 0; f < 180; ++f) {
                step_world(&tctx, &p, &w, 0u, 0u, (sn_u8)f);
                if (f > 10 && !p.on_platform) drops++;
            }
            printf("    Vertical moving platform Act %d IA[%u] at (%u,%u): drops=%d/170\n",
                   act_used + 1, pi, act->ia_x[pi], act->ia_y[pi], drops);
            CHECK(drops == 0, "Vertical moving platform carries Sonic smoothly across full sine cycle");
        }
    }

    printf("\n=== 5. Act 1 Round Loop Regression Test ===\n");
    {
        /* Act 1 Loop 1 at x~2750..3050 (run from booster at x=2560, y=560) */
        int f;
        int saw_m3 = 0, saw_m2 = 0, saw_m1 = 0, saw_wall_anim = 0;
        setup_act(0, &tctx, &p, &w);
        p.qWorldX = SN_Q(2650);
        p.qWorldY = SN_Q(560);
        p.layer = 1u;
        p.in_air = 1u;
        p.qSpeedAirX = 0x0780;
        snap_cam(&p, 2650, 560);
        for (f = 0; f < 180; ++f) {
            step_world(&tctx, &p, &w, SN_IN_RIGHT, 0u, (sn_u8)f);
            if (p.ground_mode == 3u) saw_m3 = 1;
            if (p.ground_mode == 2u) saw_m2 = 1;
            if (p.ground_mode == 1u) saw_m1 = 1;
            if (p.anim_frame >= SN_FRAME_WALL_RUN0 && p.anim_frame < SN_FRAME_WALL_RUN0 + 4u) saw_wall_anim = 1;
            if (f < 90 && (p.ground_mode != 0u || f % 10 == 0)) {
                printf("      loop f=%2d pos=(%d,%d) spd=%d mode=%u rot=%02X layer=%u air=%u\n",
                       f, (int)(p.qWorldX>>8), (int)(p.qWorldY>>8), p.qSpeedGround, p.ground_mode, p.rotation, p.layer, p.in_air);
            }
        }
        printf("    Act 1 Loop 1: end=(%d,%d) m3=%d m2=%d m1=%d wall_anim=%d\n",
               (int)(p.qWorldX >> 8), (int)(p.qWorldY >> 8), saw_m3, saw_m2, saw_m1, saw_wall_anim);
        CHECK(saw_m3 && saw_m2 && saw_m1 && saw_wall_anim && (p.qWorldX >> 8) > 3050,
              "Act 1 360-degree loop preserves full 4-quadrant adhesion and wall-run animation");
    }

    printf("\n=== 6. New Sonic & Object Animations Coverage Test ===\n");
    {
        int f;
        int saw_excl = 0, saw_tap = 0, saw_crouch = 0, saw_lookup = 0;
        int saw_spindash = 0, saw_slide = 0, saw_somersault = 0;
        int saw_airdash = 0, saw_instashield = 0, saw_skid = 0;
        int saw_peelout = 0, saw_fall = 0, saw_bal_fwd = 0, saw_bal_bwd = 0;
        int saw_spring_ext = 0, saw_spring_spin = 0, saw_spring_flip = 0;
        int saw_booster1 = 0, saw_booster2 = 0, saw_cp_on0 = 0, saw_cp_on1 = 0;
        int saw_expl1 = 0, saw_expl2 = 0, saw_expl3 = 0, saw_goal_spin = 0;

        setup_act(0, &tctx, &p, &w);
        /* Impatient idle */
        for (f = 0; f < 210; ++f) {
            step_world(&tctx, &p, &w, 0u, 0u, (sn_u8)f);
            if (p.anim_frame == SN_FRAME_IDLE_EXCL) saw_excl = 1;
            if (p.anim_frame == SN_FRAME_IDLE_TAP0 || p.anim_frame == SN_FRAME_IDLE_TAP1) saw_tap = 1;
        }
        /* Crouch & Spindash */
        step_world(&tctx, &p, &w, SN_IN_DOWN, 0u, 0u);
        if (p.anim_frame == SN_FRAME_CROUCH) saw_crouch = 1;
        step_world(&tctx, &p, &w, SN_IN_DOWN | SN_IN_B, SN_IN_B, 1u);
        if (p.anim_frame == SN_FRAME_SPINDASH || p.anim_frame == SN_FRAME_SPINDASH1) saw_spindash = 1;
        /* Look Up */
        setup_act(0, &tctx, &p, &w);
        step_world(&tctx, &p, &w, SN_IN_UP, 0u, 0u);
        if (p.anim_frame == SN_FRAME_LOOKUP) saw_lookup = 1;
        /* Somersault (slow attack) */
        step_world(&tctx, &p, &w, SN_IN_A, SN_IN_A, 1u);
        if (p.anim_frame == SN_FRAME_SOMERSAULT || p.anim_frame == SN_FRAME_SOMERSAULT1) saw_somersault = 1;
        /* Slide Kick (fast attack) & Peel-Out & Skid */
        setup_act(0, &tctx, &p, &w);
        p.qSpeedGround = 0x0600;
        step_world(&tctx, &p, &w, SN_IN_RIGHT, 0u, 0u);
        if (p.anim_frame >= SN_FRAME_PEELOUT0 && p.anim_frame <= SN_FRAME_PEELOUT0 + 3u) saw_peelout = 1;
        step_world(&tctx, &p, &w, SN_IN_LEFT, 0u, 1u);
        if (p.anim_frame == SN_FRAME_SKID || p.anim_frame == SN_FRAME_SKID1) saw_skid = 1;
        p.qSpeedGround = 0x0380;
        step_world(&tctx, &p, &w, SN_IN_RIGHT | SN_IN_A, SN_IN_A, 2u);
        if (p.anim_frame == SN_FRAME_SLIDE || p.anim_frame == SN_FRAME_SLIDE1) saw_slide = 1;
        /* Mid-air Insta-Shield, Air-Dash, Air Fall */
        setup_act(0, &tctx, &p, &w);
        p.in_air = 1u; p.qSpeedAirY = 0x0100; p.qWorldY -= SN_Q(40);
        step_world(&tctx, &p, &w, 0u, 0u, 0u);
        if (p.anim_frame == SN_FRAME_AIR_FALL0 || p.anim_frame == SN_FRAME_AIR_FALL1) saw_fall = 1;
        step_world(&tctx, &p, &w, SN_IN_A, SN_IN_A, 1u);
        if (p.anim_frame == SN_FRAME_INSTASHIELD || p.anim_frame == SN_FRAME_INSTASHIELD1) saw_instashield = 1;
        p.attack_kind = SN_ATK_NONE; p.attack_timer = 0u;
        step_world(&tctx, &p, &w, SN_IN_B, SN_IN_B, 2u);
        if (p.anim_frame == SN_FRAME_AIRDASH || p.anim_frame == SN_FRAME_AIRDASH1) saw_airdash = 1;

        /* Edge Balance Fwd & Bwd on Act 2 MiniLoop lip right edge (x=2712 has air left, solid right at y=1152!) */
        setup_act(1, &tctx, &p, &w);
        p.qWorldX = SN_Q(2714);
        p.qWorldY = SN_Q(1138);
        p.layer = 1u; p.in_air = 0u; p.qSpeedGround = 0; p.facing_left = 1u;
        step_world(&tctx, &p, &w, 0u, 0u, 0u);
        if (p.anim_frame == SN_FRAME_BALANCE_FWD0 || p.anim_frame == SN_FRAME_BALANCE_FWD1) saw_bal_fwd = 1;
        p.facing_left = 0u;
        step_world(&tctx, &p, &w, 0u, 0u, 1u);
        if (p.anim_frame == SN_FRAME_BALANCE_BWD0 || p.anim_frame == SN_FRAME_BALANCE_BWD1) saw_bal_bwd = 1;

        /* Object animations: Spring boing + Spring Twirl + Spring Flip + Booster + Checkpoint + Explosion + Goal */
        {
            const SnActDesc *a1 = sn_act_get(0);
            sn_u16 i;
            setup_act(0, &tctx, &p, &w);
            /* Trigger an up spring */
            for (i = 0u; i < a1->ia_count; ++i) {
                if (a1->ia_type[i] == SN_IA_SPRING_UP && (a1->ia_d0[i] & 1)) {
                    p.qWorldX = SN_Q(a1->ia_x[i]);
                    p.qWorldY = SN_Q(a1->ia_y[i] - 10);
                    snap_cam(&p, a1->ia_x[i], a1->ia_y[i]);
                    for (f = 0; f < 16; ++f) {
                        sn_u8 d;
                        step_world(&tctx, &p, &w, 0u, 0u, (sn_u8)f);
                        if (p.anim_frame >= SN_FRAME_SPRING_SPIN0 && p.anim_frame <= SN_FRAME_SPRING_SPIN0 + 3u)
                            saw_spring_spin = 1;
                        for (d = 0u; d < w.draw_count; ++d) {
                            if (w.draw_objs[d].spr_id == OBJ_SPR_SPRING_UP_EXT) saw_spring_ext = 1;
                        }
                    }
                    break;
                }
            }
            /* Trigger a diagonal spring for 4-frame SPRING_FLIP */
            for (i = 0u; i < a1->ia_count; ++i) {
                if (a1->ia_type[i] == SN_IA_SPRING_BIG_UPRIGHT || a1->ia_type[i] == SN_IA_SPRING_SMALL_UPRIGHT) {
                    setup_act(0, &tctx, &p, &w);
                    p.qWorldX = SN_Q(a1->ia_x[i]);
                    p.qWorldY = SN_Q(a1->ia_y[i] - 10);
                    snap_cam(&p, a1->ia_x[i], a1->ia_y[i]);
                    for (f = 0; f < 16; ++f) {
                        step_world(&tctx, &p, &w, 0u, 0u, (sn_u8)f);
                        if (p.anim_frame >= SN_FRAME_SPRING_FLIP0 && p.anim_frame <= SN_FRAME_SPRING_FLIP0 + 3u)
                            saw_spring_flip = 1;
                    }
                    break;
                }
            }
            /* Booster animation */
            for (i = 0u; i < a1->ia_count; ++i) {
                if (a1->ia_type[i] == SN_IA_BOOSTER) {
                    setup_act(0, &tctx, &p, &w);
                    p.qWorldX = SN_Q(a1->ia_x[i] - 40);
                    p.qWorldY = SN_Q(a1->ia_y[i] - 16);
                    snap_cam(&p, a1->ia_x[i], a1->ia_y[i]);
                    for (f = 0; f < 24; ++f) {
                        sn_u8 d;
                        step_world(&tctx, &p, &w, 0u, 0u, (sn_u8)f);
                        for (d = 0u; d < w.draw_count; ++d) {
                            if (w.draw_objs[d].spr_id == OBJ_SPR_BOOSTER_1) saw_booster1 = 1;
                            if (w.draw_objs[d].spr_id == OBJ_SPR_BOOSTER_2) saw_booster2 = 1;
                        }
                    }
                    break;
                }
            }
            /* Checkpoint flashing */
            for (i = 0u; i < a1->ia_count; ++i) {
                if (a1->ia_type[i] == SN_IA_CHECKPOINT) {
                    setup_act(0, &tctx, &p, &w);
                    p.qWorldX = SN_Q(a1->ia_x[i]);
                    p.qWorldY = SN_Q(a1->ia_y[i] - 14);
                    snap_cam(&p, a1->ia_x[i], a1->ia_y[i]);
                    for (f = 0; f < 24; ++f) {
                        sn_u8 d;
                        step_world(&tctx, &p, &w, 0u, 0u, (sn_u8)f);
                        for (d = 0u; d < w.draw_count; ++d) {
                            if (w.draw_objs[d].spr_id == OBJ_SPR_CHECKPOINT_ON0) saw_cp_on0 = 1;
                            if (w.draw_objs[d].spr_id == OBJ_SPR_CHECKPOINT_ON1) saw_cp_on1 = 1;
                        }
                    }
                    break;
                }
            }
            /* 4-frame Explosion + Goal Spin (bottom-most goalpost in sorted column) */
            for (i = 0u; i < a1->ia_count; ++i) {
                if (a1->ia_type[i] == SN_IA_STAGE_GOAL &&
                    (i + 1u == a1->ia_count || a1->ia_type[i + 1u] != SN_IA_STAGE_GOAL)) {
                    setup_act(0, &tctx, &p, &w);
                    p.qWorldX = SN_Q(a1->ia_x[i] + 4);
                    p.qWorldY = SN_Q(a1->ia_y[i] - 14);
                    snap_cam(&p, a1->ia_x[i], a1->ia_y[i]);
                    sn_entities_spawn_particle(&w, a1->ia_x[i], a1->ia_y[i] - 20, OBJ_SPR_EXPLOSION, 16u);
                    for (f = 0; f < 24; ++f) {
                        sn_u8 d;
                        step_world(&tctx, &p, &w, 0u, 0u, (sn_u8)f);
                        for (d = 0u; d < w.draw_count; ++d) {
                            if (w.draw_objs[d].spr_id == OBJ_SPR_EXPLOSION_1) saw_expl1 = 1;
                            if (w.draw_objs[d].spr_id == OBJ_SPR_EXPLOSION_2) saw_expl2 = 1;
                            if (w.draw_objs[d].spr_id == OBJ_SPR_EXPLOSION_3) saw_expl3 = 1;
                            if (w.draw_objs[d].spr_id == OBJ_SPR_GOAL_SPIN1 || w.draw_objs[d].spr_id == OBJ_SPR_GOAL_SPIN2)
                                saw_goal_spin = 1;
                        }
                    }
                    break;
                }
            }
        }
        printf("    obj flags: spr_ext=%d spr_spin=%d spr_flip=%d b1=%d b2=%d cp0=%d cp1=%d e1=%d e2=%d e3=%d goal=%d\n",
               saw_spring_ext, saw_spring_spin, saw_spring_flip, saw_booster1, saw_booster2,
               saw_cp_on0, saw_cp_on1, saw_expl1, saw_expl2, saw_expl3, saw_goal_spin);

        CHECK(saw_excl && saw_tap, "Impatient Idle (! pop + foot tap)");
        CHECK(saw_crouch && saw_lookup && saw_spindash, "Crouch, Look Up, and authentic Spindash");
        CHECK(saw_somersault && saw_slide && saw_airdash && saw_instashield, "Somersault, Slide Kick, Air-Dash, and Insta-Shield");
        CHECK(saw_peelout && saw_skid && saw_fall, "Peel-Out top speed, Skid/Brake, and 2-frame Air Fall");
        CHECK(saw_bal_fwd && saw_bal_bwd, "Forward & Backward Edge Balance on real Act 2 ledge");
        CHECK(saw_spring_ext && saw_spring_spin && saw_spring_flip, "Spring boing extension + 4f Twirl + 4f Flip");
        CHECK(saw_booster1 && saw_booster2 && saw_cp_on0 && saw_cp_on1, "Animated Booster rollers + flashing activated Checkpoint");
        CHECK(saw_expl1 && saw_expl2 && saw_expl3 && saw_goal_spin, "4-frame Badnik Explosion + spinning Goal Signpost");
    }

    printf("\nTOTAL FAILURES: %d\n", g_fails);
    return g_fails ? 1 : 0;
}
