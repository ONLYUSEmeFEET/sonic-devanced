/*
 * tcg_ngpc_k2ge.c - K2GE 2bpp direct-to-VRAM renderer and 2-sprite-layer
 * emitter for standalone NGPC Tiny Chao Garden (Garden, Rename, Matching, RPS).
 *
 * Uses strictly extracted EU graphics (build/gen_assets_v2/gfx/tcg_gfx_data.h)
 * and EU charset/glyph tables (build/gen_assets_v2/text/tcg_text_data.h).
 * Zero static TcgRenderList or 128-entry GBA OAM shadow in BSS.
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror) and NgpCraft safe.
 */
#include "tcg_ngpc_k2ge.h"
#include "../../../include/tcg_minigame_api.h"
#include "../tcg_rename.h"
#include "../tcg_shop.h"
#include "../tcg_mg_shared.h"
#include "../../../build/gen_assets_v2/gfx/tcg_gfx_data.h"
#include "../../../build/gen_assets_v2/text/tcg_text_data.h"

#if !defined(TCG_HOST_BUILD) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST) && !defined(__GNUC__) && !defined(_MSC_VER)
#define TCG_K2GE_HW 1
#include "../../hw/ngpc_regs.h"
#else
#define TCG_K2GE_HW 0
#define SPR_HIDE    0x00u
#define SPR_BEHIND  0x08u
#define SPR_MID     0x10u
#define SPR_FRONT   0x18u
#define SPR_VFLIP   0x40u
#define SPR_HFLIP   0x80u
#define SPR_MAX     64u
#define SCR_MAP_W   32u
#define SCR_MAP_H   32u
#define SCR_ENTRY(tile, pal, hflip, vflip) \
    ((u16)((tile) & 0xFFu) | \
     (((u16)((hflip) & 1u)) << 15) | \
     (((u16)((vflip) & 1u)) << 14) | \
     (((u16)((pal) & 0xFu)) << 9) | \
     (((u16)(((tile) >> 8) & 1u)) << 8))
#endif

/* Pure 12-bit K2GE RGB444 fade toward black (to_white == 0) or white (1) */
u16 tcg_ngpc_k2ge_fade_color(u16 k2ge_bgr444, u8 fade_level, u8 to_white) {
    u16 r;
    u16 g;
    u16 b;
    u16 f;

    if (fade_level == 0u) {
        return k2ge_bgr444;
    }
    f = (fade_level > 16u) ? 16u : (u16)fade_level;
    r = (u16)(k2ge_bgr444 & 0x000Fu);
    g = (u16)((k2ge_bgr444 >> 4) & 0x000Fu);
    b = (u16)((k2ge_bgr444 >> 8) & 0x000Fu);

    if (to_white != 0u) {
        r = (u16)(r + (((15u - r) * f) >> 4));
        g = (u16)(g + (((15u - g) * f) >> 4));
        b = (u16)(b + (((15u - b) * f) >> 4));
    } else {
        u16 keep = (u16)(16u - f);
        r = (u16)((r * keep) >> 4);
        g = (u16)((g * keep) >> 4);
        b = (u16)((b * keep) >> 4);
    }

    return (u16)((r & 0x0Fu) | ((g & 0x0Fu) << 4) | ((b & 0x0Fu) << 8));
}

#if defined(TCG_DEVTRACE) || !TCG_K2GE_HW
static u32 hash_mix32(u32 h, u32 v) {
    h = (u32)(h ^ v);
    h = (u32)(h * 16777619ul);
    return h;
}
#define TCG_HASH_MIX(h, v) ((h) = hash_mix32((h), (v)))
#else
#define TCG_HASH_MIX(h, v) ((void)0)
#endif

#if TCG_K2GE_HW
/* Precomputed 4-bit channel fade LUTs: ((c * (16 - f)) >> 4) and c + (((15 - c) * f) >> 4) */
static const u8 k_fade_black[17][16] = {
    { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9,10,11,12,13,14,15 },
    { 0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9,10,11,12,13,14 },
    { 0, 0, 1, 2, 3, 4, 5, 6, 7, 7, 8, 9,10,11,12,13 },
    { 0, 0, 1, 2, 3, 4, 4, 5, 6, 7, 8, 8, 9,10,11,12 },
    { 0, 0, 1, 2, 3, 3, 4, 5, 6, 6, 7, 8, 9, 9,10,11 },
    { 0, 0, 1, 2, 2, 3, 4, 4, 5, 6, 6, 7, 8, 8, 9,10 },
    { 0, 0, 1, 1, 2, 3, 3, 4, 5, 5, 6, 6, 7, 8, 8, 9 },
    { 0, 0, 1, 1, 2, 2, 3, 3, 4, 5, 5, 6, 6, 7, 7, 8 },
    { 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7 },
    { 0, 0, 0, 1, 1, 2, 2, 3, 3, 3, 4, 4, 5, 5, 6, 6 },
    { 0, 0, 0, 1, 1, 1, 2, 2, 3, 3, 3, 4, 4, 4, 5, 5 },
    { 0, 0, 0, 0, 1, 1, 1, 2, 2, 2, 3, 3, 3, 4, 4, 4 },
    { 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3 },
    { 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2 },
    { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1 },
    { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }
};

static const u8 k_fade_white[17][16] = {
    { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9,10,11,12,13,14,15 },
    { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9,10,11,12,13,14,15 },
    { 1, 2, 3, 4, 5, 6, 7, 8, 8, 9,10,11,12,13,14,15 },
    { 2, 3, 4, 5, 6, 6, 7, 8, 9,10,10,11,12,13,14,15 },
    { 3, 4, 5, 6, 6, 7, 8, 9, 9,10,11,12,12,13,14,15 },
    { 4, 5, 6, 6, 7, 8, 8, 9,10,10,11,12,12,13,14,15 },
    { 5, 6, 6, 7, 8, 8, 9,10,10,11,11,12,13,13,14,15 },
    { 6, 7, 7, 8, 8, 9, 9,10,11,11,12,12,13,13,14,15 },
    { 7, 8, 8, 9, 9,10,10,11,11,12,12,13,13,14,14,15 },
    { 8, 8, 9, 9,10,10,11,11,11,12,12,13,13,14,14,15 },
    { 9, 9,10,10,10,11,11,12,12,12,13,13,13,14,14,15 },
    {10,10,10,11,11,11,12,12,12,13,13,13,14,14,14,15 },
    {11,11,11,12,12,12,12,13,13,13,13,14,14,14,14,15 },
    {12,12,12,12,12,13,13,13,13,13,14,14,14,14,14,15 },
    {13,13,13,13,13,13,13,14,14,14,14,14,14,14,14,15 },
    {14,14,14,14,14,14,14,14,14,14,14,14,14,14,14,15 },
    {15,15,15,15,15,15,15,15,15,15,15,15,15,15,15,15 }
};

/* Midnight-Navy OPTION menu palettes (0: transparent, 1: text, 2: soft AA/border, 3: deep navy) */
static const u16 k_opt_menu_pal_k2ge[4] = { 0x0000u, 0x0FFFu, 0x0964u, 0x0521u };
static const u16 k_opt_dim_pal_k2ge[4]  = { 0x0000u, 0x0877u, 0x0644u, 0x0521u };
/* RPS warning light lit palette (bright red/amber flash) */
static const u16 k_rps_light_on_pal[4]  = { 0x0000u, 0x011Du, 0x028Fu, 0x05FFu };
/* RPS compact top HUD alert palette (crisp white text on bright red background) */
static const u16 k_rps_hud_alert_pal[4] = { 0x0000u, 0x0FFFu, 0x05FFu, 0x011Du };
/* Minigame HUD digits palette (crisp dark ink on warm cream/white) */
static const u16 k_mg_digits_pal_k2ge[4] = { 0x0000u, 0x0112u, 0x0555u, 0x0EFFu };
/* Minigame HUD Gold Ring icon palette (bright gold + warm amber on Midnight-Navy HUD bg) */
static const u16 k_mg_ring_icon_pal_k2ge[4] = { 0x0000u, 0x03FFu, 0x009Fu, 0x0521u };
/* RPS HUD Red Heart icon palette (ruby red + pink highlight on Midnight-Navy HUD bg) */
static const u16 k_mg_heart_icon_pal_k2ge[4] = { 0x0000u, 0x022Fu, 0x09AFu, 0x0521u };
/* Unused Garden SCR1 palette slots repurposed for 0-OAM Shop Fruit icons */
static const u8 k_shop_fruit_scr1_pal[5] = { 1u, 3u, 6u, 7u, 8u };
/* Shop hovered price blink palette (crisp white ink on seamless Shop cream 0x0BEFu) */
static const u16 k_shop_price_hl_pal_k2ge[4] = { 0x0000u, 0x0FFFu, 0x0DDDu, 0x0BEFu };
/* Matching hold-B peek HUD glyphs: R, I, N, G, M, S, space */
static const u8 k_match_hud_glyphs[7] = { 0x32u, 0x29u, 0x2Eu, 0x27u, 0x2Du, 0x33u, 0x00u };
/* RPS compact top HUD glyphs: space, T, I, M, E, L, F, R, N, G, S, : */
static const u8 k_rps_hud_glyphs[12] = {
    0x00u, 0x34u, 0x29u, 0x2Du, 0x25u, 0x2Cu, 0x26u, 0x32u, 0x2Eu, 0x27u, 0x33u, 0x1Au
};
/* Minigame Pause dialog glyphs: CONTINUE (8) and QUIT (4) from EU charset 0x02019FF4 */
static const u8 k_mg_pause_cont_glyphs[8] = { 0x23u, 0x2Fu, 0x2Eu, 0x34u, 0x29u, 0x2Eu, 0x35u, 0x25u };
static const u8 k_mg_pause_quit_glyphs[4] = { 0x31u, 0x35u, 0x29u, 0x34u };

/* Solid opaque box & border tiles (00 never emitted so zero grass bleed!) */
static const u16 k_solid_fill_tile[8] = {
    0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu, 0xFFFFu
};
static const u16 k_solid_bdr_tile[8] = {
    0xAAAAu, 0xAAAAu, 0xAFFAu, 0xAFFAu, 0xAFFAu, 0xAFFAu, 0xAAAAu, 0xAAAAu
};
static const u16 k_rename_cur_tile[8] = {
    0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x5555u, 0x5555u
};
/* Crisp top 3 rows (y=5..7) of Rename B-button pill overlaid on SCR1 row 15 cols 20..21 */
static const u16 k_rename_b_top_tiles[16] = {
    0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0015u, 0x007Fu, 0x0075u,
    0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x5000u, 0xD400u, 0x7400u
};
#if TCG_K2GE_HW
static u8 s_shop_clip_x = 0u;
static u8 s_ren_btn_pals[4] = { 0xFFu, 0xFFu, 0xFFu, 0xFFu };

static u16 rename_color_to_hl(u16 c) {
    if (c == 0x0C00u) {
        return 0x005Bu;
    }
    if (c == 0x0F22u) {
        return 0x016Fu;
    }
    if (c == 0x0F93u) {
        return 0x09CFu;
    }
    return c;
}

static void rename_scan_patch_pals(const u16 *patch, u8 n) {
    u8 i;
    for (i = 0u; i < n; ++i) {
        u16 gtile = (u16)(patch[i] & 0x03FFu);
        u8 pal;
        u8 s;
        if (gtile >= (u16)TCG_RENAME_UI_TILE_COUNT) {
            continue;
        }
        pal = tcg_rename_ui_tile_pal_idx[gtile];
        if (pal >= 12u) {
            continue;
        }
        for (s = 0u; s < 4u; ++s) {
            if (s_ren_btn_pals[s] == pal) {
                break;
            }
            if (s_ren_btn_pals[s] == 0xFFu) {
                s_ren_btn_pals[s] = pal;
                break;
            }
        }
    }
}

static void rename_register_btn_pals(void) {
    s_ren_btn_pals[0] = 0xFFu;
    s_ren_btn_pals[1] = 0xFFu;
    s_ren_btn_pals[2] = 0xFFu;
    s_ren_btn_pals[3] = 0xFFu;
    rename_scan_patch_pals(tcg_rename_patch_btn_del, 6u);
    rename_scan_patch_pals(tcg_rename_patch_btn_sp, 6u);
    rename_scan_patch_pals(tcg_rename_patch_btn_ok, 6u);
    rename_scan_patch_pals(tcg_rename_patch_btn_cancel_en, 12u);
}
#endif
/* 8x8 opaque Gold Ring icon for Garden Shop header (HW_PAL_SCR1[2]: 1=black, 2=gold, 3=cream) */
static const u16 k_shop_ring_tile[8] = {
    0xF55Fu, 0xDAA7u, 0x6559u, 0x67D9u, 0x67D9u, 0x6559u, 0xDAA7u, 0xF55Fu
};
/* 8x8 opaque Gold Ring icon for Minigame Navy HUD (HW_PAL_SCR1[12]: 1=bright gold, 2=amber, 3=navy) */
static const u16 k_hud_ring_tile[8] = {
    0xF96Fu, 0xE55Bu, 0x97D6u, 0x5FF5u, 0x5FF5u, 0x97D6u, 0xE55Bu, 0xF96Fu
};
/* 8x8 opaque Clock icon for RPS Navy/Alert HUD (HW_PAL_SCR1[15/14]: 1=white face, 2=rim, 3=bg/hands) */
static const u16 k_hud_clock_tile[8] = {
    0xFD7Fu, 0xF96Fu, 0xE75Bu, 0x9756u, 0x97F6u, 0xE55Bu, 0xF96Fu, 0xFEBFu
};
/* 8x8 opaque Heart icon for RPS Navy/Alert HUD (HW_PAL_SCR1[11/14]: 1=ruby/white, 2=pink/gold, 3=bg) */
static const u16 k_hud_heart_tile[8] = {
    0xFFFFu, 0xD75Fu, 0x6557u, 0x5557u, 0x5557u, 0xD55Fu, 0xF57Fu, 0xFDFFu
};

/* Division-free decimal formatter (0..99999) avoiding 32-bit C9H_divlu on 6 MHz CPU */
static void u32_to_dec5(u32 val, u8 out[5]) {
    u8 d;
    if (val > 99999ul) {
        val = 99999ul;
    }
    d = 0u; while (val >= 10000ul) { val -= 10000ul; d = (u8)(d + 1u); } out[0] = d;
    d = 0u; while (val >= 1000ul)  { val -= 1000ul;  d = (u8)(d + 1u); } out[1] = d;
    d = 0u; while (val >= 100ul)   { val -= 100ul;   d = (u8)(d + 1u); } out[2] = d;
    d = 0u; while (val >= 10ul)    { val -= 10ul;    d = (u8)(d + 1u); } out[3] = d;
    out[4] = (u8)val;
}

static void u8_to_dec2(u8 val, u8 *tens, u8 *ones) {
    u8 t = 0u;
    if (val > 99u) {
        val = 99u;
    }
    while (val >= 10u) {
        val = (u8)(val - 10u);
        t = (u8)(t + 1u);
    }
    *tens = t;
    *ones = val;
}

static void hw_wait_vblank_start(void) {
#ifndef TCG_DEVTRACE
    while (HW_RAS_V < 152u) {
        HW_WATCHDOG = WATCHDOG_CLEAR;
    }
#endif
}

static void hw_zero_empty_tile(void) {
    volatile u16 *dst = HW_TILE_DATA + ((u32)TCG_VRAM_EMPTY_TILE << 3);
    u8 i;
    for (i = 0u; i < 8u; ++i) {
        dst[i] = 0u;
    }
}

static void hw_upload_tiles(u16 vram_tile_base, const u16 *src_words, u16 tile_count) {
    volatile u16 *dst = HW_TILE_DATA + ((u32)vram_tile_base << 3);
    u16 total_words = (u16)(tile_count << 3);
    u16 i;

    for (i = 0u; i < total_words; ++i) {
        dst[i] = src_words[i];
    }
}

/* Upload 2bpp tiles with transparent pixels (00) filled to color 3 (11) for opaque SCR1 dialogs */
static void hw_upload_tiles_opaque(u16 vram_tile_base, const u16 *src_words, u16 tile_count) {
    volatile u16 *dst = HW_TILE_DATA + ((u32)vram_tile_base << 3);
    u16 total_words = (u16)(tile_count << 3);
    u16 i;

    for (i = 0u; i < total_words; ++i) {
        u16 w = src_words[i];
        u16 out = 0u;
        u8 sh;
        for (sh = 0u; sh < 16u; sh = (u8)(sh + 2u)) {
            u16 px = (u16)((w >> sh) & 3u);
            if (px == 0u) {
                px = 3u;
            } else if (px == 2u) {
                px = 1u;
            }
            out = (u16)(out | (u16)(px << sh));
        }
        dst[i] = out;
    }
}

/* Upload a 2bpp charset glyph with transparent pixels (00) filled to color 3 (11)
 * so text drawn on SCR1 over SCR2 has a solid opaque background. */
static void hw_upload_glyph_opaque(u16 vram_tile, u16 glyph_id) {
    volatile u16 *dst;
    const u16 *src;
    u8 r;

    if (glyph_id >= (u16)TCG_CHARSET_GLYPH_COUNT) {
        glyph_id = 0u;
    }
    dst = HW_TILE_DATA + ((u32)vram_tile << 3);
    src = tcg_charset_tiles_2bpp + ((u32)glyph_id << 3);
    for (r = 0u; r < 8u; ++r) {
        u16 w = src[r];
        u16 out = 0u;
        u8 sh;
        for (sh = 0u; sh < 16u; sh = (u8)(sh + 2u)) {
            u16 px = (u16)((w >> sh) & 3u);
            if (px == 0u) {
                px = 3u;
            } else if (px == 2u) {
                px = 1u;
            }
            out = (u16)(out | (u16)(px << sh));
        }
        dst[r] = out;
    }
}

static void hw_write_pal4(volatile u16 *pal_base, u8 pal_idx, const u16 *cols, u8 fade, u8 to_white) {
    volatile u16 *dst = pal_base + ((u16)pal_idx << 2);
    const u8 *lut;
    u8 k;

    dst[0] = 0x0000u;
    if (fade == 0u) {
        dst[1] = cols[1];
        dst[2] = cols[2];
        dst[3] = cols[3];
        return;
    }
    if (fade >= 16u) {
        u16 solid = (to_white != 0u) ? 0x0FFFu : 0x0000u;
        dst[1] = solid;
        dst[2] = solid;
        dst[3] = solid;
        return;
    }
    lut = (to_white != 0u) ? k_fade_white[fade] : k_fade_black[fade];
    for (k = 1u; k < 4u; ++k) {
        u16 c = cols[k];
        dst[k] = (u16)((u16)lut[c & 0xFu] |
                       ((u16)lut[(c >> 4) & 0xFu] << 4) |
                       ((u16)lut[(c >> 8) & 0xFu] << 8));
    }
}

static void hw_clear_scr(volatile u16 *map) {
    u16 empty = SCR_ENTRY(TCG_VRAM_EMPTY_TILE, 0u, 0u, 0u);
    u16 i;
    for (i = 0u; i < 1024u; ++i) {
        map[i] = empty;
    }
}

/* 4-byte aligned shadow OAM & scroll registers committed atomically at VBlank start (zero tearing!) */
static u32 s_oam_sh_data32[64];
static u8  s_oam_sh_pal[64];
static u8  s_sh_scr_x;
static u8  s_sh_scr_y;
static u8  s_sh_max_oam;
static u8  s_sh_pending;
#define OAM_SH_DATA ((u8 *)(void *)s_oam_sh_data32)

static void hw_hide_oam_range(u8 start_idx, u8 end_idx) {
    u8 i;
    u8 *sd = OAM_SH_DATA;
    for (i = start_idx; i < end_idx; ++i) {
        u16 off = (u16)((u16)i << 2);
        sd[off + 1u] = SPR_HIDE;
    }
}

static void hw_clear_oam_hw_now(void) {
    u8 i;
    for (i = 0u; i < (u8)SPR_MAX; ++i) {
        u16 off = (u16)((u16)i << 2);
        s_oam_sh_data32[i] = 0ul;
        s_oam_sh_pal[i] = 0u;
        HW_SPR_DATA[off + 1u] = SPR_HIDE;
    }
    s_sh_max_oam = 0u;
    s_sh_pending = 0u;
}

#define HW_PUT_SPR(sp, pp, tile, pal, flags, sx, sy) do { \
    *(sp)++ = (u8)((tile) & 0xFFu); \
    *(sp)++ = (u8)((flags) | (u8)(((tile) >> 8) & 1u)); \
    *(sp)++ = (u8)((sx) & 0xFF); \
    *(sp)++ = (u8)((sy) & 0xFF); \
    *(pp)++ = (u8)((pal) & 0x0Fu); \
} while (0)

static u8 hw_emit_spr(u8 oam_idx, u16 tile, u8 pal, u8 flags, s16 sx, s16 sy) {
    u16 off;
    u8 *sd;
    if (oam_idx >= (u8)SPR_MAX) {
        return oam_idx;
    }
    if (sx <= -8 || sx >= 160 || sy <= -8 || sy >= 152) {
        return oam_idx;
    }
    if (s_shop_clip_x != 0u && (flags & 0x18u) == SPR_MID && sx < (s16)s_shop_clip_x) {
        return oam_idx;
    }
    sd = OAM_SH_DATA;
    off = (u16)((u16)oam_idx << 2);
    sd[off + 0u] = (u8)(tile & 0xFFu);
    sd[off + 1u] = (u8)(flags | (u8)((tile >> 8) & 1u));
    sd[off + 2u] = (u8)(sx & 0xFF);
    sd[off + 3u] = (u8)(sy & 0xFF);
    s_oam_sh_pal[oam_idx] = (u8)(pal & 0x0Fu);
    return (u8)(oam_idx + 1u);
}
#endif

/* 5 presentation-only K2GE Jewel palettes (indices 14..18) for SA2B/SADX Jewel Chao
 * whose target RGB had weak perceptual match (dE > 135) against the 14 pastel GBA palettes.
 * Save format stays 100% GBA/SA2B compatible (sec[0x72] keeps 0..13; c[0xDA] keeps Jewel ID).
 *   14: Pure Pearl / White Jewel (Steely!)
 *   15: Metallic Silver / Steel
 *   16: Deep Ruby / Crimson
 *   17: Deep Amethyst / Violet
 *   18: Warm Metallic Gold
 */
static const u16 k_tcg_jewel_pal_a[5][4] = {
    { 0x0000u, 0x0FFFu, 0x0DDDu, 0x096Fu }, /* 14: Pure Pearl / White Jewel */
    { 0x0000u, 0x0DCCu, 0x0988u, 0x096Fu }, /* 15: Metallic Silver / Steel */
    { 0x0000u, 0x032Eu, 0x0219u, 0x096Fu }, /* 16: Deep Ruby / Crimson */
    { 0x0000u, 0x0E39u, 0x0915u, 0x096Fu }, /* 17: Deep Amethyst / Violet */
    { 0x0000u, 0x01CFu, 0x007Bu, 0x096Fu }  /* 18: Warm Metallic Gold */
};
static const u16 k_tcg_jewel_pal_b[5][4] = {
    { 0x0000u, 0x0000u, 0x0FFFu, 0x0FEEu }, /* 14: Pure Pearl / White Jewel */
    { 0x0000u, 0x0000u, 0x0FFFu, 0x0BAAu }, /* 15: Metallic Silver / Steel */
    { 0x0000u, 0x0000u, 0x0FFFu, 0x041Fu }, /* 16: Deep Ruby / Crimson */
    { 0x0000u, 0x0000u, 0x0FFFu, 0x0F5Bu }, /* 17: Deep Amethyst / Violet */
    { 0x0000u, 0x0000u, 0x0FFFu, 0x03EFu }  /* 18: Warm Metallic Gold */
};

/* Deterministic Jewel ID (0x00..0x1A) -> 0..18 NGPC presentation palette */
static const u8 k_tcg_jewel_to_pal[27] = {
    0u,  /* 0x00: None */
    18u, /* 0x01: Yellow Jewel / SADX Gold -> Warm Gold */
    15u, /* 0x02: White Jewel / SADX Silver -> Metallic Silver/Steel (Steely!) */
    3u,  /* 0x03: Pink Jewel   -> Pink */
    4u,  /* 0x04: Blue Jewel   -> Blue */
    15u, /* 0x05: Grey Jewel   -> Metallic Silver/Steel */
    5u,  /* 0x06: Green Jewel  -> Green */
    16u, /* 0x07: Red Jewel    -> Deep Ruby */
    7u,  /* 0x08: Sky Blue Jwl -> Sky Blue */
    17u, /* 0x09: Purple Jewel -> Deep Amethyst */
    11u, /* 0x0A: Orange Jewel -> Orange */
    9u,  /* 0x0B: Black Jewel  -> Black */
    18u, /* 0x0C: Gold         -> Warm Gold */
    15u, /* 0x0D: Silver       -> Metallic Silver/Steel */
    16u, /* 0x0E: Ruby         -> Deep Ruby */
    4u,  /* 0x0F: Sapphire     -> Blue */
    5u,  /* 0x10: Emerald      -> Green */
    17u, /* 0x11: Amethyst     -> Deep Amethyst */
    7u,  /* 0x12: Aquamarine   -> Sky Blue */
    16u, /* 0x13: Garnet       -> Deep Ruby */
    9u,  /* 0x14: Onyx         -> Black */
    10u, /* 0x15: Peridot      -> Lime Green */
    18u, /* 0x16: Topaz        -> Warm Gold */
    14u, /* 0x17: Pearl        -> Pure Pearl White */
    13u, /* 0x18: Metal 1      -> Brown */
    15u, /* 0x19: Metal 2      -> Metallic Silver/Steel */
    14u  /* 0x1A: Glass        -> Pure Pearl White */
};

u8 tcg_ngpc_resolve_chao_pal_ex(u8 egg_clr, u8 jewel, u8 chao_type) {
    if (jewel > 0u && jewel < 27u) {
        return k_tcg_jewel_to_pal[jewel];
    }
    if (egg_clr > 0u && egg_clr < (u8)TCG_CHAO_PAL_VARIANT_COUNT) {
        return egg_clr;
    }
    /* Special / Character Chao default colors when base color & jewel are unset */
    if (chao_type == 0x17u) return 1u;  /* Tails -> Yellow */
    if (chao_type == 0x18u) return 8u;  /* Knuckles -> Red */
    if (chao_type == 0x19u) return 3u;  /* Amy -> Pink */
    if (chao_type == 0x14u) return 7u;  /* Neutral Chaos -> Sky Blue / Cyan */
    if (chao_type == 0x15u) return 14u; /* Hero Chaos -> Pure Pearl White */
    if (chao_type == 0x16u) return 9u;  /* Dark Chaos -> Black */
    if (chao_type == 0x0Du) return 6u;  /* Dark/Fly (NiGHTS) -> Purple */
    return 0u;
}

u8 tcg_ngpc_resolve_chao_pal(u8 egg_clr, u8 jewel) {
    return tcg_ngpc_resolve_chao_pal_ex(egg_clr, jewel, 0u);
}

const u16 *tcg_ngpc_chao_pal_a(u8 pal_idx) {
    if (pal_idx >= (u8)TCG_CHAO_PAL_VARIANT_COUNT && pal_idx < (u8)TCG_CHAO_PAL_TOTAL_COUNT) {
        return k_tcg_jewel_pal_a[pal_idx - (u8)TCG_CHAO_PAL_VARIANT_COUNT];
    }
    return tcg_chao_pal_a[(pal_idx < (u8)TCG_CHAO_PAL_VARIANT_COUNT) ? pal_idx : 0u];
}

const u16 *tcg_ngpc_chao_pal_b(u8 pal_idx) {
    if (pal_idx >= (u8)TCG_CHAO_PAL_VARIANT_COUNT && pal_idx < (u8)TCG_CHAO_PAL_TOTAL_COUNT) {
        return k_tcg_jewel_pal_b[pal_idx - (u8)TCG_CHAO_PAL_VARIANT_COUNT];
    }
    return tcg_chao_pal_b[(pal_idx < (u8)TCG_CHAO_PAL_VARIANT_COUNT) ? pal_idx : 0u];
}

