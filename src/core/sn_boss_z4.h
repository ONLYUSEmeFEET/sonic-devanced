#ifndef SN_BOSS_Z4_H
#define SN_BOSS_Z4_H

#include "sn_types.h"
#include "sn_player.h"
#include "sn_entities.h"
#include "sn_act.h"
#include "sn_boss_scr2.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Zone 4 Boss: Egg Spider (Ice Mountain Zone Act 2, boss_4_egg_spider.c) */
#define SN_B4_IDLE          0u
#define SN_B4_INTRO_WAIT    1u
#define SN_B4_INTRO_WALK    2u
#define SN_B4_INTRO_HOLD    3u
#define SN_B4_INTRO_LAUGH   4u
#define SN_B4_INTRO_EXIT    5u
#define SN_B4_WAIT          6u
#define SN_B4_WALK          7u
#define SN_B4_PRE_SHAKE     8u
#define SN_B4_SHAKE         9u
#define SN_B4_DEFEAT_FALL   10u
#define SN_B4_EXPLODE       11u
#define SN_B4_DONE          12u

/* Compatibility aliases for main.c and existing callers */
#define SN_B4_INTRO         1u

#define SN_BOSS_Z4_MAX_HP   8u
#define SN_B4_MAX_ICICLES   8u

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
    sn_u8  prev_underwater;/* tracks previous-frame underwater flag for player.c:4388 PRNG sync */
    sn_u8  water_draining; /* 1 while draining water_level toward water_target */
    sn_s16 water_target;
    sn_s32 qx;             /* world Q24.8 X (8816 + qUnk6C) */
    sn_s32 qy;             /* world Q24.8 Y (1616 + qUnk70) */
    sn_s32 qtarget_x;      /* world Q24.8 target X (8816 + unk80) */
    sn_s16 qvx;
    sn_s16 qvy;            /* SA1 qUnk88 defeat fall vy */
    /* SA1 IciclePlatform simulation pool in FIFO task creation order (up to 8 simultaneous) */
    sn_u8  ic_count;
    sn_u8  stood_icicle;   /* 0xFF=none, else 0..ic_count-1 (mirrors SA1 single gPlayer.stoodObj) */
    sn_s16 ic_x[SN_B4_MAX_ICICLES];
    sn_s32 ic_qoff_y[SN_B4_MAX_ICICLES];
    sn_s32 ic_qvy[SN_B4_MAX_ICICLES];
    sn_s16 ic_acc[SN_B4_MAX_ICICLES];
} SnBossZ4;

void sn_boss_z4_init(SnBossZ4 *b, const SnActDesc *act);
void sn_boss_z4_step(SnBossZ4 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act);
void sn_boss_z4_get_scr2_view(const SnBossZ4 *b, SnBossScr2View *out);

#ifdef __cplusplus
}
#endif

#endif /* SN_BOSS_Z4_H */
