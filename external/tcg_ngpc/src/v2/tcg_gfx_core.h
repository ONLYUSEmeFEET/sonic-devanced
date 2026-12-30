/*
 * tcg_gfx_core.h - Lifted EU OAM, affine, Y-sort, IO queue, tilemap queue,
 * decimal format, and trig utility functions (0x02000E6C-0x020014DC).
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 */
#ifndef TCG_V2_GFX_CORE_H
#define TCG_V2_GFX_CORE_H

#include "tcg_core.h"

/* Callback used by IoRegApplyPairs / IoQueueFlush */
typedef void (*TcgIoWriteFn)(void *ctx, u16 reg_off, u16 value);

/* Callback used by TilemapQueueFlush for 2048-byte full-screenblock clear */
typedef void (*TcgVramFillScreenblockFn)(void *ctx, u16 *dst, u32 fill_word);

/* @va 0x02000E6C @status AB_PASS */
void tcg_v2_oam_init(TcgCoreState *core, TcgOamEntry *oam_out);

/* @va 0x02000EBC @status AB_PASS */
void tcg_v2_oam_build_from_draw_lists(TcgCoreState *core, TcgOamEntry *oam_out);

/* @va 0x02000FB0 @status AB_PASS */
void tcg_v2_oam_copy_to_hw(
    const TcgOamEntry *oam_src,
    TcgOamEntry *oam_dst,
    void (*commit_cb)(void *ctx, const TcgOamEntry *oam, u16 count),
    void *ctx
);

/* @va 0x02000FC8 @status AB_PASS */
s8 tcg_v2_affine_alloc(TcgCoreState *core);

/* @va 0x0200100C @status AB_PASS */
void tcg_v2_affine_free(TcgCoreState *core, u8 slot);

/* @va 0x02001044 @status AB_PASS */
void tcg_v2_ysort_reset(TcgCoreState *core, u8 *opt_buckets162);

/* @va 0x02001064 @status AB_PASS */
void tcg_v2_ysort_add(TcgCoreState *core, u8 task_idx, u8 y);

/* @va 0x020010A8 @status AB_PASS */
void tcg_v2_ysort_flush(TcgCoreState *core, u8 *opt_buckets162);

/* @va 0x0200118C @status AB_PASS */
s16 tcg_v2_rng_range(u32 *rng_state, u16 max_val);

/* @va 0x020011AC @status AB_PASS */
u8 tcg_v2_format_decimal_digits(s32 val, u8 *dst, u8 width);

/* @va 0x020011F0 @status AB_PASS */
void tcg_v2_format_decimal_with_base(s32 val, u8 *dst, u8 width, u8 base_char);

/* @va 0x02001224 @status AB_PASS */
void tcg_v2_io_reg_apply_pairs(
    const u16 *pairs,
    u8 count,
    TcgIoWriteFn io_write,
    void *ctx
);

/* @va 0x02001258 @status AB_PASS */
void tcg_v2_io_queue_reset(TcgCoreState *core);

/* @va 0x02001264 @status AB_PASS */
u8 tcg_v2_io_queue_set_single(TcgCoreState *core, u16 reg_off, u16 value);

/* @va 0x02001284 @status AB_PASS */
u8 tcg_v2_io_queue_push(TcgCoreState *core, u16 reg_off, u16 value);

/* @va 0x020012C4 @status AB_PASS */
void tcg_v2_io_queue_flush(
    TcgCoreState *core,
    TcgIoWriteFn io_write,
    void *ctx
);

/* @va 0x02001304 @status AB_PASS */
void tcg_v2_tilemap_blit_rect(
    const u16 *src,
    u16 *dst,
    u8 w,
    u8 h,
    u16 tile_offset
);

/* @va 0x0200134C @status AB_PASS */
void tcg_v2_tilemap_fill_rect(
    u16 *dst,
    u8 w,
    u8 h,
    u16 tile_val
);

/* @va 0x02001390 @status AB_PASS */
void tcg_v2_tilemap_queue_reset(TcgCoreState *core);

/* @va 0x0200139C @status AB_PASS */
u8 tcg_v2_tilemap_queue_push(
    TcgCoreState *core,
    const u16 *src,
    u16 *dst,
    u8 w,
    u8 h,
    u16 tile_val
);

/* @va 0x02001418 @status AB_PASS */
void tcg_v2_tilemap_queue_flush(
    TcgCoreState *core,
    TcgVramFillScreenblockFn fill_sb,
    void *ctx
);

/* @va 0x020014B4 @status AB_PASS */
s16 tcg_v2_cos256(u8 angle);

/* @va 0x020014C8 @status AB_PASS */
s16 tcg_v2_sin256(u8 angle);

#endif /* TCG_V2_GFX_CORE_H */
