/*
 * tcg_ngpc_flash.h - Standalone 512 KiB NGPC Flash driver binding tcg_save_v2
 * ping-pong journal to the last two 8 KiB banks (0x278000-0x27FFFF, Q7/Q20).
 *
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror) and NgpCraft safe.
 */
#ifndef TCG_NGPC_FLASH_H
#define TCG_NGPC_FLASH_H

#include "../tcg_core.h"
#include "../tcg_host.h"
#include "../tcg_save_v2.h"

#define TCG_NGPC_CART_BASE       0x200000ul
#define TCG_NGPC_FLASH_BANK0_ABS (TCG_NGPC_CART_BASE + TCG_JRN_BANK0_OFF) /* 0x278000 */
#define TCG_NGPC_FLASH_BANK1_ABS (TCG_NGPC_CART_BASE + TCG_JRN_BANK1_OFF) /* 0x27A000 */
#define TCG_NGPC_FLASH_LIMIT_OFF (TCG_JRN_BANK1_OFF + TCG_JRN_BANK_BYTES) /* 0x07C000 */

/* Pure address validation helpers (shared by hardware driver and host diff tests) */
u8   tcg_ngpc_flash_bank_valid(u32 bank_off);
u8   tcg_ngpc_flash_page_valid(u32 cart_off);
u8   tcg_ngpc_flash_rom_clear_of_banks(u32 rom_end_abs);

/* Initialize flash safety state; returns 1 if banks 0x278000..0x27BFFF are safe */
u8   tcg_ngpc_flash_init(void);
u8   tcg_ngpc_flash_is_ready(void);
u8   tcg_ngpc_flash_is_busy(void);

/* TcgPlatformOps callback implementations */
void tcg_ngpc_flash_read(void *ctx, u32 cart_off, u8 *dst, u32 size);
u8   tcg_ngpc_flash_write_page(void *ctx, u32 cart_off, const u8 *page256);
u8   tcg_ngpc_flash_erase_bank(void *ctx, u32 bank_off);

/* Populate ops->ngpc_flash_* with the NGPC hardware flash callbacks */
void tcg_ngpc_flash_bind_ops(TcgPlatformOps *ops);

#endif /* TCG_NGPC_FLASH_H */
