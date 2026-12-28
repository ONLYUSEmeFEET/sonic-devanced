#include "ui_overlay.h"
#include "spr_render.h"
#include "../hw/ngpc_regs.h"
#include "../core/sn_act.h"
#include "../core/sn_player.h"
#include "../../build/gen_assets/nghz_act1_gfx.h"
#include "../../build/gen_assets/sa1_menu_gfx.h"
#include "../../build/gen_assets/title_screen_gfx.h"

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
 * Temporary UI-only digits and extended alphabet loaded into 442..463
 * (inside object VRAM pool 416..463 while gameplay sprites are hidden):
 *   442..453: '0'..'9', ':', '/' (UI_DIG_FONT_BASE)
 *   454..463: F H I K Q V W X Y Z (UI_EXT_FONT_BASE)
 */

extern void ngpc_copy_words(volatile void *dst, const void *src, sn_u16 word_count);

#define UI_TILE_FILL         (NGHZ1_HUD_VRAM_BASE + 31u)
#define UI_EMERALD_TILE      441u /* 1 tile: SA1 8x8 mini Chaos Emerald reused across 7 SCR2 palettes */
#define UI_DIG_FONT_BASE     442u /* 12 tiles: '0'..'9', ':', '/' with solid navy bg */
#define UI_EXT_FONT_BASE     454u /* 10 tiles: F H I K Q V W X Y Z with solid navy bg */
#define UI_PAL_EMERALD_EMPTY 3u   /* HW_PAL_SCR2[12..15]: dim uncollected emerald socket */
#define UI_PAL_EMERALD_BASE  4u   /* HW_PAL_SCR2[16..43]: 7 SA1 emerald colors (bits 0..6) */

static sn_u8  s_ext_font_loaded;
static sn_u16 s_ext_font_gen;
static sn_u8  s_drawn_menu_key;

static const sn_u16 s_zero_row[32] = {
    0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
    0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u
};

static const sn_u8 s_dig_glyphs[12][8] = {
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
    { 0x00, 0x18, 0x18, 0x00, 0x18, 0x18, 0x00, 0x00 }, /* : */
    { 0x06, 0x06, 0x0C, 0x18, 0x30, 0x60, 0x60, 0x00 }  /* / */
};

static const sn_u8 s_ext_glyphs[10][8] = {
    { 0x7E, 0x60, 0x60, 0x7C, 0x60, 0x60, 0x60, 0x00 }, /* 0: F */
    { 0x66, 0x66, 0x66, 0x7E, 0x66, 0x66, 0x66, 0x00 }, /* 1: H */
    { 0x3C, 0x18, 0x18, 0x18, 0x18, 0x18, 0x3C, 0x00 }, /* 2: I */
    { 0x66, 0x6C, 0x78, 0x70, 0x78, 0x6C, 0x66, 0x00 }, /* 3: K */
    { 0x3C, 0x66, 0x66, 0x66, 0x6A, 0x6C, 0x36, 0x00 }, /* 4: Q */
    { 0x66, 0x66, 0x66, 0x66, 0x3C, 0x18, 0x18, 0x00 }, /* 5: V */
    { 0x42, 0x42, 0x42, 0x5A, 0x7E, 0x66, 0x42, 0x00 }, /* 6: W */
    { 0x66, 0x66, 0x3C, 0x18, 0x3C, 0x66, 0x66, 0x00 }, /* 7: X */
    { 0x66, 0x66, 0x66, 0x3C, 0x18, 0x18, 0x18, 0x00 }, /* 8: Y */
    { 0x7E, 0x06, 0x0C, 0x18, 0x30, 0x60, 0x7E, 0x00 }  /* 9: Z */
};

static void upload_outlined_glyphs(sn_u16 vram_base, const sn_u8 glyphs[][8], sn_u8 count) {
    sn_u8 g;
    sn_u8 r;
    sn_u8 c;
    volatile u16 *dst;

    for (g = 0u; g < count; ++g) {
        dst = HW_TILE_DATA + (((u32)vram_base + (u32)g) << 3);
        for (r = 0u; r < 8u; ++r) {
            sn_u8 bits = glyphs[g][r];
            sn_u8 prev_r = (r > 0u) ? glyphs[g][r - 1u] : 0u;
            sn_u8 next_r = (r < 7u) ? glyphs[g][r + 1u] : 0u;
            sn_u8 out_bits = (sn_u8)(prev_r | next_r | (sn_u8)(bits << 1) | (sn_u8)(bits >> 1) | (sn_u8)(prev_r >> 1));
            sn_u16 word = 0u;
            for (c = 0u; c < 8u; ++c) {
                sn_u16 ci = 0u;
                if (bits & 0x80u) {
                    ci = 3u;
                } else if (out_bits & 0x80u) {
                    ci = 1u;
                }
                word = (sn_u16)((word << 2) | ci);
                bits = (sn_u8)(bits << 1);
                out_bits = (sn_u8)(out_bits << 1);
            }
            dst[r] = word;
        }
    }
}

static void load_ext_font_tiles_only(void) {
    if (s_ext_font_loaded && s_ext_font_gen == spr_render_vram_gen()) {
        return;
    }

    spr_render_invalidate_obj_cache();

    /* Load single 8x8 mini Chaos Emerald badge into temp overlay slot 441 (0 permanent VRAM) */
    ngpc_copy_words(HW_TILE_DATA + ((u32)UI_EMERALD_TILE << 3), g_sa1_menu_emerald_tile, 8u);
    upload_outlined_glyphs(UI_DIG_FONT_BASE, s_dig_glyphs, 12u);
    upload_outlined_glyphs(UI_EXT_FONT_BASE, s_ext_glyphs, 10u);

    s_ext_font_gen = spr_render_vram_gen();
    s_ext_font_loaded = 1u;
}

static void load_ext_font(void) {
    /* Always keep SCR2 palettes 3..10 synced to the 1 empty + 7 SA1 Chaos Emerald colors
     * (k2ge_stream_load_parallax reuses SCR2 palettes 4..11 during gameplay). */
    ngpc_copy_words(HW_PAL_SCR2 + 12u, g_sa1_menu_emerald_pals, 32u);
    load_ext_font_tiles_only();
}

