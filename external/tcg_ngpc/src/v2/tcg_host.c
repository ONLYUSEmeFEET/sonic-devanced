/*
 * tcg_host.c - Host configuration hook (Q8/Q19) and platform abstraction ops.
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 */
#include "tcg_host.h"

static u8 s_has_cfg_override;
static TcgHostConfig s_cfg_override;
static u32 s_rtc_seed;
static TcgPlatformOps s_ops;
static u8 s_ops_inited;

static u16 default_read_keyinput(void *ctx) {
    (void)ctx;
    return 0x03FFu; /* Active-low GBA REG_KEYINPUT: no buttons pressed */
}

static u32 default_read_rtc_seed(void *ctx) {
    (void)ctx;
    return s_rtc_seed;
}

static void default_vblank_wait(void *ctx) {
    (void)ctx;
}

static void default_soft_reset(void *ctx, u8 flags) {
    (void)ctx;
    (void)flags;
    g_tcg_core.soft_reset_requested = 1u;
}

static void default_gba_flash_read(void *ctx, u16 sector, u32 offset, u8 *dst, u32 size) {
    u32 i;
    (void)ctx;
    (void)sector;
    (void)offset;
    for (i = 0ul; i < size; ++i) {
        dst[i] = 0xFFu;
    }
}

static u8 default_gba_flash_write_sector(void *ctx, u16 sector, const u8 *src, u32 size) {
    (void)ctx;
    (void)sector;
    (void)src;
    (void)size;
    return 0u;
}

static void default_ngpc_flash_read(void *ctx, u32 cart_off, u8 *dst, u32 size) {
    u32 i;
    (void)ctx;
    (void)cart_off;
    for (i = 0ul; i < size; ++i) {
        dst[i] = 0xFFu;
    }
}

static u8 default_ngpc_flash_write_page(void *ctx, u32 cart_off, const u8 *page256) {
    (void)ctx;
    (void)cart_off;
    (void)page256;
    return 1u;
}

static u8 default_ngpc_flash_erase_bank(void *ctx, u32 bank_off) {
    (void)ctx;
    (void)bank_off;
    return 1u;
}

void tcg_host_reset_ops(void) {
    s_ops.user_ctx = 0;
    s_ops.read_keyinput = default_read_keyinput;
    s_ops.read_rtc_seed = default_read_rtc_seed;
    s_ops.vblank_wait = default_vblank_wait;
    s_ops.soft_reset = default_soft_reset;
    s_ops.gba_flash_read = default_gba_flash_read;
    s_ops.gba_flash_write_sector = default_gba_flash_write_sector;
    s_ops.ngpc_flash_read = default_ngpc_flash_read;
    s_ops.ngpc_flash_write_page = default_ngpc_flash_write_page;
    s_ops.ngpc_flash_erase_bank = default_ngpc_flash_erase_bank;
    s_ops.journal_load = 0;
    s_ops.journal_write = 0;
    s_ops.io_write16 = 0;
    s_ops.oam_commit = 0;
    s_ops.pal_write_obj = 0;
    s_ops.pal_load_preset = 0;
    s_ops_inited = 1u;
}

void tcg_host_set_ops(const TcgPlatformOps *ops) {
    if (!s_ops_inited) {
        tcg_host_reset_ops();
    }
    if (!ops) {
        tcg_host_reset_ops();
        return;
    }
    s_ops = *ops;
    if (!s_ops.read_keyinput) s_ops.read_keyinput = default_read_keyinput;
    if (!s_ops.read_rtc_seed) s_ops.read_rtc_seed = default_read_rtc_seed;
    if (!s_ops.vblank_wait) s_ops.vblank_wait = default_vblank_wait;
    if (!s_ops.soft_reset) s_ops.soft_reset = default_soft_reset;
    if (!s_ops.gba_flash_read) s_ops.gba_flash_read = default_gba_flash_read;
    if (!s_ops.gba_flash_write_sector) s_ops.gba_flash_write_sector = default_gba_flash_write_sector;
    if (!s_ops.ngpc_flash_read) s_ops.ngpc_flash_read = default_ngpc_flash_read;
    if (!s_ops.ngpc_flash_write_page) s_ops.ngpc_flash_write_page = default_ngpc_flash_write_page;
    if (!s_ops.ngpc_flash_erase_bank) s_ops.ngpc_flash_erase_bank = default_ngpc_flash_erase_bank;
}

const TcgPlatformOps *tcg_host_get_ops(void) {
    if (!s_ops_inited) {
        tcg_host_reset_ops();
    }
    return &s_ops;
}

void tcg_host_set_config_override(u32 score, u32 lang, u32 seed) {
    s_cfg_override.score = score;
    s_cfg_override.lang = lang;
    s_cfg_override.seed = seed;
    s_has_cfg_override = 1u;
}

void tcg_host_clear_config_override(void) {
    s_has_cfg_override = 0u;
}

void tcg_host_set_rtc_seed(u32 rtc_seed) {
    s_rtc_seed = rtc_seed;
}

void tcg_host_config(TcgHostConfig *out) {
    const TcgPlatformOps *ops;
    u32 rtc_val;

    if (!out) {
        return;
    }
    if (s_has_cfg_override) {
        *out = s_cfg_override;
        return;
    }

    ops = tcg_host_get_ops();
    rtc_val = ops->read_rtc_seed(ops->user_ctx);

#ifdef TCG_DEBUG_SCORE
    out->score = (u32)(TCG_DEBUG_SCORE);
#else
    out->score = 0ul;
#endif
    out->lang = 1ul; /* English (Q1/Q8) */
    out->seed = (rtc_val ^ g_tcg_core.main.frame_counter) & 0xFFFFFFFFul;
}
