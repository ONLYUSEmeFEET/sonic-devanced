/*
 * tcg_garden_variant.h - Sealed Garden Variant boundary contract (SA1 vs future SA2).
 *
 * Isolates game-specific Chao Garden rules (SA1 entities, shop catalog, fruit/toy/weed
 * caps, rename screen, and lifecycle tasks) from the reusable game-agnostic NGPC shell
 * (CRT0, flash 0x858 container, 60 Hz pacer, GBA-position input, camera, Z80 audio
 * driver, and 2-slot TcgMinigameModule registry).
 *
 * All existing src/v2/tcg_*.c file paths stay unchanged so EU Oracle2 parity and
 * git history remain intact; a future Sonic Advance 2 Chao Garden plugs in a sibling
 * tcg_ngpc_garden_sa2.c implementing this exact TcgGardenVariant interface.
 *
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror) and NgpCraft safe.
 */
#ifndef TCG_GARDEN_VARIANT_H
#define TCG_GARDEN_VARIANT_H

#include "../src/v2/tcg_core.h"
#include "../src/v2/ngpc/tcg_ngpc_world.h"
#include "../src/v2/ngpc/tcg_ngpc_input.h"
#include "../src/v2/ngpc/tcg_ngpc_k2ge.h"

#define TCG_GARDEN_VARIANT_SA1 1u
#define TCG_GARDEN_VARIANT_SA2 2u

/* Verbatim shared save sector contract (0x858 bytes, compatible across SA1/SA2 bridge) */
#define TCG_GARDEN_SAVE_SECTOR_BYTES 0x0858u

typedef void (*TcgVariantWorldInitFn)(
    TcgNgpcWorld *w,
    TcgCoreState *core,
    TcgNgpcInputCtx *in_ctx,
    TcgNgpcK2geState *k2ge
);
typedef void (*TcgVariantSyncScreenFn)(TcgNgpcWorld *w, TcgCoreState *core);
typedef void (*TcgVariantCameraFocusFn)(
    const TcgNgpcWorld *w,
    const TcgCoreState *core,
    s16 *out_x,
    s16 *out_y,
    u8 *out_mode
);
typedef u8 (*TcgVariantQueryWorldFn)(const TcgNgpcWorld *w);
typedef u8 (*TcgVariantQueryPeekFn)(const TcgNgpcWorld *w, const TcgCoreState *core);

/* Static ROM descriptor for the active Chao Garden ruleset variant */
typedef struct TcgGardenVariant {
    u8                      variant_id;
    u8                      max_fruits;
    u8                      max_toys;
    u8                      max_weeds;
    u16                     save_sector_bytes;
    u16                     pad0;
    TcgVariantWorldInitFn   init_world;
    TcgVariantSyncScreenFn  sync_screen;
    TcgVariantCameraFocusFn get_camera_focus;
    TcgVariantQueryWorldFn  opt_is_open;
    TcgVariantQueryWorldFn  opt_cursor;
    TcgVariantQueryWorldFn  stats_is_open;
    TcgVariantQueryPeekFn   minigame_peek;
} TcgGardenVariant;

/* Return the active compiled-in Garden Variant descriptor (default: SA1) */
const TcgGardenVariant *tcg_garden_variant_active(void);

#endif /* TCG_GARDEN_VARIANT_H */
