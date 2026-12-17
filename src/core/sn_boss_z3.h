#ifndef SN_BOSS_Z3_H
#define SN_BOSS_Z3_H

#include "sn_types.h"
#include "sn_player.h"
#include "sn_entities.h"
#include "sn_act.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Zone 3 Boss: Egg Ball (Casino Paradise Zone Act 2, 8 HP, 4 extendable wall pipes + bouncing Spike Ball) */
#define SN_B3_IDLE          0u
#define SN_B3_INTRO_EXTEND  1u
#define SN_B3_INTRO_LAUGH   2u
#define SN_B3_EMERGE        3u
#define SN_B3_ATTACK        4u
#define SN_B3_RETREAT       5u
#define SN_B3_EXPLODE       6u
#define SN_B3_CAPSULE_DROP  7u
#define SN_B3_CAPSULE_WAIT  8u
#define SN_B3_DONE          9u

#define SN_BOSS_Z3_MAX_HP   8u

typedef struct SnBossZ3 {
    sn_u8  state;
    sn_u8  hp;
    sn_u8  invuln;
    sn_u8  timer;
    sn_u8  pipe_idx;       /* 0=left-low, 1=right-low, 2=left-high, 3=right-high */
    sn_u8  pipe_ext;       /* 0..24 px horizontal pipe extension */
    sn_u8  egg_face;       /* 0=normal, 1=laugh, 2=hurt */
    sn_u8  face_timer;
    sn_u8  facing_left;
    sn_u8  anim_tick;
    sn_s16 x;
    sn_s16 y;
    sn_s16 target_x;
    sn_u8  ball_active;
    sn_u8  ball_timer;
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
