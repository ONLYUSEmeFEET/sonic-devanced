#ifndef SN_BOSS_Z5_H
#define SN_BOSS_Z5_H

#include "sn_types.h"
#include "sn_player.h"
#include "sn_entities.h"
#include "sn_act.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Zone 5 Boss: Mecha Knuckles (Angel Island Zone Act 2, SA1 boss_5_mecha_knuckles.c) */
#define SN_B5_IDLE              0u
#define SN_B5_ACTIVATE          1u   /* MKSTATE_ACTIVATE: camera Y slew, wait for player x >= spawnX+32 */
#define SN_B5_INTRO_PAN         2u   /* MKSTATE_B: lock player input, pan camera min_x -> spawnX */
#define SN_B5_INTRO_READY       3u   /* MKSTATE_C: 1-frame handoff */
#define SN_B5_ACTIVATE_2        4u   /* MKPHASE_ACTIVATE_2: activate anim (44f) */
#define SN_B5_INTRO_REACT       5u   /* MKSTATE_IDLE: Sonic reaction CHARSTATE_39 (66f) + boss intro BGM */
#define SN_B5_COMBAT_IDLE       6u   /* MKSTATE_IDLE_2: standing idle (91f), blocks grounded attacks */
#define SN_B5_SPIN_JUMP         7u   /* MKSTATE_SPIN: vertical spin jump -> glide */
#define SN_B5_GLIDE             8u   /* MKSTATE_GLIDE: horizontal glide with front spike hitbox */
#define SN_B5_LAND              9u   /* MKSTATE_LAND: fall to floor */
#define SN_B5_LAND_2            10u  /* MKSTATE_LAND_2: landing recovery (15f) */
#define SN_B5_COVER             11u  /* MKSTATE_COVER: block pose (37f), ignores grounded attacks */
#define SN_B5_SPINDASH          12u  /* MKSTATE_SPINDASH: rev spindash (61f) */
#define SN_B5_SPIN_DASH_RUN     13u  /* MKSTATE_SPIN_2: high-speed roll across arena to wall */
#define SN_B5_PUNCH             14u  /* MKSTATE_PUNCH: Phase 1 punch 1 (16f) */
#define SN_B5_PUNCH_2           15u  /* MKSTATE_PUNCH_2: Phase 1 punch 2 (18f) */
#define SN_B5_LAUNCH_ROCKET     16u  /* MKSTATE_LAUNCH_ROCKET: Phase 2 windup (30f) */
#define SN_B5_LAUNCH_ROCKET_2   17u  /* MKSTATE_LAUNCH_ROCKET_2: Phase 2 fire + recoil (38f) */
#define SN_B5_HIT               18u  /* MKSTATE_HIT: airborne knockback */
#define SN_B5_HIT_2             19u  /* MKSTATE_HIT_2: ground recovery (P1 20f, P2 1f) + Phase 2 reveal at hp==4 */
#define SN_B5_DEFEATED          20u  /* MKSTATE_DEFEATED: slow defeat knockback to floor */
#define SN_B5_DEFEATED_2        21u  /* MKSTATE_DEFEATED_2: grounded explosions (121f) */
#define SN_B5_DEFEATED_3        22u  /* MKSTATE_DEFEATED_3: final blast + 5 parts burst */
#define SN_B5_EGGMOBILE         23u  /* MKSTATE_EGGMOBILE: unlock cam.max_x=9600, pan min_x->9360 */
#define SN_B5_EGGMOBILE_2       24u  /* MKSTATE_EGGMOBILE_2: 12f anim -> spawn BossCapsule(9528,1068) */
#define SN_B5_EGGMOBILE_3       25u  /* MKSTATE_EGGMOBILE_3: escape right vx=+0x0400 until x>=max_x+32 */
#define SN_B5_DONE              26u

/* Legacy state aliases retained for regression harness source compatibility */
#define SN_B5_CAPSULE_DROP      SN_B5_EGGMOBILE_3
#define SN_B5_CAPSULE_WAIT      SN_B5_DONE

#define SN_BOSS_Z5_MAX_HP       8u
#define SN_BOSS_Z5_PHASE2_HP    4u
#define SN_B5_MAX_ROCKETS       3u
#define SN_B5_MAX_PARTS         3u
#define SN_B5_DUST_POOL         20u

