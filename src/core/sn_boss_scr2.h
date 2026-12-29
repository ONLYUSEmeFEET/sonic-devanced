#ifndef SN_BOSS_SCR2_H
#define SN_BOSS_SCR2_H

#include "sn_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Shared read-only SCR2 Boss Chassis visual query contract.
 *
 * Portable across both TLCS-900/H (NgpCraft C89) and PC host/trace (GCC C11)
 * with zero hardware register or asset header dependencies.
 */
typedef enum SnBossScr2Id {
    SN_BOSS_SCR2_Z1    = 0,
    SN_BOSS_SCR2_Z3    = 1,
    SN_BOSS_SCR2_Z4    = 2,
    SN_BOSS_SCR2_Z6    = 3,
    SN_BOSS_SCR2_Z7_X1 = 4,
    SN_BOSS_SCR2_Z7_X2 = 5,
    SN_BOSS_SCR2_Z7_X3 = 6,
    SN_BOSS_SCR2_Z2    = 7,
    SN_BOSS_SCR2_COUNT = 8,
    SN_BOSS_SCR2_NONE  = 0xFF
} SnBossScr2Id;

typedef struct SnBossScr2View {
    sn_s16 wx;       /* Boss world pixel X anchor (matches retail SA1 posX) */
    sn_s16 wy;       /* Boss world pixel Y anchor (matches retail SA1 posY) */
    sn_u8  boss_id;  /* SnBossScr2Id (or SN_BOSS_SCR2_NONE when inactive) */
    sn_u8  frame;    /* Chassis animation frame index (0 .. frame_count - 1) */
    sn_u8  hflip;    /* 0 = normal, 1 = horizontally flipped around wx */
    sn_u8  vflip;    /* 0 = normal, 1 = vertically flipped around wy */
    sn_u8  visible;  /* 1 = draw chassis, 0 = park offscreen (hurt flash / hidden) */
    sn_u8  active;   /* 1 = boss owns SCR2 plane, 0 = restore zone parallax */
} SnBossScr2View;

#ifdef __cplusplus
}
#endif

#endif /* SN_BOSS_SCR2_H */
