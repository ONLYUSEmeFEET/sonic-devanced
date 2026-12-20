#include <stdio.h>
#include <string.h>
#include "sn_save_v2.h"

static int g_fail = 0;

static void check(int cond, const char *name) {
    if (cond) {
        printf("[PASS] %s\n", name);
    } else {
        printf("[FAIL] %s\n", name);
        g_fail++;
    }
}

static void build_legacy_record(sn_u8 version, sn_u8 *rec) {
    sn_u16 crc;
    memset(rec, 0x00, SN_SAVE_RECORD_SIZE);
    rec[0] = 'S'; rec[1] = 'N'; rec[2] = 'D'; rec[3] = 'V';
    rec[4] = version;
    rec[5] = 4u;    /* unlocked_act = CPZ1 */
    rec[6] = 0x03u; /* zone1 + zone2 cleared */
    rec[7] = 0x07u; /* 3 emeralds */
    rec[8] = 1u;    /* control_swap */
    rec[10] = 42u; rec[11] = 0u; /* best_time_act1 = 42 */
    rec[0x1C] = 'C'; rec[0x1D] = 'H'; rec[0x1E] = 'A'; rec[0x1F] = 'O';
    rec[248] = 0x01u; rec[249] = 0x00u; rec[250] = 0x00u; rec[251] = 0x00u;
    crc = sn_save_v2_crc16(rec, 252u);
    rec[252] = (sn_u8)(crc & 0xFFu);
    rec[253] = (sn_u8)(crc >> 8);
    rec[254] = SN_SAVE_TAG;
    rec[255] = SN_SAVE_COMMIT;
}

int main(void) {
    sn_u8 rec[SN_SAVE_RECORD_SIZE];
    sn_u8 rec_v3[SN_SAVE_RECORD_SIZE];
    sn_u8 rec_bad[SN_SAVE_RECORD_SIZE];
    SnSaveData s1, s2;
    sn_u16 i;

    /* 1. Legacy v1 and v2 records must be rejected */
    build_legacy_record(SN_SAVE_VERSION_V1, rec);
    check(sn_save_v2_validate_record(rec) == 0u, "v1 record rejected");

    build_legacy_record(SN_SAVE_VERSION_V2, rec);
    check(sn_save_v2_validate_record(rec) == 0u, "v2 record rejected");

    /* 2. Build a full v3 record and verify clean round-trip */
    sn_save_v2_defaults(&s1);
    s1.valid = 1u;
    s1.unlocked_act = 7u;
    s1.zone1_cleared = 1u;
    s1.zone2_cleared = 1u;
    s1.zone3_cleared = 1u;
    s1.zones_cleared_hi = 0x38u; /* zones 4, 5, 6 cleared bits */
    s1.emeralds_mask = 0x55u;
    s1.act_emeralds_mask = 0x02A5u; /* per-act emerald bitmask (LE at 0x16..0x17) */
    s1.control_swap = 1u;
    s1.active_char = 2u; /* Knuckles */
    s1.best_time_act1 = 42u;
    s1.best_time_act2 = 63u;
    s1.best_time_sbz1 = 77u;
    s1.best_time_sbz2 = 88u;
    s1.best_time_cpz1 = 91u;
    s1.best_time_cpz2 = 104u;
    s1.ring_bank = 12345UL;
    s1.chao_flags = 0x05u; /* CHAO_PRESENT | EGG_PRESENT */
    memcpy(s1.chao_raw, "SHADOW\0", 7);
    s1.chao_raw[7] = 0x05u;
    for (i = 8u; i < SN_SAVE_CHAO_BYTES; ++i) {
        s1.chao_raw[i] = (sn_u8)(i ^ 0xA5u);
    }
    for (i = 0u; i < SN_SAVE_GARDEN_BYTES; ++i) {
        s1.garden_raw[i] = (sn_u8)(i + 3u);
    }

    sn_save_v2_pack(&s1, 0x12345678UL, rec_v3);
    check(sn_save_v2_validate_record(rec_v3) == 1u, "v3 packed record validates");
    check(rec_v3[4] == SN_SAVE_VERSION_V3, "v3 version byte == 3");
    check(rec_v3[0x16] == 0xA5u && rec_v3[0x17] == 0x02u, "v3 act_emeralds_mask LE at 0x16..0x17");
    check(rec_v3[0x1C] == 'C' && rec_v3[0x1D] == 'H' && rec_v3[0x1E] == 'A' && rec_v3[0x1F] == 'O',
          "v3 CHAO magic at 0x1C..0x1F");

    sn_save_v2_unpack(rec_v3, &s2);
    check(s2.valid == 1u, "v3 valid flag set");
    check(s2.unlocked_act == 7u, "v3 unlocked_act preserved");
    check(s2.zone1_cleared == 1u && s2.zone2_cleared == 1u && s2.zone3_cleared == 1u,
          "v3 zones 1-3 cleared preserved");
    check(s2.zones_cleared_hi == 0x38u, "v3 zones_cleared_hi preserved");
    check(s2.emeralds_mask == 0x55u, "v3 emeralds_mask preserved");
    check(s2.act_emeralds_mask == 0x02A5u, "v3 act_emeralds_mask preserved");
    check(s2.control_swap == 1u && s2.active_char == 2u, "v3 control_swap + active_char preserved");
    check(s2.best_time_act1 == 42u && s2.best_time_cpz2 == 104u, "v3 best_times preserved");
    check(s2.ring_bank == 12345UL && s2.chao_flags == 0x05u, "v3 ring_bank + chao_flags preserved");
    check(memcmp(s2.chao_raw, s1.chao_raw, SN_SAVE_CHAO_BYTES) == 0, "v3 ChaoExport128 preserved");
    check(memcmp(s2.garden_raw, s1.garden_raw, SN_SAVE_GARDEN_BYTES) == 0, "v3 garden_raw preserved");

    /* 3. Tampered v3 CRC must fail validation */
    memcpy(rec_bad, rec_v3, SN_SAVE_RECORD_SIZE);
    rec_bad[0x16] ^= 0x01u;
    check(sn_save_v2_validate_record(rec_bad) == 0u, "v3 tampered act_emeralds_mask fails CRC");

    /* 4. Sequence wrap-around check (0xFFFFFFFF -> 0 is newer; equal is not newer) */
    check(sn_save_v2_seq_newer(0UL, 0xFFFFFFFFUL) == 1u, "seq 0 newer than 0xFFFFFFFF");
    check(sn_save_v2_seq_newer(0xFFFFFFFFUL, 0UL) == 0u, "seq 0xFFFFFFFF not newer than 0");
    check(sn_save_v2_seq_newer(5UL, 5UL) == 0u, "equal seq not newer");

    return g_fail ? 1 : 0;
}
