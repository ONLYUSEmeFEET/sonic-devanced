#include "ui_overlay.h"
#include "spr_render.h"
#include "../hw/ngpc_regs.h"
#include "../core/sn_player.h"
#include "../../build/gen_assets/nghz_act1_gfx.h"

/*
 * Resident 32-tile HUD + UI font at NGHZ1_HUD_VRAM_BASE (480..511):
 *   0..9  : '0'..'9'
 *   10    : ':'
 *   11    : mini ring
 *   12    : mini Sonic life icon
 *   13..28: A B C D E G J L M N O P R S T U
 *   29    : '>'
 *   30    : '-'
 *   31    : solid panel background fill
 *
 * Temporary UI-only extended alphabet loaded into 454..463 (inside object
 * VRAM pool 416..463 while gameplay sprites are hidden):
 *   0..9  : F H I K Q V W X Y Z
 */

#define UI_TILE_FILL      (NGHZ1_HUD_VRAM_BASE + 31u)
#define UI_DIG_FONT_BASE  442u /* 11 tiles: '0'..'9', ':' with solid navy bg */
#define UI_EXT_FONT_BASE  454u /* 10 tiles: F H I K Q V W X Y Z with solid navy bg */

static sn_u8 s_ext_font_loaded;

static const sn_u8 s_dig_glyphs[11][8] = {
    { 0x3C, 0x66, 0x6E, 0x76, 0x66, 0x66, 0x3C, 0x00 }, /* 0 */
    { 0x18, 0x38, 0x18, 0x18, 0x18, 0x18, 0x7E, 0x00 }, /* 1 */
    { 0x3C, 0x66, 0x06, 0x1C, 0x30, 0x60, 0x7E, 0x00 }, /* 2 */
    { 0x3C, 0x66, 0x06, 0x1C, 0x06, 0x66, 0x3C, 0x00 }, /* 3 */
    { 0x0C, 0x1C, 0x3C, 0x6C, 0x7E, 0x0C, 0x0C, 0x00 }, /* 4 */
    { 0x7E, 0x60, 0x7C, 0x06, 0x06, 0x66, 0x3C, 0x00 }, /* 5 */
    { 0x3C, 0x60, 0x7C, 0x66, 0x66, 0x66, 0x3C, 0x00 }, /* 6 */
    { 0x7E, 0x06, 0x0C, 0x18, 0x30, 0x30, 0x30, 0x00 }, /* 7 */
    { 0x3C, 0x66, 0x66, 0x3C, 0x66, 0x66, 0x3C, 0x00 }, /* 8 */
    { 0x3C, 0x66, 0x66, 0x3E, 0x06, 0x0C, 0x38, 0x00 }, /* 9 */
    { 0x00, 0x18, 0x18, 0x00, 0x18, 0x18, 0x00, 0x00 }  /* : */
};

static const sn_u8 s_ext_glyphs[10][8] = {
    { 0x7E, 0x60, 0x60, 0x7C, 0x60, 0x60, 0x60, 0x00 }, /* 0: F */
    { 0x66, 0x66, 0x66, 0x7E, 0x66, 0x66, 0x66, 0x00 }, /* 1: H */
    { 0x3C, 0x18, 0x18, 0x18, 0x18, 0x18, 0x3C, 0x00 }, /* 2: I */
    { 0x66, 0x6C, 0x78, 0x70, 0x78, 0x6C, 0x66, 0x00 }, /* 3: K */
    { 0x3C, 0x66, 0x66, 0x66, 0x6A, 0x6C, 0x36, 0x00 }, /* 4: Q */
    { 0xC3, 0x66, 0x66, 0x66, 0x3C, 0x18, 0x18, 0x00 }, /* 5: V */
    { 0x63, 0x63, 0x63, 0x6B, 0x7F, 0x77, 0x63, 0x00 }, /* 6: W */
    { 0x66, 0x66, 0x3C, 0x18, 0x3C, 0x66, 0x66, 0x00 }, /* 7: X */
    { 0x66, 0x66, 0x66, 0x3C, 0x18, 0x18, 0x18, 0x00 }, /* 8: Y */
    { 0x7E, 0x06, 0x0C, 0x18, 0x30, 0x60, 0x7E, 0x00 }  /* 9: Z */
};

