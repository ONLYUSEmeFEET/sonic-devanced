#ifndef SN_SCENES_H
#define SN_SCENES_H

#include "../core/sn_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Cutscene slot hooks (DV-008+) and Moon Zone unlock gate.
 *
 * Every cutscene slot is a marked PROTOTYPE_STUB no-op until its zone scene is
 * implemented in later phases. The Moon Zone gate checks all 7 Chaos Emeralds
 * (bits 0..6 of emeralds_mask) plus the final zone clear bit (bit 6 of
 * zones_cleared_hi in SNDV v3 save data).
 */

#define SN_FINAL_ZONE_CLEAR_BIT 0x40u /* Zone 7 (final zone) cleared in zones_cleared_hi */

typedef enum SnSceneId {
    SN_SCENE_NONE = 0,
    SN_SCENE_INTRO,
    SN_SCENE_Z1_A1_TO_A2,
    SN_SCENE_Z1_BOSS_CLEAR,
    SN_SCENE_Z2_A1_TO_A2,
    SN_SCENE_Z2_BOSS_CLEAR,
    SN_SCENE_Z3_A1_TO_A2,
    SN_SCENE_Z3_BOSS_CLEAR,
    SN_SCENE_Z4_A1_TO_A2,
    SN_SCENE_Z4_BOSS_CLEAR,
    SN_SCENE_Z5_A1_TO_A2,
    SN_SCENE_Z5_BOSS_CLEAR,
    SN_SCENE_Z6_A1_TO_A2,
    SN_SCENE_Z6_BOSS_CLEAR,
    SN_SCENE_FINAL_ZONE_CLEAR,
    SN_SCENE_MOON_ZONE_ENTER,
    SN_SCENE_TRUE_ENDING,
    SN_SCENE_COUNT
} SnSceneId;

/* Map a cleared act index to its inter-act or post-boss cutscene slot. */
SnSceneId sn_scene_for_act_clear(sn_u8 act_index);

/* Invoke a cutscene slot hook (every slot is PROTOTYPE_STUB no-op until built). */
void sn_scene_play(SnSceneId id);

/* Moon Zone unlock gate: returns 1 if all 7 emeralds + final zone cleared. */
sn_u8 sn_moon_zone_is_unlocked(sn_u8 emeralds_mask, sn_u8 zones_cleared_hi);

/* Enter Moon Zone stub hook if unlocked; returns 1 if triggered, else 0. */
sn_u8 sn_moon_zone_try_enter(sn_u8 emeralds_mask, sn_u8 zones_cleared_hi);

/* Observability helpers for host unit tests. */
void      sn_scene_reset_stats(void);
SnSceneId sn_scene_last_played(void);
sn_u16    sn_scene_play_count(void);

#ifdef __cplusplus
}
#endif

#endif /* SN_SCENES_H */
