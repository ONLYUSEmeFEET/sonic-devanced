/*
 * tcg_mg_rps.h - Lifted EU Rock-Paper-Scissors minigame routines
 * (0x0200A5D0-0x0200BA36).
 *
 * Sole ground truth: build/oracle/sa1eu_tcg.gba (EU Sonic Advance TCG).
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 */
#ifndef TCG_V2_MG_RPS_H
#define TCG_V2_MG_RPS_H

#include "tcg_mg_shared.h"

/* @va 0x0200A5D0 @status AB_PASS */
void tcg_v2_rps_chao_init(TcgMgState *mg, u16 *oam);

/* @va 0x0200A614 @status AB_PASS */
void tcg_v2_rps_chao_update(TcgMgState *mg, u32 *rng_state, u16 *oam);

/* @va 0x0200A78C @status AB_PASS */
void tcg_v2_rps_set_light_palette(s32 row, s32 pal, u8 *vram);

/* @va 0x0200A7CC @status AB_PASS */
void tcg_v2_rps_light_update(TcgRpsLight *light, u8 *vram);

/* @va 0x0200A814 @status AB_PASS */
void tcg_v2_rps_timer_render(const TcgMgState *mg, u8 *vram);

/* @va 0x0200A864 @status AB_PASS */
void tcg_v2_rps_timer_noop(void);

/* @va 0x0200A868 @status AB_PASS */
void tcg_v2_rps_timer_set(TcgMgState *mg, s32 secs, u8 *vram);

/* @va 0x0200A884 @status AB_PASS */
void tcg_v2_rps_timer_add(TcgMgState *mg, s32 delta, u8 *vram);

/* @va 0x0200A8AC @status AB_PASS */
s32 tcg_v2_rps_timer_tick(TcgMgState *mg, u8 *vram);

/* @va 0x0200A8EC @status AB_PASS */
void tcg_v2_rps_wave_spawn(
    TcgMgState *mg,
    u32 *rng_state,
    u16 *oam,
    u8 *vram
);

/* @va 0x0200A9B4 @status AB_PASS */
void tcg_v2_rps_waves_init(
    TcgMgState *mg,
    u32 *rng_state,
    u16 *oam,
    u8 *vram
);

/* @va 0x0200A9D8 @status AB_PASS */
void tcg_v2_rps_enemies_update(
    TcgMgState *mg,
    u32 *rng_state,
    u16 *oam,
    u8 *vram
);

/* @va 0x0200AC40 @status AB_PASS */
void tcg_v2_rps_lives_render(const TcgMgState *mg, u8 *vram);

/* @va 0x0200AC70 @status AB_PASS */
void tcg_v2_rps_lives_tick(TcgMgState *mg, u8 *vram);

/* @va 0x0200ACD4 @status AB_PASS */
void tcg_v2_rps_player_cards_init(
    TcgMgState *mg,
    u32 *rng_state,
    u16 *oam,
    u8 *vram
);

/* @va 0x0200ADB8 @status AB_PASS */
void tcg_v2_rps_player_cards_update(
    TcgMgState *mg,
    u32 *rng_state,
    u16 *oam
);

/* @va 0x0200B4A0 @status AB_PASS */
void tcg_v2_rps_cursor_init(TcgMgState *mg, u16 *oam);

/* @va 0x0200B4D8 @status AB_PASS */
void tcg_v2_rps_cursor_update(
    TcgMgState *mg,
    const TcgInputState *in,
    u16 *oam
);

/* @va 0x0200B58C @status AB_PASS */
void tcg_v2_rps_reset_state(TcgMgState *mg);

/* @va 0x0200B5A4 @status AB_PASS */
void tcg_v2_rps_exit_to_garden(TcgMgState *mg, TcgCoreState *core);

/* @va 0x0200B5C0 @status AB_PASS */
void tcg_v2_rps_init(TcgMgState *mg);

/* RPS minigame per-frame main callback (EU entry 0x0200B5CC) */
void tcg_v2_rps_main(
    TcgMgState *mg,
    TcgCoreState *core,
    const TcgMgHw *hw
);

#endif /* TCG_V2_MG_RPS_H */
