#ifndef SN_BOSS_Z4_H
#define SN_BOSS_Z4_H

#include "sn_types.h"
#include "sn_player.h"
#include "sn_entities.h"
#include "sn_act.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Zone 4 Boss: Egg Spider (Ice Mountain Zone Act 2, retail boss_4_egg_spider.c) */
#define SN_B4_IDLE          0u
#define SN_B4_INTRO_DESCEND 1u
#define SN_B4_SWING         2u
#define SN_B4_DROP_ATTACK   3u
#define SN_B4_RETRACT       4u
#define SN_B4_EXPLODE       5u
#define SN_B4_CAPSULE_DROP  6u
#define SN_B4_CAPSULE_WAIT  7u
#define SN_B4_DONE          8u

#define SN_BOSS_Z4_MAX_HP   8u
#define SN_B4_MAX_ICICLES   2u

typedef struct SnBossZ4 {
    sn_u8  state;
    sn_u8  hp;
    sn_u8  invuln;
    sn_u8  timer;
    sn_u8  egg_face;       /* 0=normal, 1=laugh, 2=hurt */
    sn_u8  face_timer;
    sn_u8  facing_left;
    sn_u8  anim_tick;
    sn_u8  swing_phase;
    sn_s32 qx;
    sn_s32 qy;
    sn_s16 qvx;
    sn_s16 qvy;
    /* Retail IciclePlatform helpers Sonic can stand on to reach Egg Spider */
    sn_u8  ic_active[SN_B4_MAX_ICICLES];
    sn_s16 ic_x[SN_B4_MAX_ICICLES];
    sn_s16 ic_y[SN_B4_MAX_ICICLES];
    sn_s16 ic_vy[SN_B4_MAX_ICICLES];
    sn_u8  ic_timer[SN_B4_MAX_ICICLES];
} SnBossZ4;

void sn_boss_z4_init(SnBossZ4 *b, const SnActDesc *act);
void sn_boss_z4_step(SnBossZ4 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act);

#ifdef __cplusplus
}
#endif

#endif /* SN_BOSS_Z4_H */
