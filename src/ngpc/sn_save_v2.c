#include "sn_save_v2.h"
#include "sn_rom_layout.h"

#ifndef SN_HOST_TEST
#include "../hw/ngpc_regs.h"
#endif

/*
 * Unified 256-byte 2-bank journal cartridge Flash Save for Sonic Devanced + TCG.
 *
 *   - Supports 4 Mbit (512 KB), 8 Mbit (1 MB), 16 Mbit (2 MB) on Chip 0 (CS0),
 *     and 32 Mbit (4 MB) on Chip 1 (CS1: Bank B 0x9F8000, Bank A 0x9FA000)
 *   - Strict SNDV v3 format (rejects legacy v1 and v2 records)
 *   - Preserves ring_bank + CHAO + garden_local at 0x18..0xF7
 *   - Writes SNDV v3 records with wrap-aware 32-bit monotonic sequence and CRC16-CCITT
 *   - Zero .data section (all statics initialized in sn_save_v2_init)
 */

#define SEQ_AT        248u
#define CRC_AT        252u
#define TAG_AT        254u
#define COMMIT_AT     255u

sn_u16 sn_save_v2_crc16(const sn_u8 *buf, sn_u16 len) {
    sn_u16 i;
    sn_u8  bit;
    sn_u16 crc = 0xFFFFu;
    for (i = 0u; i < len; ++i) {
        crc ^= (sn_u16)((sn_u16)buf[i] << 8);
        for (bit = 0u; bit < 8u; ++bit) {
            if (crc & 0x8000u) {
                crc = (sn_u16)((sn_u16)(crc << 1) ^ 0x1021u);
            } else {
                crc = (sn_u16)(crc << 1);
            }
        }
    }
    return crc;
}

sn_u8 sn_save_v2_seq_newer(sn_u32 seq, sn_u32 cur_seq) {
    sn_u32 delta = seq - cur_seq;
    return (sn_u8)(delta != 0UL && delta < 0x80000000UL);
}

sn_u8 sn_save_v2_validate_record(const sn_u8 *rec) {
    sn_u16 crc;
    if (!rec) {
        return 0u;
    }
    if (rec[0] != (sn_u8)'S' || rec[1] != (sn_u8)'N' || rec[2] != (sn_u8)'D' || rec[3] != (sn_u8)'V') {
        return 0u;
    }
    if (rec[4] != SN_SAVE_VERSION_V3) {
        return 0u;
    }
    if (rec[TAG_AT] != SN_SAVE_TAG || rec[COMMIT_AT] != SN_SAVE_COMMIT) {
        return 0u;
    }
    crc = sn_save_v2_crc16(rec, CRC_AT);
    return (sn_u8)(rec[CRC_AT] == (sn_u8)(crc & 0xFFu) && rec[CRC_AT + 1u] == (sn_u8)(crc >> 8));
}

void sn_save_v2_defaults(SnSaveData *out) {
    sn_u16 i;
    out->valid = 0u;
    out->unlocked_act = 0u;
    out->zone1_cleared = 0u;
    out->zone2_cleared = 0u;
    out->zone3_cleared = 0u;
    out->zones_cleared_hi = 0u;
    out->emeralds_mask = 0u;
    out->control_swap = 0u;
    out->active_char = 0u;
    out->char_emeralds[0] = 0u;
    out->char_emeralds[1] = 0u;
    out->char_emeralds[2] = 0u;
    out->best_time_act1 = 0xFFFFu;
    out->best_time_act2 = 0xFFFFu;
    out->best_time_sbz1 = 0xFFFFu;
    out->best_time_sbz2 = 0xFFFFu;
    out->best_time_cpz1 = 0xFFFFu;
    out->best_time_cpz2 = 0xFFFFu;
    out->act_emeralds_mask = 0u;
    out->ring_bank = 0UL;
    out->chao_flags = 0u;
    for (i = 0u; i < SN_SAVE_CHAO_BYTES; ++i) {
        out->chao_raw[i] = 0u;
    }
    for (i = 0u; i < SN_SAVE_GARDEN_BYTES; ++i) {
        out->garden_raw[i] = 0u;
    }
}

