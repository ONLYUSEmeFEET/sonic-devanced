/*
 * tcg_mg_matching.h - Lifted EU Matching minigame routines (0x02008C14-0x0200A5B2).
 *
 * Sole ground truth: build/oracle/sa1eu_tcg.gba (EU Sonic Advance TCG).
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 */
#ifndef TCG_V2_MG_MATCHING_H
#define TCG_V2_MG_MATCHING_H

#include "tcg_mg_shared.h"

/* @va 0x02008C14 @status AB_PASS */
void tcg_v2_match_card_set_flip(s32 card_id, s32 frame, u16 *oam);

/* @va 0x02008D0C @status AB_PASS */
void tcg_v2_match_card_set_pos(s32 card_id, s32 x, s32 y, u16 *oam);

/* @va 0x02008D30 @status AB_PASS */
void tcg_v2_match_board_deal(TcgMgState *mg, u32 *rng_state, u16 *oam);

/* @va 0x02008EA4 @status AB_PASS */
void tcg_v2_match_cursor_update(TcgMgState *mg, u16 *oam);

/* @va 0x02008EFC @status AB_PASS */
void tcg_v2_match_cursor_init(TcgMgState *mg, u16 *oam);

/* @va 0x02008F64 @status AB_PASS */
void tcg_v2_match_draw_heart(s32 idx, s32 broken, u8 *vram);

/* @va 0x02008FA8 @status AB_PASS */
void tcg_v2_match_chao_pick_steps(TcgMgState *mg, u32 *rng_state, u16 *oam);

/* @va 0x0200903C @status AB_PASS */
void tcg_v2_match_chao_init(TcgMgState *mg, u32 *rng_state, u16 *oam);

/* @va 0x02009134 @status AB_PASS */
void tcg_v2_match_chao_turn(TcgMgState *mg, u32 *rng_state, u16 *oam);

/* @va 0x02009194 @status AB_PASS */
void tcg_v2_match_reset_state(TcgMgState *mg);

/* @va 0x020091AC @status AB_PASS */
void tcg_v2_match_exit_to_garden(TcgMgState *mg, TcgCoreState *core);

/* @va 0x020091C8 @status AB_PASS */
void tcg_v2_match_init(TcgMgState *mg);

/*
 * Matching minigame per-frame main callback (EU entry 0x020091D4,
 * incorporating long-branch tail labels @va 0x0200A58C and @va 0x0200A5B2).
 */
void tcg_v2_match_main(
    TcgMgState *mg,
    TcgCoreState *core,
    const TcgMgHw *hw
);

#endif /* TCG_V2_MG_MATCHING_H */
