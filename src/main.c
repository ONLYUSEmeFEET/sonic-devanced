/*
 * Sonic Devanced - Neo Geo Pocket Color Native Port
 *
 * Playable Zones 1 to 5 in 160x120 LetterBox framing (DV-002):
 *   - Terrain collision (src/core/sn_terrain.c; device gate verified)
 *   - Multi-act data-driven engine (src/core/sn_act.c)
 *   - Z80 T6W28 PSG sound effects driver (src/audio/sn_sfx.c)
 *   - Boss fights in Act 2 arenas (src/core/sn_boss_z1..z5.c)
 *   - SonicN-order SCR2 menus (DV-003, DV-005), Pause, Act Clear, SNDV v3 Save
 *   - DV-008+ cutscene slot hooks and Moon Zone unlock gate (src/ngpc/sn_scenes.c)
 */

#include "../build/sn_build_config.h"
#include "hw/ngpc_regs.h"
#include "audio/sn_sfx.h"
#include "core/sn_terrain.h"
#include "core/sn_act.h"
#include "core/sn_player.h"
#include "core/sn_entities.h"
#include "core/sn_boss_z1.h"
#include "core/sn_boss_z2.h"
#include "core/sn_boss_z3.h"
#include "core/sn_boss_z4.h"
#include "core/sn_boss_z5.h"
#include "core/sn_boss_z6.h"
#include "core/sn_boss_z7.h"
#include "core/sn_boss_xtra.h"
#include "core/sn_boss_scr2.h"
#include "ngpc/k2ge_stream.h"
#include "ngpc/spr_render.h"
#include "ngpc/ui_overlay.h"
#include "ngpc/sn_menu_flow.h"
#include "ngpc/sn_scenes.h"
#include "ngpc/sn_save_v2.h"
#include "ngpc/sn_tcg_bridge.h"
#include "ngpc/sn_trace_runner.h"
#include "../build/gen_assets/zone_parallax_bg.h"

/* --------------------------------------------------------------------------
 * Cartridge header (must remain the first constants in the first object)
 * -------------------------------------------------------------------------- */
extern void sn_crt0_start(void);
typedef void (*Entry)(void);

const char  cart_licensed[28] = " LICENSED BY SNK CORPORATION";
const Entry cart_entry        = sn_crt0_start;
const short cart_id           = 0;
const short cart_system       = 0x1000;          /* 0x10 = NGPC color mode */
const char  cart_title[12]    = "SONIC DEVANC";  /* exactly 12 characters  */
const long  cart_reserved[4]  = { 0, 0, 0, 0 };

/* --------------------------------------------------------------------------
 * Game states
 * -------------------------------------------------------------------------- */
#define STATE_MENU        0u
#define STATE_PLAYING     1u
#define STATE_PAUSED      2u
#define STATE_ACT_CLEAR   3u
#define STATE_GAME_OVER   4u
#define STATE_STAGE_INTRO 5u
#define STATE_ENDING      6u

/* --------------------------------------------------------------------------
 * Global state (kept compact inside 11 KiB NGPC user RAM, zero .data)
 * -------------------------------------------------------------------------- */
static volatile u8     g_vblank_flag;
static volatile u8     g_vblank_ticks;
static volatile u8     g_vblank_ras;
static volatile u8     g_power_off_req;
static volatile u32    g_vblank_count;

typedef union SnBossUnion {
    SnBossZ1   z1;
    SnBossZ2   z2;
    SnBossZ3   z3;
    SnBossZ4   z4;
    SnBossZ5   z5;
    SnBossZ6   z6;
    SnBossZ7   z7;
    SnBossXtra xtra;
} SnBossUnion;

/* Gameplay-only structs overlaid with Tiny Chao Garden v2 via sn_ram_overlay.asm */
typedef struct SnMainOverlay {
    SnTerrainCtx  terrain;
    SnPlayerState player;
    SnViewCam     view_cam;
    SnEntityWorld world;
    SnBossUnion   boss;
    SnEndingState ending;
} SnMainOverlay;

extern SnMainOverlay   g_sn_main_overlay;
typedef char           sn_chk_main_overlay_sz[(sizeof(SnMainOverlay) <= 3200u) ? 1 : -1];

#define g_terrain      (g_sn_main_overlay.terrain)
#define g_player       (g_sn_main_overlay.player)
#define g_view_cam     (g_sn_main_overlay.view_cam)
#define g_world        (g_sn_main_overlay.world)
#define g_boss         (g_sn_main_overlay.boss)
#define g_ending       (g_sn_main_overlay.ending)
#define g_boss1        (g_boss.z1)
#define g_boss2        (g_boss.z2)
#define g_boss3        (g_boss.z3)
#define g_boss4        (g_boss.z4)
#define g_boss5        (g_boss.z5)
#define g_boss6        (g_boss.z6)
#define g_boss7        (g_boss.z7)
#define g_boss_xtra    (g_boss.xtra)
static SnSaveData      g_save;
static SnTimeAttackSave g_ta_save;
static SnMenuFlow      g_menu;
static const SnActDesc *g_cur_act;
static SnBossScr2View  g_boss_scr2_view;
static sn_u8           g_state;
static sn_u8           g_act_idx;
static sn_u8           g_clear_started;
static sn_u8           g_clear_delay;
static sn_u8           g_clear_saved;
static sn_u16          g_act_banked_rings;
static sn_u8           g_in_shutdown;
static sn_u8           g_z4_cavern_loaded;
static sn_u8           g_invinc_bgm_active;
static sn_u16          g_respawn_rings;
static sn_u8           g_time_attack;
static sn_u8           g_ta_new_record;
static sn_u8           g_ta_clear_cs;
static sn_u8           g_intro_timer;
static sn_u8           g_intro_act;
static sn_u8           g_menu_scr1_mode; /* 0=clear, 1=title, 2=char_select */
static sn_u32          g_keep_score;
static sn_u32          g_keep_next1up;
static sn_u8           g_keep_lives;
static sn_u8           g_keep_carry;

static const sn_u8 k_sub_to_cs[60] = {
     0u,  2u,  3u,  5u,  7u,  8u, 10u, 12u, 13u, 15u,
    17u, 18u, 20u, 22u, 23u, 25u, 27u, 28u, 30u, 32u,
    33u, 35u, 37u, 38u, 40u, 42u, 43u, 45u, 47u, 48u,
    50u, 52u, 53u, 55u, 57u, 58u, 60u, 62u, 63u, 65u,
    67u, 68u, 70u, 72u, 73u, 75u, 77u, 78u, 80u, 82u,
    83u, 85u, 87u, 88u, 90u, 92u, 93u, 95u, 97u, 98u
};
#if SN_DEBUG_BUILD
static sn_u8           g_perf_hud;
static sn_u8           g_perf_win;
static sn_u16          g_perf_peak_ras;
static sn_u8           g_perf_peak_vb;
static sn_u16          g_perf_dp, g_perf_de, g_perf_ds, g_perf_dk;

static sn_u16 ras_now(void)
{
    sn_u8 vb1;
    sn_u8 vb2;
    sn_u8 r;
    sn_u8 vbl;
    sn_u16 s;
    do {
        vb1 = g_vblank_ticks;
        r   = HW_RAS_V;
        vb2 = g_vblank_ticks;
    } while (vb1 != vb2);
    vbl = g_vblank_ras;
    if (vbl >= 199u) {
        vbl = (sn_u8)(VIEW_WIN_Y + VIEW_WIN_H);
    }
    s = (r >= vbl) ? (sn_u16)(r - vbl) : (sn_u16)(r + (sn_u8)(199u - vbl));
    return (sn_u16)(s + (sn_u16)vb1 * 199u);
}
#endif

/* --------------------------------------------------------------------------
 * BIOS calls & power-off flush
 * -------------------------------------------------------------------------- */
#if !SN_TRACE_BUILD && !SN_FPS_SOAK_BUILD
static void save_progress_on_clear(void);
static void bank_unbanked_rings_and_emeralds(void);
#endif

static void bios_shutdown(void)
{
    __asm(" di");
    HW_WATCHDOG = WATCHDOG_CLEAR;
    /* Clear HW_USR_SHUTDOWN so BIOS VBlank (0xFF2173) cannot hard-kill the CPU
     * via swi 1 mid-flash-write if ngpc_flash_write_chip_bios re-enables IRQs. */
    HW_USR_SHUTDOWN = 0u;
    HW_SOUNDCPU_CTRL = Z80_STOP;
#if !SN_TRACE_BUILD && !SN_FPS_SOAK_BUILD
    if (g_in_shutdown == 0u && sn_save_v2_is_ready() && !sn_save_v2_is_busy()) {
        g_in_shutdown = 1u;
        if (g_state == STATE_PLAYING || g_state == STATE_PAUSED) {
            if (g_player.act_cleared && !g_clear_saved) {
                if (g_time_attack) {
                    bank_unbanked_rings_and_emeralds();
                    if (g_act_idx < SN_TA_STAGE_COUNT) {
                        sn_u8 cs = (g_player.timer_sub < 60u) ? k_sub_to_cs[g_player.timer_sub] : 0u;
                        if (sn_ta_save_submit(&g_ta_save, g_act_idx, g_player.timer_secs, cs)) {
                            sn_ta_save_write(&g_ta_save);
                        }
                    }
                    g_clear_saved = 1u;
                } else {
                    save_progress_on_clear();
                }
            } else if (!g_time_attack && !g_player.dead_timer && !g_player.game_over) {
                bank_unbanked_rings_and_emeralds();
            }
        }
    }
#endif
    __asm(" di");
    HW_WATCHDOG = WATCHDOG_CLEAR;
    __asm(" ld ra3,3");
    __asm(" ld rw3,0");            /* VECT_SHUTDOWN */
    __asm(" swi 1");
    for (;;) {
        HW_WATCHDOG = WATCHDOG_CLEAR;
    }
}

#if !SN_TRACE_BUILD && !SN_FPS_SOAK_BUILD
static void bios_load_sysfont(void)
{
    HW_WATCHDOG = WATCHDOG_CLEAR;
    __asm(" ld ra3,3");
    __asm(" ld rw3,5");            /* VECT_SYSFONTSET */
    __asm(" swi 1");
}

static void mono_print_line(u8 x, u8 y, const char *s)
{
    volatile u16 *dst = HW_SCR1_MAP + (u16)y * SCR_MAP_W + x;
    while (*s) {
        *dst++ = (u16)(u8)(*s++);
    }
}
#endif

/* --------------------------------------------------------------------------
 * Interrupt handlers
 * -------------------------------------------------------------------------- */
void __interrupt isr_none(void)
{
}

void __interrupt isr_vblank(void)
{
    HW_WATCHDOG = WATCHDOG_CLEAR;
    g_vblank_ras = HW_RAS_V;
    if (HW_USR_SHUTDOWN) {
        g_power_off_req = 1u;
    }
    g_vblank_flag = 1u;
    g_vblank_count = g_vblank_count + 1UL;
    if (g_vblank_ticks < 9u) {
        g_vblank_ticks++;
    }
}

static void wait_vblank(void)
{
    g_vblank_flag = 0u;
    while (!g_vblank_flag) {
    }
    if (g_power_off_req || HW_USR_SHUTDOWN) {
        bios_shutdown();
    }
}

#define TITLE_BACKDROP_COLOR 0x0400u /* DV-007 title override */

