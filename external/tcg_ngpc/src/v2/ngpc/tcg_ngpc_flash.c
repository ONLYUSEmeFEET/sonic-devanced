/*
 * tcg_ngpc_flash.c - Standalone 512 KiB NGPC Flash driver binding tcg_save_v2
 * ping-pong journal to the two 8 KiB banks at 0x278000 and 0x27A000 (Q7/Q20).
 *
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror) and NgpCraft safe.
 */
#include "tcg_ngpc_flash.h"

#if !defined(TCG_HOST_BUILD) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST) && !defined(__GNUC__) && !defined(_MSC_VER)
#include "../../hw/ngpc_regs.h"

extern void tcg_ngpc_flash_erase_asm(u32 abs_block);
extern void tcg_ngpc_flash_write_bios(const void *src, u32 offset, u32 pages);
extern const u8 tcg_ngpc_flash_rom_end[4];
#endif

static u8 s_flash_ready;
static u8 s_flash_busy;

u8 tcg_ngpc_flash_bank_valid(u32 bank_off) {
    if (bank_off == TCG_JRN_BANK0_OFF || bank_off == TCG_JRN_BANK1_OFF) {
        return 1u;
    }
    return 0u;
}

u8 tcg_ngpc_flash_page_valid(u32 cart_off) {
    if ((cart_off & 0xFFul) != 0ul) {
        return 0u;
    }
    if (cart_off < TCG_JRN_BANK0_OFF) {
        return 0u;
    }
    if ((cart_off + (u32)TCG_JRN_PAGE_BYTES) > TCG_NGPC_FLASH_LIMIT_OFF) {
        return 0u;
    }
    return 1u;
}

u8 tcg_ngpc_flash_rom_clear_of_banks(u32 rom_end_abs) {
    if (rom_end_abs >= TCG_NGPC_CART_BASE &&
        rom_end_abs < TCG_NGPC_FLASH_BANK0_ABS) {
        return 1u;
    }
    return 0u;
}

u8 tcg_ngpc_flash_init(void) {
    s_flash_busy = 0u;
#if !defined(TCG_HOST_BUILD) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST) && !defined(__GNUC__) && !defined(_MSC_VER)
    {
        u32 rom_end_abs = (u32)&tcg_ngpc_flash_rom_end[0] + 4ul;
        s_flash_ready = tcg_ngpc_flash_rom_clear_of_banks(rom_end_abs);
    }
#else
    s_flash_ready = 1u;
#endif
    return s_flash_ready;
}

u8 tcg_ngpc_flash_is_ready(void) {
    return s_flash_ready;
}

u8 tcg_ngpc_flash_is_busy(void) {
    return s_flash_busy;
}

void tcg_ngpc_flash_read(void *ctx, u32 cart_off, u8 *dst, u32 size) {
    u32 i;
    (void)ctx;

    if (dst == 0 || size == 0ul) {
        return;
    }

#if !defined(TCG_HOST_BUILD) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST) && !defined(__GNUC__) && !defined(_MSC_VER)
    {
        const volatile u8 *src = (const volatile u8 *)(TCG_NGPC_CART_BASE + cart_off);
        for (i = 0ul; i < size; ++i) {
            if ((i & 0xFFul) == 0ul) {
                HW_WATCHDOG = WATCHDOG_CLEAR;
            }
            dst[i] = src[i];
        }
    }
#else
    (void)cart_off;
    for (i = 0ul; i < size; ++i) {
        dst[i] = 0xFFu;
    }
#endif
}

u8 tcg_ngpc_flash_write_page(void *ctx, u32 cart_off, const u8 *page256) {
    (void)ctx;

    if (s_flash_ready == 0u || page256 == 0 || tcg_ngpc_flash_page_valid(cart_off) == 0u) {
        return 0u;
    }

#if !defined(TCG_HOST_BUILD) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST) && !defined(__GNUC__) && !defined(_MSC_VER)
    {
        const volatile u8 *verify = (const volatile u8 *)(TCG_NGPC_CART_BASE + cart_off);
        u16 i;

        s_flash_busy = 1u;
        tcg_ngpc_flash_write_bios(page256, cart_off, 1ul);
        s_flash_busy = 0u;

        for (i = 0u; i < TCG_JRN_PAGE_BYTES; ++i) {
            if (verify[i] != page256[i]) {
                return 0u;
            }
        }
        return 1u;
    }
#else
    return 1u;
#endif
}

u8 tcg_ngpc_flash_erase_bank(void *ctx, u32 bank_off) {
    (void)ctx;

    if (s_flash_ready == 0u || tcg_ngpc_flash_bank_valid(bank_off) == 0u) {
        return 0u;
    }

#if !defined(TCG_HOST_BUILD) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST) && !defined(__GNUC__) && !defined(_MSC_VER)
    {
        const volatile u8 *verify = (const volatile u8 *)(TCG_NGPC_CART_BASE + bank_off);
        u16 i;

        s_flash_busy = 1u;
        tcg_ngpc_flash_erase_asm(TCG_NGPC_CART_BASE + bank_off);
        s_flash_busy = 0u;

        for (i = 0u; i < (u16)TCG_JRN_BANK_BYTES; ++i) {
            if ((i & 0xFFu) == 0u) {
                HW_WATCHDOG = WATCHDOG_CLEAR;
            }
            if (verify[i] != 0xFFu) {
                return 0u;
            }
        }
        return 1u;
    }
#else
    return 1u;
#endif
}

void tcg_ngpc_flash_bind_ops(TcgPlatformOps *ops) {
    if (ops == 0) {
        return;
    }
    ops->ngpc_flash_read = tcg_ngpc_flash_read;
    ops->ngpc_flash_write_page = tcg_ngpc_flash_write_page;
    ops->ngpc_flash_erase_bank = tcg_ngpc_flash_erase_bank;
}
