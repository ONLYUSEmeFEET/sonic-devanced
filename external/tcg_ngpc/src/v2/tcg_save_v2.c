/*
 * tcg_save_v2.c - Lifted EU save/load functions and NGPC 2-bank ping-pong
 * flash journal storing the verbatim 0x858-byte EU retail sector (Q7/Q20).
 * Verified against build/oracle/sa1eu_tcg.gba (Ghidra EU project sa1eu-tcg).
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 */
#include "tcg_save_v2.h"
#include "tcg_checksum.h"
#include "tcg_rng.h"
#include "tcg_host.h"
#include "tcg_main.h"

#ifdef TCG_EMBEDDED
extern u8 sn_tcg_embedded_journal_load(TcgCoreState *core);
extern u8 sn_tcg_embedded_journal_write(TcgCoreState *core);
#endif

/* ---- Internal NGPC 2-bank journal helpers (0 static staging BSS) ---- */

static u32 jrn_slot_offset(u8 slot) {
    if (slot < TCG_JRN_SLOTS_PER_BANK) {
        return TCG_JRN_BANK0_OFF + (u32)slot * (u32)TCG_JRN_RECORD_BYTES;
    }
    return TCG_JRN_BANK1_OFF + (u32)(slot - TCG_JRN_SLOTS_PER_BANK) * (u32)TCG_JRN_RECORD_BYTES;
}

static u32 jrn_bank_offset(u8 bank_idx) {
    return (bank_idx == 0u) ? TCG_JRN_BANK0_OFF : TCG_JRN_BANK1_OFF;
}

static u16 jrn_crc16_step(u16 crc, u8 byte_val) {
    u8 bit;
    crc = (u16)(crc ^ (u16)byte_val);
    for (bit = 0u; bit < 8u; ++bit) {
        if ((crc & 1u) != 0u) {
            crc = (u16)((crc >> 1) ^ 0x8408u);
        } else {
            crc = (u16)(crc >> 1);
        }
    }
    return crc;
}

/* Compute CRC-16/X-25 over header[0..11] + verbatim sector[0..0x857]. */
static u16 jrn_calc_record_crc(const u8 *hdr16, const u8 *sector) {
    u16 crc;
    u16 i;

    crc = 0xFFFFu;
    for (i = 0u; i < 12u; ++i) {
        crc = jrn_crc16_step(crc, hdr16[i]);
    }
    for (i = 0u; i < TCG_SAVE_SECTOR_BYTES; ++i) {
        crc = jrn_crc16_step(crc, sector[i]);
    }
    return (u16)((~crc) & 0xFFFFu);
}

static u8 jrn_region_erased(const TcgPlatformOps *ops, u32 off, u32 size) {
    u8 buf[64];
    u32 pos;
    u32 chunk;
    u32 i;

    pos = 0ul;
    while (pos < size) {
        chunk = size - pos;
        if (chunk > (u32)sizeof(buf)) {
            chunk = (u32)sizeof(buf);
        }
        ops->ngpc_flash_read(ops->user_ctx, off + pos, buf, chunk);
        for (i = 0ul; i < chunk; ++i) {
            if (buf[i] != 0xFFu) {
                return 0u;
            }
        }
        pos += chunk;
    }
    return 1u;
}

