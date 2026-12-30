#include "k2ge_stream.h"
#include "../hw/ngpc_regs.h"
#include "../core/sn_terrain.h"
#include "../core/sn_math.h"
#include "../core/sn_boss_scr2.h"
#include "../../build/gen_assets/nghz_act1_gfx.h"
#include "../../build/gen_assets/nghz_act1_entities.h"
#include "../../build/gen_assets/zone_parallax_bg.h"
#include "../../build/gen_assets/title_screen_gfx.h"
#include "../../build/gen_assets/sa1_menu_gfx.h"
#include "../../build/gen_assets/sa1_ending_gfx.h"
#include "../../build/gen_assets/boss_xtra_scr1.h"
#include "../../build/gen_assets/boss_scr2_gfx.h"
#include "../../build/gen_assets/cpz_act2_gfx.h"
#include "spr_render.h"

extern void ngpc_copy_words(volatile void *dst, const void *src, sn_u16 word_count);
#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
extern void ngpc_copy_words_xor(volatile void *dst, const void *src, sn_u16 word_count, sn_u16 xor_mask);
extern void ngpc_copy_words_rev_xor(volatile void *dst, const void *src_first, sn_u16 word_count, sn_u16 xor_mask);
#else
static void ngpc_copy_words_xor(volatile void *dst, const void *src, sn_u16 word_count, sn_u16 xor_mask) {
    volatile u16 *d = (volatile u16 *)dst;
    const sn_u16 *s = (const sn_u16 *)src;
    while (word_count--) {
        sn_u16 e = *s++;
        *d++ = (e != 0u) ? (sn_u16)(e ^ xor_mask) : 0u;
    }
}
static void ngpc_copy_words_rev_xor(volatile void *dst, const void *src_first, sn_u16 word_count, sn_u16 xor_mask) {
    volatile u16 *d = (volatile u16 *)dst;
    const sn_u16 *s = (const sn_u16 *)src_first;
    while (word_count--) {
        sn_u16 e = *s--;
        *d++ = (e != 0u) ? (sn_u16)(e ^ xor_mask) : 0u;
    }
}
#endif

/*
 * Offline-colored K2GE FG tile streamer (~520 B RAM, down from ~4.1 KiB):
 *   - Every ROM FG tile is colored offline into VRAM slots 1..255 with zero
 *     conflicts across any 3x3 metatile window (288x288 px > 160x120 screen).
 *   - Eliminates runtime refcounting, free-slot stack, eviction scans, and
 *     trailing-edge release passes.
 *   - Packed u16 metatile words (HV[15:14] | pal[13:10] | rom_tid[9:0]) cut
 *     ROM reads in half and save ~180 KB of ROM across Zones 1-3.
 *   - Inline LDIRW tile upload on miss inside TLCS-900/H ASM (zero C calls).
 */
#define SN_FG_SLOT_END (NGHZ1_FG_CACHE_BASE + NGHZ1_FG_CACHE_SIZE)
/* X-Zone uses only FG VRAM slots 1..100, leaving slots 101..106 for
 * zero-OAM intact IA 104 SmallFallBlock rendering on SCR1 (PAL 7 matches SPR PAL 13)
 * and slots 107..319 (213 tiles) free for z7_xzone SCR2 parallax. */
#define SN_Z7_FALL_VRAM_BASE 101u
#define SN_Z7_FALL_SCR1_PAL  7u

extern void ngpc_k2ge_clear_col(sn_u16 map_x, sn_u16 map_y, sn_u16 rows);
extern void ngpc_k2ge_clear_row(sn_u16 map_x, sn_u16 map_y, sn_u16 cols);
extern void ngpc_k2ge_draw_col_span(sn_u16 map_x, sn_u16 map_y,
                                    const sn_u16 *mt_packed, sn_u16 count);
extern void ngpc_k2ge_draw_row_span(sn_u16 map_x, sn_u16 map_y,
                                    const sn_u16 *mt_packed, sn_u16 count);

static const SnActDesc *s_act;
#if defined(SN_HOST_TEST) || defined(SN_HOST_BUILD) || defined(__GNUC__) || defined(_MSC_VER)
sn_u16        g_k2ge_slot_rom[256];
#else
extern sn_u16 g_k2ge_slot_rom[256];
#endif
const sn_u8  *g_k2ge_rom_to_slot;
const sn_u16 *g_k2ge_rom_tiles;

static sn_s16 s_prev_tx;
static sn_s16 s_prev_ty;
static sn_s16 s_moon_prev_sx;
static sn_u16 s_moon_wrap_acc;
static sn_u8  s_moon_boss_flash_cur;
static sn_u8  s_b3_prev_pipe_rows;
static sn_s16 s_b3_prev_tx;
static sn_s16 s_b3_prev_ty;
static sn_u16 s_z7_prev_omit_lo;
static sn_u16 s_z7_prev_omit_hi;
static sn_u8  s_bg_zone;
static sn_u8  s_bg_mode;
static sn_u8  s_bg_base_x;
static sn_u8  s_bg_span_x;
static sn_u8  s_bg_base_y;
static sn_u8  s_bg_span_y;
static sn_u8  s_bg_sh_x;
static sn_u8  s_bg_sh_y;
static sn_s16 s_bg_mult_x;
static sn_s16 s_bg_mult_y;
static sn_s16 s_bg_min_y;
static sn_s16 s_bg_prev_cx;
static sn_s16 s_bg_prev_cy;
static sn_s16 s_bg_prev_sx;
static sn_s16 s_bg_prev_sy;
sn_u8         g_k2ge_boss_scr2_id;
static sn_u8  s_boss_scr2_frame;
static sn_u8  s_boss_scr2_hflip;
static sn_u8  s_boss_scr2_vflip;
static const SnBossScr2Desc *s_boss_scr2_desc;
static sn_s16 s_boss_scr2_px_w;
static sn_s16 s_boss_scr2_px_h;
static sn_s16 s_boss_scr2_eff_ox;
static sn_s16 s_boss_scr2_eff_oy;

void k2ge_stream_init_moon_boss(void) {
    sn_u16 i;
    sn_u16 ty;
    sn_u16 tx;
    sn_u16 row;

    k2ge_stream_load_parallax(SN_BG_Z7_MOON);
    /* Keep rows 16..23 as continuous lunar surface and clear rows 24..31 to pure black space
     * so vertical camera pan never wraps bright lunar ground onto the upper sky. */
    for (row = 24u; row < SCR_MAP_H; ++row) {
        sn_u16 base = (sn_u16)(row << 5);
        for (i = 0u; i < SCR_MAP_W; ++i) {
            HW_SCR2_MAP[base + i] = 0u;
        }
    }

    HW_PAL_BG[0] = 0x0000u;
    HW_SCR_PRIO  = 0x00u; /* SCR1 Giant Super Egg Robo in front of SCR2 Earth + lunar floor */

    ngpc_copy_words(HW_PAL_SCR1, g_boss_xtra_scr1_pals, BOSS_XTRA_SCR1_PAL_WORDS);
    ngpc_copy_words(HW_TILE_DATA + 8u, g_boss_xtra_scr1_tiles,
                    (sn_u16)(BOSS_XTRA_SCR1_TILE_COUNT << 3));

    k2ge_stream_clear_scr1();
    for (ty = 0u; ty < BOSS_XTRA_SCR1_MAP_H; ++ty) {
        sn_u16 dst_row = (sn_u16)(ty << 5);
        sn_u16 src_row = (sn_u16)(ty * BOSS_XTRA_SCR1_MAP_W);
        for (tx = 0u; tx < BOSS_XTRA_SCR1_MAP_W; ++tx) {
            HW_SCR1_MAP[dst_row + tx] = g_boss_xtra_scr1_map[src_row + tx];
        }
    }

    /* Park SCR1 over transparent empty columns (96..255) until first live boss update */
    HW_SCR1_OFS_X = 96u;
    HW_SCR1_OFS_Y = 0u;
    HW_SCR2_OFS_X = 48u;
    HW_SCR2_OFS_Y = (u8)((sn_u16)(0 - (sn_s16)VIEW_WIN_Y) & 0xFFu);
    s_moon_boss_flash_cur = 0u;
}

void k2ge_stream_update_moon_boss(sn_s16 boss_scr_x, sn_s16 boss_scr_y,
                                  sn_s16 scroll_x, sn_s16 view_y,
                                  sn_u8 hurt_flash, sn_u8 boss_visible) {
    sn_s16 sy2;
    sn_s16 bx_left;
    sn_s16 by_top;
    (void)scroll_x;

    /* SCR2: Earth centered and static in space (matching GBA StageBgUpdate_Zone7Act2)
     * with smooth vertical lunar-horizon tracking behind Super Sonic and Super Egg Robo. */
    sy2 = (sn_s16)(view_y - 150);
    if (sy2 < -32) {
        sy2 = -32;
    } else if (sy2 > 32) {
        sy2 = 32;
    }
    HW_SCR2_OFS_X = 48u;
    HW_SCR2_OFS_Y = (u8)((sn_u16)(sy2 - (sn_s16)VIEW_WIN_Y) & 0xFFu);

    /* SCR1: hardware-scrolled Giant Super Egg Robo (0 OAM sprites, zero wrap artifacts) */
    bx_left = (sn_s16)(boss_scr_x - BOSS_XTRA_SCR1_OX);
    by_top  = (sn_s16)(boss_scr_y - BOSS_XTRA_SCR1_OY);
    if (boss_visible != 0u &&
        bx_left > (0 - BOSS_XTRA_SCR1_PX_W) && bx_left < 160 &&
        by_top  > (0 - BOSS_XTRA_SCR1_PX_H) && by_top  < 120) {
        HW_SCR1_OFS_X = (u8)((sn_u16)(0 - bx_left) & 0xFFu);
        HW_SCR1_OFS_Y = (u8)((sn_u16)(0 - ((sn_s16)VIEW_WIN_Y + by_top)) & 0xFFu);
    } else {
        HW_SCR1_OFS_X = 96u;
        HW_SCR1_OFS_Y = 0u;
    }

    /* VBlank SCR1 hurt-flash palette swap (zero tile re-uploads) */
    if (hurt_flash != s_moon_boss_flash_cur) {
        s_moon_boss_flash_cur = hurt_flash;
        ngpc_copy_words(
            HW_PAL_SCR1,
            hurt_flash ? g_boss_xtra_scr1_pals_flash : g_boss_xtra_scr1_pals,
            BOSS_XTRA_SCR1_PAL_WORDS
        );
    }
}