static void apply_palettes(TcgNgpcK2geState *st, u8 fade, u8 to_white) {
#if TCG_K2GE_HW
    u8 i;
    u8 chao_idx = (st->chao_pal_idx < (u8)TCG_CHAO_PAL_TOTAL_COUNT) ? st->chao_pal_idx : 0u;
    const u16 *chao_pa = tcg_ngpc_chao_pal_a(chao_idx);
    const u16 *chao_pb_src = tcg_ngpc_chao_pal_b(chao_idx);
    u16 chao_pb_buf[4];
    const u16 *chao_pb;
    u8 egg_idx = (st->egg_pal_idx < (u8)TCG_EGG_PAL_VARIANT_COUNT) ? st->egg_pal_idx : 0u;

    /* Monotone (solid-colored) Chao: match tip/accent (pal_b[3]) to body main color (pal_a[1]) */
    if (st->chao_monotone != 0u && chao_idx < (u8)TCG_CHAO_PAL_VARIANT_COUNT) {
        chao_pb_buf[0] = chao_pb_src[0];
        chao_pb_buf[1] = chao_pb_src[1];
        chao_pb_buf[2] = chao_pb_src[2];
        chao_pb_buf[3] = chao_pa[1];
        chao_pb = chao_pb_buf;
    } else {
        chao_pb = chao_pb_src;
    }

    HW_PAL_WIN[0] = 0x0000u;

    if (st->screen_mode == TCG_CAM_MODE_RENAME) {
        u16 bg0 = tcg_rename_ui_pals[0][3];
        HW_PAL_BG[0] = tcg_ngpc_k2ge_fade_color(bg0, fade, to_white);
        for (i = 0u; i < 12u; ++i) {
            hw_write_pal4(HW_PAL_SCR2, i, tcg_rename_ui_pals[i], fade, to_white);
            hw_write_pal4(HW_PAL_SCR1, i, tcg_rename_ui_pals[i], fade, to_white);
        }
        /* SCR2 slots 12..15: retail orange highlight variants of button palettes */
        for (i = 0u; i < 4u; ++i) {
            u8 bp = s_ren_btn_pals[i];
            if (bp < 12u) {
                u16 hl[4];
                u8 c;
                for (c = 0u; c < 4u; ++c) {
                    hl[c] = rename_color_to_hl(tcg_rename_ui_pals[bp][c]);
                }
                hw_write_pal4(HW_PAL_SCR2, (u8)(12u + i), hl, fade, to_white);
            } else {
                hw_write_pal4(HW_PAL_SCR2, (u8)(12u + i), tcg_rename_ui_pals[0], fade, to_white);
            }
        }
        for (i = 0u; i < 4u; ++i) {
            hw_write_pal4(HW_PAL_SCR1, (u8)(12u + i), tcg_charset_pals_k2ge[i], fade, to_white);
        }
        hw_write_pal4(HW_PAL_SPR, TCG_SPR_PAL_HAND_A, tcg_hand_pal_a[0], fade, to_white);
        hw_write_pal4(HW_PAL_SPR, TCG_SPR_PAL_HAND_B, tcg_hand_pal_b[0], fade, to_white);
        hw_write_pal4(HW_PAL_SPR, TCG_SPR_PAL_CHAO_A, chao_pa, fade, to_white);
        hw_write_pal4(HW_PAL_SPR, TCG_SPR_PAL_CHAO_B, chao_pb, fade, to_white);
        return;
    }

    if (st->screen_mode == TCG_CAM_MODE_MATCH) {
        HW_PAL_BG[0] = tcg_ngpc_k2ge_fade_color(0x0321u, fade, to_white);
        for (i = 0u; i < 8u; ++i) {
            hw_write_pal4(HW_PAL_SCR2, i, tcg_mg_shared_bg_pals[i], fade, to_white);
            hw_write_pal4(HW_PAL_SCR2, (u8)(8u + i), tcg_match_bg_extra_pals[i], fade, to_white);
        }
        for (i = 0u; i < 10u; ++i) {
            hw_write_pal4(HW_PAL_SCR1, i, tcg_match_obj_pals[i], fade, to_white);
        }
        hw_write_pal4(HW_PAL_SCR1, 10u, tcg_mg_shared_bg_pals[0], fade, to_white);  /* GAME OVER */
        hw_write_pal4(HW_PAL_SCR1, 11u, k_mg_heart_icon_pal_k2ge, fade, to_white);  /* Red Heart HUD icon */
        hw_write_pal4(HW_PAL_SCR1, 12u, k_mg_ring_icon_pal_k2ge, fade, to_white);   /* Gold Ring HUD icon */
        hw_write_pal4(HW_PAL_SCR1, 13u, k_opt_dim_pal_k2ge, fade, to_white);       /* Pause dim item */
        hw_write_pal4(HW_PAL_SCR1, 14u, k_mg_digits_pal_k2ge, fade, to_white);
        hw_write_pal4(HW_PAL_SCR1, 15u, k_opt_menu_pal_k2ge, fade, to_white);
        hw_write_pal4(HW_PAL_SPR, TCG_SPR_PAL_HAND_A, tcg_hand_pal_a[0], fade, to_white);
        hw_write_pal4(HW_PAL_SPR, TCG_SPR_PAL_HAND_B, tcg_hand_pal_b[0], fade, to_white);
        hw_write_pal4(HW_PAL_SPR, TCG_SPR_PAL_CHAO_A, chao_pa, fade, to_white);
        hw_write_pal4(HW_PAL_SPR, TCG_SPR_PAL_CHAO_B, chao_pb, fade, to_white);
        for (i = 0u; i < 10u; ++i) {
            hw_write_pal4(HW_PAL_SPR, (u8)(4u + i), tcg_match_obj_pals[i], fade, to_white);
        }
        hw_write_pal4(HW_PAL_SPR, 14u, tcg_mg_shared_obj_pals[0], fade, to_white);
        hw_write_pal4(HW_PAL_SPR, 15u, tcg_mg_shared_obj_pals[1], fade, to_white);
        return;
    }

    if (st->screen_mode == TCG_CAM_MODE_RPS) {
        HW_PAL_BG[0] = tcg_ngpc_k2ge_fade_color(0x0321u, fade, to_white);
        for (i = 0u; i < 8u; ++i) {
            hw_write_pal4(HW_PAL_SCR2, i, tcg_mg_shared_bg_pals[i], fade, to_white);
            hw_write_pal4(HW_PAL_SCR2, (u8)(8u + i), tcg_rps_bg_extra_pals[i], fade, to_white);
        }
        /* Slot 7 of SCR2 mirrors active warning light flash when triggered */
        hw_write_pal4(HW_PAL_SCR2, 7u, k_rps_light_on_pal, fade, to_white);
        for (i = 0u; i < 10u; ++i) {
            hw_write_pal4(HW_PAL_SCR1, i, tcg_rps_obj_pals[i], fade, to_white);
        }
        hw_write_pal4(HW_PAL_SCR1, 10u, tcg_mg_shared_bg_pals[0], fade, to_white);  /* GAME OVER */
        hw_write_pal4(HW_PAL_SCR1, 11u, k_mg_heart_icon_pal_k2ge, fade, to_white);  /* Red Heart HUD icon */
        hw_write_pal4(HW_PAL_SCR1, 12u, k_mg_ring_icon_pal_k2ge, fade, to_white);   /* Gold Ring HUD icon */
        hw_write_pal4(HW_PAL_SCR1, 13u, k_opt_dim_pal_k2ge, fade, to_white);       /* Pause dim item */
        hw_write_pal4(HW_PAL_SCR1, 14u, k_rps_hud_alert_pal, fade, to_white);
        hw_write_pal4(HW_PAL_SCR1, 15u, k_opt_menu_pal_k2ge, fade, to_white);
        hw_write_pal4(HW_PAL_SPR, TCG_SPR_PAL_HAND_A, tcg_hand_pal_a[0], fade, to_white);
        hw_write_pal4(HW_PAL_SPR, TCG_SPR_PAL_HAND_B, tcg_hand_pal_b[0], fade, to_white);
        hw_write_pal4(HW_PAL_SPR, TCG_SPR_PAL_CHAO_A, chao_pa, fade, to_white);
        hw_write_pal4(HW_PAL_SPR, TCG_SPR_PAL_CHAO_B, chao_pb, fade, to_white);
        for (i = 0u; i < 10u; ++i) {
            hw_write_pal4(HW_PAL_SPR, (u8)(4u + i), tcg_rps_obj_pals[i], fade, to_white);
        }
        /* Stationary top HUD sprite palettes (0: red heart/alert, 14: gold ring, 15: white on navy) */
        hw_write_pal4(HW_PAL_SPR, 0u,  k_mg_heart_icon_pal_k2ge, fade, to_white);
        hw_write_pal4(HW_PAL_SPR, 14u, k_mg_ring_icon_pal_k2ge, fade, to_white);
        hw_write_pal4(HW_PAL_SPR, 15u, k_opt_menu_pal_k2ge, fade, to_white);
        return;
    }

    /* Garden mode: 16 SCR2 + 14 UI SCR1 (with 5 unused slots for Shop fruits) + 2 OPTION + 16 SPR */
    HW_PAL_BG[0] = tcg_ngpc_k2ge_fade_color(TCG_GARDEN_BG_COLOR_K2GE, fade, to_white);
    for (i = 0u; i < 16u; ++i) {
        hw_write_pal4(HW_PAL_SCR2, i, tcg_garden_bg_pals[i], fade, to_white);
    }
    if (st->shop_scr2_pal5_swapped != 0u) {
        hw_write_pal4(HW_PAL_SCR2, 5u, tcg_ui_bg_pals[0], fade, to_white);
    }
    for (i = 0u; i < 14u; ++i) {
        hw_write_pal4(HW_PAL_SCR1, i, tcg_ui_bg_pals[i], fade, to_white);
    }
    for (i = 0u; i < 5u; ++i) {
        hw_write_pal4(HW_PAL_SCR1, k_shop_fruit_scr1_pal[i], tcg_fruits_pals[i], fade, to_white);
    }
    hw_write_pal4(HW_PAL_SCR1, TCG_SCR1_PAL_SHOP_HL, k_shop_price_hl_pal_k2ge, fade, to_white);
    hw_write_pal4(HW_PAL_SCR1, TCG_SCR1_PAL_OPT_DIM, k_opt_dim_pal_k2ge, fade, to_white);
    hw_write_pal4(HW_PAL_SCR1, TCG_SCR1_PAL_OPT_MENU, k_opt_menu_pal_k2ge, fade, to_white);
    {
        const TcgMinigameModule *mg0 = tcg_minigame_get(0u);
        const TcgMinigameModule *mg1 = tcg_minigame_get(1u);
        if (mg0 != 0 && mg0->icon_pal != 0) {
            hw_write_pal4(HW_PAL_SCR1, TCG_SCR1_PAL_NGPC_BLUE, mg0->icon_pal, fade, to_white);
        }
        if (mg1 != 0 && mg1->icon_pal != 0) {
            hw_write_pal4(HW_PAL_SCR1, TCG_SCR1_PAL_NGPC_SILVER, mg1->icon_pal, fade, to_white);
        }
    }

    hw_write_pal4(HW_PAL_SPR, TCG_SPR_PAL_HAND_A, tcg_hand_pal_a[0], fade, to_white);
    hw_write_pal4(HW_PAL_SPR, TCG_SPR_PAL_HAND_B, tcg_hand_pal_b[0], fade, to_white);
    hw_write_pal4(HW_PAL_SPR, TCG_SPR_PAL_CHAO_A, chao_pa, fade, to_white);
    hw_write_pal4(HW_PAL_SPR, TCG_SPR_PAL_CHAO_B, chao_pb, fade, to_white);
    if (st->egg_twotone != 0u) {
        hw_write_pal4(HW_PAL_SPR, TCG_SPR_PAL_EGG_A, tcg_egg_two_pal_a[egg_idx], fade, to_white);
        hw_write_pal4(HW_PAL_SPR, TCG_SPR_PAL_EGG_B, tcg_egg_two_pal_b[egg_idx], fade, to_white);
    } else {
        hw_write_pal4(HW_PAL_SPR, TCG_SPR_PAL_EGG_A, tcg_egg_norm_pal_a[egg_idx], fade, to_white);
        hw_write_pal4(HW_PAL_SPR, TCG_SPR_PAL_EGG_B, tcg_egg_norm_pal_b[egg_idx], fade, to_white);
    }
    for (i = 0u; i < 5u; ++i) {
        hw_write_pal4(HW_PAL_SPR, (u8)(TCG_SPR_PAL_FRUIT_BASE + i),
                      tcg_fruits_pals[i], fade, to_white);
    }
    for (i = 0u; i < 3u; ++i) {
        hw_write_pal4(HW_PAL_SPR, (u8)(TCG_SPR_PAL_MISC_BASE + i),
                      tcg_misc_obj_pals[i], fade, to_white);
    }
    {
        const TcgMinigameModule *mg0 = tcg_minigame_get(0u);
        const TcgMinigameModule *mg1 = tcg_minigame_get(1u);
        if (mg0 != 0 && mg0->icon_pal != 0) {
            hw_write_pal4(HW_PAL_SPR, TCG_SPR_PAL_NGPC_BLUE, mg0->icon_pal, fade, to_white);
        }
        if (mg1 != 0 && mg1->icon_pal != 0) {
            hw_write_pal4(HW_PAL_SPR, TCG_SPR_PAL_NGPC_SILVER, mg1->icon_pal, fade, to_white);
        }
    }
#else
    (void)st;
    (void)fade;
    (void)to_white;
#endif
}

#if TCG_K2GE_HW
static void paint_stats_card_base_scr1(u8 base_col, u8 base_row) {
    u8 row;
    u8 col;
    u16 ui_count = (TCG_UI_BG_TILE_COUNT > 136) ? 136u : (u16)TCG_UI_BG_TILE_COUNT;

    /* Map retail 9x20 sidebar rows 1..19 onto 19 visible NGPC rows 0..18 */
    for (row = 0u; row < 19u; ++row) {
        u16 src_row = (u16)((u16)(row + 1u) * 9u);
        u16 dst_row = (u16)(((u16)((base_row + row) & 31u)) << 5);
        for (col = 0u; col < 9u; ++col) {
            u16 raw = tcg_stats_sidebar_map_en[src_row + col];
            u16 gba_tile = (u16)(raw & 0x03FFu);
            u8 hf = (u8)((raw >> 10) & 1u);
            u8 vf = (u8)((raw >> 11) & 1u);
            u8 pal = (gba_tile < (u16)TCG_UI_BG_TILE_COUNT) ? tcg_ui_bg_tile_pal_idx[gba_tile] : 0u;
            u16 vtile;
            if (pal == 11u) {
                pal = 0u;
            } else if (pal == 12u) {
                pal = 2u;
            } else if (pal >= 14u) {
                pal = 0u;
            }
            vtile = (gba_tile < ui_count) ? (u16)(TCG_VRAM_UI_POOL_BASE + gba_tile) : TCG_VRAM_UI_POOL_BASE;
            HW_SCR1_MAP[dst_row + (u16)((base_col + col) & 31u)] = SCR_ENTRY(vtile, pal, hf, vf);
        }
    }
}

/* EU English Chao type glyph codes @ 0x02018A2E (8 types x 7 glyphs) */
static const u8 k_eu_en_type_glyphs[8][7] = {
    { 0x5Fu, 0x00u, 0x23u, 0x28u, 0x29u, 0x2Cu, 0x24u }, /* CHILD  */
    { 0x00u, 0x2Eu, 0x2Fu, 0x32u, 0x2Du, 0x21u, 0x2Cu }, /* NORMAL */
    { 0x5Fu, 0x5Fu, 0x00u, 0x33u, 0x37u, 0x29u, 0x2Du }, /* SWIM   */
    { 0x5Fu, 0x5Fu, 0x5Fu, 0x00u, 0x26u, 0x2Cu, 0x39u }, /* FLY    */
    { 0x5Fu, 0x5Fu, 0x5Fu, 0x00u, 0x32u, 0x35u, 0x2Eu }, /* RUN    */
    { 0x5Fu, 0x00u, 0x30u, 0x2Fu, 0x37u, 0x25u, 0x32u }, /* POWER  */
    { 0x5Fu, 0x00u, 0x23u, 0x28u, 0x21u, 0x2Fu, 0x33u }, /* CHAOS  */
    { 0x5Fu, 0x5Fu, 0x1Fu, 0x1Fu, 0x1Fu, 0x5Fu, 0x5Fu }  /* ???    */
};

/* Retail EU sidebar type derivation from save_sector[0x71] (see tcg_sidebar.c:309) */
static void upload_sidebar_type_glyphs(const TcgCoreState *core) {
    u8 i;
    u8 t_idx = 0u;
    if (core != 0 && core->save_sector[TCG_SAV_OFF_CHAO_STATE] != 0xFFu) {
        u8 ctype = core->save_sector[0x71u];
        if (ctype > 0x12u) {
            ctype = 0x13u;
        }
        if (ctype != 0u) {
            ctype = (u8)(ctype + 2u);
        }
        t_idx = (u8)(ctype / 3u);
        if (t_idx >= 8u) {
            t_idx = 7u;
        }
    }
    /* Slots 18..24: disjoint from digits 0..9, space 10, name 11..17, OPTION 25..55 */
    for (i = 0u; i < 7u; ++i) {
        u8 ch = k_eu_en_type_glyphs[t_idx][i];
        if (ch == 0x5Fu) {
            ch = 0x00u;
        }
        hw_upload_glyph_opaque((u16)(TCG_VRAM_GLYPH_BASE + 18u + (u16)i), (u16)ch);
    }
}

static void paint_stats_gauge_row(u8 base_col, u8 base_row, u8 row_off, u8 seg) {
    u8 c;
    u16 dst_row = (u16)(((u16)((base_row + row_off) & 31u)) << 5);
    u8 clamped = (seg > 10u) ? 10u : seg;
    u16 base_idx = (u16)((u16)clamped * 7u);
    for (c = 0u; c < 7u; ++c) {
        u16 raw = tcg_stat_gauge_map[base_idx + (u16)c];
        u16 gtile = (u16)(58u + (raw & 0x03FFu));
        u8 hf = (u8)((raw >> 10) & 1u);
        u8 vf = (u8)((raw >> 11) & 1u);
        u8 pal = (gtile < (u16)TCG_UI_BG_TILE_COUNT) ? tcg_ui_bg_tile_pal_idx[gtile] : 4u;
        if (pal >= 14u) {
            pal = 4u;
        }
        HW_SCR1_MAP[dst_row + (u16)((base_col + 1u + c) & 31u)] =
            SCR_ENTRY((u16)(TCG_VRAM_UI_POOL_BASE + gtile), pal, hf, vf);
    }
}

static void paint_stats_ring_icon(u8 base_col, u8 base_row, u8 frame) {
    u8 f = (u8)(frame % 6u);
    u16 base = (u16)((u16)f * 4u);
    u8 r;
    u8 c;
    for (r = 0u; r < 2u; ++r) {
        u16 dst_row = (u16)(((u16)((base_row + 17u + r) & 31u)) << 5);
        for (c = 0u; c < 2u; ++c) {
            u16 raw = tcg_ring_anim_map[base + (u16)(r * 2u + c)];
            u16 gtile = (u16)(74u + (raw & 0x03FFu));
            u8 hf = (u8)((raw >> 10) & 1u);
            u8 vf = (u8)((raw >> 11) & 1u);
            /* All 6 ring frames share the same 2bpp layout (1=outline, 2=gold, 3=cream).
             * SCR1 palette 12 is repurposed for TCG_SCR1_PAL_NGPC_BLUE, so always use
             * un-overwritten gold-ring palette 2 instead of tcg_ui_bg_tile_pal_idx[gtile]. */
            HW_SCR1_MAP[dst_row + (u16)((base_col + 1u + c) & 31u)] =
                SCR_ENTRY((u16)(TCG_VRAM_UI_POOL_BASE + gtile), 2u, hf, vf);
        }
    }
}

static void upload_sidebar_glyphs(const TcgCoreState *core) {
    u8 i;
    /* Slots 0..9: opaque digits '0'..'9' (EU charset 0x10..0x19) */
    for (i = 0u; i < 10u; ++i) {
        hw_upload_glyph_opaque((u16)(TCG_VRAM_GLYPH_BASE + (u16)i), (u16)(0x10u + (u16)i));
    }
    /* Slot 10: opaque space */
    hw_upload_glyph_opaque((u16)(TCG_VRAM_GLYPH_BASE + 10u), 0x00u);
    /* Slots 11..17: 7-char Chao name from save_sector */
    if (core != 0) {
        for (i = 0u; i < 7u; ++i) {
            u8 ch = core->save_sector[TCG_SAV_OFF_CHAO_NAME + i];
            if (ch == 0x5Fu) {
                ch = 0x00u;
            }
            hw_upload_glyph_opaque((u16)(TCG_VRAM_GLYPH_BASE + 11u + (u16)i), (u16)ch);
        }
    }
    upload_sidebar_type_glyphs(core);
}

static void paint_stats_stat_level(u8 base_col, u8 base_row, u8 row_off, u8 lv) {
    u8 tens;
    u8 ones;
    u16 dst_row = (u16)(((u16)((base_row + row_off) & 31u)) << 5);
    u8_to_dec2(lv, &tens, &ones);
    if (tens > 0u) {
        HW_SCR1_MAP[dst_row + (u16)((base_col + 6u) & 31u)] =
            SCR_ENTRY((u16)(TCG_VRAM_GLYPH_BASE + (u16)tens), 0u, 0u, 0u);
    } else {
        HW_SCR1_MAP[dst_row + (u16)((base_col + 6u) & 31u)] =
            SCR_ENTRY((u16)(TCG_VRAM_GLYPH_BASE + 10u), 0u, 0u, 0u);
    }
    HW_SCR1_MAP[dst_row + (u16)((base_col + 7u) & 31u)] =
        SCR_ENTRY((u16)(TCG_VRAM_GLYPH_BASE + (u16)ones), 0u, 0u, 0u);
}

static u32 s_last_sb_rings = 0xFFFFFFFFul;
static u8  s_last_sb_ring_f = 0xFFu;
static u8  s_stats_card_col = 0u;
static u8  s_stats_card_row = 0u;

static void draw_stats_card_overlay(
    TcgNgpcK2geState *st,
    const TcgCoreState *core,
    const TcgNgpcCamera *cam,
    u8 opt_open
) {
    u8 i;
    u8 digits[5];
    u8 rframe;
    u8 leading;
    u8 force = 0u;

    if (core == 0 || opt_open != 0u || st->screen_mode != TCG_CAM_MODE_GARDEN) {
        return;
    }
    if (st->stats_open == 0u) {
        if (st->stats_drawn != 0u) {
            hw_clear_scr(HW_SCR1_MAP);
            stamp_garden_mg_icons_scr1();
            st->stats_drawn = 0u;
            st->shop_drawn_cols = 0u;
            st->speech_drawn = 0u;
        }
        return;
    }

    if (st->stats_drawn == 0u) {
        s_stats_card_col = (u8)((((u16)cam->cam_x >> 3) + 5u) & 31u);
        s_stats_card_row = (u8)(((u16)cam->cam_y >> 3) & 31u);
        hw_clear_scr(HW_SCR1_MAP);
        stamp_garden_mg_icons_scr1();
        upload_sidebar_glyphs(core);
        paint_stats_card_base_scr1(s_stats_card_col, s_stats_card_row);
        s_last_sb_rings = 0xFFFFFFFFul;
        s_last_sb_ring_f = 0xFFu;
        st->stats_drawn = 1u;
        force = 1u;
    }

    rframe = (u8)((core->main.frame_counter >> 3) % 6ul);
    if (rframe != s_last_sb_ring_f || force != 0u) {
        s_last_sb_ring_f = rframe;
        paint_stats_ring_icon(s_stats_card_col, s_stats_card_row, rframe);
    }

    if (core->rings != s_last_sb_rings || force != 0u) {
        u16 r17 = (u16)(((u16)((s_stats_card_row + 17u) & 31u)) << 5);
        u16 r18 = (u16)(((u16)((s_stats_card_row + 18u) & 31u)) << 5);
        s_last_sb_rings = core->rings;
        u32_to_dec5(core->rings, digits);
        leading = 1u;
        for (i = 0u; i < 5u; ++i) {
            u16 gtile;
            u16 dc = (u16)((s_stats_card_col + 3u + i) & 31u);
            if (leading != 0u && i < 4u && digits[i] == 0u) {
                gtile = (u16)(TCG_VRAM_GLYPH_BASE + 10u);
            } else {
                leading = 0u;
                gtile = (u16)(TCG_VRAM_GLYPH_BASE + (u16)digits[i]);
            }
            HW_SCR1_MAP[r17 + dc] = SCR_ENTRY(gtile, 0u, 0u, 0u);
            HW_SCR1_MAP[r18 + dc] = SCR_ENTRY((u16)(TCG_VRAM_GLYPH_BASE + 10u), 0u, 0u, 0u);
        }
    }

    if (force == 0u) {
        return;
    }

    if (core->save_sector[TCG_SAV_OFF_CHAO_STATE] == 0xFFu) {
        u16 sp_ent = SCR_ENTRY((u16)(TCG_VRAM_GLYPH_BASE + 10u), 0u, 0u, 0u);
        u16 r0 = (u16)(((u16)((s_stats_card_row + 0u) & 31u)) << 5);
        u16 r1 = (u16)(((u16)((s_stats_card_row + 1u) & 31u)) << 5);
        for (i = 0u; i < 7u; ++i) {
            u16 dc = (u16)((s_stats_card_col + 1u + i) & 31u);
            HW_SCR1_MAP[r0 + dc] = sp_ent;
            HW_SCR1_MAP[r1 + dc] = sp_ent;
        }
        paint_stats_gauge_row(s_stats_card_col, s_stats_card_row, 4u, 0u);
        paint_stats_gauge_row(s_stats_card_col, s_stats_card_row, 6u, 0u);
        for (i = 0u; i < 5u; ++i) {
            paint_stats_stat_level(s_stats_card_col, s_stats_card_row, (u8)(7u + i * 2u), 0u);
            paint_stats_gauge_row(s_stats_card_col, s_stats_card_row, (u8)(8u + i * 2u), 0u);
        }
        return;
    }

    {
        u8 mood = core->save_sector[TCG_SAV_OFF_CHAO_MOOD];
        u8 belly = core->save_sector[TCG_SAV_OFF_CHAO_BELLY];
        u16 r0 = (u16)(((u16)((s_stats_card_row + 0u) & 31u)) << 5);
        u16 r1 = (u16)(((u16)((s_stats_card_row + 1u) & 31u)) << 5);
        for (i = 0u; i < 7u; ++i) {
            u16 dc = (u16)((s_stats_card_col + 1u + i) & 31u);
            HW_SCR1_MAP[r0 + dc] = SCR_ENTRY((u16)(TCG_VRAM_GLYPH_BASE + 11u + (u16)i), 0u, 0u, 0u);
            HW_SCR1_MAP[r1 + dc] = SCR_ENTRY((u16)(TCG_VRAM_GLYPH_BASE + 18u + (u16)i), 0u, 0u, 0u);
        }
        paint_stats_gauge_row(s_stats_card_col, s_stats_card_row, 4u, (u8)(((u16)mood + 10u) / 20u));
        paint_stats_gauge_row(s_stats_card_col, s_stats_card_row, 6u, (u8)(((u16)belly + 10u) / 20u));
        for (i = 0u; i < 5u; ++i) {
            u8 xp = core->save_sector[TCG_SAV_OFF_CHAO_EXP + i];
            paint_stats_stat_level(s_stats_card_col, s_stats_card_row, (u8)(7u + i * 2u),
                                   core->save_sector[TCG_SAV_OFF_CHAO_LEVELS + i]);
            paint_stats_gauge_row(s_stats_card_col, s_stats_card_row, (u8)(8u + i * 2u),
                                  (u8)(((u16)xp + 5u) / 10u));
        }
    }
}

static void stamp_garden_mg_icons_scr1(void) {
    u8 c;
    u16 r0 = (u16)(1u << 5);
    u16 r1 = (u16)(2u << 5);
    /* Cols 14..16 = world x 112..135 (RPS 0x7C-12); cols 18..20 = x 144..167 (Matching 0x9C-12) */
    for (c = 0u; c < 3u; ++c) {
        HW_SCR1_MAP[r0 + 14u + c] = SCR_ENTRY(
            (u16)(TCG_VRAM_NGPC_SILVER_BASE + (u16)c), TCG_SCR1_PAL_NGPC_SILVER, 0u, 0u
        );
        HW_SCR1_MAP[r1 + 14u + c] = SCR_ENTRY(
            (u16)(TCG_VRAM_NGPC_SILVER_BASE + 3u + (u16)c), TCG_SCR1_PAL_NGPC_SILVER, 0u, 0u
        );
        HW_SCR1_MAP[r0 + 18u + c] = SCR_ENTRY(
            (u16)(TCG_VRAM_NGPC_BLUE_BASE + (u16)c), TCG_SCR1_PAL_NGPC_BLUE, 0u, 0u
        );
        HW_SCR1_MAP[r1 + 18u + c] = SCR_ENTRY(
            (u16)(TCG_VRAM_NGPC_BLUE_BASE + 3u + (u16)c), TCG_SCR1_PAL_NGPC_BLUE, 0u, 0u
        );
    }
}

static void load_garden_tilemaps(const TcgCoreState *core) {
    u8 row;
    u8 col;
    u16 ui_count = (TCG_UI_BG_TILE_COUNT > 136) ? 136u : (u16)TCG_UI_BG_TILE_COUNT;

    hw_zero_empty_tile();
    hw_clear_scr(HW_SCR2_MAP);
    hw_clear_scr(HW_SCR1_MAP);
    stamp_garden_mg_icons_scr1();

    /* Neutral Garden 22x20 tilemap on SCR2; SCR1 stays 100% transparent in play! */
    for (row = 0u; row < 20u; ++row) {
        u16 src_row = (u16)((u16)row * 22u);
        u16 dst_row = (u16)((u16)row << 5);
        for (col = 0u; col < 22u; ++col) {
            HW_SCR2_MAP[dst_row + col] = tcg_garden_bg_map[src_row + col];
        }
    }

    hw_upload_tiles(TCG_VRAM_UI_POOL_BASE, tcg_ui_bg_tiles, ui_count);
    upload_sidebar_glyphs(core);
    s_last_sb_rings = 0xFFFFFFFFul;
    s_last_sb_ring_f = 0xFFu;
}

static void blit_rename_patch_scr2(const u16 *patch, u8 dst_col, u8 dst_row, u8 w, u8 h, u8 hl_mode) {
    u8 r;
    u8 c;
    for (r = 0u; r < h; ++r) {
        u16 row_off = (u16)((u16)(dst_row + r) << 5);
        for (c = 0u; c < w; ++c) {
            u16 raw = patch[(u16)r * (u16)w + (u16)c];
            u16 gtile = (u16)(raw & 0x03FFu);
            u8 hf = (u8)((raw >> 10) & 1u);
            u8 vf = (u8)((raw >> 11) & 1u);
            u8 pal;
            u16 vtile = (gtile < (u16)TCG_RENAME_UI_TILE_COUNT) ? gtile : 0u;
            pal = (gtile < (u16)TCG_RENAME_UI_TILE_COUNT) ? tcg_rename_ui_tile_pal_idx[gtile] : 0u;
            if (pal >= 12u) {
                pal = 0u;
            }
            if (hl_mode != 0u) {
                u8 s;
                for (s = 0u; s < 4u; ++s) {
                    if (s_ren_btn_pals[s] == pal) {
                        pal = (u8)(12u + s);
                        break;
                    }
                }
            }
            HW_SCR2_MAP[row_off + (u16)(dst_col + c)] = SCR_ENTRY(vtile, pal, hf, vf);
        }
    }
}

/* ---- Garden BG1 Speech Bubble Renderer (uses glyph slots 56..87 = 32 deduped glyphs) ---- */
static u8 s_speech_cache_glyphs[32];
static u8 s_speech_cache_cnt;

static u16 speech_alloc_glyph(u8 ch) {
    u8 i;
    if (ch == 0x5Fu || ch == 0x00u) {
        return (u16)(TCG_VRAM_GLYPH_BASE + 10u);
    }
    for (i = 0u; i < s_speech_cache_cnt; ++i) {
        if (s_speech_cache_glyphs[i] == ch) {
            return (u16)(TCG_VRAM_GLYPH_BASE + 56u + (u16)i);
        }
    }
    if (s_speech_cache_cnt < 32u) {
        u8 slot = s_speech_cache_cnt;
        u16 vt = (u16)(TCG_VRAM_GLYPH_BASE + 56u + (u16)slot);
        s_speech_cache_glyphs[slot] = ch;
        s_speech_cache_cnt = (u8)(slot + 1u);
        hw_upload_glyph_opaque(vt, (u16)ch);
        return vt;
    }
    return (u16)(TCG_VRAM_GLYPH_BASE + 10u);
}

static void draw_speech_bubble_overlay(
    TcgNgpcK2geState *st,
    const TcgCoreState *core,
    const TcgNgpcCamera *cam,
    u8 opt_open
) {
    u8 r;
    u8 c;
    (void)core;

    if (opt_open != 0u || st->stats_open != 0u || st->screen_mode != TCG_CAM_MODE_GARDEN) {
        return;
    }
    if (st->speech_active == 0u) {
        if (st->speech_drawn != 0u) {
            hw_clear_scr(HW_SCR1_MAP);
            stamp_garden_mg_icons_scr1();
            st->shop_drawn_cols = 0u;
            st->stats_drawn = 0u;
            st->speech_drawn = 0u;
        }
        return;
    }
    if (st->speech_drawn != 0u) {
        return;
    }
    if (st->speech_msg_idx >= (u8)TCG_GARDEN_MSG_COUNT) {
        st->speech_active = 0u;
        return;
    }

    /* Clear any prior wider speech bubble tiles before painting the new box */
    if (st->shop_drawn_cols == 0u) {
        hw_clear_scr(HW_SCR1_MAP);
    } else {
        u16 empty = SCR_ENTRY(TCG_VRAM_EMPTY_TILE, 0u, 0u, 0u);
        for (r = 0u; r < 7u; ++r) {
            u16 dst_row = (u16)((u16)r << 5);
            for (c = st->shop_drawn_cols; c < 32u; ++c) {
                HW_SCR1_MAP[dst_row + (u16)c] = empty;
            }
        }
    }
    stamp_garden_mg_icons_scr1();

    {
        /* speech_w/h are interior dimensions -> framed box is (w + 2) x (h + 2) */
        u8 bw = (u8)(st->speech_w + 2u);
        u8 bh = (u8)(st->speech_h + 2u);
        u8 base_col;
        u8 base_row;
        u16 blob_off;
        u8 row_idx;
        u8 col_idx;
        u8 step;
        u8 done;

        if (bw < 6u) bw = 6u;
        if (bw > 20u) bw = 20u;
        if (bh < 3u) bh = 3u;
        if (bh > 5u) bh = 5u;

        base_col = (u8)((((u16)cam->cam_x >> 3) + (u16)((20u - bw) >> 1)) & 31u);
        base_row = (u8)((((u16)cam->cam_y >> 3) + 1u) & 31u);
        s_speech_cache_cnt = 0u;

        /* Paint solid framed speech box on SCR1 (pal 0 parchment) */
        for (r = 0u; r < bh; ++r) {
            u16 dst_row = (u16)(((u16)((base_row + r) & 31u)) << 5);
            for (c = 0u; c < bw; ++c) {
                u8 is_edge = (r == 0u || r == (u8)(bh - 1u) || c == 0u || c == (u8)(bw - 1u)) ? 1u : 0u;
                u16 vt = (is_edge != 0u) ? TCG_VRAM_SOLID_BDR_TILE : (u16)(TCG_VRAM_GLYPH_BASE + 10u);
                HW_SCR1_MAP[dst_row + (u16)((base_col + c) & 31u)] = SCR_ENTRY(vt, 0u, 0u, 0u);
            }
        }

        /* Decode EU English message bytes with a flat NgpCraft-safe for loop (no while+continue!) */
        blob_off = tcg_garden_msg_en_offsets[st->speech_msg_idx];
        row_idx = 1u;
        col_idx = 1u;
        done = 0u;
        for (step = 0u; step < 120u; ++step) {
            if (done == 0u && blob_off < 4486u && row_idx < (u8)(bh - 1u)) {
                u8 b = tcg_garden_msg_en_blob[blob_off];
                blob_off = (u16)(blob_off + 1u);
                if (b == (u8)TCG_CHARSET_CTRL_END) {
                    done = 1u;
                } else if (b == (u8)TCG_CHARSET_CTRL_NEWLINE) {
                    row_idx = (u8)(row_idx + 1u);
                    col_idx = 1u;
                } else if (b != 0x5Fu && col_idx < (u8)(bw - 1u)) {
                    u16 dst_row = (u16)(((u16)((base_row + row_idx) & 31u)) << 5);
                    u16 vt = speech_alloc_glyph(b);
                    HW_SCR1_MAP[dst_row + (u16)((base_col + col_idx) & 31u)] = SCR_ENTRY(vt, 0u, 0u, 0u);
                    col_idx = (u8)(col_idx + 1u);
                }
            }
        }
        st->speech_drawn = 1u;
    }
}
#endif

