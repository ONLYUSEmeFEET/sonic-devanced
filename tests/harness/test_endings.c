#include <stdio.h>
#include <string.h>
#include "sn_types.h"
#include "sn_player.h"
#include "sn_sfx.h"
#include "sn_menu_flow.h"
#include "sn_scenes.h"
#include "sa1_ending_gfx.h"

static int g_pass = 0;
static int g_fail = 0;

static void check(int cond, const char *name) {
    if (cond) {
        g_pass++;
        printf("  [PASS] %s\n", name);
    } else {
        g_fail++;
        printf("  [FAIL] %s\n", name);
    }
}

int main(void) {
    SnEndingState st;
    int f;
    int saw_swoop = 0;
    int saw_flyby = 0;
    int saw_emeralds = 0;
    int saw_sparkle = 0;
    int saw_vanish = 0;
    int saw_few_days = 0;
    int saw_true_tornado = 0;
    int saw_art_a0 = 0;
    int saw_art_a1 = 0;
    int saw_art_b_sepia = 0;
    int saw_finale = 0;
    int saw_credits_bgm = 0;
    sn_u8 c;

    printf("=== SA1 Normal Ending & True Ending State Machine Tests ===\n");

    /* 1. Asset VRAM & OAM budget sanity (per-character resident set in VRAM 256..438, <= 64 OAM) */
    check(END_SKY_TILE_COUNT <= 64u, "Ending sky BG fits within 64 SCR2 tiles");
    check(END_CLOUDS_TILE_COUNT <= 96u, "Ending clouds SCR1 fits within 96 tiles");
    for (c = 0u; c < (sn_u8)SN_CHAR_COUNT; ++c) {
        sn_u8 base = sn_ending_char_spr_base(c);
        sn_u8 pspr = (sn_ending_pilot_for_char(c) == (sn_u8)SN_CHAR_TAILS)
                         ? END_SPR_PILOT_TAILS
                         : END_SPR_PILOT_SONIC;
        sn_u16 res_vram = (sn_u16)g_end_spr_frame_count[END_SPR_TORNADO_0] +
                          (sn_u16)g_end_spr_frame_count[END_SPR_TORNADO_1] +
                          (sn_u16)g_end_spr_frame_count[END_SPR_CLOUD_XS] +
                          (sn_u16)g_end_spr_frame_count[pspr] +
                          (sn_u16)g_end_spr_frame_count[base + 0u] +
                          (sn_u16)g_end_spr_frame_count[base + 1u] +
                          (sn_u16)g_end_spr_frame_count[base + 2u];
        sn_u16 tmax = (g_end_spr_frame_count[END_SPR_TORNADO_0] > g_end_spr_frame_count[END_SPR_TORNADO_1])
                          ? (sn_u16)g_end_spr_frame_count[END_SPR_TORNADO_0]
                          : (sn_u16)g_end_spr_frame_count[END_SPR_TORNADO_1];
        sn_u16 cmax = (sn_u16)g_end_spr_frame_count[base + 0u];
        if ((sn_u16)g_end_spr_frame_count[base + 1u] > cmax) cmax = (sn_u16)g_end_spr_frame_count[base + 1u];
        if ((sn_u16)g_end_spr_frame_count[base + 2u] > cmax) cmax = (sn_u16)g_end_spr_frame_count[base + 2u];
        sn_u16 peak_oam = (sn_u16)(tmax + (sn_u16)g_end_spr_frame_count[pspr] +
                                   (sn_u16)g_end_spr_frame_count[END_SPR_CLOUD_XS] + cmax);
        check(res_vram <= 183u && peak_oam <= 64u,
              "Character resident ending sprites fit in VRAM 256..438 and 64-sprite OAM cap");
    }
    check(END_ART_A0_TILES <= 438u && END_ART_A1_TILES <= 438u && END_ART_B_TILES <= 438u,
          "Dual-plane SCR1+SCR2 SA1 ending illustrations fit within VRAM 1..438 (UI font 441..511 safe)");

    /* 2. Character parameterization (Sonic, Tails, Knuckles, Amy + invalid fallback) */
    check(sn_ending_pilot_for_char((sn_u8)SN_CHAR_SONIC) == (sn_u8)SN_CHAR_TAILS,
          "Sonic active -> Tails pilots Tornado");
    check(sn_ending_pilot_for_char((sn_u8)SN_CHAR_TAILS) == (sn_u8)SN_CHAR_SONIC,
          "Tails active -> Sonic pilots Tornado");
    check(sn_ending_pilot_for_char((sn_u8)SN_CHAR_KNUCKLES) == (sn_u8)SN_CHAR_SONIC,
          "Knuckles active -> Sonic pilots Tornado");
    check(sn_ending_pilot_for_char((sn_u8)SN_CHAR_AMY) == (sn_u8)SN_CHAR_SONIC,
          "Amy active -> Sonic pilots Tornado");

    for (c = 0u; c < (sn_u8)SN_CHAR_COUNT; ++c) {
        sn_u8 base = sn_ending_char_spr_base(c);
        check(base + 2u < END_SPR_COUNT &&
              g_end_spr_frame_count[base + 0u] > 0u &&
              g_end_spr_frame_count[base + 1u] > 0u &&
              g_end_spr_frame_count[base + 2u] > 0u,
              "Character has valid extracted fall0/fall1/wing ending sprites");
        sn_ending_start(&st, (sn_u8)SN_ENDING_NORMAL, c, 0x15u);
        check(st.active_char == c && st.pilot_char == sn_ending_pilot_for_char(c),
              "sn_ending_start preserves active_char and selects matching pilot");
    }
    sn_ending_start(&st, (sn_u8)SN_ENDING_NORMAL, 99u, 0x05u);
    check(st.active_char == (sn_u8)SN_CHAR_SONIC && st.pilot_char == (sn_u8)SN_CHAR_TAILS,
          "Out-of-range active_char safely falls back to Sonic with Tails pilot");
    check(strcmp(sn_ending_char_name((sn_u8)SN_CHAR_SONIC), "SONIC") == 0 &&
          strcmp(sn_ending_char_name((sn_u8)SN_CHAR_TAILS), "TAILS") == 0 &&
          strcmp(sn_ending_char_name((sn_u8)SN_CHAR_KNUCKLES), "KNUCKLES") == 0 &&
          strcmp(sn_ending_char_name((sn_u8)SN_CHAR_AMY), "AMY") == 0,
          "Character finale name strings match all 4 SA1 characters");

    /* 3. Normal Ending full automatic playback -> Emerald Prompt -> clean return to Title */
    sn_scene_reset_stats();
    sn_ending_start(&st, (sn_u8)SN_ENDING_NORMAL, (sn_u8)SN_CHAR_SONIC, 0x1Bu);
    check(st.kind == (sn_u8)SN_ENDING_NORMAL && st.phase == (sn_u8)SN_NEND_FALLING &&
          st.bgm_request == SN_BGM_ENDING_TORNADO && st.phase_changed == 1u &&
          st.emeralds_mask == 0x1Bu &&
          sn_scene_last_played() == SN_SCENE_FINAL_ZONE_CLEAR && sn_scene_play_count() == 1u,
          "Normal Ending starts in FALLING with MUS_CUTSCENE_TORNADO_RESCUE and records scene");

    for (f = 0; f < 600; ++f) {
        sn_ending_step(&st, 0u);
        if (st.phase == (sn_u8)SN_NEND_SWOOP_CATCH && st.tornado_vis && st.char_vis) {
            saw_swoop = 1;
        }
        if (st.phase == (sn_u8)SN_NEND_FLYBY && st.tornado_vis && st.char_vis &&
            st.char_pose == SN_END_POSE_WING) {
            saw_flyby = 1;
        }
        if (st.phase == (sn_u8)SN_NEND_EMERALDS) {
            saw_emeralds = 1;
            break;
        }
    }
    check(saw_swoop && saw_flyby && saw_emeralds && st.sky_scroll_y == 136u,
          "Normal Ending steps automatically through Falling -> Tornado Swoop -> Wing Flyby -> Emerald Prompt");

    /* Verify input lock on Normal Ending emerald prompt, then clean exit */
    sn_ending_step(&st, SN_IN_OPTION);
    check(st.done == 0u, "Normal Ending finale ignores button press during initial input lock");
    for (f = 0; f < (int)SN_END_FINALE_LOCK_FRAMES; ++f) {
        sn_ending_step(&st, 0u);
    }
    sn_ending_step(&st, SN_IN_B);
    check(st.done == 1u, "Normal Ending exits cleanly to Title Screen on button press after lock");

    /* 4. True Ending full automatic playback -> Space Sparkle -> Few Days -> Tornado -> ART_A/B -> Finale */
    sn_scene_reset_stats();
    sn_ending_start(&st, (sn_u8)SN_ENDING_TRUE, (sn_u8)SN_CHAR_SONIC, 0x7Fu);
    check(st.kind == (sn_u8)SN_ENDING_TRUE && st.phase == (sn_u8)SN_TEND_SPACE_SPARKLE &&
          st.bgm_request == SN_BGM_ENDING_DAYS && st.char_vis == 1u &&
          st.char_pose == SN_END_POSE_SUPER_HOVER &&
          sn_scene_last_played() == SN_SCENE_TRUE_ENDING && sn_scene_play_count() == 1u,
          "True Ending starts in SPACE_SPARKLE with MUS_CUTSCENE_A_FEW_DAYS_LATER and Super hover");

    for (f = 0; f < 1200; ++f) {
        sn_ending_step(&st, 0u);
        if (st.phase == (sn_u8)SN_TEND_SPACE_SPARKLE) {
            if (st.sparkle_vis) saw_sparkle = 1;
            if (st.phase_timer >= 140u && st.char_vis == 0u) saw_vanish = 1;
        } else if (st.phase == (sn_u8)SN_TEND_FEW_DAYS_CARD) {
            saw_few_days = 1;
        } else if (st.phase == (sn_u8)SN_TEND_TORNADO_FLYBY && st.tornado_vis && !st.char_vis) {
            saw_true_tornado = 1;
        } else if (st.phase == (sn_u8)SN_TEND_ART_A0) {
            saw_art_a0 = 1;
            if (st.bgm_request == SN_BGM_STAFF_CREDITS) saw_credits_bgm = 1;
        } else if (st.phase == (sn_u8)SN_TEND_ART_A1) {
            saw_art_a1 = 1;
        } else if (st.phase == (sn_u8)SN_TEND_ART_B_SEPIA) {
            saw_art_b_sepia = 1;
        } else if (st.phase == (sn_u8)SN_TEND_FINALE) {
            saw_finale = 1;
            break;
        }
    }
    check(saw_sparkle && saw_vanish, "True Ending Scene 1 shimmers Super Sonic into Sparkle B and vanishes");
    check(saw_few_days && saw_true_tornado,
          "True Ending Scene 2 displays A few days later card and Tornado cloud flyby");
    check(saw_art_a0 && saw_art_a1 && saw_art_b_sepia && saw_finale && saw_credits_bgm,
          "True Ending Scene 3 plays ART_A0 -> ART_A1 -> ART_B sepia -> full-color Finale with MUS_STAFF_CREDITS");

    /* Verify input lock on True Ending finale, then clean exit */
    sn_ending_step(&st, SN_IN_OPTION);
    check(st.done == 0u, "True Ending finale ignores press during initial lock");
    for (f = 0; f < (int)SN_END_FINALE_LOCK_FRAMES; ++f) {
        sn_ending_step(&st, 0u);
    }
    sn_ending_step(&st, SN_IN_OPTION);
    check(st.done == 1u, "True Ending finale exits cleanly to Title Screen on OPTION");

    /* 5. OPTION skip steps cleanly through True Ending phases after 15f debounce */
    sn_ending_start(&st, (sn_u8)SN_ENDING_TRUE, (sn_u8)SN_CHAR_TAILS, 0x7Fu);
    for (f = 0; f < 6; ++f) {
        int k;
        for (k = 0; k < (int)SN_END_SKIP_GUARD_FRAMES; ++k) {
            sn_ending_step(&st, 0u);
        }
        sn_ending_step(&st, SN_IN_OPTION);
    }
    check(st.phase == (sn_u8)SN_TEND_FINALE && st.active_char == (sn_u8)SN_CHAR_TAILS &&
          st.pilot_char == (sn_u8)SN_CHAR_SONIC,
          "OPTION skip steps cleanly through all True Ending phases for non-Sonic character");

    printf("Result: %d/%d passed\n", g_pass, g_pass + g_fail);
    return (g_fail == 0) ? 0 : 1;
}
