/*
 * tcg_weeds.h - Lifted EU garden weed spawner, grow-in animation, and
 * idle/pull task routines (0x02003050, 0x02003150, 0x02003230).
 *
 * Sole ground truth: build/oracle/sa1eu_tcg.gba (EU Sonic Advance TCG).
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 */
#ifndef TCG_V2_WEEDS_H
#define TCG_V2_WEEDS_H

#include "tcg_core.h"

#define TCG_WEED_MAX_SLOTS      16u
#define TCG_WEED_SAV_BASE_OFF   0x37u
#define TCG_WEED_TILE_ID        0x0109u
#define TCG_WEED_SPARKLE_TILE   0x018Eu

/* Returns 1 if garden BG tile (row 0..19, col 0..21) is walkable grass (9 or 13). */
u8 tcg_v2_garden_tile_is_grass(u16 row, u16 col);

/* @va 0x02003050 @status AB_PASS */
void tcg_v2_weed_spawner_task(TcgCoreState *core, TcgTask *task);
TcgTask *tcg_v2_weed_spawner_task_ex(TcgCoreState *core, TcgTask *task);

/* @va 0x02003150 @status AB_PASS */
void tcg_v2_weed_grow_task(TcgCoreState *core, TcgTask *task);
u8 tcg_v2_weed_grow_task_ex(
    TcgCoreState *core,
    TcgTask *task,
    TcgOamEntry *oam_shadow,
    u16 *opt_affine_src3
);

/* EU internal helper 0x020031E8: initializes restored weed task from save slot */
void tcg_v2_weed_restore_task(TcgCoreState *core, TcgTask *task);

/* @va 0x02003230 @status AB_PASS */
void tcg_v2_weed_task(TcgCoreState *core, TcgTask *task);
TcgTask *tcg_v2_weed_task_ex(TcgCoreState *core, TcgTask *task);

/* EU internal helper 0x02003308: weed pull sparkle animation task */
void tcg_v2_weed_sparkle_task(TcgCoreState *core, TcgTask *task);

#endif /* TCG_V2_WEEDS_H */
