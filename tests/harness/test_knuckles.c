#include <stdio.h>
#include <string.h>
#include "sn_types.h"
#include "sn_act.h"
#include "sn_player.h"
#include "sn_entities.h"
#include "sn_boss_z5.h"
#include "sn_menu_flow.h"
#include "knuckles_gfx.h"
#include "nghz_act1_gfx.h"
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

int main(void) {
    const SnActDesc *nghz1 = sn_act_get(SN_ACT_NGHZ_1);
    const SnActDesc *aiz2  = sn_act_get(SN_ACT_AIZ_2);
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    SnBossZ5 b5;
    sn_u16 fi;
    int all_knux_ok = 1;
    int saw_turn = 0;
    int saw_slide = 0;
    int saw_drop = 0;
    int saw_land = 0;
    int saw_punch1 = 0;
    int saw_punch2 = 0;
    int saw_uppercut = 0;
    int saw_uppercut_hb = 0;
    int saw_knux_idle_mask = 0;
    int i;

    printf("=== Playable Knuckles, Sonic Air Dash & Boss 5 Phase 1 Regression Tests ===\n");

    /* 1. Knuckles asset integrity (103 dual-layer frames <= 31 VRAM cells + 5-tile life icon) */
    check(KNUX_FRAME_COUNT == 127u, "knuckles_gfx exports 127 dual-layer frames");
    check(KNUX_MAX_CELLS <= NGHZ1_SONIC_MAX_CELLS, "knuckles_gfx peak cells <= 31 Sonic VRAM slots");
    for (fi = 0u; fi < KNUX_FRAME_COUNT; ++fi) {
        if (g_knux_frame_count[fi] == 0u || g_knux_frame_count[fi] > NGHZ1_SONIC_MAX_CELLS) {
            all_knux_ok = 0;
            break;
        }
    }
    check(all_knux_ok, "all 127 Knuckles frames have 1..31 cells");
    check(g_knux_pal_a[2] != 0u && g_knux_pal_b[3] != 0u, "Knuckles dual palettes populated");
    check(g_knux_life_icon_tiles[0] != 0u || g_knux_life_icon_tiles[8] != 0u,
          "Knuckles 5-tile dual-palette life icon non-empty");

    /* 2. Init preserves active_char == SN_CHAR_ID_KNUCKLES */
    memset(&p, 0, sizeof(p));
    memset(&tctx, 0, sizeof(tctx));
    tctx.map = nghz1->coll_map;
    p.active_char = SN_CHAR_ID_KNUCKLES;
    sn_player_init(&p, &tctx, nghz1->spawn_x, nghz1->spawn_y);
    check(p.active_char == SN_CHAR_ID_KNUCKLES, "sn_player_init preserves active_char == KNUCKLES");
    check(p.knux_state == SN_KNUX_NONE, "initial knux_state == SN_KNUX_NONE");

    /* 2b. Knuckles 5-frame bobbing standing idle (SA1 anim 199 v0) before 360f impatient idle */
    for (i = 0; i < 30; ++i) {
        sn_player_step(&p, &tctx, 0u, 0u, 0, 0, 0u);
        if (p.anim_frame == SN_FRAME_IDLE)   saw_knux_idle_mask |= 1;
        if (p.anim_frame == SN_KFRAME_IDLE1) saw_knux_idle_mask |= 2;
        if (p.anim_frame == SN_KFRAME_IDLE2) saw_knux_idle_mask |= 4;
        if (p.anim_frame == SN_KFRAME_IDLE3) saw_knux_idle_mask |= 8;
        if (p.anim_frame == SN_KFRAME_IDLE4) saw_knux_idle_mask |= 16;
    }
    check(saw_knux_idle_mask == 31,
          "Knuckles standing idle cycles all 5 bobbing stance frames (IDLE + IDLE1..4)");

    /* 3. Ground 3-stage Punch 1 -> Punch 2 -> Rising Uppercut combo */
    sn_player_step(&p, &tctx, SN_IN_A, SN_IN_A, 0, 0, 0u);
    check(p.attack_kind == SN_ATK_KNUX_PUNCH1 && sn_player_hb1_active(&p) == 1u &&
          p.qSpeedGround > 0 && p.anim_frame >= SN_KFRAME_PUNCH1_0 && p.anim_frame <= SN_KFRAME_PUNCH1_2,
          "Stage 1 A triggers Knuckles Punch 1 with active hb1 and animation");
    saw_punch1 = 1;
    /* Queue Stage 2 Punch 2 */
    sn_player_step(&p, &tctx, SN_IN_A, SN_IN_A, 0, 0, 0u);
    for (i = 0; i < 16; ++i) {
        sn_player_step(&p, &tctx, 0u, 0u, 0, 0, 0u);
        if (p.attack_kind == SN_ATK_KNUX_PUNCH2) {
            saw_punch2 = (p.anim_frame >= SN_KFRAME_PUNCH2_0 && p.anim_frame <= SN_KFRAME_PUNCH2_2);
            /* Queue Stage 3 Uppercut */
            sn_player_step(&p, &tctx, SN_IN_A, SN_IN_A, 0, 0, 0u);
            break;
        }
    }
    check(saw_punch1 && saw_punch2, "Queued A advances Punch 1 -> Punch 2 with animation");
    for (i = 0; i < 20; ++i) {
        sn_player_step(&p, &tctx, 0u, 0u, 0, 0, 0u);
        if (p.attack_kind == SN_ATK_KNUX_UPPERCUT && p.in_air) {
            if (p.anim_frame == SN_KFRAME_UPPERCUT0 || p.anim_frame == SN_KFRAME_UPPERCUT1 ||
                p.anim_frame == SN_KFRAME_UPPERCUT2 || p.anim_frame == SN_KFRAME_UPPERCUT3) {
                saw_uppercut = 1;
            }
            if (sn_player_hb1_active(&p) == 1u && sn_player_hb1_t(&p) == -35) {
                saw_uppercut_hb = 1;
            }
            break;
        }
    }
    check(saw_uppercut && saw_uppercut_hb,
          "Queued A advances Punch 2 -> airborne Rising Uppercut with SA1 -35 overhead hb1");

    /* 3b. Sonic SA1 Air Dash command move (double-tap Right/Left in mid-air) */
    {
        sn_s16 vx_before;
        int dash_r_ok = 0;
        int dash_once_ok = 0;
        int dash_l_ok = 0;
        int dash_abort_ok = 0;

        memset(&p, 0, sizeof(p));
        p.active_char = SN_CHAR_ID_SONIC;
        sn_player_init(&p, &tctx, nghz1->spawn_x, nghz1->spawn_y);
        /* Manual jump */
        sn_player_step(&p, &tctx, SN_IN_B, SN_IN_B, 0, 0, 0u);
        for (i = 0; i < 6; ++i) {
            sn_player_step(&p, &tctx, SN_IN_B, 0u, 0, 0, 0u);
        }
        /* First Right tap, 5-frame gap, second Right tap -> Air Dash Right */
        sn_player_step(&p, &tctx, (sn_u8)(SN_IN_B | SN_IN_RIGHT), SN_IN_RIGHT, 0, 0, 0u);
        for (i = 0; i < 5; ++i) {
            sn_player_step(&p, &tctx, SN_IN_B, 0u, 0, 0, 0u);
        }
        vx_before = p.qSpeedAirX;
        sn_player_step(&p, &tctx, (sn_u8)(SN_IN_B | SN_IN_RIGHT), SN_IN_RIGHT, 0, 0, 0u);
        dash_r_ok = (p.attack_kind == SN_ATK_AIRDASH && p.airdash_used == 1u &&
                     p.qSpeedAirX >= (sn_s16)(vx_before + 0x0120) &&
                     p.qSpeedAirY == 0x002A &&
                     (p.anim_frame == SN_FRAME_AIRDASH || p.anim_frame == SN_FRAME_AIRDASH1));
        check(dash_r_ok,
              "Sonic mid-air double-tap Right triggers Air Dash (+top_spd>>2, vy=0, AIRDASH anim)");

        /* Second double-tap in the same jump must NOT re-trigger Air Dash */
        for (i = 0; i < 5; ++i) {
            sn_player_step(&p, &tctx, SN_IN_B, 0u, 0, 0, 0u);
        }
        vx_before = p.qSpeedAirX;
        sn_player_step(&p, &tctx, (sn_u8)(SN_IN_B | SN_IN_RIGHT), SN_IN_RIGHT, 0, 0, 0u);
        dash_once_ok = (p.qSpeedAirX < (sn_s16)(vx_before + 0x0100));
        check(dash_once_ok, "Sonic Air Dash fires at most once per jump");

        /* Mid-air double-tap Left triggers Air Dash Left */
        sn_player_init(&p, &tctx, nghz1->spawn_x, nghz1->spawn_y);
        p.active_char = SN_CHAR_ID_SONIC;
        sn_player_step(&p, &tctx, SN_IN_B, SN_IN_B, 0, 0, 0u);
        for (i = 0; i < 6; ++i) sn_player_step(&p, &tctx, SN_IN_B, 0u, 0, 0, 0u);
        sn_player_step(&p, &tctx, (sn_u8)(SN_IN_B | SN_IN_LEFT), SN_IN_LEFT, 0, 0, 0u);
        for (i = 0; i < 5; ++i) sn_player_step(&p, &tctx, SN_IN_B, 0u, 0, 0, 0u);
        vx_before = p.qSpeedAirX;
        sn_player_step(&p, &tctx, (sn_u8)(SN_IN_B | SN_IN_LEFT), SN_IN_LEFT, 0, 0, 0u);
        dash_l_ok = (p.attack_kind == SN_ATK_AIRDASH && p.facing_left == 1u &&
                     p.qSpeedAirX <= (sn_s16)(vx_before - 0x0120) && p.qSpeedAirY == 0x002A);
        check(dash_l_ok, "Sonic mid-air double-tap Left triggers Air Dash Left");

        /* Pressing Down between taps aborts Air Dash (SA1 GetAirDashDirection rule) */
        sn_player_init(&p, &tctx, nghz1->spawn_x, nghz1->spawn_y);
        p.active_char = SN_CHAR_ID_SONIC;
        sn_player_step(&p, &tctx, SN_IN_B, SN_IN_B, 0, 0, 0u);
        for (i = 0; i < 6; ++i) sn_player_step(&p, &tctx, SN_IN_B, 0u, 0, 0, 0u);
        sn_player_step(&p, &tctx, (sn_u8)(SN_IN_B | SN_IN_RIGHT), SN_IN_RIGHT, 0, 0, 0u);
        sn_player_step(&p, &tctx, (sn_u8)(SN_IN_B | SN_IN_DOWN), SN_IN_DOWN, 0, 0, 0u);
        for (i = 0; i < 4; ++i) sn_player_step(&p, &tctx, SN_IN_B, 0u, 0, 0, 0u);
        sn_player_step(&p, &tctx, (sn_u8)(SN_IN_B | SN_IN_RIGHT), SN_IN_RIGHT, 0, 0, 0u);
        dash_abort_ok = (p.attack_kind == SN_ATK_NONE && p.airdash_used == 0u);
        check(dash_abort_ok, "Intervening D-pad direction aborts Sonic Air Dash");
    }

    /* 4. Mid-air Glide -> Glide Turn -> Glide Drop -> Glide Land -> Glide Slide */
    sn_player_init(&p, &tctx, nghz1->spawn_x, nghz1->spawn_y);
    p.active_char = SN_CHAR_ID_KNUCKLES;
    /* Jump up */
    sn_player_step(&p, &tctx, SN_IN_B, SN_IN_B, 0, 0, 0u);
    for (i = 0; i < 12; ++i) {
        sn_player_step(&p, &tctx, SN_IN_B, 0u, 0, 0, 0u);
    }
    /* Release and press B again in air to initiate Glide */
    sn_player_step(&p, &tctx, 0u, 0u, 0, 0, 0u);
    sn_player_step(&p, &tctx, SN_IN_B, SN_IN_B, 0, 0, 0u);
    check(p.knux_state == SN_KNUX_GLIDE && p.off_y == 6 &&
          sn_player_is_attacking(&p) == 1 && sn_player_hb1_active(&p) == 1u &&
          (p.anim_frame == SN_KFRAME_GLIDE0 || p.anim_frame == SN_KFRAME_GLIDE1),
          "Mid-air Jump starts Knuckles Glide with off_y=6, attack hitbox, and glide frame");

    /* Steer opposite direction to exercise Glide Turn animation */
    for (i = 0; i < 20; ++i) {
        sn_player_step(&p, &tctx, (sn_u8)(SN_IN_B | SN_IN_LEFT), 0u, 0, 0, 0u);
        if (p.anim_frame >= SN_KFRAME_GLIDE_TURN0 && p.anim_frame <= SN_KFRAME_GLIDE_TURN3) {
            saw_turn = 1;
        }
    }
    check(saw_turn, "Glide steering exercises SN_KFRAME_GLIDE_TURN0..3");

    /* Release Jump mid-glide -> Glide Drop -> Land Recovery */
    sn_player_step(&p, &tctx, 0u, 0u, 0, 0, 0u);
    saw_drop = (p.knux_state == SN_KNUX_GLIDE_DROP &&
                (p.anim_frame == SN_KFRAME_GLIDE_DROP0 || p.anim_frame == SN_KFRAME_GLIDE_DROP1));
    check(saw_drop, "Releasing Jump enters Glide Drop with drop animation");
    for (i = 0; i < 90; ++i) {
        sn_player_step(&p, &tctx, 0u, 0u, 0, 0, 0u);
        if (p.knux_state == SN_KNUX_LAND_REC && p.anim_frame == SN_KFRAME_GLIDE_LAND) {
            saw_land = 1;
            break;
        }
    }
    check(saw_land, "Landing from Glide Drop enters crouch land recovery");

    /* Glide while holding Jump all the way to floor -> Glide Slide */
    sn_player_init(&p, &tctx, nghz1->spawn_x, nghz1->spawn_y);
    p.active_char = SN_CHAR_ID_KNUCKLES;
    sn_player_step(&p, &tctx, SN_IN_B, SN_IN_B, 0, 0, 0u);
    for (i = 0; i < 12; ++i) sn_player_step(&p, &tctx, SN_IN_B, 0u, 0, 0, 0u);
    sn_player_step(&p, &tctx, 0u, 0u, 0, 0, 0u);
    sn_player_step(&p, &tctx, SN_IN_B, SN_IN_B, 0, 0, 0u);
    for (i = 0; i < 160; ++i) {
        sn_player_step(&p, &tctx, SN_IN_B, 0u, 0, 0, 0u);
        if (p.knux_state == SN_KNUX_GLIDE_SLIDE &&
            (p.anim_frame == SN_KFRAME_GLIDE_SLIDE0 || p.anim_frame == SN_KFRAME_GLIDE_SLIDE1)) {
            saw_slide = 1;
            break;
        }
    }
    check(saw_slide, "Holding Jump into floor triggers Knuckles Glide Slide with slide animation");

    /* 5. Wall Climb + Wall Jump & Underwater Float */
    sn_player_init(&p, &tctx, nghz1->spawn_x, nghz1->spawn_y);
    p.active_char = SN_CHAR_ID_KNUCKLES;
    p.knux_state = SN_KNUX_CLIMB;
    p.knux_timer = 0u;
    p.facing_left = 0u;
    sn_player_step(&p, &tctx, SN_IN_B, SN_IN_B, 0, 0, 0u);
    check(p.knux_state == SN_KNUX_NONE && p.in_air == 1u && p.rolling == 1u &&
          p.facing_left == 1u && p.qSpeedAirX == -0x0300 && p.qSpeedAirY == -0x02A0,
          "Wall Jump launches Knuckles away from wall with SA1 impulse");

    /* Automatic water-surface float (SA1 player_knuckles.c:891-929): falling into water
     * from above enters SN_KNUX_FLOAT automatically with NO buttons held, stays afloat
     * at water_level + 4 without sinking or drowning, dives on Down, and hops out on Jump. */
    {
        int stayed_afloat = 1;
        sn_s16 wl;
        sn_player_init(&p, &tctx, nghz1->spawn_x, nghz1->spawn_y);
        p.active_char = SN_CHAR_ID_KNUCKLES;
        wl = (sn_s16)((p.qWorldY >> 8) - 80);
        p.water_level = wl;
        p.qWorldY = SN_Q(wl - 16);
        p.qSpeedAirX = 0;
        p.qSpeedAirY = 0x0200;
        p.in_air = 1u;
        p.underwater = 0u;
        p.knux_state = SN_KNUX_NONE;
        for (i = 0; i < 120; ++i) {
            sn_player_step(&p, &tctx, 0u, 0u, 0, 0, 0u);
            if (i >= 15 && p.knux_state != SN_KNUX_FLOAT) {
                stayed_afloat = 0;
            }
            if (i >= 60) {
                sn_s16 py_now = (sn_s16)(p.qWorldY >> 8);
                if (py_now < (sn_s16)(wl + 2) || py_now > (sn_s16)(wl + 8) || p.air_timer > 6u) {
                    stayed_afloat = 0;
                }
            }
        }
        check(stayed_afloat && (p.anim_frame == SN_KFRAME_FLOAT0 || p.anim_frame == SN_KFRAME_FLOAT1),
              "Knuckles automatically floats atop water when falling in (no button needed) without sinking or drowning");

        /* Holding Down while floating exits SN_KNUX_FLOAT so Knuckles dives underwater */
        sn_player_step(&p, &tctx, SN_IN_DOWN, SN_IN_DOWN, 0, 0, 0u);
        check(p.knux_state == SN_KNUX_NONE && p.in_air == 1u,
              "Holding Down while floating exits SN_KNUX_FLOAT to dive underwater");
    }

    /* Underwater float rises toward water surface and clears air_timer */
    sn_player_init(&p, &tctx, nghz1->spawn_x, nghz1->spawn_y);
    p.active_char = SN_CHAR_ID_KNUCKLES;
    p.water_level = (sn_s16)((p.qWorldY >> 8) - 24);
    p.underwater = 1u;
    p.air_timer = 600u;
    p.in_air = 1u;
    p.knux_state = SN_KNUX_FLOAT;
    for (i = 0; i < 40; ++i) {
        sn_player_step(&p, &tctx, 0u, 0u, 0, 0, 0u);
    }
    check(p.knux_state == SN_KNUX_FLOAT && p.air_timer <= 2u &&
          (p.anim_frame == SN_KFRAME_FLOAT0 || p.anim_frame == SN_KFRAME_FLOAT1),
          "Underwater Float rises to surface, refreshes breath, and animates FLOAT0..1");

    /* 6. Reworked Boss 5 Mecha Knuckles Phase 1 multi-frame animations & dual-layer cell budget */
    memset(&w, 0, sizeof(w));
    tctx.map = aiz2->coll_map;
    sn_player_init(&p, &tctx, 9000, 1140);
    sn_boss_z5_init(&b5, aiz2);
    check(NGHZ1_OBJ_SPR_COUNT == 357u, "nghz_act1_entities exports 357 sprites (incl. char 1-UP, IMZ spring plat, 5/?-ring monitors, Sonic instashield flash)");
    {
        static const sn_u16 k_b5_p1_ids[34] = {
            OBJ_SPR_BOSS5_P1_ACT, OBJ_SPR_BOSS5_P1_IDLE, OBJ_SPR_BOSS5_P1_SPIN, OBJ_SPR_BOSS5_P1_GLIDE,
            OBJ_SPR_BOSS5_P1_COVER, OBJ_SPR_BOSS5_P1_PUNCH, OBJ_SPR_BOSS5_P1_HIT, OBJ_SPR_BOSS5_P1_GROUND,
            OBJ_SPR_BOSS5_P1_ACT2_0, OBJ_SPR_BOSS5_P1_ACT2_1, OBJ_SPR_BOSS5_P1_ACT2_2, OBJ_SPR_BOSS5_P1_ACT2_3,
            OBJ_SPR_BOSS5_P1_IDLE_1, OBJ_SPR_BOSS5_P1_IDLE_2, OBJ_SPR_BOSS5_P1_SPIN_1, OBJ_SPR_BOSS5_P1_SPIN_2,
            OBJ_SPR_BOSS5_P1_SPIN_3, OBJ_SPR_BOSS5_P1_SDASH_0, OBJ_SPR_BOSS5_P1_SDASH_1, OBJ_SPR_BOSS5_P1_GLIDE_1,
            OBJ_SPR_BOSS5_P1_LAND_0, OBJ_SPR_BOSS5_P1_LAND_1, OBJ_SPR_BOSS5_P1_LAND2_0, OBJ_SPR_BOSS5_P1_LAND2_1,
            OBJ_SPR_BOSS5_P1_COVER_0, OBJ_SPR_BOSS5_P1_PUNCH_0, OBJ_SPR_BOSS5_P1_PUNCH_1, OBJ_SPR_BOSS5_P1_PUNCH2_0,
            OBJ_SPR_BOSS5_P1_PUNCH2_1, OBJ_SPR_BOSS5_P1_PUNCH2_2, OBJ_SPR_BOSS5_P1_HIT_0, OBJ_SPR_BOSS5_P1_HIT_2,
            OBJ_SPR_BOSS5_P1_GROUND_0, OBJ_SPR_BOSS5_P1_GROUND_2
        };
        int all_b5_ok = 1;
        int has_dual_pal = 0;
        sn_u16 k;
        for (k = 0u; k < 34u; ++k) {
            sn_u16 sid = k_b5_p1_ids[k];
            sn_u8 cnt = g_nghz1_obj_frame_count[sid];
            sn_u16 st = g_nghz1_obj_frame_start[sid];
            sn_u8 c;
            int has_p6 = 0;
            int has_p2 = 0;
            if (cnt == 0u || cnt > 28u) {
                all_b5_ok = 0;
            }
            for (c = 0u; c < cnt; ++c) {
                if (g_nghz1_obj_cell_pal[st + c] == 6u) has_p6 = 1;
                if (g_nghz1_obj_cell_pal[st + c] == 2u) has_p2 = 1;
            }
            if (has_p6 && has_p2) has_dual_pal = 1;
        }
        check(all_b5_ok && has_dual_pal,
              "all 34 Boss 5 Phase 1 sprites fit <= 28 cells (<= 36 with 2 rockets) and use dual-layer PAL 6 + PAL 2");
    }

    printf("\nKnuckles & Boss 5 P1 summary: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
