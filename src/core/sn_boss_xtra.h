#ifndef SN_BOSS_XTRA_H
#define SN_BOSS_XTRA_H

#include "sn_types.h"
#include "sn_act.h"
#include "sn_player.h"
#include "sn_entities.h"
#include "sn_terrain.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SN_XTRA_PARTS     18u
#define SN_XTRA_CAPSULES   2u
#define SN_XTRA_ROCKS     16u
#define SN_XTRA_LASERS     4u

typedef struct SnXtraCapsule {
    sn_u8  state;    /* 0=off, 1=move48, 2=track_y, 3=lunge, 4=cap_anim, 5=cap_hold */
    sn_s16 timer;
    sn_s32 qx;
    sn_s32 qy;
    sn_s16 qvx;
    sn_s16 qvy;
    sn_s16 shake_x;
} SnXtraCapsule;

typedef struct SnXtraRock {
    sn_u8  kind;     /* 0=off, 1=ROCK0(lg), 2=ROCK1(md), 3=ROCK2(sm shard) */
    sn_u8  ready;    /* 0 on spawn tick (hitboxes inactive), 1 after first anim update */
    sn_s32 qx;
    sn_s32 qy;
    sn_s16 qvx;
    sn_s16 qvy;
} SnXtraRock;

typedef struct SnXtraLaser {
    sn_u8  active;
    sn_u8  timer;
    sn_s32 qx;
    sn_s32 qy;
} SnXtraLaser;

typedef struct SnBossXtra {
    sn_u8  state;          /* SuperEggRobo unk6E (0..14) */
    sn_u8  next_state;     /* SuperEggRobo unk6F (0..14) */
    sn_u8  hp;             /* SuperEggRobo unk68 (8 Normal) */
    sn_u8  invuln;         /* SuperEggRobo unk69 (32f flash) */
    sn_u8  cleared;        /* 1 once defeat fade finishes -> Extra Stage Results */
    sn_u8  dead_phase;     /* 0=alive, 1=Task_PlayerDied, 2=Task_PlayerHandleDeath */
    sn_u8  warn_timer;     /* Task_804A71C unk4 (0..192, clears 0x400000 at 128) */
    sn_u8  scroll_wrapped; /* 1 after first 2688 px lunar floor wrap */
    sn_u8  ring_timer;     /* Super Sonic timerSpeedup (0..59) */
    sn_u8  dash_cd;        /* Super Sonic unk61 (8f cooldown) */
    sn_u8  dash_active;    /* Super Sonic unk62 (1 while dash attacking) */
    sn_u8  knock_spin;     /* Super Sonic unk2A (24f knockback spin) */
    sn_u8  captured;       /* 1 while held by capsule (MOVESTATE_GOAL_REACHED) */
    sn_u8  dash_aura_t;    /* visual dash aura timer */
    sn_u8  results_active; /* 1 once Extra Stage Results sequence active */
    sn_u8  anim_tick;      /* Super Sonic / boss visual frame tick */
    sn_u8  caps_active;    /* count of live capsules */
    sn_u8  rocks_active;   /* count of live rocks/shards */
    sn_u8  lasers_active;  /* count of live ground lasers */

    sn_s16 scroll_x;       /* incremental lunar scroll phase 0..2687 (zero div) */
    sn_s16 qvx;            /* boss qUnk4C */
    sn_s16 qvy;            /* boss qUnk4E */
    sn_s16 qax;            /* boss qUnk50 */
    sn_s16 qay;            /* boss qUnk52 */
    sn_s16 base_y;         /* boss qUnk64 (248) */
    sn_s16 state_timer;    /* boss qUnk54 */
    sn_s16 laser_reps;     /* boss qUnk56 */
    sn_s16 cap_timer;      /* boss unk6C (240f capsule interval) */
    sn_u16 head_u4;        /* part[1] unk0.unk4 (eye beam & ground laser) */
    sn_u16 farm_u4;        /* part[2] unk0.unk4 (front arm windup/punch) */
    sn_u16 barm_u4;        /* part[7] unk0.unk4 (back arm windup/punch) */
    sn_u16 results_timer;  /* extra_stage_results pacing counter */
    sn_u16 part_u76[SN_XTRA_PARTS]; /* local joint angles */
    sn_u16 part_u70[SN_XTRA_PARTS]; /* world joint angles */

    sn_s32 qx;             /* boss qUnk44 */
    sn_s32 qy;             /* boss qUnk48 */
    sn_u32 stage_time;     /* SA1 gStageTime */
    sn_u32 flags58;        /* SER_FLAG__2 | SER_FLAG__80 | SER_FLAG__400000 */
    sn_u32 part_done_mask; /* boss unk5C */
    sn_u32 results_bonus;  /* Extra Stage clear bonus (100*rings + time bonus) */

    /* Cached world positions of parts [0] torso, [14] front foot, [17] back foot */
    sn_s32 probe_qx[3];
    sn_s32 probe_qy[3];

    SnXtraCapsule caps[SN_XTRA_CAPSULES];
    SnXtraRock    rocks[SN_XTRA_ROCKS];
    SnXtraLaser   lasers[SN_XTRA_LASERS];
} SnBossXtra;

void   sn_boss_xtra_init(SnBossXtra *b, SnPlayerState *p, const SnActDesc *act);
void   sn_boss_xtra_frame(SnBossXtra *b, SnPlayerState *p, SnEntityWorld *w,
                          SnTerrainCtx *tctx, const SnActDesc *act,
                          sn_u8 pad_held, sn_u8 pad_pressed);
sn_u8  sn_boss_xtra_is_cleared(const SnBossXtra *b);
sn_s16 sn_boss_xtra_scroll_x(const SnBossXtra *b);
sn_u32 sn_boss_xtra_results_bonus(const SnBossXtra *b);
sn_u16 sn_boss_xtra_results_timer(const SnBossXtra *b);
sn_s16 sn_boss_xtra_torso_x(const SnBossXtra *b);
sn_s16 sn_boss_xtra_torso_y(const SnBossXtra *b);
sn_u8  sn_boss_xtra_is_hurt_flash(const SnBossXtra *b);
sn_u8  sn_boss_xtra_is_visible(const SnBossXtra *b);

#ifdef __cplusplus
}
#endif

#endif /* SN_BOSS_XTRA_H */
