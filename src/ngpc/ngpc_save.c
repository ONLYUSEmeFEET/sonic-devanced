#include "ngpc_save.h"
#include "../hw/ngpc_regs.h"

/*
 * Two-bank journal cartridge Flash Save for Sonic Devanced (NGPC).
 * Adapted from NgpCraft_base_template (MIT License):
 *   - 256-byte records, 32 slots per 8 KB bank (Bank A + Bank B)
 *   - Magic "SNDV", monotonic 32-bit sequence, CRC16-CCITT, commit byte 0x00
 *   - Hardware-safe: reads BIOS cart size (0x6C58), masks interrupts in asm,
 *     refreshes watchdog before/after BIOS VECT_FLASHWRITE and RAM erase stub.
 *   - Zero .data section (all statics initialized in ngpc_save_init).
 */

#define HW_CART_SIZE  (*(volatile u8 *)0x6C58)
#define CART_ROM_BASE 0x200000UL
#define BANK_BYTES    8192UL
#define SAVE_SIZE     256u
#define SAVE_SHIFT    8u
#define SLOTS         32u
#define PAGES         1UL
#define SEQ_AT        248u
#define CRC_AT        252u
#define TAG_AT        254u
#define COMMIT_AT     255u
#define SAVE_TAG      0x4Au
#define SLOT_NONE     255u

extern void ngpc_flash_erase_asm(u32 abs_block);
extern void ngpc_flash_write_bios(const void *src, u32 offset, u32 pages);
extern const sn_u8 ngpc_flash_rom_end[4];

static u32   s_offset;
static u32   s_sequence;
static sn_u8 s_current;
static sn_u8 s_buf[SAVE_SIZE];

static u32 slot_offset(sn_u8 slot) {
    u32 off = s_offset;
    if (slot >= SLOTS) {
        off -= BANK_BYTES;
        slot = (sn_u8)(slot - SLOTS);
    }
    return off + ((u32)slot << SAVE_SHIFT);
}

static volatile u8 *slot_ptr(sn_u8 slot) {
    return (volatile u8 *)(CART_ROM_BASE + slot_offset(slot));
}

static sn_u16 crc_byte(sn_u16 crc, sn_u8 val) {
    sn_u8 bit;
    crc ^= (sn_u16)((sn_u16)val << 8);
    for (bit = 0u; bit < 8u; ++bit) {
        if (crc & 0x8000u) {
            crc = (sn_u16)((sn_u16)(crc << 1) ^ 0x1021u);
        } else {
            crc = (sn_u16)(crc << 1);
        }
    }
    return crc;
}

static sn_u8 slot_erased(sn_u8 slot) {
    volatile u8 *p = slot_ptr(slot);
    sn_u16 i;
    for (i = 0u; i < SAVE_SIZE; ++i) {
        if (p[i] != 0xFFu) {
            return 0u;
        }
    }
    return 1u;
}

static sn_u8 slot_looks_valid(sn_u8 slot) {
    volatile u8 *p = slot_ptr(slot);
    if (p[0] != (u8)'S' || p[1] != (u8)'N' || p[2] != (u8)'D' || p[3] != (u8)'V') {
        return 0u;
    }
    if (p[4] != 1u || p[TAG_AT] != SAVE_TAG || p[COMMIT_AT] != 0x00u) {
        return 0u;
    }
    return 1u;
}

static sn_u8 slot_crc_ok(sn_u8 slot) {
    volatile u8 *p = slot_ptr(slot);
    sn_u16 i;
    sn_u16 crc = 0xFFFFu;
    for (i = 0u; i < CRC_AT; ++i) {
        crc = crc_byte(crc, p[i]);
    }
    return (sn_u8)(p[CRC_AT] == (u8)(crc & 0xFFu) && p[CRC_AT + 1u] == (u8)(crc >> 8));
}

static u32 slot_sequence(sn_u8 slot) {
    volatile u8 *p = slot_ptr(slot);
    return (u32)p[SEQ_AT]
         | ((u32)p[SEQ_AT + 1u] << 8)
         | ((u32)p[SEQ_AT + 2u] << 16)
         | ((u32)p[SEQ_AT + 3u] << 24);
}

