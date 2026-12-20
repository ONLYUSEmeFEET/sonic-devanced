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

int main(void) {
    sn_u8 rec[SN_SAVE_RECORD_SIZE];
    sn_u8 rec2[SN_SAVE_RECORD_SIZE];
    SnSaveData s1, s2;
    sn_u16 crc;

    /* 1. Build a legacy v1 SNDV record and verify migration to v2 */
    memset(rec, 0xFF, sizeof(rec));
    rec[0] = 'S'; rec[1] = 'N'; rec[2] = 'D'; rec[3] = 'V';
    rec[4] = 1u;
    rec[5] = 4u;    /* unlocked_act = CPZ1 */
    rec[6] = 0x03u; /* zone1 + zone2 cleared */
    rec[7] = 0x07u; /* 3 emeralds */
    rec[8] = 1u;    /* control_swap */
    rec[10] = 42u; rec[11] = 0u; /* best_time_act1 = 42 */
    rec[248] = 0xFFu; rec[249] = 0xFFu; rec[250] = 0xFFu; rec[251] = 0xFFu;
    crc = sn_save_v2_crc16(rec, 252u);
    rec[252] = (sn_u8)(crc & 0xFFu);
    rec[253] = (sn_u8)(crc >> 8);
    rec[254] = SN_SAVE_TAG;
    rec[255] = SN_SAVE_COMMIT;

    check(sn_save_v2_validate_record(rec) == 1u, "v1 record validates");
    sn_save_v2_unpack(rec, &s1);
    check(s1.valid == 1u && s1.unlocked_act == 4u && s1.zone1_cleared == 1u && s1.zone2_cleared == 1u,
          "v1 main_game unpacked");
    check(s1.emeralds_mask == 0x07u && s1.control_swap == 1u && s1.best_time_act1 == 42u,
          "v1 emeralds/swap/best_time unpacked");
    check(s1.ring_bank == 0UL && s1.chao_flags == 0u, "v1 defaults empty Chao section");

    /* 2. Add Chao data, save as v2, then update main-game progress and verify Chao survives */
    s1.ring_bank = 12345UL;
    s1.chao_flags = 0x01u;
    memcpy(s1.chao_raw, "SHADOW\0", 7);
    s1.chao_raw[7] = 0x05u; /* Neutral/Normal */
    s1.garden_raw[0] = 3u;  /* 3 swim fruits */
    s1.zone3_cleared = 1u;
    s1.active_char = 2u;    /* Knuckles */

    sn_save_v2_pack(&s1, 0UL, rec2);
    check(sn_save_v2_validate_record(rec2) == 1u, "v2 packed record validates");
    check(rec2[4] == SN_SAVE_VERSION_V2 && rec2[0x1C] == 'C' && rec2[0x1F] == 'O', "v2 header + CHAO magic");

    sn_save_v2_unpack(rec2, &s2);
    check(s2.ring_bank == 12345UL && s2.chao_flags == 0x01u, "v2 ring_bank + chao_flags preserved");
    check(memcmp(s2.chao_raw, "SHADOW\0", 7) == 0 && s2.chao_raw[7] == 0x05u, "v2 ChaoExport128 preserved");
    check(s2.garden_raw[0] == 3u, "v2 garden_local preserved");
    check(s2.zone3_cleared == 1u && s2.active_char == 2u, "v2 zone3 + active_char preserved");

    /* 3. Sequence wrap-around check (0xFFFFFFFF -> 0 is newer; equal is not newer) */
    check(sn_save_v2_seq_newer(0UL, 0xFFFFFFFFUL) == 1u, "seq 0 newer than 0xFFFFFFFF");
    check(sn_save_v2_seq_newer(0xFFFFFFFFUL, 0UL) == 0u, "seq 0xFFFFFFFF not newer than 0");
    check(sn_save_v2_seq_newer(5UL, 5UL) == 0u, "equal seq not newer");

    return g_fail ? 1 : 0;
}
