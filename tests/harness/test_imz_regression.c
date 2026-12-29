/*
 * test_imz_parity.c - Zone 4 (Ice Mountain) underwater physics, spring launch,
 * breath countdown, and ChaoExport128/ring_bank save contract regression test.
 */
#include <stdio.h>
#include <string.h>
#include "sn_act.h"
#include "sn_player.h"
#include "sn_entities.h"
#include "sn_boss_z4.h"
#include "sn_save_v2.h"
#include "nghz_act1_gfx.h"
#include "nghz_act1_entities.h"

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

    /* Submerge Sonic at y = water_level + 40 in open water (x = 3488 is real open water in IMZ1) */
    p.qWorldX = SN_Q(3488);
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

    /* Still alive at 1800 frames (retail '0' digit lasts 2s: 1740..1859); drowns at 1860 (31s) */
    p.qWorldY = SN_Q(act->water_level + 40);
    p.in_air = 0u;
    p.underwater = 1u;
    p.air_timer = 1799u;
    sn_player_step(&p, &tctx, 0u, 0u, NULL, NULL, 0u);
    CHECK(p.dead_timer == 0u && p.air_timer == 1800u,
          "Player stays alive at 1800 underwater frames during retail '0' countdown");
    p.air_timer = 1859u;
    sn_player_step(&p, &tctx, 0u, 0u, NULL, NULL, 0u);
    CHECK(p.dead_timer == 90u, "Reaching 1860 underwater frames (31s) triggers drowning");

    /* IMZ Moving Spring (IA 81) draws spring mounted on ice platform (PAL 4 spring + PAL 13 ice) */
    {
        SnEntityWorld w;
        sn_u16 ms_idx = 0xFFFFu;
        sn_u16 ii;
        sn_u8 saw_idle = 0u;
        sn_u8 saw_ext = 0u;
        sn_u8 has_pal4 = 0u;
        sn_u8 has_pal13 = 0u;
        sn_u16 c0 = g_nghz1_obj_frame_start[OBJ_SPR_IMZ_SPR_PLAT];
        sn_u8  cc = g_nghz1_obj_frame_count[OBJ_SPR_IMZ_SPR_PLAT];
        for (ii = 0u; ii < cc; ++ii) {
            if (g_nghz1_obj_cell_pal[c0 + ii] == 4u) has_pal4 = 1u;
            if (g_nghz1_obj_cell_pal[c0 + ii] == 13u) has_pal13 = 1u;
        }
        CHECK(cc > 0u && has_pal4 && has_pal13,
              "OBJ_SPR_IMZ_SPR_PLAT combines PAL 4 red spring and PAL 13 ice platform cells");

        for (ii = 0u; ii < act->ia_count; ++ii) {
            if (act->ia_type[ii] == SN_IA_MOVING_SPRING) {
                ms_idx = ii;
                break;
            }
        }
        CHECK(ms_idx != 0xFFFFu, "IMZ1 contains at least one SN_IA_MOVING_SPRING");
        if (ms_idx != 0xFFFFu) {
            sn_player_init(&p, &tctx, act->ia_x[ms_idx], (sn_s16)(act->ia_y[ms_idx] - 48));
            p.water_level = act->water_level;
            p.cam_x = (sn_s16)(act->ia_x[ms_idx] - 80);
            p.cam_y = (sn_s16)(act->ia_y[ms_idx] - 60);
            sn_entities_init(&w, act);
            sn_entities_begin_frame(&w);
            sn_entities_step(&w, &p, &tctx, 0u);
            for (ii = 0u; ii < w.draw_count; ++ii) {
                if (w.draw_objs[ii].spr_id == OBJ_SPR_IMZ_SPR_PLAT) saw_idle = 1u;
            }
            /* SA1 moving_spring.c sub_808B7A0: Coll_Player_Platform lands Sonic on the top (hb top -13)
             * first, then launches on the next frame. Drop in from above instead of spawning inside. */
            p.qWorldX = SN_Q(act->ia_x[ms_idx]);
            p.qWorldY = SN_Q(act->ia_y[ms_idx] - 13 - 14 + 1); /* feet 1 px into the top edge */
            p.in_air = 1u;
            p.qSpeedAirY = 0x0100;
            for (ii = 1u; ii <= 4u; ++ii) {
                sn_u16 di;
                sn_entities_begin_frame(&w);
                sn_entities_step(&w, &p, &tctx, (sn_u8)ii);
                for (di = 0u; di < w.draw_count; ++di) {
                    if (w.draw_objs[di].spr_id == OBJ_SPR_IMZ_SPR_PLAT_EX) saw_ext = 1u;
                }
            }
            CHECK(saw_idle && saw_ext,
                  "IMZ1 SN_IA_MOVING_SPRING draws OBJ_SPR_IMZ_SPR_PLAT idle and OBJ_SPR_IMZ_SPR_PLAT_EX on bounce");
        }
    }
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
    CHECK(rec[4] == SN_SAVE_VERSION_V4, "Packed record uses SNDV v4 version");
    CHECK(sn_save_v2_validate_record(rec) == 1u, "Packed SNDV v3 + CHAO record passes CRC16");

    sn_save_v2_unpack(rec, &s_out);
    CHECK(s_out.ring_bank == 12345UL, "ring_bank round-trips intact");
    CHECK(memcmp(s_out.chao_raw, s_in.chao_raw, SN_SAVE_CHAO_BYTES) == 0, "ChaoExport128 128B block round-trips identically");
    CHECK(s_out.chao_raw[0] == (sn_u8)'C' && s_out.chao_raw[0x07] == 0x02u && s_out.chao_raw[0x0B] == 105u, "Canonical ChaoExport128 offsets preserved");
    CHECK(s_out.garden_raw[8] == 2u && s_out.garden_raw[9] == 1u, "TcgGardenLocal counters preserved");
}