void k2ge_stream_reset_moon(sn_s16 view_x, sn_s16 scroll_x, sn_s16 view_y) {
    k2ge_stream_reset_view((sn_s16)(view_x + scroll_x), view_y);
    s_moon_prev_sx = scroll_x;
    s_moon_wrap_acc = 0u;
}

void k2ge_stream_update_moon(sn_s16 view_x, sn_s16 scroll_x, sn_s16 view_y) {
    sn_s16 delta = (sn_s16)(scroll_x - s_moon_prev_sx);
    if (delta < -1000) {
        s_moon_wrap_acc = (sn_u16)(s_moon_wrap_acc + 2688u);
        if (s_moon_wrap_acc >= 26880u) {
            s_moon_wrap_acc = (sn_u16)(s_moon_wrap_acc - 26880u);
            s_prev_tx = (sn_s16)(s_prev_tx - 3360);
        }
    }
    s_moon_prev_sx = scroll_x;
    k2ge_stream_update((sn_s16)(view_x + scroll_x + (sn_s16)s_moon_wrap_acc), view_y);
}

static void draw_column(sn_s16 tx, sn_s16 ty0, sn_s16 rows) {
    const SnActDesc *act = s_act;
    sn_u16 map_w_meta = act->map_w_meta;
    sn_s16 max_tx = (sn_s16)((map_w_meta << 3) + (map_w_meta << 2));
    sn_s16 max_ty = (sn_s16)(((sn_u16)act->map_h_meta << 3) + ((sn_u16)act->map_h_meta << 2));
    sn_u16 map_x = (sn_u16)tx & 31u;
    sn_s16 src_tx = tx;
    sn_s16 ty = ty0;
    sn_s16 rem = rows;
    sn_u16 mx;
    sn_u16 rx;
    sn_u16 my;
    sn_u16 ry;

    /* Moon Zone lunar floor loops smoothly every 28 metatiles (336 tiles = 2688 px) without reset stalls */
    if (act->act_index == SN_ACT_Z7_2) {
        if (src_tx >= 1680) src_tx = (sn_s16)(src_tx - 1680);
        if (src_tx >= 672) src_tx = (sn_s16)(src_tx - 672);
        if (src_tx >= 672) src_tx = (sn_s16)(src_tx - 672);
        while (src_tx >= 336) src_tx = (sn_s16)(src_tx - 336);
        while (src_tx < 0) src_tx = (sn_s16)(src_tx + 336);
    }

    if (src_tx < 0 || src_tx >= max_tx) {
        ngpc_k2ge_clear_col(map_x, (sn_u16)ty0 & 31u, (sn_u16)rows);
        return;
    }

    if (ty < 0) {
        sn_s16 clip = (sn_s16)(-ty);
        if (clip > rem) clip = rem;
        ngpc_k2ge_clear_col(map_x, (sn_u16)ty & 31u, (sn_u16)clip);
        ty = (sn_s16)(ty + clip);
        rem = (sn_s16)(rem - clip);
    }

    if (rem <= 0) return;

    if (ty < max_ty) {
        sn_s16 vis = max_ty - ty;
        if (vis > rem) vis = rem;
        mx = (sn_u16)sn_fast_div12_q((sn_u16)src_tx);
        rx = (sn_u16)((sn_u16)src_tx - (sn_u16)((mx << 3) + (mx << 2)));
        my = (sn_u16)sn_fast_div12_q((sn_u16)ty);
        ry = (sn_u16)((sn_u16)ty - (sn_u16)((my << 3) + (my << 2)));
        rem = (sn_s16)(rem - vis);

        {
        const sn_u16 *comp_p = act->comp_map + (sn_u16)(my * map_w_meta + mx);
        while (vis > 0) {
            sn_u16 span = (sn_u16)(12u - ry);
            sn_u16 cid;
            sn_u32 base_idx;
            if ((sn_s16)span > vis) span = (sn_u16)vis;
            cid = *comp_p;
            comp_p += map_w_meta;
            base_idx = ((sn_u32)cid << 7) + ((sn_u32)cid << 4) + (sn_u32)((sn_u16)((ry << 3) + (ry << 2) + rx));
            ngpc_k2ge_draw_col_span(
                map_x, (sn_u16)ty & 31u,
                act->fg_meta_tid + base_idx,
                span
            );
            ty = (sn_s16)(ty + (sn_s16)span);
            vis = (sn_s16)(vis - (sn_s16)span);
            ry = 0u;
        }
        }
    }

    if (rem > 0) {
        ngpc_k2ge_clear_col(map_x, (sn_u16)ty & 31u, (sn_u16)rem);
    }
}

static void draw_row(sn_s16 tx0, sn_s16 cols, sn_s16 ty) {
    const SnActDesc *act = s_act;
    sn_u16 map_w_meta = act->map_w_meta;
    sn_s16 max_tx = (sn_s16)((map_w_meta << 3) + (map_w_meta << 2));
    sn_s16 max_ty = (sn_s16)(((sn_u16)act->map_h_meta << 3) + ((sn_u16)act->map_h_meta << 2));
    sn_u16 map_y = (sn_u16)ty & 31u;
    sn_s16 tx = tx0;
    sn_s16 rem = cols;
    sn_u16 my;
    sn_u16 ry;
    sn_u16 ry12;
    sn_u16 mx;
    sn_u16 rx;
    const sn_u16 *comp_row;

    if (ty < 0 || ty >= max_ty) {
        ngpc_k2ge_clear_row((sn_u16)tx0 & 31u, map_y, (sn_u16)cols);
        return;
    }

    if (tx < 0) {
        sn_s16 clip = (sn_s16)(-tx);
        if (clip > rem) clip = rem;
        ngpc_k2ge_clear_row((sn_u16)tx & 31u, map_y, (sn_u16)clip);
        tx = (sn_s16)(tx + clip);
        rem = (sn_s16)(rem - clip);
    }

    if (rem <= 0) return;

    if (tx < max_tx) {
        sn_s16 vis = max_tx - tx;
        if (vis > rem) vis = rem;
        my = (sn_u16)sn_fast_div12_q((sn_u16)ty);
        ry = (sn_u16)((sn_u16)ty - (sn_u16)((my << 3) + (my << 2)));
        ry12 = (sn_u16)((ry << 3) + (ry << 2));
        comp_row = act->comp_map + (sn_u16)(my * map_w_meta);
        mx = (sn_u16)sn_fast_div12_q((sn_u16)tx);
        rx = (sn_u16)((sn_u16)tx - (sn_u16)((mx << 3) + (mx << 2)));
        rem = (sn_s16)(rem - vis);

        while (vis > 0) {
            sn_u16 span = (sn_u16)(12u - rx);
            sn_u16 cid;
            sn_u32 base_idx;
            if ((sn_s16)span > vis) span = (sn_u16)vis;
            cid = comp_row[mx];
            base_idx = ((sn_u32)cid << 7) + ((sn_u32)cid << 4) + (sn_u32)(sn_u16)(ry12 + rx);
            ngpc_k2ge_draw_row_span(
                (sn_u16)tx & 31u, map_y,
                act->fg_meta_tid + base_idx,
                span
            );
            tx = (sn_s16)(tx + (sn_s16)span);
            vis = (sn_s16)(vis - (sn_s16)span);
            mx++;
            rx = 0u;
        }
    }

    if (rem > 0) {
        ngpc_k2ge_clear_row((sn_u16)tx & 31u, map_y, (sn_u16)rem);
    }
}

void k2ge_stream_init(void) {
    sn_u16 i;

    s_act = sn_act_get(SN_ACT_NGHZ_1);
    g_k2ge_rom_to_slot = s_act->rom_to_slot;
    g_k2ge_rom_tiles = s_act->rom_fg_tiles;

    for (i = 0u; i < 8u; ++i) {
        HW_TILE_DATA[i] = 0u;
    }

    for (i = 0u; i < (sn_u16)(SCR_MAP_W * SCR_MAP_H); ++i) {
        HW_SCR1_MAP[i] = 0u;
        HW_SCR2_MAP[i] = 0u;
    }

    HW_PAL_WIN[0] = RGB(0, 0, 0);
    HW_PAL_BG[0]  = NGHZ1_BG_BACKDROP_COLOR;
    HW_BG_CTL     = 0x80u;
    HW_LCD_CTL    = 0x00u;
    HW_SCR_PRIO   = 0x00u;

    for (i = 0u; i < (sn_u16)(NGHZ1_SCR1_PAL_COUNT * 4u); ++i) {
        HW_PAL_SCR1[i] = g_nghz1_scr1_pals[i];
    }
    for (i = 0u; i < (sn_u16)(NGHZ1_SPR_PAL_COUNT * 4u); ++i) {
        HW_PAL_SPR[i] = g_nghz1_spr_pals[i];
    }

    /* UI overlay SCR2 palettes 0..2: crisp white text + pure black outline/panel */
    HW_PAL_SCR2[0] = 0x0000u;
    HW_PAL_SCR2[1] = 0x0000u;
    HW_PAL_SCR2[2] = 0x00DFu;
    HW_PAL_SCR2[3] = 0x0FFFu;

    HW_PAL_SCR2[4] = 0x0000u;
    HW_PAL_SCR2[5] = 0x0000u;
    HW_PAL_SCR2[6] = 0x00DFu;
    HW_PAL_SCR2[7] = 0x0FFFu;

    HW_PAL_SCR2[8]  = 0x0000u;
    HW_PAL_SCR2[9]  = 0x0000u;
    HW_PAL_SCR2[10] = 0x0FFFu;
    HW_PAL_SCR2[11] = 0x0FFFu;

    for (i = 0u; i < 256u; ++i) {
        g_k2ge_slot_rom[i] = 0xFFFFu;
    }

    s_prev_tx = -1000;
    s_prev_ty = -1000;
    g_k2ge_boss_scr2_id = (sn_u8)SN_BOSS_SCR2_NONE;
    s_boss_scr2_frame = 0xFFu;
    s_boss_scr2_hflip = 0xFFu;
    s_boss_scr2_vflip = 0xFFu;
}

