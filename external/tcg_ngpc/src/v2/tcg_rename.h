/*
 * tcg_rename.h - Lifted EU Rename Screen (full 15x16 katakana/ASCII/accented
 * Latin charset grid, dakuten/handakuten, preview Chao, and confirm/cancel).
 *
 * Sole ground truth: build/oracle/sa1eu_tcg.gba (EU Sonic Advance TCG).
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 */
#ifndef TCG_V2_RENAME_H
#define TCG_V2_RENAME_H

#include "tcg_core.h"

/* Canonical EU callback VAs for rename screen */
#define TCG_VA_RENAME_MAIN_TICK    0x020078C5UL
#define TCG_VA_RENAME_FADEOUT_TICK 0x0200790DUL
#define TCG_VA_RENAME_CURSOR_INIT  0x02007935UL
#define TCG_VA_RENAME_SCREEN_TASK  0x020079B5UL
#define TCG_VA_RENAME_FADEIN_TASK  0x02007EE9UL
#define TCG_VA_RENAME_HEAD_TASK    0x02007F1DUL
#define TCG_VA_RENAME_BODY_INIT    0x02007F4DUL
#define TCG_VA_RENAME_BODY_TASK    0x02007F75UL
#define TCG_VA_TASK_DESTROY        0x02000D91UL

/* EU preview Chao OAM descriptor VAs */
#define TCG_VA_RENAME_OAM_HEAD_0   0x02018AE8UL
#define TCG_VA_RENAME_OAM_HEAD_1   0x02018AF0UL
#define TCG_VA_RENAME_OAM_BODY_0   0x02018AA0UL
#define TCG_VA_RENAME_OAM_BODY_3   0x02018AC0UL

/* External ROM tilemap assets for RenameScreenInit (0x020076E4) */
typedef struct TcgRenameInitCtx {
    const u8  *bg_lz77_src;     /* EU 0x0201B218 */
    const u16 *box_frame_tiles; /* EU 0x02018F2C (7x6) */
    const u16 *name_bar_tiles;  /* EU 0x02018F80 (10x3) */
    const u16 *btn_del_tiles;   /* EU 0x02018FBC (3x2) */
    const u16 *btn_sp_tiles;    /* EU 0x02018FC8 (3x2) */
    const u16 *btn_ok_tiles;    /* EU 0x02018FD4 (3x2) */
    const u16 *btn_cancel_jp;   /* EU 0x02018FE0 (6x2) */
    const u16 *hints_jp;        /* EU 0x02019010 (9x4) */
    const u16 *btn_cancel_en;   /* EU 0x02018FF8 (6x2) */
    const u16 *hints_en;        /* EU 0x02019058 (9x4) */
    u16       *tilemap_buf;     /* EU 0x0203F800 (1024 u16) */
    u32       *task_fn_vas;     /* Optional 72-entry VA mirror */
    u32       *task_oam_vas;    /* Optional 72-entry OAM VA mirror */
} TcgRenameInitCtx;

/* Shared EU rename tables (Q16 full retail charset) */
extern const u8 tcg_eu_rename_grid[240];
extern const u8 tcg_eu_dakuten_table[24];

/* Portable GBA LZ77 (0x10) decompressor matching BIOS SWI 0x11 */
void tcg_v2_lz77_uncomp_wram(const u8 *src, u8 *dst);

/* @va 0x020076E4 @status AB_PASS */
void tcg_v2_rename_screen_init(
    TcgCoreState *core,
    const TcgRenameInitCtx *ctx
);

/* EU internal helper 0x020078C4: RenameMainTick */
void tcg_v2_rename_main_tick(
    TcgCoreState *core,
    u16 *tilemap_buf,
    u16 *bg3_vram_dst,
    TcgOamEntry *oam_shadow,
    TcgOamEntry *oam_hw_dst
);

/* EU internal helper 0x0200790C: RenameFadeOutTick */
void tcg_v2_rename_fade_out_tick(TcgCoreState *core);

/* @va 0x02007934 @status AB_PASS */
void tcg_v2_rename_cursor_init_task(
    TcgCoreState *core,
    TcgTask *task,
    u32 *task_fn_vas
);

/* @va 0x020079B4 @status AB_PASS */
void tcg_v2_rename_screen_task(
    TcgCoreState *core,
    TcgTask *task,
    u16 *tilemap_buf
);

/* @va 0x02007BE8 @status AB_PASS */
void tcg_v2_rename_highlight_cell(
    const TcgTask *task,
    u8 active,
    u16 *tilemap_buf
);

/* @va 0x02007C98 @status AB_PASS */
void tcg_v2_rename_insert_char(
    TcgCoreState *core,
    TcgTask *task,
    u8 ch
);

/* @va 0x02007D30 @status AB_PASS */
void tcg_v2_rename_apply_dakuten(
    TcgCoreState *core,
    TcgTask *task,
    u8 mark,
    u8 back_off,
    u8 advance
);

/* @va 0x02007E00 @status AB_PASS */
void tcg_v2_rename_delete_char(
    TcgCoreState *core,
    TcgTask *task
);

/* @va 0x02007E54 @status AB_PASS */
void tcg_v2_rename_cancel(
    TcgCoreState *core,
    TcgTask *task
);

/* @va 0x02007E78 @status AB_PASS */
void tcg_v2_rename_confirm(
    TcgCoreState *core,
    TcgTask *task
);

/* @va 0x02007EE8 @status AB_PASS */
void tcg_v2_rename_fade_in_task(
    TcgCoreState *core,
    TcgTask *task
);

/* @va 0x02007F1C @status AB_PASS */
void tcg_v2_rename_preview_head_task(
    TcgCoreState *core,
    TcgTask *task,
    u32 *task_fn_vas,
    u32 *task_oam_vas
);

/* EU internal helper 0x02007F4C: RenamePreviewBodyInitTask */
void tcg_v2_rename_preview_body_init_task(
    TcgCoreState *core,
    TcgTask *task,
    u32 *task_fn_vas,
    u32 *task_oam_vas
);

/* @va 0x02007F74 @status AB_PASS */
void tcg_v2_rename_preview_body_task(
    TcgCoreState *core,
    TcgTask *task,
    u32 *task_fn_vas,
    u32 *task_oam_vas
);

#endif /* TCG_V2_RENAME_H */
