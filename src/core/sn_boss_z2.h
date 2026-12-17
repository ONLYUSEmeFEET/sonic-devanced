#ifndef SN_BOSS_Z2_H
#define SN_BOSS_Z2_H

#include "sn_types.h"
#include "sn_player.h"
#include "sn_entities.h"
#include "sn_act.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Zone 2 Boss: Egg Press (Secret Base Zone Act 2, arena x=8848..9008, floor y=1440) */
#define SN_B2_IDLE          0u
#define SN_B2_INTRO_DROP    1u
#define SN_B2_INTRO_LAUGH   2u
#define SN_B2_COIL          3u
#define SN_B2_HOP           4u
#define SN_B2_HIGH_JUMP     5u
#define SN_B2_LAND          6u
#define SN_B2_REST          7u
#define SN_B2_EXPLODE       8u
#define SN_B2_ESCAPE        9u
#define SN_B2_CAPSULE_DROP  10u
#define SN_B2_CAPSULE_WAIT  11u
#define SN_B2_CAPSULE_OPEN  12u
#define SN_B2_DONE          13u

#define SN_BOSS_Z2_MAX_HP   8u

typedef struct SnBossZ2 {
    sn_u8  state;
    sn_u8  hp;
    sn_u8  invuln;
    sn_u8  timer;
    sn_u8  facing_left;
    sn_u8  anim_tick;
    sn_u8  hop_count;
    sn_u8  egg_face;      /* 0=normal, 1=laugh, 2=hurt */
    sn_u8  face_timer;
    sn_u8  high_slam_flag;
    sn_s32 qx;            /* Q24.8 world X */
    sn_s32 qy;            /* Q24.8 world Y (bottom of spring base) */
    sn_s16 qvx;           /* Q8.8 horizontal velocity */
    sn_s16 qvy;           /* Q8.8 vertical velocity */
    sn_s16 qgrav;         /* Q8.8 gravity per frame */
} SnBossZ2;

void sn_boss_z2_init(SnBossZ2 *b, const SnActDesc *act);
void sn_boss_z2_step(SnBossZ2 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act);

#ifdef __cplusplus
}
#endif

#endif /* SN_BOSS_Z2_H */