void k2ge_stream_set_act(const SnActDesc *act) {
    sn_u16 i;
    s_act = act;
    if (!act) {
        return;
    }
    g_k2ge_rom_to_slot = act->rom_to_slot;
    g_k2ge_rom_tiles = act->rom_fg_tiles;
    HW_PAL_BG[0] = act->bg_color;
    if (act->scr1_pals) {
        for (i = 0u; i < (sn_u16)(NGHZ1_SCR1_PAL_COUNT * 4u); ++i) {
            HW_PAL_SCR1[i] = act->scr1_pals[i];
        }
    }
    if (act->spr_pals) {
        for (i = 0u; i < (sn_u16)(NGHZ1_SPR_PAL_COUNT * 4u); ++i) {
            HW_PAL_SPR[i] = act->spr_pals[i];
        }
    }
}

static sn_u8 calc_prop_shift(sn_u16 range) {
    sn_u8 sh = 0u;
    while (range > 255u && sh < 7u) {
        range = (sn_u16)(range >> 1);
        sh++;
    }
    return sh;
}

/* Pure 16-bit shift-subtract division ((span << 8) + r/2) / r run once at BG load (0 C9H_divlu) */
static sn_s16 calc_prop_mult(sn_u8 span, sn_u16 range, sn_u8 sh) {
    sn_u16 r = (sn_u16)(range >> sh);
    sn_u16 rem = 0u;
    sn_u16 num;
    sn_u16 q = 0u;
    sn_u8  b;
    if (span == 0u || r == 0u) {
        return 0;
    }
    num = (sn_u16)(((sn_u16)span << 8) + (r >> 1));
    for (b = 0u; b < 16u; ++b) {
        rem = (sn_u16)((rem << 1) | ((num >> 15) & 1u));
        num = (sn_u16)(num << 1);
        q = (sn_u16)(q << 1);
        if (rem >= r) {
            rem = (sn_u16)(rem - r);
            q = (sn_u16)(q | 1u);
        }
    }
    return (sn_s16)q;
}

void k2ge_stream_sync_parallax_ofs(sn_s16 cam_x, sn_s16 cam_y) {
    if (g_k2ge_boss_scr2_id != (sn_u8)SN_BOSS_SCR2_NONE) {
        return;
    }
    if (s_bg_mode == SN_BG_MODE_VERT_LOOP) {
        return;
    }
    if (cam_x == s_bg_prev_cx && cam_y == s_bg_prev_cy) {
        return;
    }
    if (s_bg_mode == SN_BG_MODE_REPEAT) {
        if (cam_x != s_bg_prev_cx) {
            s_bg_prev_cx = cam_x;
            HW_SCR2_OFS_X = (u8)((sn_u16)(cam_x >> 2) & 0xFFu);
        }
        if (cam_y != s_bg_prev_cy) {
            s_bg_prev_cy = cam_y;
            HW_SCR2_OFS_Y = (u8)((sn_u16)((sn_s16)(cam_y >> 2) - (sn_s16)VIEW_WIN_Y) & 0xFFu);
        }
        return;
    }
    if (cam_x != s_bg_prev_cx) {
        s_bg_prev_cx = cam_x;
        if (s_bg_span_x == 0u) {
            if (s_bg_prev_sx == -32768) {
                s_bg_prev_sx = 0;
                HW_SCR2_OFS_X = s_bg_base_x;
            }
        } else {
            sn_s16 cx = (cam_x > 0) ? cam_x : 0;
            sn_s16 sx = (sn_s16)(cx >> s_bg_sh_x);
            if (sx != s_bg_prev_sx) {
                sn_s16 dx = SN_MUL_S16_SHR8(sx, s_bg_mult_x);
                s_bg_prev_sx = sx;
                if (dx < 0) dx = 0;
                else if (dx > (sn_s16)s_bg_span_x) dx = (sn_s16)s_bg_span_x;
                HW_SCR2_OFS_X = (u8)((sn_u16)((sn_s16)s_bg_base_x + dx) & 0xFFu);
            }
        }
    }
    if (cam_y != s_bg_prev_cy) {
        s_bg_prev_cy = cam_y;
        if (s_bg_span_y == 0u) {
            if (s_bg_prev_sy == -32768) {
                s_bg_prev_sy = 0;
                HW_SCR2_OFS_Y = (u8)((sn_u16)((sn_s16)s_bg_base_y - (sn_s16)VIEW_WIN_Y) & 0xFFu);
            }
        } else {
            sn_s16 cy = (sn_s16)(cam_y - s_bg_min_y);
            sn_s16 sy;
            if (cy < 0) cy = 0;
            sy = (sn_s16)(cy >> s_bg_sh_y);
            if (sy != s_bg_prev_sy) {
                sn_s16 dy = SN_MUL_S16_SHR8(sy, s_bg_mult_y);
                s_bg_prev_sy = sy;
                if (dy < 0) dy = 0;
                else if (dy > (sn_s16)s_bg_span_y) dy = (sn_s16)s_bg_span_y;
                HW_SCR2_OFS_Y = (u8)((sn_u16)((sn_s16)((sn_s16)s_bg_base_y + dy) - (sn_s16)VIEW_WIN_Y) & 0xFFu);
            }
        }
    }
}

void k2ge_stream_tick_parallax(sn_u16 stage_tick) {
    if (g_k2ge_boss_scr2_id != (sn_u8)SN_BOSS_SCR2_NONE) {
        return;
    }
    if (s_bg_mode == SN_BG_MODE_VERT_LOOP) {
        sn_u8 y_ofs;
        if (s_bg_zone == SN_BG_Z6_ERZ_SPACE) {
            y_ofs = (sn_u8)((0u - (stage_tick >> 1)) & 0xFFu);
        } else {
            y_ofs = (sn_u8)((0u - (stage_tick << 1)) & 0xFFu);
        }
        HW_SCR2_OFS_X = 0u;
        HW_SCR2_OFS_Y = (u8)((sn_u16)((sn_s16)y_ofs - (sn_s16)VIEW_WIN_Y) & 0xFFu);
    }
}

void k2ge_stream_load_parallax(sn_u8 zone_id) {
    const SnParallaxBgDesc *bg;
    sn_u16 i;
    sn_u16 px_w;
    sn_u16 px_h;
    sn_u16 range_x;
    sn_u16 range_y;
    if (zone_id >= SN_BG_ZONE_COUNT) {
        zone_id = 0u;
    }
    g_k2ge_boss_scr2_id = (sn_u8)SN_BOSS_SCR2_NONE;
    bg = &g_sn_parallax_bgs[zone_id];
    HW_PAL_BG[0] = g_sn_bg_backdrop[zone_id];
    HW_SCR_PRIO = 0x00u; /* SCR1 foreground in front of SCR2 parallax */
    for (i = 0u; i < 32u; ++i) {
        HW_PAL_SCR2[16u + i] = bg->pals[i];
    }
    if (bg->tile_count > 0u) {
        ngpc_copy_words(
            HW_TILE_DATA + ((u32)g_sn_bg_vram_base[zone_id] << 3),
            bg->tiles,
            (sn_u16)(bg->tile_count << 3)
        );
    }
    ngpc_copy_words(HW_SCR2_MAP, bg->map, (sn_u16)(SN_BG_MAP_W * SN_BG_MAP_H));

    s_bg_zone   = zone_id;
    s_bg_mode   = g_sn_bg_mode[zone_id];
    s_bg_base_x = g_sn_bg_base_x[zone_id];
    s_bg_span_x = g_sn_bg_span_x[zone_id];
    s_bg_base_y = g_sn_bg_base_y[zone_id];
    s_bg_span_y = g_sn_bg_span_y[zone_id];
    s_bg_min_y  = 0;

    px_w = s_act ? (sn_u16)((s_act->map_w_meta << 6) + (s_act->map_w_meta << 5)) : 1600u;
    px_h = s_act ? (sn_u16)((s_act->map_h_meta << 6) + (s_act->map_h_meta << 5)) : 1200u;
    range_x = (px_w > 160u) ? (sn_u16)(px_w - 160u) : 1u;
    range_y = (px_h > 120u) ? (sn_u16)(px_h - 120u) : 1u;

    if (zone_id == SN_ZONE_SBZ) {
        /* Retail StageBgUpdate_Zone2Act1 exterior city spans cam_x 0..1488 */
        range_x = 1488u;
    } else if (zone_id == SN_ZONE_IMZ && s_act && s_act->water_level > 120) {
        range_y = (sn_u16)(s_act->water_level - 120);
    } else if (zone_id == SN_BG_Z4_IMZ_CAVERN && s_act && s_act->water_level > 60) {
        s_bg_min_y = (sn_s16)(s_act->water_level - 60);
        range_y = (px_h > (sn_u16)(s_bg_min_y + 120))
                    ? (sn_u16)(px_h - (sn_u16)s_bg_min_y - 120u)
                    : 1u;
    } else if (zone_id == SN_BG_Z6_ERZ_LAUNCH) {
        /* Phase 0: launchpad area around vy 6600..6920 */
        s_bg_min_y = 6600;
        range_y = 320u;
    } else if (zone_id == SN_BG_Z6_ERZ_CLOUDS) {
        /* Phase 2: Stage 2 stratosphere climb from vy 5568 up to 3264 */
        s_bg_min_y = 3264;
        range_y = 2304u;
    } else if (zone_id == SN_BG_Z7_XZONE) {
        /* X-Zone gauntlet spans vx 0..2500 and vy 300 (Boss X3 high deck) .. 664 (Boss X1/X2 low deck) */
        range_x = 2500u;
        s_bg_min_y = 300;
        range_y = 364u;
    }

    s_bg_sh_x   = calc_prop_shift(range_x);
    s_bg_mult_x = calc_prop_mult(s_bg_span_x, range_x, s_bg_sh_x);
    s_bg_sh_y   = calc_prop_shift(range_y);
    s_bg_mult_y = calc_prop_mult(s_bg_span_y, range_y, s_bg_sh_y);
    s_bg_prev_cx = -32768;
    s_bg_prev_cy = -32768;
    s_bg_prev_sx = -32768;
    s_bg_prev_sy = -32768;
    if (s_bg_mode == SN_BG_MODE_VERT_LOOP) {
        HW_SCR2_OFS_X = 0u;
        HW_SCR2_OFS_Y = (u8)((sn_u16)(0 - (sn_s16)VIEW_WIN_Y) & 0xFFu);
    }
}

