/*
 * tcg_minigame_api.h - Static 2-slot minigame plugin interface for standalone
 * Tiny Chao Garden NGPC builds.
 *
 * Allows future Chao Gardens (e.g. SA2 or other host games) to swap either
 * minigame slot with a 1-line table change in tcg_ngpc_minigames.c without
 * editing world dispatch, camera framing, or Garden entrance icon rendering.
 *
 * RAM discipline:
 *   - All minigame plugins share one scratchpad RAM arena inside g_tcg_mg.u
 *     (<= TCG_MG_ARENA_BYTES bytes) so total BSS stays strictly <= 8 KiB.
 *   - Scrubbed to zero automatically on every slot entry via
 *     tcg_minigame_scrub_arena().
 *
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror) and NgpCraft safe.
 */
#ifndef TCG_MINIGAME_API_H
#define TCG_MINIGAME_API_H

#include "../src/v2/tcg_core.h"
#include "../src/v2/tcg_mg_shared.h"

#define TCG_MINIGAME_SLOT_COUNT      2u
#define TCG_MINIGAME_ICON_TILE_COLS  3u
#define TCG_MINIGAME_ICON_TILE_ROWS  2u
#define TCG_MINIGAME_ICON_TILE_COUNT 6u

typedef void (*TcgMgInitFn)(TcgMgState *arena);
typedef void (*TcgMgTickFn)(TcgMgState *arena, TcgCoreState *core, const TcgMgHw *hw);
typedef void (*TcgMgMirrorFn)(const TcgMgState *arena, TcgCoreState *core);
typedef void (*TcgMgFocusFn)(const TcgMgState *arena, s16 *out_x, s16 *out_y);
typedef s16  (*TcgMgCamMaxXFn)(void);
typedef u8   (*TcgMgPeekFn)(const TcgMgState *arena, const TcgCoreState *core);

/* Static ROM descriptor for one swappable minigame slot */
typedef struct TcgMinigameModule {
    u8             slot_id;            /* 0 = right console (default Matching), 1 = left (default RPS) */
    u8             cam_mode;           /* TCG_CAM_MODE_* identifier */
    u8             k2ge_renderer_id;   /* 0 = Matching K2GE renderer, 1 = RPS K2GE renderer */
    u8             pad0;
    u16            state_bytes;        /* Bytes inside g_tcg_mg.u to scrub on entry */
    u16            pad1;
    u32            main_cb_va;         /* Canonical EU main callback VA for transition dispatch */
    const u16     *icon_tiles;         /* 24x16 (3x2 tile = 48 u16 words) Garden entrance NGPC sprite */
    const u16     *icon_pal;           /* 4-color K2GE RGB444 palette (per-minigame shell color) */
    TcgMgInitFn    init;
    TcgMgTickFn    tick;
    TcgMgMirrorFn  sync_garden_mirror;
    TcgMgFocusFn   get_camera_focus;
    TcgMgCamMaxXFn get_cam_max_x;
    TcgMgPeekFn    get_peek_flag;
} TcgMinigameModule;

/* Query the static 2-slot minigame registry */
const TcgMinigameModule *tcg_minigame_get(u8 slot_id);
const TcgMinigameModule *tcg_minigame_find_by_va(u32 main_cb_va);
const TcgMinigameModule *tcg_minigame_find_by_cam_mode(u8 cam_mode);

/* Zero-scrub shared scratchpad arena before initializing a minigame slot */
void tcg_minigame_scrub_arena(TcgMgState *arena, u16 state_bytes);

#endif /* TCG_MINIGAME_API_H */
