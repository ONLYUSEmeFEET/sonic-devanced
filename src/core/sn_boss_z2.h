#ifndef SN_BOSS_Z2_H
#define SN_BOSS_Z2_H

#include "sn_types.h"
#include "sn_player.h"
#include "sn_entities.h"
#include "sn_act.h"
#include "sn_boss_scr2.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Canonical Boss 2 (Egg Press) state IDs matching GBA oracle telemetry */
#define SN_B2_IDLE              0u
#define SN_B2_WAIT121           1u  /* Task_EggPressMain */
#define SN_B2_INTRO_DROP        2u  /* Task_802DC3C */
#define SN_B2_INTRO_LAUGH       3u  /* Task_802DDCC */
#define SN_B2_COIL              4u  /* Task_802DEFC */
#define SN_B2_HOP               5u  /* Task_802E130 */
#define SN_B2_LAND              6u  /* Task_802E290 */
#define SN_B2_REST              7u  /* Task_802E3DC */
#define SN_B2_HIGH_JUMP         8u  /* Task_802E500 */
#define SN_B2_HIGH_LAND         9u  /* Task_802E714 */
#define SN_B2_DEFEAT_BOUNCE    10u  /* Task_802EA8C */
#define SN_B2_DEFEAT_EXPLODE   11u  /* sub_802ECFC */
#define SN_B2_DONE             12u

/* Compatibility alias for main.c and legacy tests */
#define SN_B2_EXPLODE          SN_B2_DEFEAT_BOUNCE

#define SN_BOSS_Z2_MAX_HP       8u

typedef struct SnBossZ2 {
    sn_u8  state;
    sn_u8  hp;
    sn_u8  hits;            /* SA1 unkAE (0..8) */
    sn_u8  invuln;          /* SA1 unkAF (0..32) */
    sn_u8  x_flip;          /* 0=facing left, 1=facing right (X_FLIP) */
    sn_u8  high_cnt;        /* SA1 unkB0 high-jump cadence counter */
    sn_u8  done;            /* 1 once defeated and capsule spawned */
    sn_u8  body_var;        /* anim_0620 variant: 0=stand, 1=coil/land, 2=high-slam */
    sn_u8  body_prev_var;   /* prevVariant sentinel (0xFF forces reset) */
    sn_u8  body_tick;       /* frame ticker within active body_var */
    sn_u8  body_anim_over;  /* 1 once anim_0620 END() reached */
    sn_u8  egg_var;         /* anim_0618 variant: 0=normal, 1=laugh, 2=hurt */
    sn_u8  egg_prev_var;    /* prevVariant sentinel (0xFF forces reset) */
    sn_u8  egg_tick;        /* frame ticker within active egg_var */
    sn_u8  egg_anim_over;   /* 1 once anim_0618 END() reached */
    sn_u8  hb_valid;        /* 1 once anim_0620 set hitboxes[0] & [1] */
    sn_s8  hb0_l;
    sn_s8  hb0_t;
    sn_s8  hb0_r;
    sn_s8  hb0_b;
    sn_s8  hb1_l;
    sn_s8  hb1_t;
    sn_s8  hb1_r;
    sn_s8  hb1_b;
    sn_u16 timer16;         /* SA1 unkAC frame timer */
    sn_s16 defeat_vy;       /* SA1 qUnkB2 defeat bounce velocity */
    sn_s32 qdx;             /* SA1 qUnk94 Q24.8 delta X from 9008 */
    sn_s32 qdy;             /* SA1 qUnk98 Q24.8 delta Y from 1440 */
    sn_s32 qx;              /* Q24.8 world X (SN_Q(9008) + qdx) */
    sn_s32 qy;              /* Q24.8 world Y (SN_Q(1440) + qdy) */
    sn_s32 qvx;             /* SA1 qUnk9C Q24.8 horizontal velocity */
    sn_s32 qvy;             /* SA1 qUnkA0 Q24.8 vertical velocity */
    sn_s32 qgrav;           /* SA1 unkA4 Q24.8 gravity */

    /* Cached read-only SCR2 chassis render state (zero simulation impact) */
    sn_s16 scr2_wx;
    sn_s16 scr2_wy;
    sn_u8  scr2_frame;
    sn_u8  scr2_hflip;
    sn_u8  scr2_visible;
    sn_u8  scr2_active;
} SnBossZ2;

void sn_boss_z2_init(SnBossZ2 *b, const SnActDesc *act);
void sn_boss_z2_step(SnBossZ2 *b, SnPlayerState *p, SnEntityWorld *w, const SnActDesc *act);
void sn_boss_z2_get_scr2_view(const SnBossZ2 *b, SnBossScr2View *out);

#ifdef __cplusplus
}
#endif

#endif /* SN_BOSS_Z2_H */