void k2ge_stream_load_title_splash(void) {
    sn_u16 ty;
    sn_u16 total_words;

    HW_PAL_BG[0] = TITLE_GFX_BACKDROP_COLOR;
    g_k2ge_boss_scr2_id = (sn_u8)SN_BOSS_SCR2_NONE;
    ngpc_copy_words(HW_PAL_SCR1, g_title_gfx_pals, 64u);
    ngpc_copy_words(HW_PAL_SCR2 + 16u, g_title_gfx_s2_pals, 48u);
    total_words = (sn_u16)(TITLE_GFX_TILE_COUNT * 8u);
    ngpc_copy_words(HW_TILE_DATA + 8u, g_title_gfx_tiles, total_words);
    k2ge_stream_clear_scr1();
    for (ty = 0u; ty < 19u; ++ty) {
        ngpc_copy_words(HW_SCR1_MAP + (ty << 5), g_title_gfx_map + (ty * 20u), 20u);
        ngpc_copy_words(HW_SCR2_MAP + (ty << 5), g_title_gfx_s2_map + (ty * 20u), 20u);
    }
    HW_SCR1_OFS_X = 0u;
    HW_SCR1_OFS_Y = 0u;
    HW_SCR2_OFS_X = 0u;
    HW_SCR2_OFS_Y = 0u;
}

void k2ge_stream_load_sa1_char_select(sn_u8 char_cursor) {
    static const sn_u8 k_col_x[4] = { 1u, 6u, 11u, 16u };
    sn_u16 i;
    sn_u8  c;
    sn_u8  ty;
    sn_u8  tx;

    (void)char_cursor;
    for (i = 0u; i < 20u; ++i) {
        HW_PAL_SCR1[i] = g_sa1_menu_char_pals[i];
    }
    ngpc_copy_words(HW_TILE_DATA + 8u, g_sa1_menu_char_tiles, (sn_u16)(SA1_MENU_CHAR_TILES * 8u));
    k2ge_stream_clear_scr1();
    for (c = 0u; c < 4u; ++c) {
        sn_u16 base_tid = (sn_u16)(1u + (sn_u16)c * 12u);
        sn_u8  pal = c;
        sn_u8  cx = k_col_x[c];
        sn_u8  k = 0u;
        for (ty = 0u; ty < 4u; ++ty) {
            for (tx = 0u; tx < 3u; ++tx) {
                HW_SCR1_MAP[((4u + ty) << 5) | (cx + tx)] = SCR_ENTRY((sn_u16)(base_tid + k), pal, 0u, 0u);
                k++;
            }
        }
    }
    HW_SCR1_OFS_X = 0u;
    HW_SCR1_OFS_Y = 0u;
}

void k2ge_stream_load_stage_intro_banner(sn_u8 act_index) {
    sn_u8  bid;
    sn_u16 map_off;
    sn_u8  ty;
    sn_u8  tx;
    sn_u16 next_slot = 1u;

    if (act_index <= SN_ACT_NGHZ_2)      bid = 0u;
    else if (act_index <= SN_ACT_SBZ_2)  bid = 1u;
    else if (act_index <= SN_ACT_CPZ_2)  bid = 2u;
    else if (act_index <= SN_ACT_IMZ_2)  bid = 3u;
    else if (act_index <= SN_ACT_AIZ_2)  bid = 4u;
    else if (act_index == SN_ACT_Z6_1)   bid = 5u;
    else if (act_index == SN_ACT_Z6_2)   bid = 6u;
    else if (act_index == SN_ACT_Z7_1)   bid = 7u;
    else                                 bid = 8u;

    HW_PAL_SCR1[0] = g_sa1_menu_banner_pal[0];
    HW_PAL_SCR1[1] = g_sa1_menu_banner_pal[1];
    HW_PAL_SCR1[2] = g_sa1_menu_banner_pal[2];
    HW_PAL_SCR1[3] = g_sa1_menu_banner_pal[3];

    k2ge_stream_clear_scr1();
    map_off = (sn_u16)bid * SA1_MENU_BANNER_CELLS;
    for (ty = 0u; ty < SA1_MENU_BANNER_H; ++ty) {
        for (tx = 0u; tx < SA1_MENU_BANNER_W; ++tx) {
            sn_u16 tid = g_sa1_menu_banner_maps[map_off + (sn_u16)ty * SA1_MENU_BANNER_W + tx];
            if (tid > 0u) {
                sn_u32 src_w = (sn_u32)(tid - 1u) << 3;
                ngpc_copy_words(HW_TILE_DATA + ((u32)next_slot << 3),
                                g_sa1_menu_banner_tiles + src_w, 8u);
                HW_SCR1_MAP[((sn_u16)(6u + ty) << 5) | (sn_u16)(1u + tx)] =
                    SCR_ENTRY(next_slot, 0u, 0u, 0u);
                next_slot++;
            }
        }
    }
    HW_SCR1_OFS_X = 0u;
    HW_SCR1_OFS_Y = 0u;
}

void k2ge_stream_load_ending_sky(void) {
    sn_u16 i;
    sn_u16 ty;
    sn_u16 tx;

    HW_PAL_BG[0] = 0x0000u;
    HW_SCR_PRIO  = 0x00u; /* SCR1 drifting clouds in front of SCR2 sky descent */
    g_k2ge_boss_scr2_id = (sn_u8)SN_BOSS_SCR2_NONE;

    /* SCR2: sky-to-space descent (VRAM 1..64, SCR2 PAL 4..11) */
    ngpc_copy_words(HW_PAL_SCR2 + 16u, g_end_sky_pals, 32u);
    ngpc_copy_words(HW_TILE_DATA + 8u, g_end_sky_tiles, (sn_u16)(END_SKY_TILE_COUNT << 3));
    for (ty = 0u; ty < SCR_MAP_H; ++ty) {
        sn_u16 dst_row = (sn_u16)(ty << 5);
        sn_u16 src_row = (sn_u16)(ty * END_SKY_MAP_W);
        for (tx = 0u; tx < END_SKY_MAP_W; ++tx) {
            HW_SCR2_MAP[dst_row + tx] = g_end_sky_map[src_row + tx];
        }
        for (tx = END_SKY_MAP_W; tx < SCR_MAP_W; ++tx) {
            HW_SCR2_MAP[dst_row + tx] = 0u;
        }
    }

    /* SCR1: multi-size drifting clouds XS..L (VRAM 65..160, SCR1 PAL 0, tiled 32x32) */
    ngpc_copy_words(HW_PAL_SCR1, g_end_clouds_pal, 4u);
    ngpc_copy_words(
        HW_TILE_DATA + ((u32)END_CLOUDS_VRAM_BASE << 3),
        g_end_clouds_tiles,
        (sn_u16)(END_CLOUDS_TILE_COUNT << 3)
    );
    ngpc_copy_words(HW_SCR1_MAP, g_end_clouds_map, END_CLOUDS_MAP_LEN);
    ngpc_copy_words(HW_SCR1_MAP + END_CLOUDS_MAP_LEN, g_end_clouds_map, END_CLOUDS_MAP_LEN);

    for (i = 0u; i < 256u; ++i) {
        g_k2ge_slot_rom[i] = 0xFFFFu;
    }
    HW_SCR1_OFS_X = 0u;
    HW_SCR1_OFS_Y = (u8)((sn_u16)(0 - (sn_s16)VIEW_WIN_Y) & 0xFFu);
    HW_SCR2_OFS_X = 0u;
    HW_SCR2_OFS_Y = (u8)((sn_u16)(0 - (sn_s16)VIEW_WIN_Y) & 0xFFu);
}

void k2ge_stream_load_ending_space(void) {
    sn_u16 row;
    sn_u16 i;

    k2ge_stream_load_parallax(SN_BG_Z7_MOON);
    /* Clear lunar floor rows 9..31 so Earth floats centered in pure space */
    for (row = 9u; row < SCR_MAP_H; ++row) {
        sn_u16 base = (sn_u16)(row << 5);
        for (i = 0u; i < SCR_MAP_W; ++i) {
            HW_SCR2_MAP[base + i] = 0u;
        }
    }
    k2ge_stream_clear_scr1();
    HW_PAL_BG[0]  = 0x0000u;
    HW_SCR_PRIO   = 0x00u;
    HW_SCR2_OFS_X = 48u;
    HW_SCR2_OFS_Y = (u8)((sn_u16)(0 - (sn_s16)VIEW_WIN_Y) & 0xFFu);
}

