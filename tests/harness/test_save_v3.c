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
    rec[5] = 4u;
    rec[6] = 0x03u;
    rec[7] = 0x07u;
    rec[8] = 1u;
    rec[10] = 42u; rec[11] = 0u;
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
    SnTimeAttackSave ta1, ta2;
    sn_u16 i;

    /* 1. Legacy v1 and v2 records must be rejected */
    build_legacy_record(SN_SAVE_VERSION_V1, rec);
    check(sn_save_v2_validate_record(rec) == 0u, "v1 record rejected");

    build_legacy_record(SN_SAVE_VERSION_V2, rec);
    check(sn_save_v2_validate_record(rec) == 0u, "v2 record rejected");

    /* 2. Full v3 record with OPTION flags packed in rec[0x08] bits 3..5 and untouched 0x18..0xFF TCG contract */
    sn_save_v2_defaults(&s1);
    s1.valid = 1u;
    s1.unlocked_act = 7u;
    s1.zone1_cleared = 1u;
    s1.zone2_cleared = 1u;
    s1.zone3_cleared = 1u;
    s1.zones_cleared_hi = 0x38u;
    s1.emeralds_mask = 0x55u;
    s1.act_emeralds_mask = 0x02A5u;
    s1.control_swap = 1u;
    s1.active_char = 2u;
    s1.difficulty_easy = 1u;
    s1.time_limit_off = 1u;
    s1.bgm_off = 1u;
    s1.best_time_act1 = 42u;
    s1.best_time_act2 = 63u;
    s1.best_time_sbz1 = 77u;
    s1.best_time_sbz2 = 88u;
    s1.best_time_cpz1 = 91u;
    s1.best_time_cpz2 = 104u;
    s1.ring_bank = 12345UL;
    s1.chao_flags = 0x05u;
    memcpy(s1.chao_raw, "SHADOW\0", 7);
    s1.chao_raw[7] = 0x05u;
    for (i = 8u; i < SN_SAVE_CHAO_BYTES; ++i) {
        s1.chao_raw[i] = (sn_u8)(i ^ 0xA5u);
    }
    for (i = 0u; i < SN_SAVE_GARDEN_BYTES; ++i) {
        s1.garden_raw[i] = (sn_u8)(i + 3u);
    }

    sn_save_v2_pack(&s1, 0x12345678UL, rec_v3);
    check(sn_save_v2_validate_record(rec_v3) == 1u, "v4 packed record validates");
    check(rec_v3[4] == SN_SAVE_VERSION_V4, "v4 version byte == 4");
    /* Verify v3 records also validate and unpack with 0 story loss (D13 migration) */
    {
        sn_u8 rec_legacy_v3[SN_SAVE_RECORD_SIZE];
        sn_u16 crc_v3;
        SnSaveData s_mig;
        memcpy(rec_legacy_v3, rec_v3, SN_SAVE_RECORD_SIZE);
        rec_legacy_v3[4] = SN_SAVE_VERSION_V3;
        crc_v3 = sn_save_v2_crc16(rec_legacy_v3, 252u);
        rec_legacy_v3[252] = (sn_u8)(crc_v3 & 0xFFu);
        rec_legacy_v3[253] = (sn_u8)(crc_v3 >> 8);
        check(sn_save_v2_validate_record(rec_legacy_v3) == 1u, "v3 legacy record validates for v3->v4 migration");
        sn_save_v2_unpack(rec_legacy_v3, &s_mig);
        check(s_mig.unlocked_act == 7u && s_mig.emeralds_mask == 0x55u &&
              s_mig.act_emeralds_mask == 0x02A5u && s_mig.ring_bank == 12345UL,
              "v3->v4 migration preserves 100% story progress + ring_bank");
    }
    check(rec_v3[0x08] == (1u | (2u << 1) | 0x08u | 0x10u | 0x20u),
          "v3 OPTION flags packed cleanly in rec[0x08] bits 3..5");
    check(rec_v3[0x16] == 0xA5u && rec_v3[0x17] == 0x02u, "v3 act_emeralds_mask LE at 0x16..0x17");
    check(rec_v3[0x1C] == 'C' && rec_v3[0x1D] == 'H' && rec_v3[0x1E] == 'A' && rec_v3[0x1F] == 'O',
          "v3 CHAO magic untouched at 0x1C..0x1F");

    sn_save_v2_unpack(rec_v3, &s2);
    check(s2.valid == 1u && s2.unlocked_act == 7u, "v3 valid + unlocked_act preserved");
    check(s2.zone1_cleared == 1u && s2.zone2_cleared == 1u && s2.zone3_cleared == 1u && s2.zones_cleared_hi == 0x38u,
          "v3 zone clear flags preserved");
    check(s2.emeralds_mask == 0x55u && s2.act_emeralds_mask == 0x02A5u, "v3 emeralds preserved");
    check(s2.control_swap == 1u && s2.active_char == 2u &&
          s2.difficulty_easy == 1u && s2.time_limit_off == 1u && s2.bgm_off == 1u,
          "v3 control_swap, active_char, difficulty_easy, time_limit_off, bgm_off preserved");
    check(s2.best_time_act1 == 42u && s2.best_time_cpz2 == 104u, "v3 best_times preserved");
    check(s2.ring_bank == 12345UL && s2.chao_flags == 0x05u, "v3 ring_bank + chao_flags preserved");
    check(memcmp(s2.chao_raw, s1.chao_raw, SN_SAVE_CHAO_BYTES) == 0, "v3 ChaoExport128 preserved");
    check(memcmp(s2.garden_raw, s1.garden_raw, SN_SAVE_GARDEN_BYTES) == 0, "v3 garden_raw preserved");

    /* 3. DELETE DATA wipe clears progression/options while preserving TCG CHAO + ring_bank */
    sn_save_v2_wipe_progression(&s2);
    check(s2.unlocked_act == 0u && s2.emeralds_mask == 0u && s2.act_emeralds_mask == 0u &&
          s2.difficulty_easy == 0u && s2.time_limit_off == 0u && s2.bgm_off == 0u,
          "wipe_progression resets progression and options");
    check(s2.ring_bank == 12345UL && s2.chao_flags == 0x05u &&
          memcmp(s2.chao_raw, s1.chao_raw, SN_SAVE_CHAO_BYTES) == 0 &&
          memcmp(s2.garden_raw, s1.garden_raw, SN_SAVE_GARDEN_BYTES) == 0,
          "wipe_progression preserves shared TCG ring_bank and CHAO payload 100% untouched");

    /* 4. Tampered v3 CRC must fail validation */
    memcpy(rec_bad, rec_v3, SN_SAVE_RECORD_SIZE);
    rec_bad[0x16] ^= 0x01u;
    check(sn_save_v2_validate_record(rec_bad) == 0u, "v3 tampered act_emeralds_mask fails CRC");

    /* 5. Sequence wrap-around check */
    check(sn_save_v2_seq_newer(0UL, 0xFFFFFFFFUL) == 1u, "seq 0 newer than 0xFFFFFFFF");
    check(sn_save_v2_seq_newer(0xFFFFFFFFUL, 0UL) == 0u, "seq 0xFFFFFFFF not newer than 0");
    check(sn_save_v2_seq_newer(5UL, 5UL) == 0u, "equal seq not newer");

    /* 6. SNTA v1 12-stage Time Attack record codec & personal best submit */
    sn_ta_save_defaults(&ta1);
    check(ta1.valid == 0u && ta1.best_secs[0] == SN_TA_TIME_UNSET && ta1.best_secs[11] == SN_TA_TIME_UNSET,
          "SNTA defaults start uncleared across all 12 stages");
    check(sn_ta_save_submit(&ta1, 0u, 52u, 37u) == 1u, "SNTA first submit Z1A1 sets personal best");
    check(sn_ta_save_submit(&ta1, 0u, 55u, 10u) == 0u, "SNTA slower submit rejected");
    check(sn_ta_save_submit(&ta1, 0u, 52u, 12u) == 1u, "SNTA faster centiseconds beats record");
    check(sn_ta_save_submit(&ta1, 11u, 148u, 95u) == 1u, "SNTA submit Z6A2 sets stage 11 best");
    check(sn_ta_save_submit(&ta1, 12u, 10u, 0u) == 0u, "SNTA rejects out-of-range stage >= 12");

    sn_ta_save_pack(&ta1, 42UL, rec);
    check(sn_ta_save_validate_record(rec) == 1u, "SNTA v1 packed record validates");
    sn_ta_save_unpack(rec, &ta2);
    check(ta2.valid == 1u && ta2.best_secs[0] == 52u && ta2.best_cs[0] == 12u &&
          ta2.best_secs[11] == 148u && ta2.best_cs[11] == 95u &&
          ta2.best_secs[5] == SN_TA_TIME_UNSET,
          "SNTA v1 unpack round-trips all 12 stage times cleanly");
    rec[6] ^= 0x01u;
    check(sn_ta_save_validate_record(rec) == 0u, "SNTA v1 tampered record fails CRC");

    /* 7. Phase 3.1 (TD-18): Starter egg defaults, ring_bank deposit clamp, untouched v3 auto-seed */
    sn_save_v2_defaults(&s1);
    check(s1.chao_flags == SN_SAVE_FLAG_EGG_PRESENT &&
          s1.garden_raw[SN_SAVE_GARDEN_EGG_COLOR] == 0u &&
          s1.garden_raw[SN_SAVE_GARDEN_EGG_TIMER] == 5u,
          "sn_save_v2_defaults seeds starter egg (0x04, egg_timer=5)");
    sn_save_v2_deposit_rings(&s1, 50u);
    check(s1.ring_bank == 50UL, "deposit_rings adds stage rings to ring_bank");
    s1.ring_bank = 99980UL;
    sn_save_v2_deposit_rings(&s1, 100u);
    check(s1.ring_bank == SN_SAVE_RING_BANK_MAX, "deposit_rings clamps ring_bank at 99999");

    /* Auto-seed untouched v3 save (chao_flags == 0 && all-zero garden_raw) */
    s1.chao_flags = 0u;
    memset(s1.garden_raw, 0, SN_SAVE_GARDEN_BYTES);
    check(sn_save_v2_seed_garden_if_untouched(&s1) == 1u &&
          s1.chao_flags == SN_SAVE_FLAG_EGG_PRESENT &&
          s1.garden_raw[SN_SAVE_GARDEN_EGG_TIMER] == 5u,
          "auto-seeds untouched v3 save on first garden entry");
    /* Do not re-seed if garden_raw has prior activity (e.g. Chao moved out) */
    s1.chao_flags = 0u;
    memset(s1.garden_raw, 0, SN_SAVE_GARDEN_BYTES);
    s1.garden_raw[15] = 0x5Bu; /* SHOP_INIT_MAGIC */
    check(sn_save_v2_seed_garden_if_untouched(&s1) == 0u && s1.chao_flags == 0u,
          "does not auto-seed previously visited empty garden");

    return g_fail ? 1 : 0;
}