#if TCG_K2GE_HW
/* EU charset glyph codes for Pond Egg Discard dialog: "DISCARD EGG?" (12), "NO" (2), "YES" (3) */
static const u8 k_egg_discard_glyphs[17] = {
    0x24u, 0x29u, 0x33u, 0x23u, 0x21u, 0x32u, 0x24u, 0x00u, 0x25u, 0x27u, 0x27u, 0x1Fu,
    0x2Eu, 0x2Fu,
    0x39u, 0x25u, 0x33u
};
#endif

static void draw_opt_menu_overlay(
    TcgNgpcK2geState *st,
    const TcgCoreState *core,
    const TcgNgpcCamera *cam,
    u8 open,
    u8 cursor
) {
#if TCG_K2GE_HW
    u8 row;
    u8 col;
    u8 base_col;
    u8 base_row;

    if (open == 0u) {
        if (st->opt_drawn != 0u) {
            hw_clear_scr(HW_SCR1_MAP);
            stamp_garden_mg_icons_scr1();
            st->opt_drawn = 0u;
            st->shop_drawn_cols = 0u;
            st->stats_drawn = 0u;
            st->speech_drawn = 0u;
        }
        return;
    }

    if (st->opt_drawn == open && st->opt_last_cursor == cursor) {
        return;
    }

    /* Anchor 16x8 Midnight-Navy dialog inside current visible 20x19 tile viewport */
    base_col = (u8)((((u16)cam->cam_x >> 3) + 2u) & 31u);
    base_row = (u8)((((u16)cam->cam_y >> 3) + 5u) & 31u);

    /* Upload space (25) and '>' cursor (26) */
    hw_upload_glyph_opaque((u16)(TCG_VRAM_GLYPH_BASE + 25u), 0x00u);
    hw_upload_glyph_opaque((u16)(TCG_VRAM_GLYPH_BASE + 26u), 0x1Eu);

    /* Paint 4-sided solid Midnight-Navy window (zero transparent pixels -> zero grass bleed!) */
    for (row = 0u; row < 8u; ++row) {
        u8 dr = (u8)((base_row + row) & 31u);
        u16 dst_row = (u16)((u16)dr << 5);
        for (col = 0u; col < 16u; ++col) {
            u8 dc = (u8)((base_col + col) & 31u);
            u8 is_edge = (row == 0u || row == 7u || col == 0u || col == 15u) ? 1u : 0u;
            u16 box_tile = (is_edge != 0u) ? TCG_VRAM_SOLID_BDR_TILE : TCG_VRAM_SOLID_FILL_TILE;
            HW_SCR1_MAP[dst_row + dc] = SCR_ENTRY(box_tile, TCG_SCR1_PAL_OPT_MENU, 0u, 0u);
        }
    }

    if (open == 2u) {
        /* Pond Egg Discard confirmation dialog: "DISCARD EGG? / > NO / YES" */
        u8 gi;
        u16 r_hdr = (u16)(((u16)((base_row + 2u) & 31u)) << 5);
        u16 r_no  = (u16)(((u16)((base_row + 4u) & 31u)) << 5);
        u16 r_yes = (u16)(((u16)((base_row + 5u) & 31u)) << 5);
        u16 cur_no  = (cursor == 0u) ? (u16)(TCG_VRAM_GLYPH_BASE + 26u) : (u16)(TCG_VRAM_GLYPH_BASE + 25u);
        u16 cur_yes = (cursor != 0u) ? (u16)(TCG_VRAM_GLYPH_BASE + 26u) : (u16)(TCG_VRAM_GLYPH_BASE + 25u);
        for (gi = 0u; gi < 17u; ++gi) {
            hw_upload_glyph_opaque(
                (u16)(TCG_VRAM_GLYPH_BASE + 27u + (u16)gi),
                (u16)k_egg_discard_glyphs[gi]
            );
        }
        for (gi = 0u; gi < 12u; ++gi) {
            HW_SCR1_MAP[r_hdr + (u16)((base_col + 2u + gi) & 31u)] =
                SCR_ENTRY((u16)(TCG_VRAM_GLYPH_BASE + 27u + (u16)gi), TCG_SCR1_PAL_OPT_MENU, 0u, 0u);
        }
        HW_SCR1_MAP[r_no + (u16)((base_col + 3u) & 31u)]  = SCR_ENTRY(cur_no, TCG_SCR1_PAL_OPT_MENU, 0u, 0u);
        HW_SCR1_MAP[r_no + (u16)((base_col + 5u) & 31u)]  = SCR_ENTRY((u16)(TCG_VRAM_GLYPH_BASE + 39u), TCG_SCR1_PAL_OPT_MENU, 0u, 0u);
        HW_SCR1_MAP[r_no + (u16)((base_col + 6u) & 31u)]  = SCR_ENTRY((u16)(TCG_VRAM_GLYPH_BASE + 40u), TCG_SCR1_PAL_OPT_MENU, 0u, 0u);
        HW_SCR1_MAP[r_yes + (u16)((base_col + 3u) & 31u)] = SCR_ENTRY(cur_yes, TCG_SCR1_PAL_OPT_MENU, 0u, 0u);
        HW_SCR1_MAP[r_yes + (u16)((base_col + 5u) & 31u)] = SCR_ENTRY((u16)(TCG_VRAM_GLYPH_BASE + 41u), TCG_SCR1_PAL_OPT_MENU, 0u, 0u);
        HW_SCR1_MAP[r_yes + (u16)((base_col + 6u) & 31u)] = SCR_ENTRY((u16)(TCG_VRAM_GLYPH_BASE + 42u), TCG_SCR1_PAL_OPT_MENU, 0u, 0u);
        HW_SCR1_MAP[r_yes + (u16)((base_col + 7u) & 31u)] = SCR_ENTRY((u16)(TCG_VRAM_GLYPH_BASE + 43u), TCG_SCR1_PAL_OPT_MENU, 0u, 0u);
        st->opt_drawn = 2u;
        st->opt_last_cursor = cursor;
        return;
    }

    /* Upload opaque EU glyph tiles into slots 27..55 (disjoint from Sidebar 0..24 and Speech 56..87) */
    {
        u8 gi;
        for (gi = 0u; gi < 29u; ++gi) {
            hw_upload_glyph_opaque(
                (u16)(TCG_VRAM_GLYPH_BASE + 27u + (u16)gi),
                (u16)tcg_ngpc_opt_glyph_blob[gi]
            );
        }
    }

    /* Paint 4 OPTION items; dim RENAME when no Chao is hatched */
    {
        u8 item;
        u8 no_chao = (core != 0 && core->garden.chao_present == (s8)-1) ? 1u : 0u;
        for (item = 0u; item < (u8)TCG_NGPC_OPT_ITEM_COUNT; ++item) {
            u8 dr = (u8)((base_row + 2u + item) & 31u);
            u16 dst_row = (u16)((u16)dr << 5);
            u16 off = tcg_ngpc_opt_offsets[item];
            u8 len = tcg_ngpc_opt_lengths[item];
            u8 c_col = (u8)((base_col + 1u) & 31u);
            u8 item_pal = (item == (u8)TCG_OPT_IDX_RENAME && no_chao != 0u)
                              ? TCG_SCR1_PAL_OPT_DIM
                              : TCG_SCR1_PAL_OPT_MENU;
            u16 sel_tile = (item == cursor)
                               ? (u16)(TCG_VRAM_GLYPH_BASE + 26u)
                               : (u16)(TCG_VRAM_GLYPH_BASE + 25u);
            u8 k;

            HW_SCR1_MAP[dst_row + c_col] = SCR_ENTRY(sel_tile, TCG_SCR1_PAL_OPT_MENU, 0u, 0u);
            for (k = 0u; k < len; ++k) {
                u8 dc = (u8)((base_col + 3u + k) & 31u);
                u16 gtile = (u16)(TCG_VRAM_GLYPH_BASE + 27u + off + (u16)k);
                HW_SCR1_MAP[dst_row + dc] = SCR_ENTRY(gtile, item_pal, 0u, 0u);
            }
        }
    }

    st->opt_drawn = 1u;
    st->opt_last_cursor = cursor;
#else
    (void)st;
    (void)core;
    (void)cam;
    (void)open;
    (void)cursor;
#endif
}

#define K2GE_SX(cam, wx) ((s16)((wx) - (cam)->cam_x))
#define K2GE_SY(cam, wy) ((s16)((wy) - (cam)->cam_y))

/*
 * Emit a 2-sprite-layer 16x16 metasprite (Layer B front, Layer A back per Q5).
 * Lower K2GE OAM index draws in front, so Layer B is emitted before Layer A.
 */
static u8 emit_2layer_16x16(
    u8 oam_idx,
    u16 base_a,
    u8 pal_a,
    u16 base_b,
    u8 pal_b,
    s16 sx,
    s16 sy,
    u8 prio_flags
) {
#if TCG_K2GE_HW
    if ((u8)(oam_idx + 8u) > (u8)SPR_MAX) {
        return oam_idx;
    }
    if (sx <= -16 || sx >= 160 || sy <= -16 || sy >= 152) {
        return oam_idx;
    }
    if (sx >= 0 && sx <= 144 && sy >= 0 && sy <= 136 &&
        (s_shop_clip_x == 0u || (prio_flags & 0x18u) != SPR_MID || sx >= (s16)s_shop_clip_x)) {
        u8 *sp = OAM_SH_DATA + ((u16)oam_idx << 2);
        u8 *pp = s_oam_sh_pal + oam_idx;
        u8 x0 = (u8)sx;
        u8 x1 = (u8)(sx + 8);
        u8 y0 = (u8)sy;
        u8 y1 = (u8)(sy + 8);
        HW_PUT_SPR(sp, pp, (u16)(base_b + 0u), pal_b, prio_flags, x0, y0);
        HW_PUT_SPR(sp, pp, (u16)(base_b + 1u), pal_b, prio_flags, x1, y0);
        HW_PUT_SPR(sp, pp, (u16)(base_b + 2u), pal_b, prio_flags, x0, y1);
        HW_PUT_SPR(sp, pp, (u16)(base_b + 3u), pal_b, prio_flags, x1, y1);
        HW_PUT_SPR(sp, pp, (u16)(base_a + 0u), pal_a, prio_flags, x0, y0);
        HW_PUT_SPR(sp, pp, (u16)(base_a + 1u), pal_a, prio_flags, x1, y0);
        HW_PUT_SPR(sp, pp, (u16)(base_a + 2u), pal_a, prio_flags, x0, y1);
        HW_PUT_SPR(sp, pp, (u16)(base_a + 3u), pal_a, prio_flags, x1, y1);
        return (u8)(oam_idx + 8u);
    }
    oam_idx = hw_emit_spr(oam_idx, (u16)(base_b + 0u), pal_b, prio_flags, sx, sy);
    oam_idx = hw_emit_spr(oam_idx, (u16)(base_b + 1u), pal_b, prio_flags, (s16)(sx + 8), sy);
    oam_idx = hw_emit_spr(oam_idx, (u16)(base_b + 2u), pal_b, prio_flags, sx, (s16)(sy + 8));
    oam_idx = hw_emit_spr(oam_idx, (u16)(base_b + 3u), pal_b, prio_flags, (s16)(sx + 8), (s16)(sy + 8));

    oam_idx = hw_emit_spr(oam_idx, (u16)(base_a + 0u), pal_a, prio_flags, sx, sy);
    oam_idx = hw_emit_spr(oam_idx, (u16)(base_a + 1u), pal_a, prio_flags, (s16)(sx + 8), sy);
    oam_idx = hw_emit_spr(oam_idx, (u16)(base_a + 2u), pal_a, prio_flags, sx, (s16)(sy + 8));
    oam_idx = hw_emit_spr(oam_idx, (u16)(base_a + 3u), pal_a, prio_flags, (s16)(sx + 8), (s16)(sy + 8));
    return oam_idx;
#else
    (void)base_a; (void)pal_a; (void)base_b; (void)pal_b; (void)prio_flags;
    if (sx > -16 && sx < 160 && sy > -16 && sy < 152 && (u16)oam_idx + 8u <= (u16)SPR_MAX) {
        return (u8)(oam_idx + 8u);
    }
    return oam_idx;
#endif
}

static u8 emit_1layer_16x16_palmap_flip(
    u8 oam_idx,
    u16 vram_base,
    u16 src_off,
    const u8 *pal_tbl,
    u8 pal_base,
    s16 sx,
    s16 sy,
    u8 prio_flags,
    u8 hflip
) {
#if TCG_K2GE_HW
    u8 k;
    u8 fl;
    static const s8 k_dx[4] = { 0, 8, 0, 8 };
    static const s8 k_dx_f[4] = { 8, 0, 8, 0 };
    static const s8 k_dy[4] = { 0, 0, 8, 8 };
    if ((u8)(oam_idx + 4u) > (u8)SPR_MAX) {
        return oam_idx;
    }
    if (sx <= -16 || sx >= 160 || sy <= -16 || sy >= 152) {
        return oam_idx;
    }
    fl = (hflip != 0u) ? (u8)(prio_flags | SPR_HFLIP) : prio_flags;
    if (sx >= 0 && sx <= 144 && sy >= 0 && sy <= 136 &&
        (s_shop_clip_x == 0u || (fl & 0x18u) != SPR_MID || sx >= (s16)s_shop_clip_x)) {
        u8 *sp = OAM_SH_DATA + ((u16)oam_idx << 2);
        u8 *pp = s_oam_sh_pal + oam_idx;
        u16 vt = (u16)(vram_base + src_off);
        const u8 *pt = pal_tbl + src_off;
        u8 x0 = (u8)sx;
        u8 x1 = (u8)(sx + 8);
        u8 y0 = (u8)sy;
        u8 y1 = (u8)(sy + 8);
        if (hflip == 0u) {
            HW_PUT_SPR(sp, pp, (u16)(vt + 0u), (u8)(pal_base + pt[0]), fl, x0, y0);
            HW_PUT_SPR(sp, pp, (u16)(vt + 1u), (u8)(pal_base + pt[1]), fl, x1, y0);
            HW_PUT_SPR(sp, pp, (u16)(vt + 2u), (u8)(pal_base + pt[2]), fl, x0, y1);
            HW_PUT_SPR(sp, pp, (u16)(vt + 3u), (u8)(pal_base + pt[3]), fl, x1, y1);
        } else {
            HW_PUT_SPR(sp, pp, (u16)(vt + 1u), (u8)(pal_base + pt[1]), fl, x0, y0);
            HW_PUT_SPR(sp, pp, (u16)(vt + 0u), (u8)(pal_base + pt[0]), fl, x1, y0);
            HW_PUT_SPR(sp, pp, (u16)(vt + 3u), (u8)(pal_base + pt[3]), fl, x0, y1);
            HW_PUT_SPR(sp, pp, (u16)(vt + 2u), (u8)(pal_base + pt[2]), fl, x1, y1);
        }
        return (u8)(oam_idx + 4u);
    }
    for (k = 0u; k < 4u; ++k) {
        u8 p = (u8)(pal_base + pal_tbl[src_off + (u16)k]);
        s8 dx = (hflip != 0u) ? k_dx_f[k] : k_dx[k];
        oam_idx = hw_emit_spr(
            oam_idx,
            (u16)(vram_base + src_off + (u16)k),
            p,
            fl,
            (s16)(sx + (s16)dx),
            (s16)(sy + (s16)k_dy[k])
        );
    }
    return oam_idx;
#else
    (void)vram_base; (void)src_off; (void)pal_tbl; (void)pal_base; (void)prio_flags; (void)hflip;
    if (sx > -16 && sx < 160 && sy > -16 && sy < 152 && (u16)oam_idx + 4u <= (u16)SPR_MAX) {
        return (u8)(oam_idx + 4u);
    }
    return oam_idx;
#endif
}

static u8 emit_1layer_16x16_palmap(
    u8 oam_idx,
    u16 vram_base,
    u16 src_off,
    const u8 *pal_tbl,
    u8 pal_base,
    s16 sx,
    s16 sy,
    u8 prio_flags
) {
    return emit_1layer_16x16_palmap_flip(
        oam_idx, vram_base, src_off, pal_tbl, pal_base, sx, sy, prio_flags, 0u
    );
}

#if TCG_K2GE_HW
static void paint_shop_price_u32(u8 row, u32 price, u8 start_col) {
    u8 digits[5];
    u8 i;
    u8 first = 4u;
    u16 dst_row = (u16)((u16)row << 5);
    u32_to_dec5(price, digits);
    for (i = 0u; i < 4u; ++i) {
        if (digits[i] != 0u) {
            first = i;
            break;
        }
    }
    if (first == 0u && start_col > 2u) {
        start_col = 2u;
    }
    for (i = first; i < 5u; ++i) {
        u8 c = (u8)(start_col + (i - first));
        if (c < 7u) {
            HW_SCR1_MAP[dst_row + (u16)c] =
                SCR_ENTRY((u16)(TCG_VRAM_GLYPH_BASE + (u16)digits[i]), 0u, 0u, 0u);
        }
    }
}

static void paint_shop_rings_row0(u32 rings) {
    u8 digits[5];
    u8 i;
    u8 leading = 1u;
    /* Dedicated 8x8 Gold Ring icon (HW_PAL_SCR1[2]: black outline, gold ring, cream bg) */
    HW_SCR1_MAP[0u] = SCR_ENTRY((u16)(TCG_VRAM_GLYPH_BASE + 10u), 0u, 0u, 0u);
    HW_SCR1_MAP[1u] = SCR_ENTRY(TCG_VRAM_SHOP_RING_TILE, 2u, 0u, 0u);
    u32_to_dec5(rings, digits);
    for (i = 0u; i < 5u; ++i) {
        u16 gtile;
        if (leading != 0u && i < 4u && digits[i] == 0u) {
            gtile = (u16)(TCG_VRAM_GLYPH_BASE + 10u);
        } else {
            leading = 0u;
            gtile = (u16)(TCG_VRAM_GLYPH_BASE + (u16)digits[i]);
        }
        HW_SCR1_MAP[2u + (u16)i] = SCR_ENTRY(gtile, 0u, 0u, 0u);
    }
}

static void restore_garden_scr2_shop_cols(TcgNgpcK2geState *st) {
    u8 row;
    u8 col;
    if (st->shop_scr2_pal5_swapped == 0u) {
        return;
    }
    for (row = 0u; row < 20u; ++row) {
        u16 src_row = (u16)((u16)row * 22u);
        u16 dst_row = (u16)((u16)row << 5);
        for (col = 0u; col < 8u; ++col) {
            HW_SCR2_MAP[dst_row + (u16)col] = tcg_garden_bg_map[src_row + (u16)col];
        }
    }
    st->shop_scr2_pal5_swapped = 0u;
    hw_write_pal4(HW_PAL_SCR2, 5u, tcg_garden_bg_pals[5],
                  (st->last_fade_level == 0xFFu) ? 0u : st->last_fade_level,
                  st->last_fade_white);
}

static u8  s_hand_merged_mode = 0xFFu;
static void hw_upload_hand_tiles_merged_to(u16 vram_base, u8 hframe);
static u8  s_last_shop_egg_vis = 0xFFu;
static u8  s_last_shop_toy_mask = 0xFFu;
static u8  s_last_shop_chao_none = 0xFFu;
static u8  s_last_shop_tv_ready = 0xFFu;
static u32 s_last_shop_rings = 0xFFFFFFFFul;
static u8  s_shop_hl_row = 0xFFu;
static u8  s_shop_hl_on = 0u;

static void shop_set_price_row_pal(u8 row, u8 pal) {
    u16 dst_row = (u16)((u16)row << 5);
    u8 c;
    for (c = 2u; c <= 6u; ++c) {
        u16 ent = HW_SCR1_MAP[dst_row + (u16)c];
        if ((ent & 0x01FFu) >= (u16)TCG_VRAM_GLYPH_BASE) {
            HW_SCR1_MAP[dst_row + (u16)c] = (u16)((ent & 0xE1FFu) | ((u16)pal << 9));
        }
    }
}

static void shop_update_hover_blink(const TcgCoreState *core, u8 egg_vis, u8 show_toy) {
    u8 want_row = 0xFFu;
    u8 want_on = 0u;
    if (core->garden.cursor_lock == 0u && (core->main.state_flags & 0x80u) == 0u) {
        u8 prio;
        u8 found = 0u;
        for (prio = 0u; prio < TCG_DRAW_PRIO_COUNT && found == 0u; ++prio) {
            u8 node = core->draw_nodes[prio].next;
            while (node != 0u) {
                const TcgTask *ht = &core->tasks[core->draw_nodes[node].task_idx];
                node = core->draw_nodes[node].next;
                if (ht->base_tile >= 0x00ACu && ht->base_tile < 0x00BCu) {
                    found = 1u;
                    if (ht->x_int < 0x34 && ht->flags == 0u) {
                        s16 hy = (s16)(ht->y_int + 8);
                        u8 i;
                        for (i = 0u; i < 7u; ++i) {
                            s16 ty = (s16)(0x1A + (s16)((u16)i * 0x10u));
                            if (hy <= ty && (s16)(ty - 0x10) < hy) {
                                want_row = (u8)(1u + i * 2u);
                                break;
                            }
                        }
                        if (want_row == 0xFFu && egg_vis != 0u && hy <= 0x8A && (0x8A - 0x10) < hy) {
                            want_row = 16u;
                        } else if (want_row == 0xFFu && show_toy != 0u && hy <= 0x9A && (0x9A - 0x10) < hy) {
                            want_row = 18u;
                        }
                    }
                    break;
                }
            }
        }
    }
    if (want_row != 0xFFu && (core->main.frame_counter & 0x08ul) == 0ul) {
        want_on = 1u;
    }
    if (want_row != s_shop_hl_row || want_on != s_shop_hl_on) {
        if (s_shop_hl_row != 0xFFu && s_shop_hl_on != 0u) {
            shop_set_price_row_pal(s_shop_hl_row, 0u);
        }
        if (want_row != 0xFFu && want_on != 0u) {
            shop_set_price_row_pal(want_row, TCG_SCR1_PAL_SHOP_HL);
        }
        s_shop_hl_row = want_row;
        s_shop_hl_on = want_on;
    }
}
#endif

static void draw_shop_panel_overlay(
    TcgNgpcK2geState *st,
    const TcgCoreState *core,
    u8 opt_open
) {
#if TCG_K2GE_HW
    u8 want_cols;
    u8 row;
    u8 col;
    u8 egg_vis;
    u8 toy_mask;
    u8 chao_none;
    u8 tv_ready;
    u8 show_toy;

    if (core == 0 || st->screen_mode != TCG_CAM_MODE_GARDEN) {
        return;
    }
    if (opt_open != 0u || st->stats_open != 0u) {
        restore_garden_scr2_shop_cols(st);
        return;
    }
    want_cols = (core->garden.shop_boundary_x > 11)
                    ? (u8)(((u16)core->garden.shop_boundary_x + 7u) >> 3)
                    : 0u;
    if (want_cols > 8u) {
        want_cols = 8u;
    }
    egg_vis = ((s8)core->save_sector[TCG_SAV_OFF_EGG_STATE] == (s8)-1) ? 1u : 0u;
    chao_none = ((s8)core->save_sector[TCG_SAV_OFF_CHAO_STATE] == (s8)-1) ? 1u : 0u;
    tv_ready = (tcg_rd_u32_le(&core->save_sector[TCG_SAV_OFF_SHOP_TIMER]) == 0ul) ? 1u : 0u;
    toy_mask = (u8)((core->save_sector[TCG_SAV_OFF_TOYS + 1u] != 0u ? 1u : 0u) |
                    (core->save_sector[TCG_SAV_OFF_TOYS + 3u] != 0u ? 2u : 0u) |
                    (core->save_sector[TCG_SAV_OFF_TOYS + 5u] != 0u ? 4u : 0u));
    show_toy = ((toy_mask & 7u) != 7u && !((toy_mask & 3u) == 3u && tv_ready == 0u)) ? 1u : 0u;

    if (want_cols == st->shop_drawn_cols) {
        if (want_cols < 7u) {
            return;
        }
        if (core->rings != s_last_shop_rings) {
            s_last_shop_rings = core->rings;
            paint_shop_rings_row0(core->rings);
        }
        if (egg_vis == s_last_shop_egg_vis &&
            toy_mask == s_last_shop_toy_mask &&
            chao_none == s_last_shop_chao_none &&
            tv_ready == s_last_shop_tv_ready) {
            shop_update_hover_blink(core, egg_vis, show_toy);
            return;
        }
    }

    /* When closing/retracting below 7 cols, restore SCR2 cols 0..7 and pal 5 first */
    if (want_cols < 7u && st->shop_scr2_pal5_swapped != 0u) {
        restore_garden_scr2_shop_cols(st);
    }
    if (want_cols < 7u) {
        s_shop_hl_row = 0xFFu;
        s_shop_hl_on = 0u;
    }

    /* Clear retracted columns back to transparent SCR1 empty tile */
    if (want_cols < st->shop_drawn_cols) {
        u16 empty = SCR_ENTRY(TCG_VRAM_EMPTY_TILE, 0u, 0u, 0u);
        for (row = 0u; row < 20u; ++row) {
            u16 dst_row = (u16)((u16)row << 5);
            for (col = want_cols; col < st->shop_drawn_cols; ++col) {
                HW_SCR1_MAP[dst_row + (u16)col] = empty;
            }
        }
    }

    if (want_cols >= 7u) {
        u8 i;
        u16 empty = SCR_ENTRY(TCG_VRAM_EMPTY_TILE, 0u, 0u, 0u);
        /* Repurpose SCR2 pal 5 (unused outside cols 0..6) for cream Shop backing */
        if (st->shop_scr2_pal5_swapped == 0u) {
            st->shop_scr2_pal5_swapped = 1u;
            hw_write_pal4(HW_PAL_SCR2, 5u, tcg_ui_bg_pals[0],
                          (st->last_fade_level == 0xFFu) ? 0u : st->last_fade_level,
                          st->last_fade_white);
        }
        for (row = 0u; row < 20u; ++row) {
            u16 dst_row = (u16)((u16)row << 5);
            for (col = 0u; col < want_cols; ++col) {
                u16 bg_t = (col == (u8)(want_cols - 1u))
                               ? (u16)(TCG_VRAM_UI_POOL_BASE + 0u)
                               : (u16)(TCG_VRAM_UI_POOL_BASE + 1u);
                u8 hf = (col == (u8)(want_cols - 1u)) ? 1u : 0u;
                HW_SCR2_MAP[dst_row + (u16)col] = SCR_ENTRY(bg_t, 5u, hf, 0u);
                if (col < 2u) {
                    /* Cols 0..1 stay empty on SCR1 so Shop fruit icons sit over SCR2 cream */
                    HW_SCR1_MAP[dst_row + (u16)col] = empty;
                } else {
                    /* Cols 2..want_cols-1 are opaque SCR1 cream/border to clip SPR_MID Chao */
                    HW_SCR1_MAP[dst_row + (u16)col] = SCR_ENTRY(bg_t, 0u, hf, 0u);
                }
            }
        }
        /* Row 0: Player's live Ring balance */
        s_last_shop_rings = core->rings;
        paint_shop_rings_row0(core->rings);

        /* Rows 1..14: 7 Shop Fruit 16x16 icons on SCR1 (0 OAM!) + aligned prices */
        for (i = 0u; i < 7u; ++i) {
            u8 fy = (u8)(1u + i * 2u);
            u16 fbase = (u16)((u16)i * 4u);
            u16 r0 = (u16)((u16)fy << 5);
            u16 r1 = (u16)((u16)(fy + 1u) << 5);
            HW_SCR1_MAP[r0 + 0u] = SCR_ENTRY((u16)(TCG_VRAM_FRUITS_BASE + fbase + 0u),
                                             k_shop_fruit_scr1_pal[tcg_fruits_tile_pal_idx[fbase + 0u]], 0u, 0u);
            HW_SCR1_MAP[r0 + 1u] = SCR_ENTRY((u16)(TCG_VRAM_FRUITS_BASE + fbase + 1u),
                                             k_shop_fruit_scr1_pal[tcg_fruits_tile_pal_idx[fbase + 1u]], 0u, 0u);
            HW_SCR1_MAP[r1 + 0u] = SCR_ENTRY((u16)(TCG_VRAM_FRUITS_BASE + fbase + 2u),
                                             k_shop_fruit_scr1_pal[tcg_fruits_tile_pal_idx[fbase + 2u]], 0u, 0u);
            HW_SCR1_MAP[r1 + 1u] = SCR_ENTRY((u16)(TCG_VRAM_FRUITS_BASE + fbase + 3u),
                                             k_shop_fruit_scr1_pal[tcg_fruits_tile_pal_idx[fbase + 3u]], 0u, 0u);
            paint_shop_price_u32(fy, tcg_eu_fruit_prices[i], 3u);
        }
        if (egg_vis != 0u) {
            u8 e_idx = 0u;
            if (chao_none == 0u) {
                s8 eid = core->garden.shop_rare_item;
                if (eid >= 0 && eid < 12) {
                    e_idx = (u8)eid;
                } else if (core->pal_req.egg_idx < 12u) {
                    /* Minigame resume resets shop_rare_item to -1 while an already-open
                     * ShopEggTickTask keeps its live egg_id in pal_req.egg_idx. */
                    e_idx = core->pal_req.egg_idx;
                }
            }
            paint_shop_price_u32(16u, tcg_eu_egg_prices[e_idx], 3u);
        }
        if ((toy_mask & 7u) != 7u) {
            u8 t_idx = 0u;
            u8 show_toy = 1u;
            if ((toy_mask & 1u) != 0u) {
                if ((toy_mask & 2u) == 0u) {
                    t_idx = 1u;
                } else if (tv_ready != 0u) {
                    t_idx = 2u;
                } else {
                    show_toy = 0u;
                }
            }
            if (show_toy != 0u) {
                paint_shop_price_u32(18u, tcg_eu_toy_prices[t_idx], 3u);
            }
        }
        s_last_shop_egg_vis = egg_vis;
        s_last_shop_toy_mask = toy_mask;
        s_last_shop_chao_none = chao_none;
        s_last_shop_tv_ready = tv_ready;
        s_shop_hl_row = 0xFFu;
        s_shop_hl_on = 0u;
        shop_update_hover_blink(core, egg_vis, show_toy);
    } else if (want_cols > 0u) {
        /* Sliding in/out (< 7 cols): plain parchment on SCR1 */
        for (row = 0u; row < 20u; ++row) {
            u16 dst_row = (u16)((u16)row << 5);
            for (col = 0u; col < want_cols; ++col) {
                u16 tile = (col == (u8)(want_cols - 1u))
                               ? (u16)(TCG_VRAM_UI_POOL_BASE + 0u)
                               : (u16)(TCG_VRAM_UI_POOL_BASE + 1u);
                u8 hf = (col == (u8)(want_cols - 1u)) ? 1u : 0u;
                HW_SCR1_MAP[dst_row + (u16)col] = SCR_ENTRY(tile, 0u, hf, 0u);
            }
        }
    }
    st->shop_drawn_cols = want_cols;
#else
    (void)st;
    (void)core;
    (void)opt_open;
#endif
}