void k2ge_stream_load_ending_few_days(void) {
    sn_u16 i;
    sn_u8  ty;
    sn_u8  tx;

    k2ge_stream_clear_scr1();
    for (i = 0u; i < (sn_u16)(SCR_MAP_W * SCR_MAP_H); ++i) {
        HW_SCR2_MAP[i] = 0u;
    }
    HW_PAL_BG[0] = 0x0000u;
    HW_SCR_PRIO  = 0x00u;
    g_k2ge_boss_scr2_id = (sn_u8)SN_BOSS_SCR2_NONE;

    ngpc_copy_words(HW_PAL_SCR1, g_end_few_days_pal, 4u);
    ngpc_copy_words(HW_TILE_DATA + 8u, g_end_few_days_tiles, (sn_u16)(END_FEW_DAYS_TILE_COUNT << 3));

    /* Center native 112x16 (14x2) card inside 20x15 LetterBox at cols 3..16, rows 6..7 */
    for (ty = 0u; ty < 2u; ++ty) {
        for (tx = 0u; tx < 14u; ++tx) {
            sn_u16 tid = (sn_u16)(1u + (sn_u16)ty * 14u + (sn_u16)tx);
            HW_SCR1_MAP[((sn_u16)(6u + ty) << 5) | (sn_u16)(3u + tx)] = SCR_ENTRY(tid, 0u, 0u, 0u);
        }
    }
    HW_SCR1_OFS_X = 0u;
    HW_SCR1_OFS_Y = (u8)((sn_u16)(0 - (sn_s16)VIEW_WIN_Y) & 0xFFu);
    HW_SCR2_OFS_X = 0u;
    HW_SCR2_OFS_Y = (u8)((sn_u16)(0 - (sn_s16)VIEW_WIN_Y) & 0xFFu);
}

void k2ge_stream_load_ending_art(sn_u8 art_id) {
    const sn_u16 *s1_pals;
    const sn_u16 *s2_pals;
    const sn_u16 *tiles;
    const sn_u16 *s1_map;
    const sn_u16 *s2_map;
    sn_u16 tile_cnt;
    sn_u16 bg_col;
    sn_u16 ty;
    sn_u16 tx;
    sn_u16 i;

    if (art_id == 0u) {
        s1_pals  = g_end_art_a0_s1_pals;
        s2_pals  = g_end_art_a0_s2_pals;
        tiles    = g_end_art_a0_tiles;
        s1_map   = g_end_art_a0_s1_map;
        s2_map   = g_end_art_a0_s2_map;
        tile_cnt = END_ART_A0_TILES;
        bg_col   = END_ART_A0_BG;
    } else if (art_id == 1u) {
        s1_pals  = g_end_art_a1_s1_pals;
        s2_pals  = g_end_art_a1_s2_pals;
        tiles    = g_end_art_a1_tiles;
        s1_map   = g_end_art_a1_s1_map;
        s2_map   = g_end_art_a1_s2_map;
        tile_cnt = END_ART_A1_TILES;
        bg_col   = END_ART_A1_BG;
    } else if (art_id == 2u) {
        s1_pals  = g_end_art_b_sepia_s1_pals;
        s2_pals  = g_end_art_b_sepia_s2_pals;
        tiles    = g_end_art_b_tiles;
        s1_map   = g_end_art_b_s1_map;
        s2_map   = g_end_art_b_s2_map;
        tile_cnt = END_ART_B_TILES;
        bg_col   = END_ART_B_SEPIA_BG;
    } else {
        s1_pals  = g_end_art_b_s1_pals;
        s2_pals  = g_end_art_b_s2_pals;
        tiles    = g_end_art_b_tiles;
        s1_map   = g_end_art_b_s1_map;
        s2_map   = g_end_art_b_s2_map;
        tile_cnt = END_ART_B_TILES;
        bg_col   = END_ART_B_BG;
    }

    HW_PAL_BG[0] = bg_col;
    HW_SCR_PRIO  = 0x00u; /* SCR1 primary layer in front of SCR2 detail layer */
    g_k2ge_boss_scr2_id = (sn_u8)SN_BOSS_SCR2_NONE;

    ngpc_copy_words(HW_PAL_SCR1, s1_pals, 64u);
    ngpc_copy_words(HW_PAL_SCR2 + 16u, s2_pals, 48u);
    ngpc_copy_words(HW_TILE_DATA + 8u, tiles, (sn_u16)(tile_cnt << 3));

    for (i = 0u; i < (sn_u16)(SCR_MAP_W * SCR_MAP_H); ++i) {
        HW_SCR1_MAP[i] = 0u;
        HW_SCR2_MAP[i] = 0u;
    }
    for (ty = 0u; ty < 15u; ++ty) {
        sn_u16 dst_row = (sn_u16)(ty << 5);
        sn_u16 src_row = (sn_u16)(ty * 20u);
        for (tx = 0u; tx < 20u; ++tx) {
            HW_SCR1_MAP[dst_row + tx] = s1_map[src_row + tx];
            HW_SCR2_MAP[dst_row + tx] = s2_map[src_row + tx];
        }
    }
    for (i = 0u; i < 256u; ++i) {
        g_k2ge_slot_rom[i] = 0xFFFFu;
    }
    /* Tiles up to 438 touch the shared sprite VRAM range; bump generation counter */
    spr_render_bump_vram_gen();

    HW_SCR1_OFS_X = 0u;
    HW_SCR1_OFS_Y = (u8)((sn_u16)(0 - (sn_s16)VIEW_WIN_Y) & 0xFFu);
    HW_SCR2_OFS_X = 0u;
    HW_SCR2_OFS_Y = (u8)((sn_u16)(0 - (sn_s16)VIEW_WIN_Y) & 0xFFu);
}

void k2ge_stream_ending_art_b_reveal_color(void) {
    HW_PAL_BG[0] = END_ART_B_BG;
    ngpc_copy_words(HW_PAL_SCR1, g_end_art_b_s1_pals, 64u);
    ngpc_copy_words(HW_PAL_SCR2 + 16u, g_end_art_b_s2_pals, 48u);
}

void k2ge_stream_clear_scr1_rows(sn_u8 y0, sn_u8 count) {
    sn_u8 r;
    sn_u8 c;
    for (r = 0u; r < count; ++r) {
        sn_u16 row_base = (sn_u16)(((sn_u16)(y0 + r) & 31u) << 5);
        for (c = 0u; c < SCR_MAP_W; ++c) {
            HW_SCR1_MAP[row_base + c] = 0u;
        }
    }
}

void k2ge_stream_clear_scr1(void) {
    sn_u16 i;
    for (i = 0u; i < (sn_u16)(SCR_MAP_W * SCR_MAP_H); ++i) {
        HW_SCR1_MAP[i] = 0u;
    }
    for (i = 0u; i < 256u; ++i) {
        g_k2ge_slot_rom[i] = 0xFFFFu;
    }
    s_prev_tx = -1000;
    s_prev_ty = -1000;
    s_bg_prev_cx = -32768;
    s_bg_prev_cy = -32768;
    s_bg_prev_sx = -32768;
    s_bg_prev_sy = -32768;
    s_moon_prev_sx = 0;
    s_moon_wrap_acc = 0u;
    HW_SCR1_OFS_X = 0u;
    HW_SCR1_OFS_Y = 0u;
}

void k2ge_stream_reset_view(sn_s16 cam_x, sn_s16 cam_y) {
    sn_s16 tx0 = cam_x >> 3;
    sn_s16 ty0 = cam_y >> 3;
    sn_s16 rows = 16; /* 120 px LetterBox = 15 visible rows + 1 partial scroll row */
    sn_s16 c;

    k2ge_stream_clear_scr1();
    if (!s_act) {
        return;
    }

    if (s_act->act_index == SN_ACT_Z7_1) {
        sn_u16 fstart = g_nghz1_obj_frame_start[OBJ_SPR_Z7_FALL_BLOCK];
        sn_u8  fcount = g_nghz1_obj_frame_count[OBJ_SPR_Z7_FALL_BLOCK];
        if (fcount > 0u) {
            ngpc_copy_words(
                HW_TILE_DATA + ((u32)SN_Z7_FALL_VRAM_BASE << 3),
                g_nghz1_obj_tiles + ((u32)fstart << 3),
                (sn_u16)((sn_u16)fcount << 3)
            );
        }
        s_b3_prev_tx = -32768;
        s_b3_prev_ty = -32768;
        s_z7_prev_omit_lo = 0xFFFFu;
        s_z7_prev_omit_hi = 0xFFFFu;
    } else if (s_act->act_index == SN_ACT_CPZ_2) {
        ngpc_copy_words(
            HW_TILE_DATA + ((u32)CPZ2_BOSS3_PIPE_VRAM_BASE << 3),
            g_cpz_act2_boss3_pipe_tiles,
            (sn_u16)((sn_u16)CPZ2_BOSS3_PIPE_TILE_COUNT << 3)
        );
        s_b3_prev_pipe_rows = 0u;
        s_b3_prev_tx = -32768;
        s_b3_prev_ty = -32768;
    }

    for (c = -1; c < 22; ++c) {
        draw_column(tx0 + c, ty0 - 1, rows + 2);
    }

    s_prev_tx = tx0;
    s_prev_ty = ty0;

    HW_SCR1_OFS_X = (u8)((sn_u16)cam_x & 0xFFu);
    HW_SCR1_OFS_Y = (u8)((sn_u16)(cam_y - (sn_s16)VIEW_WIN_Y) & 0xFFu);
    if (cam_x != s_bg_prev_cx || cam_y != s_bg_prev_cy) {
        k2ge_stream_sync_parallax_ofs(cam_x, cam_y);
    }
}

