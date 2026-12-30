/*
 * tcg_ngpc_world.h - Full lifted EU Tiny Chao Garden gameplay wiring for
 * standalone 512 KiB NGPC ROM (w2 + w3a + w3b + w4 + w5 + w6a + w6b + w7).
 *
 * Connects Garden, Hand Cursor, Egg/Chao AI, Weeds, Toys, Fruits, Shop,
 * Sidebar, Rename Screen, Matching, RPS, and TCG_NGPC_MENU_EXT OPTION menu
 * with compact BSS (~120 bytes) and zero static TcgRenderList.
 *
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror) and NgpCraft safe.
 */
#ifndef TCG_NGPC_WORLD_H
#define TCG_NGPC_WORLD_H

#include "../tcg_core.h"
#include "../tcg_sidebar.h"
#include "tcg_ngpc_camera.h"
#include "tcg_ngpc_input.h"
#include "tcg_ngpc_k2ge.h"

#define TCG_WORLD_SCR_GARDEN 0u
#define TCG_WORLD_SCR_RENAME 1u
#define TCG_WORLD_SCR_MATCH  2u
#define TCG_WORLD_SCR_RPS    3u

/* Compact standalone world glue state (~124 bytes total BSS) */
typedef struct TcgNgpcWorld {
    TcgSidebarState sidebar;
    u16 affine_scratch3[3];
    u8  hand_task_idx;
    u8  shop_task_idx;
    u8  pause_task_idx;
    u8  rename_task_idx;
    u8  active_screen;
    u8  opt_open;
    u8  opt_cursor;
    u8  stats_open;
    TcgNgpcInputCtx *in_ctx;
    TcgNgpcK2geState *k2ge;
} TcgNgpcWorld;

/* Initialize world glue and bind all hooks onto core (w3a/w3b/w4/w5/w7) */
void tcg_ngpc_world_init(
    TcgNgpcWorld *w,
    TcgCoreState *core,
    TcgNgpcInputCtx *in_ctx,
    TcgNgpcK2geState *k2ge
);

/* Resolve pending main_cb_va screen transitions (Garden/Rename/Matching/RPS) */
void tcg_ngpc_world_sync_screen(TcgNgpcWorld *w, TcgCoreState *core);

/* Derive live active cursor focus (240x160 virtual coords) for camera */
void tcg_ngpc_world_get_camera_focus(
    const TcgNgpcWorld *w,
    const TcgCoreState *core,
    s16 *out_x,
    s16 *out_y,
    u8 *out_mode
);

/* Query active OPTION menu, Stats card, and Matching HUD peek states */
u8   tcg_ngpc_world_opt_is_open(const TcgNgpcWorld *w);
u8   tcg_ngpc_world_opt_cursor(const TcgNgpcWorld *w);
u8   tcg_ngpc_world_stats_is_open(const TcgNgpcWorld *w);
u8   tcg_ngpc_world_match_peek(const TcgNgpcWorld *w, const TcgCoreState *core);

#endif /* TCG_NGPC_WORLD_H */
