#include "sn_scenes.h"
#include "../core/sn_act.h"
#include "../core/sn_player.h"

static sn_u8  s_last_scene;
static sn_u16 s_play_count;

void sn_scene_reset_stats(void) {
    s_last_scene = (sn_u8)SN_SCENE_NONE;
    s_play_count = 0u;
}

SnSceneId sn_scene_last_played(void) {
    return (SnSceneId)s_last_scene;
}

sn_u16 sn_scene_play_count(void) {
    return s_play_count;
}

SnSceneId sn_scene_for_act_clear(sn_u8 act_index) {
    if (act_index == SN_ACT_NGHZ_1) return SN_SCENE_Z1_A1_TO_A2;
    if (act_index == SN_ACT_NGHZ_2) return SN_SCENE_Z1_BOSS_CLEAR;
    if (act_index == SN_ACT_SBZ_1)  return SN_SCENE_Z2_A1_TO_A2;
    if (act_index == SN_ACT_SBZ_2)  return SN_SCENE_Z2_BOSS_CLEAR;
    if (act_index == SN_ACT_CPZ_1)  return SN_SCENE_Z3_A1_TO_A2;
    if (act_index == SN_ACT_CPZ_2)  return SN_SCENE_Z3_BOSS_CLEAR;
    if (act_index == SN_ACT_IMZ_1)  return SN_SCENE_Z4_A1_TO_A2;
    if (act_index == SN_ACT_IMZ_2)  return SN_SCENE_Z4_BOSS_CLEAR;
    if (act_index == SN_ACT_AIZ_1)  return SN_SCENE_Z5_A1_TO_A2;
    if (act_index == SN_ACT_AIZ_2)  return SN_SCENE_Z5_BOSS_CLEAR;
    if (act_index == SN_ACT_Z6_1)   return SN_SCENE_Z6_A1_TO_A2;
    if (act_index == SN_ACT_Z6_2)   return SN_SCENE_Z6_BOSS_CLEAR;
    if (act_index == SN_ACT_Z7_1)   return SN_SCENE_FINAL_ZONE_CLEAR;
    if (act_index == SN_ACT_Z7_2)   return SN_SCENE_TRUE_ENDING;
    return SN_SCENE_NONE;
}

void sn_scene_play(SnSceneId id) {
    if (id == SN_SCENE_NONE || id >= SN_SCENE_COUNT) {
        return;
    }
    s_last_scene = (sn_u8)id;
    s_play_count++;

    switch (id) {
        case SN_SCENE_INTRO:
            /* PROTOTYPE_STUB */
            break;
        case SN_SCENE_Z1_A1_TO_A2:
            /* PROTOTYPE_STUB */
            break;
        case SN_SCENE_Z1_BOSS_CLEAR:
            /* PROTOTYPE_STUB */
            break;
        case SN_SCENE_Z2_A1_TO_A2:
            /* PROTOTYPE_STUB */
            break;
        case SN_SCENE_Z2_BOSS_CLEAR:
            /* PROTOTYPE_STUB */
            break;
        case SN_SCENE_Z3_A1_TO_A2:
            /* PROTOTYPE_STUB */
            break;
        case SN_SCENE_Z3_BOSS_CLEAR:
            /* PROTOTYPE_STUB */
            break;
        case SN_SCENE_Z4_A1_TO_A2:
            /* PROTOTYPE_STUB */
            break;
        case SN_SCENE_Z4_BOSS_CLEAR:
            /* PROTOTYPE_STUB */
            break;
        case SN_SCENE_Z5_A1_TO_A2:
            /* PROTOTYPE_STUB */
            break;
        case SN_SCENE_Z5_BOSS_CLEAR:
            /* PROTOTYPE_STUB */
            break;
        case SN_SCENE_Z6_A1_TO_A2:
            /* PROTOTYPE_STUB */
            break;
        case SN_SCENE_Z6_BOSS_CLEAR:
            /* PROTOTYPE_STUB */
            break;
        case SN_SCENE_FINAL_ZONE_CLEAR:
            /* PROTOTYPE_STUB */
            break;
        case SN_SCENE_MOON_ZONE_ENTER:
            /* PROTOTYPE_STUB */
            break;
        case SN_SCENE_TRUE_ENDING:
            /* PROTOTYPE_STUB */
            break;
        default:
            break;
    }
}

sn_u8 sn_moon_zone_is_unlocked(sn_u8 emeralds_mask, sn_u8 zones_cleared_hi) {
    if ((emeralds_mask & SN_EMERALD_ALL_MASK) != SN_EMERALD_ALL_MASK) {
        return 0u;
    }
    if ((zones_cleared_hi & SN_FINAL_ZONE_CLEAR_BIT) == 0u) {
        return 0u;
    }
    return 1u;
}

sn_u8 sn_moon_zone_try_enter(sn_u8 emeralds_mask, sn_u8 zones_cleared_hi) {
    if (!sn_moon_zone_is_unlocked(emeralds_mask, zones_cleared_hi)) {
        return 0u;
    }
    sn_scene_play(SN_SCENE_MOON_ZONE_ENTER);
    return 1u;
}
