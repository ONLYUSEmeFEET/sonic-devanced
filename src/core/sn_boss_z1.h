#ifndef SN_BOSS_Z1_H
#define SN_BOSS_Z1_H

#include "sn_types.h"
#include "sn_player.h"
#include "sn_entities.h"
#include "sn_act.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SN_BOSS_IDLE          0u  /* Eggman hovering in Egg Mobile at bridge entrance */
#define SN_BOSS_INTRO         1u  /* Egg Hammer Tank II descending into locked arena */
#define SN_BOSS_PATROL        2u
#define SN_BOSS_WINDUP        3u
#define SN_BOSS_SLAM          4u
#define SN_BOSS_RECOVER       5u
#define SN_BOSS_EXPLODE       6u
#define SN_BOSS_DONE          7u
#define SN_BOSS_CHASE_SHOCK   8u  /* Eggman spots Sonic (! shock) on bridge */
#define SN_BOSS_CHASE_FLEE    9u  /* Eggman flies rightward fleeing from Sonic */
#define SN_BOSS_ESCAPE       10u  /* Egg Mobile pops out and flees off right edge */
#define SN_BOSS_CAPSULE_DROP 11u  /* Boss Capsule falls onto bridge */
#define SN_BOSS_CAPSULE_WAIT 12u  /* Waiting for Sonic to smash capsule switch */
#define SN_BOSS_CAPSULE_OPEN 13u  /* Capsule popped open, festive sparks + Sonic victory */

#define SN_BOSS_Z1_MAX_HP 8u

typedef struct SnBossZ1 {
    sn_u8  state;
    sn_u8  hp;
    sn_u8  invuln;
    sn_u8  timer;
    sn_u8  facing_left;
    sn_u8  anim_tick;
    sn_u8  arm_angle;       /* 0..255 continuous swinging hammer arm angle (0=up, +0x52=floor slam) */
    sn_u8  slam_impacted;   /* 1 once hammer head strikes bridge floor during SN_BOSS_SLAM */
    sn_s16 x;
    sn_s16 y;
    sn_s16 vx;
    sn_s16 ham_x;
    sn_s16 ham_y;
} SnBossZ1;

void sn_boss_z1_init(SnBossZ1 *b, const SnActDesc *act);
void sn_boss_z1_step(SnBossZ1 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act);

#ifdef __cplusplus
}
#endif

#endif /* SN_BOSS_Z1_H */
