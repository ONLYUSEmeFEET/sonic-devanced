#include <stdio.h>
#include <string.h>
#include "sn_save_v2.h"
#include "sn_tcg_bridge.h"

static int g_fail = 0;

static void check(int cond, const char *name) {
    if (cond) {
        printf("[PASS] %s\n", name);
    } else {
        printf("[FAIL] %s\n", name);
        g_fail++;
    }
}

static sn_u32 rd32_le(const sn_u8 *p) {
    return (sn_u32)p[0] | ((sn_u32)p[1] << 8) | ((sn_u32)p[2] << 16) | ((sn_u32)p[3] << 24);
}

static sn_u32 rd32_be(const sn_u8 *p) {
    return ((sn_u32)p[0] << 24) | ((sn_u32)p[1] << 16) | ((sn_u32)p[2] << 8) | (sn_u32)p[3];
}

/* Simulate retail EU tcg_v2_load_game_state ring delta formula */
static sn_u32 simulate_tcg_enter_rings(sn_u8 *sector, sn_u32 sonic_ring_bank) {
    sn_u32 prev_score = rd32_le(sector + 0x008u);
    sn_u32 saved_rings = rd32_le(sector + 0x00Cu);
    sn_u32 live_rings = saved_rings;
    if (prev_score < sonic_ring_bank) {
        live_rings = saved_rings + (sonic_ring_bank - prev_score);
        if (live_rings > SN_SAVE_RING_BANK_MAX) {
            live_rings = SN_SAVE_RING_BANK_MAX;
        }
    }
    return live_rings;
}

int main(void) {
    sn_u8 sector[SN_TCG2_SECTOR_BYTES];
    sn_u8 hdr16[SN_TCG2_HEADER_BYTES];
    SnSaveData save;
    sn_u8 rec[SN_SAVE_RECORD_SIZE];
    sn_u32 live_rings;

    memset(sector, 0, sizeof(sector));
    sector[0x058] = 0xFFu; /* No Chao yet */
    sector[0x059] = 0x00u; /* Normal Egg present */

    /* 1. Sonic Act 1 clear earns 50 rings -> enters fresh TCG v2 */
    sn_save_v2_defaults(&save);
    save.valid = 1u;
    save.unlocked_act = 1u;
    sn_save_v2_deposit_rings(&save, 50u);
    live_rings = simulate_tcg_enter_rings(sector, save.ring_bank);
    check(live_rings == 50UL, "Act 1 50 rings transfer into fresh TCG v2");

    /* 2. Spend 40 rings in TCG Shop (50 -> 10), save TCG2 + SNDV v4 */
    live_rings = 10UL;
    sn_tcg_v2_prepare_sector_for_save(sector, live_rings);
    check(rd32_le(sector + 0x008u) == 10UL, "prepare_sector syncs prev_score == live_rings (10)");
    check(rd32_le(sector + 0x00Cu) == 10UL, "prepare_sector syncs LE rings == 10");
    check(rd32_be(sector + 0x064u) == 10UL, "prepare_sector syncs BE rings == 10");

    sn_tcg2_build_header(sector, 1UL, hdr16);
    check(sn_tcg2_validate_record(hdr16, sector) == 1u, "TCG2 header + verbatim EU 0x858 sector validate");

    sn_tcg_v2_sync_from_core(sector, live_rings, &save);
    check(save.ring_bank == 10UL, "sync_from_core updates Sonic ring_bank to 10");
    check(save.chao_flags == SN_SAVE_FLAG_EGG_PRESENT, "sync_from_core sets EGG_PRESENT when egg active");
    check(save.unlocked_act == 1u, "sync_from_core preserves Sonic Devanced story progress");

    /* 3. Earn 30 rings in Sonic Act 2 (10 -> 40), re-enter TCG v2 -> must be 40 (not 10!) */
    sn_save_v2_deposit_rings(&save, 30u);
    check(save.ring_bank == 40UL, "Act 2 deposit brings ring_bank to 40");
    live_rings = simulate_tcg_enter_rings(sector, save.ring_bank);
    check(live_rings == 40UL, "Act 2 30 rings transfer losslessly after prior TCG spending (10 + 30 = 40)");

    /* 4. Hatch Chao in TCG + win 25 rings in Matching (40 -> 65) + sync back to SNDV v4 */
    sector[0x058] = 0x00u; /* Chao alive */
    sector[0x059] = 0xFFu; /* Egg hatched */
    sector[0x06Au] = 35u;  /* 'C' in SA2 charset */
    sector[0x0D8u] = 0x02u; /* Child Chao */
    sector[0x130u] = 0x03u; /* Color 3 */
    live_rings = 65UL;
    sn_tcg_v2_prepare_sector_for_save(sector, live_rings);
    sn_tcg2_build_header(sector, 2UL, hdr16);
    check(sn_tcg2_validate_record(hdr16, sector) == 1u, "Hatched Chao TCG2 record validates");

    sn_tcg_v2_sync_from_core(sector, live_rings, &save);
    check(save.ring_bank == 65UL, "Minigame winnings sync back to Sonic ring_bank (65)");
    check(save.chao_flags == SN_SAVE_FLAG_CHAO_PRESENT, "Hatched Chao flips flags to CHAO_PRESENT");
    check(save.chao_raw[0x00u] == 35u && save.chao_raw[0x26u] == 0x02u && save.chao_raw[0x3Eu] == 0x03u,
          "Chao summary fields mirrored cleanly into SNDV v4 chao_raw");

    sn_save_v2_pack(&save, 99UL, rec);
    check(sn_save_v2_validate_record(rec) == 1u && rec[4] == SN_SAVE_VERSION_V4,
          "Synced SNDV v4 record validates with version 4");

    /* 5. Tampered TCG2 sector byte must fail validation */
    sector[0x130u] ^= 0x01u;
    check(sn_tcg2_validate_record(hdr16, sector) == 0u, "Tampered TCG2 sector fails CRC validation");

    return g_fail ? 1 : 0;
}