/* GBA 1D 24x24 Chao tile order: 16x16 (0,1/2,3) + 8x16 (4/5) + 16x8 (6,7) + 8x8 (8) */
#if TCG_K2GE_HW
static const u8 k_chao_24x24_order[9] = { 0u, 1u, 4u, 2u, 3u, 5u, 6u, 7u, 8u };
#endif

static u8 emit_2layer_24x24(
    u8 oam_idx,
    u16 base_a,
    u8 pal_a,
    u16 base_b,
    u8 pal_b,
    s16 sx,
    s16 sy,
    u8 prio_flags,
    u8 hflip
) {
#if TCG_K2GE_HW
    u8 fl = (hflip != 0u) ? (u8)(prio_flags | SPR_HFLIP) : prio_flags;
    u8 r;
    if (sx <= -24 || sx >= 160 || sy <= -24 || sy >= 152) {
        return oam_idx;
    }
    if (sx >= 0 && sx <= 136 && sy >= 0 && sy <= 128 && (u8)(oam_idx + 18u) <= (u8)SPR_MAX &&
        (s_shop_clip_x == 0u || (fl & 0x18u) != SPR_MID || sx >= (s16)s_shop_clip_x)) {
        u8 *sp = OAM_SH_DATA + ((u16)oam_idx << 2);
        u8 *pp = s_oam_sh_pal + oam_idx;
        u8 x0 = (u8)sx;
        u8 x1 = (u8)(sx + 8);
        u8 x2 = (u8)(sx + 16);
        for (r = 0u; r < 3u; ++r) {
            u8 py = (u8)(sy + (s16)((u16)r * 8u));
            u8 i0 = k_chao_24x24_order[(u8)(r * 3u + 0u)];
            u8 i1 = k_chao_24x24_order[(u8)(r * 3u + 1u)];
            u8 i2 = k_chao_24x24_order[(u8)(r * 3u + 2u)];
            if (hflip == 0u) {
                HW_PUT_SPR(sp, pp, (u16)(base_b + (u16)i0), pal_b, fl, x0, py);
                HW_PUT_SPR(sp, pp, (u16)(base_b + (u16)i1), pal_b, fl, x1, py);
                HW_PUT_SPR(sp, pp, (u16)(base_b + (u16)i2), pal_b, fl, x2, py);
            } else {
                HW_PUT_SPR(sp, pp, (u16)(base_b + (u16)i2), pal_b, fl, x0, py);
                HW_PUT_SPR(sp, pp, (u16)(base_b + (u16)i1), pal_b, fl, x1, py);
                HW_PUT_SPR(sp, pp, (u16)(base_b + (u16)i0), pal_b, fl, x2, py);
            }
        }
        for (r = 0u; r < 3u; ++r) {
            u8 py = (u8)(sy + (s16)((u16)r * 8u));
            u8 i0 = k_chao_24x24_order[(u8)(r * 3u + 0u)];
            u8 i1 = k_chao_24x24_order[(u8)(r * 3u + 1u)];
            u8 i2 = k_chao_24x24_order[(u8)(r * 3u + 2u)];
            if (hflip == 0u) {
                HW_PUT_SPR(sp, pp, (u16)(base_a + (u16)i0), pal_a, fl, x0, py);
                HW_PUT_SPR(sp, pp, (u16)(base_a + (u16)i1), pal_a, fl, x1, py);
                HW_PUT_SPR(sp, pp, (u16)(base_a + (u16)i2), pal_a, fl, x2, py);
            } else {
                HW_PUT_SPR(sp, pp, (u16)(base_a + (u16)i2), pal_a, fl, x0, py);
                HW_PUT_SPR(sp, pp, (u16)(base_a + (u16)i1), pal_a, fl, x1, py);
                HW_PUT_SPR(sp, pp, (u16)(base_a + (u16)i0), pal_a, fl, x2, py);
            }
        }
        return (u8)(oam_idx + 18u);
    }
    for (r = 0u; r < 3u; ++r) {
        s16 py = (s16)(sy + (s16)((u16)r * 8u));
        u8 idx0 = k_chao_24x24_order[(u8)(r * 3u + 0u)];
        u8 idx1 = k_chao_24x24_order[(u8)(r * 3u + 1u)];
        u8 idx2 = k_chao_24x24_order[(u8)(r * 3u + 2u)];
        if (hflip == 0u) {
            oam_idx = hw_emit_spr(oam_idx, (u16)(base_b + (u16)idx0), pal_b, fl, sx, py);
            oam_idx = hw_emit_spr(oam_idx, (u16)(base_b + (u16)idx1), pal_b, fl, (s16)(sx + 8), py);
            oam_idx = hw_emit_spr(oam_idx, (u16)(base_b + (u16)idx2), pal_b, fl, (s16)(sx + 16), py);
        } else {
            oam_idx = hw_emit_spr(oam_idx, (u16)(base_b + (u16)idx2), pal_b, fl, sx, py);
            oam_idx = hw_emit_spr(oam_idx, (u16)(base_b + (u16)idx1), pal_b, fl, (s16)(sx + 8), py);
            oam_idx = hw_emit_spr(oam_idx, (u16)(base_b + (u16)idx0), pal_b, fl, (s16)(sx + 16), py);
        }
    }
    for (r = 0u; r < 3u; ++r) {
        s16 py = (s16)(sy + (s16)((u16)r * 8u));
        u8 idx0 = k_chao_24x24_order[(u8)(r * 3u + 0u)];
        u8 idx1 = k_chao_24x24_order[(u8)(r * 3u + 1u)];
        u8 idx2 = k_chao_24x24_order[(u8)(r * 3u + 2u)];
        if (hflip == 0u) {
            oam_idx = hw_emit_spr(oam_idx, (u16)(base_a + (u16)idx0), pal_a, fl, sx, py);
            oam_idx = hw_emit_spr(oam_idx, (u16)(base_a + (u16)idx1), pal_a, fl, (s16)(sx + 8), py);
            oam_idx = hw_emit_spr(oam_idx, (u16)(base_a + (u16)idx2), pal_a, fl, (s16)(sx + 16), py);
        } else {
            oam_idx = hw_emit_spr(oam_idx, (u16)(base_a + (u16)idx2), pal_a, fl, sx, py);
            oam_idx = hw_emit_spr(oam_idx, (u16)(base_a + (u16)idx1), pal_a, fl, (s16)(sx + 8), py);
            oam_idx = hw_emit_spr(oam_idx, (u16)(base_a + (u16)idx0), pal_a, fl, (s16)(sx + 16), py);
        }
    }
    return oam_idx;
#else
    (void)base_a; (void)pal_a; (void)base_b; (void)pal_b; (void)prio_flags; (void)hflip;
    if (sx > -24 && sx < 160 && sy > -24 && sy < 152 && (u16)oam_idx + 18u <= (u16)SPR_MAX) {
        return (u8)(oam_idx + 18u);
    }
    return oam_idx;
#endif
}

void tcg_ngpc_k2ge_init(TcgNgpcK2geState *st) {
    if (st == 0) {
        return;
    }
    st->dispcnt = 0u;
    st->bldcnt = 0u;
    st->bldy = 0u;
    st->bg0_hofs = 0u;
    st->bg0_vofs = 0u;
    st->bg1_hofs = 0u;
    st->bg1_vofs = 0u;
    st->bg2_hofs = 0u;
    st->bg2_vofs = 0u;
    st->bg3_hofs = 0u;
    st->bg3_vofs = 0u;
    st->vram_loaded = 0u;
    st->chao_pal_idx = 0u;
    st->egg_pal_idx = 0u;
    st->egg_twotone = 0u;
    st->last_fade_level = 0xFFu;
    st->last_fade_white = 0u;
    st->opt_drawn = 0u;
    st->opt_last_cursor = 0xFFu;
    st->oam_used = 0u;
    st->prev_oam_used = (u8)SPR_MAX;
    st->screen_mode = TCG_CAM_MODE_GARDEN;
    st->loaded_hand_frame = 0xFFu;
    st->loaded_egg_twotone = 0xFFu;
    st->loaded_ball_kind = 0xFFu;
    st->loaded_shell_twotone = 0xFFu;
    st->rename_task_idx = 0xFFu;
    st->rename_last_col = 0xFFu;
    st->rename_last_row = 0xFFu;
    st->rename_last_btn = 0xFFu;
    st->garden_last_chao_state = 0xFFu;
    st->shop_drawn_cols = 0u;
    st->mg_pause_drawn = 0u;
    st->mg_banner_kind = 0u;
    st->mg_banner_drawn = 0u;
    st->speech_active = 0u;
    st->speech_msg_idx = 0xFFu;
    st->speech_w = 0u;
    st->speech_h = 0u;
    st->speech_drawn = 0u;
    st->rps_last_l0 = 0xFFu;
    st->rps_last_l1 = 0xFFu;
    st->stats_open = 0u;
    st->stats_drawn = 0u;
    st->match_peek = 0u;
    st->match_peek_drawn = 0u;
    st->shop_scr2_pal5_swapped = 0u;
    st->chao_pose_tile = 0xFFFFu;
    st->chao_mask_a = 0x01FFu;
    st->chao_mask_b = 0x01FFu;
    st->frame_render_hash = 2166136261ul;

#if TCG_K2GE_HW
    hw_wait_vblank_start();
    hw_zero_empty_tile();
    hw_clear_scr(HW_SCR1_MAP);
    hw_clear_scr(HW_SCR2_MAP);
    HW_WIN_X = 0u;
    HW_WIN_Y = 0u;
    HW_WIN_W = 160u;
    HW_WIN_H = 152u;
    HW_SCR_PRIO = 0x00u; /* SCR1 in front of SCR2 */
    HW_BG_CTL = 0x80u;   /* Enable background color register */
    HW_LCD_CTL = 0x00u;
    HW_SPR_OFS_X = 0u;
    HW_SPR_OFS_Y = 0u;
    HW_SCR1_OFS_X = 0u;
    HW_SCR1_OFS_Y = 0u;
    HW_SCR2_OFS_X = 0u;
    HW_SCR2_OFS_Y = 0u;
    hw_clear_oam_hw_now();
#endif
}

void tcg_ngpc_k2ge_vblank_commit(void) {
#if TCG_K2GE_HW
    if (s_sh_pending != 0u) {
        u8 cnt = s_sh_max_oam;
        u8 i;
        volatile u32 *d32 = (volatile u32 *)(void *)HW_SPR_DATA;
        const u32 *s32 = s_oam_sh_data32;
        volatile u8 *dp = HW_SPR_PAL;
        const u8 *sp = s_oam_sh_pal;
        s_sh_pending = 0u;
        HW_SCR2_OFS_X = s_sh_scr_x;
        HW_SCR2_OFS_Y = s_sh_scr_y;
        HW_SCR1_OFS_X = s_sh_scr_x;
        HW_SCR1_OFS_Y = s_sh_scr_y;
        for (i = 0u; i < cnt; ++i) {
            d32[i] = s32[i];
            dp[i] = sp[i];
        }
    }
#endif
}

static void compute_fade_params(const TcgNgpcK2geState *st, u8 *out_fade, u8 *out_white) {
    u16 mode = (u16)(st->bldcnt & 0x00C0u);
    u8 fade = 0u;
    u8 to_white = 0u;

    /* Retail GBA BLDCNT bits 6..7: 0x80 = brighten (white), 0xC0 = darken (black).
     * Single-layer flash (0x0081 on BG0 only) must not white-out the entire screen. */
    if (mode == 0x00C0u) {
        fade = (u8)(st->bldy & 0x1Fu);
        to_white = 0u;
    } else if (mode == 0x0080u && st->bldcnt != 0x0081u) {
        fade = (u8)(st->bldy & 0x1Fu);
        to_white = 1u;
    }
    if (fade > 16u) {
        fade = 16u;
    } else if (fade > 0u && fade < 16u) {
        fade = (u8)(fade & 0xFEu);
    }
    *out_fade = fade;
    *out_white = to_white;
}

#if TCG_K2GE_HW
static u16 compute_9tile_mask(const u16 *src) {
    u16 mask = 0u;
    u8 i;
    for (i = 0u; i < 9u; ++i) {
        const u16 *t = src + ((u16)i << 3);
        if ((t[0] | t[1] | t[2] | t[3] | t[4] | t[5] | t[6] | t[7]) != 0u) {
            mask = (u16)(mask | (u16)(1u << i));
        }
    }
    return mask;
}
#endif

void tcg_ngpc_k2ge_load_garden_vram(TcgNgpcK2geState *st, const TcgCoreState *core) {
    u8 fade;
    u8 to_white;
    if (st == 0) {
        return;
    }

    if (core != 0) {
        u8 c_col = core->save_sector[TCG_SAV_OFF_CHAO_EGG_CLR];
        u8 c_jwl = core->save_sector[TCG_SAV_OFF_CHAO_COLOR + 2u];
        u8 c_typ = core->save_sector[TCG_SAV_OFF_CHAO_STATE + 0x80u];
        u8 e_col = core->save_sector[TCG_SAV_OFF_EGG_STATE];
        st->chao_pal_idx = tcg_ngpc_resolve_chao_pal_ex(c_col, c_jwl, c_typ);
        st->chao_monotone = (core->save_sector[TCG_SAV_OFF_CHAO_COLOR + 1u] != 0u) ? 1u : 0u;
        st->egg_pal_idx = (e_col < (u8)TCG_EGG_PAL_VARIANT_COUNT) ? e_col : 0u;
        st->egg_twotone = (e_col != 0u && e_col != 0xFFu) ? 1u : 0u;
    }

#if TCG_K2GE_HW
    hw_wait_vblank_start();
    hw_zero_empty_tile();

    /* 0..119: Garden BG tiles */
    hw_upload_tiles(TCG_VRAM_GARDEN_BG_BASE, tcg_garden_bg_tiles, (u16)TCG_GARDEN_BG_TILE_COUNT);

    /* 256..263: Hand Cursor frame 0 */
    hw_upload_tiles(TCG_VRAM_HAND_A_BASE, tcg_hand_tiles_a, 4u);
    hw_upload_tiles(TCG_VRAM_HAND_B_BASE, tcg_hand_tiles_b, 4u);
    st->loaded_hand_frame = 0u;
    s_hand_merged_mode = 0u;

    /* 264..271: Egg tiles */
    if (st->egg_twotone != 0u) {
        hw_upload_tiles(TCG_VRAM_EGG_A_BASE, tcg_egg_two_tiles_a, 4u);
        hw_upload_tiles(TCG_VRAM_EGG_B_BASE, tcg_egg_two_tiles_b, 4u);
    } else {
        hw_upload_tiles(TCG_VRAM_EGG_A_BASE, tcg_egg_norm_tiles_a, 4u);
        hw_upload_tiles(TCG_VRAM_EGG_B_BASE, tcg_egg_norm_tiles_b, 4u);
    }
    st->loaded_egg_twotone = st->egg_twotone;

    /* 272..301: Chao Body (56..64), Emotiball (2), Eye Blink (11..12), Shadow (0..1) */
    hw_upload_tiles(TCG_VRAM_CHAO_A_BASE, tcg_chao_tiles_a + (56ul << 3), 9u);
    hw_upload_tiles(TCG_VRAM_CHAO_B_BASE, tcg_chao_tiles_b + (56ul << 3), 9u);
    st->chao_pose_tile = 0x01A4u;
    st->chao_mask_a = compute_9tile_mask(tcg_chao_tiles_a + (56ul << 3));
    st->chao_mask_b = compute_9tile_mask(tcg_chao_tiles_b + (56ul << 3));
    hw_upload_tiles(TCG_VRAM_CHAO_BALL_A_BASE, tcg_chao_tiles_a + (2ul << 3), 2u);
    hw_upload_tiles(TCG_VRAM_CHAO_BALL_B_BASE, tcg_chao_tiles_b + (2ul << 3), 2u);
    st->loaded_ball_kind = 0u;
    hw_upload_tiles(TCG_VRAM_CHAO_EYE_A_BASE, tcg_chao_tiles_a + (11ul << 3), 2u);
    hw_upload_tiles(TCG_VRAM_CHAO_EYE_B_BASE, tcg_chao_tiles_b + (11ul << 3), 2u);
    hw_upload_tiles(TCG_VRAM_CHAO_SHAD_A_BASE, tcg_chao_tiles_a, 2u);
    hw_upload_tiles(TCG_VRAM_CHAO_SHAD_B_BASE, tcg_chao_tiles_b, 2u);

    /* 302..303: Solid opaque box & border tiles for OPTION menu / speech */
    hw_upload_tiles(TCG_VRAM_SOLID_FILL_TILE, k_solid_fill_tile, 1u);
    hw_upload_tiles(TCG_VRAM_SOLID_BDR_TILE, k_solid_bdr_tile, 1u);

    /* 304..331: Fruits (28 tiles); 332..384: Active Misc OBJ (53 tiles: Trumpet, Weed, Duck, TV) */
    hw_upload_tiles(TCG_VRAM_FRUITS_BASE, tcg_fruits_tiles, (u16)TCG_FRUITS_OBJ_TILE_COUNT);
    hw_upload_tiles(TCG_VRAM_MISC_OBJ_BASE, tcg_misc_obj_tiles, 53u);

    /* 385..396: Per-minigame 24x16 NGPC icons from 2-slot registry; 397: Shop Ring icon */
    {
        const TcgMinigameModule *mg0 = tcg_minigame_get(0u);
        const TcgMinigameModule *mg1 = tcg_minigame_get(1u);
        if (mg0 != 0 && mg0->icon_tiles != 0) {
            hw_upload_tiles(TCG_VRAM_NGPC_BLUE_BASE, mg0->icon_tiles, TCG_MINIGAME_ICON_TILE_COUNT);
        }
        if (mg1 != 0 && mg1->icon_tiles != 0) {
            hw_upload_tiles(TCG_VRAM_NGPC_SILVER_BASE, mg1->icon_tiles, TCG_MINIGAME_ICON_TILE_COUNT);
        }
    }
    hw_upload_tiles(TCG_VRAM_SHOP_RING_TILE, k_shop_ring_tile, 1u);

    /* 401..416: Egg hatch shell pieces (tiles 40..47 normal, 48..55 two-tone) */
    {
        u32 sh_off = (st->egg_twotone != 0u) ? (48ul << 3) : (40ul << 3);
        hw_upload_tiles(TCG_VRAM_SHELL_A_BASE, tcg_chao_tiles_a + sh_off, 8u);
        hw_upload_tiles(TCG_VRAM_SHELL_B_BASE, tcg_chao_tiles_b + sh_off, 8u);
        st->loaded_shell_twotone = st->egg_twotone;
    }

    /* 417..422: Weed pull sparkles (tiles 34..39 of chao sheet) */
    hw_upload_tiles(TCG_VRAM_SPARKLE_BASE, tcg_chao_tiles_b + (34ul << 3), 6u);

    /* Paint Neutral Garden (SCR2) and leave SCR1 transparent */
    load_garden_tilemaps(core);
    s_last_shop_egg_vis = 0xFFu;
    s_last_shop_toy_mask = 0xFFu;
    s_last_shop_chao_none = 0xFFu;
    s_last_shop_tv_ready = 0xFFu;
    s_last_shop_rings = 0xFFFFFFFFul;
    s_shop_hl_row = 0xFFu;
    s_shop_hl_on = 0u;
#endif

    st->screen_mode = TCG_CAM_MODE_GARDEN;
    st->opt_drawn = 0u;
    st->shop_drawn_cols = 0u;
    st->shop_scr2_pal5_swapped = 0u;
    st->stats_open = 0u;
    st->stats_drawn = 0u;
    st->match_peek = 0u;
    st->match_peek_drawn = 0u;
    st->mg_pause_drawn = 0u;
    st->speech_active = 0u;
    st->speech_drawn = 0u;
    st->garden_last_chao_state = (core != 0) ? core->save_sector[TCG_SAV_OFF_CHAO_STATE] : 0xFFu;
    st->vram_loaded = 1u;
    st->last_fade_level = 0xFFu;
    compute_fade_params(st, &fade, &to_white);
    apply_palettes(st, fade, to_white);
}

void tcg_ngpc_k2ge_load_rename_vram(TcgNgpcK2geState *st, const TcgCoreState *core) {
    u8 fade;
    u8 to_white;
    if (st == 0) {
        return;
    }

    if (core != 0) {
        u8 c_col = core->save_sector[TCG_SAV_OFF_CHAO_EGG_CLR];
        u8 c_jwl = core->save_sector[TCG_SAV_OFF_CHAO_COLOR + 2u];
        u8 c_typ = core->save_sector[TCG_SAV_OFF_CHAO_STATE + 0x80u];
        st->chao_pal_idx = tcg_ngpc_resolve_chao_pal_ex(c_col, c_jwl, c_typ);
        st->chao_monotone = (core->save_sector[TCG_SAV_OFF_CHAO_COLOR + 1u] != 0u) ? 1u : 0u;
    }

#if TCG_K2GE_HW
    {
        u8 row;
        u8 col;

        hw_wait_vblank_start();
        hw_zero_empty_tile();
        hw_clear_scr(HW_SCR2_MAP);
        hw_clear_scr(HW_SCR1_MAP);

        /* 0..159: Rename UI tiles; 160..415: full 256-glyph charset (0x00..0xFF) */
        hw_upload_tiles(TCG_VRAM_GARDEN_BG_BASE, tcg_rename_ui_tiles, (u16)TCG_RENAME_UI_TILE_COUNT);
        hw_upload_tiles(TCG_VRAM_RENAME_GLYPH_BASE, tcg_charset_tiles_2bpp, 256u);
        /* 416..444: Preview Chao (9+9), Hand cursor (4+4), Ball (1+1), Underline cursor (1) */
        hw_upload_tiles(TCG_VRAM_RENAME_CHAO_A_BASE, tcg_chao_tiles_a + (56ul << 3), 9u);
        hw_upload_tiles(TCG_VRAM_RENAME_CHAO_B_BASE, tcg_chao_tiles_b + (56ul << 3), 9u);
        st->chao_pose_tile = 0x01A4u;
        hw_upload_tiles(TCG_VRAM_RENAME_HAND_A_BASE, tcg_hand_tiles_a, 4u);
        hw_upload_tiles(TCG_VRAM_RENAME_HAND_B_BASE, tcg_hand_tiles_b, 4u);
        hw_upload_tiles(TCG_VRAM_RENAME_BALL_A_BASE, tcg_chao_tiles_a + (2ul << 3), 1u);
        hw_upload_tiles(TCG_VRAM_RENAME_BALL_B_BASE, tcg_chao_tiles_b + (2ul << 3), 1u);
        hw_upload_tiles(TCG_VRAM_RENAME_CUR_TILE, k_rename_cur_tile, 1u);
        hw_upload_tiles(TCG_VRAM_RENAME_B_TOP_BASE, k_rename_b_top_tiles, 2u);
        rename_register_btn_pals();

        /* Paint 30x21 Rename base tilemap on SCR2 (honoring BG3VOFS=4 bottom row) */
        for (row = 0u; row < 21u; ++row) {
            u16 row_off = (u16)((u16)row << 5);
            for (col = 0u; col < 30u; ++col) {
                u16 raw = tcg_rename_base_map[row_off + col];
                u16 gtile = (u16)(raw & 0x03FFu);
                u8 hf = (u8)((raw >> 10) & 1u);
                u8 vf = (u8)((raw >> 11) & 1u);
                u8 pal = (gtile < (u16)TCG_RENAME_UI_TILE_COUNT) ? tcg_rename_ui_tile_pal_idx[gtile] : 0u;
                u16 vtile = (gtile < (u16)TCG_RENAME_UI_TILE_COUNT) ? gtile : 0u;
                if (pal >= 12u) pal = 0u;
                HW_SCR2_MAP[row_off + col] = SCR_ENTRY(vtile, pal, hf, vf);
            }
        }

        /* Blit retail EU Rename UI panels & buttons onto SCR2 */
        blit_rename_patch_scr2(tcg_rename_patch_chao_box,      21u,  1u,  7u, 6u, 0u);
        blit_rename_patch_scr2(tcg_rename_patch_name_bar,      20u,  7u, 10u, 3u, 0u);
        blit_rename_patch_scr2(tcg_rename_patch_btn_del,       20u, 10u,  3u, 2u, 0u);
        blit_rename_patch_scr2(tcg_rename_patch_btn_sp,        26u, 10u,  3u, 2u, 0u);
        blit_rename_patch_scr2(tcg_rename_patch_btn_ok,        20u, 12u,  3u, 2u, 0u);
        blit_rename_patch_scr2(tcg_rename_patch_btn_cancel_en, 23u, 12u,  6u, 2u, 0u);
        blit_rename_patch_scr2(tcg_rename_patch_hints_en,      20u, 15u,  9u, 4u, 0u);

        /* Crisp white-on-blue B-pill top rows (y=5..7) on SCR1 row 15 cols 20..21 */
        HW_SCR1_MAP[(15u << 5) + 20u] = SCR_ENTRY(TCG_VRAM_RENAME_B_TOP_BASE, 0u, 0u, 0u);
        HW_SCR1_MAP[(15u << 5) + 21u] = SCR_ENTRY((u16)(TCG_VRAM_RENAME_B_TOP_BASE + 1u), 0u, 0u, 0u);

        /* Paint 15x16 EU rename character grid on SCR1 at rows 3..17, cols 2..17 */
        for (row = 0u; row < 15u; ++row) {
            u16 dst_row = (u16)((u16)(row + 3u) << 5);
            const u8 *src = &tcg_eu_rename_grid[(u16)row * 16u];
            for (col = 0u; col < 16u; ++col) {
                u16 gtile = (u16)(TCG_VRAM_RENAME_GLYPH_BASE + (u16)src[col]);
                HW_SCR1_MAP[dst_row + 2u + col] = SCR_ENTRY(gtile, 12u, 0u, 0u);
            }
        }
    }
#endif

    st->screen_mode = TCG_CAM_MODE_RENAME;
    st->opt_drawn = 0u;
    st->rename_last_col = 0xFFu;
    st->rename_last_row = 0xFFu;
    st->rename_last_btn = 0xFFu;
    st->vram_loaded = 1u;
    st->last_fade_level = 0xFFu;
    compute_fade_params(st, &fade, &to_white);
    apply_palettes(st, fade, to_white);
}

#if TCG_K2GE_HW
#ifndef TCG_NGPC_GAMEPLAY_EXT
static void paint_match_sidebar_maps(void) {
    u8 r;
    u8 c;
    for (r = 0u; r < 20u; ++r) {
        u16 dst_row = (u16)((u16)r << 5);
        for (c = 0u; c < 6u; ++c) {
            u16 raw2 = tcg_match_bg2_map[(u16)r * 6u + (u16)c];
            u16 g2 = (u16)(raw2 & 0x03FFu);
            u8 hf2 = (u8)((raw2 >> 10) & 1u);
            u8 vf2 = (u8)((raw2 >> 11) & 1u);
            u16 raw1 = tcg_match_bg1_map[(u16)r * 6u + (u16)c];
            u16 g1 = (u16)(raw1 & 0x03FFu);
            u8 hf1 = (u8)((raw1 >> 10) & 1u);
            u8 vf1 = (u8)((raw1 >> 11) & 1u);

            if (g2 < (u16)TCG_MG_SHARED_BG_TILE_COUNT) {
                HW_SCR2_MAP[dst_row + 24u + (u16)c] =
                    SCR_ENTRY(g2, tcg_mg_shared_bg_tile_pal_idx[g2], hf2, vf2);
            } else if (g2 >= 0x0098u && (u16)(g2 - 0x0098u) < (u16)TCG_MATCH_BG_EXTRA_TILE_COUNT) {
                u16 off = (u16)(g2 - 0x0098u);
                HW_SCR2_MAP[dst_row + 24u + (u16)c] =
                    SCR_ENTRY((u16)(TCG_VRAM_MG_BG_EXTRA_BASE + off),
                              (u8)(8u + tcg_match_bg_extra_tile_pal_idx[off]), hf2, vf2);
            } else if (g2 >= 0x00CDu && (u16)(g2 - 0x00CDu) < (u16)TCG_MATCH_BANNER_TILE_COUNT) {
                u16 off = (u16)(g2 - 0x00CDu);
                HW_SCR1_MAP[dst_row + 24u + (u16)c] =
                    SCR_ENTRY((u16)(TCG_VRAM_MATCH_BANNER_BASE + off),
                              (u8)(10u + tcg_match_banner_en_tile_pal_idx[off]), hf2, vf2);
            }

            if (g1 >= 0x00CDu && (u16)(g1 - 0x00CDu) < (u16)TCG_MATCH_BANNER_TILE_COUNT) {
                u16 off = (u16)(g1 - 0x00CDu);
                HW_SCR1_MAP[dst_row + 24u + (u16)c] =
                    SCR_ENTRY((u16)(TCG_VRAM_MATCH_BANNER_BASE + off),
                              (u8)(10u + tcg_match_banner_en_tile_pal_idx[off]), hf1, vf1);
            } else if (g1 >= 0x0098u && (u16)(g1 - 0x0098u) < (u16)TCG_MATCH_BG_EXTRA_TILE_COUNT && g1 != 0x00B3u) {
                u16 off = (u16)(g1 - 0x0098u);
                HW_SCR2_MAP[dst_row + 24u + (u16)c] =
                    SCR_ENTRY((u16)(TCG_VRAM_MG_BG_EXTRA_BASE + off),
                              (u8)(8u + tcg_match_bg_extra_tile_pal_idx[off]), hf1, vf1);
            }
        }
    }
}
#endif

static void paint_rps_bg3_map_full(void) {
    u8 row;
    u8 col;
    for (row = 0u; row < 20u; ++row) {
        u16 row_off = (u16)((u16)row << 5);
        for (col = 0u; col < 30u; ++col) {
            u16 raw = tcg_rps_bg3_map[row_off + col];
            u16 gtile = (u16)(raw & 0x03FFu);
            u8 hf = (u8)((raw >> 10) & 1u);
            u8 vf = (u8)((raw >> 11) & 1u);

            if (gtile < (u16)TCG_MG_SHARED_BG_TILE_COUNT) {
                HW_SCR2_MAP[row_off + col] =
                    SCR_ENTRY(gtile, tcg_mg_shared_bg_tile_pal_idx[gtile], hf, vf);
            } else if (gtile >= 0x0098u && (u16)(gtile - 0x0098u) < (u16)TCG_RPS_BG_EXTRA_TILE_COUNT) {
                u16 off = (u16)(gtile - 0x0098u);
                HW_SCR2_MAP[row_off + col] =
                    SCR_ENTRY((u16)(TCG_VRAM_MG_BG_EXTRA_BASE + off),
                              (u8)(8u + tcg_rps_bg_extra_tile_pal_idx[off]), hf, vf);
            } else if (gtile >= 0x00CDu && (u16)(gtile - 0x00CDu) < (u16)TCG_RPS_BANNER_TILE_COUNT) {
                u16 off = (u16)(gtile - 0x00CDu);
                HW_SCR2_MAP[row_off + col] = SCR_ENTRY(0u, 0u, 0u, 0u);
                HW_SCR1_MAP[row_off + col] =
                    SCR_ENTRY((u16)(TCG_VRAM_RPS_BANNER_BASE + off),
                              (u8)(10u + tcg_rps_banner_en_tile_pal_idx[off]), hf, vf);
            } else {
                HW_SCR2_MAP[row_off + col] = SCR_ENTRY(0u, 0u, 0u, 0u);
            }
        }
    }
}
#endif