static void play_bgm_checked(sn_u8 bgm_id)
{
    /* Delegate gating to sn_sfx.c so s_pending_bgm tracks the active cue even while muted */
    sn_bgm_play(bgm_id);
}

static void play_menu_sfx(sn_u8 sfx_event)
{
    if (sfx_event == (sn_u8)SN_MENU_SFX_MOVE || sfx_event == (sn_u8)SN_MENU_SFX_BACK) {
        sn_sfx_play(SN_SFX_MENU_MOVE);
    } else if (sfx_event == (sn_u8)SN_MENU_SFX_SELECT) {
        sn_sfx_play(SN_SFX_MENU_SELECT);
    } else if (sfx_event == (sn_u8)SN_MENU_SFX_REJECT) {
        sn_sfx_play(SN_SFX_BOSS_HIT);
    }
}

static void sync_menu_from_save(void)
{
    sn_u8 moon_open = sn_moon_zone_is_unlocked(g_save.emeralds_mask, g_save.zones_cleared_hi);
    sn_menu_flow_sync_save(
        &g_menu,
        g_save.valid ? g_save.unlocked_act : 0u,
        moon_open,
        g_save.control_swap,
        g_save.difficulty_easy,
        g_save.time_limit_off,
        (sn_u8)(!g_save.bgm_off)
    );
}

static void refresh_menu_visuals(sn_u8 blink_on)
{
    sn_u16 bg_col = TITLE_BACKDROP_COLOR;
    sn_u8 want_scr1 = 0u;
    if (g_menu.screen == (sn_u8)SN_MENU_TITLE) {
        want_scr1 = 1u;
    } else if (g_menu.screen == (sn_u8)SN_MENU_MAIN || g_menu.screen == (sn_u8)SN_MENU_TA_LOBBY) {
        /* Bright emerald-green backdrop behind open Sonic strip so nose and outlines pop */
        bg_col = 0x05A3u;
    } else if (g_menu.screen == (sn_u8)SN_MENU_CHAR_SELECT) {
        /* Bright airy sky-blue backdrop behind open sprite strip so black noses/eyes/outlines pop */
        bg_col = 0x0FD9u;
    }
#if SN_DEBUG_BUILD
    if (g_menu.screen == (sn_u8)SN_MENU_DEBUG_SELECT) {
        bg_col = sn_act_get(sn_menu_zone_act1(g_menu.debug_zone))->bg_color;
    }
#endif
    if (want_scr1 != g_menu_scr1_mode) {
        if (want_scr1 == 1u) {
            spr_render_hide_all();
            k2ge_stream_load_title_splash();
        } else {
            k2ge_stream_clear_scr1();
            HW_PAL_BG[0] = bg_col;
        }
        g_menu_scr1_mode = want_scr1;
    } else if (want_scr1 != 1u) {
        HW_PAL_BG[0] = bg_col;
    }
    ui_overlay_draw_menu(&g_menu, g_save.emeralds_mask, g_save.act_emeralds_mask, &g_ta_save, blink_on);
}

static void enter_menu(SnMenuScreen screen)
{
    g_state = STATE_MENU;
    g_player.is_super = 0u;
    g_keep_carry = 0u;
    spr_render_set_super(0u);
    spr_render_set_char((sn_u8)SN_CHAR_SONIC);
    sync_menu_from_save();
    sn_menu_flow_enter_screen(&g_menu, screen);
    if (screen != SN_MENU_COURSE_SELECT) {
        g_time_attack = 0u;
    }
    play_bgm_checked(SN_BGM_TITLE);
    wait_vblank();
    HW_WIN_W = 0u;
    HW_WIN_H = 0u;
    HW_WIN_Y = 0u;
    HW_SPR_OFS_Y = 0u;
    g_menu_scr1_mode = 0xFFu;
    spr_render_hide_all();
    k2ge_stream_boss_scr2_unload();
    ui_overlay_clear();
    refresh_menu_visuals(1u);
    if (g_menu.screen == (sn_u8)SN_MENU_MAIN || g_menu.screen == (sn_u8)SN_MENU_TA_LOBBY) {
        spr_render_title_sonic(80, 50, SN_FRAME_IDLE, 0u);
    } else if (g_menu.screen == (sn_u8)SN_MENU_CHAR_SELECT) {
        spr_render_title_char(80, 48, g_menu.char_cursor, SN_FRAME_RUN0, 0u);
    }
    sn_sfx_update();
    wait_vblank();
    HW_WIN_W = SCREEN_W;
    HW_WIN_H = SCREEN_H;
}

static void enter_stage_intro(sn_u8 act_index)
{
    const SnActDesc *act = sn_act_get(act_index);
    g_state = STATE_STAGE_INTRO;
    g_intro_act = (act_index < SN_ACT_COUNT) ? act_index : 0u;
    g_intro_timer = 90u;
    wait_vblank();
    HW_WIN_W = 0u;
    HW_WIN_H = 0u;
    HW_WIN_Y = 0u;
    HW_SPR_OFS_Y = 0u;
    HW_PAL_BG[0] = act->bg_color;
    spr_render_hide_all();
    k2ge_stream_boss_scr2_unload();
    k2ge_stream_load_stage_intro_banner(g_intro_act);
    ui_overlay_draw_stage_intro(g_intro_act, g_time_attack);
    sn_sfx_update();
    wait_vblank();
    HW_WIN_W = SCREEN_W;
    HW_WIN_H = SCREEN_H;
}

static void apply_ending_phase_visuals(void)
{
    sn_u8 kind = g_ending.kind;
    sn_u8 phase = g_ending.phase;

    if (kind == (sn_u8)SN_ENDING_NORMAL) {
        if (phase == (sn_u8)SN_NEND_SWOOP_CATCH || phase == (sn_u8)SN_NEND_FLYBY) {
            return; /* Sky BG and sprites already resident */
        }
        wait_vblank();
        HW_WIN_W = 0u;
        HW_WIN_H = 0u;
        HW_WIN_Y = VIEW_WIN_Y;
        HW_SPR_OFS_Y = VIEW_WIN_Y;
        if (phase == (sn_u8)SN_NEND_FALLING) {
            ui_overlay_clear();
            k2ge_stream_load_ending_sky();
            spr_render_ending_load_sky(g_ending.active_char, g_ending.pilot_char);
            spr_render_ending_frame(&g_ending);
        } else {
            spr_render_hide_all();
            k2ge_stream_clear_scr1();
            HW_PAL_BG[0] = TITLE_BACKDROP_COLOR;
            ui_overlay_draw_ending_emeralds(g_ending.active_char, g_ending.emeralds_mask, g_ending.blink_on);
        }
        sn_sfx_update();
        wait_vblank();
        HW_WIN_W = SCREEN_W;
        HW_WIN_H = VIEW_WIN_H;
        return;
    }

    if (phase == (sn_u8)SN_TEND_FINALE) {
        /* Seamless sepia -> full-color reveal + crisp SCR2 finale card */
        wait_vblank();
        spr_render_hide_all();
        k2ge_stream_ending_art_b_reveal_color();
        k2ge_stream_clear_scr1_rows(12u, 3u);
        ui_overlay_draw_true_ending_finale(g_ending.active_char, g_ending.blink_on);
        sn_sfx_update();
        return;
    }

    wait_vblank();
    HW_WIN_W = 0u;
    HW_WIN_H = 0u;
    HW_WIN_Y = VIEW_WIN_Y;
    HW_SPR_OFS_Y = VIEW_WIN_Y;
    if (phase == (sn_u8)SN_TEND_SPACE_SPARKLE) {
        ui_overlay_clear();
        k2ge_stream_load_ending_space();
        spr_render_ending_load_space();
        spr_render_ending_frame(&g_ending);
    } else if (phase == (sn_u8)SN_TEND_FEW_DAYS_CARD) {
        spr_render_hide_all();
        k2ge_stream_load_ending_few_days();
    } else if (phase == (sn_u8)SN_TEND_TORNADO_FLYBY) {
        ui_overlay_clear();
        k2ge_stream_load_ending_sky();
        spr_render_ending_load_sky(g_ending.active_char, g_ending.pilot_char);
        spr_render_ending_frame(&g_ending);
    } else if (phase == (sn_u8)SN_TEND_ART_A0) {
        spr_render_hide_all();
        k2ge_stream_load_ending_art(0u);
    } else if (phase == (sn_u8)SN_TEND_ART_A1) {
        spr_render_hide_all();
        k2ge_stream_load_ending_art(1u);
    } else {
        spr_render_hide_all();
        k2ge_stream_load_ending_art(2u);
    }
    sn_sfx_update();
    wait_vblank();
    HW_WIN_W = SCREEN_W;
    HW_WIN_H = VIEW_WIN_H;
}

static void enter_ending(sn_u8 kind)
{
    g_state = STATE_ENDING;
    g_keep_carry = 0u;
    g_player.is_super = 0u;
    spr_render_set_super(0u);
    sn_ending_start(&g_ending, kind, g_save.active_char, g_save.emeralds_mask);
    if (g_ending.bgm_request != SN_BGM_NONE) {
        sn_bgm_restart(g_ending.bgm_request);
    }
    apply_ending_phase_visuals();
}

static void step_active_boss(void)
{
    if (g_cur_act->act_index == SN_ACT_Z7_1) {
        sn_boss_z7_step(&g_boss7, &g_player, &g_world, g_cur_act, &g_terrain);
    } else if (g_cur_act->zone_id == SN_ZONE_Z6) {
        sn_boss_z6_step(&g_boss6, &g_player, &g_world, g_cur_act);
    } else if (g_cur_act->zone_id == SN_ZONE_AIZ) {
        sn_boss_z5_step(&g_boss5, &g_player, &g_world, g_cur_act);
    } else if (g_cur_act->zone_id == SN_ZONE_IMZ) {
        sn_boss_z4_step(&g_boss4, &g_player, &g_world, g_cur_act);
    } else if (g_cur_act->zone_id == SN_ZONE_CPZ) {
        sn_boss_z3_step(&g_boss3, &g_player, &g_world, g_cur_act);
    } else if (g_cur_act->zone_id == SN_ZONE_SBZ) {
        sn_boss_z2_step(&g_boss2, &g_player, &g_world, g_cur_act);
    } else {
        sn_boss_z1_step(&g_boss1, &g_player, &g_world, g_cur_act);
    }
}

static sn_u8 erz_bg_id_for_phase(sn_u8 phase)
{
    if (phase == 1u) return SN_BG_Z6_ERZ_SUNSET;
    if (phase == 2u) return SN_BG_Z6_ERZ_CLOUDS;
    if (phase >= 3u) return SN_BG_Z6_ERZ_SPACE;
    return SN_BG_Z6_ERZ_LAUNCH;
}

static sn_u8 erz_phase_from_state(sn_u8 boss_idx, sn_u8 erz_state)
{
    if (boss_idx == 0u) return 0u;
    if (boss_idx == 1u) return (erz_state == 1u) ? 0u : 1u;
    if (boss_idx == 2u) return (erz_state == 0u) ? 2u : 1u;
    return (erz_state == 0u) ? 3u : 2u;
}

