/*
 * Sonic Devanced - Neo Geo Pocket Color Native Port (Phase 3)
 *
 * Playable Neo Green Hill Zone Act 1 at 160x120 (Y = 16) K2GE hardware
 * LetterBox mode with:
 *   - Bit-exact SonicN / Sonic Advance 1 collision (src/core/sn_terrain.c)
 *   - Option A clean tropical sky backdrop + lossless dynamic 2bpp FG streaming
 *   - Dual-layer 6-color Sonic sprites + 291 canonical Gold Rings + HUD counter
 *   - Extended dynamic lookahead camera (X = 48 right / X = 112 left)
 *   - Controls: D-Pad Move/Crouch, A/B Jump, Down+A/B Spindash, OPTION LetterBox/152p
 */

#include "hw/ngpc_regs.h"
#include "core/sn_terrain.h"
#include "core/sn_player.h"
#include "ngpc/k2ge_stream.h"
#include "ngpc/spr_render.h"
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
 * Global state (kept compact inside 11 KiB NGPC user RAM)
 * -------------------------------------------------------------------------- */
static volatile u8   g_vblank_flag;
static SnTerrainCtx  g_terrain;
static SnPlayerState g_player;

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

static void apply_viewport(u8 letterbox, u8 *out_win_y, u8 *out_win_h)
{
    if (letterbox) {
        /* 160x120 centered inside 160x152 (exact SonicN LetterBox height) */
        HW_WIN_X = 0;
        HW_WIN_Y = 16;
        HW_WIN_W = SCREEN_W;
        HW_WIN_H = 120;
        *out_win_y = 16u;
        *out_win_h = 120u;
    } else {
        HW_WIN_X = 0;
        HW_WIN_Y = 0;
        HW_WIN_W = SCREEN_W;
        HW_WIN_H = SCREEN_H;
        *out_win_y = 0u;
        *out_win_h = SCREEN_H;
    }
}

/* --------------------------------------------------------------------------
 * Entry point
 * -------------------------------------------------------------------------- */
void main(void)
{
    u8 i;
    u8 letterbox = 1u;
    u8 viewport_dirty = 0u;
    u8 win_y = 16u;
    u8 win_h = 120u;
    u8 prev_pad = 0u;
    u8 pad;
    u8 pressed;
    u8 anim_tick = 0u;

    /* Clear BIOS ten-minute idle auto-off bit while keeping shutdown active */
    HW_USR_ANSWER &= (u8)0x9F;
    g_vblank_flag = 0u;

    __asm(" di");
    for (i = 0u; i < HW_INT_COUNT; i++) {
        HW_INT_VECTORS[i] = isr_none;
    }
    HW_INT_VECTORS[HW_VEC_VBLANK] = isr_vblank;
    __asm(" ei");

    /* Wait for clean VBlank before initializing K2GE palettes, VRAM, and sprites */
    wait_vblank();

    apply_viewport(letterbox, &win_y, &win_h);
    k2ge_stream_init();
    spr_render_init();

    /* Bind bit-exact NGHZ Act 1 collision map and spawn Sonic on the starting beach */
    g_terrain.map = &g_nghz1_coll_map;
    sn_div12_caches_clear(&g_terrain);
    sn_player_init(&g_player, &g_terrain, 112, 430, win_h);

    /* Initial full viewport upload */
    k2ge_stream_reset_view(g_player.cam_x, g_player.cam_y, win_y, win_h);
    spr_render_frame(
        g_player.cam_x, g_player.cam_y, win_y, win_h,
        (sn_s16)(g_player.qWorldX >> 8), (sn_s16)(g_player.qWorldY >> 8),
        g_player.anim_frame, g_player.facing_left,
        g_player.ring_bits, g_player.ring_count, anim_tick
    );

    for (;;) {
        /* 1. Read joypad and advance fixed-point simulation during active scan */
        pad = HW_JOYPAD;
        pressed = (u8)(pad & (u8)(~prev_pad));
        prev_pad = pad;

        if (pressed & PAD_OPTION) {
            letterbox = (u8)!letterbox;
            viewport_dirty = 1u;
            win_y = letterbox ? 16u : 0u;
            win_h = letterbox ? 120u : SCREEN_H;
        }

        sn_player_step(
            &g_player, &g_terrain, pad, pressed,
            g_nghz1_ring_spawn_x, g_nghz1_ring_spawn_y,
            NGHZ1_RING_SPAWN_COUNT, win_h
        );
        anim_tick++;

        /* 2. Commit all K2GE window, sprite/OAM, tilemap, tile cache, and scroll writes in VBlank */
        wait_vblank();
        if (viewport_dirty) {
            apply_viewport(letterbox, &win_y, &win_h);
            viewport_dirty = 0u;
        }
        spr_render_frame(
            g_player.cam_x, g_player.cam_y, win_y, win_h,
            (sn_s16)(g_player.qWorldX >> 8), (sn_s16)(g_player.qWorldY >> 8),
            g_player.anim_frame, g_player.facing_left,
            g_player.ring_bits, g_player.ring_count, anim_tick
        );
        k2ge_stream_update(g_player.cam_x, g_player.cam_y, win_y, win_h);
    }
}
