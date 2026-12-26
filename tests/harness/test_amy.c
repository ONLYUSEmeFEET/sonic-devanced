#include <stdio.h>
#include <string.h>
#include "sn_types.h"
#include "sn_act.h"
#include "sn_player.h"
#include "sn_entities.h"
#include "sn_boss_z1.h"
#include "sn_menu_flow.h"
#include "sn_scenes.h"
#include "amy_gfx.h"
#include "nghz_act1_gfx.h"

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
    const SnActDesc *nghz2 = sn_act_get(SN_ACT_NGHZ_2);
    const SnActDesc *imz1  = sn_act_get(SN_ACT_IMZ_1);
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    SnBossZ1 b1;
    SnEndingState est;
    sn_u16 fi;
    int all_amy_ok = 1;
    int saw_idle_sway = 0;
    int saw_idle_blink = 0;
    int saw_h1_hb = 0;
    int saw_h2_hb = 0;
    int saw_h2_lunge = 0;
    int saw_step_slide_hb = 0;
    int saw_step_skid = 0;
    int saw_air_hammer_hb = 0;
    int saw_air_swirl_hb = 0;
    int i;

    printf("=== Playable Amy SA1 Moveset, Assets, Boss/Badnik & Ending Regression Tests ===\n");

    /* 1. Amy K2GE asset integrity (120 dual-layer frames <= 31 VRAM cells + 5-tile life icon) */
    check(AMY_FRAME_COUNT == 120u, "amy_gfx exports 120 dual-layer frames");
    check(AMY_MAX_CELLS <= NGHZ1_SONIC_MAX_CELLS, "amy_gfx peak cells <= 31 Sonic VRAM slots");
    for (fi = 0u; fi < AMY_FRAME_COUNT; ++fi) {
        if (g_amy_frame_count[fi] == 0u || g_amy_frame_count[fi] > NGHZ1_SONIC_MAX_CELLS) {
            all_amy_ok = 0;
            break;
        }
    }
    check(all_amy_ok, "all 120 Amy frames have 1..31 cells");
    check(g_amy_pal_a[2] != 0u && g_amy_pal_b[2] != 0u && g_amy_pal_b[3] != 0u,
          "Amy dual palettes populated (pink fur, red dress/hammer, yellow hammer)");
    check(g_amy_life_icon_tiles[0] != 0u || g_amy_life_icon_tiles[8] != 0u,
          "Amy 5-tile dual-palette life icon non-empty");

    /* 2. Init preserves active_char == AMY and cycles standing idle sway + blink loop */
    memset(&p, 0, sizeof(p));
    memset(&tctx, 0, sizeof(tctx));
    tctx.map = nghz1->coll_map;
    p.active_char = SN_CHAR_ID_AMY;
    sn_player_init(&p, &tctx, nghz1->spawn_x, nghz1->spawn_y);
    check(p.active_char == SN_CHAR_ID_AMY, "sn_player_init preserves active_char == AMY");
    {
        sn_u16 seen_idle_mask = 0u;
        for (i = 0; i < 100; ++i) {
            sn_player_step(&p, &tctx, 0u, 0u, 0, 0, 0u);
            if (p.anim_frame == SN_FRAME_IDLE) {
                seen_idle_mask |= 1u;
            } else if (p.anim_frame >= SN_AFRAME_IDLE1 && p.anim_frame <= SN_AFRAME_IDLE_BLINK2) {
                seen_idle_mask |= (sn_u16)(1u << (1u + (sn_u16)(p.anim_frame - SN_AFRAME_IDLE1)));
            }
            if (p.anim_frame >= SN_AFRAME_IDLE1 && p.anim_frame <= SN_AFRAME_IDLE4) {
                saw_idle_sway = 1;
            }
            if (p.anim_frame == SN_AFRAME_IDLE_BLINK0 || p.anim_frame == SN_AFRAME_IDLE_BLINK1 ||
                p.anim_frame == SN_AFRAME_IDLE_BLINK2) {
                saw_idle_blink = 1;
            }
        }
        check(saw_idle_sway && saw_idle_blink && seen_idle_mask == 0x07FFu,
              "Amy standing idle cycles all 11 unique retail aid 298 hair-sway and blink cels");
    }

    /* 3. Uncurled Jump (CHARSTATE_85): NO rolling, off_y=14, hb1 inactive, vulnerable to badniks */
    sn_player_init(&p, &tctx, nghz1->spawn_x, nghz1->spawn_y);
    p.active_char = SN_CHAR_ID_AMY;
    sn_player_step(&p, &tctx, SN_IN_B, SN_IN_B, 0, 0, 0u);
    check(p.in_air == 1u && p.jumping == 1u && p.rolling == 0u && p.off_y == 14 &&
          sn_player_hb1_active(&p) == 0u && sn_player_is_attacking(&p) == 0 &&
          p.anim_frame >= SN_AFRAME_JUMP_UP0 && p.anim_frame <= SN_AFRAME_JUMP_UP2,
          "Amy uncurled jump keeps rolling=0, off_y=14, hb1=0, and uses CHARSTATE_85 jump_up frame");

    /* 4. Uncurled Jump hurts Amy on badnik collision (unlike curled Sonic/Tails/Knuckles) */
    sn_entities_init(&w, nghz1);
    p.ring_count = 5u;
    p.invuln_timer = 0u;
    w.enemy_active = 1u;
    w.enemies[0].active = 1u;
    w.enemies[0].type = SN_ENEMY_KIKI;
    w.enemies[0].x = (sn_s16)(p.qWorldX >> 8);
    w.enemies[0].y = (sn_s16)((p.qWorldY >> 8) + 12);
    w.enemies[0].min_y = (sn_s16)(w.enemies[0].y - 16);
    w.enemies[0].max_y = (sn_s16)(w.enemies[0].y + 16);
    w.enemies[0].spawn_idx = 0u;
    sn_entities_step(&w, &p, &tctx, 1u);
    check(p.hurt_air == 1u && p.ring_count == 0u && w.enemies[0].active == 1u,
          "Amy uncurled jump into badnik hurts Amy and leaves badnik alive");

    /* 5. NO Roll / NO Spin Dash on DOWN while moving or standing */
    sn_player_init(&p, &tctx, nghz1->spawn_x, nghz1->spawn_y);
    p.active_char = SN_CHAR_ID_AMY;
    p.qSpeedGround = 0x0300;
    sn_player_step(&p, &tctx, SN_IN_DOWN, SN_IN_DOWN, 0, 0, 0u);
    check(p.rolling == 0u && p.spindashing == 0u && p.crouching == 1u && p.qSpeedGround < 0x0300,
          "Amy holding DOWN while running crouches and decelerates instead of rolling");

    /* 6. Ground Hammer 1 (28f, 32px hb1) + Combo 2 (40f, +Q(3.0) lunge, 44px hb1) + badnik defeat */
    sn_player_init(&p, &tctx, nghz1->spawn_x, nghz1->spawn_y);
    p.active_char = SN_CHAR_ID_AMY;
    sn_player_step(&p, &tctx, SN_IN_A, SN_IN_A, 0, 0, 0u);
    check(p.attack_kind == SN_ATK_AMY_HAMMER1 && p.attack_timer == 28u && sn_player_hb1_active(&p) == 0u,
          "Ground Attack starts 28f Ground Hammer 1 with windup (no early hb1)");
    for (i = 0; i < 72; ++i) {
        sn_u8 press = (i == 10) ? SN_IN_A : 0u;
        sn_player_step(&p, &tctx, press, press, 0, 0, 0u);
        if (p.attack_kind == SN_ATK_AMY_HAMMER1 && sn_player_hb1_active(&p) && sn_player_hb1_r(&p) == 32) {
            saw_h1_hb = 1;
        }
        if (p.attack_kind == SN_ATK_AMY_HAMMER2) {
            if (p.qSpeedGround >= 0x0280) saw_h2_lunge = 1;
            if (sn_player_hb1_active(&p) && sn_player_hb1_r(&p) == 44) saw_h2_hb = 1;
        }
    }
    check(saw_h1_hb && saw_h2_lunge && saw_h2_hb && p.attack_kind == SN_ATK_NONE,
          "Ground Hammer 1 chains into Combo 2 (+Q(3.0) lunge, 44px hb1 reach) and ends cleanly");

    /* Ground Hammer defeats badnik at 26px forward hammer reach without hurting Amy */
    sn_player_init(&p, &tctx, nghz1->spawn_x, nghz1->spawn_y);
    p.active_char = SN_CHAR_ID_AMY;
    p.invuln_timer = 0u;
    p.ring_count = 5u;
    sn_entities_init(&w, nghz1);
    w.enemy_active = 1u;
    w.enemies[0].active = 1u;
    w.enemies[0].type = SN_ENEMY_KIKI;
    w.enemies[0].x = (sn_s16)((p.qWorldX >> 8) + 26);
    w.enemies[0].y = (sn_s16)((p.qWorldY >> 8) + 6);
    w.enemies[0].min_y = (sn_s16)(w.enemies[0].y - 16);
    w.enemies[0].max_y = (sn_s16)(w.enemies[0].y + 16);
    w.enemies[0].spawn_idx = 0u;
    sn_player_step(&p, &tctx, SN_IN_A, SN_IN_A, 0, 0, 0u);
    for (i = 0; i < 16; ++i) {
        sn_player_step(&p, &tctx, 0u, 0u, 0, 0, 0u);
        sn_entities_step(&w, &p, &tctx, (sn_u8)(i + 2));
    }
    check(w.enemies[0].active == 0u && p.hurt_air == 0u && p.ring_count == 5u,
          "Ground Hammer hb1 defeats badnik at 26px forward reach without hurting Amy");

    /* 7. Hammer Jump (DOWN + Attack): -Q(6.0) land, -Q(3.375) underwater, blocks air-hammer */
    sn_player_init(&p, &tctx, nghz1->spawn_x, nghz1->spawn_y);
    p.active_char = SN_CHAR_ID_AMY;
    sn_player_step(&p, &tctx, (sn_u8)(SN_IN_DOWN | SN_IN_A), (sn_u8)(SN_IN_DOWN | SN_IN_A), 0, 0, 0u);
    check(p.in_air == 1u && p.qSpeedAirY == -0x0600 && p.amy_air_mode == SN_AMY_AIR_HAMMER_JUMP &&
          p.anim_frame == SN_AFRAME_HJUMP0,
          "Ground DOWN+Attack triggers Hammer Jump (-Q(6.0) vy, CHARSTATE_86)");
    sn_player_step(&p, &tctx, SN_IN_A, SN_IN_A, 0, 0, 0u);
    check(p.attack_kind == SN_ATK_NONE, "Hammer Jump blocks mid-air hammer attack (SA1 MOVESTATE_2000000)");

    /* Underwater Hammer Jump (-Q(3.375) = -0x0360) */
    tctx.map = imz1->coll_map;
    sn_player_init(&p, &tctx, 4340, 1600);
    p.active_char = SN_CHAR_ID_AMY;
    p.water_level = imz1->water_level;
    p.underwater = 1u;
    p.in_air = 0u;
    p.rotation = 0u;
    sn_player_step(&p, &tctx, (sn_u8)(SN_IN_DOWN | SN_IN_A), (sn_u8)(SN_IN_DOWN | SN_IN_A), 0, 0, 0u);
    check(p.in_air == 1u && p.qSpeedAirY == -0x0360 && p.amy_air_mode == SN_AMY_AIR_HAMMER_JUMP,
          "Underwater Hammer Jump launches with SA1 -Q(3.375) velocity");

    /* 8. Giant Step (DOWN + Jump) + mid-step Attack Step Hammer Slide -> Skid Recovery */
    tctx.map = nghz1->coll_map;
    sn_player_init(&p, &tctx, nghz1->spawn_x, nghz1->spawn_y);
    p.active_char = SN_CHAR_ID_AMY;
    sn_player_step(&p, &tctx, (sn_u8)(SN_IN_DOWN | SN_IN_B), (sn_u8)(SN_IN_DOWN | SN_IN_B), 0, 0, 0u);
    check(p.in_air == 1u && p.qSpeedAirX == 0x0400 && p.qSpeedAirY == -0x0140 &&
          p.amy_air_mode == SN_AMY_AIR_GSTEP && p.anim_frame == SN_AFRAME_GSTEP0,
          "Ground DOWN+Jump triggers Giant Step (+Q(4.0) vx, -Q(1.25) vy, CHARSTATE_91)");
    for (i = 0; i < 80; ++i) {
        sn_u8 press = (i == 3) ? SN_IN_A : 0u;
        sn_player_step(&p, &tctx, press, press, 0, 0, 0u);
        if (p.attack_kind == SN_ATK_AMY_STEP_SLIDE && sn_player_hb1_active(&p)) {
            saw_step_slide_hb = 1;
        }
        if (p.attack_kind == SN_ATK_AMY_STEP_SKID) {
            saw_step_skid = 1;
        }
    }
    check(saw_step_slide_hb && saw_step_skid && p.in_air == 0u && p.qSpeedAirX == 0,
          "Giant Step mid-air Attack triggers Step Slide (active hb1) decelerating into Step Skid recovery");

    /* 9. Mid-Air Super Hammer & Mid-Air Hammer Swirl (vx=0, active hb1, upward bounce on Boss 1) */
    sn_player_init(&p, &tctx, nghz1->spawn_x, nghz1->spawn_y);
    p.active_char = SN_CHAR_ID_AMY;
    sn_player_step(&p, &tctx, SN_IN_B, SN_IN_B, 0, 0, 0u);
    sn_player_step(&p, &tctx, SN_IN_A, SN_IN_A, 0, 0, 0u);
    check(p.attack_kind == SN_ATK_AMY_AIR_HAMMER, "Mid-air Attack triggers Super Hammer (CHARSTATE_89)");
    for (i = 0; i < 16; ++i) {
        sn_player_step(&p, &tctx, 0u, 0u, 0, 0, 0u);
        if (p.attack_kind == SN_ATK_AMY_AIR_HAMMER && sn_player_hb1_active(&p)) {
            saw_air_hammer_hb = 1;
        }
    }
    check(saw_air_hammer_hb, "Mid-Air Super Hammer activates retail hb1 during swing frames");

    /* Mid-Air Hammer Swirl (DOWN + Attack): zeroes vx, activates symmetric [-24..24] hb1, hits Boss 1 with vx>>1 & -vy bounce */
    tctx.map = nghz2->coll_map;
    sn_player_init(&p, &tctx, nghz2->spawn_x, nghz2->spawn_y);
    p.active_char = SN_CHAR_ID_AMY;
    p.in_air = 1u;
    p.jumping = 1u;
    p.qSpeedAirX = 0x0200;
    p.qSpeedAirY = -0x0100;
    sn_player_step(&p, &tctx, (sn_u8)(SN_IN_DOWN | SN_IN_A), (sn_u8)(SN_IN_DOWN | SN_IN_A), 0, 0, 0u);
    check(p.attack_kind == SN_ATK_AMY_AIR_SWIRL && p.qSpeedAirX == 0,
          "Mid-air DOWN+Attack triggers Hammer Swirl (CHARSTATE_90) and zeroes vx");
    for (i = 0; i < 12; ++i) {
        sn_player_step(&p, &tctx, 0u, 0u, 0, 0, 0u);
        if (p.attack_kind == SN_ATK_AMY_AIR_SWIRL && sn_player_hb1_active(&p) &&
            sn_player_hb1_l(&p) == -24 && sn_player_hb1_r(&p) == 24) {
            saw_air_swirl_hb = 1;
        }
    }
    check(saw_air_swirl_hb, "Mid-Air Hammer Swirl activates symmetric [-24..24] hb1");

    /* Boss 1 hit vs uncurled jump vulnerability & Amy hammer rebound (vx >>= 1, vy = -vy) */
    sn_entities_init(&w, nghz2);
    sn_boss_z1_init(&b1, nghz2);
    b1.state = SN_BOSS_PHASE1;
    b1.hp = 8u;
    b1.hits = 0u;
    b1.invuln = 0u;
    b1.body_hb_ready = 1u;
    b1.qx = 0;
    b1.qy = 0;
    b1.angle = 0;
    /* Step once with Amy far away to populate exact b1.x / b1.y world coordinates */
    p.qWorldX = SN_Q(100);
    p.qWorldY = SN_Q(100);
    sn_boss_z1_step(&b1, &p, &w, nghz2);
    /* First: uncurled jump into Boss 1 hurts Amy */
    p.qWorldX = SN_Q((sn_s32)b1.x);
    p.qWorldY = SN_Q((sn_s32)(b1.y - 24));
    p.in_air = 1u;
    p.jumping = 1u;
    p.rolling = 0u;
    p.attack_kind = SN_ATK_NONE;
    p.invuln_timer = 0u;
    p.hurt_air = 0u;
    p.ring_count = 5u;
    sn_boss_z1_step(&b1, &p, &w, nghz2);
    check(b1.hp == 8u && p.hurt_air == 1u && p.ring_count == 0u,
          "Amy uncurled jump into Boss 1 hurts Amy without damaging Boss 1");

    /* Second: active Air Hammer Swirl hits Boss 1 cockpit (above armored hub) and rebounds (vx>>1, -vy) */
    b1.invuln = 0u;
    p.qWorldX = SN_Q((sn_s32)b1.x);
    p.qWorldY = SN_Q((sn_s32)(b1.y - 54));
    p.qSpeedAirX = 0x0200;
    p.qSpeedAirY = 0x0300;
    p.hurt_air = 0u;
    p.invuln_timer = 0u;
    p.attack_kind = SN_ATK_AMY_AIR_SWIRL;
    p.anim_accum = 12u;
    sn_boss_z1_step(&b1, &p, &w, nghz2);
    check(b1.hp == 7u && p.qSpeedAirX == 0x0100 && p.qSpeedAirY == -0x0300 && p.hurt_air == 0u,
          "Amy Air Hammer Swirl damages Boss 1 and rebounds with SA1 (vx>>1, -vy)");

    /* 10. Amy Normal Ending parameterization (Sonic pilots Tornado; Moon Zone stays Sonic-only) */
    sn_ending_start(&est, SN_ENDING_NORMAL, (sn_u8)SN_CHAR_AMY, SN_EMERALD_ALL_MASK);
    check(est.active_char == (sn_u8)SN_CHAR_AMY &&
          est.pilot_char == (sn_u8)SN_CHAR_SONIC &&
          sn_ending_char_spr_base(est.active_char) == 18u &&
          strcmp(sn_ending_char_name(est.active_char), "AMY") == 0,
          "Amy Normal Ending selects Sonic as Tornado pilot, Amy sprites (base 18), and AMY label");

    printf("Result: %d/%d passed\n", g_pass, g_pass + g_fail);
    return (g_fail == 0) ? 0 : 1;
}
