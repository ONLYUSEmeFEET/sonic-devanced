#ifndef SN_BOSS_Z6_H
#define SN_BOSS_Z6_H

#include "sn_types.h"
#include "sn_player.h"
#include "sn_entities.h"
#include "sn_act.h"
#include "sn_boss_scr2.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Zone 6 Boss: Egg Snake (Cosmic Angel Zone Act 2, SA1 boss_6_egg_snake.c) */
#define SN_B6_IDLE         0u
#define SN_B6_INIT         1u  /* Task_EggSnakeInit: 120f -> BGM -> 60f -> 37f laugh -> 60f (277f) */
#define SN_B6_COMBAT       2u  /* Task_8032370: sine oscillation, bridge-slam flips, laser volleys */
#define SN_B6_DEFEAT_FALL  3u  /* Task_8032AF8: fall with +5/256 gravity + flying spikes/bolts */
#define SN_B6_DEFEAT_WAIT  4u  /* sub_8032D44: 60f floor pause -> bridge collapse + Eggmobile */
#define SN_B6_OUTRO        5u  /* sub_8032F58: Eggmobile rise -90px, turn, flee + right-chase */
#define SN_B6_DONE         6u

#define SN_BOSS_Z6_MAX_HP  8u
#define SN_B6_NUM_SEGS     9u
#define SN_B6_MAX_PROJS    8u  /* up to 6 simultaneous aimed laser shots in combat; slots 0..3 reused for 4 defeat spikes */

typedef struct SnBossZ6 {
    sn_u8  state;
    sn_u8  sub;            /* SA1 unkA9 */
    sn_u8  hits;           /* SA1 unk9A (0..8; defeated when hits > 7) */
    sn_u8  hits_snap;      /* SA1 unk9B */
    sn_u8  invuln;         /* SA1 unk9C (32f) */
    sn_u8  combat_ready;   /* SA1 unkA8 */
    sn_u8  hide_eggman;    /* SA1 unkAA (0 = draw, 1 = hidden during flip) */
    sn_u8  body_var;       /* SA1 s.variant (0..3 body; 0..1 outro Eggmobile) */
    sn_u8  hb_body_var;    /* latched previous-frame body_var for 1-frame SA1 hitbox timing */
    sn_u8  body_anim_t;
    sn_u8  body_anim_over; /* SA1 s.frameFlags & 0x4000 */
    sn_u8  egg_var;        /* SA1 s2.variant (0..5 cockpit; 4,6,7,9 outro Eggman) */
    sn_u8  egg_anim_t;
    sn_u8  egg_anim_over;  /* SA1 s2.frameFlags & 0x4000 */
    sn_u8  egg_hflip;      /* SA1 s2.frameFlags & 0x400 during outro */
    sn_u8  anim_tick;
    sn_u8  stood_seg;      /* 0..8 current bridge segment stood on, or 0xFF */
    sn_u16 timer;          /* SA1 unk98 */
    sn_s16 angle;          /* SA1 unkA0 (0..1023) */
    sn_s16 ang_spd;        /* SA1 unkA2 (Q8.8, initial 0x200) */
    sn_s16 ang_acc;        /* SA1 unkA4 */
    sn_s16 ang_cap;        /* SA1 unkA6 */
    sn_s16 rel_x;          /* SA1 unk90 */
    sn_s16 rel_y;          /* SA1 unk92 */
    sn_s16 outro_ox;       /* SA1 unk94 */
    sn_s16 outro_oy;       /* SA1 unk96 */
    sn_s32 qx;             /* SA1 qUnk78 (Q24.8 relative X) */
    sn_s32 qy;             /* SA1 qUnk7C (Q24.8 relative Y) */
    sn_s16 qvx;            /* SA1 unk80 */
    sn_s16 qvy;            /* SA1 unk84 / qUnk9E */

    /* 9 bouncy bridge segments (EggSnakeSegmentManager) */
    sn_s16 seg_y[SN_B6_NUM_SEGS];
    sn_u8  mgr_active;     /* 0 = uninit, 1 = waiting 1st frame, 2 = stepping */
    sn_u8  mgr_mode;       /* SA1 unk54: 0=idle, 1=stand, 2=slam */
    sn_u8  mgr_slam_idx;   /* SA1 unk55 */
    sn_u8  mgr_stand_idx;  /* SA1 unk56 */
    sn_u8  mgr_slam_down;  /* SA1 unk57: 0xFF while slamming down */
    sn_u8  mgr_destroyed;  /* SA1 unk58: 1 after bridge collapse */
    sn_u8  mgr_blink;      /* SA1 unk5E low byte */
    sn_u8  prev_in_air;    /* sPlayerSpeedState.moveState & MOVESTATE_IN_AIR */
    sn_s16 mgr_max_dep;    /* SA1 unk5A: 8 or 32 */
    sn_s16 mgr_vel;        /* SA1 unk5C: integer px/f slam velocity */
    sn_s16 prev_air_vy;    /* sPlayerSpeedState.qSpeedAirY */

    /* Laser emitter & aimed projectiles (reused as 4 flying spikes on defeat) */
    sn_u16 laser_cd;       /* SA1 proj->unk60 (initial 600) */
    sn_u8  laser_cnt;      /* SA1 proj->unk62 (0..3) */
    sn_u8  laser_anim_t;
    sn_u8  laser_over;
    sn_u8  laser_vflip;
    sn_u8  pr_active_cnt;
    sn_u8  seg_nonzero;
    sn_u8  seg_settled;
    sn_u8  pr_active[SN_B6_MAX_PROJS];
    sn_s32 pr_qx[SN_B6_MAX_PROJS];
    sn_s32 pr_qy[SN_B6_MAX_PROJS];
    sn_s16 pr_qvx[SN_B6_MAX_PROJS];
    sn_s16 pr_qvy[SN_B6_MAX_PROJS];

    /* Cached read-only SCR2 chassis render state (zero simulation impact) */
    sn_s16 scr2_wx;
    sn_s16 scr2_wy;
    sn_u8  scr2_frame;
    sn_u8  scr2_vflip;
    sn_u8  scr2_visible;
    sn_u8  scr2_active;
} SnBossZ6;

void sn_boss_z6_init(SnBossZ6 *b, const SnActDesc *act);
void sn_boss_z6_step(SnBossZ6 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act);
void sn_boss_z6_get_scr2_view(const SnBossZ6 *b, SnBossScr2View *out);

#ifdef __cplusplus
}
#endif

#endif /* SN_BOSS_Z6_H */