#define K2GE_RESET_TILE_THRESH 6

sn_u8 k2ge_stream_needs_reset(sn_s16 cam_x, sn_s16 cam_y) {
    sn_s16 dx;
    sn_s16 dy;

    if (!s_act) {
        return 0u;
    }

    dx = (sn_s16)((cam_x >> 3) - s_prev_tx);
    dy = (sn_s16)((cam_y >> 3) - s_prev_ty);
    if (dx < -K2GE_RESET_TILE_THRESH || dx > K2GE_RESET_TILE_THRESH ||
        dy < -K2GE_RESET_TILE_THRESH || dy > K2GE_RESET_TILE_THRESH) {
        return 1u;
    }
    return 0u;
}

sn_u8 k2ge_stream_update(sn_s16 cam_x, sn_s16 cam_y) {
    sn_s16 tx0 = cam_x >> 3;
    sn_s16 ty0 = cam_y >> 3;
    sn_s16 dx = tx0 - s_prev_tx;
    sn_s16 dy = ty0 - s_prev_ty;
    sn_s16 rows = 16;

    if (!s_act) {
        return 0u;
    }

    if (dx < -K2GE_RESET_TILE_THRESH || dx > K2GE_RESET_TILE_THRESH ||
        dy < -K2GE_RESET_TILE_THRESH || dy > K2GE_RESET_TILE_THRESH) {
        HW_WIN_W = 0u;
        HW_WIN_H = 0u;
        k2ge_stream_reset_view(cam_x, cam_y);
        return 1u;
    }

    /* Zero release passes needed: offline coloring guarantees no visible slot conflicts! */
    while (s_prev_tx < tx0) {
        s_prev_tx++;
        draw_column(s_prev_tx + 21, ty0 - 1, rows + 2);
    }
    while (s_prev_tx > tx0) {
        s_prev_tx--;
        draw_column(s_prev_tx - 1, ty0 - 1, rows + 2);
    }

    while (s_prev_ty < ty0) {
        s_prev_ty++;
        draw_row(tx0 - 1, 23, s_prev_ty + rows);
    }
    while (s_prev_ty > ty0) {
        s_prev_ty--;
        draw_row(tx0 - 1, 23, s_prev_ty - 1);
    }

    HW_SCR1_OFS_X = (u8)((sn_u16)cam_x & 0xFFu);
    HW_SCR1_OFS_Y = (u8)((sn_u16)(cam_y - (sn_s16)VIEW_WIN_Y) & 0xFFu);
    if (cam_x != s_bg_prev_cx || cam_y != s_bg_prev_cy) {
        k2ge_stream_sync_parallax_ofs(cam_x, cam_y);
    }
    return 0u;
}

void k2ge_stream_sync_z7_fall_blocks(sn_s16 cam_x, sn_s16 cam_y,
                                     sn_u16 omit_lo, sn_u16 omit_hi) {
    static const sn_u16 k_z7_fall_entries[6] = {
        SCR_ENTRY(SN_Z7_FALL_VRAM_BASE + 0u, SN_Z7_FALL_SCR1_PAL, 0u, 0u),
        SCR_ENTRY(SN_Z7_FALL_VRAM_BASE + 1u, SN_Z7_FALL_SCR1_PAL, 0u, 0u),
        SCR_ENTRY(SN_Z7_FALL_VRAM_BASE + 2u, SN_Z7_FALL_SCR1_PAL, 0u, 0u),
        SCR_ENTRY(SN_Z7_FALL_VRAM_BASE + 3u, SN_Z7_FALL_SCR1_PAL, 0u, 0u),
        SCR_ENTRY(SN_Z7_FALL_VRAM_BASE + 4u, SN_Z7_FALL_SCR1_PAL, 0u, 0u),
        SCR_ENTRY(SN_Z7_FALL_VRAM_BASE + 5u, SN_Z7_FALL_SCR1_PAL, 0u, 0u)
    };
    sn_u16 i;
    sn_u16 ia_cnt;
    sn_s16 cam_tx;
    sn_s16 cam_ty;
    sn_s16 vis_tx0;
    sn_s16 vis_tx1;
    sn_s16 vis_ty0;
    sn_s16 vis_ty1;
    sn_s16 ex0 = 32767;
    sn_s16 ex1 = -32768;
    sn_s16 ey0 = 32767;
    sn_s16 ey1 = -32768;
    sn_u16 chg_lo;
    sn_u16 chg_hi;
    sn_u8  is_full;

    if (!s_act || s_act->act_index != SN_ACT_Z7_1) {
        return;
    }
    /* All 27 Z7 IA 104 SmallFallBlocks sit in two clusters: x=392..568 (tx 48..71) and
     * x=1160..1336 (tx 144..167), y=712..784 (ty 87..98); early-out in O(1) everywhere else
     * including the X1 (cam_x 592..976), X2, and X3 boss arenas. */
    if (cam_x > 1360 || cam_x < 200 || cam_y < 560 || cam_y > 800 ||
        (cam_x >= 592 && cam_x <= 976)) {
        return;
    }
    cam_tx = (sn_s16)(cam_x >> 3);
    cam_ty = (sn_s16)(cam_y >> 3);
    if (cam_tx == s_b3_prev_tx && cam_ty == s_b3_prev_ty &&
        omit_lo == s_z7_prev_omit_lo && omit_hi == s_z7_prev_omit_hi) {
        return;
    }

    vis_tx0 = (sn_s16)(cam_tx - 1);
    vis_tx1 = (sn_s16)(cam_tx + 21);
    vis_ty0 = (sn_s16)(cam_ty - 1);
    vis_ty1 = (sn_s16)(cam_ty + 16);

    chg_lo = (sn_u16)(omit_lo ^ s_z7_prev_omit_lo);
    chg_hi = (sn_u16)(omit_hi ^ s_z7_prev_omit_hi);
    is_full = (sn_u8)(s_b3_prev_tx == -32768 ||
                      cam_tx < (sn_s16)(s_b3_prev_tx - 6) || cam_tx > (sn_s16)(s_b3_prev_tx + 6) ||
                      cam_ty < (sn_s16)(s_b3_prev_ty - 6) || cam_ty > (sn_s16)(s_b3_prev_ty + 6));

    if (!is_full) {
        if (cam_tx > s_b3_prev_tx) {
            ex0 = (sn_s16)(s_b3_prev_tx + 22);
            ex1 = vis_tx1;
        } else if (cam_tx < s_b3_prev_tx) {
            ex0 = vis_tx0;
            ex1 = (sn_s16)(s_b3_prev_tx - 2);
        }
        if (cam_ty > s_b3_prev_ty) {
            ey0 = (sn_s16)(s_b3_prev_ty + 17);
            ey1 = vis_ty1;
        } else if (cam_ty < s_b3_prev_ty) {
            ey0 = vis_ty0;
            ey1 = (sn_s16)(s_b3_prev_ty - 2);
        }
        if (chg_lo == 0u && chg_hi == 0u &&
            (ex1 < 48 || ex0 > 167) && (ey1 < 87 || ey0 > 98)) {
            s_b3_prev_tx = cam_tx;
            s_b3_prev_ty = cam_ty;
            return;
        }
    }

    s_b3_prev_tx = cam_tx;
    s_b3_prev_ty = cam_ty;
    s_z7_prev_omit_lo = omit_lo;
    s_z7_prev_omit_hi = omit_hi;
    ia_cnt = s_act->ia_count;
    if (ia_cnt > 32u) {
        ia_cnt = 32u;
    }

    for (i = 0u; i < ia_cnt; ++i) {
        sn_s16 tx0;
        sn_s16 ty0;
        sn_u8  omitted;
        sn_u8  bit_chg;
        sn_u8  ry;
        sn_u8  rx;
        if (s_act->ia_type[i] != 104u) {
            continue;
        }
        tx0 = (sn_s16)((sn_s16)(s_act->ia_x[i] >> 3) - 1);
        ty0 = (sn_s16)((sn_s16)(s_act->ia_y[i] >> 3) - 2);
        if ((sn_s16)(tx0 + 1) < vis_tx0 || tx0 > vis_tx1 ||
            (sn_s16)(ty0 + 2) < vis_ty0 || ty0 > vis_ty1) {
            continue;
        }
        if (i < 16u) {
            omitted = (sn_u8)((omit_lo >> i) & 1u);
            bit_chg = (sn_u8)((chg_lo >> i) & 1u);
        } else {
            omitted = (sn_u8)((omit_hi >> (i - 16u)) & 1u);
            bit_chg = (sn_u8)((chg_hi >> (i - 16u)) & 1u);
        }
        if (!is_full && !bit_chg) {
            if (((sn_s16)(tx0 + 1) < ex0 || tx0 > ex1) &&
                ((sn_s16)(ty0 + 2) < ey0 || ty0 > ey1)) {
                continue;
            }
        }
        for (ry = 0u; ry < 3u; ++ry) {
            sn_s16 ty = (sn_s16)(ty0 + (sn_s16)ry);
            sn_u16 row_base;
            const sn_u16 *ent_row;
            if (ty < vis_ty0 || ty > vis_ty1) {
                continue;
            }
            row_base = (sn_u16)(((sn_u16)ty & 31u) << 5);
            ent_row = k_z7_fall_entries + (sn_u8)(ry << 1);
            for (rx = 0u; rx < 2u; ++rx) {
                sn_s16 tx = (sn_s16)(tx0 + (sn_s16)rx);
                if (tx < vis_tx0 || tx > vis_tx1) {
                    continue;
                }
                HW_SCR1_MAP[row_base | ((sn_u16)tx & 31u)] = omitted ? 0u : ent_row[rx];
            }
        }
    }
}

