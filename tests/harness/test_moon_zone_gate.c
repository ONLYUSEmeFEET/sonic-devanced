#include <stdio.h>
#include "sn_types.h"
#include "sn_act.h"
#include "sn_player.h"
#include "sn_scenes.h"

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
    sn_u8 em;

    printf("=== DV-008+ Cutscene Slots & Moon Zone Gate Tests ===\n");

    /* 1. Every act maps to a valid inter-act or post-boss cutscene slot */
    check(sn_scene_for_act_clear(SN_ACT_NGHZ_1) == SN_SCENE_Z1_A1_TO_A2, "Z1-1 -> Z1_A1_TO_A2");
    check(sn_scene_for_act_clear(SN_ACT_NGHZ_2) == SN_SCENE_Z1_BOSS_CLEAR, "Z1-2 -> Z1_BOSS_CLEAR");
    check(sn_scene_for_act_clear(SN_ACT_SBZ_1)  == SN_SCENE_Z2_A1_TO_A2, "Z2-1 -> Z2_A1_TO_A2");
    check(sn_scene_for_act_clear(SN_ACT_SBZ_2)  == SN_SCENE_Z2_BOSS_CLEAR, "Z2-2 -> Z2_BOSS_CLEAR");
    check(sn_scene_for_act_clear(SN_ACT_CPZ_1)  == SN_SCENE_Z3_A1_TO_A2, "Z3-1 -> Z3_A1_TO_A2");
    check(sn_scene_for_act_clear(SN_ACT_CPZ_2)  == SN_SCENE_Z3_BOSS_CLEAR, "Z3-2 -> Z3_BOSS_CLEAR");
    check(sn_scene_for_act_clear(SN_ACT_IMZ_1)  == SN_SCENE_Z4_A1_TO_A2, "Z4-1 -> Z4_A1_TO_A2");
    check(sn_scene_for_act_clear(SN_ACT_IMZ_2)  == SN_SCENE_Z4_BOSS_CLEAR, "Z4-2 -> Z4_BOSS_CLEAR");
    check(sn_scene_for_act_clear(SN_ACT_AIZ_1)  == SN_SCENE_Z5_A1_TO_A2, "Z5-1 -> Z5_A1_TO_A2");
    check(sn_scene_for_act_clear(SN_ACT_AIZ_2)  == SN_SCENE_Z5_BOSS_CLEAR, "Z5-2 -> Z5_BOSS_CLEAR");
    check(sn_scene_for_act_clear(SN_ACT_Z6_1)   == SN_SCENE_Z6_A1_TO_A2, "Z6-1 -> Z6_A1_TO_A2");
    check(sn_scene_for_act_clear(SN_ACT_Z6_2)   == SN_SCENE_Z6_BOSS_CLEAR, "Z6-2 -> Z6_BOSS_CLEAR");
    check(sn_scene_for_act_clear(SN_ACT_Z7_1)   == SN_SCENE_FINAL_ZONE_CLEAR, "Z7-1 -> FINAL_ZONE_CLEAR");
    check(sn_scene_for_act_clear(SN_ACT_Z7_2)   == SN_SCENE_TRUE_ENDING, "Z7-2 -> TRUE_ENDING");
    check(sn_scene_for_act_clear(99u) == SN_SCENE_NONE, "out-of-range act -> SN_SCENE_NONE");

    /* 2. sn_scene_play tracks invocations and ignores SN_SCENE_NONE / out-of-range */
    sn_scene_reset_stats();
    sn_scene_play(SN_SCENE_NONE);
    sn_scene_play(SN_SCENE_COUNT);
    check(sn_scene_play_count() == 0u && sn_scene_last_played() == SN_SCENE_NONE,
          "NONE and out-of-range scene IDs are ignored");

    sn_scene_play(SN_SCENE_Z1_BOSS_CLEAR);
    check(sn_scene_play_count() == 1u && sn_scene_last_played() == SN_SCENE_Z1_BOSS_CLEAR,
          "valid scene slot increments count and records last played ID");

    /* 3. Moon Zone gate requires BOTH all 7 emeralds (0x7F) AND final zone cleared (0x40) */
    for (em = 0u; em < 7u; ++em) {
        sn_u8 partial = (sn_u8)((1u << em) - 1u);
        check(sn_moon_zone_is_unlocked(partial, SN_FINAL_ZONE_CLEAR_BIT) == 0u,
              "Moon Zone locked when fewer than 7 emeralds even with final zone cleared");
    }
    check(sn_moon_zone_is_unlocked(0x3Fu, SN_FINAL_ZONE_CLEAR_BIT) == 0u,
          "Moon Zone locked at 6/7 emeralds (0x3F)");
    check(sn_moon_zone_is_unlocked(0x7Eu, SN_FINAL_ZONE_CLEAR_BIT) == 0u,
          "Moon Zone locked when emerald 0 missing (0x7E)");

    /* 7 emeralds without final zone clear bit -> still locked */
    check(sn_moon_zone_is_unlocked(0x7Fu, 0x00u) == 0u,
          "Moon Zone locked with 7 emeralds and no zones cleared");
    check(sn_moon_zone_is_unlocked(0x7Fu, 0x38u) == 0u,
          "Moon Zone locked with 7 emeralds and only Zones 4-6 cleared (0x38)");

    sn_scene_reset_stats();
    check(sn_moon_zone_try_enter(0x7Fu, 0x08u) == 0u && sn_scene_play_count() == 0u,
          "sn_moon_zone_try_enter rejects entry when locked");

    /* All 7 emeralds + final zone cleared -> unlocked and invokes SN_SCENE_MOON_ZONE_ENTER */
    check(sn_moon_zone_is_unlocked(0x7Fu, SN_FINAL_ZONE_CLEAR_BIT) == 1u,
          "Moon Zone unlocked with 7 emeralds (0x7F) + final zone clear (0x40)");
    check(sn_moon_zone_is_unlocked(0xFFu, 0x78u) == 1u,
          "Moon Zone unlocked with high bits set (0xFF emeralds, 0x78 zones_cleared_hi)");

    sn_scene_reset_stats();
    check(sn_moon_zone_try_enter(0x7Fu, SN_FINAL_ZONE_CLEAR_BIT) == 1u &&
          sn_scene_play_count() == 1u &&
          sn_scene_last_played() == SN_SCENE_MOON_ZONE_ENTER,
          "sn_moon_zone_try_enter authorizes Moon Zone (SN_ACT_Z7_2) and fires SN_SCENE_MOON_ZONE_ENTER");

    printf("Result: %d/%d passed\n", g_pass, g_pass + g_fail);
    return (g_fail == 0) ? 0 : 1;
}