static u8 jrn_slot_valid(
    const TcgPlatformOps *ops,
    u8 slot,
    u8 *scratch_sector,
    u32 *out_seq
) {
    u8 hdr[TCG_JRN_HEADER_BYTES];
    u32 off;
    u16 ver;
    u16 pay_sz;
    u16 stored_crc;
    u16 calc_crc;
    u16 sec_magic;
    u16 sec_crc;
    u16 sec_calc;

    off = jrn_slot_offset(slot);
    ops->ngpc_flash_read(ops->user_ctx, off, hdr, (u32)TCG_JRN_HEADER_BYTES);

    if (hdr[0] != TCG_JRN_MAGIC_0 || hdr[1] != TCG_JRN_MAGIC_1 ||
        hdr[2] != TCG_JRN_MAGIC_2 || hdr[3] != TCG_JRN_MAGIC_3) {
        return 0u;
    }
    ver = tcg_rd_u16_le(hdr + 4u);
    pay_sz = tcg_rd_u16_le(hdr + 6u);
    if (ver != TCG_JRN_VERSION || pay_sz != TCG_SAVE_SECTOR_BYTES) {
        return 0u;
    }
    if (hdr[14] != TCG_JRN_TAG || hdr[15] != TCG_JRN_COMMIT) {
        return 0u;
    }

    ops->ngpc_flash_read(ops->user_ctx, off + (u32)TCG_JRN_HEADER_BYTES,
                         scratch_sector, (u32)TCG_SAVE_SECTOR_BYTES);

    stored_crc = tcg_rd_u16_le(hdr + 12u);
    calc_crc = jrn_calc_record_crc(hdr, scratch_sector);
    if (stored_crc != calc_crc) {
        return 0u;
    }

    /* Also verify the embedded verbatim EU 0x858 sector header & CRC-16 */
    sec_magic = tcg_rd_u16_le(scratch_sector + TCG_SAV_OFF_MAGIC);
    if (sec_magic != TCG_SAVE_MAGIC) {
        return 0u;
    }
    sec_crc = tcg_rd_u16_le(scratch_sector + TCG_SAV_OFF_CHECKSUM);
    sec_calc = tcg_v2_save_calc_checksum(scratch_sector + 2u, (long)TCG_SAVE_CRC_LEN);
    if (sec_crc != sec_calc) {
        return 0u;
    }

    if (out_seq != 0) {
        *out_seq = tcg_rd_u32_le(hdr + 8u);
    }
    return 1u;
}

/* Detect legacy v1.0 256-byte SNDV records in either 8 KiB flash bank. */
u8 tcg_save_v2_detect_v1_legacy(void) {
    const TcgPlatformOps *ops;
    u8 bank;
    u8 rec;
    u8 hdr[8];
    u8 tail[2];

    ops = tcg_host_get_ops();
    for (bank = 0u; bank < 2u; ++bank) {
        u32 base = jrn_bank_offset(bank);
        for (rec = 0u; rec < 32u; ++rec) {
            u32 off = base + ((u32)rec * 256ul);
            ops->ngpc_flash_read(ops->user_ctx, off, hdr, 8ul);
            if (hdr[0] == TCG_V1_MAGIC_0 && hdr[1] == TCG_V1_MAGIC_1 &&
                hdr[2] == TCG_V1_MAGIC_2 && hdr[3] == TCG_V1_MAGIC_3 &&
                hdr[4] >= 1u && hdr[4] <= 4u) {
                ops->ngpc_flash_read(ops->user_ctx, off + 254ul, tail, 2ul);
                if (tail[0] == TCG_JRN_TAG && tail[1] == TCG_JRN_COMMIT) {
                    return 1u;
                }
            }
        }
    }
    return 0u;
}

/*
 * Scan both 8 KiB NGPC flash banks for the newest valid TCG2 journal record.
 * If none exists and legacy v1.0 (or non-blank) data is present, automatically
 * erases both banks per Q7/Q20 and returns 0 (fresh garden).
 */
static u32 s_jrn_seq;

u8 tcg_save_v2_journal_load(TcgCoreState *core) {
#ifdef TCG_EMBEDDED
    return sn_tcg_embedded_journal_load(core);
#else
    const TcgPlatformOps *ops;
    u8 slot;
    u8 best_slot;
    u32 best_seq;
    u8 *sec_ptr;

    ops = tcg_host_get_ops();
    best_slot = TCG_JRN_SLOT_NONE;
    best_seq = 0ul;
    sec_ptr = &core->save_sector[0];
    core->journal.sequence = 0ul;
    core->journal.current_slot = TCG_JRN_SLOT_NONE;
    core->journal.legacy_erased = 0u;
    core->journal.ready = 1u;

    for (slot = 0u; slot < TCG_JRN_TOTAL_SLOTS; ++slot) {
        s_jrn_seq = 0ul;
        if (jrn_slot_valid(ops, slot, sec_ptr, &s_jrn_seq)) {
            if (best_slot == TCG_JRN_SLOT_NONE || s_jrn_seq > best_seq) {
                best_slot = slot;
                best_seq = s_jrn_seq;
            }
        }
    }

    if (best_slot != TCG_JRN_SLOT_NONE) {
        u32 off = jrn_slot_offset(best_slot) + (u32)TCG_JRN_HEADER_BYTES;
        ops->ngpc_flash_read(ops->user_ctx, off, core->save_sector, (u32)TCG_SAVE_SECTOR_BYTES);
        core->journal.current_slot = best_slot;
        core->journal.sequence = best_seq;
        core->save_slot = best_slot;
        core->save_count = tcg_rd_u32_le(core->save_sector + TCG_SAV_OFF_SAVE_COUNT);
        return 1u;
    }

    /* No valid v2 record found: detect & erase legacy v1.0 or dirty banks (Q7/Q20) */
    if (tcg_save_v2_detect_v1_legacy() != 0u ||
        !jrn_region_erased(ops, TCG_JRN_BANK0_OFF, TCG_JRN_BANK_BYTES) ||
        !jrn_region_erased(ops, TCG_JRN_BANK1_OFF, TCG_JRN_BANK_BYTES)) {
        (void)ops->ngpc_flash_erase_bank(ops->user_ctx, TCG_JRN_BANK0_OFF);
        (void)ops->ngpc_flash_erase_bank(ops->user_ctx, TCG_JRN_BANK1_OFF);
        core->journal.legacy_erased = 1u;
    }

    return 0u;
#endif
}