static sn_u16 char_to_tile(char c) {
    if (c >= '0' && c <= '9') return (sn_u16)(UI_DIG_FONT_BASE + (sn_u16)(c - '0'));
    switch (c) {
        case ':': return (sn_u16)(UI_DIG_FONT_BASE + 10u);
        case '/': return (sn_u16)(UI_DIG_FONT_BASE + 11u);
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
        default:  return 0u;
    }
}

static void clear_box(sn_u8 x0, sn_u8 y0, sn_u8 w, sn_u8 h) {
    sn_u8 y;
    sn_u8 y_end = (sn_u8)(y0 + h);
    for (y = y0; y < y_end; ++y) {
        volatile u16 *dst = HW_SCR2_MAP + (((sn_u16)y << 5) | (sn_u16)x0);
        sn_u8 cnt = w;
        while (cnt > 0u) {
            *dst++ = 0u;
            cnt--;
        }
    }
}

static void draw_box(sn_u8 x0, sn_u8 y0, sn_u8 w, sn_u8 h, sn_u8 pal) {
    sn_u16 entry = SCR_ENTRY(UI_TILE_FILL, pal, 0u, 0u);
    sn_u8 y;
    sn_u8 y_end = (sn_u8)(y0 + h);
    for (y = y0; y < y_end; ++y) {
        volatile u16 *dst = HW_SCR2_MAP + (((sn_u16)y << 5) | (sn_u16)x0);
        sn_u8 cnt = w;
        while (cnt > 0u) {
            *dst++ = entry;
            cnt--;
        }
    }
}

static void draw_text_pal(sn_u8 x, sn_u8 y, const char *s, sn_u8 pal) {
    volatile u16 *dst = HW_SCR2_MAP + (((sn_u16)y << 5) | (sn_u16)x);
    while (*s && x < 20u) {
        if (*s == ' ') {
            if ((*dst & 0x1FFu) != UI_TILE_FILL) {
                *dst = SCR_ENTRY(0u, pal, 0u, 0u);
            }
        } else {
            sn_u16 tid = char_to_tile(*s);
            *dst = SCR_ENTRY(tid, pal, 0u, 0u);
        }
        dst++;
        x++;
        s++;
    }
}

static void draw_text(sn_u8 x, sn_u8 y, const char *s) {
    draw_text_pal(x, y, s, 0u);
}

static void draw_u8_2d(sn_u8 x, sn_u8 y, sn_u8 val, sn_u8 pal) {
    char buf[3];
    sn_u8 tens = 0u;
    while (val >= 10u) {
        val = (sn_u8)(val - 10u);
        tens++;
    }
    buf[0] = (char)('0' + tens);
    buf[1] = (char)('0' + val);
    buf[2] = '\0';
    draw_text_pal(x, y, buf, pal);
}

