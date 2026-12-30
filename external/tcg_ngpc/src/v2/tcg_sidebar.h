/*
 * tcg_sidebar.h - Lifted EU Garden Sidebar (ring counter, click-on-name
 * rename trigger, Chao type display, and 7 animated stat bars).
 *
 * Sole ground truth: build/oracle/sa1eu_tcg.gba (EU Sonic Advance TCG).
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 */
#ifndef TCG_V2_SIDEBAR_H
#define TCG_V2_SIDEBAR_H

#include "tcg_core.h"

/* Single sidebar stat bar animator (EU 0x030009E8 + idx*8, 8 bytes) */
typedef struct TcgSidebarStat {
    u16 level;           /* +0x00: displayed level (stats 2..6) */
    u8  blink_timer;     /* +0x02: level-up flash countdown */
    u8  displayed_val;   /* +0x03: animated value (0..200 mood/belly, 0..99 exp) */
    u8  dirty;           /* +0x04: bar redraw requested */
    u8  drawn_segments;  /* +0x05: last drawn bar segment count (0xFF = none) */
    u8  pad[2];          /* +0x06..+0x07 */
} TcgSidebarStat;

/* Compact sidebar state mirroring EU 0x030009C8..0x03000A2A (96 bytes) */
typedef struct TcgSidebarState {
    u16 name_tiles[7];       /* EU 0x030009C8 */
    u16 type_tiles[7];       /* EU 0x030009D8 */
    TcgSidebarStat stats[7]; /* EU 0x030009E8..0x03000A1F */
    u16 ring_tiles[5];       /* EU 0x03000A20 */
} TcgSidebarState;

/* VRAM/ROM tilemap targets for sidebar tilemap queue pushes */
typedef struct TcgSidebarGfxCtx {
    const u16 *ring_anim_tiles;  /* EU 0x020186FA (6 frames x 4 u16) */
    const u16 *stat_bar_tiles;   /* EU 0x02018660 (11 levels x 7 u16) */
    const u16 *name_buf_ptr;     /* EU 0x030009C8 (for TilemapQueuePush src) */
    const u16 *type_buf_ptr;     /* EU 0x030009D8 */
    const u16 *ring_buf_ptr;     /* EU 0x03000A20 */
    const u16 *stat_level_ptrs[7]; /* EU 0x030009E8 + i*8 */
    u16       *bg3_vram_base;    /* EU 0x0600F000 */
    s16        hand_x;           /* *(0x0300099C) + 0x0A */
    s16        hand_y;           /* *(0x0300099C) + 0x0E */
} TcgSidebarGfxCtx;

/* @va 0x02002554 @status AB_PASS */
void tcg_v2_garden_sidebar_task(
    TcgCoreState *core,
    TcgTask *task,
    TcgSidebarState *sb,
    const TcgSidebarGfxCtx *gfx
);

/* @va 0x02002990 @status AB_PASS */
u8 tcg_v2_sidebar_update_stat_bar(
    TcgCoreState *core,
    TcgSidebarState *sb,
    u8 stat_idx,
    const TcgSidebarGfxCtx *gfx
);

#endif /* TCG_V2_SIDEBAR_H */
