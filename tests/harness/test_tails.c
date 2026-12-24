#include <stdio.h>
#include <string.h>
#include "sn_types.h"
#include "sn_act.h"
#include "sn_player.h"
#include "sn_entities.h"
#include "sn_menu_flow.h"
#include "sn_scenes.h"
#include "tails_gfx.h"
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
    const SnActDesc *imz1  = sn_act_get(SN_ACT_IMZ_1);
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEndingState est;
    sn_u16 fi;
    int all_tails_ok = 1;
    int saw_idle_wag = 0;
    int saw_idle_blink = 0;
    int saw_swipe_hb = 0;
    int saw_swipe_peak_reach = 0;
    int saw_swipe_recovery_no_hb = 0;
    int saw_fly_boost = 0;
    int saw_fly_turn = 0;
    int saw_fly_tired = 0;
    int saw_swim = 0;
    int saw_swim_turn = 0;
    int saw_swim_tired = 0;
    int i;

    printf("=== Playable Tails SA1 Moveset, Assets & Ending Regression Tests ===\n");

    /* 1. Tails K2GE asset integrity (105 dual-layer frames <= 31 VRAM cells + 5-tile life icon) */
    check(TAILS_FRAME_COUNT == 105u, "tails_gfx exports 105 dual-layer frames");
    check(TAILS_MAX_CELLS <= NGHZ1_SONIC_MAX_CELLS, "tails_gfx peak cells <= 31 Sonic VRAM slots");
    for (fi = 0u; fi < TAILS_FRAME_COUNT; ++fi) {
        if (g_tails_frame_count[fi] == 0u || g_tails_frame_count[fi] > NGHZ1_SONIC_MAX_CELLS) {
            all_tails_ok = 0;
            break;
        }
    }
    check(all_tails_ok, "all 105 Tails frames have 1..31 cells");
    check(g_tails_pal_a[2] != 0u && g_tails_pal_b[2] != 0u && g_tails_pal_b[3] != 0u,
          "Tails dual palettes populated (golden fur, red shoes, blue eyes)");
    check(g_tails_life_icon_tiles[0] != 0u || g_tails_life_icon_tiles[8] != 0u,
          "Tails 5-tile dual-palette life icon non-empty");

    /* 2. Init preserves active_char == SN_CHAR_ID_TAILS and cycles standing idle wag + blink loop */
    memset(&p, 0, sizeof(p));
    memset(&tctx, 0, sizeof(tctx));
    tctx.map = nghz1->coll_map;
    p.active_char = SN_CHAR_ID_TAILS;
    sn_player_init(&p, &tctx, nghz1->spawn_x, nghz1->spawn_y);
    check(p.active_char == SN_CHAR_ID_TAILS, "sn_player_init preserves active_char == TAILS");
    check(p.tails_fly_state == 0u && p.tails_fly_timer == 0u, "initial tails_fly_state/timer == 0");

    for (i = 0; i < 130; ++i) {
        sn_player_step(&p, &tctx, 0u, 0u, 0, 0, 0u);
        if (p.anim_frame >= SN_TFRAME_IDLE1 && p.anim_frame <= SN_TFRAME_IDLE7) {
            saw_idle_wag = 1;
        }
        if (p.anim_frame == SN_TFRAME_IDLE_BLINK0 || p.anim_frame == SN_TFRAME_IDLE_BLINK1) {
            saw_idle_blink = 1;
        }
    }
    check(saw_idle_wag && saw_idle_blink,
          "Tails standing idle cycles retail tail-wag and periodic blink frames");

    /* 3. Ground Tail Swipe (30f total, decel >> 1, active hb1 reach up to 48px on frames 3..5) */
    sn_player_init(&p, &tctx, nghz1->spawn_x, nghz1->spawn_y);
    p.active_char = SN_CHAR_ID_TAILS;
    p.qSpeedGround = 0x0300;
    sn_player_step(&p, &tctx, SN_IN_A, SN_IN_A, 0, 0, 0u);
    check(p.attack_kind == SN_ATK_TAILS_SWIPE && p.attack_timer == 30u &&
          sn_player_hb1_active(&p) == 0u && p.anim_frame == SN_TFRAME_SWIPE0,
          "Ground Attack triggers 30f Tails Tail Swipe with windup frame (no early hb1)");
    for (i = 0; i < 32; ++i) {
        sn_player_step(&p, &tctx, 0u, 0u, 0, 0, 0u);
        if (p.attack_kind == SN_ATK_TAILS_SWIPE && sn_player_hb1_active(&p)) {
            saw_swipe_hb = 1;
            if (sn_player_hb1_r(&p) == 48 && sn_player_hb1_t(&p) == -10 && sn_player_hb1_b(&p) == 16) {
                saw_swipe_peak_reach = 1;
            }
        }
        if (p.attack_kind == SN_ATK_TAILS_SWIPE && p.attack_timer <= 10u && sn_player_hb1_active(&p) == 0u) {
            saw_swipe_recovery_no_hb = 1;
        }
    }
    check(saw_swipe_hb && saw_swipe_peak_reach && saw_swipe_recovery_no_hb &&
          p.attack_kind == SN_ATK_NONE && p.qSpeedGround == 0,
          "Tail Swipe activates SA1 48px hb1 window, decelerates ground speed, and finishes cleanly");

    /* 4. Mid-air Propeller Flight + rhythmic boost + overhead hb1 + 480f timer -> Tired Fall */
    sn_player_init(&p, &tctx, nghz1->spawn_x, nghz1->spawn_y);
    p.active_char = SN_CHAR_ID_TAILS;
    /* Jump up */
    sn_player_step(&p, &tctx, SN_IN_B, SN_IN_B, 0, 0, 0u);
    for (i = 0; i < 12; ++i) {
        sn_player_step(&p, &tctx, SN_IN_B, 0u, 0, 0, 0u);
    }
    /* Release and press Jump again -> start Propeller Flight */
    sn_player_step(&p, &tctx, 0u, 0u, 0, 0, 0u);
    sn_player_step(&p, &tctx, SN_IN_B, SN_IN_B, 0, 0, 0u);
    check(p.tails_fly_state == 1u && p.tails_fly_timer == 240u &&
          p.rolling == 0u && p.off_y == 14 &&
          sn_player_hb1_active(&p) == 1u && sn_player_hb1_t(&p) == -19 && sn_player_hb1_b(&p) == -11 &&
          p.anim_frame >= SN_TFRAME_FLY0 && p.anim_frame <= SN_TFRAME_FLY3,
          "Mid-air Jump starts Propeller Flight (timer=240, off_y=14, overhead propeller hb1)");

    /* Wait until vertical speed reaches >= -0x00C0, then rhythmic Jump tap boosts Tails upward */
    {
        sn_s16 vy_before;
        p.qWorldY = SN_Q(200);
        for (i = 0; i < 60 && p.qSpeedAirY < -0x00C0; ++i) {
            sn_player_step(&p, &tctx, 0u, 0u, 0, 0, 0u);
        }
        vy_before = p.qSpeedAirY;
        sn_player_step(&p, &tctx, SN_IN_B, SN_IN_B, 0, 0, 0u);
        sn_player_step(&p, &tctx, 0u, 0u, 0, 0, 0u);
        if (p.qSpeedAirY < vy_before) {
            saw_fly_boost = 1;
        }
    }
    check(saw_fly_boost, "Rhythmic Jump tap boosts Tails upward during Propeller Flight");

    /* Holding opposite direction triggers fly turn frame */
    sn_player_step(&p, &tctx, SN_IN_LEFT, SN_IN_LEFT, 0, 0, 0u);
    if (p.anim_frame == SN_TFRAME_FLY_TURN0 || p.anim_frame == SN_TFRAME_FLY_TURN1) {
        saw_fly_turn = 1;
    }
    check(saw_fly_turn, "Opposite horizontal hold exercises SN_TFRAME_FLY_TURN0..1");

    /* Fast-forward flight timer to exhaustion (keep aloft high in air) -> Tired Descent */
    p.qWorldY = SN_Q(200);
    p.tails_fly_timer = 2u;
    for (i = 0; i < 10; ++i) {
        sn_player_step(&p, &tctx, SN_IN_B, SN_IN_B, 0, 0, 0u);
        if (p.tails_fly_timer == 0u &&
            p.anim_frame >= SN_TFRAME_FLY_TIRED0 && p.anim_frame <= SN_TFRAME_FLY_TIRED3 &&
            sn_player_hb1_active(&p) == 0u) {
            saw_fly_tired = 1;
            break;
        }
    }
    check(saw_fly_tired,
          "Exhausted flight enters Tired Descent (SN_TFRAME_FLY_TIRED0..3, propeller hb1 cleared)");

    /* 5. Underwater Propeller Swim + Turn + Tired Swim (IMZ Act 1 open water pool) */
    tctx.map = imz1->coll_map;
    sn_player_init(&p, &tctx, 4340, 1600);
    p.active_char = SN_CHAR_ID_TAILS;
    p.water_level = imz1->water_level;
    p.underwater = 1u;
    p.in_air = 1u;
    p.jumping = 1u;
    p.qWorldX = SN_Q(4340);
    p.qWorldY = SN_Q(1600);
    p.qSpeedAirX = 0;
    p.qSpeedAirY = 0;
    /* Press Jump underwater -> initiate Underwater Propeller Swim */
    sn_player_step(&p, &tctx, SN_IN_B, SN_IN_B, 0, 0, 0u);
    if (p.tails_fly_state == 1u && p.underwater == 1u &&
        sn_player_hb1_active(&p) == 0u &&
        p.anim_frame >= SN_TFRAME_SWIM0 && p.anim_frame <= SN_TFRAME_SWIM3) {
        saw_swim = 1;
    }
    check(saw_swim, "Underwater Jump initiates Propeller Swim (SN_TFRAME_SWIM0..3, no propeller hb1)");

    sn_player_step(&p, &tctx, SN_IN_LEFT, SN_IN_LEFT, 0, 0, 0u);
    if (p.anim_frame == SN_TFRAME_SWIM_TURN0 || p.anim_frame == SN_TFRAME_SWIM_TURN1) {
        saw_swim_turn = 1;
    }
    check(saw_swim_turn, "Underwater opposite hold exercises SN_TFRAME_SWIM_TURN0..1");

    p.tails_fly_timer = 1u;
    for (i = 0; i < 6; ++i) {
        sn_player_step(&p, &tctx, 0u, 0u, 0, 0, 0u);
        if (p.tails_fly_timer == 0u &&
            p.anim_frame >= SN_TFRAME_SWIM_TIRED0 && p.anim_frame <= SN_TFRAME_SWIM_TIRED3) {
            saw_swim_tired = 1;
            break;
        }
    }
    check(saw_swim_tired, "Underwater exhausted swim exercises SN_TFRAME_SWIM_TIRED0..3");

    /* 6. Spin Dash and Roll still work identically for Tails */
    tctx.map = nghz1->coll_map;
    sn_player_init(&p, &tctx, nghz1->spawn_x, nghz1->spawn_y);
    p.active_char = SN_CHAR_ID_TAILS;
    sn_player_step(&p, &tctx, (sn_u8)(SN_IN_DOWN | SN_IN_B), SN_IN_B, 0, 0, 0u);
    check(p.spindashing == 1u && p.off_y == 9, "Tails Spin Dash charges with off_y=9");
    sn_player_step(&p, &tctx, 0u, 0u, 0, 0, 0u);
    check(p.spindashing == 0u && p.rolling == 1u && p.qSpeedGround >= 0x0600,
          "Tails Spin Dash releases into high-speed Roll");

    /* 7. Tails Normal Ending parameter check (Sonic pilots Tornado, Tails sprites, Sonic-only Moon gate) */
    sn_ending_start(&est, (sn_u8)SN_ENDING_NORMAL, (sn_u8)SN_CHAR_TAILS, SN_EMERALD_ALL_MASK);
    check(est.active_char == (sn_u8)SN_CHAR_TAILS &&
          est.pilot_char == (sn_u8)SN_CHAR_SONIC &&
          sn_ending_char_spr_base((sn_u8)SN_CHAR_TAILS) == 12u,
          "Tails Normal Ending sets Sonic as Tornado pilot and Tails falling/wing sprites");

    printf("\nTails summary: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