static void sync_boss3_pipes_box(sn_s16 vis_tx0, sn_s16 vis_tx1,
                                 sn_s16 vis_ty0, sn_s16 vis_ty1,
                                 sn_u8 rows, sn_u8 max_rows) {
    static const sn_u8 k_mul7[4] = { 0u, 7u, 14u, 21u };
    sn_u8 frows;
    sn_u8 max_frows = (max_rows > 2u) ? (sn_u8)(max_rows - 2u) : 0u;
    sn_u8 p;
    sn_u8 r;
    sn_u8 c;

    /* Left wall pipes (i=6,7: tx=923..926 -> SCR1 cols 27..30, never wraps) and
     * Right wall pipes (i=2,3: tx=954..957 -> SCR1 cols 26..29, H-flipped, never wraps). */
    for (p = 0u; p < 4u; ++p) {
        sn_u8  is_right = (sn_u8)(p >= 2u);
        sn_s16 tx0 = is_right ? 954 : 923;
        sn_s16 ty0 = ((p & 1u) == 0u) ? 263 : 273;
        sn_u8  r0, r1, c0, c1;
        if ((sn_s16)(tx0 + 3) < vis_tx0 || tx0 > vis_tx1 ||
            (sn_s16)(ty0 + 6) < vis_ty0 || ty0 > vis_ty1) {
            continue;
        }
        r0 = (ty0 < vis_ty0) ? (sn_u8)(vis_ty0 - ty0) : 0u;
        r1 = ((sn_s16)(ty0 + 6) > vis_ty1) ? (sn_u8)(vis_ty1 - ty0 + 1) : 7u;
        c0 = (tx0 < vis_tx0) ? (sn_u8)(vis_tx0 - tx0) : 0u;
        c1 = ((sn_s16)(tx0 + 3) > vis_tx1) ? (sn_u8)(vis_tx1 - tx0 + 1) : 4u;
        if (!is_right) {
            sn_u8 nz_end;
            if (c1 > max_rows) c1 = max_rows;
            if (c0 >= c1) continue;
            nz_end = (c1 < rows) ? c1 : rows;
            for (r = r0; r < r1; ++r) {
                volatile u16 *dst = HW_SCR1_MAP + ((((sn_u16)(ty0 + (sn_s16)r)) & 31u) << 5) + (sn_u16)(27u + c0);
                sn_u8 zc = c0;
                if (c0 < nz_end) {
                    sn_u16 n_cp = (sn_u16)(nz_end - c0);
                    ngpc_copy_words(dst, g_cpz_act2_boss3_pipe_v_map + (sn_u16)(r << 2) + (sn_u8)((4u - rows) + c0), n_cp);
                    dst += n_cp;
                    zc = nz_end;
                }
                for (c = zc; c < c1; ++c) {
                    *dst++ = 0u;
                }
            }
        } else {
            sn_u8 min_c = (sn_u8)(4u - max_rows);
            sn_u8 z_end = (sn_u8)(4u - rows);
            sn_u8 nz_start;
            if (c0 < min_c) c0 = min_c;
            if (c0 >= c1) continue;
            nz_start = (c0 > z_end) ? c0 : z_end;
            for (r = r0; r < r1; ++r) {
                volatile u16 *dst = HW_SCR1_MAP + ((((sn_u16)(ty0 + (sn_s16)r)) & 31u) << 5) + (sn_u16)(26u + c0);
                for (c = c0; c < nz_start && c < c1; ++c) {
                    *dst++ = 0u;
                }
                if (nz_start < c1) {
                    const sn_u16 *src_first = g_cpz_act2_boss3_pipe_v_map + (sn_u16)(r << 2) + (sn_u8)((7u - rows) - nz_start);
                    ngpc_copy_words_rev_xor(dst, src_first, (sn_u16)(c1 - nz_start), 0x8000u);
                }
            }
        }
    }

    /* Ceiling pipes (i=4,5: tx=930..936 -> cols 2..8 & tx=944..950 -> cols 16..22, V-flipped). */
    for (p = 0u; p < 2u; ++p) {
        sn_s16 tx0 = (p == 0u) ? 930 : 944;
        sn_s16 ty0 = 259;
        sn_u8  r0, r1, c0, c1;
        sn_u16 xbase;
        sn_u8  n_cols;
        if ((sn_s16)(tx0 + 6) < vis_tx0 || tx0 > vis_tx1 ||
            (sn_s16)(ty0 + 3) < vis_ty0 || ty0 > vis_ty1) {
            continue;
        }
        r0 = (ty0 < vis_ty0) ? (sn_u8)(vis_ty0 - ty0) : 0u;
        r1 = ((sn_s16)(ty0 + 3) > vis_ty1) ? (sn_u8)(vis_ty1 - ty0 + 1) : 4u;
        if (r1 > max_rows) r1 = max_rows;
        if (r0 >= r1) continue;
        c0 = (tx0 < vis_tx0) ? (sn_u8)(vis_tx0 - tx0) : 0u;
        c1 = ((sn_s16)(tx0 + 6) > vis_tx1) ? (sn_u8)(vis_tx1 - tx0 + 1) : 7u;
        xbase = (p == 0u) ? (sn_u16)(2u + c0) : (sn_u16)(16u + c0);
        n_cols = (sn_u8)(c1 - c0);
        for (r = r0; r < r1; ++r) {
            volatile u16 *dst = HW_SCR1_MAP + ((((sn_u16)(ty0 + (sn_s16)r)) & 31u) << 5) + xbase;
            if (r < rows) {
                const sn_u16 *src = g_cpz_act2_boss3_pipe_h_map + k_mul7[(sn_u8)((rows - 1u) - r)] + c0;
                ngpc_copy_words_xor(dst, src, (sn_u16)n_cols, 0x4000u);
            } else {
                for (c = n_cols; c > 0u; --c) {
                    *dst++ = 0u;
                }
            }
        }
    }

    /* Floor pipes (i=0,1: tx=930..936 -> cols 2..8 & tx=944..950 -> cols 16..22, ty=280..281).
     * Drawn last so Floor 1's top lip wins over RWall 3's bottom corner (SA1 OAM_ORDER 14 vs 18). */
    frows = (rows > 2u) ? (sn_u8)(rows - 2u) : 0u;
    for (p = 0u; p < 2u; ++p) {
        sn_s16 tx0 = (p == 0u) ? 930 : 944;
        sn_s16 ty0 = 280;
        sn_u8  r0, r1, c0, c1;
        sn_u16 xbase;
        sn_u16 n_cols;
        if ((sn_s16)(tx0 + 6) < vis_tx0 || tx0 > vis_tx1 ||
            (sn_s16)(ty0 + 1) < vis_ty0 || ty0 > vis_ty1) {
            continue;
        }
        r0 = (ty0 < vis_ty0) ? (sn_u8)(vis_ty0 - ty0) : 0u;
        r1 = ((sn_s16)(ty0 + 1) > vis_ty1) ? (sn_u8)(vis_ty1 - ty0 + 1) : 2u;
        if (r0 < (sn_u8)(2u - max_frows)) r0 = (sn_u8)(2u - max_frows);
        if (r0 >= r1) continue;
        c0 = (tx0 < vis_tx0) ? (sn_u8)(vis_tx0 - tx0) : 0u;
        c1 = ((sn_s16)(tx0 + 6) > vis_tx1) ? (sn_u8)(vis_tx1 - tx0 + 1) : 7u;
        xbase = (p == 0u) ? (sn_u16)(2u + c0) : (sn_u16)(16u + c0);
        n_cols = (sn_u16)(c1 - c0);
        for (r = r0; r < r1; ++r) {
            volatile u16 *dst = HW_SCR1_MAP + ((((sn_u16)(ty0 + (sn_s16)r)) & 31u) << 5) + xbase;
            if (r >= (sn_u8)(2u - frows)) {
                ngpc_copy_words(dst, g_cpz_act2_boss3_pipe_h_map + k_mul7[(sn_u8)(r - (sn_u8)(2u - frows))] + c0, n_cols);
            } else {
                for (c = (sn_u8)n_cols; c > 0u; --c) {
                    *dst++ = 0u;
                }
            }
        }
    }
}