#if TCG_K2GE_HW
static u8 s_match_drawn_cards[30];
static u8 s_rps_drawn_cards[3];
static u8 s_mg_pause_last_cur = 0xFFu;
static u8 s_mg_pause_last_blink = 0xFFu;
static u8 s_match_last_rings = 0xFFu;
static u8 s_match_peek_col = 0u;
static u8 s_match_peek_row = 0u;
static u8 s_match_peek_rings = 0xFFu;
static u8 s_match_peek_miss = 0xFFu;
static u8 s_rps_hud_dirty = 1u;
static u8 s_rps_hud_col = 0xFFu;
static u8 s_rps_hud_row = 0xFFu;
static u8 s_rps_hud_timer = 0xFFu;
static u8 s_rps_hud_lives = 0xFFu;
static u8 s_rps_hud_rings = 0xFFu;
static u8 s_rps_hud_alert = 0xFFu;

static void mg_reset_dirty_caches(void) {
    u8 i;
    for (i = 0u; i < 30u; ++i) {
        s_match_drawn_cards[i] = 0xFEu;
    }
    for (i = 0u; i < 3u; ++i) {
        s_rps_drawn_cards[i] = 0xFEu;
    }
    s_mg_pause_last_cur = 0xFFu;
    s_mg_pause_last_blink = 0xFFu;
    s_match_last_rings = 0xFFu;
    s_match_peek_rings = 0xFFu;
    s_match_peek_miss = 0xFFu;
    s_rps_hud_dirty = 1u;
    s_rps_hud_col = 0xFFu;
    s_rps_hud_row = 0xFFu;
    s_rps_hud_timer = 0xFFu;
    s_rps_hud_lives = 0xFFu;
    s_rps_hud_rings = 0xFFu;
    s_rps_hud_alert = 0xFFu;
}
#endif

void tcg_ngpc_k2ge_load_minigame_vram(TcgNgpcK2geState *st, const TcgCoreState *core, u8 is_rps) {
    u8 fade;
    u8 to_white;
    if (st == 0) {
        return;
    }

    if (core != 0) {
        u8 c_col = core->save_sector[TCG_SAV_OFF_CHAO_EGG_CLR];
        u8 c_jwl = core->save_sector[TCG_SAV_OFF_CHAO_COLOR + 2u];
        u8 c_typ = core->save_sector[TCG_SAV_OFF_CHAO_STATE + 0x80u];
        st->chao_pal_idx = tcg_ngpc_resolve_chao_pal_ex(c_col, c_jwl, c_typ);
        st->chao_monotone = (core->save_sector[TCG_SAV_OFF_CHAO_COLOR + 1u] != 0u) ? 1u : 0u;
    }

#if TCG_K2GE_HW
    {
        u8 row;
        u8 col;
        u8 i;

        hw_wait_vblank_start();
        hw_zero_empty_tile();
        hw_clear_scr(HW_SCR2_MAP);
        hw_clear_scr(HW_SCR1_MAP);
        mg_reset_dirty_caches();

        /* Shared minigame header (0..252) */
        hw_upload_tiles(TCG_VRAM_GARDEN_BG_BASE, tcg_mg_shared_bg_tiles, (u16)TCG_MG_SHARED_BG_TILE_COUNT);
        hw_upload_tiles(TCG_VRAM_MG_DIGITS_BASE, tcg_mg_digits_tiles, (u16)TCG_MG_DIGITS_TILE_COUNT);
        /* 195..211: Opaque Navy Pause dialog tiles + 8x8 Ring & Clock HUD icons */
        hw_upload_tiles(TCG_VRAM_MG_SOLID_FILL, k_solid_fill_tile, 1u);
        hw_upload_tiles(TCG_VRAM_MG_SOLID_BDR, k_solid_bdr_tile, 1u);
        hw_upload_glyph_opaque(TCG_VRAM_MG_PAUSE_ARROW, 0x1Eu); /* '>' */
        for (i = 0u; i < 8u; ++i) {
            hw_upload_glyph_opaque((u16)(TCG_VRAM_MG_PAUSE_CONT_BASE + (u16)i), (u16)k_mg_pause_cont_glyphs[i]);
        }
        for (i = 0u; i < 4u; ++i) {
            hw_upload_glyph_opaque((u16)(TCG_VRAM_MG_PAUSE_QUIT_BASE + (u16)i), (u16)k_mg_pause_quit_glyphs[i]);
        }
        hw_upload_tiles(TCG_VRAM_MG_ICON_RING, k_hud_ring_tile, 1u);
        hw_upload_tiles(TCG_VRAM_MG_ICON_CLOCK, k_hud_clock_tile, 1u);
        hw_upload_tiles(TCG_VRAM_MG_ICON_HEART, k_hud_heart_tile, 1u);
        hw_upload_tiles(TCG_VRAM_MG_HAND_A_BASE, tcg_hand_tiles_a, 4u);
        hw_upload_tiles(TCG_VRAM_MG_HAND_B_BASE, tcg_hand_tiles_b, 4u);
        hw_upload_tiles(TCG_VRAM_MG_CHAO_A_BASE, tcg_chao_tiles_a + (56ul << 3), 9u);
        hw_upload_tiles(TCG_VRAM_MG_CHAO_B_BASE, tcg_chao_tiles_b + (56ul << 3), 9u);
        st->chao_pose_tile = 0x01A4u;

        if (is_rps != 0u) {
            /* Pre-merge 1-layer Hand tiles for RPS so the 4-OAM cursor is solid with zero holes */
            hw_upload_hand_tiles_merged_to(TCG_VRAM_MG_HAND_B_BASE, 0u);
            hw_upload_tiles(TCG_VRAM_MG_BG_EXTRA_BASE, tcg_rps_bg_extra_tiles, (u16)TCG_RPS_BG_EXTRA_TILE_COUNT);
            hw_upload_tiles(TCG_VRAM_RPS_OBJ_BASE, tcg_rps_obj_tiles, (u16)TCG_RPS_OBJ_TILE_COUNT);
            hw_upload_tiles(TCG_VRAM_RPS_BANNER_BASE, tcg_rps_banner_en_tiles, (u16)TCG_RPS_BANNER_TILE_COUNT);
            hw_upload_tiles(TCG_VRAM_RPS_BALL_A_BASE, tcg_chao_tiles_a + (2ul << 3), 2u);
            hw_upload_tiles(TCG_VRAM_RPS_BALL_B_BASE, tcg_chao_tiles_b + (2ul << 3), 2u);
            for (i = 0u; i < 10u; ++i) {
                hw_upload_glyph_opaque((u16)(TCG_VRAM_RPS_DIGITS_BASE + (u16)i), (u16)(0x10u + (u16)i));
            }
            for (i = 0u; i < 12u; ++i) {
                hw_upload_glyph_opaque((u16)(TCG_VRAM_RPS_HUD_GLYPH_BASE + (u16)i), (u16)k_rps_hud_glyphs[i]);
            }
            paint_rps_bg3_map_full();
        } else {
            hw_upload_tiles(TCG_VRAM_MG_BG_EXTRA_BASE, tcg_match_bg_extra_tiles, (u16)TCG_MATCH_BG_EXTRA_TILE_COUNT);
            hw_upload_tiles(TCG_VRAM_MATCH_OBJ_BASE, tcg_match_obj_tiles, (u16)TCG_MATCH_OBJ_TILE_COUNT);
            hw_upload_tiles(TCG_VRAM_MATCH_BANNER_BASE, tcg_match_banner_en_tiles, (u16)TCG_MATCH_BANNER_TILE_COUNT);
            hw_upload_tiles(TCG_VRAM_MATCH_BALL_A_BASE, tcg_chao_tiles_a + (2ul << 3), 2u);
            hw_upload_tiles(TCG_VRAM_MATCH_BALL_B_BASE, tcg_chao_tiles_b + (2ul << 3), 2u);
            for (i = 0u; i < 10u; ++i) {
                hw_upload_glyph_opaque((u16)(TCG_VRAM_MATCH_DIGITS_BASE + (u16)i), (u16)(0x10u + (u16)i));
            }
            for (i = 0u; i < 7u; ++i) {
                hw_upload_glyph_opaque((u16)(TCG_VRAM_MATCH_HUD_GLYPH_BASE + (u16)i), (u16)k_match_hud_glyphs[i]);
            }
            /* Paint colored zone Matching board on SCR2 using match_bg_extra */
#ifdef TCG_NGPC_GAMEPLAY_EXT
            for (row = 0u; row < 20u; ++row) {
                u8 br = (u8)(row >> 2);
                u16 row_off = (u16)((u16)row << 5);
                for (col = 0u; col < 20u; ++col) {
                    u8 bc = (u8)(col >> 2);
                    u16 zone_off = 0u; /* outer blue */
                    u8 pat = tcg_match_bg3_pattern[((row & 3u) << 2) | (col & 3u)];
                    u16 extra_idx;
                    u8 pal;
                    if (br >= 1u && br <= 3u && bc >= 1u && bc <= 3u) {
                        zone_off = 9u; /* middle pink */
                        if (br == 2u && bc == 2u) {
                            zone_off = 18u; /* center red */
                        }
                    }
                    extra_idx = (u16)(zone_off + (u16)pat);
                    if (extra_idx >= (u16)TCG_MATCH_BG_EXTRA_TILE_COUNT) {
                        extra_idx = 0u;
                    }
                    pal = (u8)(8u + tcg_match_bg_extra_tile_pal_idx[extra_idx]);
                    HW_SCR2_MAP[row_off + col] =
                        SCR_ENTRY((u16)(TCG_VRAM_MG_BG_EXTRA_BASE + extra_idx), pal, 0u, 0u);
                }
            }
#else
            for (row = 0u; row < 20u; ++row) {
                u8 br = (u8)(row >> 2);
                u16 row_off = (u16)((u16)row << 5);
                for (col = 0u; col < 24u; ++col) {
                    u8 bc = (u8)(col >> 2);
                    u16 zone_off = 0u; /* 0x98 -> outer */
                    u8 pat = tcg_match_bg3_pattern[((row & 3u) << 2) | (col & 3u)];
                    u16 extra_idx;
                    u8 pal;
                    if (br >= 1u && br <= 3u && bc >= 1u && bc <= 4u) {
                        zone_off = 9u; /* 0xA1 -> mid */
                        if (br == 2u && bc >= 2u && bc <= 3u) {
                            zone_off = 18u; /* 0xAA -> inner */
                        }
                    }
                    extra_idx = (u16)(zone_off + (u16)pat);
                    if (extra_idx >= (u16)TCG_MATCH_BG_EXTRA_TILE_COUNT) {
                        extra_idx = 0u;
                    }
                    pal = (u8)(8u + tcg_match_bg_extra_tile_pal_idx[extra_idx]);
                    HW_SCR2_MAP[row_off + col] =
                        SCR_ENTRY((u16)(TCG_VRAM_MG_BG_EXTRA_BASE + extra_idx), pal, 0u, 0u);
                }
            }
            /* Paint Matching right sidebar on cols 24..29 */
            paint_match_sidebar_maps();
#endif
        }
    }
#endif

    st->screen_mode = (is_rps != 0u) ? TCG_CAM_MODE_RPS : TCG_CAM_MODE_MATCH;
    st->opt_drawn = 0u;
    st->shop_drawn_cols = 0u;
    st->shop_scr2_pal5_swapped = 0u;
    st->stats_open = 0u;
    st->stats_drawn = 0u;
    st->match_peek = 0u;
    st->match_peek_drawn = 0u;
    st->mg_pause_drawn = 0u;
    st->mg_banner_kind = 0u;
    st->mg_banner_drawn = 0u;
    st->rps_last_l0 = 0xFFu;
    st->rps_last_l1 = 0xFFu;
    st->vram_loaded = 1u;
    st->last_fade_level = 0xFFu;
    compute_fade_params(st, &fade, &to_white);
    apply_palettes(st, fade, to_white);
}

void tcg_ngpc_k2ge_on_io_write(TcgNgpcK2geState *st, u16 reg_off, u16 value) {
    if (st == 0) {
        return;
    }
    switch (reg_off) {
        case 0x00u: st->dispcnt = value; break;
        case 0x10u: st->bg0_hofs = (u16)(value & 0x01FFu); break;
        case 0x12u: st->bg0_vofs = (u16)(value & 0x01FFu); break;
        case 0x14u: st->bg1_hofs = (u16)(value & 0x01FFu); break;
        case 0x16u: st->bg1_vofs = (u16)(value & 0x01FFu); break;
        case 0x18u: st->bg2_hofs = (u16)(value & 0x01FFu); break;
        case 0x1Au: st->bg2_vofs = (u16)(value & 0x01FFu); break;
        case 0x1Cu: st->bg3_hofs = (u16)(value & 0x01FFu); break;
        case 0x1Eu: st->bg3_vofs = (u16)(value & 0x01FFu); break;
        case 0x50u: st->bldcnt = (u16)(value & 0x3FFFu); break;
        case 0x54u: st->bldy = (u16)(value & 0x001Fu); break;
        default: break;
    }
}

void tcg_ngpc_k2ge_set_chao_pal(TcgNgpcK2geState *st, u8 pal_idx) {
    if (st == 0) {
        return;
    }
    st->chao_pal_idx = (pal_idx < (u8)TCG_CHAO_PAL_TOTAL_COUNT) ? pal_idx : 0u;
    st->last_fade_level = 0xFFu;
}

void tcg_ngpc_k2ge_set_egg_pal(TcgNgpcK2geState *st, u8 pal_idx, u8 twotone) {
    if (st == 0) {
        return;
    }
    st->egg_pal_idx = (pal_idx < (u8)TCG_EGG_PAL_VARIANT_COUNT) ? pal_idx : 0u;
    st->egg_twotone = (twotone != 0u) ? 1u : 0u;
    st->last_fade_level = 0xFFu;
}

void tcg_ngpc_k2ge_speech_show(TcgNgpcK2geState *st, u8 msg_idx, u8 w, u8 h) {
    if (st == 0) {
        return;
    }
    st->speech_active = 1u;
    st->speech_msg_idx = msg_idx;
    st->speech_w = w;
    st->speech_h = h;
    st->speech_drawn = 0u;
}

void tcg_ngpc_k2ge_speech_clear(TcgNgpcK2geState *st) {
    if (st == 0) {
        return;
    }
    st->speech_active = 0u;
}

void tcg_ngpc_k2ge_set_overlays(TcgNgpcK2geState *st, u8 stats_open, u8 match_peek) {
    if (st == 0) {
        return;
    }
    st->stats_open = (stats_open != 0u) ? 1u : 0u;
    st->match_peek = (match_peek != 0u) ? 1u : 0u;
}

#if TCG_K2GE_HW
static void rename_paint_button(u8 btn_id, u8 hl_mode) {
    switch (btn_id) {
        case 0u: blit_rename_patch_scr2(tcg_rename_patch_btn_del,       20u, 10u, 3u, 2u, hl_mode); break;
        case 1u: blit_rename_patch_scr2(tcg_rename_patch_btn_sp,        26u, 10u, 3u, 2u, hl_mode); break;
        case 2u: blit_rename_patch_scr2(tcg_rename_patch_btn_ok,        20u, 12u, 3u, 2u, hl_mode); break;
        case 3u: blit_rename_patch_scr2(tcg_rename_patch_btn_cancel_en, 23u, 12u, 6u, 2u, hl_mode); break;
        default: break;
    }
}
#endif

static u8 render_rename_frame(
    TcgNgpcK2geState *st,
    const TcgCoreState *core,
    const TcgNgpcCamera *cam,
    u32 *h_io
) {
    u8 oam_idx = 0u;
    s16 cx = 0xC5;
    s16 cy = 0x2B;
    s16 bx = 0xC6;
    s16 by = 0x15;
    u8 chao_hf = 0u;
    s16 hx = 16;
    s16 hy = 24;
    u8 prio;

    /* Locate live animated Rename preview Chao body & head tasks from draw_nodes */
    for (prio = 0u; prio < TCG_DRAW_PRIO_COUNT; ++prio) {
        u8 node = core->draw_nodes[prio].next;
        while (node != 0u) {
            const TcgTask *t = &core->tasks[core->draw_nodes[node].task_idx];
            node = core->draw_nodes[node].next;
            if (t->base_tile >= 0x01A4u && t->base_tile < 0x03FAu) {
                cx = t->x_int;
                cy = t->y_int;
                chao_hf = (t->work[6] == 3u) ? 1u : 0u;
#if TCG_K2GE_HW
                if (t->base_tile != st->chao_pose_tile) {
                    u16 tidx = (u16)(t->base_tile - 0x016Cu);
                    if ((u16)(tidx + 9u) <= (u16)TCG_CHAO_SPR_TILE_COUNT) {
                        u32 coff = (u32)tidx << 3;
                        hw_upload_tiles(TCG_VRAM_RENAME_CHAO_A_BASE, tcg_chao_tiles_a + coff, 9u);
                        hw_upload_tiles(TCG_VRAM_RENAME_CHAO_B_BASE, tcg_chao_tiles_b + coff, 9u);
                        st->chao_pose_tile = t->base_tile;
                    }
                }
#endif
            } else if (t->base_tile == 0x016Cu) {
                bx = t->x_int;
                by = t->y_int;
            }
        }
    }

#if TCG_K2GE_HW
    {
        u8 i;
        u8 name_pos = 0u;
        u8 cur_btn = 0xFFu;
        const TcgTask *rt = 0;

        if (st->rename_task_idx < (u8)TCG_TASK_POOL_SIZE) {
            rt = &core->tasks[st->rename_task_idx];
            name_pos = rt->work0;
        }

        if (st->rename_last_col < 16u && st->rename_last_row < 15u) {
            u16 old_off = (u16)(((u16)(st->rename_last_row + 3u) << 5) + 2u + (u16)st->rename_last_col);
            u8 old_ch = tcg_eu_rename_grid[(u16)st->rename_last_row * 16u + (u16)st->rename_last_col];
            HW_SCR1_MAP[old_off] = SCR_ENTRY((u16)(TCG_VRAM_RENAME_GLYPH_BASE + (u16)old_ch), 12u, 0u, 0u);
        }

        if (rt != 0) {
            if (rt->x_int == 0 && rt->x_frac < 16u && rt->y_frac < 15u) {
                u8 gc = (u8)rt->x_frac;
                u8 gr = (u8)rt->y_frac;
                u16 cur_off = (u16)(((u16)(gr + 3u) << 5) + 2u + (u16)gc);
                u8 cur_ch = tcg_eu_rename_grid[(u16)gr * 16u + (u16)gc];
                u8 pal = ((core->main.frame_counter & 0x08ul) == 0ul) ? 14u : 12u;
                HW_SCR1_MAP[cur_off] = SCR_ENTRY((u16)(TCG_VRAM_RENAME_GLYPH_BASE + (u16)cur_ch), pal, 0u, 0u);
                st->rename_last_col = gc;
                st->rename_last_row = gr;
                hx = (s16)(((s16)gc + 2) * 8 + 6);
                hy = (s16)(((s16)gr + 3) * 8 + 6);
            } else {
                st->rename_last_col = 0xFFu;
                st->rename_last_row = 0xFFu;
                if (rt->y_int == 0) {
                    cur_btn = (rt->x_int == 1) ? 0u : 1u; /* DEL or SP */
                    hx = (rt->x_int == 1) ? 172 : 220;
                    hy = 88;
                } else {
                    cur_btn = (rt->x_int == 1) ? 2u : 3u; /* OK or CANCEL */
                    hx = (rt->x_int == 1) ? 172 : 208;
                    hy = 104;
                }
            }
        }

        if (cur_btn != st->rename_last_btn) {
            if (st->rename_last_btn < 4u) {
                rename_paint_button(st->rename_last_btn, 0u);
            }
            if (cur_btn < 4u) {
                rename_paint_button(cur_btn, 1u);
            }
            st->rename_last_btn = cur_btn;
        }

        /* Update 7-char Name Bar on SCR1 row 8, cols 21..27 with visible underline on empty 0x5F */
        for (i = 0u; i < 7u; ++i) {
            u8 ch = core->garden.rename_buffer[i];
            u16 gtile = (u16)(TCG_VRAM_RENAME_GLYPH_BASE + (u16)ch);
            u8 pal = 12u;
            if (i == name_pos && (core->main.frame_counter & 0x10ul) != 0ul) {
                pal = 14u;
                if (ch == 0x5Fu || ch == 0x00u) {
                    gtile = TCG_VRAM_RENAME_CUR_TILE;
                }
            }
            HW_SCR1_MAP[(8u << 5) + 21u + i] = SCR_ENTRY(gtile, pal, 0u, 0u);
        }
    }
#else
    (void)st;
    (void)core;
    (void)bx;
    (void)by;
    (void)chao_hf;
#endif

    /* Hand cursor: align fingertip pixel (1,13) onto target (hx, hy-4) matching BG3VOFS=4 */
    {
        s16 shx = tcg_ngpc_camera_world_to_screen_x(cam, (s16)(hx - 1));
        s16 shy = tcg_ngpc_camera_world_to_screen_y(cam, (s16)(hy - 17));
        oam_idx = emit_2layer_16x16(
            oam_idx,
            TCG_VRAM_RENAME_HAND_A_BASE, TCG_SPR_PAL_HAND_A,
            TCG_VRAM_RENAME_HAND_B_BASE, TCG_SPR_PAL_HAND_B,
            shx, shy, SPR_FRONT
        );
        TCG_HASH_MIX(*h_io, ((u32)(u16)shx) | (((u32)(u16)shy) << 16));
    }

    /* Animated Preview Chao & Emotion Ball inside Chao Box */
    {
        s16 scx = tcg_ngpc_camera_world_to_screen_x(cam, (s16)(cx - 12));
        s16 scy = tcg_ngpc_camera_world_to_screen_y(cam, (s16)(cy - 27));
#if TCG_K2GE_HW
        s16 sbx = tcg_ngpc_camera_world_to_screen_x(cam, bx);
        s16 sby = tcg_ngpc_camera_world_to_screen_y(cam, (s16)(by - 12));
        oam_idx = hw_emit_spr(oam_idx, TCG_VRAM_RENAME_BALL_B_BASE, TCG_SPR_PAL_CHAO_B, SPR_FRONT, sbx, sby);
        oam_idx = hw_emit_spr(oam_idx, TCG_VRAM_RENAME_BALL_A_BASE, TCG_SPR_PAL_CHAO_A, SPR_FRONT, sbx, sby);
#endif
        oam_idx = emit_2layer_24x24(
            oam_idx,
            TCG_VRAM_RENAME_CHAO_A_BASE, TCG_SPR_PAL_CHAO_A,
            TCG_VRAM_RENAME_CHAO_B_BASE, TCG_SPR_PAL_CHAO_B,
            scx, scy, SPR_FRONT, chao_hf
        );
        TCG_HASH_MIX(*h_io, ((u32)(u16)scx) | (((u32)(u16)scy) << 16));
    }
    return oam_idx;
}

#if TCG_K2GE_HW
static void mg_draw_u8_scr1(u16 digit_base, u8 row, u8 col, u8 val) {
    u16 dst = (u16)(((u16)row << 5) + (u16)col);
    u8 tens;
    u8 ones;
    u8_to_dec2(val, &tens, &ones);
    HW_SCR1_MAP[dst] = SCR_ENTRY((u16)(digit_base + (u16)tens), 14u, 0u, 0u);
    HW_SCR1_MAP[dst + 1u] = SCR_ENTRY((u16)(digit_base + (u16)ones), 14u, 0u, 0u);
}

static void mg_paint_card_scr1(u16 obj_base, u8 col, u8 row, u16 card_tile_off, const u8 *pal_tbl) {
    u8 r;
    u8 c;
    for (r = 0u; r < 4u; ++r) {
        u16 dst_row = (u16)((u16)(row + r) << 5);
        for (c = 0u; c < 4u; ++c) {
            u16 off = (u16)(card_tile_off + (u16)(r * 4u + c));
            u16 vt = (u16)(obj_base + off);
            u8 pal = pal_tbl[off];
            if (pal >= 10u) pal = 0u;
            HW_SCR1_MAP[dst_row + (u16)(col + c)] = SCR_ENTRY(vt, pal, 0u, 0u);
        }
    }
}

static void mg_paint_card_narrow_scr1(u16 obj_base, u8 col, u8 row, u16 card_tile_off, const u8 *pal_tbl) {
    u8 r;
    u16 empty = SCR_ENTRY(TCG_VRAM_EMPTY_TILE, 0u, 0u, 0u);
    for (r = 0u; r < 4u; ++r) {
        u16 dst_row = (u16)((u16)(row + r) << 5);
        u16 off1 = (u16)(card_tile_off + (u16)(r * 4u + 1u));
        u16 off2 = (u16)(card_tile_off + (u16)(r * 4u + 2u));
        u8 pal1 = pal_tbl[off1];
        u8 pal2 = pal_tbl[off2];
        if (pal1 >= 10u) pal1 = 0u;
        if (pal2 >= 10u) pal2 = 0u;
        HW_SCR1_MAP[dst_row + (u16)(col + 0u)] = empty;
        HW_SCR1_MAP[dst_row + (u16)(col + 1u)] = SCR_ENTRY((u16)(obj_base + off1), pal1, 0u, 0u);
        HW_SCR1_MAP[dst_row + (u16)(col + 2u)] = SCR_ENTRY((u16)(obj_base + off2), pal2, 0u, 0u);
        HW_SCR1_MAP[dst_row + (u16)(col + 3u)] = empty;
    }
}

static void mg_clear_card_scr1(u8 col, u8 row) {
    u8 r;
    u8 c;
    u16 empty = SCR_ENTRY(TCG_VRAM_EMPTY_TILE, 0u, 0u, 0u);
    for (r = 0u; r < 4u; ++r) {
        u16 dst_row = (u16)((u16)(row + r) << 5);
        for (c = 0u; c < 4u; ++c) {
            HW_SCR1_MAP[dst_row + (u16)(col + c)] = empty;
        }
    }
}

static u8 s_mg_pause_col;
static u8 s_mg_pause_row;

static void mg_clear_pause_dialog_scr1(void) {
    u8 r;
    u8 c;
    u16 empty = SCR_ENTRY(TCG_VRAM_EMPTY_TILE, 0u, 0u, 0u);
    for (r = 0u; r < 6u; ++r) {
        u16 dst_row = (u16)(((u16)((s_mg_pause_row + r) & 31u)) << 5);
        for (c = 0u; c < 14u; ++c) {
            HW_SCR1_MAP[dst_row + (u16)((s_mg_pause_col + c) & 31u)] = empty;
        }
    }
}

/* Crisp opaque Midnight-Navy Pause dialog matching Garden OPTION menu (CONTINUE / QUIT) */
static void mg_draw_pause_dialog_scr1(const TcgNgpcCamera *cam, s8 cursor, s8 blink) {
    u8 scr_x = tcg_ngpc_camera_bg_ofs_x(cam, 0u);
    u8 scr_y = tcg_ngpc_camera_bg_ofs_y(cam, 0u);
    u8 base_col = (u8)(((scr_x >> 3) + 3u) & 31u);
    u8 base_row = (u8)(((scr_y >> 3) + 6u) & 31u);
    u8 r;
    u8 c;
    u8 pal_cont = (cursor == 0) ? 15u : 13u;
    u8 pal_quit = (cursor != 0) ? 15u : 13u;
    u8 show_arr = (blink <= 40) ? 1u : 0u;

    s_mg_pause_col = base_col;
    s_mg_pause_row = base_row;

    for (r = 0u; r < 6u; ++r) {
        u16 dst_row = (u16)(((u16)((base_row + r) & 31u)) << 5);
        for (c = 0u; c < 14u; ++c) {
            u16 vt = (r == 0u || r == 5u || c == 0u || c == 13u)
                         ? TCG_VRAM_MG_SOLID_BDR
                         : TCG_VRAM_MG_SOLID_FILL;
            HW_SCR1_MAP[dst_row + (u16)((base_col + c) & 31u)] = SCR_ENTRY(vt, 15u, 0u, 0u);
        }
    }

    /* Row 2: "> CONTINUE" */
    {
        u16 dst_row = (u16)(((u16)((base_row + 2u) & 31u)) << 5);
        if (cursor == 0 && show_arr != 0u) {
            HW_SCR1_MAP[dst_row + (u16)((base_col + 2u) & 31u)] =
                SCR_ENTRY(TCG_VRAM_MG_PAUSE_ARROW, 15u, 0u, 0u);
        }
        for (c = 0u; c < 8u; ++c) {
            HW_SCR1_MAP[dst_row + (u16)((base_col + 4u + c) & 31u)] =
                SCR_ENTRY((u16)(TCG_VRAM_MG_PAUSE_CONT_BASE + (u16)c), pal_cont, 0u, 0u);
        }
    }

    /* Row 3: "> QUIT" */
    {
        u16 dst_row = (u16)(((u16)((base_row + 3u) & 31u)) << 5);
        if (cursor != 0 && show_arr != 0u) {
            HW_SCR1_MAP[dst_row + (u16)((base_col + 2u) & 31u)] =
                SCR_ENTRY(TCG_VRAM_MG_PAUSE_ARROW, 15u, 0u, 0u);
        }
        for (c = 0u; c < 4u; ++c) {
            HW_SCR1_MAP[dst_row + (u16)((base_col + 4u + c) & 31u)] =
                SCR_ENTRY((u16)(TCG_VRAM_MG_PAUSE_QUIT_BASE + (u16)c), pal_quit, 0u, 0u);
        }
    }
}

/* Tile index in tcg_chao_tiles_a/b (686 tiles) for all 12 retail minigame Chao poses */
static const u16 k_mg_chao_pose_tile[12] = {
    56u,  65u,  74u,   /* 0x00, 0x09, 0x12: front stand/walk */
    659u, 668u, 677u,  /* 0x1B, 0x24, 0x2D: back walk (from mg_shared_obj) */
    83u,  92u,  101u,  /* 0x36, 0x3F, 0x48: side walk */
    245u, 254u, 263u   /* 0x51, 0x5A, 0x63: peek crouch/smile */
};

static void mg_sync_chao_pose(TcgNgpcK2geState *st, u8 is_rps) {
    u16 raw_bt = (u16)(g_tcg_mg.chao_body_tile & 0x03FFl);
    u8 pose_idx = 0u;
    u16 rem = raw_bt;
    u16 tidx;
    u8 want_ball = 0u;

    while (rem >= 9u && pose_idx < 11u) {
        rem = (u16)(rem - 9u);
        pose_idx = (u8)(pose_idx + 1u);
    }
    tidx = k_mg_chao_pose_tile[pose_idx];
    if (tidx != st->chao_pose_tile) {
        if ((u16)(tidx + 9u) <= (u16)TCG_CHAO_SPR_TILE_COUNT) {
            u32 coff = (u32)tidx << 3;
            hw_upload_tiles(TCG_VRAM_MG_CHAO_A_BASE, tcg_chao_tiles_a + coff, 9u);
            hw_upload_tiles(TCG_VRAM_MG_CHAO_B_BASE, tcg_chao_tiles_b + coff, 9u);
            st->chao_pose_tile = tidx;
        }
    }

    if (g_tcg_mg.chao_ball_tile == 0x6Dl) {
        want_ball = 1u;
    } else if (g_tcg_mg.chao_ball_tile == 0x6El) {
        want_ball = 2u;
    }
    if (want_ball != st->loaded_ball_kind) {
        u16 src_b = (want_ball == 0u) ? 2u : ((want_ball == 1u) ? 9u : 10u);
        u16 dst_b = (is_rps != 0u) ? TCG_VRAM_RPS_BALL_B_BASE : TCG_VRAM_MATCH_BALL_B_BASE;
        hw_upload_tiles(dst_b, tcg_chao_tiles_b + ((u32)src_b << 3), 1u);
        st->loaded_ball_kind = want_ball;
    }
}