static sn_u8 parallax_id_for_act(const SnActDesc *act)
{
    if (act->act_index == SN_ACT_SBZ_1) {
        return g_z4_cavern_loaded ? SN_BG_Z2_SBZ2 : SN_ZONE_SBZ;
    }
    if (act->act_index == SN_ACT_SBZ_2) return SN_BG_Z2_SBZ2;
    if (act->act_index == SN_ACT_IMZ_1 || act->act_index == SN_ACT_IMZ_2) {
        return g_z4_cavern_loaded ? SN_BG_Z4_IMZ_CAVERN : SN_ZONE_IMZ;
    }
    if (act->act_index == SN_ACT_Z7_1) return SN_BG_Z7_XZONE;
    if (act->act_index == SN_ACT_Z7_2) return SN_BG_Z7_MOON;
    if (act->act_index == SN_ACT_Z6_1) return erz_bg_id_for_phase(g_z4_cavern_loaded);
    if (act->act_index == SN_ACT_Z6_2) return SN_BG_Z6_CAZ;
    return act->zone_id;
}

#define SN_BOSS_MAY_USE_SCR2(act, b1, b2, b3, b4, b6, b7) \
    (g_k2ge_boss_scr2_id != (sn_u8)SN_BOSS_SCR2_NONE || \
     (((act)->act_index == SN_ACT_Z7_1) ? ((b7)->active_boss != 0u) : \
      ((act)->zone_id == SN_ZONE_Z6)    ? ((b6)->state != 0u) : \
      ((act)->zone_id == SN_ZONE_IMZ)   ? ((b4)->state != 0u) : \
      ((act)->zone_id == SN_ZONE_CPZ)   ? ((b3)->state != 0u) : \
      ((act)->zone_id == SN_ZONE_SBZ)   ? ((b2)->state != 0u) : \
      ((act)->zone_id == SN_ZONE_NGHZ)  ? ((b1)->state != 0u) : 0u))

static void query_active_boss_scr2(SnBossScr2View *out)
{
    if (!g_cur_act || !g_cur_act->has_boss) {
        out->boss_id = (sn_u8)SN_BOSS_SCR2_NONE;
        out->active = 0u;
        return;
    }
    if (g_cur_act->act_index == SN_ACT_Z7_1) {
        sn_boss_z7_get_scr2_view(&g_boss7, out);
    } else if (g_cur_act->zone_id == SN_ZONE_Z6) {
        sn_boss_z6_get_scr2_view(&g_boss6, out);
    } else if (g_cur_act->zone_id == SN_ZONE_IMZ) {
        sn_boss_z4_get_scr2_view(&g_boss4, out);
    } else if (g_cur_act->zone_id == SN_ZONE_CPZ) {
        sn_boss_z3_get_scr2_view(&g_boss3, out);
    } else if (g_cur_act->zone_id == SN_ZONE_SBZ) {
        sn_boss_z2_get_scr2_view(&g_boss2, out);
    } else if (g_cur_act->zone_id == SN_ZONE_NGHZ) {
        sn_boss_z1_get_scr2_view(&g_boss1, out);
    } else {
        out->boss_id = (sn_u8)SN_BOSS_SCR2_NONE;
        out->active = 0u;
    }
}

static sn_u8 sync_active_boss_scr2(sn_s16 vx, sn_s16 vy, sn_u8 force_restore_bg)
{
    sn_u8 cur_id = k2ge_stream_boss_scr2_active_id();
    sn_u8 blanked = 0u;

    query_active_boss_scr2(&g_boss_scr2_view);
    if (g_boss_scr2_view.active != 0u &&
        g_boss_scr2_view.boss_id < (sn_u8)SN_BOSS_SCR2_COUNT) {
        if (cur_id != g_boss_scr2_view.boss_id) {
            HW_WIN_W = 0u;
            HW_WIN_H = 0u;
            k2ge_stream_boss_scr2_load(g_boss_scr2_view.boss_id);
            blanked = 1u;
        }
        if (k2ge_stream_boss_scr2_active_id() == g_boss_scr2_view.boss_id) {
            k2ge_stream_boss_scr2_update(
                (sn_s16)(g_boss_scr2_view.wx - vx),
                (sn_s16)(g_boss_scr2_view.wy - vy),
                g_boss_scr2_view.frame,
                g_boss_scr2_view.hflip,
                g_boss_scr2_view.vflip,
                g_boss_scr2_view.visible
            );
        }
    } else if (cur_id != (sn_u8)SN_BOSS_SCR2_NONE || force_restore_bg != 0u) {
        HW_WIN_W = 0u;
        HW_WIN_H = 0u;
        k2ge_stream_boss_scr2_unload();
        if (g_cur_act->act_index == SN_ACT_SBZ_1 && !g_z4_cavern_loaded) {
            HW_PAL_BG[0] = 0x0211u;
        }
        k2ge_stream_load_parallax(parallax_id_for_act(g_cur_act));
        k2ge_stream_sync_parallax_ofs(vx, vy);
        blanked = 1u;
    }
    return blanked;
}

static sn_u8 sync_z4_water_and_cavern(sn_s16 vx, sn_s16 vy)
{
    const SnActDesc *act = g_cur_act;
    sn_u8 in_water_bg = 0u;
    sn_u8 want_cav = 0u;
    sn_u8 act_idx;
    sn_s16 wl;
    act_idx = act->act_index;
    /* Retail StageBgUpdate_Zone2Act1: cam_x < 1488 exterior night city, >= 1488 interior girder wall */
    if (act_idx == SN_ACT_SBZ_1) {
        sn_u8 want_int = (vx >= 1488) ? 1u : 0u;
        if (want_int != g_z4_cavern_loaded) {
            HW_WIN_W = 0u;
            HW_WIN_H = 0u;
            g_z4_cavern_loaded = want_int;
            k2ge_stream_load_parallax(want_int ? SN_BG_Z2_SBZ2 : SN_ZONE_SBZ);
            return 1u;
        }
        return 0u;
    }
    /* Retail StageBgUpdate_Zone6Act1: 4 dedicated Egg Rocket ascent phases switched on launch/separations */
    if (act_idx == SN_ACT_Z6_1) {
        sn_u8 want_phase = erz_phase_from_state(g_player.boss_index, g_world.erz_state);
        if (want_phase != g_z4_cavern_loaded) {
            HW_WIN_W = 0u;
            HW_WIN_H = 0u;
            g_z4_cavern_loaded = want_phase;
            k2ge_stream_load_parallax(erz_bg_id_for_phase(want_phase));
            return 1u;
        }
        k2ge_stream_tick_parallax(g_world.stage_time);
        return 0u;
    }
    if (act->water_level <= 0) {
        return 0u;
    }
    if (act_idx == SN_ACT_IMZ_2 && g_z4_cavern_loaded != 0u && g_boss4.state >= 2u) {
        return 0u;
    }
    wl = g_player.water_level;
    if (wl > 0) {
        if (g_player.underwater != 0u) {
            in_water_bg = 1u;
        } else if ((sn_s16)(vy + 60) > wl) {
            in_water_bg = 1u;
        }
    }
    if (act_idx == SN_ACT_IMZ_1 || act_idx == SN_ACT_IMZ_2) {
        want_cav = in_water_bg;
        if (act_idx == SN_ACT_IMZ_2 && g_boss4.state >= 2u) {
            want_cav = 1u;
        }
        if (want_cav != g_z4_cavern_loaded) {
            g_z4_cavern_loaded = want_cav;
            if (k2ge_stream_boss_scr2_active_id() != (sn_u8)SN_BOSS_SCR2_NONE) {
                return 0u;
            }
            HW_WIN_W = 0u;
            HW_WIN_H = 0u;
            k2ge_stream_load_parallax(want_cav ? SN_BG_Z4_IMZ_CAVERN : act->zone_id);
            return 1u;
        }
    } else {
        HW_PAL_BG[0] = in_water_bg ? 0x0940u : act->bg_color;
    }
    return 0u;
}