static void load_ext_font(void) {
    sn_u8 g;
    sn_u8 r;
    sn_u8 c;
    volatile u16 *dst;

    if (s_ext_font_loaded) {
        return;
    }

    /* Invalidate object VRAM cache because 442..463 overlaps the 416..463 pool */
    spr_render_invalidate_obj_cache();

    for (g = 0u; g < 11u; ++g) {
        dst = HW_TILE_DATA + (((u32)UI_DIG_FONT_BASE + (u32)g) << 3);
        for (r = 0u; r < 8u; ++r) {
            sn_u8 bits = s_dig_glyphs[g][r];
            sn_u16 word = 0u;
            for (c = 0u; c < 8u; ++c) {
                sn_u16 ci = (bits & (sn_u8)(0x80u >> c)) ? 3u : 1u;
                word |= (sn_u16)(ci << (14u - (sn_u16)c * 2u));
            }
            dst[r] = word;
        }
    }

    for (g = 0u; g < 10u; ++g) {
        dst = HW_TILE_DATA + (((u32)UI_EXT_FONT_BASE + (u32)g) << 3);
        for (r = 0u; r < 8u; ++r) {
            sn_u8 bits = s_ext_glyphs[g][r];
            sn_u16 word = 0u;
            for (c = 0u; c < 8u; ++c) {
                sn_u16 ci = (bits & (sn_u8)(0x80u >> c)) ? 3u : 1u;
                word |= (sn_u16)(ci << (14u - (sn_u16)c * 2u));
            }
            dst[r] = word;
        }
    }
    s_ext_font_loaded = 1u;
}

static sn_u16 char_to_tile(char c) {
    if (c >= '0' && c <= '9') return (sn_u16)(UI_DIG_FONT_BASE + (sn_u16)(c - '0'));
    switch (c) {
        case ':': return (sn_u16)(UI_DIG_FONT_BASE + 10u);
        case 'A': return (sn_u16)(NGHZ1_HUD_VRAM_BASE + 13u);
        case 'B': return (sn_u16)(NGHZ1_HUD_VRAM_BASE + 14u);
        case 'C': return (sn_u16)(NGHZ1_HUD_VRAM_BASE + 15u);
        case 'D': return (sn_u16)(NGHZ1_HUD_VRAM_BASE + 16u);
        case 'E': return (sn_u16)(NGHZ1_HUD_VRAM_BASE + 17u);
        case 'F': return (sn_u16)(UI_EXT_FONT_BASE + 0u);
        case 'G': return (sn_u16)(NGHZ1_HUD_VRAM_BASE + 18u);
        case 'H': return (sn_u16)(UI_EXT_FONT_BASE + 1u);
        case 'I': return (sn_u16)(UI_EXT_FONT_BASE + 2u);
        case 'J': return (sn_u16)(NGHZ1_HUD_VRAM_BASE + 19u);
        case 'K': return (sn_u16)(UI_EXT_FONT_BASE + 3u);
        case 'L': return (sn_u16)(NGHZ1_HUD_VRAM_BASE + 20u);
        case 'M': return (sn_u16)(NGHZ1_HUD_VRAM_BASE + 21u);
        case 'N': return (sn_u16)(NGHZ1_HUD_VRAM_BASE + 22u);
        case 'O': return (sn_u16)(NGHZ1_HUD_VRAM_BASE + 23u);
        case 'P': return (sn_u16)(NGHZ1_HUD_VRAM_BASE + 24u);
        case 'Q': return (sn_u16)(UI_EXT_FONT_BASE + 4u);
        case 'R': return (sn_u16)(NGHZ1_HUD_VRAM_BASE + 25u);
        case 'S': return (sn_u16)(NGHZ1_HUD_VRAM_BASE + 26u);
        case 'T': return (sn_u16)(NGHZ1_HUD_VRAM_BASE + 27u);
        case 'U': return (sn_u16)(NGHZ1_HUD_VRAM_BASE + 28u);
        case 'V': return (sn_u16)(UI_EXT_FONT_BASE + 5u);
        case 'W': return (sn_u16)(UI_EXT_FONT_BASE + 6u);
        case 'X': return (sn_u16)(UI_EXT_FONT_BASE + 7u);
        case 'Y': return (sn_u16)(UI_EXT_FONT_BASE + 8u);
        case 'Z': return (sn_u16)(UI_EXT_FONT_BASE + 9u);
        case '>': return (sn_u16)(NGHZ1_HUD_VRAM_BASE + 29u);
        case '-': return (sn_u16)(NGHZ1_HUD_VRAM_BASE + 30u);
        default:  return UI_TILE_FILL;
    }
}