static void draw_time_mscc(sn_u8 x, sn_u8 y, sn_u16 secs, sn_u8 cs, sn_u8 pal) {
    char buf[8];
    sn_u8 mins = 0u;
    sn_u8 s_tens = 0u;
    sn_u8 c_tens = 0u;
    if (secs == SN_TA_TIME_UNSET) {
        draw_text_pal(x, y, "-:--:--", pal);
        return;
    }
    if (secs > 599u) {
        secs = 599u;
    }
    while (secs >= 60u) {
        secs = (sn_u16)(secs - 60u);
        mins++;
    }
    while (secs >= 10u) {
        secs = (sn_u16)(secs - 10u);
        s_tens++;
    }
    if (cs > 99u) cs = 99u;
    while (cs >= 10u) {
        cs = (sn_u8)(cs - 10u);
        c_tens++;
    }
    buf[0] = (char)('0' + mins);
    buf[1] = ':';
    buf[2] = (char)('0' + s_tens);
    buf[3] = (char)('0' + (sn_u8)secs);
    buf[4] = ':';
    buf[5] = (char)('0' + c_tens);
    buf[6] = (char)('0' + cs);
    buf[7] = '\0';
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

static const char *act_short_label(sn_u8 act_index) {
    if (act_index == 0u)  return "Z1-1 NGHZ";
    if (act_index == 1u)  return "Z1-2 NGHZ";
    if (act_index == 2u)  return "Z2-1 SBZ";
    if (act_index == 3u)  return "Z2-2 SBZ";
    if (act_index == 4u)  return "Z3-1 CPZ";
    if (act_index == 5u)  return "Z3-2 CPZ";
    if (act_index == 6u)  return "Z4-1 IMZ";
    if (act_index == 7u)  return "Z4-2 IMZ";
    if (act_index == 8u)  return "Z5-1 AIZ";
    if (act_index == 9u)  return "Z5-2 AIZ";
    if (act_index == 10u) return "Z6-1 ERZ";
    if (act_index == 11u) return "Z6-2 CAZ";
    if (act_index == 12u) return "Z7 X-ZONE";
    return "MOON ZONE";
}

static void draw_emerald_badge(sn_u8 x, sn_u8 y, sn_u8 bit_idx, sn_u8 collected) {
    sn_u8 pal = (collected && bit_idx < SA1_MENU_EMERALD_COUNT)
        ? (sn_u8)(UI_PAL_EMERALD_BASE + bit_idx)
        : UI_PAL_EMERALD_EMPTY;
    HW_SCR2_MAP[((sn_u16)y << 5) | (sn_u16)x] = SCR_ENTRY(UI_EMERALD_TILE, pal, 0u, 0u);
}

static void draw_emerald_slots(sn_u8 x, sn_u8 y, sn_u8 emeralds_mask) {
    sn_u8 i;
    draw_text_pal(x, y, "EMRLD:", 0u);
    for (i = 0u; i < SA1_MENU_EMERALD_COUNT; ++i) {
        draw_emerald_badge((sn_u8)(x + 6u + i), y, i, (sn_u8)((emeralds_mask & (sn_u8)(1u << i)) != 0u));
    }
}

void ui_overlay_init(void) {
    s_ext_font_loaded = 0u;
    s_ext_font_gen = 0u;
    s_drawn_menu_key = 0xFFu;
}

void ui_overlay_clear(void) {
    sn_u8 y;
    for (y = 0u; y < 20u; ++y) {
        ngpc_copy_words(HW_SCR2_MAP + ((sn_u16)y << 5), s_zero_row, 32u);
    }
    HW_SCR2_OFS_X = 0u;
    HW_SCR2_OFS_Y = 0u;
    HW_SCR_PRIO = 0x00u;
    s_ext_font_loaded = 0u;
    s_drawn_menu_key = 0xFFu;
}

static void clear_scr2_keep_font(void) {
    sn_u8 y;
    for (y = 0u; y < 20u; ++y) {
        ngpc_copy_words(HW_SCR2_MAP + ((sn_u16)y << 5), s_zero_row, 20u);
    }
    HW_SCR2_OFS_X = 0u;
    HW_SCR2_OFS_Y = 0u;
}

static void draw_menu_main(const SnMenuFlow *menu, sn_u8 emeralds_mask, sn_u8 full_redraw) {
    if (full_redraw) {
        clear_box(1u, 1u, 18u, 3u);
        draw_text_pal(3u, 2u, "SONIC DEVANCED", 1u);
    }
    clear_box(1u, 9u, 18u, 9u);
    draw_text_pal(2u, 10u, (menu->main_cursor == SN_MAIN_ITEM_GAME_START) ? "> GAME START" : "  GAME START",
                  (menu->main_cursor == SN_MAIN_ITEM_GAME_START) ? 1u : 0u);
    draw_text_pal(2u, 11u, (menu->main_cursor == SN_MAIN_ITEM_TIME_ATTACK) ? "> TIME ATTACK" : "  TIME ATTACK",
                  (menu->main_cursor == SN_MAIN_ITEM_TIME_ATTACK) ? 1u : 0u);
    draw_text_pal(2u, 12u, (menu->main_cursor == SN_MAIN_ITEM_TCG) ? "> CHAO GARDEN" : "  CHAO GARDEN",
                  (menu->main_cursor == SN_MAIN_ITEM_TCG) ? 1u : 0u);
    draw_text_pal(2u, 13u, (menu->main_cursor == SN_MAIN_ITEM_OPTION) ? "> OPTION" : "  OPTION",
                  (menu->main_cursor == SN_MAIN_ITEM_OPTION) ? 1u : 0u);
#if SN_DEBUG_BUILD
    draw_text_pal(2u, 14u, (menu->main_cursor == SN_MAIN_ITEM_DEBUG) ? "> DEBUG SELECT" : "  DEBUG SELECT", 2u);
#endif
    draw_emerald_slots(3u, 16u, emeralds_mask);
}

static void draw_menu_course(const SnMenuFlow *menu, sn_u8 emeralds_mask,
                             sn_u16 act_emeralds_mask, const SnTimeAttackSave *ta,
                             sn_u8 full_redraw) {
    sn_u8 max_a = sn_menu_course_max_act(menu);
    sn_u8 start_a;
    sn_u8 row;

    if (full_redraw) {
        clear_box(1u, 1u, 18u, 3u);
        if (menu->time_attack_mode) {
            draw_text_pal(3u, 2u, "TIME ATTACK", 1u);
        } else {
            draw_text_pal(3u, 2u, "COURSE SELECT", 1u);
        }
    }

    clear_box(1u, 5u, 18u, 13u);
    start_a = (menu->course_cursor >= 2u) ? (sn_u8)(menu->course_cursor - 2u) : 0u;
    if (max_a >= 4u && start_a > (sn_u8)(max_a - 4u)) {
        start_a = (sn_u8)(max_a - 4u);
    }

    for (row = 0u; row < 5u; ++row) {
        sn_u8 a = (sn_u8)(start_a + row);
        sn_u8 y = (sn_u8)(6u + row * 2u);
        if (a > max_a) {
            break;
        }
        draw_text_pal(2u, y, (a == menu->course_cursor) ? ">" : " ", 1u);
        draw_text_pal(3u, y, act_short_label(a), (a == menu->course_cursor) ? 1u : 0u);
        if (menu->time_attack_mode && ta && a < SN_TA_STAGE_COUNT) {
            draw_time_mscc(12u, y, ta->best_secs[a], ta->best_cs[a], 2u);
        } else {
            const SnActDesc *ad = sn_act_get(a);
            if (ad->emerald_bit < 7u) {
                sn_u16 bit = (sn_u16)(1u << a);
                sn_u8  got = (sn_u8)((act_emeralds_mask & bit) != 0u);
                draw_emerald_badge(13u, y, ad->emerald_bit, got);
                if (got) {
                    draw_text_pal(15u, y, "GET", 2u);
                } else {
                    draw_text_pal(15u, y, "---", 0u);
                }
            }
        }
    }
    draw_emerald_slots(3u, 16u, emeralds_mask);
}

static void draw_menu_ta_records(const SnMenuFlow *menu, const SnTimeAttackSave *ta, sn_u8 full_redraw) {
    sn_u8 start_a;
    sn_u8 row;

    if (full_redraw) {
        clear_box(1u, 1u, 18u, 3u);
        draw_text_pal(4u, 2u, "TA RECORDS", 1u);
    }
    clear_box(1u, 5u, 18u, 13u);
    start_a = (menu->ta_rec_cursor >= 2u) ? (sn_u8)(menu->ta_rec_cursor - 2u) : 0u;
    if (start_a > 7u) {
        start_a = 7u;
    }
    for (row = 0u; row < 5u; ++row) {
        sn_u8 a = (sn_u8)(start_a + row);
        sn_u8 y = (sn_u8)(6u + row * 2u);
        draw_text_pal(2u, y, (a == menu->ta_rec_cursor) ? ">" : " ", 1u);
        draw_text_pal(3u, y, act_short_label(a), (a == menu->ta_rec_cursor) ? 1u : 0u);
        if (ta) {
            draw_time_mscc(12u, y, ta->best_secs[a], ta->best_cs[a], 2u);
        }
    }
    draw_text_pal(4u, 16u, "A OR B: BACK", 2u);
}

static void draw_menu_options(const SnMenuFlow *menu, sn_u8 full_redraw) {
    if (full_redraw) {
        clear_box(1u, 1u, 18u, 3u);
        draw_text_pal(6u, 2u, "OPTION", 1u);
    }
    clear_box(1u, 5u, 18u, 13u);
    draw_text_pal(2u, 6u,  (menu->opt_cursor == SN_OPT_ITEM_SOUND_TEST) ? "> SOUND TEST" : "  SOUND TEST",
                  (menu->opt_cursor == SN_OPT_ITEM_SOUND_TEST) ? 1u : 0u);
    if (menu->difficulty_easy) {
        draw_text_pal(2u, 8u, (menu->opt_cursor == SN_OPT_ITEM_DIFFICULTY) ? "> DIFF: EASY" : "  DIFF: EASY",
                      (menu->opt_cursor == SN_OPT_ITEM_DIFFICULTY) ? 1u : 0u);
    } else {
        draw_text_pal(2u, 8u, (menu->opt_cursor == SN_OPT_ITEM_DIFFICULTY) ? "> DIFF: NORM" : "  DIFF: NORM",
                      (menu->opt_cursor == SN_OPT_ITEM_DIFFICULTY) ? 1u : 0u);
    }
    if (menu->time_limit_off) {
        draw_text_pal(2u, 10u, (menu->opt_cursor == SN_OPT_ITEM_TIME_LIMIT) ? "> TIME: OFF" : "  TIME: OFF",
                      (menu->opt_cursor == SN_OPT_ITEM_TIME_LIMIT) ? 1u : 0u);
    } else {
        draw_text_pal(2u, 10u, (menu->opt_cursor == SN_OPT_ITEM_TIME_LIMIT) ? "> TIME: ON" : "  TIME: ON",
                      (menu->opt_cursor == SN_OPT_ITEM_TIME_LIMIT) ? 1u : 0u);
    }
    if (menu->control_swap) {
        draw_text_pal(2u, 12u, (menu->opt_cursor == SN_OPT_ITEM_CONTROLS) ? "> CTRL: A-JMP" : "  CTRL: A-JMP",
                      (menu->opt_cursor == SN_OPT_ITEM_CONTROLS) ? 1u : 0u);
    } else {
        draw_text_pal(2u, 12u, (menu->opt_cursor == SN_OPT_ITEM_CONTROLS) ? "> CTRL: B-JMP" : "  CTRL: B-JMP",
                      (menu->opt_cursor == SN_OPT_ITEM_CONTROLS) ? 1u : 0u);
    }
    if (menu->bgm_enabled) {
        draw_text_pal(2u, 14u, (menu->opt_cursor == SN_OPT_ITEM_BGM) ? "> BGM:  ON" : "  BGM:  ON",
                      (menu->opt_cursor == SN_OPT_ITEM_BGM) ? 1u : 0u);
    } else {
        draw_text_pal(2u, 14u, (menu->opt_cursor == SN_OPT_ITEM_BGM) ? "> BGM:  OFF" : "  BGM:  OFF",
                      (menu->opt_cursor == SN_OPT_ITEM_BGM) ? 1u : 0u);
    }
    draw_text_pal(2u, 15u, (menu->opt_cursor == SN_OPT_ITEM_DELETE_DATA) ? "> DELETE DATA" : "  DELETE DATA",
                  (menu->opt_cursor == SN_OPT_ITEM_DELETE_DATA) ? 2u : 0u);
    draw_text_pal(2u, 16u, (menu->opt_cursor == SN_OPT_ITEM_BACK) ? "> BACK" : "  BACK",
                  (menu->opt_cursor == SN_OPT_ITEM_BACK) ? 1u : 0u);
}

static void draw_menu_sound_test(const SnMenuFlow *menu, sn_u8 full_redraw) {
    if (full_redraw) {
        clear_box(1u, 1u, 18u, 3u);
        draw_text_pal(4u, 2u, "SOUND TEST", 1u);
    }
    clear_box(1u, 7u, 18u, 10u);
    draw_text_pal(2u, 9u, (menu->st_cursor == SN_ST_ITEM_BGM) ? "> BGM:" : "  BGM:",
                  (menu->st_cursor == SN_ST_ITEM_BGM) ? 1u : 0u);
    draw_u8_2d(10u, 9u, menu->st_bgm_id, 2u);
    draw_text_pal(12u, 9u, "/31", 0u);

    draw_text_pal(2u, 11u, (menu->st_cursor == SN_ST_ITEM_SFX) ? "> SFX:" : "  SFX:",
                  (menu->st_cursor == SN_ST_ITEM_SFX) ? 1u : 0u);
    draw_u8_2d(10u, 11u, menu->st_sfx_id, 2u);
    draw_text_pal(12u, 11u, "/18", 0u);

    draw_text_pal(2u, 13u, (menu->st_cursor == SN_ST_ITEM_BACK) ? "> BACK" : "  BACK",
                  (menu->st_cursor == SN_ST_ITEM_BACK) ? 1u : 0u);
    draw_text_pal(2u, 15u, "B:PLAY  A:BACK", 2u);
}

#if SN_DEBUG_BUILD
static void draw_menu_debug(const SnMenuFlow *menu, sn_u8 full_redraw) {
    sn_u8 zone_id = menu->debug_zone;
    if (full_redraw) {
        clear_box(1u, 1u, 18u, 4u);
        draw_text_pal(3u, 2u, "DEBUG SELECT", 1u);
    } else {
        clear_box(1u, 3u, 18u, 1u);
    }
    if (zone_id == 0u)      draw_text_pal(3u, 3u, "Z1 GREEN HILL", 0u);
    else if (zone_id == 1u) draw_text_pal(3u, 3u, "Z2 SECRET BASE", 0u);
    else if (zone_id == 2u) draw_text_pal(2u, 3u, "Z3 CASINO PRDS", 0u);
    else if (zone_id == 3u) draw_text_pal(2u, 3u, "Z4 ICE MOUNTN", 0u);
    else if (zone_id == 4u) draw_text_pal(2u, 3u, "Z5 ANGEL ISLND", 0u);
    else if (zone_id == 5u) draw_text_pal(3u, 3u, "Z6 EGG ROCKET", 0u);
    else                    draw_text_pal(2u, 3u, "Z7 X-ZONE MOON", 0u);

    clear_box(1u, 8u, 18u, 10u);
    if (zone_id == 0u)      draw_text_pal(2u, 9u, (menu->debug_cursor == SN_DBG_ITEM_ZONE) ? "> ZONE: Z1 NGHZ" : "  ZONE: Z1 NGHZ", 2u);
    else if (zone_id == 1u) draw_text_pal(2u, 9u, (menu->debug_cursor == SN_DBG_ITEM_ZONE) ? "> ZONE: Z2 SBZ" : "  ZONE: Z2 SBZ", 2u);
    else if (zone_id == 2u) draw_text_pal(2u, 9u, (menu->debug_cursor == SN_DBG_ITEM_ZONE) ? "> ZONE: Z3 CPZ" : "  ZONE: Z3 CPZ", 2u);
    else if (zone_id == 3u) draw_text_pal(2u, 9u, (menu->debug_cursor == SN_DBG_ITEM_ZONE) ? "> ZONE: Z4 IMZ" : "  ZONE: Z4 IMZ", 2u);
    else if (zone_id == 4u) draw_text_pal(2u, 9u, (menu->debug_cursor == SN_DBG_ITEM_ZONE) ? "> ZONE: Z5 AIZ" : "  ZONE: Z5 AIZ", 2u);
    else if (zone_id == 5u) draw_text_pal(2u, 9u, (menu->debug_cursor == SN_DBG_ITEM_ZONE) ? "> ZONE: Z6 ERZ" : "  ZONE: Z6 ERZ", 2u);
    else                    draw_text_pal(2u, 9u, (menu->debug_cursor == SN_DBG_ITEM_ZONE) ? "> ZONE: Z7 XZN" : "  ZONE: Z7 XZN", 2u);

    if (zone_id == 6u) {
        draw_text(2u, 10u, (menu->debug_cursor == SN_DBG_ITEM_ACT1) ? "> PLAY X-ZONE" : "  PLAY X-ZONE");
        draw_text(2u, 11u, (menu->debug_cursor == SN_DBG_ITEM_ACT2) ? "> PLAY MOON ZN" : "  PLAY MOON ZN");
    } else {
        draw_text(2u, 10u, (menu->debug_cursor == SN_DBG_ITEM_ACT1) ? "> PLAY ACT 1" : "  PLAY ACT 1");
        draw_text(2u, 11u, (menu->debug_cursor == SN_DBG_ITEM_ACT2) ? "> PLAY ACT 2" : "  PLAY ACT 2");
    }
    if (zone_id == 0u)      draw_text(2u, 12u, (menu->debug_cursor == SN_DBG_ITEM_BOSS) ? "> BOSS: HAMMER" : "  BOSS: HAMMER");
    else if (zone_id == 1u) draw_text(2u, 12u, (menu->debug_cursor == SN_DBG_ITEM_BOSS) ? "> BOSS: PRESS" : "  BOSS: PRESS");
    else if (zone_id == 2u) draw_text(2u, 12u, (menu->debug_cursor == SN_DBG_ITEM_BOSS) ? "> BOSS: BALL" : "  BOSS: BALL");
    else if (zone_id == 3u) draw_text(2u, 12u, (menu->debug_cursor == SN_DBG_ITEM_BOSS) ? "> BOSS: SPIDER" : "  BOSS: SPIDER");
    else if (zone_id == 4u) draw_text(2u, 12u, (menu->debug_cursor == SN_DBG_ITEM_BOSS) ? "> BOSS: M-KNUX" : "  BOSS: M-KNUX");
    else if (zone_id == 5u) draw_text(2u, 12u, (menu->debug_cursor == SN_DBG_ITEM_BOSS) ? "> BOSS: SNAKE" : "  BOSS: SNAKE");
    else                    draw_text(2u, 12u, (menu->debug_cursor == SN_DBG_ITEM_BOSS) ? "> BOSS: EGG X" : "  BOSS: EGG X");
    draw_text_pal(2u, 13u, (menu->debug_cursor == SN_DBG_ITEM_NORMAL_END) ? "> NORM ENDING" : "  NORM ENDING",
                  (menu->debug_cursor == SN_DBG_ITEM_NORMAL_END) ? 1u : 0u);
    draw_text_pal(2u, 14u, (menu->debug_cursor == SN_DBG_ITEM_TRUE_END) ? "> TRUE ENDING" : "  TRUE ENDING",
                  (menu->debug_cursor == SN_DBG_ITEM_TRUE_END) ? 2u : 0u);
    if (menu->selected_char == (sn_u8)SN_CHAR_KNUCKLES) {
        draw_text_pal(2u, 15u, (menu->debug_cursor == SN_DBG_ITEM_CHAR) ? "> CHAR: KNUX" : "  CHAR: KNUX", 1u);
    } else if (menu->selected_char == (sn_u8)SN_CHAR_TAILS) {
        draw_text_pal(2u, 15u, (menu->debug_cursor == SN_DBG_ITEM_CHAR) ? "> CHAR: TAILS" : "  CHAR: TAILS", 1u);
    } else if (menu->selected_char == (sn_u8)SN_CHAR_AMY) {
        draw_text_pal(2u, 15u, (menu->debug_cursor == SN_DBG_ITEM_CHAR) ? "> CHAR: AMY" : "  CHAR: AMY", 1u);
    } else {
        draw_text_pal(2u, 15u, (menu->debug_cursor == SN_DBG_ITEM_CHAR) ? "> CHAR: SONIC" : "  CHAR: SONIC", 1u);
    }
    draw_text(2u, 16u, (menu->debug_cursor == SN_DBG_ITEM_BACK) ? "> BACK" : "  BACK");
}
#endif

void ui_overlay_draw_menu(const SnMenuFlow *menu, sn_u8 emeralds_mask,
                          sn_u16 act_emeralds_mask, const SnTimeAttackSave *ta,
                          sn_u8 blink_on) {
    sn_u8 menu_key = (sn_u8)((menu->screen << 1) | (menu->time_attack_mode ? 1u : 0u));
    sn_u8 full_redraw = (sn_u8)(s_drawn_menu_key != menu_key);

    if (menu->screen == (sn_u8)SN_MENU_TITLE) {
        /* Preserve HW_PAL_SCR2[16..63] for dual-plane title screen artwork */
        load_ext_font_tiles_only();
        if (full_redraw) {
            sn_u8 y;
            for (y = 0u; y < 19u; ++y) {
                ngpc_copy_words(HW_SCR2_MAP + ((sn_u16)y << 5),
                                g_title_gfx_s2_map + ((sn_u16)y * 20u), 20u);
            }
            ngpc_copy_words(HW_SCR2_MAP + (19u << 5), s_zero_row, 20u);
        }
        HW_SCR2_OFS_X = 0u;
        HW_SCR2_OFS_Y = 0u;
        HW_SCR_PRIO = 0x80u;
        {
            sn_u8 y;
            for (y = 15u; y < 18u; ++y) {
                ngpc_copy_words(HW_SCR2_MAP + (((sn_u16)y << 5) | 3u),
                                g_title_gfx_s2_map + ((sn_u16)y * 20u + 3u), 14u);
            }
            if (blink_on) {
                draw_text_pal(4u, 16u, "PRESS START", 1u);
            }
        }
        s_drawn_menu_key = menu_key;
        return;
    }

    load_ext_font();
    if (full_redraw) {
        clear_scr2_keep_font();
    } else {
        HW_SCR2_OFS_X = 0u;
        HW_SCR2_OFS_Y = 0u;
    }
    HW_SCR_PRIO = 0x80u;

    if (menu->screen == (sn_u8)SN_MENU_MAIN) {
        draw_menu_main(menu, emeralds_mask, full_redraw);
    } else if (menu->screen == (sn_u8)SN_MENU_CHAR_SELECT) {
        if (full_redraw) {
            clear_box(1u, 1u, 18u, 3u);
            draw_text_pal(2u, 2u, "PLAYER SELECT", 1u);
        }
        clear_box(1u, 9u, 18u, 9u);
        draw_text_pal(2u, 10u, (menu->char_cursor == (sn_u8)SN_CHAR_SONIC) ? "> SONIC" : "  SONIC", 1u);
        draw_text_pal(2u, 11u, (menu->char_cursor == (sn_u8)SN_CHAR_TAILS) ? "> TAILS" : "  TAILS", 1u);
        draw_text_pal(2u, 12u, (menu->char_cursor == (sn_u8)SN_CHAR_KNUCKLES) ? "> KNUCKLES" : "  KNUCKLES", 1u);
        draw_text_pal(2u, 13u, (menu->char_cursor == (sn_u8)SN_CHAR_AMY) ? "> AMY" : "  AMY", 1u);
        if (menu->locked_flash_timer > 0u) {
            draw_text_pal(3u, 15u, "SLOT LOCKED", 2u);
        } else {
            draw_text_pal(2u, 15u, "B:PLAY  A:BACK", 2u);
        }
    } else if (menu->screen == (sn_u8)SN_MENU_COURSE_SELECT) {
        draw_menu_course(menu, emeralds_mask, act_emeralds_mask, ta, full_redraw);
    } else if (menu->screen == (sn_u8)SN_MENU_TA_LOBBY) {
        if (full_redraw) {
            clear_box(1u, 1u, 18u, 3u);
            draw_text_pal(4u, 2u, "TIME ATTACK", 1u);
        }
        clear_box(1u, 10u, 18u, 7u);
        draw_text_pal(3u, 11u, (menu->ta_cursor == SN_TA_ITEM_COURSE) ? "> COURSE" : "  COURSE",
                      (menu->ta_cursor == SN_TA_ITEM_COURSE) ? 1u : 0u);
        draw_text_pal(3u, 13u, (menu->ta_cursor == SN_TA_ITEM_RECORDS) ? "> RECORDS" : "  RECORDS",
                      (menu->ta_cursor == SN_TA_ITEM_RECORDS) ? 1u : 0u);
        draw_text_pal(3u, 15u, (menu->ta_cursor == SN_TA_ITEM_BACK) ? "> BACK" : "  BACK",
                      (menu->ta_cursor == SN_TA_ITEM_BACK) ? 1u : 0u);
    } else if (menu->screen == (sn_u8)SN_MENU_TA_RECORDS) {
        draw_menu_ta_records(menu, ta, full_redraw);
    } else if (menu->screen == (sn_u8)SN_MENU_TCG_RESERVED) {
        if (full_redraw) {
            clear_box(1u, 1u, 18u, 3u);
            draw_text_pal(2u, 2u, "TINY CHAO GRDN", 1u);
        }
        clear_box(1u, 7u, 18u, 9u);
        draw_text_pal(5u, 9u,  "RESERVED", 1u);
        draw_text_pal(4u, 11u, "COMING SOON", 2u);
        draw_text_pal(3u, 14u, "A OR B: BACK", 0u);
    } else if (menu->screen == (sn_u8)SN_MENU_OPTIONS) {
        draw_menu_options(menu, full_redraw);
    } else if (menu->screen == (sn_u8)SN_MENU_SOUND_TEST) {
        draw_menu_sound_test(menu, full_redraw);
    } else if (menu->screen == (sn_u8)SN_MENU_DELETE_CONFIRM) {
        if (full_redraw) {
            clear_box(1u, 1u, 18u, 3u);
            draw_text_pal(4u, 2u, "DELETE DATA", 1u);
        }
        clear_box(1u, 7u, 18u, 10u);
        draw_text_pal(2u, 9u,  "ERASE PROGRESS", 2u);
        draw_text_pal(2u, 10u, "CHAO DATA KEPT", 0u);
        draw_text_pal(4u, 12u, (menu->del_cursor == 0u) ? "> NO  CANCEL" : "  NO  CANCEL",
                      (menu->del_cursor == 0u) ? 1u : 0u);
        draw_text_pal(4u, 14u, (menu->del_cursor == 1u) ? "> YES DELETE" : "  YES DELETE",
                      (menu->del_cursor == 1u) ? 2u : 0u);
#if SN_DEBUG_BUILD
    } else if (menu->screen == (sn_u8)SN_MENU_DEBUG_SELECT) {
        draw_menu_debug(menu, full_redraw);
#endif
    }
    s_drawn_menu_key = menu_key;
}

void ui_overlay_draw_stage_intro(sn_u8 act_index, sn_u8 time_attack_mode) {
    load_ext_font();
    clear_scr2_keep_font();
    s_drawn_menu_key = 0xFAu;
    /* SCR1 (zone banner) in front of SCR2 (act plate) */
    HW_SCR_PRIO = 0x00u;

    draw_box(1u, 9u, 18u, 4u, 0u);
    if (act_index == SN_ACT_Z7_1) {
        draw_text_pal(4u, 10u, "FINAL ZONE", 1u);
    } else if (act_index == SN_ACT_Z7_2) {
        draw_text_pal(4u, 10u, "EXTRA ZONE", 2u);
    } else if ((act_index & 1u) == 0u) {
        draw_text_pal(7u, 10u, "ACT 1", 1u);
    } else {
        draw_text_pal(7u, 10u, "ACT 2", 1u);
    }
    if (time_attack_mode) {
        draw_text_pal(4u, 11u, "TIME ATTACK", 2u);
    } else {
        draw_text_pal(3u, 11u, "SONIC ADVANCE", 0u);
    }
}

void ui_overlay_draw_pause(sn_u8 cursor, sn_u8 control_swap, sn_u8 bgm_enabled,
                           sn_u8 perf_hud, sn_u8 act_index, sn_u32 score,
                           sn_u8 emeralds_mask, sn_u8 time_attack_mode) {
    load_ext_font();
    if (s_drawn_menu_key != 0xFDu) {
        clear_scr2_keep_font();
        s_drawn_menu_key = 0xFDu;
    } else {
        HW_SCR2_OFS_X = 0u;
        HW_SCR2_OFS_Y = 0u;
    }
    HW_SCR_PRIO = 0x80u;
#if SN_DEBUG_BUILD
    draw_box(1u, 3u, 18u, 13u, 0u);
    draw_text_pal(3u, 4u, time_attack_mode ? "TA" : "PAUSE", 1u);
    draw_text_pal(9u, 4u, act_short_label(act_index), 1u);
    draw_text_pal(3u, 5u, "SCORE:", 2u);
    draw_u32(10u, 5u, score, 2u);
    draw_emerald_slots(3u, 6u, emeralds_mask);
    draw_text(4u, 8u,  (cursor == 0u) ? "> RESUME" : "  RESUME");
    draw_text(4u, 9u,  (cursor == 1u) ? "> RESTART ACT" : "  RESTART ACT");
    draw_text(4u, 10u, control_swap
              ? ((cursor == 2u) ? "> CTRL A-JMP" : "  CTRL A-JMP")
              : ((cursor == 2u) ? "> CTRL B-JMP" : "  CTRL B-JMP"));
    draw_text(4u, 11u, bgm_enabled
              ? ((cursor == 3u) ? "> BGM ON" : "  BGM ON")
              : ((cursor == 3u) ? "> BGM OFF" : "  BGM OFF"));
    draw_text(4u, 12u, perf_hud
              ? ((cursor == 4u) ? "> PERF ON" : "  PERF ON")
              : ((cursor == 4u) ? "> PERF OFF" : "  PERF OFF"));
    draw_text(4u, 14u, (cursor == 5u) ? "> EXIT MENU" : "  EXIT MENU");
#else
    (void)perf_hud;
    draw_box(1u, 2u, 18u, 14u, 0u);
    draw_text_pal(3u, 3u, time_attack_mode ? "TA" : "PAUSE", 1u);
    draw_text_pal(9u, 3u, act_short_label(act_index), 1u);
    draw_text_pal(3u, 4u, "SCORE:", 2u);
    draw_u32(10u, 4u, score, 2u);
    draw_emerald_slots(3u, 5u, emeralds_mask);
    draw_text(4u, 7u,  (cursor == 0u) ? "> RESUME" : "  RESUME");
    draw_text(4u, 9u,  (cursor == 1u) ? "> RESTART ACT" : "  RESTART ACT");
    draw_text(4u, 11u, control_swap
              ? ((cursor == 2u) ? "> CTRL A-JMP" : "  CTRL A-JMP")
              : ((cursor == 2u) ? "> CTRL B-JMP" : "  CTRL B-JMP"));
    draw_text(4u, 13u, bgm_enabled
              ? ((cursor == 3u) ? "> BGM ON" : "  BGM ON")
              : ((cursor == 3u) ? "> BGM OFF" : "  BGM OFF"));
    draw_text(4u, 14u, (cursor == 4u) ? "> EXIT MENU" : "  EXIT MENU");
#endif
}

void ui_overlay_draw_act_clear(sn_u8 act_index, sn_u8 active_char, sn_u16 ring_count, sn_u16 timer_secs,
                               sn_u8 timer_cs, sn_u8 emerald_awarded, sn_u8 moon_unlocked,
                               sn_u32 score, sn_u8 emeralds_mask,
                               sn_u8 time_attack_mode, sn_u8 ta_new_record,
                               sn_u16 ta_best_secs, sn_u8 ta_best_cs) {
    sn_u32 time_bonus = sn_calc_time_bonus(timer_secs);
    sn_u32 rc32 = (sn_u32)ring_count;
    sn_u32 ring_bonus = (rc32 << 6) + (rc32 << 5) + (rc32 << 2);
    sn_u8  is_boss_act = (sn_u8)((act_index & 1u) || act_index >= 12u);

    load_ext_font();
    clear_scr2_keep_font();
    s_drawn_menu_key = 0xFCu;
    HW_SCR_PRIO = 0x80u;

    draw_box(1u, 2u, 18u, 15u, 0u);
    if (time_attack_mode) {
        draw_text_pal(3u, 3u, "TIME ATTACK", 1u);
        draw_text_pal(4u, 5u, act_short_label(act_index), 2u);
        draw_text(3u, 7u, "TIME:");
        draw_time_mscc(10u, 7u, timer_secs, timer_cs, 1u);
        draw_text(3u, 9u, "BEST:");
        draw_time_mscc(10u, 9u, ta_best_secs, ta_best_cs, 2u);
        if (ta_new_record) {
            draw_text_pal(4u, 12u, "NEW RECORD", 2u);
        } else {
            draw_text_pal(4u, 12u, "GOAL CLEAR", 0u);
        }
        draw_text_pal(3u, 15u, "B: COURSE MENU", 1u);
        return;
    }

    if (active_char == (sn_u8)SN_CHAR_KNUCKLES) {
        draw_text_pal(3u, 3u, "KNUX GOT THRU", 1u);
    } else if (active_char == (sn_u8)SN_CHAR_TAILS) {
        draw_text_pal(2u, 3u, "TAILS GOT THRU", 1u);
    } else if (active_char == (sn_u8)SN_CHAR_AMY) {
        draw_text_pal(3u, 3u, "AMY GOT THRU", 1u);
    } else {
        draw_text_pal(2u, 3u, "SONIC GOT THRU", 1u);
    }
    draw_text(3u, 5u, "TIME:");
    draw_u32(10u, 5u, time_bonus, 0u);
    draw_text(3u, 7u, "RING:");
    draw_u32(10u, 7u, ring_bonus, 0u);
    draw_text_pal(3u, 9u, "SCORE:", 2u);
    draw_u32(10u, 9u, score, 2u);

    if (emerald_awarded) {
        const SnActDesc *ad = sn_act_get(act_index);
        draw_text_pal(2u, 11u, "GOT CHAOS EMRLD", 2u);
        if (ad && ad->emerald_bit < SA1_MENU_EMERALD_COUNT) {
            draw_emerald_badge(17u, 11u, ad->emerald_bit, 1u);
        }
    } else if (act_index == SN_ACT_Z7_2) {
        draw_text_pal(4u, 11u, "TRUE ENDING", 2u);
    } else if (act_index == SN_ACT_Z7_1 && !moon_unlocked) {
        if ((emeralds_mask & SN_EMERALD_ALL_MASK) == SN_EMERALD_ALL_MASK) {
            draw_text_pal(2u, 11u, "FINAL ZONE CLEAR", 1u);
        } else {
            draw_text_pal(2u, 11u, "COLLECT 7 EMRLDS", 2u);
        }
    } else if (moon_unlocked && act_index == SN_ACT_Z7_1) {
        draw_text_pal(3u, 11u, "MOON ZONE OPEN", 2u);
    } else if (is_boss_act) {
        draw_text_pal(3u, 11u, "BOSS DEFEATED", 1u);
    }
    draw_emerald_slots(3u, 13u, emeralds_mask);

    if (act_index == SN_ACT_Z7_1 && moon_unlocked) {
        draw_text_pal(4u, 15u, "B: MOON ZONE", 2u);
    } else if (act_index >= SN_ACT_Z7_1) {
        draw_text_pal(5u, 15u, "B: ENDING", 1u);
    } else {
        draw_text_pal(5u, 15u, "B: NEXT ACT", 1u);
    }
}

void ui_overlay_draw_game_over(sn_u8 is_time_over, sn_u32 score) {
    load_ext_font();
    clear_scr2_keep_font();
    s_drawn_menu_key = 0xFBu;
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
    draw_text(4u, 13u, "A: MAIN MENU");
}

void ui_overlay_draw_ending_emeralds(sn_u8 active_char, sn_u8 emeralds_mask, sn_u8 blink_on) {
    sn_u8 i;
    sn_u8 cnt = 0u;
    char  cnt_str[4];

    load_ext_font();
    if (s_drawn_menu_key != 0xF9u) {
        clear_scr2_keep_font();
        s_drawn_menu_key = 0xF9u;
    }
    HW_SCR_PRIO = 0x80u;
    HW_SCR2_OFS_X = 0u;
    HW_SCR2_OFS_Y = (u8)((sn_u16)(0 - (sn_s16)VIEW_WIN_Y) & 0xFFu);

    for (i = 0u; i < 7u; ++i) {
        if (emeralds_mask & (sn_u8)(1u << i)) {
            cnt++;
        }
    }
    cnt_str[0] = (char)('0' + cnt);
    cnt_str[1] = '/';
    cnt_str[2] = '7';
    cnt_str[3] = '\0';

    /* Drawn inside 160x120 LetterBox rows 1..13 (20x15 visible rows) */
    draw_box(1u, 1u, 18u, 13u, 0u);
    draw_text_pal(2u, 2u, "CONGRATULATIONS", 1u);
    if (active_char == (sn_u8)SN_CHAR_TAILS) {
        draw_text_pal(4u, 4u, "TAILS CLEAR", 0u);
    } else if (active_char == (sn_u8)SN_CHAR_KNUCKLES) {
        draw_text_pal(3u, 4u, "KNUCKLES CLEAR", 0u);
    } else if (active_char == (sn_u8)SN_CHAR_AMY) {
        draw_text_pal(5u, 4u, "AMY CLEAR", 0u);
    } else {
        draw_text_pal(4u, 4u, "SONIC CLEAR", 0u);
    }
    if (cnt == 7u && active_char != (sn_u8)SN_CHAR_SONIC) {
        draw_text_pal(3u, 6u, "PLAY AS SONIC", 2u);
        draw_text_pal(3u, 7u, "FOR MOON ZONE", 2u);
    } else {
        draw_text_pal(3u, 6u, "COLLECT ALL 7", 2u);
        draw_text_pal(3u, 7u, "CHAOS EMERALDS", 2u);
    }
    draw_emerald_slots(2u, 9u, emeralds_mask);
    draw_text_pal(15u, 9u, cnt_str, 1u);

    draw_box(2u, 12u, 16u, 1u, 0u);
    if (blink_on) {
        draw_text_pal(4u, 12u, "PRESS OPTION", 1u);
    }
}

void ui_overlay_draw_true_ending_finale(sn_u8 active_char, sn_u8 blink_on) {
    (void)active_char;
    /* Preserve HW_PAL_SCR2[16..63] for dual-plane ART_B v1 illustration above rows 12..14 */
    load_ext_font_tiles_only();
    s_drawn_menu_key = 0xF8u;
    HW_SCR_PRIO = 0x00u; /* SCR1 rows 0..11 in front; SCR1 rows 12..14 cleared to show SCR2 finale card */
    HW_SCR2_OFS_X = 0u;
    HW_SCR2_OFS_Y = (u8)((sn_u16)(0 - (sn_s16)VIEW_WIN_Y) & 0xFFu);

    draw_box(0u, 12u, 20u, 3u, 0u);
    draw_text_pal(2u, 12u, "CONGRATULATIONS", 1u);
    draw_text_pal(6u, 13u, "THE END", 0u);
    if (blink_on) {
        draw_text_pal(4u, 14u, "PRESS OPTION", 2u);
    }
}
