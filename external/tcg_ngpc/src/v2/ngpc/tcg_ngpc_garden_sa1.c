/*
 * tcg_ngpc_garden_sa1.c - Sonic Advance 1 Tiny Chao Garden variant binding.
 *
 * Seals all SA1-specific garden entities (Chao lifecycle, 7-fruit + rare-egg +
 * 3-toy Shop, 16 weeds, EU Rename screen, and SA1 task pool) behind the
 * TcgGardenVariant seam so future SA2 Chao Gardens can drop in a sibling
 * tcg_ngpc_garden_sa2.c without changing the NGPC shell or minigame plugins.
 *
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror) and NgpCraft safe.
 * Zero C string literals.
 */
#include "../../../include/tcg_garden_variant.h"

static const TcgGardenVariant k_tcg_garden_variant_sa1 = {
    TCG_GARDEN_VARIANT_SA1,
    8u,                              /* max ground fruits (TCG_SAV_OFF_FRUITS[8]) */
    3u,                              /* max garden toys (Trumpet, Duck, TV) */
    16u,                             /* max garden weeds */
    TCG_GARDEN_SAVE_SECTOR_BYTES,    /* 0x0858 verbatim save container */
    0u,
    tcg_ngpc_world_init,
    tcg_ngpc_world_sync_screen,
    tcg_ngpc_world_get_camera_focus,
    tcg_ngpc_world_opt_is_open,
    tcg_ngpc_world_opt_cursor,
    tcg_ngpc_world_stats_is_open,
    tcg_ngpc_world_match_peek
};

const TcgGardenVariant *tcg_garden_variant_active(void) {
    return &k_tcg_garden_variant_sa1;
}