static void draw_box(sn_u8 x0, sn_u8 y0, sn_u8 w, sn_u8 h, sn_u8 pal) {
    sn_u8 x;
    sn_u8 y;
    for (y = y0; y < (sn_u8)(y0 + h); ++y) {
        for (x = x0; x < (sn_u8)(x0 + w); ++x) {
            HW_SCR2_MAP[((sn_u16)y << 5) | (sn_u16)x] = SCR_ENTRY(UI_TILE_FILL, pal, 0u, 0u);
        }
    }
}

static void draw_text_pal(sn_u8 x, sn_u8 y, const char *s, sn_u8 pal) {
    while (*s && x < 20u) {
        sn_u16 tid = char_to_tile(*s);
        HW_SCR2_MAP[((sn_u16)y << 5) | (sn_u16)x] = SCR_ENTRY(tid, pal, 0u, 0u);
        x++;
        s++;
    }
}

static void draw_text(sn_u8 x, sn_u8 y, const char *s) {
    draw_text_pal(x, y, s, 0u);
}

static void draw_u16(sn_u8 x, sn_u8 y, sn_u16 val, sn_u8 pal) {
    char buf[6];
    sn_u8 i = 0u;
    sn_u16 d;
    if (val >= 10000u) { d = val / 10000u; buf[i++] = (char)('0' + d); val = (sn_u16)(val - d * 10000u); }
    if (i > 0u || val >= 1000u) { d = val / 1000u; buf[i++] = (char)('0' + d); val = (sn_u16)(val - d * 1000u); }
    if (i > 0u || val >= 100u)  { d = val / 100u;  buf[i++] = (char)('0' + d); val = (sn_u16)(val - d * 100u); }
    if (i > 0u || val >= 10u)   { d = val / 10u;   buf[i++] = (char)('0' + d); val = (sn_u16)(val - d * 10u); }
    buf[i++] = (char)('0' + val);
    buf[i] = '\0';
    draw_text_pal(x, y, buf, pal);
}

static void draw_u32(sn_u8 x, sn_u8 y, sn_u32 val, sn_u8 pal) {
    static const sn_u32 k_pow10[6] = { 100000u, 10000u, 1000u, 100u, 10u, 1u };
    char buf[7];
    sn_u8 i = 0u;
    sn_u8 p;
    if (val > 999999u) val = 999999u;
    for (p = 0u; p < 6u; ++p) {
        sn_u32 unit = k_pow10[p];
        sn_u8 d = 0u;
        while (val >= unit) {
            val -= unit;
            d++;
        }
        if (i > 0u || d > 0u || p == 5u) {
            buf[i++] = (char)('0' + d);
        }
    }
    buf[i] = '\0';
    draw_text_pal(x, y, buf, pal);
}

static sn_u8 count_emeralds(sn_u8 mask) {
    sn_u8 c = 0u;
    sn_u8 i;
    for (i = 0u; i < 7u; ++i) {
        if (mask & (sn_u8)(1u << i)) c++;
    }
    return c;
}

void ui_overlay_init(void) {
    s_ext_font_loaded = 0u;
}

void ui_overlay_clear(void) {
    sn_u16 i;
    for (i = 0u; i < 640u; ++i) {
        HW_SCR2_MAP[i] = 0u;
    }
    HW_SCR2_OFS_X = 0u;
    HW_SCR2_OFS_Y = 0u;
    HW_SCR_PRIO = 0x00u;
    s_ext_font_loaded = 0u;
}