static void start_act_at(sn_u8 act_index, sn_s16 spawn_x, sn_s16 spawn_y, sn_u16 start_rings)
{
    g_act_idx = (act_index < SN_ACT_COUNT) ? act_index : 0u;
    g_cur_act = sn_act_get(g_act_idx);
    g_menu.debug_zone = g_cur_act->zone_id;
    g_state = STATE_PLAYING;
    g_clear_started = 0u;
    g_clear_delay = 0u;
    g_clear_saved = 0u;
    g_act_banked_rings = start_rings;
    g_z4_cavern_loaded = 0u;
    g_invinc_bgm_active = 0u;
    g_respawn_rings = start_rings;
#if SN_DEBUG_BUILD
    g_perf_win = 0u;
    g_perf_peak_ras = 0u;
    g_perf_peak_vb = 1u;
#endif
    g_vblank_ticks = 0u;

    g_terrain.map = g_cur_act->coll_map;
    sn_div12_caches_clear(&g_terrain);
    if (g_cur_act->act_index == SN_ACT_Z7_2) {
        g_player.active_char = SN_CHAR_ID_SONIC;
    } else if (g_save.active_char == (sn_u8)SN_CHAR_TAILS) {
        g_player.active_char = SN_CHAR_ID_TAILS;
    } else if (g_save.active_char == (sn_u8)SN_CHAR_KNUCKLES) {
        g_player.active_char = SN_CHAR_ID_KNUCKLES;
    } else if (g_save.active_char == (sn_u8)SN_CHAR_AMY) {
        g_player.active_char = SN_CHAR_ID_AMY;
    } else {
        g_player.active_char = SN_CHAR_ID_SONIC;
    }
    sn_player_init(&g_player, &g_terrain, spawn_x, spawn_y);
    g_player.control_swap = g_save.control_swap;
    g_player.time_limit_off = g_time_attack ? 0u : g_save.time_limit_off;
    g_player.time_attack_mode = g_time_attack ? 1u : 0u;
    g_player.easy_mode = g_save.difficulty_easy ? 1u : 0u;
    g_player.emeralds_mask = g_save.emeralds_mask;
    g_player.act_emeralds_mask = g_save.act_emeralds_mask;
    g_player.water_level = g_cur_act->water_level;
    g_player.ring_count = start_rings;
    spr_render_set_char(g_player.active_char);
    sn_entities_init(&g_world, g_cur_act);
    /* Mutually exclusive boss union: only init the boss belonging to the active zone/act */
    if (g_cur_act->zone_id == SN_ZONE_NGHZ) {
        sn_boss_z1_init(&g_boss1, g_cur_act);
        if (g_save.difficulty_easy && g_boss1.hp > 6u) g_boss1.hp = 6u;
    } else if (g_cur_act->zone_id == SN_ZONE_SBZ) {
        sn_boss_z2_init(&g_boss2, g_cur_act);
        if (g_save.difficulty_easy && g_boss2.hp > 6u) g_boss2.hp = 6u;
    } else if (g_cur_act->zone_id == SN_ZONE_CPZ) {
        sn_boss_z3_init(&g_boss3, g_cur_act);
        if (g_save.difficulty_easy && g_boss3.hp > 6u) g_boss3.hp = 6u;
    } else if (g_cur_act->zone_id == SN_ZONE_IMZ) {
        sn_boss_z4_init(&g_boss4, g_cur_act);
        if (g_save.difficulty_easy && g_boss4.hp > 6u) g_boss4.hp = 6u;
    } else if (g_cur_act->zone_id == SN_ZONE_AIZ) {
        sn_boss_z5_init(&g_boss5, g_cur_act);
        if (g_save.difficulty_easy && g_boss5.hp > 6u) g_boss5.hp = 6u;
    } else if (g_cur_act->zone_id == SN_ZONE_Z6) {
        sn_boss_z6_init(&g_boss6, g_cur_act);
        if (g_save.difficulty_easy && g_boss6.hits < 2u) g_boss6.hits = 2u;
    } else if (g_cur_act->act_index == SN_ACT_Z7_1) {
        sn_boss_z7_init(&g_boss7, g_cur_act);
    }
    if (g_cur_act->act_index == SN_ACT_Z7_2) {
        sn_boss_xtra_init(&g_boss_xtra, &g_player, g_cur_act);
        if (g_save.difficulty_easy && g_boss_xtra.hp > 6u) {
            g_boss_xtra.hp = 6u;
        }
        if (start_rings > 0u) {
            g_player.ring_count = start_rings;
        }
        g_respawn_rings = g_player.ring_count;
        spr_render_set_super(1u);
        sn_entities_begin_frame(&g_world);
    } else {
        g_player.is_super = 0u;
        spr_render_set_super(0u);
        sn_entities_begin_frame(&g_world);
    }
    /* Always unpause and restart stage BGM from the beginning on act start/restart */
    sn_bgm_restart(g_cur_act->bgm_id);

    /* Blank display window across full tilemap reset so VRAM writes never tear active scanlines */
    wait_vblank();
    HW_WIN_W = 0u;
    HW_WIN_H = 0u;
    HW_WIN_Y = VIEW_WIN_Y;
    HW_SPR_OFS_Y = VIEW_WIN_Y;
    ui_overlay_clear();
    spr_render_hide_all();
    spr_render_invalidate_obj_cache();
    k2ge_stream_set_act(g_cur_act);
    sn_view_cam_reset(&g_view_cam);
    sn_view_cam_update(&g_view_cam, &g_player.cam, (sn_s16)(g_player.qWorldX >> 8), (sn_s16)(g_player.qWorldY >> 8), g_player.facing_left, g_player.in_air);
    sn_camera_set_active_view(g_view_cam.vx, g_view_cam.vy);
    if (g_cur_act->act_index == SN_ACT_Z7_2) {
        k2ge_stream_init_moon_boss();
        k2ge_stream_update_moon_boss(
            (sn_s16)(sn_boss_xtra_torso_x(&g_boss_xtra) - g_view_cam.vx),
            (sn_s16)(sn_boss_xtra_torso_y(&g_boss_xtra) - g_view_cam.vy),
            sn_boss_xtra_scroll_x(&g_boss_xtra),
            g_view_cam.vy,
            sn_boss_xtra_is_hurt_flash(&g_boss_xtra),
            sn_boss_xtra_is_visible(&g_boss_xtra)
        );
    } else {
        if (g_cur_act->act_index == SN_ACT_SBZ_1) {
            g_z4_cavern_loaded = (g_view_cam.vx >= 1488) ? 1u : 0u;
        } else if (g_cur_act->act_index == SN_ACT_Z6_1) {
            g_z4_cavern_loaded = erz_phase_from_state(g_player.boss_index, g_world.erz_state);
        }
        k2ge_stream_load_parallax(parallax_id_for_act(g_cur_act));
        k2ge_stream_reset_view(g_view_cam.vx, g_view_cam.vy);
        if (g_cur_act->act_index == SN_ACT_Z7_1) {
            k2ge_stream_sync_z7_fall_blocks(
                g_view_cam.vx, g_view_cam.vy,
                g_world.z7_fall_omitted_lo, g_world.z7_fall_omitted_hi
            );
        } else if (g_cur_act->act_index == SN_ACT_CPZ_2) {
            k2ge_stream_sync_boss3_pipes(g_view_cam.vx, g_view_cam.vy, g_boss3.pipe_ext);
        }
        (void)sync_active_boss_scr2(g_view_cam.vx, g_view_cam.vy, 0u);
    }
    spr_render_frame(&g_player, &g_world, g_cur_act, 0u);
    sn_sfx_update();
    wait_vblank();
    HW_WIN_W = SCREEN_W;
    HW_WIN_H = VIEW_WIN_H;
}

static void start_act(sn_u8 act_index)
{
    const SnActDesc *act = sn_act_get(act_index);
    start_act_at(act_index, act->spawn_x, act->spawn_y, 0u);
}

#if SN_DEBUG_BUILD
static void start_boss_z1(void)
{
    /* Approach suspension bridge right in front of Eggman's hovering Egg Mobile chase intro */
    start_act_at(SN_ACT_NGHZ_2, 10432, 730, 50u);
}

static void start_boss_z2(void)
{
    /* Approach just left of SBZ Act 2 Boss 2 chamber so Egg Press intro & drop play cleanly */
    start_act_at(SN_ACT_SBZ_2, 8704, 1424, 50u);
}

static void start_boss_z3(void)
{
    /* Approach just left of CPZ Act 2 Boss 3 chamber so Egg Ball pipes & intro play cleanly */
    start_act_at(SN_ACT_CPZ_2, 7392, 2244, 50u);
}

static void start_boss_z4(void)
{
    /* Approach just left of IMZ Act 2 Boss 4 underwater chamber (Egg Spider) */
    start_act_at(SN_ACT_IMZ_2, 8544, 1770, 50u);
}

static void start_boss_z5(void)
{
    /* Approach just left of AIZ Act 2 Boss 5 arena (Mecha Knuckles) */
    start_act_at(SN_ACT_AIZ_2, 9000, 1140, 50u);
}

static void start_boss_z6(void)
{
    /* Boss 6 Egg Snake bridge spans x=10000..10256, y=1920; match scen_boss_z6 warp */
    start_act_at(SN_ACT_Z6_2, 9980, 1840, 50u);
}

static void start_boss_z7(void)
{
    /* Approach Boss X3 Egg X arena in X-Zone with 50 rings */
    start_act_at(SN_ACT_Z7_1, 2320, 400, 50u);
}
#endif

static void bank_unbanked_rings_and_emeralds(void)
{
    sn_u16 extra_rings = 0u;
    sn_u8  new_emeralds;
    sn_u16 new_act_em;

    if (g_player.ring_count > g_act_banked_rings) {
        extra_rings = (sn_u16)(g_player.ring_count - g_act_banked_rings);
    }
    new_emeralds = (sn_u8)((g_player.emeralds_mask & (sn_u8)(~g_save.emeralds_mask)) & SN_EMERALD_ALL_MASK);
    new_act_em   = (sn_u16)(g_player.act_emeralds_mask & (sn_u16)(~g_save.act_emeralds_mask));
    if (extra_rings == 0u && new_emeralds == 0u && new_act_em == 0u) {
        return;
    }
    g_save.valid = 1u;
    if (extra_rings > 0u) {
        sn_save_v2_deposit_rings(&g_save, extra_rings);
        g_act_banked_rings = g_player.ring_count;
    }
    g_save.emeralds_mask = (sn_u8)((g_save.emeralds_mask | g_player.emeralds_mask) & SN_EMERALD_ALL_MASK);
    g_save.act_emeralds_mask = (sn_u16)(g_save.act_emeralds_mask | g_player.act_emeralds_mask);
    g_save.control_swap = g_player.control_swap;
    sn_save_v2_write(&g_save);
}

static void save_progress_on_clear(void)
{
    sn_u16 extra_rings = 0u;
    if (g_clear_saved) {
        return;
    }
    g_clear_saved = 1u;
    g_save.valid = 1u;
    if (g_player.ring_count > g_act_banked_rings) {
        extra_rings = (sn_u16)(g_player.ring_count - g_act_banked_rings);
    }
    if (extra_rings > 0u) {
        sn_save_v2_deposit_rings(&g_save, extra_rings);
        g_act_banked_rings = g_player.ring_count;
    }
    g_save.emeralds_mask = (sn_u8)((g_save.emeralds_mask | g_player.emeralds_mask) & SN_EMERALD_ALL_MASK);
    g_save.act_emeralds_mask = (sn_u16)(g_save.act_emeralds_mask | g_player.act_emeralds_mask);
    g_save.control_swap = g_player.control_swap;
    if (g_act_idx == SN_ACT_NGHZ_1) {
        if (g_save.unlocked_act < SN_ACT_NGHZ_2) g_save.unlocked_act = SN_ACT_NGHZ_2;
        if (g_player.timer_secs < g_save.best_time_act1) g_save.best_time_act1 = g_player.timer_secs;
    } else if (g_act_idx == SN_ACT_NGHZ_2) {
        if (g_save.unlocked_act < SN_ACT_SBZ_1) g_save.unlocked_act = SN_ACT_SBZ_1;
        g_save.zone1_cleared = 1u;
        if (g_player.timer_secs < g_save.best_time_act2) g_save.best_time_act2 = g_player.timer_secs;
    } else if (g_act_idx == SN_ACT_SBZ_1) {
        if (g_save.unlocked_act < SN_ACT_SBZ_2) g_save.unlocked_act = SN_ACT_SBZ_2;
        if (g_player.timer_secs < g_save.best_time_sbz1) g_save.best_time_sbz1 = g_player.timer_secs;
    } else if (g_act_idx == SN_ACT_SBZ_2) {
        if (g_save.unlocked_act < SN_ACT_CPZ_1) g_save.unlocked_act = SN_ACT_CPZ_1;
        g_save.zone2_cleared = 1u;
        if (g_player.timer_secs < g_save.best_time_sbz2) g_save.best_time_sbz2 = g_player.timer_secs;
    } else if (g_act_idx == SN_ACT_CPZ_1) {
        if (g_save.unlocked_act < SN_ACT_CPZ_2) g_save.unlocked_act = SN_ACT_CPZ_2;
        if (g_player.timer_secs < g_save.best_time_cpz1) g_save.best_time_cpz1 = g_player.timer_secs;
    } else if (g_act_idx == SN_ACT_CPZ_2) {
        if (g_save.unlocked_act < SN_ACT_IMZ_1) g_save.unlocked_act = SN_ACT_IMZ_1;
        g_save.zone3_cleared = 1u;
        if (g_player.timer_secs < g_save.best_time_cpz2) g_save.best_time_cpz2 = g_player.timer_secs;
    } else if (g_act_idx == SN_ACT_IMZ_1) {
        if (g_save.unlocked_act < SN_ACT_IMZ_2) g_save.unlocked_act = SN_ACT_IMZ_2;
    } else if (g_act_idx == SN_ACT_IMZ_2) {
        if (g_save.unlocked_act < SN_ACT_AIZ_1) g_save.unlocked_act = SN_ACT_AIZ_1;
        g_save.zones_cleared_hi |= 0x08u; /* Zone 4 cleared */
    } else if (g_act_idx == SN_ACT_AIZ_1) {
        if (g_save.unlocked_act < SN_ACT_AIZ_2) g_save.unlocked_act = SN_ACT_AIZ_2;
    } else if (g_act_idx == SN_ACT_AIZ_2) {
        if (g_save.unlocked_act < SN_ACT_Z6_1) g_save.unlocked_act = SN_ACT_Z6_1;
        g_save.zones_cleared_hi |= 0x10u; /* Zone 5 cleared */
    } else if (g_act_idx == SN_ACT_Z6_1) {
        if (g_save.unlocked_act < SN_ACT_Z6_2) g_save.unlocked_act = SN_ACT_Z6_2;
    } else if (g_act_idx == SN_ACT_Z6_2) {
        if (g_save.unlocked_act < SN_ACT_Z7_1) g_save.unlocked_act = SN_ACT_Z7_1;
        g_save.zones_cleared_hi |= 0x20u; /* Zone 6 cleared */
    } else if (g_act_idx == SN_ACT_Z7_1) {
        g_save.zones_cleared_hi |= SN_FINAL_ZONE_CLEAR_BIT; /* X-Zone cleared */
        if (sn_moon_zone_is_unlocked(g_save.emeralds_mask, g_save.zones_cleared_hi)) {
            if (g_save.unlocked_act < SN_ACT_Z7_2) g_save.unlocked_act = SN_ACT_Z7_2;
        } else {
            if (g_save.unlocked_act < SN_ACT_Z7_1) g_save.unlocked_act = SN_ACT_Z7_1;
        }
    } else {
        g_save.zones_cleared_hi |= (sn_u8)(SN_FINAL_ZONE_CLEAR_BIT | 0x80u); /* Moon Zone cleared */
        if (g_save.unlocked_act < SN_ACT_Z7_2) g_save.unlocked_act = SN_ACT_Z7_2;
    }
    sn_save_v2_write(&g_save);
}