typedef struct SnBossZ5 {
    sn_u8  state;
    sn_u8  phase;          /* 0 = MKPHASE_A (disguised), 1 = MKPHASE_B (Mecha Knuckles, hp <= 4) */
    sn_u8  hp;
    sn_u8  invuln;         /* SA1 unk97 (32f; ticks only outside HIT/HIT_2) */
    sn_u8  facing_right;   /* 0 = facing left (SA1 X_FLIP clear), 1 = facing right (X_FLIP set) */
    sn_u8  half_w;         /* SA1 unk98 */
    sn_u8  half_h;         /* SA1 unk99 (14 standing, 9 curled/hit, 6 glide) */
    sn_u8  anim_tick;
    sn_u8  draw_flags;     /* bit 0: draw MK, bit 1: draw Eggmobile/Eggman, bit 2: skip floor, bit 3: skip wall */
    sn_u8  anim_var;       /* active SA1 sprite variant */
    sn_u8  anim_elapsed;   /* UpdateSpriteAnimation frame calls since anim/var reset */
    sn_u8  anim_over;      /* SA1 SPRITE_FLAG_MASK_ANIM_OVER (0x4000) */
    sn_u8  hb_ready;       /* 0 on frame 0 after anim/var change (sub_804E8D4 clears hb0/hb1) */
    sn_u16 anim_id;        /* active SA1 sprite anim ID */
    sn_u16 flags;          /* SA1 flags88 low 16 bits */
    sn_u16 timer;          /* SA1 unk84 countdown */
    sn_s32 qx;             /* relative Q24.8 X from spawnX (SA1 qUnk74) */
    sn_s32 qy;             /* relative Q24.8 Y from spawnY (SA1 qUnk78) */
    sn_s16 qvx;            /* SA1 unk7C */
    sn_s16 qvy;            /* SA1 unk7E */
    sn_s16 qax;            /* SA1 unk80 */
    sn_s16 qay;            /* SA1 unk82 */
    sn_s16 cap_x;          /* capsule X (9528) */
    sn_s32 cap_qy;         /* capsule Y (1068) */
    /* Secondary vertical screen shake for LAUNCH_ROCKET_2 (p0=0x200, p1=0x10, p2=0x100) */
    sn_s16 vshake_p0;
    sn_u8  vshake_phase;   /* 0..3 quarter-cycle (0, 90, 180, 270 deg) */
    /* Homing rockets (Phase 2, SA1 MechaKnucklesRocket) */
    sn_u8  rk_active[SN_B5_MAX_ROCKETS]; /* 0=off, 1=spawn frame (hb0 inactive), 2=active */
    sn_u8  rk_angle[SN_B5_MAX_ROCKETS];
    sn_u8  rk_accel[SN_B5_MAX_ROCKETS];
    sn_u16 rk_timer[SN_B5_MAX_ROCKETS];
    sn_s32 rk_qx[SN_B5_MAX_ROCKETS];
    sn_s32 rk_qy[SN_B5_MAX_ROCKETS];
    sn_s16 rk_qvx[SN_B5_MAX_ROCKETS];
    sn_s16 rk_qvy[SN_B5_MAX_ROCKETS];
    /* Braking dust pool tracker (SA1 gDustEffectBrakingTask.unk0=20, 18f anim_0748 lifetime) */
    sn_u8  dust_timers[SN_B5_DUST_POOL];
    /* Defeat debris parts (SA1 MechaKnucklesParts; 5 RNG parts, 3 rendered for 36-cell OAM budget) */
    sn_u8  pt_active[SN_B5_MAX_PARTS];
    sn_s32 pt_qx[SN_B5_MAX_PARTS];
    sn_s32 pt_qy[SN_B5_MAX_PARTS];
    sn_s16 pt_qvx[SN_B5_MAX_PARTS];
    sn_s16 pt_qvy[SN_B5_MAX_PARTS];
    sn_s16 pt_qay[SN_B5_MAX_PARTS];
} SnBossZ5;

void sn_boss_z5_init(SnBossZ5 *b, const SnActDesc *act);
void sn_boss_z5_step(SnBossZ5 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act);

#ifdef __cplusplus
}
#endif

#endif /* SN_BOSS_Z5_H */