static u8 s_mg_banner_col;

static void mg_clear_scr1_rows(u8 start_row, u8 row_count) {
    u16 empty = SCR_ENTRY(TCG_VRAM_EMPTY_TILE, 0u, 0u, 0u);
    u8 r;
    u8 c;
    for (r = 0u; r < row_count; ++r) {
        u8 row = (u8)((start_row + r) & 31u);
        volatile u16 *dst = HW_SCR1_MAP + ((u16)row << 5);
        for (c = 0u; c < 32u; ++c) {
            dst[c] = empty;
        }
    }
}

/* Draw retail GAME OVER (kind==1, pal 10) or CLEAR (kind==2, pal 11) cleanly on SCR1 */
static void mg_draw_result_banner_scr1(const TcgNgpcCamera *cam, u8 kind) {
    u8 scr_x = tcg_ngpc_camera_bg_ofs_x(cam, 0u);
    u8 view_col = (u8)((scr_x >> 3) & 31u);
    u16 start_t = (kind == 2u) ? 0x0045u : 0x0009u;
    u8 cols = (kind == 2u) ? 13u : 20u;
    u8 pal = (kind == 2u) ? 11u : 10u;
    u8 col_off = (kind == 2u) ? 3u : 0u;
    u8 r;
    u8 c;

    s_mg_banner_col = view_col;

    /* Clear all 4 tile rows (8..11) across SCR1 so no card slice peeks below */
    mg_clear_scr1_rows(8u, 4u);

    for (r = 0u; r < 3u; ++r) {
        volatile u16 *dst = HW_SCR1_MAP + ((u16)(8u + r) << 5);
        u16 row_t = (u16)(start_t + (u16)r * (u16)cols);
        for (c = 0u; c < cols; ++c) {
            u16 gt = (u16)(row_t + (u16)c);
            if (gt < (u16)TCG_MG_SHARED_BG_TILE_COUNT) {
                dst[(u16)((view_col + col_off + c) & 31u)] = SCR_ENTRY(gt, pal, 0u, 0u);
            }
        }
    }
}

static u8 emit_match_card_32x32(u8 oam_idx, u16 tile_off, s16 sx, s16 sy, u8 narrow) {
    u8 r;
    u8 c;
    u8 c0 = (narrow != 0u) ? 1u : 0u;
    u8 c1 = (narrow != 0u) ? 3u : 4u;
    if (sx <= -32 || sx >= 160 || sy <= -32 || sy >= 152) {
        return oam_idx;
    }
    for (r = 0u; r < 4u; ++r) {
        for (c = c0; c < c1; ++c) {
            u16 off = (u16)(tile_off + (u16)(r * 4u + c));
            u8 pal = (u8)(4u + tcg_match_obj_tile_pal_idx[off]);
            oam_idx = hw_emit_spr(
                oam_idx,
                (u16)(TCG_VRAM_MATCH_OBJ_BASE + off),
                pal,
                SPR_FRONT,
                (s16)(sx + (s16)((u16)c * 8u)),
                (s16)(sy + (s16)((u16)r * 8u))
            );
        }
    }
    return oam_idx;
}
#endif

#if TCG_K2GE_HW
static void match_mark_all_cards_dirty(void) {
    u8 i;
    for (i = 0u; i < 30u; ++i) {
        s_match_drawn_cards[i] = 0xFEu;
    }
}

static void match_draw_peek_bar_scr1(u8 base_col, u8 base_row, u8 rings, u8 rem_miss) {
    u16 dst_row = (u16)((u16)(base_row & 31u) << 5);
    u16 gbase = TCG_VRAM_MATCH_HUD_GLYPH_BASE;
    u16 dbase = TCG_VRAM_MATCH_DIGITS_BASE;
    u16 sp = (u16)(gbase + 6u);
    u8 rt;
    u8 ro;
    u8 c;

    s_match_peek_col = (u8)(base_col & 31u);
    s_match_peek_row = (u8)(base_row & 31u);
    s_match_peek_rings = rings;
    s_match_peek_miss = rem_miss;
    u8_to_dec2(rings, &rt, &ro);
    if (rem_miss > 9u) {
        rem_miss = 9u;
    }

    for (c = 0u; c < 20u; ++c) {
        HW_SCR1_MAP[dst_row + (u16)((base_col + c) & 31u)] = SCR_ENTRY(sp, 15u, 0u, 0u);
    }
    /* "   [Ring] XX    MISS X  " (M=4,I=1,S=5,sp=6; Ring icon uses pal 12 gold-on-navy) */
    HW_SCR1_MAP[dst_row + (u16)((base_col + 3u) & 31u)]  = SCR_ENTRY(TCG_VRAM_MG_ICON_RING, 12u, 0u, 0u);
    HW_SCR1_MAP[dst_row + (u16)((base_col + 5u) & 31u)]  = SCR_ENTRY((u16)(dbase + (u16)rt), 15u, 0u, 0u);
    HW_SCR1_MAP[dst_row + (u16)((base_col + 6u) & 31u)]  = SCR_ENTRY((u16)(dbase + (u16)ro), 15u, 0u, 0u);
    HW_SCR1_MAP[dst_row + (u16)((base_col + 10u) & 31u)] = SCR_ENTRY((u16)(gbase + 4u), 15u, 0u, 0u);
    HW_SCR1_MAP[dst_row + (u16)((base_col + 11u) & 31u)] = SCR_ENTRY((u16)(gbase + 1u), 15u, 0u, 0u);
    HW_SCR1_MAP[dst_row + (u16)((base_col + 12u) & 31u)] = SCR_ENTRY((u16)(gbase + 5u), 15u, 0u, 0u);
    HW_SCR1_MAP[dst_row + (u16)((base_col + 13u) & 31u)] = SCR_ENTRY((u16)(gbase + 5u), 15u, 0u, 0u);
    HW_SCR1_MAP[dst_row + (u16)((base_col + 15u) & 31u)] = SCR_ENTRY((u16)(dbase + (u16)rem_miss), 15u, 0u, 0u);
}

static void match_clear_peek_bar_scr1(void) {
    u16 dst_row = (u16)((u16)s_match_peek_row << 5);
    u16 empty = SCR_ENTRY(TCG_VRAM_EMPTY_TILE, 0u, 0u, 0u);
    u8 c;
    for (c = 0u; c < 20u; ++c) {
        HW_SCR1_MAP[dst_row + (u16)((s_match_peek_col + c) & 31u)] = empty;
    }
    match_mark_all_cards_dirty();
}
#endif

static u8 render_match_frame(
    TcgNgpcK2geState *st,
    const TcgCoreState *core,
    const TcgNgpcCamera *cam,
    u32 *h_io
) {
    const TcgMatchState *m = &g_tcg_mg.u.match;
    u8 oam_idx = 0u;
    s16 hx;
    s16 hy;
    s16 cx;
    s16 cy;
    (void)core;

#if TCG_K2GE_HW
    {
        u8 rings_now = (u8)g_tcg_mg.ring_shown;
        u8 rem_miss = (m->mistakes >= 3l) ? 0u : (u8)(3l - m->mistakes);

        if (m->paused != 0) {
            u8 blink_half = (g_tcg_mg.pause_blink > 29) ? 1u : 0u;
            u8 pcur = (u8)g_tcg_mg.pause_cursor;
            if (st->mg_pause_drawn == 0u ||
                pcur != s_mg_pause_last_cur ||
                blink_half != s_mg_pause_last_blink) {
                u8 pcol = (u8)((tcg_ngpc_camera_bg_ofs_x(cam, 0u) >> 3) & 31u);
                u8 prow = (u8)((tcg_ngpc_camera_bg_ofs_y(cam, 0u) >> 3) & 31u);
                mg_draw_pause_dialog_scr1(cam, g_tcg_mg.pause_cursor, g_tcg_mg.pause_blink);
                match_draw_peek_bar_scr1(pcol, prow, rings_now, rem_miss);
                st->mg_pause_drawn = 1u;
                st->match_peek_drawn = 1u;
                s_mg_pause_last_cur = pcur;
                s_mg_pause_last_blink = blink_half;
            }
            TCG_HASH_MIX(*h_io, (u32)pcur | 0x8000ul);
            return oam_idx;
        } else if (st->mg_pause_drawn != 0u) {
            mg_clear_pause_dialog_scr1();
            if (st->match_peek_drawn != 0u && st->match_peek == 0u) {
                match_clear_peek_bar_scr1();
                st->match_peek_drawn = 0u;
            } else {
                match_mark_all_cards_dirty();
            }
            st->mg_pause_drawn = 0u;
            s_mg_pause_last_cur = 0xFFu;
            s_mg_pause_last_blink = 0xFFu;
        }

        /* Auto-show top HUD bar during mismatch feedback (turn_state == 3) or hold-B peek */
        {
            u8 want_hud = st->match_peek;
            u8 hud_miss = rem_miss;
            if (m->phase == 6l && m->turn_state == 3l) {
                want_hud = 1u;
                if (m->timer < 20l || (m->timer >= 40l && m->timer < 60l) || m->timer >= 80l) {
                    hud_miss = (rem_miss > 0u) ? (u8)(rem_miss - 1u) : 0u;
                }
            }

            /* Release HUD bar before card dirty repaint so covered row restores immediately */
            if (want_hud == 0u && st->match_peek_drawn != 0u) {
                match_clear_peek_bar_scr1();
                st->match_peek_drawn = 0u;
            }

            /* Track persistent GAME OVER / CLEAR banner across drop-in (2/3), wait (4), fade-out (5) */
            if (g_tcg_mg.banner_phase == 2) {
                st->mg_banner_kind = 1u;
            } else if (g_tcg_mg.banner_phase == 3) {
                st->mg_banner_kind = 2u;
            } else if (g_tcg_mg.banner_phase <= 1) {
                st->mg_banner_kind = 0u;
                st->mg_banner_drawn = 0u;
            }

            /* Dirty-tracked card grid on SCR1 with mid-flip horizontal squeeze! */
            {
                const s8 *flat_board = &m->board[0][0];
#ifdef TCG_NGPC_GAMEPLAY_EXT
                const u8 cols_n = 5u;
#else
                const u8 cols_n = 6u;
#endif
                u8 r;
                u8 c;
                s32 go_flip = (m->timer <= 28l) ? m->timer : (58l - m->timer);
                for (r = 0u; r < 5u; ++r) {
        /* Protect banner rows (tile rows 8..11 live inside card row 2) from card overwrites */
        if (st->mg_banner_kind == 0u || r != 2u) {
            for (c = 0u; c < cols_n; ++c) {
                        u8 idx = (u8)((u8)(r * cols_n) + c);
                        s8 card_id = flat_board[idx];
                        u8 want_code = 0xFFu;

                        if (m->phase == 5l && m->push_card >= 0 && m->push_card == card_id && m->push_timer > 0) {
                            /* Sliding card is drawn as smooth 32x32 OAM at (push_x, push_y) */
                            want_code = 0xFFu;
                        } else if (m->phase >= 3l && card_id >= 0) {
                            u8 pair_id = (u8)((u8)card_id >> 1);
                            if ((u16)(16u + (u16)pair_id * 16u + 16u) <= (u16)TCG_MATCH_OBJ_TILE_COUNT) {
                                u8 face_up = 0u;
                                u8 narrow = 0u;
                                if (m->phase == 3l) {
                                    face_up = 1u;
                                } else if (m->phase == 4l) {
                                    u8 ring = 0u;
                                    s32 target_s;
#ifdef TCG_NGPC_GAMEPLAY_EXT
                                    if (r >= 1u && r <= 3u && c >= 1u && c <= 3u) {
                                        ring = (r == 2u && c == 2u) ? 2u : 1u;
                                    }
#else
                                    if (r >= 1u && r <= 3u && c >= 1u && c <= 4u) {
                                        ring = (r == 2u && (c == 2u || c == 3u)) ? 2u : 1u;
                                    }
#endif
                                    target_s = (ring == 2u) ? 2l : ((ring == 1u) ? 4l : 6l);
                                    if (m->sub_state < target_s) {
                                        face_up = 1u;
                                    }
                                    if (m->sub_state == target_s && m->timer >= 8l && m->timer <= 22l) {
                                        narrow = 1u;
                                    }
                                } else if (m->phase == 8l) {
                                    if (go_flip > 14l) face_up = 1u;
                                    if (go_flip >= 8l && go_flip <= 21l) narrow = 1u;
                                } else if (m->picks[0].card_id == card_id && m->picks[0].flip_frame > 0) {
                                    s8 ff = m->picks[0].flip_frame;
                                    if (ff > 14) face_up = 1u;
                                    if (ff >= 8 && ff <= 21) narrow = 1u;
                                } else if (m->picks[1].card_id == card_id && m->picks[1].flip_frame > 0) {
                                    s8 ff = m->picks[1].flip_frame;
                                    if (ff > 14) face_up = 1u;
                                    if (ff >= 8 && ff <= 21) narrow = 1u;
                                } else if (m->phase == 5l && m->push_card == card_id && m->chao_peek_state == 1) {
                                    if (m->timer >= 25l && m->timer <= 165l) face_up = 1u;
                                    if ((m->timer >= 18l && m->timer <= 31l) ||
                                        (m->timer >= 158l && m->timer <= 171l)) {
                                        narrow = 1u;
                                    }
                                }
                                if (face_up != 0u) {
                                    want_code = (narrow != 0u) ? (u8)(0x40u | pair_id) : pair_id;
                                } else {
                                    want_code = (narrow != 0u) ? 0x81u : 0x80u;
                                }
                            }
                        }

                        if (want_code != s_match_drawn_cards[idx]) {
                            u8 tx = (u8)(c * 4u);
                            u8 ty = (u8)(r * 4u);
                            s_match_drawn_cards[idx] = want_code;
                            if (want_code == 0xFFu) {
                                mg_clear_card_scr1(tx, ty);
                            } else if (want_code == 0x80u) {
                                mg_paint_card_scr1(TCG_VRAM_MATCH_OBJ_BASE, tx, ty, 0u, tcg_match_obj_tile_pal_idx);
                            } else if (want_code == 0x81u) {
                                mg_paint_card_narrow_scr1(TCG_VRAM_MATCH_OBJ_BASE, tx, ty, 0u, tcg_match_obj_tile_pal_idx);
                            } else if ((want_code & 0x40u) != 0u) {
                                u16 f_off = (u16)(16u + (u16)(want_code & 0x3Fu) * 16u);
                                mg_paint_card_narrow_scr1(TCG_VRAM_MATCH_OBJ_BASE, tx, ty, f_off, tcg_match_obj_tile_pal_idx);
                            } else {
                                u16 f_off = (u16)(16u + (u16)want_code * 16u);
                                mg_paint_card_scr1(TCG_VRAM_MATCH_OBJ_BASE, tx, ty, f_off, tcg_match_obj_tile_pal_idx);
                            }
                        }
                    }
                    }
                }
            }

            /* Hold-B quick-peek or mismatch-feedback HUD banner at top of viewport */
            if (want_hud != 0u) {
                u8 bcol = (u8)(((u16)cam->cam_x >> 3) & 31u);
                u8 brow = (u8)(((u16)cam->cam_y >> 3) & 31u);
                if (st->match_peek_drawn == 0u ||
                    bcol != s_match_peek_col ||
                    brow != s_match_peek_row ||
                    rings_now != s_match_peek_rings ||
                    hud_miss != s_match_peek_miss) {
                    if (st->match_peek_drawn != 0u && (bcol != s_match_peek_col || brow != s_match_peek_row)) {
                        match_clear_peek_bar_scr1();
                    }
                    match_draw_peek_bar_scr1(bcol, brow, rings_now, hud_miss);
                    st->match_peek_drawn = 1u;
                }
            }
        }

        if (rings_now != s_match_last_rings) {
            s_match_last_rings = rings_now;
            mg_draw_u8_scr1(TCG_VRAM_MATCH_DIGITS_BASE, 6u, 26u, rings_now);
        }

        if (st->mg_banner_kind != 0u) {
            if (st->mg_banner_drawn == 0u) {
                mg_draw_result_banner_scr1(cam, st->mg_banner_kind);
                st->mg_banner_drawn = 1u;
            }
            s_sh_scr_x = (u8)((s_mg_banner_col << 3) - ((s_mg_banner_col > 0u) ? 1u : 0u));
            return oam_idx;
        }
        mg_sync_chao_pose(st, 0u);
    }
#else
    (void)st;
#endif

    /* Hand cursor (SPR_FRONT, hidden during card resolve turn_state >= 2 like retail!) */
    if (m->phase == 6l && m->turn_state < 2l) {
#if TCG_K2GE_HW
        u8 want_hf = (m->cursor_pressed != 0) ? 2u : 0u;
        if (want_hf != st->loaded_hand_frame) {
            u32 hoff = (u32)want_hf << 5;
            hw_upload_tiles(TCG_VRAM_MG_HAND_A_BASE, tcg_hand_tiles_a + hoff, 4u);
            hw_upload_tiles(TCG_VRAM_MG_HAND_B_BASE, tcg_hand_tiles_b + hoff, 4u);
            st->loaded_hand_frame = want_hf;
        }
#endif
        hx = tcg_ngpc_camera_world_to_screen_x(cam, (s16)(m->cursor_x - 3));
        hy = tcg_ngpc_camera_world_to_screen_y(cam, (s16)(m->cursor_y + 11));
        oam_idx = emit_2layer_16x16(
            oam_idx,
            TCG_VRAM_MG_HAND_A_BASE, TCG_SPR_PAL_HAND_A,
            TCG_VRAM_MG_HAND_B_BASE, TCG_SPR_PAL_HAND_B,
            hx, hy, SPR_FRONT
        );
        TCG_HASH_MIX(*h_io, ((u32)(u16)hx) | (((u32)(u16)hy) << 16));
    }

#if TCG_K2GE_HW
    /* Matched pair floating ring scores (+1/+3/+5) in turn_state 5 (pop) & 6 (fly up) */
    if (m->phase == 6l && (m->turn_state == 5l || m->turn_state == 6l)) {
        u8 pi;
        for (pi = 0u; pi < 2u; ++pi) {
            s16 sx0 = (s16)(((s16)m->picks[pi].col << 5) + 12);
            s16 sy0 = (s16)(((s16)m->picks[pi].row << 5) + 12);
            s16 wx = sx0;
            s16 wy = sy0;
            u8 sc = (m->picks[pi].score >= 0 && m->picks[pi].score <= 9) ? (u8)m->picks[pi].score : 1u;
            if (m->turn_state == 6l) {
                s16 t = (s16)m->timer;
                s16 tx = (pi == 0u) ? 148 : 136;
                if (t > 20) t = 20;
                wx = (s16)(sx0 + (((tx - sx0) * t) / 20));
                wy = (s16)(sy0 + (((8 - sy0) * t) / 20));
            }
            oam_idx = hw_emit_spr(
                oam_idx,
                (u16)(TCG_VRAM_MATCH_DIGITS_BASE + (u16)sc),
                TCG_SPR_PAL_HAND_B,
                SPR_FRONT,
                tcg_ngpc_camera_world_to_screen_x(cam, wx),
                tcg_ngpc_camera_world_to_screen_y(cam, wy)
            );
        }
    }
#endif

    /* Chao sprite + Yellow Emotiball strictly during phase 5 (walking/peeking); clears cleanly on exit! */
    if (m->phase == 5l && m->chao_y > -20 && m->chao_y < 164 && m->chao_x > -24 && m->chao_x < 192) {
        u8 cflip = (g_tcg_mg.chao_flip != 0l) ? 1u : 0u;
        cx = tcg_ngpc_camera_world_to_screen_x(cam, (s16)(m->chao_x - 12));
        cy = tcg_ngpc_camera_world_to_screen_y(cam, (s16)(m->chao_y - 23));
#if TCG_K2GE_HW
        oam_idx = hw_emit_spr(
            oam_idx, TCG_VRAM_MATCH_BALL_B_BASE, TCG_SPR_PAL_CHAO_B, SPR_FRONT,
            (s16)(cx + 8), (s16)(cy - 8)
        );
#endif
        oam_idx = emit_2layer_24x24(
            oam_idx,
            TCG_VRAM_MG_CHAO_A_BASE, TCG_SPR_PAL_CHAO_A,
            TCG_VRAM_MG_CHAO_B_BASE, TCG_SPR_PAL_CHAO_B,
            cx, cy, SPR_FRONT, cflip
        );
        TCG_HASH_MIX(*h_io, ((u32)(u16)cx) | (((u32)(u16)cy) << 16));
    }

#if TCG_K2GE_HW
    /* Phase 5 Chao pushed card smooth OAM slide (drawn behind Chao!) */
    if (m->phase == 5l && m->push_card >= 0 && m->push_timer > 0) {
        s16 px = tcg_ngpc_camera_world_to_screen_x(cam, m->push_x);
        s16 py = tcg_ngpc_camera_world_to_screen_y(cam, m->push_y);
        oam_idx = emit_match_card_32x32(oam_idx, 0u, px, py, 0u);
    }
#endif
    return oam_idx;
}

static u8 emit_rps_sprite_16x16(
    u8 oam_idx,
    u16 src_tile_off,
    s16 sx,
    s16 sy,
    u8 prio
) {
#if TCG_K2GE_HW
    u8 r;
    u8 c;
    if (sx <= -16 || sx >= 160 || sy <= -16 || sy >= 152) {
        return oam_idx;
    }
    if (sx >= 0 && sx <= 144 && sy >= 0 && sy <= 136 && (u8)(oam_idx + 4u) <= (u8)SPR_MAX) {
        u8 *sp = OAM_SH_DATA + ((u16)oam_idx << 2);
        u8 *pp = s_oam_sh_pal + oam_idx;
        u16 vt = (u16)(TCG_VRAM_RPS_OBJ_BASE + src_tile_off);
        const u8 *pt = tcg_rps_obj_tile_pal_idx + src_tile_off;
        u8 x0 = (u8)sx;
        u8 x1 = (u8)(sx + 8);
        u8 y0 = (u8)sy;
        u8 y1 = (u8)(sy + 8);
        HW_PUT_SPR(sp, pp, (u16)(vt + 0u), (u8)(4u + pt[0]), prio, x0, y0);
        HW_PUT_SPR(sp, pp, (u16)(vt + 1u), (u8)(4u + pt[1]), prio, x1, y0);
        HW_PUT_SPR(sp, pp, (u16)(vt + 2u), (u8)(4u + pt[2]), prio, x0, y1);
        HW_PUT_SPR(sp, pp, (u16)(vt + 3u), (u8)(4u + pt[3]), prio, x1, y1);
        return (u8)(oam_idx + 4u);
    }
    for (r = 0u; r < 2u; ++r) {
        for (c = 0u; c < 2u; ++c) {
            u16 off = (u16)(src_tile_off + (u16)(r * 2u + c));
            u8 pal = (u8)(4u + tcg_rps_obj_tile_pal_idx[off]);
            oam_idx = hw_emit_spr(
                oam_idx,
                (u16)(TCG_VRAM_RPS_OBJ_BASE + off),
                pal,
                prio,
                (s16)(sx + (s16)((u16)c * 8u)),
                (s16)(sy + (s16)((u16)r * 8u))
            );
        }
    }
    return oam_idx;
#else
    (void)src_tile_off; (void)prio;
    if (sx > -16 && sx < 160 && sy > -16 && sy < 152 && (u16)oam_idx + 4u <= (u16)SPR_MAX) {
        return (u8)(oam_idx + 4u);
    }
    return oam_idx;
#endif
}

#if TCG_K2GE_HW
/* Solid opaque Midnight-Navy bar across all 32 SCR1 cols so scrolling shows zero motion */
static void rps_draw_top_hud_scr1(u8 base_row) {
    u16 dst_row = (u16)((u16)(base_row & 31u) << 5);
    u16 fill = SCR_ENTRY(TCG_VRAM_RPS_HUD_GLYPH_BASE, 15u, 0u, 0u);
    u8 c;
    for (c = 0u; c < 32u; ++c) {
        HW_SCR1_MAP[dst_row + (u16)c] = fill;
    }
}

static u8 rps_emit_top_hud_sprites(
    u8 oam_idx,
    u8 timer_sec,
    u8 lives,
    u8 rings,
    u8 alert_mask
) {
    u16 d = TCG_VRAM_RPS_DIGITS_BASE;
    u8 tt;
    u8 to;
    u8 rt;
    u8 ro;
    u8 p_time = ((alert_mask & 1u) != 0u) ? 0u : 15u;
    u8 p_life = ((alert_mask & 2u) != 0u) ? 0u : 15u;

    u8_to_dec2(timer_sec, &tt, &to);
    u8_to_dec2(rings, &rt, &ro);
    if (lives > 9u) {
        lives = 9u;
    }

    oam_idx = hw_emit_spr(oam_idx, TCG_VRAM_MG_ICON_CLOCK, p_time, SPR_FRONT, 16, 0);
    oam_idx = hw_emit_spr(oam_idx, (u16)(d + (u16)tt), p_time, SPR_FRONT, 32, 0);
    oam_idx = hw_emit_spr(oam_idx, (u16)(d + (u16)to), p_time, SPR_FRONT, 40, 0);

    oam_idx = hw_emit_spr(oam_idx, TCG_VRAM_MG_ICON_HEART, 0u, SPR_FRONT, 72, 0);
    oam_idx = hw_emit_spr(oam_idx, (u16)(d + (u16)lives), p_life, SPR_FRONT, 88, 0);

    oam_idx = hw_emit_spr(oam_idx, TCG_VRAM_MG_ICON_RING, 14u, SPR_FRONT, 112, 0);
    oam_idx = hw_emit_spr(oam_idx, (u16)(d + (u16)rt), 15u, SPR_FRONT, 128, 0);
    oam_idx = hw_emit_spr(oam_idx, (u16)(d + (u16)ro), 15u, SPR_FRONT, 136, 0);
    return oam_idx;
}

static u8 emit_1layer_hand_16x16(u8 oam_idx, u16 base_b, u8 pal_b, s16 sx, s16 sy, u8 prio_flags) {
    if (sx <= -16 || sx >= 160 || sy <= -16 || sy >= 152) {
        return oam_idx;
    }
    if (sx >= 0 && sx <= 144 && sy >= 0 && sy <= 136 && (u8)(oam_idx + 4u) <= (u8)SPR_MAX) {
        u8 *sp = OAM_SH_DATA + ((u16)oam_idx << 2);
        u8 *pp = s_oam_sh_pal + oam_idx;
        u8 x0 = (u8)sx;
        u8 x1 = (u8)(sx + 8);
        u8 y0 = (u8)sy;
        u8 y1 = (u8)(sy + 8);
        HW_PUT_SPR(sp, pp, (u16)(base_b + 0u), pal_b, prio_flags, x0, y0);
        HW_PUT_SPR(sp, pp, (u16)(base_b + 1u), pal_b, prio_flags, x1, y0);
        HW_PUT_SPR(sp, pp, (u16)(base_b + 2u), pal_b, prio_flags, x0, y1);
        HW_PUT_SPR(sp, pp, (u16)(base_b + 3u), pal_b, prio_flags, x1, y1);
        return (u8)(oam_idx + 4u);
    }
    oam_idx = hw_emit_spr(oam_idx, (u16)(base_b + 0u), pal_b, prio_flags, sx, sy);
    oam_idx = hw_emit_spr(oam_idx, (u16)(base_b + 1u), pal_b, prio_flags, (s16)(sx + 8), sy);
    oam_idx = hw_emit_spr(oam_idx, (u16)(base_b + 2u), pal_b, prio_flags, sx, (s16)(sy + 8));
    oam_idx = hw_emit_spr(oam_idx, (u16)(base_b + 3u), pal_b, prio_flags, (s16)(sx + 8), (s16)(sy + 8));
    return oam_idx;
}
#endif

