#ifndef SN_BOSS_Z3_H
#define SN_BOSS_Z3_H

#include "sn_types.h"
#include "sn_player.h"
#include "sn_entities.h"
#include "sn_act.h"
#include "sn_boss_scr2.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Zone 3 Boss: Egg Ball (Casino Paradise Zone Act 2, boss_3_egg_ball.c) */
#define SN_B3_IDLE            0u
#define SN_B3_WAIT121         1u
#define SN_B3_INTRO_RISE      2u
#define SN_B3_INTRO_LAUGH_ASC 3u
#define SN_B3_WAIT_VOLLEY     4u
#define SN_B3_VOLLEY          5u
#define SN_B3_DEFEAT_BOUNCE   6u
#define SN_B3_DEFEAT_EXPLODE  7u
#define SN_B3_DONE            8u

/* Compatibility aliases for main.c and existing callers */
#define SN_B3_INTRO_PIPES     1u
#define SN_B3_INTRO_LAUGH     2u
#define SN_B3_INTRO_ASCEND    3u
#define SN_B3_EXPLODE         6u

#define SN_BOSS_Z3_MAX_HP     8u

typedef struct SnBossZ3 {
    sn_u8  state;
    sn_u8  sub;            /* state 3 sub-phase: 0=laugh, 1=wait60, 2=ascend */
    sn_u8  hp;
    sn_u8  invuln;
    sn_u16 timer;          /* SA1 unk88 (121f wait, 60f waits, 240f defeat explode) */
    sn_u8  pipe_active;    /* 0=inactive, 1=90f delay, 2=extending/retracting */
    sn_u8  pipe_delay;     /* 90 down to 0 */
    sn_u8  pipe_ext;       /* 0..32 px extension (1 px/f extend, 2 px/f retract) */
    sn_u8  stood_pipe;     /* 0=none, 1=pipe 0, 2=pipe 1 */
    sn_u8  pair_idx;       /* 0..7 volley pair index */
    sn_u8  egg_face;       /* 0=normal, 1=laugh, 2=hurt */
    sn_u8  face_timer;
    sn_u8  facing_left;    /* 1=facing left (X_FLIP clear), 0=facing right (X_FLIP set) */
    sn_u8  anim_tick;
    sn_u8  egg_active;
    sn_u8  ball_state;     /* 0=unspawned, 1=idle, 2=active volley, 3=defeat bounce */
    sn_u8  ball_launch;    /* SA1 EggBall_44 unk42 launch latch */
    sn_u16 ball_timer;     /* SA1 EggBall_44 unk40 defeat timer */
    sn_s32 qx;             /* Q24.8 world X (7664 + qUnk70) */
    sn_s32 qy;             /* Q24.8 world Y (2256 + qUnk74) */
    sn_s16 qvx;
    sn_s16 qvy;
    sn_s16 defeat_qvy;     /* SA1 qUnk90 */
    sn_s32 ball_qx;        /* Q24.8 Spike Ball world X */
    sn_s32 ball_qy;        /* Q24.8 Spike Ball world Y */
    sn_s16 ball_qvx;
    sn_s16 ball_qvy;
} SnBossZ3;

void sn_boss_z3_init(SnBossZ3 *b, const SnActDesc *act);
void sn_boss_z3_step(SnBossZ3 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act);
void sn_boss_z3_get_scr2_view(const SnBossZ3 *b, SnBossScr2View *out);

#ifdef __cplusplus
}
#endif

#endif /* SN_BOSS_Z3_H */
