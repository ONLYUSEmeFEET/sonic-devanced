#include "ui_overlay.h"
#include "../hw/ngpc_regs.h"
#include "../../build/gen_assets/nghz_act1_gfx.h"

/*
 * Resident 32-tile HUD + Pause font mapping at NGHZ1_HUD_VRAM_BASE (480..511):
 *   0..9  : '0'..'9'
 *   10    : ':'
 *   11    : mini ring
 *   12    : mini Sonic life icon
 *   13..28: A B C D E G J L M N O P R S T U
 *   29    : '>'
 *   30    : '-'
 *   31    : solid panel background fill
 */

#define UI_TILE_FILL (NGHZ1_HUD_VRAM_BASE + 31u)

static sn_u16 char_to_tile(char c) {
    if (c >= '0' && c <= '9') return (sn_u16)(NGHZ1_HUD_VRAM_BASE + (sn_u16)(c - '0'));
    switch (c) {
        case ':': return (sn_u16)(NGHZ1_HUD_VRAM_BASE + 10u);
        case 'A': return (sn_u16)(NGHZ1_HUD_VRAM_BASE + 13u);
        case 'B': return (sn_u16)(NGHZ1_HUD_VRAM_BASE + 14u);
        case 'C': return (sn_u16)(NGHZ1_HUD_VRAM_BASE + 15u);
        case 'D': return (sn_u16)(NGHZ1_HUD_VRAM_BASE + 16u);
        case 'E': return (sn_u16)(NGHZ1_HUD_VRAM_BASE + 17u);
        case 'G': return (sn_u16)(NGHZ1_HUD_VRAM_BASE + 18u);
        case 'J': return (sn_u16)(NGHZ1_HUD_VRAM_BASE + 19u);
        case 'L': return (sn_u16)(NGHZ1_HUD_VRAM_BASE + 20u);
        case 'M': return (sn_u16)(NGHZ1_HUD_VRAM_BASE + 21u);
        case 'N': return (sn_u16)(NGHZ1_HUD_VRAM_BASE + 22u);
        case 'O': return (sn_u16)(NGHZ1_HUD_VRAM_BASE + 23u);
        case 'P': return (sn_u16)(NGHZ1_HUD_VRAM_BASE + 24u);
        case 'R': return (sn_u16)(NGHZ1_HUD_VRAM_BASE + 25u);
        case 'S': return (sn_u16)(NGHZ1_HUD_VRAM_BASE + 26u);
        case 'T': return (sn_u16)(NGHZ1_HUD_VRAM_BASE + 27u);
        case 'U': return (sn_u16)(NGHZ1_HUD_VRAM_BASE + 28u);
        case '>': return (sn_u16)(NGHZ1_HUD_VRAM_BASE + 29u);
        case '-': return (sn_u16)(NGHZ1_HUD_VRAM_BASE + 30u);
        default:  return UI_TILE_FILL;
    }
}

static void draw_box(sn_u8 x0, sn_u8 y0, sn_u8 w, sn_u8 h) {
    sn_u8 x;
    sn_u8 y;
    for (y = y0; y < (sn_u8)(y0 + h); ++y) {
        for (x = x0; x < (sn_u8)(x0 + w); ++x) {
            HW_SCR2_MAP[((sn_u16)y << 5) | (sn_u16)x] = SCR_ENTRY(UI_TILE_FILL, 0u, 0u, 0u);
        }
    }
}

static void draw_text(sn_u8 x, sn_u8 y, const char *s) {
    while (*s && x < 20u) {
        sn_u16 tid = char_to_tile(*s);
        HW_SCR2_MAP[((sn_u16)y << 5) | (sn_u16)x] = SCR_ENTRY(tid, 0u, 0u, 0u);
        x++;
        s++;
    }
}

void ui_overlay_clear(void) {
    sn_u16 i;
    for (i = 0u; i < 640u; ++i) {
        HW_SCR2_MAP[i] = 0u;
    }
    HW_SCR2_OFS_X = 0u;
    HW_SCR2_OFS_Y = 0u;
    HW_SCR_PRIO = 0x00u; /* SCR1 in front, SCR2 blank */
}

void ui_overlay_draw_pause(sn_u8 cursor, sn_u8 control_swap) {
    ui_overlay_clear();
    HW_SCR_PRIO = 0x80u; /* Bring SCR2 in front of SCR1 for crisp Pause box */
    draw_box(2u, 5u, 16u, 9u);
    draw_text(7u, 6u, "PAUSED");
    draw_text(4u, 8u,  (cursor == 0u) ? "> RESUME" : "  RESUME");
    draw_text(4u, 10u, (cursor == 1u) ? "> RESTART ACT" : "  RESTART ACT");
    if (control_swap) {
        draw_text(4u, 12u, (cursor == 2u) ? "> CTRL A-JMP" : "  CTRL A-JMP");
    } else {
        draw_text(4u, 12u, (cursor == 2u) ? "> CTRL B-JMP" : "  CTRL B-JMP");
    }
}

void ui_overlay_draw_act_clear(sn_u16 ring_count, sn_u8 emerald_awarded) {
    (void)ring_count; /* Live ring count remains crisp on the top-left HUD */
    ui_overlay_clear();
    HW_SCR_PRIO = 0x80u;
    draw_box(2u, 5u, 16u, 9u);
    draw_text(5u, 6u, "ACT CLEAR");
    if (emerald_awarded) {
        draw_text(4u, 9u, "EMERALD GET");
    }
    draw_text(6u, 12u, "PRESS B");
}