/*
 * Atomically commit core->save_sector (verbatim EU 0x858 B) to the next
 * erased NGPC ping-pong journal slot. Writes pages 1..8 first, then page 0
 * (containing magic + commit byte 0x00) LAST so power loss mid-write leaves
 * the previous valid slot intact.
 */
u8 tcg_save_v2_journal_write(TcgCoreState *core) {
#ifdef TCG_EMBEDDED
    return sn_tcg_embedded_journal_write(core);
#else
    const TcgPlatformOps *ops;
    u8 bank;
    u8 slot;
    u8 bank_end;
    u32 slot_off;
    u32 new_seq;
    u8 hdr[TCG_JRN_HEADER_BYTES];
    u8 page[TCG_JRN_PAGE_BYTES];
    u8 verify[TCG_JRN_PAGE_BYTES];
    u8 p;
    u16 i;
    u16 crc;

    ops = tcg_host_get_ops();

    if (core->journal.current_slot == TCG_JRN_SLOT_NONE) {
        bank = 0u;
        slot = 0u;
    } else {
        bank = (core->journal.current_slot < TCG_JRN_SLOTS_PER_BANK) ? 0u : 1u;
        slot = (u8)(core->journal.current_slot + 1u);
    }

    bank_end = (bank == 0u) ? TCG_JRN_SLOTS_PER_BANK : TCG_JRN_TOTAL_SLOTS;
    while (slot < bank_end &&
           !jrn_region_erased(ops, jrn_slot_offset(slot), TCG_JRN_RECORD_BYTES)) {
        slot = (u8)(slot + 1u);
    }

    if (slot >= bank_end) {
        u8 other_bank = (u8)(bank ^ 1u);
        u32 other_off = jrn_bank_offset(other_bank);
        if (!jrn_region_erased(ops, other_off, TCG_JRN_BANK_BYTES)) {
            if (!ops->ngpc_flash_erase_bank(ops->user_ctx, other_off)) {
                return 0u;
            }
        }
        slot = (other_bank == 0u) ? 0u : TCG_JRN_SLOTS_PER_BANK;
    }

    new_seq = core->journal.sequence + 1ul;
    hdr[0] = TCG_JRN_MAGIC_0;
    hdr[1] = TCG_JRN_MAGIC_1;
    hdr[2] = TCG_JRN_MAGIC_2;
    hdr[3] = TCG_JRN_MAGIC_3;
    tcg_wr_u16_le(hdr + 4u, TCG_JRN_VERSION);
    tcg_wr_u16_le(hdr + 6u, TCG_SAVE_SECTOR_BYTES);
    tcg_wr_u32_le(hdr + 8u, new_seq);
    crc = jrn_calc_record_crc(hdr, core->save_sector);
    tcg_wr_u16_le(hdr + 12u, crc);
    hdr[14] = TCG_JRN_TAG;
    hdr[15] = TCG_JRN_COMMIT;

    slot_off = jrn_slot_offset(slot);

    /* Write payload pages 1..8 first, then page 0 (atomic commit header) LAST */
    for (p = 1u; p < TCG_JRN_RECORD_PAGES; ++p) {
        u32 rec_base = (u32)p * (u32)TCG_JRN_PAGE_BYTES;
        for (i = 0u; i < TCG_JRN_PAGE_BYTES; ++i) {
            u32 rec_pos = rec_base + (u32)i;
            u32 sec_pos = rec_pos - (u32)TCG_JRN_HEADER_BYTES;
            if (sec_pos < (u32)TCG_SAVE_SECTOR_BYTES) {
                page[i] = core->save_sector[sec_pos];
            } else {
                page[i] = 0xFFu;
            }
        }
        if (!ops->ngpc_flash_write_page(ops->user_ctx, slot_off + rec_base, page)) {
            return 0u;
        }
        ops->ngpc_flash_read(ops->user_ctx, slot_off + rec_base, verify, (u32)TCG_JRN_PAGE_BYTES);
        for (i = 0u; i < TCG_JRN_PAGE_BYTES; ++i) {
            if (verify[i] != page[i]) {
                return 0u;
            }
        }
    }

    /* Page 0: 16-byte header + first 240 bytes of verbatim EU save sector */
    for (i = 0u; i < TCG_JRN_HEADER_BYTES; ++i) {
        page[i] = hdr[i];
    }
    for (i = TCG_JRN_HEADER_BYTES; i < TCG_JRN_PAGE_BYTES; ++i) {
        page[i] = core->save_sector[i - TCG_JRN_HEADER_BYTES];
    }
    if (!ops->ngpc_flash_write_page(ops->user_ctx, slot_off, page)) {
        return 0u;
    }
    ops->ngpc_flash_read(ops->user_ctx, slot_off, verify, (u32)TCG_JRN_PAGE_BYTES);
    for (i = 0u; i < TCG_JRN_PAGE_BYTES; ++i) {
        if (verify[i] != page[i]) {
            return 0u;
        }
    }

    core->journal.current_slot = slot;
    core->journal.sequence = new_seq;
    core->save_slot = slot;
    return 1u;
#endif
}

