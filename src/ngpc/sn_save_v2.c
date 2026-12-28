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
    if (rec[4] != SN_SAVE_VERSION_V3 && rec[4] != SN_SAVE_VERSION_V4) {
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
    out->difficulty_easy = 0u;
    out->time_limit_off = 0u;
    out->bgm_off = 0u;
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
    out->chao_flags = SN_SAVE_FLAG_EGG_PRESENT;
    for (i = 0u; i < SN_SAVE_CHAO_BYTES; ++i) {
        out->chao_raw[i] = 0u;
    }
    for (i = 0u; i < SN_SAVE_GARDEN_BYTES; ++i) {
        out->garden_raw[i] = 0u;
    }
    out->garden_raw[SN_SAVE_GARDEN_EGG_COLOR] = 0u;
    out->garden_raw[SN_SAVE_GARDEN_EGG_TIMER] = 5u;
}

void sn_save_v2_deposit_rings(SnSaveData *s, sn_u16 rings) {
    sn_u32 total;
    if (!s) {
        return;
    }
    total = s->ring_bank + (sn_u32)rings;
    if (total > SN_SAVE_RING_BANK_MAX) {
        total = SN_SAVE_RING_BANK_MAX;
    }
    s->ring_bank = total;
}

sn_u8 sn_save_v2_seed_garden_if_untouched(SnSaveData *s) {
    sn_u16 i;
    if (!s || s->chao_flags != 0u) {
        return 0u;
    }
    for (i = 0u; i < SN_SAVE_GARDEN_BYTES; ++i) {
        if (s->garden_raw[i] != 0u) {
            return 0u;
        }
    }
    s->chao_flags = SN_SAVE_FLAG_EGG_PRESENT;
    s->garden_raw[SN_SAVE_GARDEN_EGG_COLOR] = 0u;
    s->garden_raw[SN_SAVE_GARDEN_EGG_TIMER] = 5u;
    return 1u;
}