static sn_u8 bank_of(sn_u8 slot) {
    return (slot >= SLOTS) ? SLOTS : 0u;
}

static sn_u8 erase_bank(sn_u8 bank) {
    sn_u8 i;
    ngpc_flash_erase_asm(CART_ROM_BASE + slot_offset(bank));
    for (i = bank; i < (sn_u8)(bank + SLOTS); ++i) {
        if (!slot_erased(i)) {
            return 0u;
        }
    }
    return 1u;
}

static void set_defaults(SnSaveData *out) {
    out->valid = 0u;
    out->unlocked_act = 0u;
    out->zone1_cleared = 0u;
    out->zone2_cleared = 0u;
    out->emeralds_mask = 0u;
    out->control_swap = 0u;
    out->best_time_act1 = 0xFFFFu;
    out->best_time_act2 = 0xFFFFu;
    out->best_time_sbz1 = 0xFFFFu;
    out->best_time_sbz2 = 0xFFFFu;
    out->zone3_cleared = 0u;
    out->best_time_cpz1 = 0xFFFFu;
    out->best_time_cpz2 = 0xFFFFu;
}

void ngpc_save_init(SnSaveData *out) {
    sn_u8 slot;
    u32 seq;
    u32 bank_b_abs;
    u32 code_end_est;
    volatile u8 *p;

    s_offset = 0UL;
    s_sequence = 0UL;
    s_current = SLOT_NONE;
    set_defaults(out);

    switch (HW_CART_SIZE) {
        case 1u: s_offset = 0x07A000UL; break; /* 4 Mbit (512 KB) */
        case 2u: s_offset = 0x0FA000UL; break; /* 8 Mbit (1 MB)   */
        case 3u: s_offset = 0x1FA000UL; break; /* 16 Mbit (2 MB)  */
        default: s_offset = 0UL; break;
    }
    if (s_offset == 0UL) {
        return;
    }

    /* Safety guard: compare final placed FLASH ROM section end against Bank B */
    bank_b_abs = CART_ROM_BASE + s_offset - BANK_BYTES;
    code_end_est = (u32)&ngpc_flash_rom_end[0] + 512UL;
    if (code_end_est >= bank_b_abs) {
        s_offset = 0UL;
        return;
    }

    for (slot = 0u; slot < (sn_u8)(SLOTS + SLOTS); ++slot) {
        if ((slot & 7u) == 0u) {
            HW_WATCHDOG = WATCHDOG_CLEAR;
        }
        if (!slot_looks_valid(slot)) {
            continue;
        }
        seq = slot_sequence(slot);
        if (s_current != SLOT_NONE) {
            u32 delta = seq - s_sequence;
            if (delta == 0UL || delta >= 0x80000000UL) {
                continue;
            }
        }
        if (slot_crc_ok(slot)) {
            s_current = slot;
            s_sequence = seq;
        }
    }

    if (s_current != SLOT_NONE) {
        p = slot_ptr(s_current);
        out->valid = 1u;
        out->unlocked_act = (p[5] <= 5u) ? p[5] : 0u;
        out->zone1_cleared = (p[6] & 1u) ? 1u : 0u;
        out->zone2_cleared = (p[6] & 2u) ? 1u : 0u;
        out->zone3_cleared = (p[6] & 4u) ? 1u : 0u;
        out->emeralds_mask = (sn_u8)(p[7] & 0x7Fu);
        out->control_swap = (p[8] != 0u) ? 1u : 0u;
        out->best_time_act1 = (sn_u16)((sn_u16)p[10] | ((sn_u16)p[11] << 8));
        out->best_time_act2 = (sn_u16)((sn_u16)p[12] | ((sn_u16)p[13] << 8));
        out->best_time_sbz1 = (sn_u16)((sn_u16)p[14] | ((sn_u16)p[15] << 8));
        out->best_time_sbz2 = (sn_u16)((sn_u16)p[16] | ((sn_u16)p[17] << 8));
        out->best_time_cpz1 = (sn_u16)((sn_u16)p[18] | ((sn_u16)p[19] << 8));
        out->best_time_cpz2 = (sn_u16)((sn_u16)p[20] | ((sn_u16)p[21] << 8));
    }
}

