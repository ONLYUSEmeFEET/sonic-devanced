/*
 * Sonic Devanced - Neo Geo Pocket Color Native Port (Phase 4)
 *
 * Complete playable Neo Green Hill Zone Act 1 at native 160x152 K2GE:
 *   - Bit-exact SonicN / Sonic Advance 1 collision (src/core/sn_terrain.c)
 *   - 360-degree 4-quadrant loop physics + retail layer switchers
 *   - Option A solid sky backdrop + lossless ref-counted dynamic FG streaming
 *   - 18-frame dual-layer 6-color Sonic + 291 rings + 115 interactables +
 *     13 item boxes + 27 badniks (5 Zone 1 types) + compact 10-sprite HUD
 *   - Physical NGPC ergonomics: B Jump/Air-Dash/Spindash, A Somersault/Insta-Shield,
 *     OPTION Pause (Resume / Restart Act / Control Swap) on SCR2 overlay
 *   - Goal Ring clear with 50+ rings awards Chaos Emerald #1
 */

#include "hw/ngpc_regs.h"
#include "core/sn_terrain.h"
#include "core/sn_player.h"
#include "core/sn_entities.h"
#include "ngpc/k2ge_stream.h"
#include "ngpc/spr_render.h"
#include "ngpc/ui_overlay.h"
#include "../build/gen_assets/nghz_act1_coll.h"
#include "../build/gen_assets/nghz_act1_gfx.h"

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
 * Global state (kept compact inside 11 KiB NGPC user RAM, zero .data)
 * -------------------------------------------------------------------------- */
static volatile u8   g_vblank_flag;
static SnTerrainCtx  g_terrain;
static SnPlayerState g_player;
static SnEntityWorld g_world;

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
}

static void wait_vblank(void)
{
    g_vblank_flag = 0;
    while (!g_vblank_flag) {
    }
}

static void start_nghz_act1(void)
{
    g_terrain.map = &g_nghz1_coll_map;
    sn_div12_caches_clear(&g_terrain);
    sn_player_init(&g_player, &g_terrain, 112, 430);
    sn_entities_init(&g_world);
    sn_entities_step(&g_world, &g_player, &g_terrain, 0u);
    wait_vblank();
    ui_overlay_clear();
    k2ge_stream_reset_view(g_player.cam_x, g_player.cam_y);
    spr_render_frame(&g_player, &g_world, 0u);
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
    u8 paused = 0u;
    u8 pause_cursor = 0u;
    u8 clear_shown = 0u;

    /* Clear BIOS ten-minute idle auto-off bit while keeping shutdown active */
    HW_USR_ANSWER &= (u8)0x9F;
    g_vblank_flag = 0u;
    g_player.control_swap = 0u;
    g_player.emeralds_mask = 0u;

    __asm(" di");
    for (i = 0u; i < HW_INT_COUNT; i++) {
        HW_INT_VECTORS[i] = isr_none;
    }
    HW_INT_VECTORS[HW_VEC_VBLANK] = isr_vblank;
    __asm(" ei");

    /* Keep window blanked while initializing K2GE palettes, VRAM font, and first screen */
    wait_vblank();
    HW_WIN_X = 0u;
    HW_WIN_Y = 0u;
    HW_WIN_W = 0u;
    HW_WIN_H = 0u;
    k2ge_stream_init();
    spr_render_init();
    start_nghz_act1();
    wait_vblank();
    HW_WIN_W = SCREEN_W;
    HW_WIN_H = SCREEN_H;

    for (;;) {
        pad = HW_JOYPAD;
        pressed = (u8)(pad & (u8)(~prev_pad));
        prev_pad = pad;

        /* ---- ACT CLEAR OVERLAY ---- */
        if (g_player.act_cleared) {
            if (!clear_shown) {
                wait_vblank();
                spr_render_hide_gameplay();
                ui_overlay_draw_act_clear(g_player.ring_count, g_player.emerald_awarded);
                clear_shown = 1u;
            } else {
                wait_vblank();
            }
            if (pressed & (PAD_B | PAD_A | PAD_OPTION)) {
                clear_shown = 0u;
                start_nghz_act1();
            }
            continue;
        }

        /* ---- PAUSE MENU ON OPTION ---- */
        if (paused) {
            u8 redraw = 0u;
            if (pressed & PAD_UP) {
                pause_cursor = (pause_cursor == 0u) ? 2u : (u8)(pause_cursor - 1u);
                redraw = 1u;
            } else if (pressed & PAD_DOWN) {
                pause_cursor = (pause_cursor >= 2u) ? 0u : (u8)(pause_cursor + 1u);
                redraw = 1u;
            }

            if (pressed & PAD_OPTION) {
                paused = 0u;
                wait_vblank();
                ui_overlay_clear();
                spr_render_frame(&g_player, &g_world, anim_tick);
                continue;
            }

            if (pressed & (PAD_B | PAD_A)) {
                if (pause_cursor == 0u) {
                    paused = 0u;
                    wait_vblank();
                    ui_overlay_clear();
                    spr_render_frame(&g_player, &g_world, anim_tick);
                    continue;
                } else if (pause_cursor == 1u) {
                    paused = 0u;
                    clear_shown = 0u;
                    start_nghz_act1();
                    continue;
                } else {
                    g_player.control_swap = (u8)!g_player.control_swap;
                    redraw = 1u;
                }
            }

            wait_vblank();
            if (redraw) {
                ui_overlay_draw_pause(pause_cursor, g_player.control_swap);
            }
            continue;
        }

        if (pressed & PAD_OPTION) {
            paused = 1u;
            pause_cursor = 0u;
            wait_vblank();
            spr_render_hide_gameplay();
            ui_overlay_draw_pause(pause_cursor, g_player.control_swap);
            continue;
        }

        /* ---- ACTIVE GAMEPLAY STEP ---- */
        sn_player_step(
            &g_player, &g_terrain, pad, pressed,
            g_nghz1_ring_spawn_x, g_nghz1_ring_spawn_y,
            NGHZ1_RING_SPAWN_COUNT
        );
        sn_entities_step(&g_world, &g_player, &g_terrain, anim_tick);
        anim_tick++;

        /* Commit all K2GE sprite/OAM, tilemap, tile cache, and scroll writes in VBlank */
        wait_vblank();
        spr_render_frame(&g_player, &g_world, anim_tick);
        k2ge_stream_update(g_player.cam_x, g_player.cam_y);
    }
}
