/*
 * Sonic Devanced - Neo Geo Pocket Color Native Port (Phase 5: Zone 1 Vertical Slice)
 *
 * Complete playable Neo Green Hill Zone (Act 1 + Act 2 + Egg Hammer Tank II) at 160x152:
 *   - Bit-exact SonicN / Sonic Advance 1 collision (src/core/sn_terrain.c)
 *   - Multi-act data-driven engine (src/core/sn_act.c)
 *   - Z80 T6W28 PSG sound effects driver (src/audio/sn_sfx.c)
 *   - Egg Hammer Tank II boss fight in Act 2 arena (src/core/sn_boss_z1.c)
 *   - SCR2 Title Screen, Pause Menu, Act Clear tally, and 2-bank Flash Save
 */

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
#include "ngpc/k2ge_stream.h"
#include "ngpc/spr_render.h"
#include "ngpc/ui_overlay.h"
#include "ngpc/sn_save_v2.h"

/* --------------------------------------------------------------------------
 * Cartridge header (must remain the first constants in the first object)
 * -------------------------------------------------------------------------- */
extern void main(void);
typedef void (*Entry)(void);

const char  cart_licensed[28] = " LICENSED BY SNK CORPORATION";
const Entry cart_entry        = main;
const short cart_id           = 0;
const short cart_system       = 0x1000;          /* 0x10 = NGPC color mode */
const char  cart_title[12]    = "SONIC DEVANC";  /* exactly 12 characters  */
const long  cart_reserved[4]  = { 0, 0, 0, 0 };

/* --------------------------------------------------------------------------
 * Game states
 * -------------------------------------------------------------------------- */
#define STATE_TITLE      0u
#define STATE_PLAYING    1u
#define STATE_PAUSED     2u
#define STATE_ACT_CLEAR  3u
#define STATE_GAME_OVER  4u
#define STATE_SPLASH     5u
#define STATE_TCG        6u

/* --------------------------------------------------------------------------
 * Global state (kept compact inside 11 KiB NGPC user RAM, zero .data)
 * -------------------------------------------------------------------------- */
static volatile u8     g_vblank_flag;
static volatile u8     g_vblank_ticks;
static SnTerrainCtx    g_terrain;
static SnPlayerState   g_player;
static SnEntityWorld   g_world;
static SnBossZ1        g_boss1;
static SnBossZ2        g_boss2;
static SnBossZ3        g_boss3;
static SnBossZ4        g_boss4;
static SnSaveData      g_save;
static const SnActDesc *g_cur_act;
static sn_u8           g_state;
static sn_u8           g_act_idx;
static sn_u8           g_title_zone;
static sn_u8           g_tcg_cursor;
static sn_u8           g_tcg_msg;
static sn_u8           g_clear_started;
static sn_u8           g_clear_delay;
static sn_u8           g_invinc_bgm_active;
static sn_u16          g_respawn_rings;
static sn_u8           g_perf_hud;
static sn_u8           g_perf_win;
static sn_u16          g_perf_peak_ras;
static sn_u8           g_perf_peak_vb;
static sn_u16          g_perf_dp, g_perf_de, g_perf_ds, g_perf_dk;

static sn_u16 ras_now(void)
{
    sn_u8 vb = g_vblank_ticks;
    sn_u8 r  = HW_RAS_V;
    sn_u16 s = (r >= 152u) ? (sn_u16)(r - 152u) : (sn_u16)(r + 47u);
    return (sn_u16)(s + (sn_u16)vb * 199u);
}

/* --------------------------------------------------------------------------
 * BIOS calls
 * -------------------------------------------------------------------------- */
static void bios_shutdown(void)
{
    __asm(" ld rw3,0");            /* VECT_SHUTDOWN */
    __asm(" ldf 3");
    __asm(" add w,w");
    __asm(" add w,w");
    __asm(" ld xix,0xfffe00");
    __asm(" ld xix,(xix+w)");
    __asm(" call xix");
}

/* --------------------------------------------------------------------------
 * Interrupt handlers
 * -------------------------------------------------------------------------- */
void __interrupt isr_none(void)
{
}

void __interrupt isr_vblank(void)
{
    HW_WATCHDOG = WATCHDOG_CLEAR;
    if (HW_USR_SHUTDOWN) {
        bios_shutdown();
        for (;;) {
        }
    }
    g_vblank_flag = 1;
    if (g_vblank_ticks < 9u) {
        g_vblank_ticks++;
    }
}

static void wait_vblank(void)
{
    g_vblank_flag = 0;
    while (!g_vblank_flag) {
    }
}