void sn_save_v2_unpack(const sn_u8 *p, SnSaveData *out) {
    sn_u16 i;
    sn_save_v2_defaults(out);
    out->valid = 1u;
    out->unlocked_act = (p[5] <= 13u) ? p[5] : 0u;
    out->zone1_cleared = (p[6] & 1u) ? 1u : 0u;
    out->zone2_cleared = (p[6] & 2u) ? 1u : 0u;
    out->zone3_cleared = (p[6] & 4u) ? 1u : 0u;
    out->zones_cleared_hi = (sn_u8)(p[6] & 0x78u);
    out->emeralds_mask = (sn_u8)(p[7] & 0x7Fu);
    out->control_swap = (p[8] & 1u) ? 1u : 0u;
    out->active_char = (sn_u8)((p[8] >> 1) & 3u);
    out->best_time_act1 = (sn_u16)((sn_u16)p[10] | ((sn_u16)p[11] << 8));
    out->best_time_act2 = (sn_u16)((sn_u16)p[12] | ((sn_u16)p[13] << 8));
    out->best_time_sbz1 = (sn_u16)((sn_u16)p[14] | ((sn_u16)p[15] << 8));
    out->best_time_sbz2 = (sn_u16)((sn_u16)p[16] | ((sn_u16)p[17] << 8));
    out->best_time_cpz1 = (sn_u16)((sn_u16)p[18] | ((sn_u16)p[19] << 8));
    out->best_time_cpz2 = (sn_u16)((sn_u16)p[20] | ((sn_u16)p[21] << 8));
    out->act_emeralds_mask = (sn_u16)((sn_u16)p[22] | ((sn_u16)p[23] << 8));

    if (p[4] == SN_SAVE_VERSION_V3 &&
        p[0x1C] == (sn_u8)'C' && p[0x1D] == (sn_u8)'H' &&
        p[0x1E] == (sn_u8)'A' && p[0x1F] == (sn_u8)'O') {
        out->ring_bank = (sn_u32)p[0x18]
                       | ((sn_u32)p[0x19] << 8)
                       | ((sn_u32)p[0x1A] << 16)
                       | ((sn_u32)p[0x1B] << 24);
        if (out->ring_bank > 99999UL) {
            out->ring_bank = 99999UL;
        }
        out->chao_flags = p[0x20];
        for (i = 0u; i < SN_SAVE_CHAO_BYTES; ++i) {
            out->chao_raw[i] = p[0x21u + i];
        }
        for (i = 0u; i < SN_SAVE_GARDEN_BYTES; ++i) {
            out->garden_raw[i] = p[0xA1u + i];
        }
    }
}