void sn_save_v2_wipe_progression(SnSaveData *s) {
    /* Wipe Sonic Devanced progression and options while preserving shared TCG payload 0x18..0xF7 */
    s->valid = 1u;
    s->unlocked_act = 0u;
    s->zone1_cleared = 0u;
    s->zone2_cleared = 0u;
    s->zone3_cleared = 0u;
    s->zones_cleared_hi = 0u;
    s->emeralds_mask = 0u;
    s->control_swap = 0u;
    s->active_char = 0u;
    s->difficulty_easy = 0u;
    s->time_limit_off = 0u;
    s->bgm_off = 0u;
    s->char_emeralds[0] = 0u;
    s->char_emeralds[1] = 0u;
    s->char_emeralds[2] = 0u;
    s->best_time_act1 = 0xFFFFu;
    s->best_time_act2 = 0xFFFFu;
    s->best_time_sbz1 = 0xFFFFu;
    s->best_time_sbz2 = 0xFFFFu;
    s->best_time_cpz1 = 0xFFFFu;
    s->best_time_cpz2 = 0xFFFFu;
    s->act_emeralds_mask = 0u;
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
    out->difficulty_easy = (p[8] & 0x08u) ? 1u : 0u;
    out->time_limit_off = (p[8] & 0x10u) ? 1u : 0u;
    out->bgm_off = (p[8] & 0x20u) ? 1u : 0u;
    out->best_time_act1 = (sn_u16)((sn_u16)p[10] | ((sn_u16)p[11] << 8));
    out->best_time_act2 = (sn_u16)((sn_u16)p[12] | ((sn_u16)p[13] << 8));
    out->best_time_sbz1 = (sn_u16)((sn_u16)p[14] | ((sn_u16)p[15] << 8));
    out->best_time_sbz2 = (sn_u16)((sn_u16)p[16] | ((sn_u16)p[17] << 8));
    out->best_time_cpz1 = (sn_u16)((sn_u16)p[18] | ((sn_u16)p[19] << 8));
    out->best_time_cpz2 = (sn_u16)((sn_u16)p[20] | ((sn_u16)p[21] << 8));
    out->act_emeralds_mask = (sn_u16)((sn_u16)p[22] | ((sn_u16)p[23] << 8));

    if ((p[4] == SN_SAVE_VERSION_V3 || p[4] == SN_SAVE_VERSION_V4) &&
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
    out_rec[4] = SN_SAVE_VERSION_V4;
    out_rec[5] = in->unlocked_act;
    out_rec[6] = (sn_u8)((in->zone1_cleared ? 1u : 0u)
                       | (in->zone2_cleared ? 2u : 0u)
                       | (in->zone3_cleared ? 4u : 0u)
                       | (in->zones_cleared_hi & 0x78u));
    out_rec[7] = (sn_u8)(in->emeralds_mask & 0x7Fu);
    out_rec[8] = (sn_u8)((in->control_swap ? 1u : 0u)
                       | ((in->active_char & 3u) << 1)
                       | (in->difficulty_easy ? 0x08u : 0u)
                       | (in->time_limit_off ? 0x10u : 0u)
                       | (in->bgm_off ? 0x20u : 0u));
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

/* --------------------------------------------------------------------------
 * Dedicated 12-stage Time Attack record ("SNTA" v1, 256 B in F16_B32/B33 journal)
 * Layout:
 *   0x00..0x03 : "SNTA"
 *   0x04       : version (1)
 *   0x05       : stage_count (12)
 *   0x06..0x1D : best_secs[12] (12 x u16 LE, 0xFFFF = uncleared)
 *   0x1E..0x29 : best_cs[12]   (12 x u8, 0..99)
 *   0xF8..0xFB : save_seq (u32 LE)
 *   0xFC..0xFD : crc16 (CRC-16-CCITT over 0x00..0xFB)
 *   0xFE       : tag (0x4A)
 *   0xFF       : commit (0x00)
 * -------------------------------------------------------------------------- */
void sn_ta_save_defaults(SnTimeAttackSave *out) {
    sn_u8 i;
    out->valid = 0u;
    for (i = 0u; i < SN_TA_STAGE_COUNT; ++i) {
        out->best_secs[i] = SN_TA_TIME_UNSET;
        out->best_cs[i] = 0u;
    }
}

sn_u8 sn_ta_save_validate_record(const sn_u8 *rec) {
    sn_u16 crc;
    if (!rec) {
        return 0u;
    }
    if (rec[0] != (sn_u8)'S' || rec[1] != (sn_u8)'N' || rec[2] != (sn_u8)'T' || rec[3] != (sn_u8)'A') {
        return 0u;
    }
    if (rec[4] != SN_TA_VERSION_V1 || rec[5] != SN_TA_STAGE_COUNT) {
        return 0u;
    }
    if (rec[TAG_AT] != SN_SAVE_TAG || rec[COMMIT_AT] != SN_SAVE_COMMIT) {
        return 0u;
    }
    crc = sn_save_v2_crc16(rec, CRC_AT);
    return (sn_u8)(rec[CRC_AT] == (sn_u8)(crc & 0xFFu) && rec[CRC_AT + 1u] == (sn_u8)(crc >> 8));
}

void sn_ta_save_unpack(const sn_u8 *rec, SnTimeAttackSave *out) {
    sn_u8 i;
    sn_ta_save_defaults(out);
    out->valid = 1u;
    for (i = 0u; i < SN_TA_STAGE_COUNT; ++i) {
        sn_u16 off = (sn_u16)(6u + ((sn_u16)i << 1));
        sn_u16 sec = (sn_u16)((sn_u16)rec[off] | ((sn_u16)rec[off + 1u] << 8));
        sn_u8  cs  = rec[0x1Eu + i];
        if (sec > 600u && sec != SN_TA_TIME_UNSET) {
            sec = SN_TA_TIME_UNSET;
        }
        if (cs > 99u) {
            cs = 0u;
        }
        out->best_secs[i] = sec;
        out->best_cs[i] = cs;
    }
}

void sn_ta_save_pack(const SnTimeAttackSave *in, sn_u32 seq, sn_u8 *out_rec) {
    sn_u16 i;
    sn_u16 crc;
    for (i = 0u; i < SN_SAVE_RECORD_SIZE; ++i) {
        out_rec[i] = 0x00u;
    }
    out_rec[0] = (sn_u8)'S';
    out_rec[1] = (sn_u8)'N';
    out_rec[2] = (sn_u8)'T';
    out_rec[3] = (sn_u8)'A';
    out_rec[4] = SN_TA_VERSION_V1;
    out_rec[5] = SN_TA_STAGE_COUNT;
    for (i = 0u; i < SN_TA_STAGE_COUNT; ++i) {
        sn_u16 off = (sn_u16)(6u + (i << 1));
        sn_u16 sec = in->best_secs[i];
        out_rec[off]      = (sn_u8)(sec & 0xFFu);
        out_rec[off + 1u] = (sn_u8)(sec >> 8);
        out_rec[0x1Eu + i] = (in->best_cs[i] <= 99u) ? in->best_cs[i] : 0u;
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

sn_u8 sn_ta_save_submit(SnTimeAttackSave *ta, sn_u8 act_index, sn_u16 secs, sn_u8 cs) {
    sn_u16 cur_s;
    sn_u8  cur_cs;
    if (!ta || act_index >= SN_TA_STAGE_COUNT) {
        return 0u;
    }
    if (secs > 600u) secs = 600u;
    if (cs > 99u) cs = 99u;
    cur_s = ta->best_secs[act_index];
    cur_cs = ta->best_cs[act_index];
    if (cur_s == SN_TA_TIME_UNSET || secs < cur_s || (secs == cur_s && cs < cur_cs)) {
        ta->valid = 1u;
        ta->best_secs[act_index] = secs;
        ta->best_cs[act_index] = cs;
        return 1u;
    }
    return 0u;
}

#ifndef SN_HOST_TEST

#define HW_CART_SIZE_CS0 (*(volatile u8 *)0x6C58)
#define HW_CART_SIZE_CS1 (*(volatile u8 *)0x6C59)
#define BANK_BYTES    8192UL
#define SAVE_SHIFT    8u
#define SLOTS         32u
#define PAGES         1UL
#define SLOT_NONE     255u

extern void ngpc_flash_erase_asm(u32 abs_block);
extern void ngpc_flash_write_chip_bios(const void *src, u32 offset, u32 pages, u8 chip);
extern void ngpc_flash_program_bytes_asm(u32 abs_addr, const void *src, u16 len);
extern const sn_u8 ngpc_flash_rom_end[4];

static u32   s_cart_base;
static u32   s_offset;
static u32   s_sequence;
static sn_u8 s_chip;
static sn_u8 s_current;
static sn_u8 s_active_bank;
static sn_u8 s_buf[SN_SAVE_RECORD_SIZE];
static u32   s_ta_sequence;
static sn_u8 s_ta_current;
static sn_u8 s_ta_ready;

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

static sn_u8 bank_find_erased(sn_u8 bank) {
    sn_u8 s;
    for (s = bank; s < (sn_u8)(bank + SLOTS); ++s) {
        if (slot_erased(s)) {
            return s;
        }
    }
    return SLOT_NONE;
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

static sn_u8 journal_verify_slot(sn_u8 slot, const sn_u8 *rec) {
    sn_u16 i;
    volatile u8 *p = slot_ptr(slot);
    for (i = 0u; i < SN_SAVE_RECORD_SIZE; ++i) {
        if (p[i] != rec[i]) {
            return 0u;
        }
    }
    return 1u;
}

static sn_u8 journal_write_slot(sn_u8 slot, const sn_u8 *rec) {
    u32 off = slot_offset(slot);
    ngpc_flash_write_chip_bios(rec, off, PAGES, s_chip);
    if (journal_verify_slot(slot, rec)) {
        return 1u;
    }
    /* Fallback for HLE emulators where BIOS VECT_FLASHWRITE on CS1 is unimplemented */
    ngpc_flash_program_bytes_asm(s_cart_base + off, rec, SN_SAVE_RECORD_SIZE);
    return journal_verify_slot(slot, rec);
}

static sn_u8 journal_fallback_cs0(const sn_u8 *rec, sn_u8 *out_slot) {
    u32 bank_b_abs = SN_ROM_CHIP0_BASE + SN_SAVE_CHIP0_2M_OFF - BANK_BYTES;
    u32 code_end_est = (u32)&ngpc_flash_rom_end[0] + 512UL;
    sn_u8 slot;

    if (s_chip != SN_FLASH_CHIP1 || code_end_est >= bank_b_abs) {
        return 0u;
    }
    s_chip = SN_FLASH_CHIP0;
    s_cart_base = SN_ROM_CHIP0_BASE;
    s_offset = SN_SAVE_CHIP0_2M_OFF;
    s_current = SLOT_NONE;
    s_ta_current = SLOT_NONE;
    s_active_bank = 0u;
    slot = bank_find_erased(0u);
    if (slot == SLOT_NONE) {
        if (!erase_bank(0u)) {
            return 0u;
        }
        slot = 0u;
    }
    if (!journal_write_slot(slot, rec)) {
        return 0u;
    }
    *out_slot = slot;
    return 1u;
}

static sn_u8 journal_commit(sn_u8 is_ta, u32 next_seq) {
    sn_u8 slot;
    sn_u8 old_bank = s_active_bank;
    sn_u8 rolled_over = 0u;
    sn_u8 other_slot;
    sn_u16 i;

    slot = bank_find_erased(s_active_bank);
    if (slot == SLOT_NONE) {
        sn_u8 new_bank = (sn_u8)(s_active_bank ^ SLOTS);
        for (i = new_bank; i < (sn_u16)(new_bank + SLOTS); ++i) {
            if (!slot_erased((sn_u8)i)) {
                break;
            }
        }
        if (i != (sn_u16)(new_bank + SLOTS) && !erase_bank(new_bank)) {
            return 0u;
        }
        s_active_bank = new_bank;
        slot = new_bank;
        rolled_over = 1u;
    }

    if (!journal_write_slot(slot, s_buf)) {
        if (!journal_fallback_cs0(s_buf, &slot)) {
            return 0u;
        }
        rolled_over = 0u;
    }

    if (is_ta) {
        s_ta_current = slot;
        s_ta_sequence = next_seq;
    } else {
        s_current = slot;
        s_sequence = next_seq;
    }

    /* On bank rollover, preserve the latest record of the sibling type into the new bank
     * so both SNDV and SNTA survive the next rollover's erase of old_bank. */
    if (rolled_over) {
        other_slot = is_ta ? s_current : s_ta_current;
        if (other_slot != SLOT_NONE && bank_of(other_slot) == old_bank) {
            volatile u8 *src = slot_ptr(other_slot);
            sn_u8 dst_slot = (sn_u8)(slot + 1u);
            for (i = 0u; i < SN_SAVE_RECORD_SIZE; ++i) {
                s_buf[i] = src[i];
            }
            if (journal_write_slot(dst_slot, s_buf)) {
                if (is_ta) {
                    s_current = dst_slot;
                } else {
                    s_ta_current = dst_slot;
                }
            }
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
    u8 cs0;
    u8 cs1;
    volatile u8 *p;

    s_cart_base = SN_ROM_CHIP0_BASE;
    s_chip = SN_FLASH_CHIP0;
    s_offset = 0UL;
    s_sequence = 0UL;
    s_current = SLOT_NONE;
    s_active_bank = 0u;
    sn_save_v2_defaults(out);

    /* TD-01: NGPC BIOS stores CS0 size (1..3) at 0x6C58 and CS1 size (0..3) at 0x6C59.
     * Dual-chip 4 MiB (32 Mbit) cart reports cs0 == 3 && cs1 != 0. */
    cs0 = HW_CART_SIZE_CS0;
    cs1 = HW_CART_SIZE_CS1;
    if ((cs0 == 3u && cs1 != 0u) || cs0 == 4u) {
        s_chip = SN_FLASH_CHIP1;
        s_cart_base = SN_ROM_CHIP1_BASE;
        s_offset = SN_SAVE_CHIP1_BANK_A_OFF; /* 32 Mbit (4 MiB): CS1 Bank B 0x9F8000, Bank A 0x9FA000 */
    } else if (cs0 == 3u) {
        s_chip = SN_FLASH_CHIP0;
        s_cart_base = SN_ROM_CHIP0_BASE;
        s_offset = SN_SAVE_CHIP0_2M_OFF;     /* 16 Mbit (2 MiB) */
    } else if (cs0 == 2u) {
        s_chip = SN_FLASH_CHIP0;
        s_cart_base = SN_ROM_CHIP0_BASE;
        s_offset = SN_SAVE_CHIP0_1M_OFF;     /* 8 Mbit (1 MiB) */
    } else if (cs0 == 1u) {
        s_chip = SN_FLASH_CHIP0;
        s_cart_base = SN_ROM_CHIP0_BASE;
        s_offset = SN_SAVE_CHIP0_512K_OFF;   /* 4 Mbit (512 KiB) */
    } else {
        /* Fallback for BIOS-less HLE emulators (0x6C58/0x6C59 == 0): use CS0 2M tail
         * where HLE VECT_FLASHWRITE (ra3=0) is supported, guarded by code_end_est below. */
        s_chip = SN_FLASH_CHIP0;
        s_cart_base = SN_ROM_CHIP0_BASE;
        s_offset = SN_SAVE_CHIP0_2M_OFF;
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
        s_active_bank = bank_of(s_current);
        p = slot_ptr(s_current);
        for (i = 0u; i < SN_SAVE_RECORD_SIZE; ++i) {
            s_buf[i] = p[i];
        }
        sn_save_v2_unpack(s_buf, out);
    } else if (s_chip == SN_FLASH_CHIP1) {
        /* Also check CS0 2M tail in case a previous session saved via Beetle NeoPop CS0 fallback */
        bank_b_abs = SN_ROM_CHIP0_BASE + SN_SAVE_CHIP0_2M_OFF - BANK_BYTES;
        code_end_est = (u32)&ngpc_flash_rom_end[0] + 512UL;
        if (code_end_est < bank_b_abs) {
            s_chip = SN_FLASH_CHIP0;
            s_cart_base = SN_ROM_CHIP0_BASE;
            s_offset = SN_SAVE_CHIP0_2M_OFF;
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
                s_active_bank = bank_of(s_current);
                p = slot_ptr(s_current);
                for (i = 0u; i < SN_SAVE_RECORD_SIZE; ++i) {
                    s_buf[i] = p[i];
                }
                sn_save_v2_unpack(s_buf, out);
            } else {
                /* No CS0 save found; keep CS1 as primary for real hardware/ares */
                s_chip = SN_FLASH_CHIP1;
                s_cart_base = SN_ROM_CHIP1_BASE;
                s_offset = SN_SAVE_CHIP1_BANK_A_OFF;
            }
        }
    }
}

sn_u8 sn_save_v2_is_ready(void) {
    return (sn_u8)(s_offset != 0UL);
}

sn_u8 sn_save_v2_write(const SnSaveData *in) {
    u32 seq;

    if (s_offset == 0UL || !in) {
        return 0u;
    }

    seq = s_sequence + 1UL;
    sn_save_v2_pack(in, seq, s_buf);
    return journal_commit(0u, seq);
}

void sn_ta_save_init(SnTimeAttackSave *out) {
    sn_u8 slot;
    sn_u16 i;
    u32 seq;
    volatile u8 *p;

    s_ta_sequence = 0UL;
    s_ta_current = SLOT_NONE;
    s_ta_ready = (s_offset != 0UL) ? 1u : 0u;
    sn_ta_save_defaults(out);
    if (!s_ta_ready) {
        return;
    }

    /* TD-10: Scan shared F16_B32/F16_B33 ping-pong journal (never CS1 Block 34 0x9FC000) */
    for (slot = 0u; slot < (sn_u8)(SLOTS + SLOTS); ++slot) {
        if ((slot & 7u) == 0u) {
            HW_WATCHDOG = WATCHDOG_CLEAR;
        }
        p = slot_ptr(slot);
        if (p[0] != (u8)'S' || p[1] != (u8)'N' || p[2] != (u8)'T' || p[3] != (u8)'A') {
            continue;
        }
        if (p[4] != SN_TA_VERSION_V1 || p[TAG_AT] != SN_SAVE_TAG || p[COMMIT_AT] != SN_SAVE_COMMIT) {
            continue;
        }
        seq = slot_sequence(slot);
        if (s_ta_current != SLOT_NONE && !sn_save_v2_seq_newer(seq, s_ta_sequence)) {
            continue;
        }
        for (i = 0u; i < SN_SAVE_RECORD_SIZE; ++i) {
            s_buf[i] = p[i];
        }
        if (sn_ta_save_validate_record(s_buf)) {
            s_ta_current = slot;
            s_ta_sequence = seq;
        }
    }

    if (s_ta_current != SLOT_NONE) {
        if (s_current == SLOT_NONE ||
            (bank_of(s_ta_current) != s_active_bank && bank_find_erased(s_active_bank) == SLOT_NONE)) {
            s_active_bank = bank_of(s_ta_current);
        }
        p = slot_ptr(s_ta_current);
        for (i = 0u; i < SN_SAVE_RECORD_SIZE; ++i) {
            s_buf[i] = p[i];
        }
        sn_ta_save_unpack(s_buf, out);
    }
}

sn_u8 sn_ta_save_write(const SnTimeAttackSave *in) {
    u32 seq;

    if (!s_ta_ready || !in) {
        return 0u;
    }
    seq = s_ta_sequence + 1UL;
    sn_ta_save_pack(in, seq, s_buf);
    return journal_commit(1u, seq);
}

#endif /* !SN_HOST_TEST */
