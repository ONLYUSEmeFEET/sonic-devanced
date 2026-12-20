/*
 * test_imz_parity.c - Zone 4 (Ice Mountain) underwater physics, spring launch,
 * breath countdown, and ChaoExport128/ring_bank save contract regression test.
 */
#include <stdio.h>
#include <string.h>
#include "sn_act.h"
#include "sn_player.h"
#include "sn_entities.h"
#include "sn_save_v2.h"

static int g_fail = 0;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (line %d)\n", (msg), __LINE__); \
        g_fail++; \
    } \
} while (0)

static void test_underwater_jump_and_spring(void) {
    const SnActDesc *act = sn_act_get(SN_ACT_IMZ_1);
    SnTerrainCtx tctx;
    SnPlayerState p;
    int f;
    sn_s16 peak_y;

    CHECK(act->water_level == 1546, "IMZ1 water_level == 1546");

    memset(&tctx, 0, sizeof(tctx));
    memset(&p, 0, sizeof(p));
    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);
    sn_player_init(&p, &tctx, act->spawn_x, act->spawn_y);
    p.water_level = act->water_level;

    /* Submerge Sonic at y = water_level + 40 in open water */
    p.qWorldX = SN_Q(500);
    p.qWorldY = SN_Q(act->water_level + 40);
    p.in_air = 0u;
    p.qSpeedGround = 0;
    p.qSpeedAirX = 0;
    p.qSpeedAirY = 0;

    /* 1. Manual underwater jump uses retail -0x02A0 on takeoff frame, then 0x000C gravity */
    sn_player_step(&p, &tctx, SN_IN_B, SN_IN_B, NULL, NULL, 0u);
    CHECK(p.underwater == 1u, "Sonic enters underwater state below water_level");
    CHECK(p.in_air == 1u, "Manual underwater jump enters air");
    CHECK(p.qSpeedAirY == -0x02A0, "Retail SA1 underwater jump (-0x02A0) on takeoff frame");
    sn_player_step(&p, &tctx, SN_IN_B, 0u, NULL, NULL, 0u);
    CHECK(p.qSpeedAirY == (-0x02A0 + 0x000C), "Retail SA1 underwater jump (-0x02A0) + gravity (0x000C)");

    /* 2. Underwater spring launch must NOT be clamped to -0x0380 and must clear water surface */
    p.qWorldY = SN_Q(act->water_level + 40);
    p.qSpeedAirY = -0x0780;
    p.qSpeedAirX = 0;
    p.in_air = 1u;
    p.jumping = 0u;
    p.spring_state = 1u;
    p.underwater = 1u;

    sn_player_step(&p, &tctx, 0u, 0u, NULL, NULL, 0u);
    CHECK(p.qSpeedAirY == (-0x0780 + 0x000C), "Underwater spring velocity is uncapped (not clamped to -0x0380)");

    peak_y = (sn_s16)(p.qWorldY >> 8);
    for (f = 0; f < 30; ++f) {
        sn_player_step(&p, &tctx, 0u, 0u, NULL, NULL, 0u);
        if ((sn_s16)(p.qWorldY >> 8) < peak_y) {
            peak_y = (sn_s16)(p.qWorldY >> 8);
        }
    }
    CHECK(peak_y < (sn_s16)(act->water_level - 40), "Underwater spring launches Sonic well above water_level");
}

static void test_underwater_breath_and_drown(void) {
    const SnActDesc *act = sn_act_get(SN_ACT_IMZ_1);
    SnTerrainCtx tctx;
    SnPlayerState p;
    int f;

    memset(&tctx, 0, sizeof(tctx));
    memset(&p, 0, sizeof(p));
    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);
    sn_player_init(&p, &tctx, act->spawn_x, act->spawn_y);
    p.water_level = act->water_level;

    p.qWorldX = SN_Q(500);
    p.qWorldY = SN_Q(act->water_level + 40);
    p.in_air = 0u;

    for (f = 0; f < 100; ++f) {
        p.qWorldY = SN_Q(act->water_level + 40);
        p.in_air = 0u;
        sn_player_step(&p, &tctx, 0u, 0u, NULL, NULL, 0u);
    }
    CHECK(p.air_timer == 100u, "air_timer increments every frame underwater");

    /* Surfacing resets air_timer */
    p.qWorldY = SN_Q(act->water_level - 20);
    p.in_air = 0u;
    sn_player_step(&p, &tctx, 0u, 0u, NULL, NULL, 0u);
    CHECK(p.underwater == 0u && p.air_timer == 0u, "Surfacing clears underwater and air_timer");

    /* Reaching 1800 frames underwater triggers drowning */
    p.qWorldY = SN_Q(act->water_level + 40);
    p.in_air = 0u;
    p.underwater = 1u;
    p.air_timer = 1799u;
    sn_player_step(&p, &tctx, 0u, 0u, NULL, NULL, 0u);
    CHECK(p.dead_timer == 90u, "Reaching 1800 underwater frames triggers drowning");
}

static void test_chao_export128_and_ring_bank_contract(void) {
    SnSaveData s_in, s_out;
    sn_u8 rec[SN_SAVE_RECORD_SIZE];

    sn_save_v2_defaults(&s_in);
    s_in.valid = 1u;
    s_in.ring_bank = 12345UL;
    s_in.chao_flags = 1u;
    /* Canonical TcgChaoExport128 offsets (tcg_ngpc/include/tcg_api.h) */
    s_in.chao_raw[0] = (sn_u8)'C';
    s_in.chao_raw[1] = (sn_u8)'H';
    s_in.chao_raw[2] = (sn_u8)'A';
    s_in.chao_raw[3] = (sn_u8)'O';
    s_in.chao_raw[0x07] = 0x02u; /* Child Chao */
    s_in.chao_raw[0x09] = 0x00u; /* TCG_ORIGIN_NGPC */
    s_in.chao_raw[0x0B] = 105u;  /* happiness */
    s_in.chao_raw[0x0C] = 60u;   /* belly */
    s_in.chao_raw[0x0D] = 3u;    /* swim_lvl */
    s_in.garden_raw[8]  = 2u;    /* total_feeds */
    s_in.garden_raw[9]  = 1u;    /* total_pets */

    sn_save_v2_pack(&s_in, 7UL, rec);
    CHECK(rec[4] == SN_SAVE_VERSION_V3, "Packed record uses SNDV v3 version");
    CHECK(sn_save_v2_validate_record(rec) == 1u, "Packed SNDV v3 + CHAO record passes CRC16");

    sn_save_v2_unpack(rec, &s_out);
    CHECK(s_out.ring_bank == 12345UL, "ring_bank round-trips intact");
    CHECK(memcmp(s_out.chao_raw, s_in.chao_raw, SN_SAVE_CHAO_BYTES) == 0, "ChaoExport128 128B block round-trips identically");
    CHECK(s_out.chao_raw[0] == (sn_u8)'C' && s_out.chao_raw[0x07] == 0x02u && s_out.chao_raw[0x0B] == 105u, "Canonical ChaoExport128 offsets preserved");
    CHECK(s_out.garden_raw[8] == 2u && s_out.garden_raw[9] == 1u, "TcgGardenLocal counters preserved");
}

int main(void) {
    test_underwater_jump_and_spring();
    test_underwater_breath_and_drown();
    test_chao_export128_and_ring_bank_contract();
    if (g_fail > 0) {
        fprintf(stderr, "test_imz_parity: %d failure(s)\n", g_fail);
        return 1;
    }
    printf("test_imz_parity: PASS\n");
    return 0;
}