void sn_save_v2_pack(const SnSaveData *in, sn_u32 seq, sn_u8 *out_rec) {
    sn_u16 i;
    sn_u16 crc;
    sn_u32 rings = (in->ring_bank > 99999UL) ? 99999UL : in->ring_bank;

    for (i = 0u; i < SN_SAVE_RECORD_SIZE; ++i) {
        out_rec[i] = 0x00u;
    }
    out_rec[0] = (sn_u8)'S';
    out_rec[1] = (sn_u8)'N';
    out_rec[2] = (sn_u8)'D';
    out_rec[3] = (sn_u8)'V';
    out_rec[4] = SN_SAVE_VERSION_V3;
    out_rec[5] = in->unlocked_act;
    out_rec[6] = (sn_u8)((in->zone1_cleared ? 1u : 0u)
                       | (in->zone2_cleared ? 2u : 0u)
                       | (in->zone3_cleared ? 4u : 0u)
                       | (in->zones_cleared_hi & 0x78u));
    out_rec[7] = (sn_u8)(in->emeralds_mask & 0x7Fu);
    out_rec[8] = (sn_u8)((in->control_swap ? 1u : 0u) | ((in->active_char & 3u) << 1));
    out_rec[9] = 0u;
    out_rec[10] = (sn_u8)(in->best_time_act1 & 0xFFu);
    out_rec[11] = (sn_u8)(in->best_time_act1 >> 8);
    out_rec[12] = (sn_u8)(in->best_time_act2 & 0xFFu);
    out_rec[13] = (sn_u8)(in->best_time_act2 >> 8);
    out_rec[14] = (sn_u8)(in->best_time_sbz1 & 0xFFu);
    out_rec[15] = (sn_u8)(in->best_time_sbz1 >> 8);
    out_rec[16] = (sn_u8)(in->best_time_sbz2 & 0xFFu);
    out_rec[17] = (sn_u8)(in->best_time_sbz2 >> 8);
    out_rec[18] = (sn_u8)(in->best_time_cpz1 & 0xFFu);
    out_rec[19] = (sn_u8)(in->best_time_cpz1 >> 8);
    out_rec[20] = (sn_u8)(in->best_time_cpz2 & 0xFFu);
    out_rec[21] = (sn_u8)(in->best_time_cpz2 >> 8);
    out_rec[22] = (sn_u8)(in->act_emeralds_mask & 0xFFu);
    out_rec[23] = (sn_u8)(in->act_emeralds_mask >> 8);

    /* Shared TCG ring bank + CHAO section (0x18..0xF7) */
    out_rec[0x18] = (sn_u8)(rings & 0xFFu);
    out_rec[0x19] = (sn_u8)((rings >> 8) & 0xFFu);
    out_rec[0x1A] = (sn_u8)((rings >> 16) & 0xFFu);
    out_rec[0x1B] = (sn_u8)((rings >> 24) & 0xFFu);
    out_rec[0x1C] = (sn_u8)'C';
    out_rec[0x1D] = (sn_u8)'H';
    out_rec[0x1E] = (sn_u8)'A';
    out_rec[0x1F] = (sn_u8)'O';
    out_rec[0x20] = in->chao_flags;
    for (i = 0u; i < SN_SAVE_CHAO_BYTES; ++i) {
        out_rec[0x21u + i] = in->chao_raw[i];
    }
    for (i = 0u; i < SN_SAVE_GARDEN_BYTES; ++i) {
        out_rec[0xA1u + i] = in->garden_raw[i];
    }

    out_rec[SEQ_AT + 0u] = (sn_u8)(seq & 0xFFu);
    out_rec[SEQ_AT + 1u] = (sn_u8)((seq >> 8) & 0xFFu);
    out_rec[SEQ_AT + 2u] = (sn_u8)((seq >> 16) & 0xFFu);
    out_rec[SEQ_AT + 3u] = (sn_u8)((seq >> 24) & 0xFFu);

    crc = sn_save_v2_crc16(out_rec, CRC_AT);
    out_rec[CRC_AT + 0u] = (sn_u8)(crc & 0xFFu);
    out_rec[CRC_AT + 1u] = (sn_u8)(crc >> 8);
    out_rec[TAG_AT] = SN_SAVE_TAG;
    out_rec[COMMIT_AT] = SN_SAVE_COMMIT;
}

#ifndef SN_HOST_TEST

#define HW_CART_SIZE  (*(volatile u8 *)0x6C58)
#define BANK_BYTES    8192UL
#define SAVE_SHIFT    8u
#define SLOTS         32u
#define PAGES         1UL
#define SLOT_NONE     255u

extern void ngpc_flash_erase_asm(u32 abs_block);
extern void ngpc_flash_write_chip_bios(const void *src, u32 offset, u32 pages, u8 chip);
extern const sn_u8 ngpc_flash_rom_end[4];

static u32   s_cart_base;
static u32   s_offset;
static u32   s_sequence;
static sn_u8 s_chip;
static sn_u8 s_current;
static sn_u8 s_buf[SN_SAVE_RECORD_SIZE];

static u32 slot_offset(sn_u8 slot) {
    u32 off = s_offset;
    if (slot >= SLOTS) {
        off -= BANK_BYTES;
        slot = (sn_u8)(slot - SLOTS);
    }
    return off + ((u32)slot << SAVE_SHIFT);
}

static volatile u8 *slot_ptr(sn_u8 slot) {
    return (volatile u8 *)(s_cart_base + slot_offset(slot));
}

static sn_u8 slot_erased(sn_u8 slot) {
    volatile u8 *p = slot_ptr(slot);
    sn_u16 i;
    for (i = 0u; i < SN_SAVE_RECORD_SIZE; ++i) {
        if (p[i] != 0xFFu) {
            return 0u;
        }
    }
    return 1u;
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
    ngpc_flash_erase_asm(s_cart_base + slot_offset(bank));
    for (i = bank; i < (sn_u8)(bank + SLOTS); ++i) {
        if (!slot_erased(i)) {
            return 0u;
        }
    }
    return 1u;
}

