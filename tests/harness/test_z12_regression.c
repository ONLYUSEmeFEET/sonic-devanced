#include <stdio.h>
#include <stdlib.h>
#include "sn_types.h"
#include "sn_act.h"
#include "sn_terrain.h"
#include "sn_player.h"
#include "sn_entities.h"
#include "sn_boss_z2.h"
#include "nghz_act1_entities.h"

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
    int i;

    printf("=== Zone 1 & Zone 2 Retail Parity Tests ===\n");

    /* 1. Spindash Normal & Speed Shoes release tables */
    init_act(SN_ACT_NGHZ_1, &act, &tctx, &p, &w);
    sn_player_step(&p, &tctx, SN_IN_DOWN, SN_IN_B, 0, 0, 0); /* start spindash, charge=0 */
    sn_player_step(&p, &tctx, 0u, 0u, 0, 0, 0); /* release with 0 extra revs -> 0x0600 */
    check(p.qSpeedGround == 0x0600 && p.cam_delay == 10u && p.rolling == 1u,
          "Spindash 0-rev normal releases at 0x0600 with 10f cam_delay");

    init_act(SN_ACT_NGHZ_1, &act, &tctx, &p, &w);
    p.speed_timer = 600u;
    sn_player_step(&p, &tctx, SN_IN_DOWN, SN_IN_B, 0, 0, 0);
    for (i = 0; i < 4; ++i) {
        sn_player_step(&p, &tctx, SN_IN_DOWN, SN_IN_B, 0, 0, 0);
    }
    sn_player_step(&p, &tctx, 0u, 0u, 0, 0, 0);
    check(p.qSpeedGround >= 0x0AE0 && p.qSpeedGround <= 0x0B40,
          "Spindash 4-rev Speed Shoes releases at retail 0x0AE0..0x0B40");

    /* 2. Asymmetric Rolling vs Normal Slope Gravity */
    init_act(SN_ACT_NGHZ_1, &act, &tctx, &p, &w);
    p.rotation = 0x20u; /* 45-deg downhill slope (+sin) */
    p.qSpeedGround = 0x0300;
    p.rolling = 0u;
    sn_player_step(&p, &tctx, 0u, 0u, 0, 0, 0);
    {
        sn_s16 norm_spd = p.qSpeedGround;
        init_act(SN_ACT_NGHZ_1, &act, &tctx, &p, &w);
        p.rotation = 0x20u;
        p.qSpeedGround = 0x0300;
        p.rolling = 1u;
        sn_player_step(&p, &tctx, 0u, 0u, 0, 0, 0);
        check(p.qSpeedGround > norm_spd + 0x0010,
              "Downhill rolling slope gravity accelerates faster than normal run");
    }

    /* 3. Sonic 3-Stage Ground A Combo (Roll -> Somersault -> Slide) & Spinning Backjump */
    init_act(SN_ACT_NGHZ_1, &act, &tctx, &p, &w);
    sn_player_step(&p, &tctx, SN_IN_A, SN_IN_A, 0, 0, 0);
    check(p.combo_stage == 1u && p.attack_kind == SN_ATK_ROLL && p.qSpeedGround == 0x0200,
          "Ground A Stage 1: Roll at +0x0200");
    sn_player_step(&p, &tctx, SN_IN_A, SN_IN_A, 0, 0, 0);
    check(p.combo_stage == 2u && p.attack_kind == SN_ATK_SOMERSAULT && p.qSpeedGround == 0x0300,
          "Ground A Stage 2: Somersault at +0x0300");
    sn_player_step(&p, &tctx, SN_IN_A, SN_IN_A, 0, 0, 0); /* queue Slide */
    for (i = 0; i < 20 && p.combo_stage == 2u; ++i) {
        sn_player_step(&p, &tctx, 0u, 0u, 0, 0, 0);
    }
    check(p.combo_stage == 3u && p.attack_kind == SN_ATK_SLIDE && p.qSpeedGround >= 0x03C0,
          "Ground A Stage 3: Slide at +0x0400");

    init_act(SN_ACT_NGHZ_1, &act, &tctx, &p, &w);
    sn_player_step(&p, &tctx, SN_IN_A, SN_IN_A, 0, 0, 0);
    sn_player_step(&p, &tctx, SN_IN_A, SN_IN_A, 0, 0, 0);
    sn_player_step(&p, &tctx, SN_IN_B, SN_IN_B, 0, 0, 0); /* queue Backjump */
    for (i = 0; i < 22 && !p.in_air; ++i) {
        sn_player_step(&p, &tctx, 0u, 0u, 0, 0, 0);
    }
    check(p.in_air == 1u && p.rolling == 1u && p.qSpeedAirX < 0 && p.qSpeedAirY < -0x0400,
          "Ground A Stage 2 + B: Spinning Backjump launches backward & up");

    /* 4. Boosters direction strictly from d1 (SBZ2 #37 d1=88 -> LEFT; NGHZ2 #40 type=32 d1=0 -> RIGHT) */
    init_act(SN_ACT_SBZ_2, &act, &tctx, &p, &w);
    p.qWorldX = SN_Q(1960);
    p.qWorldY = SN_Q(1344);
    p.cam_x = 1900; p.cam_y = 1280;
    p.in_air = 0u;
    p.qSpeedGround = 0x0100;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    check(p.qSpeedGround == -0x0C00 && p.facing_left == 1u,
          "SBZ2 Booster #37 (type=31, d1=88) boosts LEFT at -0x0C00");

    init_act(SN_ACT_NGHZ_2, &act, &tctx, &p, &w);
    p.qWorldX = SN_Q(4072);
    p.qWorldY = SN_Q(376);
    p.cam_x = 4000; p.cam_y = 320;
    p.in_air = 0u;
    p.qSpeedGround = 0x0100;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    check(p.qSpeedGround == 0x0C00 && p.facing_left == 0u,
          "NGHZ2 Booster #40 (type=32, d1=0) boosts RIGHT at +0x0C00");

    /* Airborne over booster must NOT boost */
    p.qSpeedGround = 0x0100;
    p.qSpeedAirX = 0x0100;
    p.in_air = 1u;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 1u);
    check(p.qSpeedAirX == 0x0100,
          "Booster does not trigger while airborne");

    /* 5. Small Diagonal Spring (IA 14 in NGHZ1 at x=2400, y=312, d0=0) -> full 0x0780 */
    init_act(SN_ACT_NGHZ_1, &act, &tctx, &p, &w);
    p.qWorldX = SN_Q(2400);
    p.qWorldY = SN_Q(304);
    p.cam_x = 2340; p.cam_y = 240;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    check(p.qSpeedAirX == -0x0780 && p.qSpeedAirY == -0x0780,
          "Small Diagonal Spring IA 14 uses full retail sData0Accel (-0x0780, -0x0780)");

    /* 6. Incline Ramp (IA 26 in NGHZ1 at x=8200, y=768, d0=1) -> vy=-0x0800, vx+=0x0400 */
    init_act(SN_ACT_NGHZ_1, &act, &tctx, &p, &w);
    p.qWorldX = SN_Q(8208);
    p.qWorldY = SN_Q(780);
    p.cam_x = 8150; p.cam_y = 700;
    p.in_air = 0u;
    p.qSpeedGround = 0x0500;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    check(p.in_air == 1u && p.qSpeedAirY == -0x0800 && p.qSpeedAirX == 0x0900,
          "Incline Ramp IA 26 launches at retail vy=-0x0800 and vx=cur+0x0400");

    /* 7. Grind Rail Start (IA 19) layer flip & End (IA 20) extra jump */
    init_act(SN_ACT_NGHZ_1, &act, &tctx, &p, &w);
    p.layer = 1u;
    p.qWorldX = SN_Q(3740);
    p.qWorldY = SN_Q(736);
    p.cam_x = 3680; p.cam_y = 660;
    p.in_air = 1u;
    p.qSpeedAirX = 0x0400;
    p.qSpeedAirY = 0x0100;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    check(p.grinding == 1u && p.layer == 0u,
          "Grind Rail Start IA 19 enters grind and flips layer 1 -> 0");

    p.qWorldX = SN_Q(4264);
    p.qWorldY = SN_Q(1240);
    p.cam_x = 4200; p.cam_y = 1160;
    p.last_pad_held = SN_IN_B;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 1u);
    check(p.grinding == 0u && p.layer == 1u && p.qSpeedAirY == -0x0600,
          "Grind Rail End IA 20 extra-jumps at -0x0600 and flips layer 0 -> 1");

    /* 8. Kiki (EN 0) climbs vertical palm trunk [1160..1216] & throws bomb */
    init_act(SN_ACT_NGHZ_1, &act, &tctx, &p, &w);
    p.qWorldX = SN_Q(4800);
    p.qWorldY = SN_Q(1160);
    p.cam_x = 4780; p.cam_y = 1100;
    {
        sn_s16 min_ky = 9999, max_ky = -9999;
        int threw_bomb = 0;
        /* SA1 kiki.c Task_KikiMain: throws only on every 2nd top crossing (unk3E even), ~2 climb cycles */
        for (i = 0; i < 260; ++i) {
            sn_u8 j;
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)i);
            for (j = 0u; j < SN_MAX_ACTIVE_ENEMIES; ++j) {
                if (w.enemies[j].active && w.enemies[j].type == SN_ENEMY_KIKI) {
                    if (w.enemies[j].y < min_ky) min_ky = w.enemies[j].y;
                    if (w.enemies[j].y > max_ky) max_ky = w.enemies[j].y;
                }
            }
            for (j = 0u; j < SN_MAX_PROJS; ++j) {
                if (w.projs[j].active && w.projs[j].spr_id == OBJ_SPR_PROJ_BOMB) {
                    threw_bomb = 1;
                }
            }
        }
        check(max_ky - min_ky >= 48 && threw_bomb,
              "Kiki (EN 0) climbs palm tree >=48px and throws bomb at top");
    }

    /* 9. Rhinotank (EN 3) revs up (25f) and charges at -Q(3) (-0x0300) when Sonic stands ahead */
    init_act(SN_ACT_NGHZ_1, &act, &tctx, &p, &w);
    p.qWorldX = SN_Q(6860); /* 52 px left of Rhinotank @ 6912 */
    p.qWorldY = SN_Q(448);
    p.cam_x = 6820; p.cam_y = 380;
    {
        int revved = 0;
        int charged = 0;
        for (i = 0; i < 40; ++i) {
            sn_u8 j;
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)i);
            for (j = 0u; j < SN_MAX_ACTIVE_ENEMIES; ++j) {
                if (w.enemies[j].active && w.enemies[j].type == SN_ENEMY_RHINOTANK) {
                    if (w.enemies[j].state == 1u) {
                        revved = 1;
                    }
                    if (w.enemies[j].state == 0u && w.enemies[j].max_y == 1 && w.enemies[j].vx == -0x0300) {
                        charged = 1;
                    }
                }
            }
        }
        check(revved && charged, "Rhinotank (EN 3) revs up and charges at -0x0300 Q8.8 when Sonic is ahead");
    }

    /* 10. KeroKero (EN 4) sits still when Sonic > 80px away, leaps when within 80px */
    init_act(SN_ACT_NGHZ_1, &act, &tctx, &p, &w);
    p.qWorldX = SN_Q(7490); /* 126 px left of KeroKero @ 7616 */
    p.qWorldY = SN_Q(1040);
    p.cam_x = 7490; p.cam_y = 980;
    {
        int leaped_far = 0, leaped_near = 0;
        for (i = 0; i < 30; ++i) {
            sn_u8 j;
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)i);
            for (j = 0u; j < SN_MAX_ACTIVE_ENEMIES; ++j) {
                if (w.enemies[j].active && w.enemies[j].type == SN_ENEMY_KEROKERO && w.enemies[j].state == 1u) {
                    leaped_far = 1;
                }
            }
        }
        p.qWorldX = SN_Q(7576); /* 40 px away */
        for (i = 0; i < 20; ++i) {
            sn_u8 j;
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)(30 + i));
            for (j = 0u; j < SN_MAX_ACTIVE_ENEMIES; ++j) {
                if (w.enemies[j].active && w.enemies[j].type == SN_ENEMY_KEROKERO && w.enemies[j].state == 1u) {
                    leaped_near = 1;
                }
            }
        }
        check(!leaped_far && leaped_near,
              "KeroKero (EN 4) waits when Sonic > 80px away and leaps when within 80px");
    }

    /* 11. Badnik bounce inverts falling velocity (0x100C2D60) */
    init_act(SN_ACT_NGHZ_1, &act, &tctx, &p, &w);
    p.qWorldX = SN_Q(1448);
    p.qWorldY = SN_Q(284);
    p.cam_x = 1400; p.cam_y = 220;
    p.in_air = 1u;
    p.rolling = 1u;
    p.qSpeedAirY = 0x0520;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    check(p.qSpeedAirY == -0x0520,
          "Badnik defeat bounce inverts falling qSpeedAirY (+0x0520 -> -0x0520)");

    /* 12. Wall Pole (IA 45 in NGHZ1 @ 6768, 1080): grabs while rising, whips up 58px, launches -0x0780 */
    init_act(SN_ACT_NGHZ_1, &act, &tctx, &p, &w);
    p.qWorldX = SN_Q(6752);
    p.qWorldY = SN_Q(1094); /* dy = +14, Sonic rising into bar from below! */
    p.cam_x = 6700; p.cam_y = 1020;
    p.in_air = 1u;
    p.qSpeedAirY = -0x0300;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    {
        int grabbed = (w.ride_kind == 9u && p.hanging == 1u && p.ia_override == 1u);
        for (i = 1; i <= 15 && w.ride_kind == 9u; ++i) {
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)i);
        }
        check(grabbed && w.ride_kind == 0u && p.qSpeedAirY == -0x0780 && (p.qWorldY >> 8) < 1056,
              "Wall Pole IA 45 grabs while rising, whips up >40px, launches -0x0780");
    }

    /* 13. Horizontal Spring Right (IA 11 in NGHZ1 @ 6432, 1184, d0=1): activates at standing height & bottom-anchored */
    init_act(SN_ACT_NGHZ_1, &act, &tctx, &p, &w);
    p.qWorldX = SN_Q(6452);
    p.qWorldY = SN_Q(1169); /* standing on floor y=1183 -> dy = -15 */
    p.cam_x = 6390; p.cam_y = 1100;
    p.in_air = 0u;
    p.qSpeedGround = -0x0100;
    sn_entities_begin_frame(&w);
    sn_entities_step(&w, &p, &tctx, 0u);
    {
        sn_u16 s0 = g_nghz1_obj_frame_start[OBJ_SPR_SPRING_RIGHT];
        sn_u8  sc = g_nghz1_obj_frame_count[OBJ_SPR_SPRING_RIGHT];
        int bottom_ok = 1;
        for (i = 0; i < (int)sc; ++i) {
            if (g_nghz1_obj_cell_dy[s0 + i] >= 0) bottom_ok = 0;
        }
        check(p.qSpeedGround == 0x0900 && bottom_ok,
              "Horizontal Spring IA 11 activates cleanly at standing height & bottom-anchored");
    }

    /* 14. NGHZ2 KeroKero (EN 4 @ 7112, 752 on layer-0-only forest floor) does NOT fall through floor */
    init_act(SN_ACT_NGHZ_2, &act, &tctx, &p, &w);
    p.qWorldX = SN_Q(7000); /* 112 px away so frog stays seated */
    p.qWorldY = SN_Q(752);
    p.cam_x = 7000; p.cam_y = 680;
    {
        sn_s16 max_ky = 0;
        int found_kk = 0;
        for (i = 0; i < 120; ++i) {
            sn_u8 j;
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, (sn_u8)i);
            for (j = 0u; j < SN_MAX_ACTIVE_ENEMIES; ++j) {
                if (w.enemies[j].active && w.enemies[j].type == SN_ENEMY_KEROKERO) {
                    found_kk = 1;
                    if (w.enemies[j].y > max_ky) max_ky = w.enemies[j].y;
                }
            }
        }
        check(found_kk && max_ky < 810,
              "NGHZ2 KeroKero @ (7112,752) snaps to layer-0 forest floor without falling through");
    }

    /* 15. Wall anti-wedge: hurt knockback into left wall pushes cleanly out and falls under gravity */
    init_act(SN_ACT_NGHZ_1, &act, &tctx, &p, &w);
    /* Left cliff wall at x=6432, y=1140..1183 */
    p.qWorldX = SN_Q(6436); /* only 4px right of wall -> slightly wedged */
    p.qWorldY = SN_Q(1140);
    p.in_air = 1u;
    p.hurt_air = 1u;
    p.qSpeedAirX = -0x0180;
    p.qSpeedAirY = -0x0100;
    {
        sn_s16 start_y = (sn_s16)(p.qWorldY >> 8);
        for (i = 0; i < 20; ++i) {
            sn_player_step(&p, &tctx, 0u, 0u, 0, 0, 0);
        }
        check((p.qWorldX >> 8) >= 6440 && (p.qWorldY >> 8) > start_y + 10,
              "Wall collision pushes hurt Sonic clear of wall (offX+3) and falls without sticking");
    }

    /* 16. Boss 2 Egg Press spawns at cam.x >= 8640, waits 121f, drops & laughs, and resets cleanly on init */
    {
        SnBossZ2 b2;
        init_act(SN_ACT_SBZ_2, &act, &tctx, &p, &w);
        sn_boss_z2_init(&b2, act);
        p.qWorldX = SN_Q(8780);
        p.qWorldY = SN_Q(1424);
        sn_camera_init(&p.cam, act->coll_map, 8780, 1424, 14);
        p.cam_x = p.cam.x; p.cam_y = p.cam.y;
        sn_boss_z2_step(&b2, &p, &w, act);
        int entered_intro = (b2.state == SN_B2_WAIT121 && p.cam.max_x == 9008);
        /* Step through 121f wait -> enters drop at ceiling y=1296 */
        for (i = 0; i < 125 && b2.state == SN_B2_WAIT121; ++i) {
            sn_player_update_camera(&p, act->coll_map);
            sn_boss_z2_step(&b2, &p, &w, act);
        }
        int held_before_lock = (b2.state == SN_B2_INTRO_DROP && (b2.qy >> 8) < 1310);
        /* Drop & land -> stand+laugh */
        for (i = 0; i < 80 && b2.state == SN_B2_INTRO_DROP; ++i) {
            sn_player_update_camera(&p, act->coll_map);
            sn_boss_z2_step(&b2, &p, &w, act);
        }
        int landed_laugh = (b2.state == SN_B2_INTRO_LAUGH);
        /* Verify respawn init resets boss to full 8 HP & IDLE */
        b2.hp = 4u;
        sn_boss_z2_init(&b2, act);
        check(entered_intro && held_before_lock && landed_laugh && b2.hp == SN_BOSS_Z2_MAX_HP && b2.state == SN_B2_IDLE,
              "Boss 2 Egg Press plays SA1 wait+drop+laugh intro and resets HP on death");
    }

    printf("Result: %d/%d passed\n", g_pass, g_pass + g_fail);
    return (g_fail == 0) ? 0 : 1;
}
