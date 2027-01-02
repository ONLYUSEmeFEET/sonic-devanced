/*
 * tcg_host.h - Host configuration hook (Q8/Q19) and platform abstraction ops.
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 */
#ifndef TCG_V2_HOST_H
#define TCG_V2_HOST_H

#include "tcg_core.h"

/* Mirrors EU TinyChaoGardenConfig at 0x02000008 (+0 score, +4 lang, +8 seed). */
typedef struct TcgHostConfig {
    u32 score;
    u32 lang;
    u32 seed;
} TcgHostConfig;

/* Platform callbacks (flash, input, video, audio, soft-reset). */
typedef struct TcgPlatformOps {
    void *user_ctx;
    u16  (*read_keyinput)(void *ctx);
    u32  (*read_rtc_seed)(void *ctx);
    void (*vblank_wait)(void *ctx);
    void (*soft_reset)(void *ctx, u8 flags);

    /* GBA 64 KiB flash ops (used in retail A/B mode) */
    void (*gba_flash_read)(void *ctx, u16 sector, u32 offset, u8 *dst, u32 size);
    u8   (*gba_flash_write_sector)(void *ctx, u16 sector, const u8 *src, u32 size);

    /* NGPC 2-bank 8 KiB flash ops (used in standalone NGPC journal mode) */
    void (*ngpc_flash_read)(void *ctx, u32 cart_off, u8 *dst, u32 size);
    u8   (*ngpc_flash_write_page)(void *ctx, u32 cart_off, const u8 *page256);
    u8   (*ngpc_flash_erase_bank)(void *ctx, u32 bank_off);

    /* Optional custom journal backend hooks (NULL uses built-in 2-bank journal) */
    u8   (*journal_load)(void *ctx, TcgCoreState *core);
    u8   (*journal_write)(void *ctx, TcgCoreState *core);

    /* Video / IO sink hooks (optional; NULL writes to core->render_out if set) */
    void (*io_write16)(void *ctx, u16 reg_off, u16 value);
    void (*oam_commit)(void *ctx, const TcgOamEntry *oam, u16 count);
    void (*pal_write_obj)(void *ctx, u16 byte_off, const u16 *pal16);
    void (*pal_load_preset)(void *ctx, u16 byte_off, u8 table_id, u8 pal_idx);
} TcgPlatformOps;

/*
 * Q8/Q19 single host config entry point:
 *   Standalone build returns {score = 0, lang = 1 (EN), seed = rtc ^ frame}.
 *   When compiled with -DTCG_DEBUG_SCORE=<N>, returns score = <N> (debug only).
 */
void tcg_host_config(TcgHostConfig *out);

/* Host/oracle override helpers (returns to standalone default when cleared). */
void tcg_host_set_config_override(u32 score, u32 lang, u32 seed);
void tcg_host_clear_config_override(void);
void tcg_host_set_rtc_seed(u32 rtc_seed);

/* Platform ops registration (defaults to safe host no-op stubs). */
void tcg_host_reset_ops(void);
void tcg_host_set_ops(const TcgPlatformOps *ops);
const TcgPlatformOps *tcg_host_get_ops(void);

#endif /* TCG_V2_HOST_H */