sn_u8 ngpc_save_is_ready(void) {
    return (sn_u8)(s_offset != 0UL);
}

sn_u8 ngpc_save_write(const SnSaveData *in) {
    sn_u16 i;
    sn_u16 crc;
    sn_u8  bank;
    sn_u8  slot;
    u32    seq;
    volatile u8 *p;

    if (s_offset == 0UL || !in) {
        return 0u;
    }

    for (i = 0u; i < SAVE_SIZE; ++i) {
        s_buf[i] = 0xFFu;
    }
    s_buf[0] = (u8)'S';
    s_buf[1] = (u8)'N';
    s_buf[2] = (u8)'D';
    s_buf[3] = (u8)'V';
    s_buf[4] = 1u;
    s_buf[5] = in->unlocked_act;
    s_buf[6] = (sn_u8)((in->zone1_cleared ? 1u : 0u) | (in->zone2_cleared ? 2u : 0u) | (in->zone3_cleared ? 4u : 0u));
    s_buf[7] = in->emeralds_mask;
    s_buf[8] = in->control_swap;
    s_buf[9] = 0u;
    s_buf[10] = (sn_u8)(in->best_time_act1 & 0xFFu);
    s_buf[11] = (sn_u8)(in->best_time_act1 >> 8);
    s_buf[12] = (sn_u8)(in->best_time_act2 & 0xFFu);
    s_buf[13] = (sn_u8)(in->best_time_act2 >> 8);
    s_buf[14] = (sn_u8)(in->best_time_sbz1 & 0xFFu);
    s_buf[15] = (sn_u8)(in->best_time_sbz1 >> 8);
    s_buf[16] = (sn_u8)(in->best_time_sbz2 & 0xFFu);
    s_buf[17] = (sn_u8)(in->best_time_sbz2 >> 8);
    s_buf[18] = (sn_u8)(in->best_time_cpz1 & 0xFFu);
    s_buf[19] = (sn_u8)(in->best_time_cpz1 >> 8);
    s_buf[20] = (sn_u8)(in->best_time_cpz2 & 0xFFu);
    s_buf[21] = (sn_u8)(in->best_time_cpz2 >> 8);

    bank = (s_current == SLOT_NONE) ? 0u : bank_of(s_current);
    slot = (s_current == SLOT_NONE) ? bank : (sn_u8)(s_current + 1u);
    while (slot < (sn_u8)(bank + SLOTS) && !slot_erased(slot)) {
        slot++;
    }
    if (slot >= (sn_u8)(bank + SLOTS)) {
        bank = (sn_u8)(bank ^ SLOTS);
        for (i = bank; i < (sn_u16)(bank + SLOTS); ++i) {
            if (!slot_erased((sn_u8)i)) {
                break;
            }
        }
        if (i != (sn_u16)(bank + SLOTS) && !erase_bank(bank)) {
            return 0u;
        }
        slot = bank;
    }

    seq = s_sequence + 1UL;
    s_buf[SEQ_AT + 0u] = (sn_u8)(seq & 0xFFu);
    s_buf[SEQ_AT + 1u] = (sn_u8)((seq >> 8) & 0xFFu);
    s_buf[SEQ_AT + 2u] = (sn_u8)((seq >> 16) & 0xFFu);
    s_buf[SEQ_AT + 3u] = (sn_u8)((seq >> 24) & 0xFFu);

    crc = 0xFFFFu;
    for (i = 0u; i < CRC_AT; ++i) {
        crc = crc_byte(crc, s_buf[i]);
    }
    s_buf[CRC_AT + 0u] = (sn_u8)(crc & 0xFFu);
    s_buf[CRC_AT + 1u] = (sn_u8)(crc >> 8);
    s_buf[TAG_AT] = SAVE_TAG;
    s_buf[COMMIT_AT] = 0x00u;

    ngpc_flash_write_bios(s_buf, slot_offset(slot), PAGES);

    /* Verify written record against flash */
    p = slot_ptr(slot);
    for (i = 0u; i < SAVE_SIZE; ++i) {
        if (p[i] != s_buf[i]) {
            return 0u;
        }
    }

    s_current = slot;
    s_sequence = seq;
    return 1u;
}