void sn_save_v2_init(SnSaveData *out) {
    sn_u8 slot;
    sn_u16 i;
    u32 seq;
    u32 bank_b_abs;
    u32 code_end_est;
    volatile u8 *p;

    s_cart_base = SN_ROM_CHIP0_BASE;
    s_chip = SN_FLASH_CHIP0;
    s_offset = 0UL;
    s_sequence = 0UL;
    s_current = SLOT_NONE;
    sn_save_v2_defaults(out);

    switch (HW_CART_SIZE) {
        case 1u:
            s_chip = SN_FLASH_CHIP0;
            s_cart_base = SN_ROM_CHIP0_BASE;
            s_offset = SN_SAVE_CHIP0_512K_OFF; /* 4 Mbit (512 KB) */
            break;
        case 2u:
            s_chip = SN_FLASH_CHIP0;
            s_cart_base = SN_ROM_CHIP0_BASE;
            s_offset = SN_SAVE_CHIP0_1M_OFF;   /* 8 Mbit (1 MB) */
            break;
        case 3u:
            s_chip = SN_FLASH_CHIP0;
            s_cart_base = SN_ROM_CHIP0_BASE;
            s_offset = SN_SAVE_CHIP0_2M_OFF;   /* 16 Mbit (2 MB) */
            break;
        case 4u:
            s_chip = SN_FLASH_CHIP1;
            s_cart_base = SN_ROM_CHIP1_BASE;
            s_offset = SN_SAVE_CHIP1_BANK_A_OFF; /* 32 Mbit (4 MB, Chip 1: Bank B 0x9F8000, Bank A 0x9FA000) */
            break;
        default:
            s_offset = 0UL;
            break;
    }
    if (s_offset == 0UL) {
        return;
    }

    if (s_chip == SN_FLASH_CHIP0) {
        bank_b_abs = s_cart_base + s_offset - BANK_BYTES;
        code_end_est = (u32)&ngpc_flash_rom_end[0] + 512UL;
        if (code_end_est >= bank_b_abs) {
            s_offset = 0UL;
            return;
        }
    }

    for (slot = 0u; slot < (sn_u8)(SLOTS + SLOTS); ++slot) {
        if ((slot & 7u) == 0u) {
            HW_WATCHDOG = WATCHDOG_CLEAR;
        }
        p = slot_ptr(slot);
        if (p[0] != (u8)'S' || p[1] != (u8)'N' || p[2] != (u8)'D' || p[3] != (u8)'V') {
            continue;
        }
        if (p[4] != SN_SAVE_VERSION_V3 ||
            p[TAG_AT] != SN_SAVE_TAG || p[COMMIT_AT] != SN_SAVE_COMMIT) {
            continue;
        }
        seq = slot_sequence(slot);
        if (s_current != SLOT_NONE && !sn_save_v2_seq_newer(seq, s_sequence)) {
            continue;
        }
        for (i = 0u; i < SN_SAVE_RECORD_SIZE; ++i) {
            s_buf[i] = p[i];
        }
        if (sn_save_v2_validate_record(s_buf)) {
            s_current = slot;
            s_sequence = seq;
        }
    }

    if (s_current != SLOT_NONE) {
        p = slot_ptr(s_current);
        for (i = 0u; i < SN_SAVE_RECORD_SIZE; ++i) {
            s_buf[i] = p[i];
        }
        sn_save_v2_unpack(s_buf, out);
    }
}

sn_u8 sn_save_v2_is_ready(void) {
    return (sn_u8)(s_offset != 0UL);
}

sn_u8 sn_save_v2_write(const SnSaveData *in) {
    sn_u16 i;
    sn_u8  bank;
    sn_u8  slot;
    u32    seq;
    volatile u8 *p;

    if (s_offset == 0UL || !in) {
        return 0u;
    }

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
    sn_save_v2_pack(in, seq, s_buf);
    ngpc_flash_write_chip_bios(s_buf, slot_offset(slot), PAGES, s_chip);

    p = slot_ptr(slot);
    for (i = 0u; i < SN_SAVE_RECORD_SIZE; ++i) {
        if (p[i] != s_buf[i]) {
            return 0u;
        }
    }

    s_current = slot;
    s_sequence = seq;
    return 1u;
}

#endif /* !SN_HOST_TEST */
