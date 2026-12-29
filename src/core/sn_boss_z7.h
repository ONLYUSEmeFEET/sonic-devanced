#ifndef SN_BOSS_Z7_H
#define SN_BOSS_Z7_H

#include "sn_types.h"
#include "sn_act.h"
#include "sn_player.h"
#include "sn_entities.h"
#include "sn_terrain.h"
#include "sn_boss_scr2.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Zone 7 Act 1 (X-Zone) boss gauntlet:
 *   1 = Boss X1 Egg Wrecker   (864, 624), 4 hits
 *   2 = Boss X2 Egg Drillster (1632, 688), 4 hits (skipped if p->boss_index != 0)
 *   3 = Boss X3 Egg X         (2504, 280), 8 hits
 */
#define SN_BZ7_NONE   0u
#define SN_BZ7_X1     1u
#define SN_BZ7_X2     2u
#define SN_BZ7_X3     3u

#define SN_BZ7_INIT   0u
#define SN_BZ7_INTRO  1u
#define SN_BZ7_COMBAT 2u
#define SN_BZ7_DEFEAT 3u

/* Shared fixed-RAM per-boss slot pools (X1, X2, X3 never run simultaneously).
 * Keeps sizeof(SnBossZ7) compact (~136 B) without using C unions. */
#define SN_BZ7_QSLOTS 10u
#define SN_BZ7_SSLOTS 18u
#define SN_BZ7_BSLOTS 24u

typedef struct SnBossZ7 {
    sn_u8  active_boss;  /* SN_BZ7_NONE / X1 / X2 / X3 */
    sn_u8  x1_done;
    sn_u8  x2_done;
    sn_u8  x3_done;
    sn_u8  state;        /* SN_BZ7_INIT / INTRO / COMBAT / DEFEAT */
    sn_u8  sub;          /* SA1 unk8D (X1/X2) / unk99 (X3) */
    sn_u8  hits;         /* SA1 unk86 (X1/X2) / unk94 (X3) */
    sn_u8  invuln;       /* SA1 unk87 (X1/X2) / unk95 (X3) */
    sn_u8  combat_ready; /* SA1 unk8C (X1/X2) / unk98 (X3) */
    sn_u8  hflip;        /* SA1 s.frameFlags & 0x400 */
    sn_u8  egg_var;      /* SA1 s2.variant */
    sn_u8  egg_anim_t;
    sn_u8  egg_anim_over;
    sn_u8  anim_tick;
    sn_u8  pan_defer;    /* 1 = activate SA1 Task_PreBossCameraPan on next frame (0x2000 > 0xF00) */
    sn_s16 pan_min_y;
    sn_s16 pan_max_y;
    sn_u16 timer;        /* SA1 unk84 (X1/X2) / unk92 (X3) */
    sn_s16 cur_x;        /* SA1 unk80 (X1/X2) / unk8C (X3) */
    sn_s16 cur_y;        /* SA1 unk82 (X1/X2) / unk8E (X3) */
    sn_s32 qx;           /* SA1 unk6C (X1/X2) / qUnk74 (X3) */
    sn_s32 qy;           /* SA1 unk70 (X1/X2) / qUnk78 (X3) */
    sn_s32 qvx;          /* SA1 unk74 (X1/X2) / qUnk7C (X3) */
    sn_s32 qvy;          /* SA1 unk78 (X1/X2) / qUnk80 (X3) */

    sn_s32 qslot[SN_BZ7_QSLOTS];
    sn_s16 sslot[SN_BZ7_SSLOTS];
    sn_u8  bslot[SN_BZ7_BSLOTS];
} SnBossZ7;

void sn_boss_z7_init(SnBossZ7 *b, const SnActDesc *act);
void sn_boss_z7_on_respawn(SnBossZ7 *b, const SnActDesc *act);
void sn_boss_z7_step(SnBossZ7 *b, SnPlayerState *p, SnEntityWorld *w,
                     const SnActDesc *act, SnTerrainCtx *tctx);
void sn_boss_z7_get_scr2_view(const SnBossZ7 *b, SnBossScr2View *out);

#ifdef __cplusplus
}
#endif

#endif /* SN_BOSS_Z7_H */
