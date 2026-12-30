#ifndef SN_SAVE_V2_H
#define SN_SAVE_V2_H

#include "../core/sn_types.h"

/*
 * Unified 256-byte 2-bank journal Flash Save ("SNDV" v3 + embedded "CHAO").
 *
 * Shared binary layout contract with tcg_ngpc/include/tcg_api.h and chao-bridge/ngpc_tcg.py:
 *   0x00..0x03 : "SNDV"
 *   0x04       : version (3; v1 and v2 records are rejected)
 *   0x05..0x15 : Sonic Devanced main-game progression (17 bytes)
 *   0x16..0x17 : act_emeralds_mask (u16 LE, per-act emerald awarded bitmask)
 *   0x18..0x1B : ring_bank (u32 LE, 0..99999)
 *   0x1C..0x1F : "CHAO"
 *   0x20       : chao_flags (bit 0=CHAO_PRESENT, bit 1=EXPORT_PENDING, bit 2=EGG_PRESENT)
 *   0x21..0xA0 : ChaoExport128 (128 bytes, preserved across Devanced saves)
 *   0xA1..0xF7 : garden_local (87 bytes, preserved across Devanced saves)
 *   0xF8..0xFB : save_seq (u32 LE, wrap-aware monotonic)
 *   0xFC..0xFD : crc16 (u16 LE, CRC-16-CCITT init=0xFFFF over 0x00..0xFB)
 *   0xFE       : tag (0x4A)
 *   0xFF       : commit (0x00)
 */

#define SN_SAVE_RECORD_SIZE  256u
#define SN_SAVE_VERSION_V1   1u
#define SN_SAVE_VERSION_V2   2u
#define SN_SAVE_VERSION_V3   3u
#define SN_SAVE_VERSION_V4   4u
#define SN_SAVE_TAG          0x4Au
#define SN_SAVE_COMMIT       0x00u
#define SN_SAVE_CHAO_BYTES        128u
#define SN_SAVE_GARDEN_BYTES      87u
#define SN_SAVE_RING_BANK_MAX     99999UL
#define SN_SAVE_FLAG_CHAO_PRESENT 0x01u
#define SN_SAVE_FLAG_EXPORT_PEND  0x02u
#define SN_SAVE_FLAG_EGG_PRESENT  0x04u
#define SN_SAVE_GARDEN_EGG_COLOR  5u
#define SN_SAVE_GARDEN_EGG_TIMER  6u

/* Dedicated 12-stage Time Attack flash record ("SNTA" v1, co-located in F16_B32/B33 journal) */
#define SN_TA_STAGE_COUNT    12u  /* Z1A1..Z6A2 */
#define SN_TA_VERSION_V1     1u
#define SN_TA_TIME_UNSET     0xFFFFu

/* Verbatim Tiny Chao Garden v2 EU save record ("TCG2" v2, 9 x 256 B pages = 2,304 B,
 * co-located in the same F16_B32/B33 2-bank ping-pong journal with SNDV and SNTA). */
#define SN_TCG2_SECTOR_BYTES 0x0858u /* 2,136 B verbatim EU retail save sector */
#define SN_TCG2_CRC_LEN      0x0856u /* CRC-16/X-25 over sector[2..0x857] */
#define SN_TCG2_EU_MAGIC     0x0817u /* EU retail magic at sector[2..3] */
#define SN_TCG2_HEADER_BYTES 16u
#define SN_TCG2_RECORD_PAGES 9u      /* 9 x 256 B = 2,304 B */
#define SN_TCG2_VERSION_V2   2u