static u8 render_rps_frame(
    TcgNgpcK2geState *st,
    const TcgCoreState *core,
    const TcgNgpcCamera *cam,
    u32 *h_io
) {
    const TcgRpsState *r = &g_tcg_mg.u.rps;
    u8 oam_idx = 0u;
    u8 i;
    s16 cx;
    s16 cy;
    s16 hx;
    s16 hy;
    (void)core;

#if TCG_K2GE_HW
    {
        u8 hud_col = (u8)(((u16)cam->cam_x >> 3) & 31u);
        u8 hud_row = (u8)(((u16)cam->cam_y >> 3) & 31u);
        u8 tsec = (u8)((r->timer_sec < 0) ? 0 : r->timer_sec);
        u8 lives = (u8)((r->lives_shown < 0) ? 0 : r->lives_shown);
        u8 rings = (u8)g_tcg_mg.ring_shown;
        u8 alert = (u8)((r->light_timer.state != 0 ? 1u : 0u) |
                        (r->light_lives.state != 0 ? 2u : 0u));

        /* Solid Midnight-Navy top bar across all 32 cols (only redrawn on row change) */
        if (s_rps_hud_dirty != 0u || hud_row != s_rps_hud_row) {
            if (s_rps_hud_row < 20u && s_rps_hud_row != hud_row) {
                u16 old_r = (u16)((u16)s_rps_hud_row << 5);
                u16 empty = SCR_ENTRY(TCG_VRAM_EMPTY_TILE, 0u, 0u, 0u);
                u8 c;
                for (c = 0u; c < 32u; ++c) {
                    HW_SCR1_MAP[old_r + (u16)c] = empty;
                }
            }
            rps_draw_top_hud_scr1(hud_row);
            s_rps_hud_dirty = 0u;
            s_rps_hud_col = hud_col;
            s_rps_hud_row = hud_row;
            s_rps_hud_timer = tsec;
            s_rps_hud_lives = lives;
            s_rps_hud_rings = rings;
            s_rps_hud_alert = alert;
        }

        if (r->paused != 0) {
            u8 blink_half = (g_tcg_mg.pause_blink > 29) ? 1u : 0u;
            u8 pcur = (u8)g_tcg_mg.pause_cursor;
            if (st->mg_pause_drawn == 0u ||
                pcur != s_mg_pause_last_cur ||
                blink_half != s_mg_pause_last_blink) {
                mg_draw_pause_dialog_scr1(cam, g_tcg_mg.pause_cursor, g_tcg_mg.pause_blink);
                st->mg_pause_drawn = 1u;
                s_mg_pause_last_cur = pcur;
                s_mg_pause_last_blink = blink_half;
            }
            TCG_HASH_MIX(*h_io, (u32)pcur | 0x8000ul);
            return oam_idx;
        } else if (st->mg_pause_drawn != 0u) {
            mg_clear_pause_dialog_scr1();
            st->mg_pause_drawn = 0u;
            s_mg_pause_last_cur = 0xFFu;
            s_mg_pause_last_blink = 0xFFu;
            s_rps_hud_dirty = 1u;
            for (i = 0u; i < 3u; ++i) {
                s_rps_drawn_cards[i] = 0xFEu;
            }
        }

        /* Dirty-tracked stationary bottom player cards (state == 0) on SCR1 (0 OAM!) */
        for (i = 0u; i < 3u; ++i) {
            u8 want = 0xFFu;
            if (r->cards[i].state == 0) {
                want = (u8)((r->cards[i].hand >= 0 && r->cards[i].hand < 3) ? r->cards[i].hand : 0);
            }
            if (want != s_rps_drawn_cards[i]) {
                u8 col_tile = (u8)(1u + i * 8u);
                s_rps_drawn_cards[i] = want;
                if (want == 0xFFu) {
                    mg_clear_card_scr1(col_tile, 14u);
                } else {
                    mg_paint_card_scr1(
                        TCG_VRAM_RPS_OBJ_BASE,
                        col_tile,
                        14u,
                        (u16)(80u + (u16)want * 16u),
                        tcg_rps_obj_tile_pal_idx
                    );
                }
            }
        }

        if (g_tcg_mg.banner_phase == 2) {
            st->mg_banner_kind = 1u;
        } else if (g_tcg_mg.banner_phase <= 1) {
            st->mg_banner_kind = 0u;
            st->mg_banner_drawn = 0u;
        }

        if (st->mg_banner_kind != 0u) {
            if (st->mg_banner_drawn == 0u) {
                mg_draw_result_banner_scr1(cam, st->mg_banner_kind);
                st->mg_banner_drawn = 1u;
            }
            s_sh_scr_x = (u8)((s_mg_banner_col << 3) - ((s_mg_banner_col > 0u) ? 1u : 0u));
            return oam_idx;
        }
        mg_sync_chao_pose(st, 1u);
        /* Emit stationary top HUD icons & digits as SPR_FRONT OAM (zero scroll jitter!) */
        oam_idx = rps_emit_top_hud_sprites(oam_idx, tsec, lives, rings, alert);
    }
#else
    (void)st;
#endif

    /* Hand cursor: fingertip (1,13) lands dead-center on selected card (cursor_x+12, 128) */
    hx = tcg_ngpc_camera_world_to_screen_x(cam, (s16)((s16)r->cursor_x + 11));
    hy = tcg_ngpc_camera_world_to_screen_y(cam, 115);
#if TCG_K2GE_HW
    oam_idx = emit_1layer_hand_16x16(
        oam_idx, TCG_VRAM_MG_HAND_B_BASE, TCG_SPR_PAL_HAND_B, hx, hy, SPR_FRONT
    );
#else
    if (hx > -16 && hx < 160 && hy > -16 && hy < 152 && (u16)oam_idx + 4u <= (u16)SPR_MAX) {
        oam_idx = (u8)(oam_idx + 4u);
    }
#endif

    /* Animated Chao + Yellow Emotiball (SPR_FRONT, retail x=chao_x, y=0x2F) */
    {
        u8 cflip = (g_tcg_mg.chao_flip != 0l) ? 1u : 0u;
        cx = tcg_ngpc_camera_world_to_screen_x(cam, (s16)(r->chao_x - 12));
        cy = tcg_ngpc_camera_world_to_screen_y(cam, 24);
#if TCG_K2GE_HW
        oam_idx = hw_emit_spr(
            oam_idx, TCG_VRAM_RPS_BALL_B_BASE, TCG_SPR_PAL_CHAO_B, SPR_FRONT,
            (s16)(cx + 8), (s16)(cy - 8)
        );
#endif
        oam_idx = emit_2layer_24x24(
            oam_idx,
            TCG_VRAM_MG_CHAO_A_BASE, TCG_SPR_PAL_CHAO_A,
            TCG_VRAM_MG_CHAO_B_BASE, TCG_SPR_PAL_CHAO_B,
            cx, cy, SPR_FRONT, cflip
        );
    }

    /* Moving/launched/bouncing/returning/redealing player cards (all 8 states!) */
    for (i = 0u; i < 3u && (u16)oam_idx + 4u <= (u16)SPR_MAX; ++i) {
        s8 cst = r->cards[i].state;
        if (cst != 0 && cst != 9) {
            u8 hand = (u8)((r->cards[i].hand >= 0 && r->cards[i].hand < 3) ? r->cards[i].hand : 0);
            s16 slot_x = (s16)(((s16)i << 6) + 12);
            s16 wx = slot_x;
            s16 wy = r->cards[i].y;
            s16 t = (s16)r->cards[i].timer;
            u8 show = 1u;
            u8 show_burst = 0u;

            if (cst == 2) {
                if (t < 12) show_burst = 1u;
            } else if (cst == 3) {
                /* Flip-back blink before sliding back to deck */
                if ((t & 2) != 0) show = 0u;
            } else if (cst == 4) {
                /* Smooth return slide from (slot_x, c->y) toward right-bottom deck (148, 120) */
                s16 rem = (t < 20) ? (s16)(20 - t) : 0;
                wx = (s16)(148 + (((slot_x - 148) * rem) / 20));
                wy = (s16)(120 + (((r->cards[i].y - 120) * rem) / 20));
            } else if (cst == 5) {
                /* Loss knockback flight */
                wx = r->cards[i].x;
                if (t < 10) show_burst = 1u;
            } else if (cst == 6) {
                /* Retail draw blink: hidden on (timer & 7) < 3 */
                if ((t & 7) < 3) show = 0u;
            } else if (cst == 7) {
                /* Smooth redeal slide from deck (148, 120) into bottom slot (slot_x, 0x74) */
                s16 tt = (t < 20) ? t : 20;
                wx = (s16)(148 + (((slot_x - 148) * tt) / 20));
                wy = (s16)(120 + (((0x74 - 120) * tt) / 20));
            } else if (cst == 8) {
                /* Redeal flip-up at bottom slot (slot_x, 0x74) */
                wy = 0x74;
                if (t < 10 && (t & 2) != 0) show = 0u;
            }

            if (show != 0u) {
                s16 px = tcg_ngpc_camera_world_to_screen_x(cam, (s16)(wx + 8));
                s16 py = tcg_ngpc_camera_world_to_screen_y(cam, (s16)(wy + 8));
                if (show_burst != 0u && (u16)oam_idx + 8u <= (u16)SPR_MAX) {
                    oam_idx = emit_rps_sprite_16x16(oam_idx, 152u, px, py, SPR_FRONT);
                }
                oam_idx = emit_rps_sprite_16x16(
                    oam_idx,
                    (u16)(140u + (u16)hand * 4u),
                    px, py, SPR_FRONT
                );
                TCG_HASH_MIX(*h_io, ((u32)(u16)px) | (((u32)(u16)py) << 16));
            }
        }
    }

    /* All up to 10 conveyor enemies via 16x16 bordered sprites (4 OAM each -> zero overflow!) */
    for (i = 0u; i < 10u && (u16)oam_idx + 4u <= (u16)SPR_MAX; ++i) {
        s8 est = r->enemies[i].state;
        if (est != 4 && r->enemies[i].path_pos >= 0) {
            u8 skip_e = (est == 3 && (r->enemies[i].timer & 7) < 3) ? 1u : 0u;
            if (skip_e == 0u) {
                u8 hand = (u8)((r->enemies[i].hand >= 0 && r->enemies[i].hand < 3) ? r->enemies[i].hand : 0);
                s16 ex = tcg_ngpc_camera_world_to_screen_x(cam, (s16)(r->enemies[i].x + 8));
                s16 ey = tcg_ngpc_camera_world_to_screen_y(cam, (s16)(r->enemies[i].y + 8));
                if ((est == 2 || est == 3) && r->enemies[i].timer < 10 &&
                    (u16)oam_idx + 8u <= (u16)SPR_MAX) {
                    oam_idx = emit_rps_sprite_16x16(oam_idx, 152u, ex, ey, SPR_FRONT);
                }
                oam_idx = emit_rps_sprite_16x16(
                    oam_idx,
                    (u16)(128u + (u16)hand * 4u),
                    ex, ey, SPR_MID
                );
            }
        }
    }

    TCG_HASH_MIX(*h_io, ((u32)(u16)cx) | (((u32)(u16)hx) << 16));
    return oam_idx;
}

static u8 emit_2layer_24x24_masked(
    u8 oam_idx,
    u16 base_a,
    u8 pal_a,
    u16 mask_a,
    u16 base_b,
    u8 pal_b,
    u16 mask_b,
    s16 sx,
    s16 sy,
    u8 prio_flags,
    u8 hflip
) {
#if TCG_K2GE_HW
    static const u16 k_bit9[9] = { 1u, 2u, 4u, 8u, 16u, 32u, 64u, 128u, 256u };
    u8 fl = (hflip != 0u) ? (u8)(prio_flags | SPR_HFLIP) : prio_flags;
    u8 r;
    if (sx <= -24 || sx >= 160 || sy <= -24 || sy >= 152) {
        return oam_idx;
    }
    if (sx >= 0 && sx <= 136 && sy >= 0 && sy <= 128 && (u8)(oam_idx + 18u) <= (u8)SPR_MAX &&
        (s_shop_clip_x == 0u || (fl & 0x18u) != SPR_MID || sx >= (s16)s_shop_clip_x)) {
        u8 *sp = OAM_SH_DATA + ((u16)oam_idx << 2);
        u8 *pp = s_oam_sh_pal + oam_idx;
        u8 x0 = (u8)sx;
        u8 x1 = (u8)(sx + 8);
        u8 x2 = (u8)(sx + 16);
        u8 added = 0u;
        for (r = 0u; r < 3u; ++r) {
            u8 py = (u8)(sy + (s16)((u16)r * 8u));
            u8 i0 = k_chao_24x24_order[(u8)(r * 3u + 0u)];
            u8 i1 = k_chao_24x24_order[(u8)(r * 3u + 1u)];
            u8 i2 = k_chao_24x24_order[(u8)(r * 3u + 2u)];
            if (hflip == 0u) {
                if ((mask_b & k_bit9[i0]) != 0u) { HW_PUT_SPR(sp, pp, (u16)(base_b + (u16)i0), pal_b, fl, x0, py); added = (u8)(added + 1u); }
                if ((mask_b & k_bit9[i1]) != 0u) { HW_PUT_SPR(sp, pp, (u16)(base_b + (u16)i1), pal_b, fl, x1, py); added = (u8)(added + 1u); }
                if ((mask_b & k_bit9[i2]) != 0u) { HW_PUT_SPR(sp, pp, (u16)(base_b + (u16)i2), pal_b, fl, x2, py); added = (u8)(added + 1u); }
            } else {
                if ((mask_b & k_bit9[i2]) != 0u) { HW_PUT_SPR(sp, pp, (u16)(base_b + (u16)i2), pal_b, fl, x0, py); added = (u8)(added + 1u); }
                if ((mask_b & k_bit9[i1]) != 0u) { HW_PUT_SPR(sp, pp, (u16)(base_b + (u16)i1), pal_b, fl, x1, py); added = (u8)(added + 1u); }
                if ((mask_b & k_bit9[i0]) != 0u) { HW_PUT_SPR(sp, pp, (u16)(base_b + (u16)i0), pal_b, fl, x2, py); added = (u8)(added + 1u); }
            }
        }
        for (r = 0u; r < 3u; ++r) {
            u8 py = (u8)(sy + (s16)((u16)r * 8u));
            u8 i0 = k_chao_24x24_order[(u8)(r * 3u + 0u)];
            u8 i1 = k_chao_24x24_order[(u8)(r * 3u + 1u)];
            u8 i2 = k_chao_24x24_order[(u8)(r * 3u + 2u)];
            if (hflip == 0u) {
                if ((mask_a & k_bit9[i0]) != 0u) { HW_PUT_SPR(sp, pp, (u16)(base_a + (u16)i0), pal_a, fl, x0, py); added = (u8)(added + 1u); }
                if ((mask_a & k_bit9[i1]) != 0u) { HW_PUT_SPR(sp, pp, (u16)(base_a + (u16)i1), pal_a, fl, x1, py); added = (u8)(added + 1u); }
                if ((mask_a & k_bit9[i2]) != 0u) { HW_PUT_SPR(sp, pp, (u16)(base_a + (u16)i2), pal_a, fl, x2, py); added = (u8)(added + 1u); }
            } else {
                if ((mask_a & k_bit9[i2]) != 0u) { HW_PUT_SPR(sp, pp, (u16)(base_a + (u16)i2), pal_a, fl, x0, py); added = (u8)(added + 1u); }
                if ((mask_a & k_bit9[i1]) != 0u) { HW_PUT_SPR(sp, pp, (u16)(base_a + (u16)i1), pal_a, fl, x1, py); added = (u8)(added + 1u); }
                if ((mask_a & k_bit9[i0]) != 0u) { HW_PUT_SPR(sp, pp, (u16)(base_a + (u16)i0), pal_a, fl, x2, py); added = (u8)(added + 1u); }
            }
        }
        return (u8)(oam_idx + added);
    }
    for (r = 0u; r < 3u; ++r) {
        s16 py = (s16)(sy + (s16)((u16)r * 8u));
        u8 i0 = k_chao_24x24_order[(u8)(r * 3u + 0u)];
        u8 i1 = k_chao_24x24_order[(u8)(r * 3u + 1u)];
        u8 i2 = k_chao_24x24_order[(u8)(r * 3u + 2u)];
        if (hflip == 0u) {
            if ((mask_b & k_bit9[i0]) != 0u) oam_idx = hw_emit_spr(oam_idx, (u16)(base_b + (u16)i0), pal_b, fl, sx, py);
            if ((mask_b & k_bit9[i1]) != 0u) oam_idx = hw_emit_spr(oam_idx, (u16)(base_b + (u16)i1), pal_b, fl, (s16)(sx + 8), py);
            if ((mask_b & k_bit9[i2]) != 0u) oam_idx = hw_emit_spr(oam_idx, (u16)(base_b + (u16)i2), pal_b, fl, (s16)(sx + 16), py);
        } else {
            if ((mask_b & k_bit9[i2]) != 0u) oam_idx = hw_emit_spr(oam_idx, (u16)(base_b + (u16)i2), pal_b, fl, sx, py);
            if ((mask_b & k_bit9[i1]) != 0u) oam_idx = hw_emit_spr(oam_idx, (u16)(base_b + (u16)i1), pal_b, fl, (s16)(sx + 8), py);
            if ((mask_b & k_bit9[i0]) != 0u) oam_idx = hw_emit_spr(oam_idx, (u16)(base_b + (u16)i0), pal_b, fl, (s16)(sx + 16), py);
        }
    }
    for (r = 0u; r < 3u; ++r) {
        s16 py = (s16)(sy + (s16)((u16)r * 8u));
        u8 i0 = k_chao_24x24_order[(u8)(r * 3u + 0u)];
        u8 i1 = k_chao_24x24_order[(u8)(r * 3u + 1u)];
        u8 i2 = k_chao_24x24_order[(u8)(r * 3u + 2u)];
        if (hflip == 0u) {
            if ((mask_a & k_bit9[i0]) != 0u) oam_idx = hw_emit_spr(oam_idx, (u16)(base_a + (u16)i0), pal_a, fl, sx, py);
            if ((mask_a & k_bit9[i1]) != 0u) oam_idx = hw_emit_spr(oam_idx, (u16)(base_a + (u16)i1), pal_a, fl, (s16)(sx + 8), py);
            if ((mask_a & k_bit9[i2]) != 0u) oam_idx = hw_emit_spr(oam_idx, (u16)(base_a + (u16)i2), pal_a, fl, (s16)(sx + 16), py);
        } else {
            if ((mask_a & k_bit9[i2]) != 0u) oam_idx = hw_emit_spr(oam_idx, (u16)(base_a + (u16)i2), pal_a, fl, sx, py);
            if ((mask_a & k_bit9[i1]) != 0u) oam_idx = hw_emit_spr(oam_idx, (u16)(base_a + (u16)i1), pal_a, fl, (s16)(sx + 8), py);
            if ((mask_a & k_bit9[i0]) != 0u) oam_idx = hw_emit_spr(oam_idx, (u16)(base_a + (u16)i0), pal_a, fl, (s16)(sx + 16), py);
        }
    }
    return oam_idx;
#else
    (void)base_a; (void)pal_a; (void)mask_a; (void)base_b; (void)pal_b; (void)mask_b; (void)prio_flags; (void)hflip;
    if (sx > -24 && sx < 160 && sy > -24 && sy < 152 && (u16)oam_idx + 18u <= (u16)SPR_MAX) {
        return (u8)(oam_idx + 18u);
    }
    return oam_idx;
#endif
}

static u8 emit_garden_chao_sprite(
    TcgNgpcK2geState *st,
    const TcgNgpcCamera *cam,
    const TcgTask *task,
    u8 oam_idx,
    u32 *h_io
) {
    u16 bt = task->base_tile;
    u8 hf = (task->work[1] == 0u) ? 1u : 0u;
    s16 sx;
    s16 sy;

#if TCG_K2GE_HW
    if (bt != st->chao_pose_tile) {
        u16 tile_idx = (u16)(bt - 0x016Cu);
        if ((u16)(tile_idx + 9u) <= (u16)TCG_CHAO_SPR_TILE_COUNT) {
            u32 coff = (u32)tile_idx << 3;
            hw_upload_tiles(TCG_VRAM_CHAO_A_BASE, tcg_chao_tiles_a + coff, 9u);
            hw_upload_tiles(TCG_VRAM_CHAO_B_BASE, tcg_chao_tiles_b + coff, 9u);
            st->chao_pose_tile = bt;
            st->chao_mask_a = compute_9tile_mask(tcg_chao_tiles_a + coff);
            st->chao_mask_b = compute_9tile_mask(tcg_chao_tiles_b + coff);
        }
    }
#else
    (void)st;
    (void)bt;
#endif

    /* Retail EU 0x02018AA0/AC0: dx=-11/-12, dy=-23 */
    sx = K2GE_SX(cam, (s16)(task->x_int - (hf != 0u ? 12 : 11)));
    sy = K2GE_SY(cam, (s16)(task->y_int - 23));
    oam_idx = emit_2layer_24x24_masked(
        oam_idx,
        TCG_VRAM_CHAO_A_BASE, TCG_SPR_PAL_CHAO_A, st->chao_mask_a,
        TCG_VRAM_CHAO_B_BASE, TCG_SPR_PAL_CHAO_B, st->chao_mask_b,
        sx, sy, SPR_MID, hf
    );
    TCG_HASH_MIX(*h_io, ((u32)(u16)sx) | (((u32)(u16)sy) << 16));
    return oam_idx;
}

#if TCG_K2GE_HW
static u8 emit_garden_duck_32x32(
    u8 oam_idx,
    s16 sx,
    s16 sy,
    u8 prio
) {
    static const u8 k_duck_idx[14] = {
        0u, 1u, 2u, 4u, 5u, 6u, 7u, 8u, 9u, 10u, 11u, 13u, 14u, 15u
    };
    static const s8 k_duck_dx[14] = {
        0, 8, 16, 0, 8, 16, 24, 0, 8, 16, 24, 8, 16, 24
    };
    static const s8 k_duck_dy[14] = {
        0, 0, 0, 8, 8, 8, 8, 16, 16, 16, 16, 24, 24, 24
    };
    u8 i;
    if ((u8)(oam_idx + 14u) > (u8)SPR_MAX) {
        return oam_idx;
    }
    if (sx <= -32 || sx >= 160 || sy <= -32 || sy >= 152) {
        return oam_idx;
    }
    if (sx >= 0 && sx <= 128 && sy >= 0 && sy <= 120 &&
        (s_shop_clip_x == 0u || (prio & 0x18u) != SPR_MID || sx >= (s16)s_shop_clip_x)) {
        u8 *sp = OAM_SH_DATA + ((u16)oam_idx << 2);
        u8 *pp = s_oam_sh_pal + oam_idx;
        u8 bx = (u8)sx;
        u8 by = (u8)sy;
        for (i = 0u; i < 14u; ++i) {
            u16 m_off = (u16)(12u + (u16)k_duck_idx[i]);
            u8 p = (u8)(TCG_SPR_PAL_MISC_BASE + tcg_misc_obj_tile_pal_idx[m_off]);
            HW_PUT_SPR(sp, pp, (u16)(TCG_VRAM_MISC_OBJ_BASE + m_off), p, prio,
                       (u8)(bx + (u8)k_duck_dx[i]), (u8)(by + (u8)k_duck_dy[i]));
        }
        return (u8)(oam_idx + 14u);
    }
    for (i = 0u; i < 14u; ++i) {
        u16 m_off = (u16)(12u + (u16)k_duck_idx[i]);
        u8 p = (u8)(TCG_SPR_PAL_MISC_BASE + tcg_misc_obj_tile_pal_idx[m_off]);
        oam_idx = hw_emit_spr(
            oam_idx, (u16)(TCG_VRAM_MISC_OBJ_BASE + m_off), p, prio,
            (s16)(sx + (s16)k_duck_dx[i]), (s16)(sy + (s16)k_duck_dy[i])
        );
    }
    return oam_idx;
}

static u8 emit_garden_tv_24x24(
    u8 oam_idx,
    s16 tx,
    s16 ty,
    const TcgNgpcCamera *cam,
    u8 screen_on,
    u8 prio
) {
    u8 need = (screen_on != 0u) ? 12u : 9u;
    s16 bx = K2GE_SX(cam, (s16)(tx - 12));
    s16 by = K2GE_SY(cam, (s16)(ty - 23));
    if ((u8)(oam_idx + need) > (u8)SPR_MAX) {
        return oam_idx;
    }
    if (bx <= -24 || bx >= 160 || by <= -24 || by >= 152) {
        return oam_idx;
    }
    if (bx >= 0 && bx <= 136 && by >= 0 && by <= 128 &&
        (s_shop_clip_x == 0u || (prio & 0x18u) != SPR_MID || bx >= (s16)s_shop_clip_x)) {
        u8 *sp = OAM_SH_DATA + ((u16)oam_idx << 2);
        u8 *pp = s_oam_sh_pal + oam_idx;
        u8 x0 = (u8)bx;
        u8 x1 = (u8)(bx + 8);
        u8 x2 = (u8)(bx + 16);
        u8 y0 = (u8)by;
        u8 y1 = (u8)(by + 8);
        u8 y2 = (u8)(by + 16);
        /* Animated TV screen emitted first -> in front; skip occluded body tile 31 */
        if (screen_on != 0u) {
            u8 sx0 = (u8)(tx - 6 - cam->cam_x);
            u8 sx1 = (u8)(sx0 + 8u);
            u8 sy0 = (u8)(ty - 20 - cam->cam_y);
            u8 sy1 = (u8)(sy0 + 8u);
            HW_PUT_SPR(sp, pp, (u16)(TCG_VRAM_MISC_OBJ_BASE + 37u), (u8)(TCG_SPR_PAL_MISC_BASE + tcg_misc_obj_tile_pal_idx[37]), prio, sx0, sy0);
            HW_PUT_SPR(sp, pp, (u16)(TCG_VRAM_MISC_OBJ_BASE + 38u), (u8)(TCG_SPR_PAL_MISC_BASE + tcg_misc_obj_tile_pal_idx[38]), prio, sx1, sy0);
            HW_PUT_SPR(sp, pp, (u16)(TCG_VRAM_MISC_OBJ_BASE + 39u), (u8)(TCG_SPR_PAL_MISC_BASE + tcg_misc_obj_tile_pal_idx[39]), prio, sx0, sy1);
            HW_PUT_SPR(sp, pp, (u16)(TCG_VRAM_MISC_OBJ_BASE + 40u), (u8)(TCG_SPR_PAL_MISC_BASE + tcg_misc_obj_tile_pal_idx[40]), prio, sx1, sy1);
        }
        HW_PUT_SPR(sp, pp, (u16)(TCG_VRAM_MISC_OBJ_BASE + 28u), (u8)(TCG_SPR_PAL_MISC_BASE + tcg_misc_obj_tile_pal_idx[28]), prio, x0, y0);
        HW_PUT_SPR(sp, pp, (u16)(TCG_VRAM_MISC_OBJ_BASE + 29u), (u8)(TCG_SPR_PAL_MISC_BASE + tcg_misc_obj_tile_pal_idx[29]), prio, x1, y0);
        HW_PUT_SPR(sp, pp, (u16)(TCG_VRAM_MISC_OBJ_BASE + 30u), (u8)(TCG_SPR_PAL_MISC_BASE + tcg_misc_obj_tile_pal_idx[30]), prio, x0, y1);
        if (screen_on == 0u) {
            HW_PUT_SPR(sp, pp, (u16)(TCG_VRAM_MISC_OBJ_BASE + 31u), (u8)(TCG_SPR_PAL_MISC_BASE + tcg_misc_obj_tile_pal_idx[31]), prio, x1, y1);
        }
        HW_PUT_SPR(sp, pp, (u16)(TCG_VRAM_MISC_OBJ_BASE + 32u), (u8)(TCG_SPR_PAL_MISC_BASE + tcg_misc_obj_tile_pal_idx[32]), prio, x2, y0);
        HW_PUT_SPR(sp, pp, (u16)(TCG_VRAM_MISC_OBJ_BASE + 33u), (u8)(TCG_SPR_PAL_MISC_BASE + tcg_misc_obj_tile_pal_idx[33]), prio, x2, y1);
        HW_PUT_SPR(sp, pp, (u16)(TCG_VRAM_MISC_OBJ_BASE + 34u), (u8)(TCG_SPR_PAL_MISC_BASE + tcg_misc_obj_tile_pal_idx[34]), prio, x0, y2);
        HW_PUT_SPR(sp, pp, (u16)(TCG_VRAM_MISC_OBJ_BASE + 35u), (u8)(TCG_SPR_PAL_MISC_BASE + tcg_misc_obj_tile_pal_idx[35]), prio, x1, y2);
        HW_PUT_SPR(sp, pp, (u16)(TCG_VRAM_MISC_OBJ_BASE + 36u), (u8)(TCG_SPR_PAL_MISC_BASE + tcg_misc_obj_tile_pal_idx[36]), prio, x2, y2);
        return (u8)(oam_idx + need);
    }
    if (screen_on != 0u) {
        s16 sx = K2GE_SX(cam, (s16)(tx - 6));
        s16 sy = K2GE_SY(cam, (s16)(ty - 20));
        oam_idx = emit_1layer_16x16_palmap(
            oam_idx, TCG_VRAM_MISC_OBJ_BASE, 37u,
            tcg_misc_obj_tile_pal_idx, TCG_SPR_PAL_MISC_BASE, sx, sy, prio
        );
    }
    oam_idx = hw_emit_spr(oam_idx, (u16)(TCG_VRAM_MISC_OBJ_BASE + 28u), (u8)(TCG_SPR_PAL_MISC_BASE + tcg_misc_obj_tile_pal_idx[28]), prio, bx, by);
    oam_idx = hw_emit_spr(oam_idx, (u16)(TCG_VRAM_MISC_OBJ_BASE + 29u), (u8)(TCG_SPR_PAL_MISC_BASE + tcg_misc_obj_tile_pal_idx[29]), prio, (s16)(bx + 8), by);
    oam_idx = hw_emit_spr(oam_idx, (u16)(TCG_VRAM_MISC_OBJ_BASE + 30u), (u8)(TCG_SPR_PAL_MISC_BASE + tcg_misc_obj_tile_pal_idx[30]), prio, bx, (s16)(by + 8));
    if (screen_on == 0u) {
        oam_idx = hw_emit_spr(oam_idx, (u16)(TCG_VRAM_MISC_OBJ_BASE + 31u), (u8)(TCG_SPR_PAL_MISC_BASE + tcg_misc_obj_tile_pal_idx[31]), prio, (s16)(bx + 8), (s16)(by + 8));
    }
    oam_idx = hw_emit_spr(oam_idx, (u16)(TCG_VRAM_MISC_OBJ_BASE + 32u), (u8)(TCG_SPR_PAL_MISC_BASE + tcg_misc_obj_tile_pal_idx[32]), prio, (s16)(bx + 16), by);
    oam_idx = hw_emit_spr(oam_idx, (u16)(TCG_VRAM_MISC_OBJ_BASE + 33u), (u8)(TCG_SPR_PAL_MISC_BASE + tcg_misc_obj_tile_pal_idx[33]), prio, (s16)(bx + 16), (s16)(by + 8));
    oam_idx = hw_emit_spr(oam_idx, (u16)(TCG_VRAM_MISC_OBJ_BASE + 34u), (u8)(TCG_SPR_PAL_MISC_BASE + tcg_misc_obj_tile_pal_idx[34]), prio, bx, (s16)(by + 16));
    oam_idx = hw_emit_spr(oam_idx, (u16)(TCG_VRAM_MISC_OBJ_BASE + 35u), (u8)(TCG_SPR_PAL_MISC_BASE + tcg_misc_obj_tile_pal_idx[35]), prio, (s16)(bx + 8), (s16)(by + 16));
    oam_idx = hw_emit_spr(oam_idx, (u16)(TCG_VRAM_MISC_OBJ_BASE + 36u), (u8)(TCG_SPR_PAL_MISC_BASE + tcg_misc_obj_tile_pal_idx[36]), prio, (s16)(bx + 16), (s16)(by + 16));
    return oam_idx;
}
#endif

#if TCG_K2GE_HW
static void hw_upload_hand_tiles_merged_to(u16 vram_base, u8 hframe) {
    u32 hoff = ((u32)hframe << 5);
    const u16 *sa = tcg_hand_tiles_a + hoff;
    const u16 *sb = tcg_hand_tiles_b + hoff;
    volatile u16 *dst = HW_TILE_DATA + ((u32)vram_base << 3);
    u8 i;
    for (i = 0u; i < 32u; ++i) {
        u16 wa = sa[i];
        u16 wb = sb[i];
        u16 out = wb;
        u8 sh;
        for (sh = 0u; sh < 16u; sh = (u8)(sh + 2u)) {
            if (((wb >> sh) & 3u) == 0u) {
                u16 pa = (u16)((wa >> sh) & 3u);
                if (pa != 0u) {
                    u16 fill = (pa >= 3u) ? 3u : 2u;
                    out = (u16)(out | (u16)(fill << sh));
                }
            }
        }
        dst[i] = out;
    }
}

static void hw_upload_hand_tiles_merged(u8 hframe) {
    hw_upload_hand_tiles_merged_to(TCG_VRAM_HAND_B_BASE, hframe);
}
#endif