/* ---- Lifted EU retail save functions ---- */

/*
 * @va 0x020003C0
 * @status AB_PASS
 * EU InitNewGardenSave: zeroes save_sector[0x008..0x057], fills [0x058..0x069]
 * with 0xFF, initializes weed timer (+0x10) via RollGardenWeedTimer, and sets
 * rareEggCycle (+0x1C) to 0xFF.
 */
void tcg_v2_init_new_garden_save(TcgCoreState *core) {
    u16 i;
    u32 timer_val;

    for (i = 0u; i < 0x50u; ++i) {
        core->save_sector[0x08u + i] = 0u;
    }
    for (i = 0u; i < 0x12u; ++i) {
        core->save_sector[0x58u + i] = 0xFFu;
    }

    timer_val = tcg_v2_roll_garden_weed_timer(&core->rng_state);
    tcg_wr_u32_le(core->save_sector + TCG_SAV_OFF_WEED_TIMER, timer_val);
    core->save_sector[TCG_SAV_OFF_RARE_CYCLE] = 0xFFu;
}

/*
 * @va 0x0200025C
 * @status AB_PASS
 * EU LoadGameState: scans rotating save slots for the newest valid checksummed
 * 0x858 sector (or initializes a fresh garden with a normal egg at 0x58,0x68),
 * syncs ring delta from TinyChaoGardenConfig.score (clamped to 99,999), stores
 * big-endian rings (+0x64), and clears shopRareFlag (+0x68).
 */