typedef struct SnSaveData {
    sn_u8  valid;           /* 1 if loaded from flash */
    sn_u8  unlocked_act;    /* 0..13 (Zones 1..7) */
    sn_u8  zone1_cleared;   /* 1 if Zone 1 boss defeated */
    sn_u8  zone2_cleared;   /* 1 if Zone 2 boss defeated */
    sn_u8  zone3_cleared;   /* 1 if Zone 3 boss defeated */
    sn_u8  zones_cleared_hi;/* bits 3..6 reserved for Zones 4..7 */
    sn_u8  emeralds_mask;   /* bits 0..6 = Chaos Emeralds (Sonic) */
    sn_u8  control_swap;    /* rec[0x08] bit 0: 0=B-Jump, 1=A-Jump */
    sn_u8  active_char;     /* rec[0x08] bits 1..2: 0=Sonic, 1=Tails, 2=Knuckles, 3=Amy */
    sn_u8  difficulty_easy; /* rec[0x08] bit 3: 0=Normal, 1=Easy */
    sn_u8  time_limit_off;  /* rec[0x08] bit 4: 0=Time Limit ON, 1=OFF */
    sn_u8  bgm_off;         /* rec[0x08] bit 5: 0=BGM ON, 1=OFF */
    sn_u8  char_emeralds[3];/* reserved emerald bitmasks for Tails/Knuckles/Amy */
    sn_u16 best_time_act1;  /* seconds, 0xFFFF = not cleared */
    sn_u16 best_time_act2;
    sn_u16 best_time_sbz1;
    sn_u16 best_time_sbz2;
    sn_u16 best_time_cpz1;
    sn_u16 best_time_cpz2;
    sn_u16 act_emeralds_mask; /* per-act emerald awarded bitmask (0x16..0x17 LE) */

    /* Shared Tiny Chao Garden payload (preserved atomically in v3 records) */
    sn_u32 ring_bank;
    sn_u8  chao_flags;
    sn_u8  chao_raw[SN_SAVE_CHAO_BYTES];
    sn_u8  garden_raw[SN_SAVE_GARDEN_BYTES];
} SnSaveData;

typedef struct SnTimeAttackSave {
    sn_u8  valid;
    sn_u16 best_secs[SN_TA_STAGE_COUNT]; /* 0..600s, SN_TA_TIME_UNSET = uncleared */
    sn_u8  best_cs[SN_TA_STAGE_COUNT];   /* 0..99 centiseconds */
} SnTimeAttackSave;

/* Pure record codec helpers (shared with host unit tests) */
sn_u16 sn_save_v2_crc16(const sn_u8 *buf, sn_u16 len);
sn_u8  sn_save_v2_seq_newer(sn_u32 seq, sn_u32 cur_seq);
sn_u8  sn_save_v2_validate_record(const sn_u8 *rec);
void   sn_save_v2_defaults(SnSaveData *out);
void   sn_save_v2_wipe_progression(SnSaveData *s);
void   sn_save_v2_deposit_rings(SnSaveData *s, sn_u16 rings);
sn_u8  sn_save_v2_seed_garden_if_untouched(SnSaveData *s);
void   sn_save_v2_unpack(const sn_u8 *rec, SnSaveData *out);
void   sn_save_v2_pack(const SnSaveData *in, sn_u32 seq, sn_u8 *out_rec);

/* Pure SNTA v1 Time Attack record codec helpers */
void   sn_ta_save_defaults(SnTimeAttackSave *out);
sn_u8  sn_ta_save_validate_record(const sn_u8 *rec);
void   sn_ta_save_unpack(const sn_u8 *rec, SnTimeAttackSave *out);
void   sn_ta_save_pack(const SnTimeAttackSave *in, sn_u32 seq, sn_u8 *out_rec);
sn_u8  sn_ta_save_submit(SnTimeAttackSave *ta, sn_u8 act_index, sn_u16 secs, sn_u8 cs);

/* Pure TCG2 v2 verbatim EU sector record codec helpers */
sn_u16 sn_tcg2_crc16_x25_step(sn_u16 crc, sn_u8 byte_val);
sn_u16 sn_tcg2_calc_sector_crc(const sn_u8 *sector);
sn_u16 sn_tcg2_calc_record_crc(const sn_u8 *hdr12, const sn_u8 *sector);
sn_u8  sn_tcg2_validate_record(const sn_u8 *hdr16, const sn_u8 *sector);
void   sn_tcg2_build_header(const sn_u8 *sector, sn_u32 seq, sn_u8 *out_hdr16);

/* Hardware flash journal API (NGPC cartridge) */
void  sn_save_v2_init(SnSaveData *out);
sn_u8 sn_save_v2_write(const SnSaveData *in);
sn_u8 sn_save_v2_is_ready(void);
sn_u8 sn_save_v2_is_busy(void);
void  sn_ta_save_init(SnTimeAttackSave *out);
sn_u8 sn_ta_save_write(const SnTimeAttackSave *in);
sn_u8 sn_tcg2_save_load(sn_u8 *out_sector, sn_u32 *out_seq, sn_u8 *out_slot);
sn_u8 sn_tcg2_save_write(const sn_u8 *sector, sn_u32 *io_seq, sn_u8 *io_slot);

#endif /* SN_SAVE_V2_H */