/* Standalone per-task sprite emitter (extracted out of draw_nodes loop for NgpCraft safety) */
static u8 emit_garden_task_sprite(
    TcgNgpcK2geState *st,
    const TcgCoreState *core,
    const TcgNgpcCamera *cam,
    const TcgTask *task,
    u8 oam_idx,
    u8 opt_open,
    u8 hand_1layer,
    u8 *hand_emitted,
    u32 *h_io
) {
    u16 bt = task->base_tile;
    s16 tx = task->x_int;
    s16 ty = task->y_int;
    (void)core;

    if (task->oam_data == 0 && bt < 0x00BCu) {
        return oam_idx;
    }

    if (bt >= 0x00ACu && bt < 0x00BCu) {
        /* Hand Cursor: align fingertip pixel (1,13) onto retail click hotspot (tx-8, ty+8) */
        if (opt_open == 0u) {
            u8 hframe = (u8)((bt - 0x00ACu) >> 2);
            s16 hx = K2GE_SX(cam, (s16)(tx - 9));
            s16 hy = K2GE_SY(cam, (s16)(ty - 5));
#if TCG_K2GE_HW
            if (hframe < 4u && (hframe != st->loaded_hand_frame || hand_1layer != s_hand_merged_mode)) {
                if (hand_1layer != 0u) {
                    hw_upload_hand_tiles_merged(hframe);
                } else {
                    u32 hoff = ((u32)hframe << 5);
                    hw_upload_tiles(TCG_VRAM_HAND_A_BASE, tcg_hand_tiles_a + hoff, 4u);
                    hw_upload_tiles(TCG_VRAM_HAND_B_BASE, tcg_hand_tiles_b + hoff, 4u);
                }
                st->loaded_hand_frame = hframe;
                s_hand_merged_mode = hand_1layer;
            }
            if (hand_1layer != 0u) {
                oam_idx = emit_1layer_hand_16x16(
                    oam_idx, TCG_VRAM_HAND_B_BASE, TCG_SPR_PAL_HAND_B, hx, hy, SPR_FRONT
                );
            } else {
                oam_idx = emit_2layer_16x16(
                    oam_idx,
                    TCG_VRAM_HAND_A_BASE, TCG_SPR_PAL_HAND_A,
                    TCG_VRAM_HAND_B_BASE, TCG_SPR_PAL_HAND_B,
                    hx, hy, SPR_FRONT
                );
            }
#else
            (void)hframe;
            (void)hand_1layer;
            oam_idx = emit_2layer_16x16(
                oam_idx,
                TCG_VRAM_HAND_A_BASE, TCG_SPR_PAL_HAND_A,
                TCG_VRAM_HAND_B_BASE, TCG_SPR_PAL_HAND_B,
                hx, hy, SPR_FRONT
            );
#endif
            *hand_emitted = 1u;
            TCG_HASH_MIX(*h_io, ((u32)(u16)hx) | (((u32)(u16)hy) << 16));
        }
        return oam_idx;
    }

    if (bt >= 0x01A4u && bt < 0x03FAu) {
        return emit_garden_chao_sprite(st, cam, task, oam_idx, h_io);
    }

    if (bt == 0x016Eu) {
        /* Chao Emotion Ball (retail 0x02018AE8..B18) */
#if TCG_K2GE_HW
        const TcgTask *body = &core->tasks[task->param_b];
        u8 emo = (u8)(body->flags & 0x78u);
        u8 kind = 0u;
        u8 tall = 0u;
        u16 src_t = 2u;
        s16 bx = K2GE_SX(cam, tx);
        s16 by;

        if (emo == 0x40u) { kind = 1u; tall = 1u; src_t = 3u; }
        else if (emo == 0x20u) { kind = 2u; tall = 1u; src_t = 5u; }
        else if (emo == 0x10u) { kind = ((core->main.frame_counter & 0x10ul) != 0ul) ? 3u : 4u; src_t = (kind == 3u) ? 7u : 8u; }
        else if (emo == 0x08u) { kind = ((core->main.frame_counter & 0x08ul) != 0ul) ? 5u : 6u; src_t = (kind == 5u) ? 9u : 10u; }

        if ((u8)(oam_idx + (tall != 0u ? 2u : 1u)) > (u8)SPR_MAX) {
            return oam_idx;
        }
        if (kind != st->loaded_ball_kind) {
            u32 boff = (u32)src_t << 3;
            hw_upload_tiles(TCG_VRAM_CHAO_BALL_B_BASE, tcg_chao_tiles_b + boff, (tall != 0u) ? 2u : 1u);
            st->loaded_ball_kind = kind;
        }
        by = K2GE_SY(cam, (s16)(ty - (tall != 0u ? 16 : 8)));
        if (bx >= 0 && bx <= 152 && by >= 0 && by <= 136 &&
            (s_shop_clip_x == 0u || bx >= (s16)s_shop_clip_x)) {
            u8 *sp = OAM_SH_DATA + ((u16)oam_idx << 2);
            u8 *pp = s_oam_sh_pal + oam_idx;
            HW_PUT_SPR(sp, pp, TCG_VRAM_CHAO_BALL_B_BASE, TCG_SPR_PAL_CHAO_B, SPR_MID, (u8)bx, (u8)by);
            oam_idx = (u8)(oam_idx + 1u);
            if (tall != 0u) {
                HW_PUT_SPR(sp, pp, (u16)(TCG_VRAM_CHAO_BALL_B_BASE + 1u), TCG_SPR_PAL_CHAO_B, SPR_MID, (u8)bx, (u8)(by + 8));
                oam_idx = (u8)(oam_idx + 1u);
            }
        } else {
            oam_idx = hw_emit_spr(oam_idx, TCG_VRAM_CHAO_BALL_B_BASE, TCG_SPR_PAL_CHAO_B, SPR_MID, bx, by);
            if (tall != 0u) {
                oam_idx = hw_emit_spr(oam_idx, (u16)(TCG_VRAM_CHAO_BALL_B_BASE + 1u), TCG_SPR_PAL_CHAO_B, SPR_MID, bx, (s16)(by + 8));
            }
        }
#endif
        return oam_idx;
    }

    if (bt == 0x0177u) {
        /* Chao Closed-Eye Blink Overlay (retail 0x02018B20) */
#if TCG_K2GE_HW
        s16 ex = K2GE_SX(cam, tx);
        s16 ey = K2GE_SY(cam, ty);
        if ((u8)(oam_idx + 2u) > (u8)SPR_MAX) {
            return oam_idx;
        }
        if (ex >= 0 && ex <= 144 && ey >= 0 && ey <= 144 &&
            (s_shop_clip_x == 0u || ex >= (s16)s_shop_clip_x)) {
            u8 *sp = OAM_SH_DATA + ((u16)oam_idx << 2);
            u8 *pp = s_oam_sh_pal + oam_idx;
            HW_PUT_SPR(sp, pp, TCG_VRAM_CHAO_EYE_B_BASE, TCG_SPR_PAL_CHAO_B, SPR_MID, (u8)ex, (u8)ey);
            HW_PUT_SPR(sp, pp, (u16)(TCG_VRAM_CHAO_EYE_B_BASE + 1u), TCG_SPR_PAL_CHAO_B, SPR_MID, (u8)(ex + 8), (u8)ey);
            oam_idx = (u8)(oam_idx + 2u);
        } else {
            oam_idx = hw_emit_spr(oam_idx, TCG_VRAM_CHAO_EYE_B_BASE, TCG_SPR_PAL_CHAO_B, SPR_MID, ex, ey);
            oam_idx = hw_emit_spr(oam_idx, (u16)(TCG_VRAM_CHAO_EYE_B_BASE + 1u), TCG_SPR_PAL_CHAO_B, SPR_MID, (s16)(ex + 8), ey);
        }
#endif
        return oam_idx;
    }

    if (bt == 0x016Cu) {
        /* Chao Ground Shadow (retail 0x02018AE0: 16x8, dx=-7, dy=-4; pixels live in Layer A!) */
#if TCG_K2GE_HW
        s16 sx = K2GE_SX(cam, (s16)(tx - 7));
        s16 sy = K2GE_SY(cam, (s16)(ty - 4));
        if ((u8)(oam_idx + 2u) > (u8)SPR_MAX) {
            return oam_idx;
        }
        if (sx >= 0 && sx <= 144 && sy >= 0 && sy <= 144 &&
            (s_shop_clip_x == 0u || sx >= (s16)s_shop_clip_x)) {
            u8 *sp = OAM_SH_DATA + ((u16)oam_idx << 2);
            u8 *pp = s_oam_sh_pal + oam_idx;
            HW_PUT_SPR(sp, pp, TCG_VRAM_CHAO_SHAD_A_BASE, TCG_SPR_PAL_CHAO_A, SPR_MID, (u8)sx, (u8)sy);
            HW_PUT_SPR(sp, pp, (u16)(TCG_VRAM_CHAO_SHAD_A_BASE + 1u), TCG_SPR_PAL_CHAO_A, SPR_MID, (u8)(sx + 8), (u8)sy);
            oam_idx = (u8)(oam_idx + 2u);
        } else {
            oam_idx = hw_emit_spr(oam_idx, TCG_VRAM_CHAO_SHAD_A_BASE, TCG_SPR_PAL_CHAO_A, SPR_MID, sx, sy);
            oam_idx = hw_emit_spr(oam_idx, (u16)(TCG_VRAM_CHAO_SHAD_A_BASE + 1u), TCG_SPR_PAL_CHAO_A, SPR_MID, (s16)(sx + 8), sy);
        }
#endif
        return oam_idx;
    }

    if (bt >= 0x0194u && bt <= 0x01A3u) {
        /* Egg Hatch Shell Pieces (top/bottom half, 16x16, 2-sprite-layer) */
        u8 want_two = (bt >= 0x019Cu) ? 1u : 0u;
        u8 is_bot = (((bt - 0x0194u) & 4u) != 0u) ? 1u : 0u;
        u16 sub_off = (is_bot != 0u) ? 4u : 0u;
        s16 ex = K2GE_SX(cam, (s16)(tx - 8));
        s16 ey = K2GE_SY(cam, (s16)(ty - 15));
#if TCG_K2GE_HW
        if (want_two != st->loaded_shell_twotone) {
            u32 sh_off = (want_two != 0u) ? (48ul << 3) : (40ul << 3);
            hw_upload_tiles(TCG_VRAM_SHELL_A_BASE, tcg_chao_tiles_a + sh_off, 8u);
            hw_upload_tiles(TCG_VRAM_SHELL_B_BASE, tcg_chao_tiles_b + sh_off, 8u);
            st->loaded_shell_twotone = want_two;
        }
#else
        (void)want_two;
#endif
        oam_idx = emit_2layer_16x16(
            oam_idx,
            (u16)(TCG_VRAM_SHELL_A_BASE + sub_off), TCG_SPR_PAL_EGG_A,
            (u16)(TCG_VRAM_SHELL_B_BASE + sub_off), TCG_SPR_PAL_EGG_B,
            ex, ey, SPR_MID
        );
        return oam_idx;
    }

    if (bt >= 0x018Eu && bt <= 0x0193u) {
        /* Weed pull sparkle (8x8) */
#if TCG_K2GE_HW
        s16 sx = K2GE_SX(cam, (s16)(tx - 4));
        s16 sy = K2GE_SY(cam, (s16)(ty - 4));
        oam_idx = hw_emit_spr(
            oam_idx,
            (u16)(TCG_VRAM_SPARKLE_BASE + (bt - 0x018Eu)),
            TCG_SPR_PAL_CHAO_B,
            SPR_FRONT,
            sx, sy
        );
#endif
        return oam_idx;
    }

    if (bt == 0x00D8u || bt == 0x00DCu) {
        /* Egg (retail 0x02018C88: 16x16, dx=-8, dy=-15) */
        s16 ex = K2GE_SX(cam, (s16)(tx - 8));
        s16 ey = K2GE_SY(cam, (s16)(ty - 15));
        u8 want_two = (bt == 0x00DCu) ? 1u : 0u;
#if TCG_K2GE_HW
        if (want_two != st->loaded_egg_twotone) {
            if (want_two != 0u) {
                hw_upload_tiles(TCG_VRAM_EGG_A_BASE, tcg_egg_two_tiles_a, 4u);
                hw_upload_tiles(TCG_VRAM_EGG_B_BASE, tcg_egg_two_tiles_b, 4u);
            } else {
                hw_upload_tiles(TCG_VRAM_EGG_A_BASE, tcg_egg_norm_tiles_a, 4u);
                hw_upload_tiles(TCG_VRAM_EGG_B_BASE, tcg_egg_norm_tiles_b, 4u);
            }
            st->loaded_egg_twotone = want_two;
        }
#else
        (void)want_two;
#endif
        oam_idx = emit_2layer_16x16(
            oam_idx,
            TCG_VRAM_EGG_A_BASE, TCG_SPR_PAL_EGG_A,
            TCG_VRAM_EGG_B_BASE, TCG_SPR_PAL_EGG_B,
            ex, ey,
            (st->shop_drawn_cols > 0u && tx < (s16)((u16)st->shop_drawn_cols * 8u)) ? SPR_FRONT : SPR_MID
        );
        TCG_HASH_MIX(*h_io, ((u32)(u16)ex) | (((u32)(u16)ey) << 16));
        return oam_idx;
    }

    if (bt >= 0x00BCu && bt < 0x00D8u) {
        /* Stationary Shop fruits are painted directly onto SCR1 (0 OAM!) when Shop is open */
        if (st->shop_scr2_pal5_swapped != 0u &&
            (task->attr2_hi & 0x0Fu) == 0x0Cu &&
            tx <= 24) {
            return oam_idx;
        }
        /* Fruits (retail 0x02018C88: 16x16, dx=-8, dy=-15, 5 fruit palettes) */
        {
            u16 f_off = (u16)(bt - 0x00BCu);
            s16 fx = K2GE_SX(cam, (s16)(tx - 8));
            s16 fy = K2GE_SY(cam, (s16)(ty - 15));
            oam_idx = emit_1layer_16x16_palmap(
                oam_idx,
                TCG_VRAM_FRUITS_BASE, f_off,
                tcg_fruits_tile_pal_idx, TCG_SPR_PAL_FRUIT_BASE,
                fx, fy,
                (st->shop_drawn_cols > 0u && tx < (s16)((u16)st->shop_drawn_cols * 8u)) ? SPR_FRONT : SPR_MID
            );
            TCG_HASH_MIX(*h_io, ((u32)(u16)fx) | (((u32)(u16)fy) << 16));
        }
        return oam_idx;
    }

    if (bt == 0x010Du) {
        /* Custom 24x16 NGPC minigame entrance icons are stamped on SCR1 (0 OAM!) */
        return oam_idx;
    }

    if (bt >= 0x00E0u && bt < 0x0115u) {
        u8 prio;
        /* Skip ground weeds/toys occluded behind open Shop panel */
        if (st->shop_drawn_cols > 0u && tx < (s16)((u16)st->shop_drawn_cols * 8u) && bt >= 0x00ECu) {
            return oam_idx;
        }
        /* Active Toys, Weeds, Shop Toy icons (strictly < 0x0115 so GBA shop bg/price tasks are skipped!) */
        prio = (st->shop_drawn_cols > 0u && tx < (s16)((u16)st->shop_drawn_cols * 8u)) ? SPR_FRONT : SPR_MID;
#if TCG_K2GE_HW
        if (bt == 0x00E0u && task->affine_slot == 6u) {
            /* Ground Duck Toy (retail 0x02018CA8: 32x32, dx=-16, dy=-27, 14 non-empty tiles) */
            s16 dx = K2GE_SX(cam, (s16)(tx - 16));
            s16 dy = K2GE_SY(cam, (s16)(ty - 27));
            return emit_garden_duck_32x32(oam_idx, dx, dy, prio);
        }
        if (bt == 0x00E0u && task->affine_slot == 7u) {
            /* Ground TV Toy (retail 0x02018CB0/CB8: 24x24 + animated screen) */
            u8 scr_on = ((core->main.frame_counter & 8ul) == 0ul) ? 1u : 0u;
            return emit_garden_tv_24x24(oam_idx, tx, ty, cam, scr_on, prio);
        }
#endif
        {
            u16 m_off = (u16)(bt - 0x00E0u);
            s16 mx = K2GE_SX(cam, (s16)(tx - 8));
            s16 my = K2GE_SY(cam, (s16)(ty - 15));
            u8 hflip = (bt == 0x00E0u && (task->attr1_hi & 0x10u) != 0u) ? 1u : 0u;
            if (m_off + 4u <= 53u) {
                oam_idx = emit_1layer_16x16_palmap_flip(
                    oam_idx,
                    TCG_VRAM_MISC_OBJ_BASE, m_off,
                    tcg_misc_obj_tile_pal_idx, TCG_SPR_PAL_MISC_BASE,
                    mx, my, prio, hflip
                );
                TCG_HASH_MIX(*h_io, ((u32)(u16)mx) | (((u32)(u16)my) << 16));
            }
        }
        return oam_idx;
    }

    return oam_idx;
}

static u8 emit_garden_draw_list(
    TcgNgpcK2geState *st,
    const TcgCoreState *core,
    const TcgNgpcCamera *cam,
    u8 hide_hand,
    u8 *hand_emitted,
    u32 *h_io
) {
    static u8 s_frt_rot = 0u;
    static u8 s_weed_rot = 0u;
    const TcgTask *tasks = core->tasks;
    const TcgDrawNode *nodes = core->draw_nodes;
    const TcgTask *t1_q[8];
    const TcgTask *t2_toy_q[8];
    const TcgTask *t2_frt_q[12];
    const TcgTask *t3_q[4];
    const TcgTask *t4_q[20];
    u8 t1_cnt = 0u;
    u8 t2_toy_cnt = 0u;
    u8 t2_frt_cnt = 0u;
    u8 t3_cnt = 0u;
    u8 t4_cnt = 0u;
    u8 chao_present = 0u;
    u8 hand_1layer;
    u8 oam_idx = 0u;
    u8 prio;
    u8 i;
    s16 shop_x = (s16)((u16)st->shop_drawn_cols * 8u);

    /* Clip SPR_MID garden sprites behind open Shop fruit icon columns (cols 0..1 = x < 16) */
#if TCG_K2GE_HW
    s_shop_clip_x = (st->shop_drawn_cols >= 7u) ? 16u : 0u;
#endif
    /* Single-pass classification (no while+continue!) */
    for (prio = 0u; prio < TCG_DRAW_PRIO_COUNT; ++prio) {
        u8 node = nodes[prio].next;
        while (node != 0u) {
            u8 task_idx = nodes[node].task_idx;
            const TcgTask *tk = &tasks[task_idx];
            u16 bt = tk->base_tile;
            node = nodes[node].next;
            if (bt >= 0x0115u && bt < 0x016Cu) {
                /* GBA shop panel bg & price labels: rendered on SCR1 */
            } else if (st->shop_scr2_pal5_swapped != 0u &&
                       bt >= 0x00BCu && bt < 0x00D8u &&
                       (tk->attr2_hi & 0x0Fu) == 0x0Cu &&
                       tk->x_int <= 24) {
                /* Stationary Shop fruits: rendered on SCR1 (0 OAM!) */
            } else if (prio == 1u ||
                       (bt >= 0x00ACu && bt < 0x00BCu) ||
                       (bt >= 0x01A4u && bt < 0x03FAu) ||
                       bt == 0x016Eu || bt == 0x0177u ||
                       (bt >= 0x018Eu && bt <= 0x0193u)) {
                if (bt >= 0x01A4u && bt < 0x03FAu) {
                    chao_present = 1u;
                }
                if (t1_cnt < 8u) {
                    t1_q[t1_cnt] = tk;
                    t1_cnt = (u8)(t1_cnt + 1u);
                }
            } else if (bt == 0x00D8u || bt == 0x00DCu ||
                       (bt >= 0x0194u && bt <= 0x01A3u) ||
                       bt == 0x00E0u) {
                if (t2_toy_cnt < 8u) {
                    t2_toy_q[t2_toy_cnt] = tk;
                    t2_toy_cnt = (u8)(t2_toy_cnt + 1u);
                }
            } else if (bt >= 0x00BCu && bt < 0x00D8u) {
                if (t2_frt_cnt < 12u) {
                    t2_frt_q[t2_frt_cnt] = tk;
                    t2_frt_cnt = (u8)(t2_frt_cnt + 1u);
                }
            } else if (bt == 0x016Cu) {
                if (t3_cnt < 4u) {
                    t3_q[t3_cnt] = tk;
                    t3_cnt = (u8)(t3_cnt + 1u);
                }
            } else if (bt >= 0x00E4u && bt < 0x010Du) {
                if (st->shop_drawn_cols == 0u || tk->x_int >= shop_x || bt < 0x00ECu) {
                    s16 mx = K2GE_SX(cam, (s16)(tk->x_int - 8));
                    s16 my = K2GE_SY(cam, (s16)(tk->y_int - 15));
                    if (mx > -16 && mx < 160 && my > -16 && my < 152 && t4_cnt < 20u) {
                        t4_q[t4_cnt] = tk;
                        t4_cnt = (u8)(t4_cnt + 1u);
                    }
                }
            }
        }
    }

    /* Use crisp 1-layer Hand (4 OAM) only in crowded gardens so Chao+3Toys+Egg+Fruits all fit */
    hand_1layer = (chao_present != 0u && (u8)(t2_toy_cnt + t2_frt_cnt) >= 4u) ? 1u : 0u;

    /* Tier 1: Hand Cursor, Held Item, Chao Body, Emotiball, Eye Blink, Sparkles */
    for (i = 0u; i < t1_cnt && oam_idx < (u8)SPR_MAX; ++i) {
        oam_idx = emit_garden_task_sprite(
            st, core, cam, t1_q[i], oam_idx, hide_hand, hand_1layer, hand_emitted, h_io
        );
    }

    /* Tier 2a: Egg, Egg Hatch Shells, and Toys (atomic, never half-sliced) */
    for (i = 0u; i < t2_toy_cnt && oam_idx < (u8)SPR_MAX; ++i) {
        oam_idx = emit_garden_task_sprite(
            st, core, cam, t2_toy_q[i], oam_idx, hide_hand, hand_1layer, hand_emitted, h_io
        );
    }

    /* Tier 2b: Fruits (direct 16x16 emit; wrap-counter round-robin if OAM tight) */
    if (t2_frt_cnt != 0u && (u8)(oam_idx + 4u) <= (u8)SPR_MAX) {
        u8 start = 0u;
        if ((u16)t2_frt_cnt * 4u > (u16)((u8)SPR_MAX - oam_idx)) {
            if (s_frt_rot >= t2_frt_cnt) {
                s_frt_rot = 0u;
            }
            start = s_frt_rot;
            s_frt_rot = (u8)(s_frt_rot + 1u);
            if (s_frt_rot >= t2_frt_cnt) {
                s_frt_rot = 0u;
            }
        }
        for (i = 0u; i < t2_frt_cnt && (u8)(oam_idx + 4u) <= (u8)SPR_MAX; ++i) {
            u8 idx = (u8)(start + i);
            const TcgTask *tk;
            u16 f_off;
            s16 fx;
            s16 fy;
            u8 fprio;
            if (idx >= t2_frt_cnt) {
                idx = (u8)(idx - t2_frt_cnt);
            }
            tk = t2_frt_q[idx];
            f_off = (u16)(tk->base_tile - 0x00BCu);
            fx = K2GE_SX(cam, (s16)(tk->x_int - 8));
            fy = K2GE_SY(cam, (s16)(tk->y_int - 15));
            fprio = (st->shop_drawn_cols > 0u && tk->x_int < shop_x) ? SPR_FRONT : SPR_MID;
            oam_idx = emit_1layer_16x16_palmap_flip(
                oam_idx, TCG_VRAM_FRUITS_BASE, f_off,
                tcg_fruits_tile_pal_idx, TCG_SPR_PAL_FRUIT_BASE,
                fx, fy, fprio, 0u
            );
            TCG_HASH_MIX(*h_io, ((u32)(u16)fx) | (((u32)(u16)fy) << 16));
        }
    }

    /* Tier 3: Chao Shadow and Minigame Entrance Icons */
    for (i = 0u; i < t3_cnt && oam_idx < (u8)SPR_MAX; ++i) {
        oam_idx = emit_garden_task_sprite(
            st, core, cam, t3_q[i], oam_idx, hide_hand, hand_1layer, hand_emitted, h_io
        );
    }

    /* Tier 4: Weeds (direct 16x16 emit; wrap-counter round-robin atomically when OAM < 4*t4_cnt) */
    if (t4_cnt != 0u && (u8)(oam_idx + 4u) <= (u8)SPR_MAX) {
        u8 start = 0u;
        if ((u16)t4_cnt * 4u > (u16)((u8)SPR_MAX - oam_idx)) {
            if (s_weed_rot >= t4_cnt) {
                s_weed_rot = 0u;
            }
            start = s_weed_rot;
            if ((core->main.frame_counter & 1ul) != 0ul) {
                s_weed_rot = (u8)(s_weed_rot + 1u);
                if (s_weed_rot >= t4_cnt) {
                    s_weed_rot = 0u;
                }
            }
        }
        for (i = 0u; i < t4_cnt && (u8)(oam_idx + 4u) <= (u8)SPR_MAX; ++i) {
            u8 idx = (u8)(start + i);
            const TcgTask *tk;
            u16 m_off;
            s16 mx;
            s16 my;
            u8 wprio;
            if (idx >= t4_cnt) {
                idx = (u8)(idx - t4_cnt);
            }
            tk = t4_q[idx];
            m_off = (u16)(tk->base_tile - 0x00E0u);
            if (m_off + 4u <= 53u) {
                mx = K2GE_SX(cam, (s16)(tk->x_int - 8));
                my = K2GE_SY(cam, (s16)(tk->y_int - 15));
                wprio = (st->shop_drawn_cols > 0u && tk->x_int < shop_x) ? SPR_FRONT : SPR_MID;
                oam_idx = emit_1layer_16x16_palmap_flip(
                    oam_idx, TCG_VRAM_MISC_OBJ_BASE, m_off,
                    tcg_misc_obj_tile_pal_idx, TCG_SPR_PAL_MISC_BASE,
                    mx, my, wprio, 0u
                );
                TCG_HASH_MIX(*h_io, ((u32)(u16)mx) | (((u32)(u16)my) << 16));
            }
        }
    }

#if TCG_K2GE_HW
    s_shop_clip_x = 0u;
#endif
    return oam_idx;
}

void tcg_ngpc_k2ge_render_frame(
    TcgNgpcK2geState *st,
    const TcgCoreState *core,
    const TcgNgpcCamera *cam,
    u8 opt_open,
    u8 opt_cursor
) {
    u8 fade;
    u8 to_white;
    u8 oam_idx;
    u8 scr_x;
    u8 scr_y;
    u8 hand_emitted;
    u8 hide_hand;
    u32 h;

    if (st == 0 || core == 0 || cam == 0) {
        return;
    }

    /* 1. Update fade palettes on 2-step cadence (honoring BLDCNT effect bits!) */
    compute_fade_params(st, &fade, &to_white);
    if (fade != st->last_fade_level || to_white != st->last_fade_white) {
        st->last_fade_level = fade;
        st->last_fade_white = to_white;
        apply_palettes(st, fade, to_white);
    }

    /* 2. Stage K2GE SCR2 and SCR1 scroll for atomic VBlank commit */
    scr_x = tcg_ngpc_camera_bg_ofs_x(cam, 0u);
    scr_y = tcg_ngpc_camera_bg_ofs_y(cam, 0u);
#if TCG_K2GE_HW
    s_sh_pending = 0u;
    s_sh_scr_x = scr_x;
    s_sh_scr_y = (st->screen_mode == TCG_CAM_MODE_RENAME) ? (u8)(scr_y + 4u) : scr_y;
#endif

    h = 2166136261ul;
    TCG_HASH_MIX(h, (u32)scr_x | ((u32)scr_y << 8) | ((u32)fade << 16) | ((u32)st->screen_mode << 24));

    /* Dedicated per-frame paths for Rename, Matching, and RPS */
    if (st->screen_mode == TCG_CAM_MODE_RENAME) {
        oam_idx = render_rename_frame(st, core, cam, &h);
#if TCG_K2GE_HW
        if (oam_idx < st->prev_oam_used) {
            hw_hide_oam_range(oam_idx, st->prev_oam_used);
        }
        s_sh_max_oam = (oam_idx > st->prev_oam_used) ? oam_idx : st->prev_oam_used;
        s_sh_pending = 1u;
#endif
        st->prev_oam_used = oam_idx;
        st->oam_used = oam_idx;
        st->frame_render_hash = h;
        return;
    }
    if (st->screen_mode == TCG_CAM_MODE_MATCH) {
        oam_idx = render_match_frame(st, core, cam, &h);
#if TCG_K2GE_HW
        if (oam_idx < st->prev_oam_used) {
            hw_hide_oam_range(oam_idx, st->prev_oam_used);
        }
        s_sh_max_oam = (oam_idx > st->prev_oam_used) ? oam_idx : st->prev_oam_used;
        s_sh_pending = 1u;
#endif
        st->prev_oam_used = oam_idx;
        st->oam_used = oam_idx;
        st->frame_render_hash = h;
        return;
    }
    if (st->screen_mode == TCG_CAM_MODE_RPS) {
        oam_idx = render_rps_frame(st, core, cam, &h);
#if TCG_K2GE_HW
        if (oam_idx < st->prev_oam_used) {
            hw_hide_oam_range(oam_idx, st->prev_oam_used);
        }
        s_sh_max_oam = (oam_idx > st->prev_oam_used) ? oam_idx : st->prev_oam_used;
        s_sh_pending = 1u;
#endif
        st->prev_oam_used = oam_idx;
        st->oam_used = oam_idx;
        st->frame_render_hash = h;
        return;
    }

    /* 3. Draw or clear OPTION menu, B-toggle Stats Card, Shop panel, and Speech bubbles */
    if (opt_open != 0u || st->opt_drawn != 0u) {
        draw_opt_menu_overlay(st, core, cam, opt_open, opt_cursor);
    }
#if TCG_K2GE_HW
    if (st->stats_open != 0u || st->stats_drawn != 0u) {
        draw_stats_card_overlay(st, core, cam, opt_open);
    }
#endif
    if (core->garden.shop_boundary_x > 11 || st->shop_drawn_cols != 0u || st->shop_scr2_pal5_swapped != 0u) {
        draw_shop_panel_overlay(st, core, opt_open);
    }
#if TCG_K2GE_HW
    if (st->speech_active != 0u || st->speech_drawn != 0u) {
        draw_speech_bubble_overlay(st, core, cam, opt_open);
    }
#endif

    /* 4. Direct-to-VRAM 2-pass OAM streaming (Pass 1: critical Hand/Chao/Held; Pass 2: world) */
    hand_emitted = 0u;
    hide_hand = (opt_open != 0u || st->stats_open != 0u) ? 1u : 0u;
    oam_idx = emit_garden_draw_list(st, core, cam, hide_hand, &hand_emitted, &h);

    /* Fallback Hand Cursor if not emitted via draw_nodes */
    if (hide_hand == 0u && hand_emitted == 0u) {
        s16 hx = tcg_ngpc_camera_world_to_screen_x(cam, (s16)(cam->focus_x - 9));
        s16 hy = tcg_ngpc_camera_world_to_screen_y(cam, (s16)(cam->focus_y - 5));
        oam_idx = emit_2layer_16x16(
            oam_idx,
            TCG_VRAM_HAND_A_BASE, TCG_SPR_PAL_HAND_A,
            TCG_VRAM_HAND_B_BASE, TCG_SPR_PAL_HAND_B,
            hx, hy, SPR_FRONT
        );
        TCG_HASH_MIX(h, ((u32)(u16)hx) | (((u32)(u16)hy) << 16));
    }

    /* When no draw-list tasks are active yet, render save-sector Chao / Egg */
    if (core->draw_list_alloc <= TCG_DRAW_PRIO_COUNT) {
        if (core->save_sector[TCG_SAV_OFF_CHAO_STATE] != 0xFFu) {
            s16 cx = tcg_ngpc_camera_world_to_screen_x(
                cam, (s16)((s16)core->save_sector[TCG_SAV_OFF_CHAO_X] - 11)
            );
            s16 cy = tcg_ngpc_camera_world_to_screen_y(
                cam, (s16)((s16)core->save_sector[TCG_SAV_OFF_CHAO_Y] - 23)
            );
            oam_idx = emit_2layer_24x24(
                oam_idx,
                TCG_VRAM_CHAO_A_BASE, TCG_SPR_PAL_CHAO_A,
                TCG_VRAM_CHAO_B_BASE, TCG_SPR_PAL_CHAO_B,
                cx, cy, SPR_MID, 0u
            );
            TCG_HASH_MIX(h, ((u32)(u16)cx) | (((u32)(u16)cy) << 16));
        }
        if (core->save_sector[TCG_SAV_OFF_EGG_STATE] != 0xFFu) {
            s16 ex = tcg_ngpc_camera_world_to_screen_x(
                cam, (s16)((s16)core->save_sector[TCG_SAV_OFF_EGG_X] - 8)
            );
            s16 ey = tcg_ngpc_camera_world_to_screen_y(
                cam, (s16)((s16)core->save_sector[TCG_SAV_OFF_EGG_Y] - 15)
            );
            oam_idx = emit_2layer_16x16(
                oam_idx,
                TCG_VRAM_EGG_A_BASE, TCG_SPR_PAL_EGG_A,
                TCG_VRAM_EGG_B_BASE, TCG_SPR_PAL_EGG_B,
                ex, ey, SPR_MID
            );
            TCG_HASH_MIX(h, ((u32)(u16)ex) | (((u32)(u16)ey) << 16));
        }
    }

#if TCG_K2GE_HW
    if (oam_idx < st->prev_oam_used) {
        hw_hide_oam_range(oam_idx, st->prev_oam_used);
    }
    s_sh_max_oam = (oam_idx > st->prev_oam_used) ? oam_idx : st->prev_oam_used;
    s_sh_pending = 1u;
#endif
    st->prev_oam_used = oam_idx;
    st->oam_used = oam_idx;
    st->frame_render_hash = h;
}