static void clear_scr2_keep_font(void) {
    sn_u16 i;
    for (i = 0u; i < 640u; ++i) {
        HW_SCR2_MAP[i] = 0u;
    }
    HW_SCR2_OFS_X = 0u;
    HW_SCR2_OFS_Y = 0u;
}

void ui_overlay_draw_splash(sn_u8 blink_on) {
    load_ext_font();
    clear_scr2_keep_font();
    HW_SCR_PRIO = 0x80u; /* SCR2 prompt in front of SCR1 SA1 title art */
    if (blink_on) {
        draw_box(3u, 15u, 14u, 3u, 0u);
        draw_text_pal(4u, 16u, "PRESS START", 1u);
    }
}

void ui_overlay_draw_title(sn_u8 cursor, sn_u8 zone_id, sn_u8 control_swap, sn_u8 emeralds_mask) {
    sn_u8 ec = count_emeralds(emeralds_mask);
    load_ext_font();
    clear_scr2_keep_font();
    HW_SCR_PRIO = 0x80u;

    /* Top title banner over active Zone backdrop */
    draw_box(1u, 1u, 18u, 4u, 1u);
    draw_text_pal(3u, 2u, "SONIC DEVANCED", 1u);
    if (zone_id == 0u) {
        draw_text_pal(3u, 3u, "Z1 GREEN HILL", 0u);
    } else if (zone_id == 1u) {
        draw_text_pal(3u, 3u, "Z2 SECRET BASE", 0u);
    } else if (zone_id == 2u) {
        draw_text_pal(2u, 3u, "Z3 CASINO PRDS", 0u);
    } else {
        draw_text_pal(2u, 3u, "Z4 ICE MOUNTN", 0u);
    }

    /* Permanent Zone & Stage Select + Tiny Chao Garden menu */
    draw_box(1u, 9u, 18u, 9u, 0u);
    if (zone_id == 0u) {
        draw_text_pal(2u, 10u, (cursor == 0u) ? "> ZONE: Z1 NGHZ" : "  ZONE: Z1 NGHZ", 2u);
    } else if (zone_id == 1u) {
        draw_text_pal(2u, 10u, (cursor == 0u) ? "> ZONE: Z2 SBZ" : "  ZONE: Z2 SBZ", 2u);
    } else if (zone_id == 2u) {
        draw_text_pal(2u, 10u, (cursor == 0u) ? "> ZONE: Z3 CPZ" : "  ZONE: Z3 CPZ", 2u);
    } else {
        draw_text_pal(2u, 10u, (cursor == 0u) ? "> ZONE: Z4 IMZ" : "  ZONE: Z4 IMZ", 2u);
    }
    draw_text(2u, 11u, (cursor == 1u) ? "> PLAY ACT 1" : "  PLAY ACT 1");
    draw_text(2u, 12u, (cursor == 2u) ? "> PLAY ACT 2" : "  PLAY ACT 2");
    draw_text_pal(2u, 13u, (cursor == 3u) ? "> CHAO GARDEN" : "  CHAO GARDEN", 1u);
#ifdef SN_DEBUG
    if (zone_id == 0u) {
        draw_text(2u, 14u, (cursor == 4u) ? "> BOSS: HAMMER" : "  BOSS: HAMMER");
    } else if (zone_id == 1u) {
        draw_text(2u, 14u, (cursor == 4u) ? "> BOSS: PRESS" : "  BOSS: PRESS");
    } else if (zone_id == 2u) {
        draw_text(2u, 14u, (cursor == 4u) ? "> BOSS: BALL" : "  BOSS: BALL");
    } else {
        draw_text(2u, 14u, (cursor == 4u) ? "> BOSS: SPIDER" : "  BOSS: SPIDER");
    }
    if (control_swap) {
        draw_text(2u, 15u, (cursor == 5u) ? "> CTRL A-JMP" : "  CTRL A-JMP");
    } else {
        draw_text(2u, 15u, (cursor == 5u) ? "> CTRL B-JMP" : "  CTRL B-JMP");
    }
#else
    if (control_swap) {
        draw_text(2u, 14u, (cursor == 4u) ? "> CTRL A-JMP" : "  CTRL A-JMP");
    } else {
        draw_text(2u, 14u, (cursor == 4u) ? "> CTRL B-JMP" : "  CTRL B-JMP");
    }
#endif

    draw_text_pal(4u, 17u, "EMERALDS:", 2u);
    draw_u16(14u, 17u, (sn_u16)ec, 2u);
    draw_text_pal(15u, 17u, "-7", 2u);
}

