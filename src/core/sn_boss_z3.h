#ifndef SN_BOSS_Z3_H
#define SN_BOSS_Z3_H

#include "sn_types.h"
#include "sn_player.h"
#include "sn_entities.h"
#include "sn_act.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Zone 3 Boss: Egg Ball (Casino Paradise Zone Act 2, ref: sa2-main boss_3_egg_ball.c (unverified) 8-pipe boss) */
#define SN_B3_IDLE          0u
#define SN_B3_INTRO_PIPES   1u
#define SN_B3_INTRO_RISE    2u
#define SN_B3_INTRO_LAUGH   3u
#define SN_B3_INTRO_ASCEND  4u
#define SN_B3_WAIT_VOLLEY   5u
#define SN_B3_VOLLEY        6u
#define SN_B3_EXPLODE       7u
#define SN_B3_CAPSULE_DROP  8u
#define SN_B3_CAPSULE_WAIT  9u
#define SN_B3_DONE          10u

#define SN_BOSS_Z3_MAX_HP   8u

typedef struct SnBossZ3 {
    sn_u8  state;
    sn_u8  hp;
    sn_u8  invuln;
    sn_u8  timer;
    sn_u8  pipe_ext;       /* 0..16 px smooth pipe extension/retraction */
    sn_u8  pair_idx;       /* 0..7 index into retail SONICN.APP 0x1398F8 pair table */
    sn_u8  egg_face;       /* 0=normal, 1=laugh, 2=hurt */
    sn_u8  face_timer;
    sn_u8  facing_left;
    sn_u8  anim_tick;
    sn_u8  egg_active;
    sn_u8  ball_active;
    sn_s32 qx;
    sn_s32 qy;
    sn_s16 qvx;
    sn_s16 qvy;
    sn_s32 ball_qx;
    sn_s32 ball_qy;
    sn_s16 ball_qvx;
    sn_s16 ball_qvy;
} SnBossZ3;

void sn_boss_z3_init(SnBossZ3 *b, const SnActDesc *act);
void sn_boss_z3_step(SnBossZ3 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act);

#ifdef __cplusplus
}
#endif

#endif /* SN_BOSS_Z3_H */
