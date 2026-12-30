/*
 * tcg_menu.h - Lifted EU Garden START/Pause menu, text stream renderer,
 * message boxes, speech bubbles, and TCG_NGPC_MENU_EXT OPTION menu.
 *
 * Sole ground truth: build/oracle/sa1eu_tcg.gba (EU Sonic Advance TCG).
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 * Zero C string literals: all UI labels use extracted EU glyph index arrays.
 */
#ifndef TCG_V2_MENU_H
#define TCG_V2_MENU_H

#include "tcg_core.h"

/* EU task/main callback VAs referenced by menu transitions */
#define TCG_VA_PAUSE_IDLE         0x02001DBDUL
#define TCG_VA_PAUSE_ACTIVE       0x02001E25UL
#define TCG_VA_PAUSE_SAVE_WAIT    0x02001F95UL
#define TCG_VA_START_FADE_BLACK   0x02001A79UL
#define TCG_VA_START_FADE_WHITE   0x02001B09UL
#define TCG_VA_RENAME_SCREEN_INIT 0x020076E5UL

/* Retail tilemap addresses and palette/tile constants */
#define TCG_TEXT_BASE_TILE        0x02AFu
#define TCG_PAUSE_BG_TILE_OFF     0x316Bu
#define TCG_PAUSE_HL_TILE_OFF     0x416Bu
#define TCG_PAUSE_CURSOR_TILE_OFF 0x31E5u

/*
 * Message lookup callback used by MsgBoxDrawSystem / Frame / Speech.
 * table_kind: 0 = 5-entry system table (0x0201F6A0/0x020221E4),
 *             1 = 114-entry garden table (0x02021AE8/0x02025E78).
 * Returns pointer to {width, height, glyph_stream...} or 0 if unavailable.
 */
typedef const u8 *(*TcgMsgLookupFn)(
    void *ctx,
    u8 table_kind,
    u8 table_idx,
    u8 language
);

/*
 * External asset/VRAM context for menu tilemap queue submissions.
 * When pointers are NULL in standalone mode, internal EU-extracted defaults
 * are used without touching GBA VRAM addresses.
 */
typedef struct TcgMenuGfxCtx {
    const u16 *pause_bg_jp;    /* EU 0x0201872A (16x6 u16) */
    const u16 *pause_bg_en;    /* EU 0x020187EA (16x6 u16) */
    const u16 *pause_hl_jp0;   /* EU 0x020188AA (12x2 u16) */
    const u16 *pause_hl_jp1;   /* EU 0x020188DA (12x2 u16) */
    const u16 *pause_hl_en0;   /* EU 0x0201890A (12x2 u16) */
    const u16 *pause_hl_en1;   /* EU 0x0201893A (12x2 u16) */
    const u16 *pause_cursor;   /* EU 0x0201896A (2 frames x 2x2 u16) */
    u16       *bg0_vram_base;  /* EU 0x0600E000 */
    u32       *out_task_fn_va; /* Optional mirror for A/B hook task->fn VA */
} TcgMenuGfxCtx;

/* Signed integer division truncating toward zero (portable C89 BIOS Div) */
s32 tcg_v2_sdiv(s32 num, s32 den);

/* @va 0x02001DBC @status AB_PASS */
void tcg_v2_garden_pause_menu_task(
    TcgCoreState *core,
    TcgTask *task,
    u32 *out_fn_va
);

/* EU internal helper 0x02001E24: active START menu (or NGPC OPTION menu) */
void tcg_v2_garden_pause_menu_active_task(
    TcgCoreState *core,
    TcgTask *task,
    const TcgMenuGfxCtx *gfx
);

/* @va 0x02001F94 @status AB_PASS */
void tcg_v2_garden_pause_save_wait_task(
    TcgCoreState *core,
    TcgTask *task,
    const TcgMenuGfxCtx *gfx
);

/* @va 0x02002004 @status AB_PASS */
void tcg_v2_text_render_glyph_stream(
    const u8 *stream,
    u8 stride_tiles,
    u8 line_count,
    u8 start_row,
    u16 *tilemap_buf
);

/* @va 0x02002090 @status PORT_LIFT */
u8 tcg_v2_msgbox_draw_system(
    u8 msg_id,
    u8 language,
    u8 *out_w,
    u8 *out_h,
    u16 *tilemap_buf,
    TcgMsgLookupFn lookup,
    void *lookup_ctx
);

/* @va 0x020021DC @status PORT_LIFT */
u8 tcg_v2_msgbox_draw_frame(
    u8 msg_id,
    u8 language,
    u8 *out_w,
    u8 *out_h,
    u16 *tilemap_buf,
    TcgMsgLookupFn lookup,
    void *lookup_ctx
);

/* @va 0x0200237C @status AB_PASS */
u8 tcg_v2_msgbox_draw_speech(
    u8 msg_id,
    u8 language,
    s16 chao_x,
    s16 chao_y,
    u8 *out_w,
    u8 *out_h,
    u16 *tilemap_buf,
    TcgMsgLookupFn lookup,
    void *lookup_ctx
);

#ifdef TCG_NGPC_MENU_EXT
/*
 * Logged NGPC divergence (CHARTER Q10/Q15):
 * OPTION menu presents 4 items drawn with retail window border, retail font
 * (0x02019FF4 glyph indices, zero C string literals), and retail 2x2 cursor:
 *   0: CONTINUE    (resumes garden)
 *   1: SHOP        (toggles retail shop panel as L button does)
 *   2: RENAME      (opens lifted rename screen; OPTION = DONE)
 *   3: SAVE & EXIT (runs retail save then resets standalone ROM)
 */
#define TCG_NGPC_MENU_ITEM_CONTINUE  0
#define TCG_NGPC_MENU_ITEM_SHOP      1
#define TCG_NGPC_MENU_ITEM_RENAME    2
#define TCG_NGPC_MENU_ITEM_SAVE_EXIT 3
#define TCG_NGPC_MENU_ITEM_COUNT     4

#define TCG_NGPC_MENU_WIN_W          16u
#define TCG_NGPC_MENU_WIN_H          10u
#define TCG_NGPC_MENU_WIN_TILES      (TCG_NGPC_MENU_WIN_W * TCG_NGPC_MENU_WIN_H)

/* Action result codes returned by tcg_ngpc_menu_ext_step */
#define TCG_NGPC_MENU_ACT_NONE       0u
#define TCG_NGPC_MENU_ACT_CONTINUE   1u
#define TCG_NGPC_MENU_ACT_SHOP       2u
#define TCG_NGPC_MENU_ACT_RENAME     3u
#define TCG_NGPC_MENU_ACT_SAVE_EXIT  4u
#define TCG_NGPC_MENU_ACT_BLOCKED    5u

typedef struct TcgNgpcMenuExtCallbacks {
    void (*on_toggle_shop)(TcgCoreState *core, void *ctx);
    void (*on_open_rename)(TcgCoreState *core, void *ctx);
    void *ctx;
} TcgNgpcMenuExtCallbacks;

/* Render the 16x10 OPTION menu tilemap using retail border, cursor, and EU glyphs */
void tcg_ngpc_menu_ext_render(
    u16 *out_tilemap,
    s16 cursor_idx,
    u32 frame_counter
);

/* Step the active NGPC OPTION menu task and dispatch selected action */
u8 tcg_ngpc_menu_ext_step(
    TcgCoreState *core,
    TcgTask *task,
    u16 *out_tilemap,
    const TcgNgpcMenuExtCallbacks *cbs
);
#endif /* TCG_NGPC_MENU_EXT */

#endif /* TCG_V2_MENU_H */