static sn_u8 zone_act1(sn_u8 zone_id)
{
    if (zone_id == SN_ZONE_IMZ) return SN_ACT_IMZ_1;
    if (zone_id == SN_ZONE_CPZ) return SN_ACT_CPZ_1;
    if (zone_id == SN_ZONE_SBZ) return SN_ACT_SBZ_1;
    return SN_ACT_NGHZ_1;
}

static void enter_splash(void)
{
    g_state = STATE_SPLASH;
    sn_bgm_play(SN_BGM_TITLE);
    wait_vblank();
    HW_WIN_Y = 0u;
    HW_WIN_W = SCREEN_W;
    HW_WIN_H = SCREEN_H;
    HW_SPR_OFS_Y = 0u;
    spr_render_hide_all();
    k2ge_stream_load_title_splash();
    ui_overlay_draw_splash(1u);
    sn_sfx_update();
}

/* Canonical TcgChaoExport128 & TcgGardenLocal offsets (tcg_ngpc/include/tcg_api.h) */
#define TCG_OFF_NAME        0x00u /* 7 bytes ASCII */
#define TCG_OFF_CHAO_TYPE   0x07u /* 0x02 = Child Chao */
#define TCG_OFF_ORIGIN      0x09u /* 0x00 = TCG_ORIGIN_NGPC */
#define TCG_OFF_HAPPINESS   0x0Bu /* 0..200 (100 = neutral) */
#define TCG_OFF_BELLY       0x0Cu /* 0..100 */
#define TCG_OFF_SWIM_LVL    0x0Du /* 0..99 (UI displays +1) */
#define TCG_GARDEN_FEEDS    0x08u
#define TCG_GARDEN_PETS     0x09u

/* PROTOTYPE_STUB: text-only TCG menu preserving canonical TcgChaoExport128 offsets
 * until the full 512 KB tcg_ngpc slice is linked via tcg_enter(). */
static void enter_tcg(void)
{
    g_state = STATE_TCG;
    g_tcg_cursor = 0u;
    g_tcg_msg = 0u;
    sn_bgm_play(SN_BGM_TCG_GARDEN);
    wait_vblank();
    HW_WIN_Y = 0u;
    HW_WIN_W = SCREEN_W;
    HW_WIN_H = SCREEN_H;
    HW_SPR_OFS_Y = 0u;
    HW_PAL_BG[0] = 0x05A2u; /* Lush Tiny Chao Garden meadow green */
    k2ge_stream_clear_scr1();
    spr_render_hide_all();
    ui_overlay_draw_tcg(
        g_tcg_cursor, g_save.ring_bank, g_save.chao_flags,
        g_save.chao_raw[TCG_OFF_HAPPINESS], g_save.chao_raw[TCG_OFF_BELLY],
        (sn_u8)(g_save.chao_raw[TCG_OFF_SWIM_LVL] + 1u), g_tcg_msg
    );
    sn_sfx_update();
}

static void enter_title(sn_u8 cursor)
{
    const SnActDesc *tact = sn_act_get(zone_act1(g_title_zone));
    g_state = STATE_TITLE;
    sn_bgm_play(SN_BGM_TITLE);
    wait_vblank();
    HW_WIN_Y = 0u;
    HW_WIN_W = SCREEN_W;
    HW_WIN_H = SCREEN_H;
    HW_SPR_OFS_Y = 0u;
    HW_PAL_BG[0] = tact->bg_color;
    k2ge_stream_clear_scr1();
    spr_render_hide_all();
    ui_overlay_draw_title(cursor, g_title_zone, g_player.control_swap, g_player.emeralds_mask);
    spr_render_title_sonic(80, 62, SN_FRAME_IDLE, 0u);
    sn_sfx_update();
}

static void step_active_boss(void)
{
    if (g_cur_act->zone_id == SN_ZONE_IMZ) {
        sn_boss_z4_step(&g_boss4, &g_player, &g_world, g_cur_act);
    } else if (g_cur_act->zone_id == SN_ZONE_CPZ) {
        sn_boss_z3_step(&g_boss3, &g_player, &g_world, g_cur_act);
    } else if (g_cur_act->zone_id == SN_ZONE_SBZ) {
        sn_boss_z2_step(&g_boss2, &g_player, &g_world, g_cur_act);
    } else {
        sn_boss_z1_step(&g_boss1, &g_player, &g_world, g_cur_act);
    }
}