void ui_overlay_draw_tcg(sn_u8 cursor, sn_u32 ring_bank, sn_u8 chao_flags, sn_u8 happy, sn_u8 belly, sn_u8 stat_lvl, sn_u8 msg_id) {
    sn_u32 rb = (ring_bank > 99999UL) ? 99999UL : ring_bank;
    load_ext_font();
    clear_scr2_keep_font();
    HW_SCR_PRIO = 0x80u;

    draw_box(1u, 1u, 18u, 4u, 1u);
    draw_text_pal(2u, 2u, "TINY CHAO GARDEN", 1u);
    draw_text_pal(3u, 3u, "RINGS:", 2u);
    draw_u32(10u, 3u, rb, 2u);

    draw_box(1u, 6u, 18u, 5u, 0u);
    if ((chao_flags & 1u) == 0u) {
        draw_text_pal(3u, 7u, "CHAO EGG READY", 1u);
        draw_text(3u, 9u, "HATCH TO BEGIN");
    } else {
        draw_text_pal(2u, 7u, "HAPPY:", 2u);
        draw_u16(9u, 7u, (sn_u16)happy, 0u);
        draw_text_pal(2u, 8u, "BELLY:", 2u);
        draw_u16(9u, 8u, (sn_u16)belly, 0u);
        draw_text_pal(2u, 9u, "LEVEL:", 2u);
        draw_u16(9u, 9u, (sn_u16)stat_lvl, 0u);
    }

    draw_box(1u, 12u, 18u, 6u, 0u);
    if ((chao_flags & 1u) == 0u) {
        draw_text(2u, 13u, (cursor == 0u) ? "> HATCH EGG" : "  HATCH EGG");
    } else {
        draw_text(2u, 13u, (cursor == 0u) ? "> PET CHAO" : "  PET CHAO");
    }
    draw_text(2u, 14u, (cursor == 1u) ? "> FEED FRUIT 10R" : "  FEED FRUIT 10R");
    draw_text(2u, 15u, (cursor == 2u) ? "> SAVE AND EXIT" : "  SAVE AND EXIT");

    if (msg_id == 1u)      draw_text_pal(3u, 16u, "CHAO IS HAPPY", 1u);
    else if (msg_id == 2u) draw_text_pal(3u, 16u, "NEED 10 RINGS", 1u);
    else if (msg_id == 3u) draw_text_pal(3u, 16u, "YUM STAT UP", 1u);
    else if (msg_id == 4u) draw_text_pal(3u, 16u, "CHAO HATCHED", 1u);
}

void ui_overlay_draw_pause(sn_u8 cursor, sn_u8 control_swap, sn_u8 perf_hud, sn_u8 act_index) {
    load_ext_font();
    clear_scr2_keep_font();
    HW_SCR_PRIO = 0x80u;
    draw_box(2u, 3u, 16u, 13u, 0u);
    if (act_index == 0u)      draw_text_pal(3u, 4u, "PAUSED - Z1-1", 1u);
    else if (act_index == 1u) draw_text_pal(3u, 4u, "PAUSED - Z1-2", 1u);
    else if (act_index == 2u) draw_text_pal(3u, 4u, "PAUSED - Z2-1", 1u);
    else if (act_index == 3u) draw_text_pal(3u, 4u, "PAUSED - Z2-2", 1u);
    else if (act_index == 4u) draw_text_pal(3u, 4u, "PAUSED - Z3-1", 1u);
    else if (act_index == 5u) draw_text_pal(3u, 4u, "PAUSED - Z3-2", 1u);
    else if (act_index == 6u) draw_text_pal(3u, 4u, "PAUSED - Z4-1", 1u);
    else                      draw_text_pal(3u, 4u, "PAUSED - Z4-2", 1u);
    draw_text(4u, 6u,  (cursor == 0u) ? "> RESUME" : "  RESUME");
    draw_text(4u, 8u,  (cursor == 1u) ? "> RESTART ACT" : "  RESTART ACT");
    if (control_swap) {
        draw_text(4u, 10u, (cursor == 2u) ? "> CTRL A-JMP" : "  CTRL A-JMP");
    } else {
        draw_text(4u, 10u, (cursor == 2u) ? "> CTRL B-JMP" : "  CTRL B-JMP");
    }
    if (perf_hud) {
        draw_text(4u, 12u, (cursor == 3u) ? "> PERF ON" : "  PERF ON");
    } else {
        draw_text(4u, 12u, (cursor == 3u) ? "> PERF OFF" : "  PERF OFF");
    }
    draw_text(4u, 14u, (cursor == 4u) ? "> TITLE" : "  TITLE");
}