void k2ge_stream_sync_boss3_pipes(sn_s16 cam_x, sn_s16 cam_y, sn_u8 pipe_ext) {
    sn_u8  rows;
    sn_u8  max_rows;
    sn_s16 cam_tx;
    sn_s16 cam_ty;
    sn_s16 vis_tx0;
    sn_s16 vis_tx1;
    sn_s16 vis_ty0;
    sn_s16 vis_ty1;

    if (!s_act || s_act->act_index != SN_ACT_CPZ_2) {
        return;
    }
    rows = (sn_u8)(pipe_ext >> 3);
    if (rows > 4u) {
        rows = 4u;
    }
    if (rows == 0u && s_b3_prev_pipe_rows == 0u) {
        return;
    }
    cam_tx = (sn_s16)(cam_x >> 3);
    cam_ty = (sn_s16)(cam_y >> 3);
    if (rows == s_b3_prev_pipe_rows && cam_tx == s_b3_prev_tx && cam_ty == s_b3_prev_ty) {
        return;
    }

    vis_tx0 = (sn_s16)(cam_tx - 1);
    vis_tx1 = (sn_s16)(cam_tx + 21);
    vis_ty0 = (sn_s16)(cam_ty - 1);
    vis_ty1 = (sn_s16)(cam_ty + 16);

    /* If rows did not change and camera scrolled normally (<=6 tiles in X/Y),
     * restrict redraw strictly to the newly streamed edge columns and/or rows. */
    if (rows == s_b3_prev_pipe_rows && s_b3_prev_tx != -32768 &&
        cam_tx >= (sn_s16)(s_b3_prev_tx - 6) && cam_tx <= (sn_s16)(s_b3_prev_tx + 6) &&
        cam_ty >= (sn_s16)(s_b3_prev_ty - 6) && cam_ty <= (sn_s16)(s_b3_prev_ty + 6)) {
        if (cam_tx > s_b3_prev_tx) {
            sn_s16 ex0 = (sn_s16)(s_b3_prev_tx + 22);
            if (vis_tx1 >= 923 && ex0 <= 957) {
                sync_boss3_pipes_box(ex0, vis_tx1, vis_ty0, vis_ty1, rows, rows);
            }
        } else if (cam_tx < s_b3_prev_tx) {
            sn_s16 ex1 = (sn_s16)(s_b3_prev_tx - 2);
            if (ex1 >= 923 && vis_tx0 <= 957) {
                sync_boss3_pipes_box(vis_tx0, ex1, vis_ty0, vis_ty1, rows, rows);
            }
        }
        if (cam_ty > s_b3_prev_ty) {
            sn_s16 ey0 = (sn_s16)(s_b3_prev_ty + 17);
            if (vis_ty1 >= 259 && ey0 <= 281) {
                sync_boss3_pipes_box(vis_tx0, vis_tx1, ey0, vis_ty1, rows, rows);
            }
        } else if (cam_ty < s_b3_prev_ty) {
            sn_s16 ey1 = (sn_s16)(s_b3_prev_ty - 2);
            if (ey1 >= 259 && vis_ty0 <= 281) {
                sync_boss3_pipes_box(vis_tx0, vis_tx1, vis_ty0, ey1, rows, rows);
            }
        }
        s_b3_prev_tx = cam_tx;
        s_b3_prev_ty = cam_ty;
        return;
    }

    max_rows = (s_b3_prev_tx != -32768)
        ? ((rows > s_b3_prev_pipe_rows) ? rows : s_b3_prev_pipe_rows)
        : 4u;
    sync_boss3_pipes_box(vis_tx0, vis_tx1, vis_ty0, vis_ty1, rows, max_rows);

    s_b3_prev_pipe_rows = rows;
    s_b3_prev_tx = cam_tx;
    s_b3_prev_ty = cam_ty;
}

static void boss_scr2_stream_dyn_tiles(const SnBossScr2Desc *desc, sn_u8 frame) {
    sn_u8  cnt;
    sn_u16 off;
    if (!desc->dyn_tiles || !desc->dyn_frame_cnt || !desc->dyn_frame_off) {
        return;
    }
    cnt = desc->dyn_frame_cnt[frame];
    if (cnt == 0u) {
        return;
    }
    off = desc->dyn_frame_off[frame];
    ngpc_copy_words(
        HW_TILE_DATA + ((u32)desc->dyn_vram_base << 3),
        desc->dyn_tiles + ((u32)off << 3),
        (sn_u16)((sn_u16)cnt << 3)
    );
}

static void boss_scr2_write_rect(const SnBossScr2Desc *desc, sn_u8 frame, sn_u8 hflip, sn_u8 vflip) {
    sn_u8  mw = desc->map_w;
    sn_u8  mh = desc->map_h;
    sn_u16 stride = (sn_u16)((sn_u16)mw * (sn_u16)mh);
    sn_u16 foff = (sn_u16)((sn_u16)frame * stride);
    const sn_u16 *fmap = desc->frame_maps + (sn_u32)foff;
    sn_u16 xor_mask = 0u;
    sn_u8  ty;

    if (hflip != 0u) {
        xor_mask = (sn_u16)(xor_mask | 0x8000u);
    }
    if (vflip != 0u) {
        xor_mask = (sn_u16)(xor_mask | 0x4000u);
    }

    for (ty = 0u; ty < mh; ++ty) {
        sn_u8 src_ty = (vflip != 0u) ? (sn_u8)((mh - 1u) - ty) : ty;
        sn_u16 row_off = (sn_u16)((sn_u16)src_ty * (sn_u16)mw);
        volatile u16 *dst = HW_SCR2_MAP + ((sn_u16)ty << 5);
        const sn_u16 *src_row = fmap + (sn_u32)row_off;
        if (hflip != 0u) {
            ngpc_copy_words_rev_xor(dst, src_row + (sn_u32)(sn_u16)(mw - 1u), (sn_u16)mw, xor_mask);
        } else if (xor_mask != 0u) {
            ngpc_copy_words_xor(dst, src_row, (sn_u16)mw, xor_mask);
        } else {
            ngpc_copy_words(dst, src_row, (sn_u16)mw);
        }
    }
}

void k2ge_stream_boss_scr2_load(sn_u8 boss_id) {
    const SnBossScr2Desc *desc;
    sn_u16 i;

    if (boss_id >= (sn_u8)SN_BOSS_SCR2_COUNT) {
        g_k2ge_boss_scr2_id = (sn_u8)SN_BOSS_SCR2_NONE;
        return;
    }
    desc = &g_boss_scr2_descs[boss_id];
    if (desc->map_w == 0u || desc->map_h == 0u || !desc->frame_maps) {
        g_k2ge_boss_scr2_id = (sn_u8)SN_BOSS_SCR2_NONE;
        return;
    }

    HW_SCR_PRIO = 0x00u; /* SCR1 level FG/pipes in front of SCR2 boss chassis */
    if (desc->pals) {
        ngpc_copy_words(HW_PAL_SCR2 + 16u, desc->pals, SN_BOSS_SCR2_PAL_WORDS);
    }
    if (desc->tiles && desc->tile_count > 0u) {
        ngpc_copy_words(
            HW_TILE_DATA + ((u32)desc->vram_base << 3),
            desc->tiles,
            (sn_u16)(desc->tile_count << 3)
        );
    }

    for (i = 0u; i < (sn_u16)(SCR_MAP_W * SCR_MAP_H); ++i) {
        HW_SCR2_MAP[i] = 0u;
    }

    boss_scr2_stream_dyn_tiles(desc, 0u);
    boss_scr2_write_rect(desc, 0u, 0u, 0u);

    /* Park SCR2 on empty transparent region (cols 12..31, rows 16..30) until first live update */
    HW_SCR2_OFS_X = 96u;
    HW_SCR2_OFS_Y = (u8)((sn_u16)(128 - (sn_s16)VIEW_WIN_Y) & 0xFFu);

    g_k2ge_boss_scr2_id = boss_id;
    s_boss_scr2_desc  = desc;
    s_boss_scr2_frame = 0u;
    s_boss_scr2_hflip = 0u;
    s_boss_scr2_vflip = 0u;
    s_boss_scr2_px_w   = (sn_s16)((sn_u16)desc->map_w << 3);
    s_boss_scr2_px_h   = (sn_s16)((sn_u16)desc->map_h << 3);
    s_boss_scr2_eff_ox = (sn_s16)desc->ox;
    s_boss_scr2_eff_oy = (sn_s16)desc->oy;
}

void k2ge_stream_boss_scr2_update(sn_s16 sx, sn_s16 sy, sn_u8 frame,
                                  sn_u8 hflip, sn_u8 vflip, sn_u8 visible) {
    const SnBossScr2Desc *desc = s_boss_scr2_desc;
    sn_s16 bx_left;
    sn_s16 by_top;
    sn_u8  hf;
    sn_u8  vf;

    if (g_k2ge_boss_scr2_id >= (sn_u8)SN_BOSS_SCR2_COUNT || !desc) {
        return;
    }
    if (frame >= desc->frame_count) {
        frame = 0u;
    }
    hf = (hflip != 0u) ? 1u : 0u;
    vf = (vflip != 0u) ? 1u : 0u;

    if (frame != s_boss_scr2_frame || hf != s_boss_scr2_hflip || vf != s_boss_scr2_vflip) {
        if (frame != s_boss_scr2_frame) {
            boss_scr2_stream_dyn_tiles(desc, frame);
        }
        boss_scr2_write_rect(desc, frame, hf, vf);
        s_boss_scr2_frame = frame;
        s_boss_scr2_hflip = hf;
        s_boss_scr2_vflip = vf;
        s_boss_scr2_eff_ox = hf ? (sn_s16)(s_boss_scr2_px_w - (sn_s16)desc->ox) : (sn_s16)desc->ox;
        s_boss_scr2_eff_oy = vf ? (sn_s16)(s_boss_scr2_px_h - (sn_s16)desc->oy) : (sn_s16)desc->oy;
    }

    if (visible == 0u) {
        HW_SCR2_OFS_X = 96u;
        HW_SCR2_OFS_Y = (u8)((sn_u16)(128 - (sn_s16)VIEW_WIN_Y) & 0xFFu);
        return;
    }

    bx_left = (sn_s16)(sx - s_boss_scr2_eff_ox);
    by_top  = (sn_s16)(sy - s_boss_scr2_eff_oy);

    if (bx_left > (0 - s_boss_scr2_px_w) && bx_left < 160 &&
        by_top  > (0 - s_boss_scr2_px_h) && by_top  < 120) {
        HW_SCR2_OFS_X = (u8)((sn_u16)(0 - bx_left) & 0xFFu);
        HW_SCR2_OFS_Y = (u8)((sn_u16)(0 - ((sn_s16)VIEW_WIN_Y + by_top)) & 0xFFu);
    } else {
        HW_SCR2_OFS_X = 96u;
        HW_SCR2_OFS_Y = (u8)((sn_u16)(128 - (sn_s16)VIEW_WIN_Y) & 0xFFu);
    }
}

void k2ge_stream_boss_scr2_unload(void) {
    g_k2ge_boss_scr2_id = (sn_u8)SN_BOSS_SCR2_NONE;
    s_boss_scr2_desc  = (const SnBossScr2Desc *)0;
    s_boss_scr2_frame = 0xFFu;
    s_boss_scr2_hflip = 0xFFu;
    s_boss_scr2_vflip = 0xFFu;
}

sn_u8 k2ge_stream_boss_scr2_active_id(void) {
    return g_k2ge_boss_scr2_id;
}
