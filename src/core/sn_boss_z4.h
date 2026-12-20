#ifndef SN_BOSS_Z4_H
#define SN_BOSS_Z4_H

#include "sn_types.h"
#include "sn_player.h"
#include "sn_entities.h"
#include "sn_act.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Zone 4 Boss: Egg Spider (Ice Mountain Zone Act 2, sa2-main boss_4_egg_spider.c) */
#define SN_B4_IDLE          0u
#define SN_B4_INTRO         1u
#define SN_B4_WAIT          2u
#define SN_B4_WALK          3u
#define SN_B4_PRE_SHAKE     4u
#define SN_B4_SHAKE         5u
#define SN_B4_DEFEAT_FALL   6u
#define SN_B4_EXPLODE       7u
#define SN_B4_CAPSULE_DROP  8u
#define SN_B4_CAPSULE_WAIT  9u
#define SN_B4_DONE          10u

#define SN_BOSS_Z4_MAX_HP   8u
#define SN_B4_MAX_ICICLES   2u

typedef struct SnBossZ4 {
    sn_u8  state;
    sn_u8  substate;
    sn_u8  hp;
    sn_u8  invuln;
    sn_u16 timer;
    sn_u16 icicle_cd;
    sn_u8  egg_face;       /* 0=normal, 1=laugh, 2=hurt */
    sn_u8  face_timer;
    sn_u8  facing_left;
    sn_u8  anim_tick;
    sn_u8  target_idx;
    sn_s32 qx;             /* world Q24.8 X */
    sn_s32 qy;             /* world Q24.8 Y */
    sn_s32 qtarget_x;      /* world Q24.8 target X */
    sn_s16 qvx;
    sn_s16 qvy;
    /* SA1 IciclePlatform helpers Sonic rides underwater to reach Egg Spider */
    sn_u8  ic_active[SN_B4_MAX_ICICLES];
    sn_s16 ic_x[SN_B4_MAX_ICICLES];
    sn_s32 ic_qy[SN_B4_MAX_ICICLES];
    sn_s32 ic_qvy[SN_B4_MAX_ICICLES];
    sn_s16 ic_acc[SN_B4_MAX_ICICLES];
} SnBossZ4;

void sn_boss_z4_init(SnBossZ4 *b, const SnActDesc *act);
void sn_boss_z4_step(SnBossZ4 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act);

#ifdef __cplusplus
}
#endif

#endif /* SN_BOSS_Z4_H */
