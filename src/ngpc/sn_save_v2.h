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
#define SN_SAVE_TAG          0x4Au
#define SN_SAVE_COMMIT       0x00u
#define SN_SAVE_CHAO_BYTES   128u
#define SN_SAVE_GARDEN_BYTES 87u

typedef struct SnSaveData {
    sn_u8  valid;           /* 1 if loaded from flash */
    sn_u8  unlocked_act;    /* 0..13 (Zones 1..7) */
    sn_u8  zone1_cleared;   /* 1 if Zone 1 boss defeated */
    sn_u8  zone2_cleared;   /* 1 if Zone 2 boss defeated */
    sn_u8  zone3_cleared;   /* 1 if Zone 3 boss defeated */
    sn_u8  zones_cleared_hi;/* bits 3..6 reserved for Zones 4..7 */
    sn_u8  emeralds_mask;   /* bits 0..6 = Chaos Emeralds (Sonic) */
    sn_u8  control_swap;    /* 0 = B-Jump/A-Attack, 1 = A-Jump/B-Attack */
    sn_u8  active_char;     /* 0=Sonic, 1=Tails, 2=Knuckles, 3=Amy */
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

/* Pure record codec helpers (shared with host unit tests) */
sn_u16 sn_save_v2_crc16(const sn_u8 *buf, sn_u16 len);
sn_u8  sn_save_v2_seq_newer(sn_u32 seq, sn_u32 cur_seq);
sn_u8  sn_save_v2_validate_record(const sn_u8 *rec);
void   sn_save_v2_defaults(SnSaveData *out);
void   sn_save_v2_unpack(const sn_u8 *rec, SnSaveData *out);
void   sn_save_v2_pack(const SnSaveData *in, sn_u32 seq, sn_u8 *out_rec);

/* Hardware flash journal API (NGPC cartridge) */
void  sn_save_v2_init(SnSaveData *out);
sn_u8 sn_save_v2_write(const SnSaveData *in);
sn_u8 sn_save_v2_is_ready(void);

#endif /* SN_SAVE_V2_H */
