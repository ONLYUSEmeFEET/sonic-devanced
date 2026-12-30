/*
 * tcg_main.h - Lifted EU Boot/IRQ, Main Loop, Garden Tick, Fade, Reset,
 * and Hatch Init functions (0x02000104-0x02000258, 0x02001528-0x02001D74).
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 */
#ifndef TCG_V2_MAIN_H
#define TCG_V2_MAIN_H

#include "tcg_core.h"

/* @va 0x02000104 @status PORT_LIFT */
void tcg_v2_agb_main_step(TcgCoreState *core);
void tcg_v2_agb_main(TcgCoreState *core);

/* @va 0x02000138 @status AB_PASS */
void tcg_v2_game_init(TcgCoreState *core);

/* @va 0x020001DC @status AB_PASS */
void tcg_v2_init_interrupts(TcgCoreState *core);

/* @va 0x02000240 @status AB_PASS */
void tcg_v2_set_vblank_callback(TcgCoreState *core, u32 cb_va);

/* @va 0x02000258 @status AB_PASS */
void tcg_v2_intr_dummy(void);

/* @va 0x02001528 @status AB_PASS */
void tcg_v2_audio_and_vblank_init(TcgCoreState *core);

/* Default VBlank callback (EU internal helper 0x0200153C) */
void tcg_v2_default_vblank_cb(TcgCoreState *core);

/* Optional full EU context for GardenInit (0x02001550) */
typedef struct TcgGardenInitCtx {
    const u8  *sidebar_lz77_src;  /* EU 0x0201C520 */
    const u16 *garden_bg_tiles;   /* EU 0x02019ACC (22x20 u16) */
    u16       *tilemap_buf;       /* EU 0x0203F800 */
    u16       *vram_bg_base;      /* EU 0x0600E000 (4 screenblocks) */
    u32       *task_fn_vas;       /* Optional 72-entry VA mirror */
    u8        *out_chao_task_idx; /* Mirrors *(0x030009A0) task index */
    u8        *out_hand_task_idx; /* Mirrors *(0x0300099C) task index */
    void (*lz77_uncomp)(const u8 *src, u8 *dst);
} TcgGardenInitCtx;

/* @va 0x02001550 @status AB_PASS */
void tcg_v2_garden_init(TcgCoreState *core);
void tcg_v2_garden_init_ex(
    TcgCoreState *core,
    TcgOamEntry *oam_shadow,
    const TcgGardenInitCtx *ctx
);

/* @va 0x020017D0 @status AB_PASS */
void tcg_v2_garden_resume_from_rename(TcgCoreState *core);
void tcg_v2_garden_resume_from_rename_ex(
    TcgCoreState *core,
    u16 *opt_name_tiles7,
    u16 *opt_bg_name_dst
);

/* EU internal helper 0x02001870: GardenResumeFromMinigame */
void tcg_v2_garden_resume_from_minigame(TcgCoreState *core);

/* @va 0x020018D8 @status AB_PASS */
void tcg_v2_garden_load_vram(TcgCoreState *core);

/* @va 0x020019E0 @status AB_PASS */
void tcg_v2_garden_frame_tick(TcgCoreState *core);
void tcg_v2_garden_frame_tick_ex(
    TcgCoreState *core,
    TcgOamEntry *oam_shadow,
    TcgOamEntry *oam_hw_dst,
    u8 *opt_buckets162
);

/* @va 0x02001A78 @status AB_PASS */
void tcg_v2_start_fade_out_black(TcgCoreState *core);

/* @va 0x02001A94 @status AB_PASS */
void tcg_v2_fade_out_and_reset(TcgCoreState *core);

/* @va 0x02001B08 @status AB_PASS */
void tcg_v2_start_fade_out_white(TcgCoreState *core);

/* @va 0x02001B24 @status AB_PASS */
void tcg_v2_fade_out_white(TcgCoreState *core);

/* @va 0x02001B70 @status AB_PASS */
void tcg_v2_init_new_chao_from_egg(TcgCoreState *core);

/* @va 0x02001D10 @status AB_PASS */
u32 tcg_v2_roll_garden_weed_timer(u32 *rng_state);

/* Fade-in from black task (EU internal helper 0x02001D2C) */
void tcg_v2_fade_in_black_task(TcgCoreState *core, TcgTask *task);

/* @va 0x02001D74 @status AB_PASS */
void tcg_v2_fade_in_white_task(TcgCoreState *core, TcgTask *task);

#endif /* TCG_V2_MAIN_H */