void ui_overlay_draw_act_clear(sn_u8 act_index, sn_u16 ring_count, sn_u16 timer_secs, sn_u8 emerald_awarded, sn_u32 score) {
    sn_u32 time_bonus = sn_calc_time_bonus(timer_secs);
    sn_u32 ring_bonus = (sn_u32)ring_count * 100UL;

    load_ext_font();
    clear_scr2_keep_font();
    HW_SCR_PRIO = 0x80u;

    draw_box(1u, 2u, 18u, 15u, 0u);
    if (act_index == 0u) {
        draw_text_pal(3u, 3u, "Z1 ACT 1 CLEAR", 1u);
    } else if (act_index == 1u) {
        draw_text_pal(4u, 3u, "ZONE 1 CLEAR", 1u);
    } else if (act_index == 2u) {
        draw_text_pal(3u, 3u, "Z2 ACT 1 CLEAR", 1u);
    } else if (act_index == 3u) {
        draw_text_pal(4u, 3u, "ZONE 2 CLEAR", 1u);
    } else if (act_index == 4u) {
        draw_text_pal(3u, 3u, "Z3 ACT 1 CLEAR", 1u);
    } else if (act_index == 5u) {
        draw_text_pal(4u, 3u, "ZONE 3 CLEAR", 1u);
    } else if (act_index == 6u) {
        draw_text_pal(3u, 3u, "Z4 ACT 1 CLEAR", 1u);
    } else {
        draw_text_pal(4u, 3u, "ZONE 4 CLEAR", 1u);
    }

    draw_text(3u, 6u, "TIME:");
    draw_u32(10u, 6u, time_bonus, 0u);

    draw_text(3u, 8u, "RING:");
    draw_u32(10u, 8u, ring_bonus, 0u);

    draw_text_pal(3u, 10u, "SCORE:", 2u);
    draw_u32(10u, 10u, score, 2u);

    if (emerald_awarded) {
        draw_text_pal(3u, 12u, "CHAOS EMERALD", 2u);
    } else {
        draw_text(3u, 12u, "50 RING:EMRLD");
    }

    if (act_index == 0u || act_index == 2u || act_index == 4u || act_index == 6u) {
        draw_text_pal(5u, 15u, "B: NEXT ACT", 1u);
    } else if (act_index == 1u) {
        draw_text_pal(5u, 15u, "B: ZONE 2", 1u);
    } else if (act_index == 3u) {
        draw_text_pal(5u, 15u, "B: ZONE 3", 1u);
    } else if (act_index == 5u) {
        draw_text_pal(5u, 15u, "B: ZONE 4", 1u);
    } else {
        draw_text_pal(5u, 15u, "B: TITLE", 1u);
    }
}

void ui_overlay_draw_game_over(sn_u8 is_time_over, sn_u32 score) {
    load_ext_font();
    clear_scr2_keep_font();
    HW_SCR_PRIO = 0x80u;

    draw_box(2u, 4u, 16u, 11u, 0u);
    if (is_time_over) {
        draw_text_pal(5u, 6u, "TIME OVER", 1u);
    } else {
        draw_text_pal(5u, 6u, "GAME OVER", 1u);
    }

    draw_text_pal(3u, 9u, "SCORE:", 2u);
    draw_u32(10u, 9u, score, 2u);

    draw_text(4u, 12u, "B: RETRY ACT");
    draw_text(4u, 13u, "A: TITLE");
}