/* --------------------------------------------------------------------------
 * Entry point
 * -------------------------------------------------------------------------- */
void main(void)
{
    u8 i;
    u8 prev_pad = 0u;
    u8 pad;
    u8 pressed;
    u8 anim_tick = 0u;
    u8 pause_cursor = 0u;
    u8 clear_lock = 0u;

    /* Explicitly initialize HW_USR_ANSWER: preserve bit 7 (resume), clear bits 0..6 */
    HW_USR_ANSWER = (u8)(HW_USR_ANSWER & 0x80u);
    g_vblank_flag = 0u;
    g_vblank_ticks = 0u;
    g_vblank_ras = (u8)(VIEW_WIN_Y + VIEW_WIN_H);
    g_power_off_req = 0u;
    g_vblank_count = 0UL;
    g_in_shutdown = 0u;
    g_clear_saved = 0u;
    g_act_banked_rings = 0u;
#if SN_DEBUG_BUILD
    g_perf_hud = 0u; /* off by default; toggleable in Pause menu (PERF ON/OFF) */
#endif
    g_act_idx = 0u;
    g_cur_act = sn_act_get(SN_ACT_NGHZ_1);
    g_state = STATE_MENU;

    __asm(" di");
    for (i = 0u; i < HW_INT_COUNT; i++) {
        HW_INT_VECTORS[i] = isr_none;
    }
    HW_INT_VECTORS[HW_VEC_VBLANK] = isr_vblank;
    __asm(" ei");

#if !SN_TRACE_BUILD && !SN_FPS_SOAK_BUILD
    /* SysPro.PDF p. 11: guard against monochrome Neo Geo Pocket (OS_VERSION == 0x00) */
    if (HW_OS_VERSION == 0x00u) {
        u16 c;
        wait_vblank();
        HW_WIN_X = 0u;
        HW_WIN_Y = 0u;
        HW_WIN_W = SCREEN_W;
        HW_WIN_H = SCREEN_H;
        HW_SCR1_OFS_X = 0u;
        HW_SCR1_OFS_Y = 0u;
        HW_SCR2_OFS_X = 0u;
        HW_SCR2_OFS_Y = 0u;
        bios_load_sysfont();
        for (c = 0u; c < (u16)(SCR_MAP_W * SCR_MAP_H); c++) {
            HW_SCR1_MAP[c] = (u16)' ';
            HW_SCR2_MAP[c] = 0u;
        }
        mono_print_line(1u, 7u, "THIS GAME IS ONLY");
        mono_print_line(2u, 9u, "FOR NEO GEO POCKET");
        mono_print_line(7u, 11u, "COLOR.");
        for (;;) {
            HW_WATCHDOG = WATCHDOG_CLEAR;
            wait_vblank();
        }
    }
#endif

#if SN_TRACE_BUILD
    HW_SOUNDCPU_CTRL = Z80_STOP;
    HW_WIN_X = 0u;
    HW_WIN_Y = 0u;
    HW_WIN_W = SCREEN_W;
    HW_WIN_H = SCREEN_H;
    HW_PAL_BG[0] = 0x0F00u; /* BGR444 blue = trace running */
    spr_render_hide_all();
    {
        sn_u8 ok = sn_trace_run_all(&g_terrain, &g_player, &g_world, &g_boss1, &g_boss2, &g_boss3, &g_boss4, &g_boss5, &g_boss6, &g_boss7, &g_boss_xtra);
        HW_PAL_BG[0] = ok ? 0x00F0u : 0x000Fu; /* BGR444 green = DONE, red = FAIL */
    }
    for (;;) {
        HW_WATCHDOG = WATCHDOG_CLEAR;
        wait_vblank();
    }
#elif SN_FPS_SOAK_BUILD
    wait_vblank();
    HW_WIN_X = 0u;
    HW_WIN_Y = 0u;
    HW_WIN_W = 0u;
    HW_WIN_H = 0u;
    sn_sfx_init();
    sn_bgm_set_enabled(1u);
    k2ge_stream_init();
    spr_render_init();
    ui_overlay_init();
    {
        sn_u8 ok = sn_fps_soak_run_all(
            &g_terrain, &g_player, &g_view_cam, &g_world,
            &g_boss1, &g_boss2, &g_boss3, &g_boss4, &g_boss5, &g_boss6, &g_boss7, &g_boss_xtra,
            &g_vblank_flag, &g_vblank_ticks, &g_vblank_ras
        );
        wait_vblank();
        HW_WIN_X = 0u;
        HW_WIN_Y = 0u;
        HW_WIN_W = SCREEN_W;
        HW_WIN_H = SCREEN_H;
        HW_SPR_OFS_Y = 0u;
        HW_BG_CTL = 0x80u;
        k2ge_stream_clear_scr1();
        ui_overlay_clear();
        spr_render_hide_all();
        HW_PAL_BG[0] = ok ? 0x00F0u : 0x000Fu;
    }
    for (;;) {
        HW_WATCHDOG = WATCHDOG_CLEAR;
        wait_vblank();
    }
#endif

    /* Load persistent SNDV v3 + SNTA v1 Flash Saves before opening display */
    sn_save_v2_init(&g_save);
    sn_ta_save_init(&g_ta_save);
    g_time_attack = 0u;
    g_ta_new_record = 0u;
    g_ta_clear_cs = 0u;
    g_keep_carry = 0u;
    g_player.control_swap = g_save.control_swap;
    g_player.time_limit_off = g_save.time_limit_off;
    g_player.emeralds_mask = g_save.emeralds_mask;
    g_player.act_emeralds_mask = g_save.act_emeralds_mask;
#if SN_DEBUG_BUILD
    sn_menu_flow_init(&g_menu, g_save.control_swap, 1u);
#else
    sn_menu_flow_init(&g_menu, g_save.control_swap, 0u);
#endif
    sync_menu_from_save();

    /* Keep window blanked while initializing Z80 audio, K2GE palettes, and SA1 Title Screen */
    wait_vblank();
    HW_WIN_X = 0u;
    HW_WIN_Y = 0u;
    HW_WIN_W = 0u;
    HW_WIN_H = 0u;
    sn_sfx_init();
    sn_bgm_set_enabled(g_menu.bgm_enabled);
    k2ge_stream_init();
    spr_render_init();
    ui_overlay_init();
    enter_menu(SN_MENU_TITLE);
    wait_vblank();
    HW_WIN_W = SCREEN_W;
    HW_WIN_H = SCREEN_H;

    for (;;) {
        pad = HW_JOYPAD;
        pressed = (u8)(pad & (u8)(~prev_pad));
        prev_pad = pad;

        /* ---- STAGE INTRO TITLE CARD (SA1 Zone Banner on SCR1) ---- */
        if (g_state == STATE_STAGE_INTRO) {
            wait_vblank();
            sn_sfx_update();
            if (g_intro_timer > 0u) {
                g_intro_timer--;
            }
            if (g_intro_timer == 0u || (g_intro_timer <= 75u && (pressed & (PAD_B | PAD_A | PAD_OPTION)))) {
                start_act(g_intro_act);
                if (g_keep_carry) {
                    g_player.score = g_keep_score;
                    g_player.next_1up_score = g_keep_next1up;
                    g_player.lives = g_keep_lives;
                    g_keep_carry = 0u;
                }
            }
        } else if (g_state == STATE_ENDING) {
            /* ---- NORMAL & TRUE ENDING CUTSCENE ENGINE ---- */
            sn_ending_step(&g_ending, pressed);
            if (g_ending.done) {
                sn_sfx_play(SN_SFX_MENU_SELECT);
                wait_vblank();
                HW_WIN_W = 0u;
                HW_WIN_H = 0u;
                spr_render_restore_gameplay_vram();
                enter_menu(SN_MENU_TITLE);
            } else {
                if (g_ending.bgm_request != SN_BGM_NONE) {
                    sn_bgm_restart(g_ending.bgm_request);
                }
                if (g_ending.phase_changed) {
                    apply_ending_phase_visuals();
                } else {
                    sn_u8 is_sky = (sn_u8)(
                        (g_ending.kind == (sn_u8)SN_ENDING_NORMAL && g_ending.phase <= (sn_u8)SN_NEND_FLYBY) ||
                        (g_ending.kind == (sn_u8)SN_ENDING_TRUE && g_ending.phase == (sn_u8)SN_TEND_TORNADO_FLYBY)
                    );
                    wait_vblank();
                    if (is_sky) {
                        HW_SCR2_OFS_Y = (u8)((sn_u16)((sn_s16)g_ending.sky_scroll_y - (sn_s16)VIEW_WIN_Y) & 0xFFu);
                        HW_SCR1_OFS_X = g_ending.cloud_scroll_x;
                        HW_SCR1_OFS_Y = (u8)((sn_u16)((sn_s16)g_ending.cloud_scroll_y - (sn_s16)VIEW_WIN_Y) & 0xFFu);
                        spr_render_ending_frame(&g_ending);
                    } else if (g_ending.kind == (sn_u8)SN_ENDING_TRUE &&
                               g_ending.phase == (sn_u8)SN_TEND_SPACE_SPARKLE) {
                        spr_render_ending_frame(&g_ending);
                    } else if (g_ending.redraw_ui) {
                        if (g_ending.kind == (sn_u8)SN_ENDING_NORMAL &&
                            g_ending.phase == (sn_u8)SN_NEND_EMERALDS) {
                            ui_overlay_draw_ending_emeralds(g_ending.active_char, g_ending.emeralds_mask, g_ending.blink_on);
                        } else if (g_ending.kind == (sn_u8)SN_ENDING_TRUE &&
                                   g_ending.phase == (sn_u8)SN_TEND_FINALE) {
                            ui_overlay_draw_true_ending_finale(g_ending.active_char, g_ending.blink_on);
                        }
                    }
                    sn_sfx_update();
                }
            }
        } else if (g_state == STATE_MENU) {
            SnMenuAction mact = sn_menu_flow_step(&g_menu, pressed);
            sn_u8 title_frame;
            sn_u8 blink_on;

            play_menu_sfx(g_menu.sfx_event);
            if (g_menu.save_dirty) {
                g_player.control_swap = g_menu.control_swap;
                g_player.time_limit_off = g_menu.time_limit_off;
                g_save.control_swap = g_menu.control_swap;
                g_save.difficulty_easy = g_menu.difficulty_easy;
                g_save.time_limit_off = g_menu.time_limit_off;
                g_save.bgm_off = (sn_u8)(!g_menu.bgm_enabled);
                g_save.valid = 1u;
                sn_save_v2_write(&g_save);
            }
            if (g_menu.bgm_dirty) {
                sn_bgm_set_enabled(g_menu.bgm_enabled);
                play_bgm_checked(SN_BGM_TITLE);
            }

            if (mact == SN_MENU_ACT_PLAY_BGM) {
                sn_bgm_set_enabled(1u);
                sn_bgm_restart(g_menu.st_bgm_id);
            } else if (mact == SN_MENU_ACT_PLAY_SFX) {
                sn_sfx_play(g_menu.st_sfx_id);
            } else if (mact == SN_MENU_ACT_DELETE_DATA) {
                sn_save_v2_wipe_progression(&g_save);
                sn_save_v2_write(&g_save);
                sn_ta_save_defaults(&g_ta_save);
                g_ta_save.valid = 1u;
                sn_ta_save_write(&g_ta_save);
                g_player.emeralds_mask = 0u;
                g_player.act_emeralds_mask = 0u;
                g_player.control_swap = 0u;
                g_player.time_limit_off = 0u;
                sync_menu_from_save();
                sn_bgm_set_enabled(1u);
                g_menu.redraw = 1u;
            } else if (mact == SN_MENU_ACT_ENTER_TCG) {
                sn_tcg_bridge_enter(&g_save, &g_vblank_count, &g_power_off_req, bios_shutdown);
                g_player.control_swap = g_save.control_swap;
                g_player.time_limit_off = g_save.time_limit_off;
                g_player.emeralds_mask = g_save.emeralds_mask;
                g_player.act_emeralds_mask = g_save.act_emeralds_mask;
                sync_menu_from_save();
                enter_menu(SN_MENU_MAIN);
                wait_vblank();
                HW_WIN_W = SCREEN_W;
                HW_WIN_H = SCREEN_H;
                prev_pad = HW_JOYPAD;
            } else if (mact == SN_MENU_ACT_START_GAME) {
                g_time_attack = 0u;
                g_keep_carry = 0u;
                if (g_save.active_char != g_menu.selected_char) {
                    g_save.active_char = g_menu.selected_char;
                    g_save.valid = 1u;
                    sn_save_v2_write(&g_save);
                }
                sn_scene_play(SN_SCENE_INTRO);
                enter_stage_intro(g_menu.launch_act);
            } else if (mact == SN_MENU_ACT_START_TA) {
                g_time_attack = 1u;
                g_keep_carry = 0u;
                if (g_save.active_char != g_menu.selected_char) {
                    g_save.active_char = g_menu.selected_char;
                    g_save.valid = 1u;
                    sn_save_v2_write(&g_save);
                }
                enter_stage_intro(g_menu.launch_act);
#if SN_DEBUG_BUILD
            } else if (mact == SN_MENU_ACT_START_ACT) {
                g_time_attack = 0u;
                g_keep_carry = 0u;
                g_save.active_char = g_menu.selected_char;
                start_act(g_menu.launch_act);
            } else if (mact == SN_MENU_ACT_START_BOSS) {
                g_time_attack = 0u;
                g_keep_carry = 0u;
                g_save.active_char = g_menu.selected_char;
                if (g_menu.debug_zone == SN_ZONE_NGHZ) {
                    start_boss_z1();
                } else if (g_menu.debug_zone == SN_ZONE_SBZ) {
                    start_boss_z2();
                } else if (g_menu.debug_zone == SN_ZONE_CPZ) {
                    start_boss_z3();
                } else if (g_menu.debug_zone == SN_ZONE_IMZ) {
                    start_boss_z4();
                } else if (g_menu.debug_zone == SN_ZONE_AIZ) {
                    start_boss_z5();
                } else if (g_menu.debug_zone == SN_ZONE_Z6) {
                    start_boss_z6();
                } else {
                    start_boss_z7();
                }
            } else if (mact == SN_MENU_ACT_PLAY_NORMAL_END) {
                g_time_attack = 0u;
                g_save.active_char = g_menu.selected_char;
                enter_ending(SN_ENDING_NORMAL);
            } else if (mact == SN_MENU_ACT_PLAY_TRUE_END) {
                g_time_attack = 0u;
                g_save.active_char = g_menu.selected_char;
                enter_ending(SN_ENDING_TRUE);
#endif
            } else {
                anim_tick++;
                blink_on = (sn_u8)((anim_tick & 32u) ? 0u : 1u);
                title_frame = (sn_u8)((anim_tick & 64u) ? (SN_FRAME_RUN0 + ((anim_tick >> 2) & 3u)) : SN_FRAME_IDLE);
                wait_vblank();
                if (g_menu.redraw || (g_menu.screen == (sn_u8)SN_MENU_TITLE && (anim_tick & 31u) == 0u)) {
                    refresh_menu_visuals(blink_on);
                }
                if (g_menu.screen == (sn_u8)SN_MENU_MAIN || g_menu.screen == (sn_u8)SN_MENU_TA_LOBBY) {
                    spr_render_title_sonic(80, 50, title_frame, anim_tick);
                } else if (g_menu.screen == (sn_u8)SN_MENU_CHAR_SELECT) {
                    sn_u8 run_frame = (sn_u8)(SN_FRAME_RUN0 + ((anim_tick >> 2) & 3u));
                    spr_render_title_char(80, 48, g_menu.char_cursor, run_frame, anim_tick);
                } else {
                    spr_render_hide_all();
                }
                sn_sfx_update();
            }
        } else if (g_state == STATE_ACT_CLEAR) {
            /* ---- ACT CLEAR / STAGE RESULTS OVERLAY ---- */
            if (clear_lock > 0u) {
                clear_lock--;
            }
            wait_vblank();
            sn_sfx_update();
            if (clear_lock == 0u && (pressed & (PAD_B | PAD_A | PAD_OPTION))) {
                sn_sfx_play(SN_SFX_MENU_SELECT);
                if (g_time_attack) {
                    enter_menu(SN_MENU_COURSE_SELECT);
                } else {
                    g_keep_score = g_player.score;
                    g_keep_next1up = g_player.next_1up_score;
                    g_keep_lives = g_player.lives;
                    g_keep_carry = 1u;
                    if (g_act_idx < SN_ACT_Z7_1) {
                        sn_scene_play(sn_scene_for_act_clear(g_act_idx));
                        enter_stage_intro((sn_u8)(g_act_idx + 1u));
                    } else if (g_act_idx == SN_ACT_Z7_1) {
                        if (g_player.active_char == SN_CHAR_ID_SONIC &&
                            sn_moon_zone_try_enter(g_save.emeralds_mask, g_save.zones_cleared_hi)) {
                            enter_stage_intro(SN_ACT_Z7_2);
                        } else {
                            enter_ending(SN_ENDING_NORMAL);
                        }
                    } else {
                        enter_ending(SN_ENDING_TRUE);
                    }
                }
            }
        } else if (g_state == STATE_GAME_OVER) {
            /* ---- GAME OVER / TIME OVER OVERLAY ---- */
            if (clear_lock > 0u) {
                clear_lock--;
            }
            wait_vblank();
            sn_sfx_update();
            if (clear_lock == 0u) {
                if (pressed & (PAD_B | PAD_OPTION)) {
                    sn_sfx_play(SN_SFX_MENU_SELECT);
                    start_act(g_act_idx);
                } else if (pressed & PAD_A) {
                    sn_sfx_play(SN_SFX_MENU_SELECT);
                    enter_menu(SN_MENU_MAIN);
                }
            }
        } else if (g_state == STATE_PAUSED) {
            /* ---- PAUSE MENU ON OPTION ---- */
            u8 redraw = 0u;
            u8 resumed = 0u;
#if SN_DEBUG_BUILD
#define PAUSE_MENU_MAX 3u
#else
#define PAUSE_MENU_MAX 2u
#endif
            if (pressed & PAD_UP) {
                pause_cursor = (pause_cursor == 0u) ? PAUSE_MENU_MAX : (u8)(pause_cursor - 1u);
                sn_sfx_play(SN_SFX_MENU_MOVE);
                redraw = 1u;
            } else if (pressed & PAD_DOWN) {
                pause_cursor = (pause_cursor >= PAUSE_MENU_MAX) ? 0u : (u8)(pause_cursor + 1u);
                sn_sfx_play(SN_SFX_MENU_MOVE);
                redraw = 1u;
            }

            if (pressed & (PAD_OPTION | PAD_A)) {
                resumed = 1u;
            } else if (pressed & PAD_B) {
                sn_sfx_play(SN_SFX_MENU_SELECT);
                if (pause_cursor == 0u) {
                    resumed = 1u;
                } else if (pause_cursor == 1u) {
                    start_act(g_act_idx);
                    resumed = 2u;
#if SN_DEBUG_BUILD
                } else if (pause_cursor == 2u) {
                    g_perf_hud = (u8)!g_perf_hud;
                    spr_render_set_perf(g_perf_hud, g_perf_peak_ras, g_perf_peak_vb);
                    redraw = 1u;
#endif
                } else {
                    if (!g_time_attack && !g_clear_saved && !g_player.dead_timer && !g_player.game_over) {
                        bank_unbanked_rings_and_emeralds();
                    }
                    enter_menu(g_time_attack ? SN_MENU_COURSE_SELECT : SN_MENU_MAIN);
                    resumed = 2u;
                }
            }

            if (resumed == 1u) {
                sn_s16 rvx;
                sn_s16 rvy;
                g_state = STATE_PLAYING;
                if (pressed & (PAD_OPTION | PAD_A)) {
                    sn_sfx_play(SN_SFX_MENU_SELECT);
                }
                if (g_menu.bgm_enabled) {
                    sn_bgm_pause(0u);
                }
                /* Blank display window across VRAM restore so parallax/sprite reloads never tear active scanlines */
                wait_vblank();
                HW_WIN_W = 0u;
                HW_WIN_H = 0u;
                HW_WIN_Y = VIEW_WIN_Y;
                HW_SPR_OFS_Y = VIEW_WIN_Y;
                g_vblank_ticks = 0u;
                ui_overlay_clear();
                sn_camera_get_active_view(&rvx, &rvy);
                if (g_cur_act->act_index == SN_ACT_Z7_2) {
                    k2ge_stream_init_moon_boss();
                    k2ge_stream_update_moon_boss(
                        (sn_s16)(sn_boss_xtra_torso_x(&g_boss_xtra) - rvx),
                        (sn_s16)(sn_boss_xtra_torso_y(&g_boss_xtra) - rvy),
                        sn_boss_xtra_scroll_x(&g_boss_xtra),
                        rvy,
                        sn_boss_xtra_is_hurt_flash(&g_boss_xtra),
                        sn_boss_xtra_is_visible(&g_boss_xtra)
                    );
                } else {
                    (void)sync_active_boss_scr2(rvx, rvy, 1u);
                }
                spr_render_invalidate_obj_cache();
                spr_render_frame(&g_player, &g_world, g_cur_act, anim_tick);
                sn_sfx_update();
                wait_vblank();
                HW_WIN_W = SCREEN_W;
                HW_WIN_H = VIEW_WIN_H;
                g_vblank_ticks = 0u;
            } else if (resumed == 0u) {
                wait_vblank();
                if (redraw) {
#if SN_DEBUG_BUILD
                    ui_overlay_draw_pause(pause_cursor, g_perf_hud, g_act_idx,
                                          g_player.score, g_player.emeralds_mask, g_time_attack);
#else
                    ui_overlay_draw_pause(pause_cursor, 0u, g_act_idx,
                                          g_player.score, g_player.emeralds_mask, g_time_attack);
#endif
                }
                sn_sfx_update();
            }
        } else if ((pressed & PAD_OPTION) && !g_clear_started) {
            /* ---- PAUSE TRIGGER ---- */
            g_state = STATE_PAUSED;
            pause_cursor = 0u;
            sn_bgm_pause(1u);
            sn_sfx_play(SN_SFX_MENU_SELECT);
            wait_vblank();
            /* Stay strictly inside the 160x120 LetterBox window during Pause */
            HW_WIN_Y = VIEW_WIN_Y;
            HW_WIN_H = VIEW_WIN_H;
            HW_SPR_OFS_Y = VIEW_WIN_Y;
            spr_render_hide_all();
            k2ge_stream_boss_scr2_unload();
#if SN_DEBUG_BUILD
            ui_overlay_draw_pause(pause_cursor, g_perf_hud, g_act_idx,
                                  g_player.score, g_player.emeralds_mask, g_time_attack);
#else
            ui_overlay_draw_pause(pause_cursor, 0u, g_act_idx,
                                  g_player.score, g_player.emeralds_mask, g_time_attack);
#endif
            sn_sfx_update();
        } else {
            /* ---- ACTIVE GAMEPLAY STEP ---- */
            sn_u8 was_dead = g_player.dead_timer;
            sn_u8 entered_overlay = 0u;
#if SN_DEBUG_BUILD
            sn_u16 t0 = g_perf_hud ? ras_now() : 0u;
            sn_u16 t1 = 0u;
            sn_u16 t2 = 0u;
#endif
            if (g_cur_act->act_index == SN_ACT_Z7_2) {
                sn_entities_begin_frame(&g_world);
                sn_boss_xtra_frame(&g_boss_xtra, &g_player, &g_world, &g_terrain, g_cur_act, pad, pressed);
#if SN_DEBUG_BUILD
                if (g_perf_hud) t1 = ras_now();
#endif
                if (was_dead > 0u && g_player.dead_timer == 0u && (!g_player.game_over || g_time_attack)) {
                    if (g_time_attack) {
                        /* Time Attack: zero lives loss, restart Moon Zone cleanly */
                        start_act(g_act_idx);
                        continue;
                    }
                    sn_view_cam_reset(&g_view_cam);
                    sn_entities_on_respawn(&g_world);
                    sn_boss_xtra_init(&g_boss_xtra, &g_player, g_cur_act);
                    g_invinc_bgm_active = 0u;
                    sn_bgm_restart(g_cur_act->bgm_id);
                }
            } else {
                /* Match SA1 task priority order (Camera 0xF00 -> Entities/Boss 0x2000..0x2100 -> Player 0x3000)
                 * unified with pc_trace.c & sn_trace_runner.c; promote boss draws for K2GE OAM priority. */
                sn_entities_begin_frame(&g_world);
                sn_player_update_camera(&g_player, g_terrain.map);
                sn_player_collect_rings(&g_player, g_cur_act->ring_x, g_cur_act->ring_y, g_cur_act->ring_count);
                sn_entities_step(&g_world, &g_player, &g_terrain, anim_tick);
                {
                    sn_u8 pre_boss = g_world.draw_count;
                    step_active_boss();
                    if (g_world.draw_count > pre_boss) {
                        if (pre_boss == g_world.prio_draw_count) {
                            g_world.prio_draw_count = g_world.draw_count;
                        } else {
                            sn_entities_promote_draws(&g_world, pre_boss);
                        }
                    }
                }
                sn_player_step_after_cam(
                    &g_player, &g_terrain, pad, pressed,
                    (const sn_u16 *)0, (const sn_u16 *)0, 0u
                );
                sn_entities_step_post_player(&g_world, &g_player);
#if SN_DEBUG_BUILD
                if (g_perf_hud) t1 = ras_now();
#endif
                /* Always reset stage rings/entities, unbanked emerald state, & active boss HP/intro on respawn */
                if (was_dead > 0u && g_player.dead_timer == 0u && (!g_player.game_over || g_time_attack)) {
                    if (g_time_attack) {
                        /* Time Attack: zero lives loss, restart stage cleanly */
                        start_act(g_act_idx);
                        continue;
                    }
                    g_player.ring_count = g_respawn_rings;
                    g_player.water_level = g_cur_act->water_level;
                    g_player.emeralds_mask = g_save.emeralds_mask;
                    g_player.act_emeralds_mask = g_save.act_emeralds_mask;
                    g_player.emerald_awarded = 0u;
                    sn_view_cam_reset(&g_view_cam);
                    sn_entities_on_respawn(&g_world);
                    if (g_cur_act->zone_id == SN_ZONE_NGHZ) {
                        sn_boss_z1_init(&g_boss1, g_cur_act);
                        if (g_save.difficulty_easy && g_boss1.hp > 6u) g_boss1.hp = 6u;
                    } else if (g_cur_act->zone_id == SN_ZONE_SBZ) {
                        sn_boss_z2_init(&g_boss2, g_cur_act);
                        if (g_save.difficulty_easy && g_boss2.hp > 6u) g_boss2.hp = 6u;
                    } else if (g_cur_act->zone_id == SN_ZONE_CPZ) {
                        sn_boss_z3_init(&g_boss3, g_cur_act);
                        if (g_save.difficulty_easy && g_boss3.hp > 6u) g_boss3.hp = 6u;
                    } else if (g_cur_act->zone_id == SN_ZONE_IMZ) {
                        sn_boss_z4_init(&g_boss4, g_cur_act);
                        if (g_save.difficulty_easy && g_boss4.hp > 6u) g_boss4.hp = 6u;
                    } else if (g_cur_act->zone_id == SN_ZONE_AIZ) {
                        sn_boss_z5_init(&g_boss5, g_cur_act);
                        if (g_save.difficulty_easy && g_boss5.hp > 6u) g_boss5.hp = 6u;
                    } else if (g_cur_act->zone_id == SN_ZONE_Z6) {
                        sn_boss_z6_init(&g_boss6, g_cur_act);
                        if (g_save.difficulty_easy && g_boss6.hits < 2u) g_boss6.hits = 2u;
                    } else if (g_cur_act->act_index == SN_ACT_Z7_1) {
                        sn_boss_z7_on_respawn(&g_boss7, g_cur_act);
                    }
                    g_invinc_bgm_active = 0u;
                    sn_bgm_restart(g_cur_act->bgm_id);
                }
            }
            sn_view_cam_update(&g_view_cam, &g_player.cam, (sn_s16)(g_player.qWorldX >> 8), (sn_s16)(g_player.qWorldY >> 8), g_player.facing_left, g_player.in_air);
            sn_camera_set_active_view(g_view_cam.vx, g_view_cam.vy);
#if SN_DEBUG_BUILD
            if (g_perf_hud) {
                t2 = ras_now();
                if (t1 >= t0 && (sn_u16)(t1 - t0) > g_perf_dp) g_perf_dp = (sn_u16)(t1 - t0);
                if (t2 >= t1 && (sn_u16)(t2 - t1) > g_perf_de) g_perf_de = (sn_u16)(t2 - t1);
            }
            {
                sn_u16 ts0 = g_perf_hud ? ras_now() : 0u;
                spr_render_prepare(&g_player, &g_world, g_cur_act, anim_tick);
                if (g_perf_hud) {
                    sn_u16 ts1 = ras_now();
                    if (ts1 >= ts0 && (sn_u16)(ts1 - ts0) > g_perf_ds) g_perf_ds = (sn_u16)(ts1 - ts0);
                }
            }
#else
            spr_render_prepare(&g_player, &g_world, g_cur_act, anim_tick);
#endif
            anim_tick++;

            /* Restore stage/boss BGM cleanly when Invincibility expires */
            if (g_player.invinc_timer > 0u) {
                g_invinc_bgm_active = 1u;
            } else if (g_invinc_bgm_active && !g_player.act_cleared && !g_player.game_over) {
                sn_u8 resume_bgm = g_cur_act->bgm_id;
                g_invinc_bgm_active = 0u;
                if (g_cur_act->has_boss) {
                    if (g_cur_act->act_index == SN_ACT_Z7_1 && g_boss7.active_boss == SN_BZ7_X3 && g_boss7.state < SN_BZ7_DEFEAT) {
                        resume_bgm = SN_BGM_BOSS_7;
                    } else if (g_cur_act->act_index == SN_ACT_Z7_1 && g_boss7.active_boss == SN_BZ7_X2 && g_boss7.state < SN_BZ7_DEFEAT) {
                        resume_bgm = SN_BGM_BOSS_DRILLSTER;
                    } else if (g_cur_act->act_index == SN_ACT_Z7_1 && g_boss7.active_boss == SN_BZ7_X1 && g_boss7.state < SN_BZ7_DEFEAT) {
                        resume_bgm = SN_BGM_BOSS_WRECKER;
                    } else if (g_cur_act->zone_id == SN_ZONE_Z6 && g_boss6.state >= SN_B6_OUTRO) {
                        resume_bgm = SN_BGM_BOSS_CLEAR;
                    } else if (g_cur_act->zone_id == SN_ZONE_Z6 && g_boss6.state >= SN_B6_INIT && g_boss6.state < SN_B6_DEFEAT_FALL) {
                        resume_bgm = SN_BGM_BOSS_6;
                    } else if (g_cur_act->zone_id == SN_ZONE_AIZ && g_boss5.state >= SN_B5_EGGMOBILE_2) {
                        resume_bgm = SN_BGM_BOSS_CLEAR;
                    } else if (g_cur_act->zone_id == SN_ZONE_AIZ && g_boss5.state >= SN_B5_INTRO_REACT && g_boss5.phase != 0u) {
                        resume_bgm = SN_BGM_BOSS_5;
                    } else if (g_cur_act->zone_id == SN_ZONE_AIZ && g_boss5.state >= SN_B5_INTRO_REACT) {
                        resume_bgm = SN_BGM_BOSS_INTRO;
                    } else if (g_cur_act->zone_id == SN_ZONE_IMZ && g_boss4.state >= SN_B4_INTRO_WALK && g_boss4.state < SN_B4_DEFEAT_FALL) {
                        resume_bgm = SN_BGM_BOSS_1;
                    } else if (g_cur_act->zone_id == SN_ZONE_CPZ && g_boss3.state >= SN_B3_INTRO_PIPES && g_boss3.state < SN_B3_DEFEAT_BOUNCE) {
                        resume_bgm = SN_BGM_BOSS_1;
                    } else if (g_cur_act->zone_id == SN_ZONE_SBZ && g_boss2.state >= SN_B2_WAIT121 && g_boss2.state < SN_B2_DEFEAT_BOUNCE) {
                        resume_bgm = SN_BGM_BOSS_1;
                    } else if (g_cur_act->zone_id == SN_ZONE_NGHZ && g_boss1.state >= SN_BOSS_INTRO && g_boss1.state < SN_BOSS_DEFEAT_BOUNCE) {
                        resume_bgm = SN_BGM_BOSS_1;
                    } else if (g_cur_act->zone_id == SN_ZONE_NGHZ && g_boss1.state >= SN_BOSS_CHASE_SHOCK && g_boss1.state <= SN_BOSS_CHASE_FLEE) {
                        resume_bgm = SN_BGM_BOSS_INTRO;
                    }
                }
                play_bgm_checked(resume_bgm);
            }

            if (g_player.game_over) {
                if (!g_time_attack && !g_clear_saved) {
                    bank_unbanked_rings_and_emeralds();
                }
                g_state = STATE_GAME_OVER;
                clear_lock = 45u;
                g_invinc_bgm_active = 0u;
                play_bgm_checked(SN_BGM_GAME_OVER);
                wait_vblank();
                HW_WIN_Y = VIEW_WIN_Y;
                HW_WIN_H = VIEW_WIN_H;
                HW_SPR_OFS_Y = VIEW_WIN_Y;
                spr_render_hide_all();
                k2ge_stream_boss_scr2_unload();
                ui_overlay_draw_game_over(g_player.time_over, g_player.score);
                sn_sfx_update();
                entered_overlay = 1u;
            } else if (g_player.act_cleared) {
                if (!g_clear_started) {
                    sn_u8 clr_bgm = g_cur_act->has_boss ? SN_BGM_BOSS_CLEAR : SN_BGM_ACT_CLEAR;
                    if (g_act_idx == SN_ACT_Z7_1) clr_bgm = SN_BGM_FINAL_CLEAR;
                    else if (g_act_idx == SN_ACT_Z7_2) clr_bgm = SN_BGM_EXTRA_CLEAR;
                    g_clear_started = 1u;
                    g_clear_delay = g_cur_act->has_boss ? 170u : 180u;
                    g_invinc_bgm_active = 0u;
                    g_ta_clear_cs = (g_player.timer_sub < 60u) ? k_sub_to_cs[g_player.timer_sub] : 0u;
                    g_ta_new_record = 0u;
                    /* Commit save IMMEDIATELY on act/boss clear so powering off during the
                     * victory fanfare never loses act unlock, emeralds, rings, or TA record. */
                    if (g_time_attack) {
                        bank_unbanked_rings_and_emeralds();
                        if (g_act_idx < SN_TA_STAGE_COUNT) {
                            g_ta_new_record = sn_ta_save_submit(&g_ta_save, g_act_idx, g_player.timer_secs, g_ta_clear_cs);
                            if (g_ta_new_record) {
                                sn_ta_save_write(&g_ta_save);
                            }
                        }
                        g_clear_saved = 1u;
                    } else {
                        save_progress_on_clear();
                    }
                    play_bgm_checked(clr_bgm);
                } else if (g_clear_delay > 0u) {
                    g_clear_delay--;
                } else {
                    sn_u32 tb = sn_calc_time_bonus(g_player.timer_secs);
                    sn_u32 rb = (sn_u32)g_player.ring_count * 100UL;
                    sn_u8  moon_open;
                    sn_u16 ta_best_s = SN_TA_TIME_UNSET;
                    sn_u8  ta_best_c = 0u;
                    if (g_time_attack) {
                        if (g_act_idx < SN_TA_STAGE_COUNT) {
                            ta_best_s = g_ta_save.best_secs[g_act_idx];
                            ta_best_c = g_ta_save.best_cs[g_act_idx];
                        }
                    } else {
                        sn_player_add_score32(&g_player, tb + rb);
                        save_progress_on_clear();
                    }
                    g_state = STATE_ACT_CLEAR;
                    clear_lock = 30u;
                    moon_open = (g_player.active_char == SN_CHAR_ID_SONIC)
                                    ? sn_moon_zone_is_unlocked(g_save.emeralds_mask, g_save.zones_cleared_hi)
                                    : 0u;
                    wait_vblank();
                    HW_WIN_Y = VIEW_WIN_Y;
                    HW_WIN_H = VIEW_WIN_H;
                    HW_SPR_OFS_Y = VIEW_WIN_Y;
                    spr_render_hide_all();
                    k2ge_stream_boss_scr2_unload();
                    ui_overlay_draw_act_clear(
                        g_act_idx, g_player.active_char, g_player.ring_count, g_player.timer_secs,
                        g_ta_clear_cs, g_player.emerald_awarded, moon_open,
                        g_player.score, g_save.emeralds_mask,
                        g_time_attack, g_ta_new_record, ta_best_s, ta_best_c
                    );
                    sn_sfx_update();
                    entered_overlay = 1u;
                }
            }

            if (!entered_overlay) {
#if SN_DEBUG_BUILD
                /* Measure HW_RAS_V scanlines elapsed since LetterBox VBlank start (scanline 136) */
                if (g_perf_hud) {
                    sn_u16 used = ras_now();
                    sn_u8  vb_pre = g_vblank_ticks;
                    if (used > g_perf_peak_ras) {
                        g_perf_peak_ras = used;
                    }
                    if ((sn_u8)(vb_pre + 1u) > g_perf_peak_vb) {
                        g_perf_peak_vb = (sn_u8)(vb_pre + 1u);
                    }
                    g_perf_win++;
                    if (g_perf_win >= 20u) {
                        spr_render_set_perf(1u, g_perf_peak_ras, g_perf_peak_vb);
                        spr_render_set_perf_split(g_perf_dp, g_perf_de, g_perf_ds, g_perf_dk);
                        g_perf_win = 0u;
                        g_perf_peak_ras = 0u;
                        g_perf_peak_vb = 1u;
                        g_perf_dp = 0u; g_perf_de = 0u; g_perf_ds = 0u; g_perf_dk = 0u;
                    }
                }
#endif

                /* Commit shadow OAM (LDIRW), tilemap scroll, water backdrop tint, and Z80 audio writes strictly in VBlank */
                wait_vblank();
                g_vblank_ticks = 0u;
                {
                    sn_s16 vx = g_view_cam.vx;
                    sn_s16 vy = g_view_cam.vy;
                    sn_u8 blank_reset = 0u;
                    if (g_cur_act->water_level > 0 || g_cur_act->act_index == SN_ACT_SBZ_1 || g_cur_act->act_index == SN_ACT_Z6_1) {
                        blank_reset = sync_z4_water_and_cavern(vx, vy);
                    }
#if SN_DEBUG_BUILD
                    if (g_perf_hud) {
                        sn_u16 tr0 = ras_now();
                        sn_u16 tr1;
                        sn_u16 tr2;
                        spr_render_commit();
                        tr1 = ras_now();
                        if (g_cur_act->act_index == SN_ACT_Z7_2) {
                            k2ge_stream_update_moon_boss(
                                (sn_s16)(sn_boss_xtra_torso_x(&g_boss_xtra) - vx),
                                (sn_s16)(sn_boss_xtra_torso_y(&g_boss_xtra) - vy),
                                sn_boss_xtra_scroll_x(&g_boss_xtra),
                                vy,
                                sn_boss_xtra_is_hurt_flash(&g_boss_xtra),
                                sn_boss_xtra_is_visible(&g_boss_xtra)
                            );
                        } else {
                            if (k2ge_stream_update(vx, vy)) {
                                blank_reset = 1u;
                            }
                            if (g_cur_act->act_index == SN_ACT_Z7_1) {
                                k2ge_stream_sync_z7_fall_blocks(
                                    vx, vy,
                                    g_world.z7_fall_omitted_lo, g_world.z7_fall_omitted_hi
                                );
                            } else if (g_cur_act->act_index == SN_ACT_CPZ_2) {
                                k2ge_stream_sync_boss3_pipes(vx, vy, g_boss3.pipe_ext);
                            }
                            if (g_cur_act->has_boss &&
                                SN_BOSS_MAY_USE_SCR2(g_cur_act, &g_boss1, &g_boss2, &g_boss3, &g_boss4, &g_boss6, &g_boss7)) {
                                if (sync_active_boss_scr2(vx, vy, 0u)) {
                                    blank_reset = 1u;
                                }
                            }
                        }
                        tr2 = ras_now();
                        if (!blank_reset) {
                            if (tr1 >= tr0 && (sn_u16)(tr1 - tr0) > g_perf_ds) g_perf_ds = (sn_u16)(tr1 - tr0);
                            if (tr2 >= tr1 && (sn_u16)(tr2 - tr1) > g_perf_dk) g_perf_dk = (sn_u16)(tr2 - tr1);
                        }
                    } else {
                        spr_render_commit();
                        if (g_cur_act->act_index == SN_ACT_Z7_2) {
                            k2ge_stream_update_moon_boss(
                                (sn_s16)(sn_boss_xtra_torso_x(&g_boss_xtra) - vx),
                                (sn_s16)(sn_boss_xtra_torso_y(&g_boss_xtra) - vy),
                                sn_boss_xtra_scroll_x(&g_boss_xtra),
                                vy,
                                sn_boss_xtra_is_hurt_flash(&g_boss_xtra),
                                sn_boss_xtra_is_visible(&g_boss_xtra)
                            );
                        } else {
                            if (k2ge_stream_update(vx, vy)) {
                                blank_reset = 1u;
                            }
                            if (g_cur_act->act_index == SN_ACT_Z7_1) {
                                k2ge_stream_sync_z7_fall_blocks(
                                    vx, vy,
                                    g_world.z7_fall_omitted_lo, g_world.z7_fall_omitted_hi
                                );
                            } else if (g_cur_act->act_index == SN_ACT_CPZ_2) {
                                k2ge_stream_sync_boss3_pipes(vx, vy, g_boss3.pipe_ext);
                            }
                            if (g_cur_act->has_boss &&
                                SN_BOSS_MAY_USE_SCR2(g_cur_act, &g_boss1, &g_boss2, &g_boss3, &g_boss4, &g_boss6, &g_boss7)) {
                                if (sync_active_boss_scr2(vx, vy, 0u)) {
                                    blank_reset = 1u;
                                }
                            }
                        }
                    }
#else
                    spr_render_commit();
                    if (g_cur_act->act_index == SN_ACT_Z7_2) {
                        k2ge_stream_update_moon_boss(
                            (sn_s16)(sn_boss_xtra_torso_x(&g_boss_xtra) - vx),
                            (sn_s16)(sn_boss_xtra_torso_y(&g_boss_xtra) - vy),
                            sn_boss_xtra_scroll_x(&g_boss_xtra),
                            vy,
                            sn_boss_xtra_is_hurt_flash(&g_boss_xtra),
                            sn_boss_xtra_is_visible(&g_boss_xtra)
                        );
                    } else {
                        if (k2ge_stream_update(vx, vy)) {
                            blank_reset = 1u;
                        }
                        if (g_cur_act->act_index == SN_ACT_Z7_1) {
                            k2ge_stream_sync_z7_fall_blocks(
                                vx, vy,
                                g_world.z7_fall_omitted_lo, g_world.z7_fall_omitted_hi
                            );
                        } else if (g_cur_act->act_index == SN_ACT_CPZ_2) {
                            k2ge_stream_sync_boss3_pipes(vx, vy, g_boss3.pipe_ext);
                        }
                        if (g_cur_act->has_boss &&
                            SN_BOSS_MAY_USE_SCR2(g_cur_act, &g_boss1, &g_boss2, &g_boss3, &g_boss4, &g_boss6, &g_boss7)) {
                            if (sync_active_boss_scr2(vx, vy, 0u)) {
                                blank_reset = 1u;
                            }
                        }
                    }
#endif
                    sn_sfx_update();
                    if (blank_reset) {
                        wait_vblank();
                        HW_WIN_W = SCREEN_W;
                        HW_WIN_H = VIEW_WIN_H;
                        g_vblank_ticks = 0u;
                    }
                }
            }
        }
    }
}
