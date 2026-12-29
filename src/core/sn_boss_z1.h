#ifndef SN_BOSS_Z1_H
#define SN_BOSS_Z1_H

#include "sn_types.h"
#include "sn_player.h"
#include "sn_entities.h"
#include "sn_act.h"
#include "sn_boss_scr2.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Canonical Boss 1 (Egg Hammer Tank II) state IDs matching GBA oracle telemetry */
#define SN_BOSS_IDLE            0u
#define SN_BOSS_INTRO_WAIT      1u  /* Task_EggHammerTank_Intro */
#define SN_BOSS_INTRO_SHOCK     2u  /* Task_8025CC4 */
#define SN_BOSS_INTRO_TURN      3u  /* Task_8025D80 */
#define SN_BOSS_INTRO_FLEE      4u  /* Task_8025E6C */
#define SN_BOSS_WAIT121         5u  /* Task_EggHammerTankMain */
#define SN_BOSS_PHASE1          6u  /* Task_802611C */
#define SN_BOSS_PHASE2          7u  /* Task_80264C8 */
#define SN_BOSS_DEFEAT_BOUNCE   8u  /* Task_8026C44 */
#define SN_BOSS_DEFEAT_EXPLODE  9u  /* Task_8026ED0 */
#define SN_BOSS_DONE           10u

/* Compatibility aliases for main.c and legacy tests */
#define SN_BOSS_CHASE_SHOCK     SN_BOSS_INTRO_SHOCK
#define SN_BOSS_CHASE_FLEE      SN_BOSS_INTRO_FLEE
#define SN_BOSS_INTRO           SN_BOSS_WAIT121
#define SN_BOSS_EXPLODE         SN_BOSS_DEFEAT_BOUNCE
#define SN_BOSS_ESCAPE          SN_BOSS_DEFEAT_EXPLODE

#define SN_BOSS_Z1_MAX_HP       8u
#define SN_BOSS_Z1_ARM_SEGS     5u

typedef struct SnBossZ1Debris {
    sn_u8  active;
    sn_u8  timer;
    sn_s16 ox;
    sn_s16 oy;
    sn_s32 qx;
    sn_s32 qy;
    sn_s16 qvx;
    sn_s16 qvy;
} SnBossZ1Debris;

typedef struct SnBossZ1 {
    sn_u8  state;
    sn_u8  hp;
    sn_u8  hits;            /* SA1 unk9A (0..8) */
    sn_u8  invuln;          /* SA1 unk9B (0..64) */
    sn_u8  x_flip;          /* 0=facing left, 1=facing right (X_FLIP) */
    sn_u8  impact_latch;    /* SA1 unk9C Phase 2 ground impact latch */
    sn_u8  intro_done;      /* 1 once BOSS_1_INTRO finished */
    sn_u8  tank_done;       /* 1 once EGG_HAMMER_TANK finished */
    sn_u8  body_hb_ready;   /* 1 once first anim_0607 hitbox frame ran */
    sn_u8  body_anim_tick;  /* 0..11 anim_0607 v1/v2 loop counter */
    sn_u8  hb0_xflip;       /* X_FLIP snapshot when body hb0 was last set */
    sn_u8  egg_var;         /* 0=normal, 1=laugh, 2=hurt */
    sn_u8  egg_timer;
    sn_u8  scr2_hide;       /* 1 during hurt-flash blink-off frames */
    sn_u16 timer16;         /* SA1 unk98 frame timer */
    sn_s16 angle;           /* SA1 unk94 10-bit hammer angle */
    sn_s16 ang_vel;         /* SA1 unk96 angular step per frame */
    sn_s16 defeat_vy;       /* SA1 qUnk9E defeat fall velocity */
    sn_s32 qx;              /* SA1 qUnk8C Q24.8 delta X from origin */
    sn_s32 qy;              /* SA1 qUnk90 Q24.8 delta Y from origin */
    sn_s16 x;               /* World pixel X */
    sn_s16 y;               /* World pixel Y */
    sn_s16 ham_x;           /* Hammer head world pixel X */
    sn_s16 ham_y;           /* Hammer head world pixel Y */
    sn_s16 ham_rot;         /* Hammer defeat spin rotation (10-bit) */
    sn_s16 ham_rot_spd;     /* Hammer defeat spin speed (+/-42) */
    SnBossZ1Debris arms[SN_BOSS_Z1_ARM_SEGS];
    SnBossZ1Debris hammer_deb;
} SnBossZ1;

void sn_boss_z1_init(SnBossZ1 *b, const SnActDesc *act);
void sn_boss_z1_step(SnBossZ1 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act);
void sn_boss_z1_get_scr2_view(const SnBossZ1 *b, SnBossScr2View *out);

#ifdef __cplusplus
}
#endif

#endif /* SN_BOSS_Z1_H */