void tcg_v2_load_game_state(TcgCoreState *core, u32 cfg_score) {
    const TcgPlatformOps *ops;
    u8 found_valid;
    u32 prev_score;
    u32 saved_rings;
    u32 live_rings;

    ops = tcg_host_get_ops();
    found_valid = 0u;

    if (core->ngpc_mode != 0u) {
        if (tcg_save_v2_journal_load(core) != 0u) {
            found_valid = 1u;
            tcg_v2_rng_seed(&core->rng_state,
                            tcg_rd_u32_le(core->save_sector + TCG_SAV_OFF_RNG_SEED));
        }
    } else {
        s8 best_slot;
        u32 best_count;
        u8 i;

        best_slot = (s8)-1;
        best_count = 0ul;

        for (i = 0u; i < TCG_SAVE_GBA_SLOTS; ++i) {
            u16 magic;
            u16 stored_crc;
            u16 calc_crc;

            ops->gba_flash_read(ops->user_ctx, (u16)(i + TCG_SAVE_GBA_FIRST_SEC),
                                0ul, core->save_sector, (u32)TCG_SAVE_SECTOR_BYTES);
            magic = tcg_rd_u16_le(core->save_sector + TCG_SAV_OFF_MAGIC);
            if (magic == TCG_SAVE_MAGIC) {
                calc_crc = tcg_v2_save_calc_checksum(core->save_sector + 2u,
                                                     (long)TCG_SAVE_CRC_LEN);
                stored_crc = tcg_rd_u16_le(core->save_sector + TCG_SAV_OFF_CHECKSUM);
                if (calc_crc == stored_crc) {
                    u32 cnt = tcg_rd_u32_le(core->save_sector + TCG_SAV_OFF_SAVE_COUNT);
                    if (best_slot < 0 || cnt > best_count) {
                        best_slot = (s8)i;
                        best_count = cnt;
                    }
                }
            }
        }

        if (best_slot >= 0) {
            found_valid = 1u;
            core->save_slot = (u8)best_slot;
            core->save_count = best_count;
            ops->gba_flash_read(ops->user_ctx,
                                (u16)(core->save_slot + TCG_SAVE_GBA_FIRST_SEC),
                                0ul, core->save_sector, (u32)TCG_SAVE_SECTOR_BYTES);
            tcg_v2_rng_seed(&core->rng_state,
                            tcg_rd_u32_le(core->save_sector + TCG_SAV_OFF_RNG_SEED));
        }
    }

    if (found_valid == 0u) {
        core->save_slot = 6u;
        core->save_count = 0ul;
        tcg_v2_init_new_garden_save(core);
        core->save_sector[TCG_SAV_OFF_EGG_STATE] = 0u;
        core->save_sector[TCG_SAV_OFF_EGG_X] = 0x58u;
        core->save_sector[TCG_SAV_OFF_EGG_Y] = 0x68u;
    }

    /* Ring delta sync against TinyChaoGardenConfig.score (unsigned compare) */
    prev_score = tcg_rd_u32_le(core->save_sector + TCG_SAV_OFF_PREV_SCORE);
    saved_rings = tcg_rd_u32_le(core->save_sector + TCG_SAV_OFF_RINGS);
    if (prev_score < cfg_score) {
        live_rings = saved_rings + (cfg_score - prev_score);
        if (live_rings > TCG_RING_MAX) {
            live_rings = TCG_RING_MAX;
        }
        core->rings = live_rings;
        tcg_wr_u32_le(core->save_sector + TCG_SAV_OFF_PREV_SCORE, cfg_score);
    } else {
        core->rings = saved_rings;
    }

    tcg_wr_u32_le(core->save_sector + TCG_SAV_OFF_RINGS_BE, tcg_bswap32(core->rings));
    core->save_sector[TCG_SAV_OFF_SHOP_RARE] = 0u;
}

/*
 * @va 0x02000404
 * @status AB_PASS
 * EU SaveGameState: updates magic, sequence, live rings, RNG seed, CRC-16,
 * quiesces audio, and commits to rotating flash slot (GBA 6 sectors or NGPC
 * 2-bank ping-pong journal).
 */
void tcg_v2_save_game_state(TcgCoreState *core) {
    const TcgPlatformOps *ops;
    u16 crc;

    ops = tcg_host_get_ops();

    tcg_wr_u16_le(core->save_sector + TCG_SAV_OFF_MAGIC, TCG_SAVE_MAGIC);
    core->save_count = (core->save_count + 1ul) & 0xFFFFFFFFul;
    tcg_wr_u32_le(core->save_sector + TCG_SAV_OFF_SAVE_COUNT, core->save_count);
    tcg_wr_u32_le(core->save_sector + TCG_SAV_OFF_RINGS, core->rings);
    tcg_wr_u32_le(core->save_sector + TCG_SAV_OFF_RNG_SEED,
                  tcg_v2_rng_get_state(&core->rng_state));
    crc = tcg_v2_save_calc_checksum(core->save_sector + 2u, (long)TCG_SAVE_CRC_LEN);
    tcg_wr_u16_le(core->save_sector + TCG_SAV_OFF_CHECKSUM, crc);

    m4aMPlayAllStop();
    m4aSoundMain();
    ops->vblank_wait(ops->user_ctx);
    m4aSoundVSyncOff();

    if (core->ngpc_mode != 0u) {
        (void)tcg_save_v2_journal_write(core);
    } else {
        u8 attempt;
        for (attempt = 0u; attempt < 5u; ++attempt) {
            u8 slot = (u8)((core->save_slot + 1u) & 0xFFu);
            if (slot > 5u) {
                slot = 0u;
            }
            core->save_slot = slot;
            if (ops->gba_flash_write_sector(ops->user_ctx,
                                            (u16)(slot + TCG_SAVE_GBA_FIRST_SEC),
                                            core->save_sector,
                                            (u32)TCG_SAVE_SECTOR_BYTES) == 0u) {
                break;
            }
        }
    }

    m4aSoundVSyncOn();
    ops->vblank_wait(ops->user_ctx);
}