static void test_imz_slowing_snow_and_boss4(void) {
    const SnActDesc *act1 = sn_act_get(SN_ACT_IMZ_1);
    const SnActDesc *act2 = sn_act_get(SN_ACT_IMZ_2);
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    SnBossZ4 b4;
    SnBossScr2View v4;
    int f;
    sn_u8 saw_boss4_scr2 = 0u;
    sn_u8 saw_legacy_body_oam = 0u;
    sn_u8 saw_eggman_spr = 0u;
    sn_u8 i;

    /* 1. IMZ acts use dedicated algorithmic IMZ sprite palette, not NGHZ1 fallback */
    CHECK(act1->spr_pals == g_imz_spr_pals, "IMZ1 uses dedicated g_imz_spr_pals");
    CHECK(act2->spr_pals == g_imz_spr_pals, "IMZ2 uses dedicated g_imz_spr_pals");

    /* 2. Boss 4 Egg Spider init, spawn trigger at cam.x >= 8448, bounds, and real Z4 sprites */
    memset(&tctx, 0, sizeof(tctx));
    memset(&p, 0, sizeof(p));
    memset(&w, 0, sizeof(w));
    tctx.map = act2->coll_map;
    sn_div12_caches_clear(&tctx);
    sn_player_init(&p, &tctx, 8448, 1770);
    p.water_level = act2->water_level;
    sn_entities_init(&w, act2);
    sn_boss_z4_init(&b4, act2);

    /* Walk right across cam.x >= 8448 to trigger Boss 4 intro */
    for (f = 0; f < 160; ++f) {
        sn_entities_begin_frame(&w);
        sn_player_update_camera(&p, tctx.map);
        sn_entities_step(&w, &p, &tctx, (sn_u8)(f & 0xFFu));
        sn_boss_z4_step(&b4, &p, &w, act2);
        sn_boss_z4_get_scr2_view(&b4, &v4);
        if (v4.active == 1u && v4.boss_id == (sn_u8)SN_BOSS_SCR2_Z4 && v4.visible == 1u) {
            saw_boss4_scr2 = 1u;
        }
        sn_player_step_after_cam(&p, &tctx, SN_IN_RIGHT, 0u, NULL, NULL, 0u);
        for (i = 0u; i < w.draw_count; ++i) {
            sn_u16 sid = w.draw_objs[i].spr_id;
            if (sid == OBJ_SPR_BOSS4_BODY || sid == OBJ_SPR_BOSS4_WALK0 ||
                sid == OBJ_SPR_BOSS4_WALK1 || sid == OBJ_SPR_BOSS4_SHAKE) {
                saw_legacy_body_oam = 1u;
            }
            if (sid == OBJ_SPR_BOSS4_EGGMAN || sid == OBJ_SPR_BOSS4_EGG_LAUGH || sid == OBJ_SPR_BOSS4_EGG_HURT) {
                saw_eggman_spr = 1u;
            }
        }
    }
    CHECK(b4.state == SN_B4_INTRO, "Boss 4 spawns into SN_B4_INTRO when cam.x >= 8448");
    CHECK(p.cutscene_lock == 1u, "Boss 4 intro locks player input (MOVESTATE_IGNORE_INPUT)");
    CHECK(p.cam.pan_min_x == 8496 && p.cam.max_x == 8816, "Boss 4 sets SA1 Bosses_SetCamBounds X (8496..8816)");
    CHECK(saw_boss4_scr2 == 1u && saw_legacy_body_oam == 0u, "Boss 4 exposes active SCR2 Egg Spider chassis with 0 OAM body");
    CHECK(saw_eggman_spr == 1u, "Boss 4 emits real extracted Eggman cockpit sprite");
}

int main(void) {
    test_underwater_jump_and_spring();
    test_underwater_breath_and_drown();
    test_chao_export128_and_ring_bank_contract();
    test_imz_slowing_snow_and_boss4();
    if (g_fail > 0) {
        fprintf(stderr, "test_imz_parity: %d failure(s)\n", g_fail);
        return 1;
    }
    printf("test_imz_parity: PASS\n");
    return 0;
}