static void start_act_at(sn_u8 act_index, sn_s16 spawn_x, sn_s16 spawn_y, sn_u16 start_rings)
{
    g_act_idx = (act_index < SN_ACT_COUNT) ? act_index : 0u;
    g_cur_act = sn_act_get(g_act_idx);
    g_title_zone = g_cur_act->zone_id;
    g_state = STATE_PLAYING;
    g_clear_started = 0u;
    g_clear_delay = 0u;
    g_invinc_bgm_active = 0u;
    g_respawn_rings = start_rings;
    g_perf_win = 0u;
    g_perf_peak_ras = 0u;
    g_perf_peak_vb = 1u;
    g_vblank_ticks = 0u;

    g_terrain.map = g_cur_act->coll_map;
    sn_div12_caches_clear(&g_terrain);
    sn_player_init(&g_player, &g_terrain, spawn_x, spawn_y);
    g_player.water_level = g_cur_act->water_level;
    g_player.ring_count = start_rings;
    sn_entities_init(&g_world, g_cur_act);
    sn_boss_z1_init(&g_boss1, g_cur_act);
    sn_boss_z2_init(&g_boss2, g_cur_act);
    sn_boss_z3_init(&g_boss3, g_cur_act);
    sn_boss_z4_init(&g_boss4, g_cur_act);
    sn_entities_begin_frame(&g_world);
    step_active_boss();
    sn_entities_mark_prio_end(&g_world);
    sn_entities_step(&g_world, &g_player, &g_terrain, 0u);
    sn_bgm_play(g_cur_act->bgm_id);

    /* Blank display window across full tilemap reset so VRAM writes never tear active scanlines */
    wait_vblank();
    HW_WIN_W = 0u;
    HW_WIN_H = 0u;
    HW_WIN_Y = VIEW_WIN_Y;
    HW_SPR_OFS_Y = VIEW_WIN_Y;
    ui_overlay_clear();
    k2ge_stream_load_parallax(g_cur_act->zone_id);
    spr_render_invalidate_obj_cache();
    k2ge_stream_set_act(g_cur_act);
    k2ge_stream_reset_view(g_player.cam_x, g_player.cam_y);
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

#ifdef SN_DEBUG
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
#endif

static void bank_collected_rings(void)
{
    sn_u16 earned;
    if (g_player.ring_count <= g_respawn_rings) {
        return;
    }
    earned = (sn_u16)(g_player.ring_count - g_respawn_rings);
    if (earned > 0u) {
        sn_u32 total = g_save.ring_bank + (sn_u32)earned;
        if (total > 99999UL) {
            total = 99999UL;
        }
        g_save.ring_bank = total;
        g_save.valid = 1u;
        g_respawn_rings = g_player.ring_count; /* guard against double-banking */
    }
}

static void save_progress_on_clear(void)
{
    bank_collected_rings();
    g_save.valid = 1u;
    g_save.emeralds_mask |= g_player.emeralds_mask;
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
    } else {
        if (g_save.unlocked_act < SN_ACT_IMZ_2) g_save.unlocked_act = SN_ACT_IMZ_2;
        g_save.zones_cleared_hi |= 0x08u; /* Zone 4 cleared */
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
    u8 menu_cursor = 1u;
    u8 clear_lock = 0u;

    /* Clear BIOS ten-minute idle auto-off bit while keeping shutdown active */
    HW_USR_ANSWER &= (u8)0x9F;
    g_vblank_flag = 0u;
    g_vblank_ticks = 0u;
    g_perf_hud = 0u; /* off by default; toggleable in Pause menu (PERF ON/OFF) */
    g_act_idx = 0u;
    g_title_zone = SN_ZONE_NGHZ;
    g_cur_act = sn_act_get(SN_ACT_NGHZ_1);
    g_state = STATE_TITLE;

    __asm(" di");
    for (i = 0u; i < HW_INT_COUNT; i++) {
        HW_INT_VECTORS[i] = isr_none;
    }
    HW_INT_VECTORS[HW_VEC_VBLANK] = isr_vblank;
    __asm(" ei");

    /* Load persistent Flash Save before opening display */
    sn_save_v2_init(&g_save);
    g_player.control_swap = g_save.control_swap;
    g_player.emeralds_mask = g_save.emeralds_mask;

    /* Keep window blanked while initializing Z80 audio, K2GE palettes, and Title Screen */
    wait_vblank();
    HW_WIN_X = 0u;
    HW_WIN_Y = 0u;
    HW_WIN_W = 0u;
    HW_WIN_H = 0u;
    sn_sfx_init();
    k2ge_stream_init();
    spr_render_init();
    ui_overlay_init();
    enter_splash();
    wait_vblank();
    HW_WIN_W = SCREEN_W;
    HW_WIN_H = SCREEN_H;

    for (;;) {
        pad = HW_JOYPAD;
        pressed = (u8)(pad & (u8)(~prev_pad));
        prev_pad = pad;

        /* ---- SPLASH TITLE SCREEN (SA1 Repurposed Art, BEFORE Menu) ---- */
        if (g_state == STATE_SPLASH) {
            if (pressed & (PAD_B | PAD_A | PAD_OPTION)) {
                sn_sfx_play(SN_SFX_MENU_SELECT);
                wait_vblank();
                HW_WIN_W = 0u;
                HW_WIN_H = 0u;
                spr_render_init();
                k2ge_stream_clear_scr1();
                menu_cursor = 1u;
                enter_title(1u);
                wait_vblank();
                HW_WIN_W = SCREEN_W;
                HW_WIN_H = SCREEN_H;
                continue;
            }
            anim_tick++;
            wait_vblank();
            if ((anim_tick & 31u) == 0u) {
                ui_overlay_draw_splash((sn_u8)((anim_tick & 32u) ? 0u : 1u));
            }
            sn_sfx_update();
            continue;
        }

        /* ---- TINY CHAO GARDEN MODE ---- */
        if (g_state == STATE_TCG) {
            u8 redraw = 0u;
            if (pressed & PAD_UP) {
                g_tcg_cursor = (g_tcg_cursor == 0u) ? 2u : (sn_u8)(g_tcg_cursor - 1u);
                sn_sfx_play(SN_SFX_MENU_MOVE);
                redraw = 1u;
            } else if (pressed & PAD_DOWN) {
                g_tcg_cursor = (g_tcg_cursor >= 2u) ? 0u : (sn_u8)(g_tcg_cursor + 1u);
                sn_sfx_play(SN_SFX_MENU_MOVE);
                redraw = 1u;
            }
            if (pressed & (PAD_A | PAD_OPTION)) {
                sn_sfx_play(SN_SFX_MENU_SELECT);
                g_save.valid = 1u;
                sn_save_v2_write(&g_save);
                menu_cursor = 3u;
                enter_title(3u);
                continue;
            }
            if (pressed & PAD_B) {
                if (g_tcg_cursor == 0u) {
                    if ((g_save.chao_flags & 1u) == 0u) {
                        sn_u8 ci;
                        for (ci = 0u; ci < SN_SAVE_CHAO_BYTES; ++ci) {
                            g_save.chao_raw[ci] = 0u;
                        }
                        g_save.chao_flags |= 1u;
                        g_save.chao_raw[TCG_OFF_NAME + 0u] = (sn_u8)'C';
                        g_save.chao_raw[TCG_OFF_NAME + 1u] = (sn_u8)'H';
                        g_save.chao_raw[TCG_OFF_NAME + 2u] = (sn_u8)'A';
                        g_save.chao_raw[TCG_OFF_NAME + 3u] = (sn_u8)'O';
                        g_save.chao_raw[TCG_OFF_CHAO_TYPE] = 0x02u; /* Child Chao */
                        g_save.chao_raw[TCG_OFF_ORIGIN]    = 0x00u; /* TCG_ORIGIN_NGPC */
                        g_save.chao_raw[TCG_OFF_HAPPINESS] = 100u;  /* neutral 100 (range 0..200) */
                        g_save.chao_raw[TCG_OFF_BELLY]     = 50u;   /* range 0..100 */
                        g_save.chao_raw[TCG_OFF_SWIM_LVL]  = 0u;    /* internal 0..99, UI +1 */
                        g_tcg_msg = 4u;
                        sn_sfx_play(SN_SFX_EMERALD);
                    } else {
                        if (g_save.chao_raw[TCG_OFF_HAPPINESS] <= 195u) {
                            g_save.chao_raw[TCG_OFF_HAPPINESS] = (sn_u8)(g_save.chao_raw[TCG_OFF_HAPPINESS] + 5u);
                        }
                        if (g_save.garden_raw[TCG_GARDEN_PETS] < 255u) {
                            g_save.garden_raw[TCG_GARDEN_PETS]++;
                        }
                        g_tcg_msg = 1u;
                        sn_sfx_play(SN_SFX_RING);
                    }
                    g_save.valid = 1u;
                    sn_save_v2_write(&g_save);
                    redraw = 1u;
                } else if (g_tcg_cursor == 1u) {
                    if ((g_save.chao_flags & 1u) != 0u && g_save.ring_bank >= 10u) {
                        g_save.ring_bank -= 10u;
                        if (g_save.chao_raw[TCG_OFF_BELLY] <= 90u) {
                            g_save.chao_raw[TCG_OFF_BELLY] = (sn_u8)(g_save.chao_raw[TCG_OFF_BELLY] + 10u);
                        } else {
                            g_save.chao_raw[TCG_OFF_BELLY] = 100u;
                        }
                        if (g_save.chao_raw[TCG_OFF_SWIM_LVL] < 99u) {
                            g_save.chao_raw[TCG_OFF_SWIM_LVL]++;
                        }
                        if (g_save.garden_raw[TCG_GARDEN_FEEDS] < 255u) {
                            g_save.garden_raw[TCG_GARDEN_FEEDS]++;
                        }
                        g_tcg_msg = 3u;
                        sn_sfx_play(SN_SFX_RING);
                        g_save.valid = 1u;
                        sn_save_v2_write(&g_save);
                    } else {
                        g_tcg_msg = 2u;
                        sn_sfx_play(SN_SFX_MENU_MOVE);
                    }
                    redraw = 1u;
                } else {
                    sn_sfx_play(SN_SFX_MENU_SELECT);
                    g_save.valid = 1u;
                    sn_save_v2_write(&g_save);
                    menu_cursor = 3u;
                    enter_title(3u);
                    continue;
                }
            }
            wait_vblank();
            if (redraw) {
                ui_overlay_draw_tcg(
                    g_tcg_cursor, g_save.ring_bank, g_save.chao_flags,
                    g_save.chao_raw[TCG_OFF_HAPPINESS], g_save.chao_raw[TCG_OFF_BELLY],
                    (sn_u8)(g_save.chao_raw[TCG_OFF_SWIM_LVL] + 1u), g_tcg_msg
                );
            }
            sn_sfx_update();
            continue;
        }

        /* ---- STAGE SELECT & MODE MENU ---- */
        if (g_state == STATE_TITLE) {
            u8 redraw = 0u;
            sn_u8 title_frame;

#ifdef SN_DEBUG
#define TITLE_MENU_MAX 5u
#else
#define TITLE_MENU_MAX 4u
#endif
            if (pressed & PAD_UP) {
                menu_cursor = (menu_cursor == 0u) ? TITLE_MENU_MAX : (u8)(menu_cursor - 1u);
                sn_sfx_play(SN_SFX_MENU_MOVE);
                redraw = 1u;
            } else if (pressed & PAD_DOWN) {
                menu_cursor = (menu_cursor >= TITLE_MENU_MAX) ? 0u : (u8)(menu_cursor + 1u);
                sn_sfx_play(SN_SFX_MENU_MOVE);
                redraw = 1u;
            } else if (pressed & PAD_LEFT) {
                g_title_zone = (g_title_zone == 0u) ? (SN_ZONE_COUNT - 1u) : (sn_u8)(g_title_zone - 1u);
                sn_sfx_play(SN_SFX_MENU_MOVE);
                redraw = 1u;
            } else if (pressed & PAD_RIGHT) {
                g_title_zone = (sn_u8)((g_title_zone + 1u) % SN_ZONE_COUNT);
                sn_sfx_play(SN_SFX_MENU_MOVE);
                redraw = 1u;
            }

            if (pressed & (PAD_B | PAD_A | PAD_OPTION)) {
                sn_sfx_play(SN_SFX_MENU_SELECT);
                if (menu_cursor == 0u) {
                    g_title_zone = (sn_u8)((g_title_zone + 1u) % SN_ZONE_COUNT);
                    redraw = 1u;
                } else if (menu_cursor == 1u) {
                    start_act(zone_act1(g_title_zone));
                    continue;
                } else if (menu_cursor == 2u) {
                    start_act((sn_u8)(zone_act1(g_title_zone) + 1u));
                    continue;
                } else if (menu_cursor == 3u) {
                    enter_tcg();
                    continue;
#ifdef SN_DEBUG
                } else if (menu_cursor == 4u) {
                    if (g_title_zone == SN_ZONE_NGHZ) {
                        start_boss_z1();
                    } else if (g_title_zone == SN_ZONE_SBZ) {
                        start_boss_z2();
                    } else if (g_title_zone == SN_ZONE_CPZ) {
                        start_boss_z3();
                    } else {
                        start_boss_z4();
                    }
                    continue;
#endif
                } else {
                    g_player.control_swap = (u8)!g_player.control_swap;
                    g_save.control_swap = g_player.control_swap;
                    g_save.valid = 1u;
                    sn_save_v2_write(&g_save);
                    redraw = 1u;
                }
            }

            anim_tick++;
            title_frame = (sn_u8)((anim_tick & 64u) ? (SN_FRAME_RUN0 + ((anim_tick >> 2) & 3u)) : SN_FRAME_IDLE);
            wait_vblank();
            if (redraw) {
                const SnActDesc *tact = sn_act_get(zone_act1(g_title_zone));
                HW_PAL_BG[0] = tact->bg_color;
                ui_overlay_draw_title(menu_cursor, g_title_zone, g_player.control_swap, g_player.emeralds_mask);
            }
            spr_render_title_sonic(80, 62, title_frame, anim_tick);
            sn_sfx_update();
            continue;
        }

        /* ---- ACT CLEAR / ZONE CLEAR OVERLAY ---- */
        if (g_state == STATE_ACT_CLEAR) {
            if (clear_lock > 0u) {
                clear_lock--;
            }
            wait_vblank();
            sn_sfx_update();
            if (clear_lock == 0u && (pressed & (PAD_B | PAD_A | PAD_OPTION))) {
                sn_u32 keep_score = g_player.score;
                sn_u32 keep_next1up = g_player.next_1up_score;
                sn_u8  keep_lives = g_player.lives;
                sn_sfx_play(SN_SFX_MENU_SELECT);
                if (g_act_idx == SN_ACT_NGHZ_1) {
                    start_act(SN_ACT_NGHZ_2);
                    g_player.score = keep_score;
                    g_player.next_1up_score = keep_next1up;
                    g_player.lives = keep_lives;
                } else if (g_act_idx == SN_ACT_NGHZ_2) {
                    start_act(SN_ACT_SBZ_1);
                    g_player.score = keep_score;
                    g_player.next_1up_score = keep_next1up;
                    g_player.lives = keep_lives;
                } else if (g_act_idx == SN_ACT_SBZ_1) {
                    start_act(SN_ACT_SBZ_2);
                    g_player.score = keep_score;
                    g_player.next_1up_score = keep_next1up;
                    g_player.lives = keep_lives;
                } else if (g_act_idx == SN_ACT_SBZ_2) {
                    start_act(SN_ACT_CPZ_1);
                    g_player.score = keep_score;
                    g_player.next_1up_score = keep_next1up;
                    g_player.lives = keep_lives;
                } else if (g_act_idx == SN_ACT_CPZ_1) {
                    start_act(SN_ACT_CPZ_2);
                    g_player.score = keep_score;
                    g_player.next_1up_score = keep_next1up;
                    g_player.lives = keep_lives;
                } else if (g_act_idx == SN_ACT_CPZ_2) {
                    start_act(SN_ACT_IMZ_1);
                    g_player.score = keep_score;
                    g_player.next_1up_score = keep_next1up;
                    g_player.lives = keep_lives;
                } else if (g_act_idx == SN_ACT_IMZ_1) {
                    start_act(SN_ACT_IMZ_2);
                    g_player.score = keep_score;
                    g_player.next_1up_score = keep_next1up;
                    g_player.lives = keep_lives;
                } else {
                    menu_cursor = 1u;
                    enter_title(1u);
                }
            }
            continue;
        }

        /* ---- GAME OVER / TIME OVER OVERLAY ---- */
        if (g_state == STATE_GAME_OVER) {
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
                    menu_cursor = 1u;
                    enter_title(1u);
                }
            }
            continue;
        }

        /* ---- PAUSE MENU ON OPTION ---- */
        if (g_state == STATE_PAUSED) {
            u8 redraw = 0u;
            if (pressed & PAD_UP) {
                menu_cursor = (menu_cursor == 0u) ? 4u : (u8)(menu_cursor - 1u);
                sn_sfx_play(SN_SFX_MENU_MOVE);
                redraw = 1u;
            } else if (pressed & PAD_DOWN) {
                menu_cursor = (menu_cursor >= 4u) ? 0u : (u8)(menu_cursor + 1u);
                sn_sfx_play(SN_SFX_MENU_MOVE);
                redraw = 1u;
            }

            if (pressed & PAD_OPTION) {
                g_state = STATE_PLAYING;
                sn_sfx_play(SN_SFX_MENU_SELECT);
                sn_bgm_pause(0u);
                wait_vblank();
                HW_WIN_Y = VIEW_WIN_Y;
                HW_WIN_H = VIEW_WIN_H;
                HW_SPR_OFS_Y = VIEW_WIN_Y;
                g_vblank_ticks = 0u;
                ui_overlay_clear();
                k2ge_stream_load_parallax(g_cur_act->zone_id);
                spr_render_invalidate_obj_cache();
                spr_render_frame(&g_player, &g_world, g_cur_act, anim_tick);
                sn_sfx_update();
                continue;
            }

            if (pressed & (PAD_B | PAD_A)) {
                sn_sfx_play(SN_SFX_MENU_SELECT);
                if (menu_cursor == 0u) {
                    g_state = STATE_PLAYING;
                    sn_bgm_pause(0u);
                    wait_vblank();
                    HW_WIN_Y = VIEW_WIN_Y;
                    HW_WIN_H = VIEW_WIN_H;
                    HW_SPR_OFS_Y = VIEW_WIN_Y;
                    g_vblank_ticks = 0u;
                    ui_overlay_clear();
                    k2ge_stream_load_parallax(g_cur_act->zone_id);
                    spr_render_invalidate_obj_cache();
                    spr_render_frame(&g_player, &g_world, g_cur_act, anim_tick);
                    sn_sfx_update();
                    continue;
                } else if (menu_cursor == 1u) {
                    start_act(g_act_idx);
                    continue;
                } else if (menu_cursor == 2u) {
                    g_player.control_swap = (u8)!g_player.control_swap;
                    g_save.control_swap = g_player.control_swap;
                    g_save.valid = 1u;
                    sn_save_v2_write(&g_save);
                    redraw = 1u;
                } else if (menu_cursor == 3u) {
                    g_perf_hud = (u8)!g_perf_hud;
                    spr_render_set_perf(g_perf_hud, g_perf_peak_ras, g_perf_peak_vb);
                    redraw = 1u;
                } else {
                    bank_collected_rings();
                    sn_save_v2_write(&g_save);
                    menu_cursor = 1u;
                    enter_title(1u);
                    continue;
                }
            }

            wait_vblank();
            if (redraw) {
                ui_overlay_draw_pause(menu_cursor, g_player.control_swap, g_perf_hud, g_act_idx);
            }
            sn_sfx_update();
            continue;
        }

        /* ---- PAUSE TRIGGER ---- */
        if ((pressed & PAD_OPTION) && !g_clear_started) {
            g_state = STATE_PAUSED;
            menu_cursor = 0u;
            sn_bgm_pause(1u);
            sn_sfx_play(SN_SFX_MENU_SELECT);
            wait_vblank();
            /* Stay strictly inside the 160x120 LetterBox window during Pause */
            HW_WIN_Y = VIEW_WIN_Y;
            HW_WIN_H = VIEW_WIN_H;
            HW_SPR_OFS_Y = VIEW_WIN_Y;
            spr_render_hide_gameplay();
            ui_overlay_draw_pause(menu_cursor, g_player.control_swap, g_perf_hud, g_act_idx);
            sn_sfx_update();
            continue;
        }

        /* ---- ACTIVE GAMEPLAY STEP ---- */
        {
            sn_u8 was_dead = g_player.dead_timer;
            sn_u16 t0 = g_perf_hud ? ras_now() : 0u;
            sn_u16 t1 = 0u;
            sn_u16 t2 = 0u;
            sn_player_step(
                &g_player, &g_terrain, pad, pressed,
                g_cur_act->ring_x, g_cur_act->ring_y, g_cur_act->ring_count
            );
            if (g_perf_hud) t1 = ras_now();
            /* Always reset stage rings/entities & active boss HP/intro cleanly whenever Sonic respawns from death */
            if (was_dead > 0u && g_player.dead_timer == 0u && !g_player.game_over) {
                g_player.ring_count = g_respawn_rings;
                sn_entities_on_respawn(&g_world);
                sn_boss_z1_init(&g_boss1, g_cur_act);
                sn_boss_z2_init(&g_boss2, g_cur_act);
                sn_boss_z3_init(&g_boss3, g_cur_act);
                sn_boss_z4_init(&g_boss4, g_cur_act);
                g_invinc_bgm_active = 0u;
                sn_bgm_play(g_cur_act->bgm_id);
            }
            /* Queue Boss ahead of particles/shields so Boss sprites never flicker or lose OAM slots */
            sn_entities_begin_frame(&g_world);
            step_active_boss();
            sn_entities_mark_prio_end(&g_world);
            sn_entities_step(&g_world, &g_player, &g_terrain, anim_tick);
            if (g_perf_hud) {
                t2 = ras_now();
                if (t1 >= t0 && (sn_u16)(t1 - t0) > g_perf_dp) g_perf_dp = (sn_u16)(t1 - t0);
                if (t2 >= t1 && (sn_u16)(t2 - t1) > g_perf_de) g_perf_de = (sn_u16)(t2 - t1);
            }
            /* Build shadow OAM during active display so VBlank only does LDIRW copy */
            {
                sn_u16 ts0 = g_perf_hud ? ras_now() : 0u;
                spr_render_prepare(&g_player, &g_world, g_cur_act, anim_tick);
                if (g_perf_hud) {
                    sn_u16 ts1 = ras_now();
                    if (ts1 >= ts0 && (sn_u16)(ts1 - ts0) > g_perf_ds) g_perf_ds = (sn_u16)(ts1 - ts0);
                }
            }
        }
        anim_tick++;

        /* Restore stage/boss BGM cleanly when Invincibility expires */
        if (g_player.invinc_timer > 0u) {
            g_invinc_bgm_active = 1u;
        } else if (g_invinc_bgm_active && !g_player.act_cleared && !g_player.game_over) {
            sn_u8 resume_bgm = g_cur_act->bgm_id;
            g_invinc_bgm_active = 0u;
            if (g_cur_act->has_boss) {
                if (g_cur_act->zone_id == SN_ZONE_IMZ && g_boss4.state >= SN_B4_INTRO_DESCEND && g_boss4.state < SN_B4_EXPLODE) {
                    resume_bgm = SN_BGM_BOSS_1;
                } else if (g_cur_act->zone_id == SN_ZONE_CPZ && g_boss3.state >= SN_B3_INTRO_PIPES && g_boss3.state < SN_B3_EXPLODE) {
                    resume_bgm = SN_BGM_BOSS_1;
                } else if (g_cur_act->zone_id == SN_ZONE_SBZ && g_boss2.state >= SN_B2_INTRO_DROP && g_boss2.state < SN_B2_EXPLODE) {
                    resume_bgm = SN_BGM_BOSS_1;
                } else if (g_cur_act->zone_id == SN_ZONE_NGHZ && g_boss1.state >= SN_BOSS_INTRO && g_boss1.state < SN_BOSS_EXPLODE) {
                    resume_bgm = SN_BGM_BOSS_1;
                } else if (g_cur_act->zone_id == SN_ZONE_NGHZ && (g_boss1.state == SN_BOSS_CHASE_SHOCK || g_boss1.state == SN_BOSS_CHASE_FLEE)) {
                    resume_bgm = SN_BGM_BOSS_INTRO;
                }
            }
            sn_bgm_play(resume_bgm);
        }

        if (g_player.game_over) {
            g_state = STATE_GAME_OVER;
            clear_lock = 45u;
            g_invinc_bgm_active = 0u;
            sn_bgm_play(SN_BGM_GAME_OVER);
            wait_vblank();
            HW_WIN_Y = 0u;
            HW_WIN_H = SCREEN_H;
            HW_SPR_OFS_Y = 0u;
            spr_render_hide_gameplay();
            ui_overlay_draw_game_over(g_player.time_over, g_player.score);
            sn_sfx_update();
            continue;
        }

        if (g_player.act_cleared) {
            if (!g_clear_started) {
                g_clear_started = 1u;
                g_clear_delay = g_cur_act->has_boss ? 110u : 135u;
                g_invinc_bgm_active = 0u;
                sn_bgm_play(g_cur_act->has_boss ? SN_BGM_BOSS_CLEAR : SN_BGM_ACT_CLEAR);
            } else if (g_clear_delay > 0u) {
                g_clear_delay--;
            } else {
                sn_u32 tb = sn_calc_time_bonus(g_player.timer_secs);
                sn_u32 rb = (sn_u32)g_player.ring_count * 100UL;
                sn_player_add_score32(&g_player, tb + rb);
                g_state = STATE_ACT_CLEAR;
                clear_lock = 30u;
                save_progress_on_clear();
                wait_vblank();
                HW_WIN_Y = 0u;
                HW_WIN_H = SCREEN_H;
                HW_SPR_OFS_Y = 0u;
                spr_render_hide_gameplay();
                ui_overlay_draw_act_clear(
                    g_act_idx, g_player.ring_count, g_player.timer_secs, g_player.emerald_awarded, g_player.score
                );
                sn_sfx_update();
                continue;
            }
        }

        /* Measure HW_RAS_V scanlines elapsed since last VBlank start (scanline 152) */
        if (g_perf_hud) {
            sn_u8  ras = HW_RAS_V;
            sn_u8  vb_pre = g_vblank_ticks;
            sn_u16 used = (ras >= 152u) ? (sn_u16)(ras - 152u) : (sn_u16)(ras + 47u);
            if (vb_pre > 0u) {
                used = (sn_u16)(used + (sn_u16)vb_pre * 199u);
            }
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

        /* Commit shadow OAM (LDIRW), tilemap scroll, water backdrop tint, and Z80 audio writes strictly in VBlank */
        wait_vblank();
        g_vblank_ticks = 0u;
        if (g_cur_act->water_level > 0) {
            HW_PAL_BG[0] = (g_player.underwater || (g_player.cam_y + 60 > g_cur_act->water_level))
                ? 0x0940u
                : g_cur_act->bg_color;
        }
        if (g_perf_hud) {
            sn_u16 tr0 = ras_now();
            sn_u16 tr1;
            sn_u16 tr2;
            spr_render_commit();
            tr1 = ras_now();
            k2ge_stream_update(g_player.cam_x, g_player.cam_y);
            tr2 = ras_now();
            if (tr1 >= tr0 && (sn_u16)(tr1 - tr0) > g_perf_ds) g_perf_ds = (sn_u16)(tr1 - tr0);
            if (tr2 >= tr1 && (sn_u16)(tr2 - tr1) > g_perf_dk) g_perf_dk = (sn_u16)(tr2 - tr1);
        } else {
            spr_render_commit();
            k2ge_stream_update(g_player.cam_x, g_player.cam_y);
        }
        sn_sfx_update();
    }
}
