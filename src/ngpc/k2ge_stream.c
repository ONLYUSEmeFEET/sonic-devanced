#include "k2ge_stream.h"
#include "../hw/ngpc_regs.h"
#include "../core/sn_terrain.h"
#include "../../build/gen_assets/nghz_act1_gfx.h"

/*
 * High-throughput multi-act K2GE FG tile streamer (~4.1 KiB RAM):
 *   - Non-static cache tables shared with src/ngpc/ngpc_fast_asm.asm
 *   - Per-metatile span dispatch: 1 C lookup per 12 tiles, inner loop in TLCS-900/H ASM
 *   - O(1) free-slot stack with clock-hand fallback (zero eviction scans)
 *   - Fixed 32-bit VRAM tile upload (separate u16* -> u32* cast avoids ngpcraft scale bug)
 */
#define SN_MAX_ACT_ROM_TILES 1024u
#define SN_FG_SLOT_END       (NGHZ1_FG_CACHE_BASE + NGHZ1_FG_CACHE_SIZE)

extern void ngpc_k2ge_release_col(sn_u16 map_x, sn_u16 map_y, sn_u16 rows);
extern void ngpc_k2ge_release_row(sn_u16 map_x, sn_u16 map_y, sn_u16 cols);
extern void ngpc_k2ge_draw_col_span(sn_u16 map_x, sn_u16 map_y,
                                    const sn_u16 *mt_tid, const sn_u8 *mt_pal,
                                    sn_u16 count);
extern void ngpc_k2ge_draw_row_span(sn_u16 map_x, sn_u16 map_y,
                                    const sn_u16 *mt_tid, const sn_u8 *mt_pal,
                                    sn_u16 count);

static const SnActDesc *s_act;
sn_u16 g_k2ge_rom_to_vram[SN_MAX_ACT_ROM_TILES];
sn_u16 g_k2ge_slot_ref[SN_FG_SLOT_END];
sn_u16 g_k2ge_free_slots[NGHZ1_FG_CACHE_SIZE];
sn_u16 g_k2ge_free_top;

static sn_u16 s_slot_rom[SN_FG_SLOT_END];
static sn_u16 s_clock_hand;
static sn_s16 s_prev_tx;
static sn_s16 s_prev_ty;

sn_u16 k2ge_cache_load_miss(sn_u16 rom_tid) {
    sn_u16 slot = 0u;
    sn_u16 tries;
    sn_u16 old_rom;
    volatile u16 *dst16;
    const sn_u16 *src16;
    volatile u32 *dst;
    const u32 *src;

    if (rom_tid == 0u || rom_tid >= s_act->rom_fg_tile_count || rom_tid >= SN_MAX_ACT_ROM_TILES) {
        return 0u;
    }

    while (g_k2ge_free_top > 0u) {
        sn_u16 cand = g_k2ge_free_slots[--g_k2ge_free_top];
        if (g_k2ge_slot_ref[cand] == 0u) {
            slot = cand;
            break;
        }
    }

    if (slot == 0u) {
        slot = s_clock_hand;
        for (tries = 0u; tries < NGHZ1_FG_CACHE_SIZE; ++tries) {
            if (g_k2ge_slot_ref[slot] == 0u) {
                break;
            }
            slot++;
            if (slot >= SN_FG_SLOT_END) {
                slot = NGHZ1_FG_CACHE_BASE;
            }
        }
        s_clock_hand = slot + 1u;
        if (s_clock_hand >= SN_FG_SLOT_END) {
            s_clock_hand = NGHZ1_FG_CACHE_BASE;
        }
    }

    old_rom = s_slot_rom[slot];
    if (old_rom != 0u && old_rom < SN_MAX_ACT_ROM_TILES) {
        g_k2ge_rom_to_vram[old_rom] = 0u;
    }

    s_slot_rom[slot] = rom_tid;
    g_k2ge_rom_to_vram[rom_tid] = slot;

    /* Separate u16* pointer arithmetic before u32* cast (ngpcraft drops *2 scale on combined cast) */
    dst16 = HW_TILE_DATA + ((u32)slot << 3);
    src16 = s_act->rom_fg_tiles + ((u32)rom_tid << 3);
    dst = (volatile u32 *)dst16;
    src = (const u32 *)src16;
    dst[0] = src[0];
    dst[1] = src[1];
    dst[2] = src[2];
    dst[3] = src[3];
    return slot;
}

static void draw_column(sn_s16 tx, sn_s16 ty0, sn_s16 rows) {
    const SnActDesc *act = s_act;
    sn_u16 map_w_meta = act->map_w_meta;
    sn_s16 max_tx = (sn_s16)((map_w_meta << 3) + (map_w_meta << 2));
    sn_s16 max_ty = (sn_s16)(((sn_u16)act->map_h_meta << 3) + ((sn_u16)act->map_h_meta << 2));
    sn_u16 map_x = (sn_u16)tx & 31u;
    sn_s16 ty = ty0;
    sn_s16 rem = rows;
    sn_u16 mx;
    sn_u16 rx;
    sn_u16 my;
    sn_u16 ry;

    if (tx < 0 || tx >= max_tx) {
        ngpc_k2ge_release_col(map_x, (sn_u16)ty0 & 31u, (sn_u16)rows);
        return;
    }

    /* Clip top out-of-bounds rows */
    if (ty < 0) {
        sn_s16 clip = (sn_s16)(-ty);
        if (clip > rem) clip = rem;
        ngpc_k2ge_release_col(map_x, (sn_u16)ty & 31u, (sn_u16)clip);
        ty = (sn_s16)(ty + clip);
        rem = (sn_s16)(rem - clip);
    }

    if (rem <= 0) return;

    /* Draw in-bounds metatile spans (at most 2-3 spans per 22-tile column!) */
    if (ty < max_ty) {
        sn_s16 vis = max_ty - ty;
        if (vis > rem) vis = rem;
        mx = (sn_u16)sn_fast_div12_q((sn_u16)tx);
        rx = (sn_u16)((sn_u16)tx - (sn_u16)((mx << 3) + (mx << 2)));
        my = (sn_u16)sn_fast_div12_q((sn_u16)ty);
        ry = (sn_u16)((sn_u16)ty - (sn_u16)((my << 3) + (my << 2)));
        rem = (sn_s16)(rem - vis);

        while (vis > 0) {
            sn_u16 span = (sn_u16)(12u - ry);
            sn_u16 cid;
            sn_u32 base_idx;
            if ((sn_s16)span > vis) span = (sn_u16)vis;
            cid = act->comp_map[(sn_u16)(my * map_w_meta + mx)];
            base_idx = ((sn_u32)cid << 7) + ((sn_u32)cid << 4) + (sn_u32)((sn_u16)((ry << 3) + (ry << 2) + rx));
            ngpc_k2ge_draw_col_span(
                map_x, (sn_u16)ty & 31u,
                act->fg_meta_tid + base_idx,
                act->fg_meta_pal + base_idx,
                span
            );
            ty = (sn_s16)(ty + (sn_s16)span);
            vis = (sn_s16)(vis - (sn_s16)span);
            my++;
            ry = 0u;
        }
    }

    /* Clip bottom out-of-bounds rows */
    if (rem > 0) {
        ngpc_k2ge_release_col(map_x, (sn_u16)ty & 31u, (sn_u16)rem);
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
        ngpc_k2ge_release_row((sn_u16)tx0 & 31u, map_y, (sn_u16)cols);
        return;
    }

    /* Clip left out-of-bounds columns */
    if (tx < 0) {
        sn_s16 clip = (sn_s16)(-tx);
        if (clip > rem) clip = rem;
        ngpc_k2ge_release_row((sn_u16)tx & 31u, map_y, (sn_u16)clip);
        tx = (sn_s16)(tx + clip);
        rem = (sn_s16)(rem - clip);
    }

    if (rem <= 0) return;

    /* Draw in-bounds metatile spans (at most 2-3 spans per 23-tile row!) */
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
                act->fg_meta_pal + base_idx,
                span
            );
            tx = (sn_s16)(tx + (sn_s16)span);
            vis = (sn_s16)(vis - (sn_s16)span);
            mx++;
            rx = 0u;
        }
    }

    /* Clip right out-of-bounds columns */
    if (rem > 0) {
        ngpc_k2ge_release_row((sn_u16)tx & 31u, map_y, (sn_u16)rem);
    }
}

static void reset_free_slots(void) {
    sn_u16 i;
    g_k2ge_free_top = 0u;
    for (i = NGHZ1_FG_CACHE_BASE; i < (sn_u16)SN_FG_SLOT_END; ++i) {
        g_k2ge_free_slots[g_k2ge_free_top++] = i;
    }
    s_clock_hand = NGHZ1_FG_CACHE_BASE;
}

void k2ge_stream_init(void) {
    sn_u16 i;

    s_act = sn_act_get(SN_ACT_NGHZ_1);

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

    HW_PAL_SCR2[0] = 0x0000u;
    HW_PAL_SCR2[1] = 0x0410u;
    HW_PAL_SCR2[2] = 0x00DFu;
    HW_PAL_SCR2[3] = 0x0FFFu;

    HW_PAL_SCR2[4] = 0x0000u;
    HW_PAL_SCR2[5] = 0x0410u;
    HW_PAL_SCR2[6] = 0x0F51u;
    HW_PAL_SCR2[7] = 0x00DFu;

    HW_PAL_SCR2[8]  = 0x0000u;
    HW_PAL_SCR2[9]  = 0x0410u;
    HW_PAL_SCR2[10] = 0x0FFFu;
    HW_PAL_SCR2[11] = 0x02F4u;

    for (i = 0u; i < SN_MAX_ACT_ROM_TILES; ++i) {
        g_k2ge_rom_to_vram[i] = 0u;
    }
    for (i = 0u; i < (sn_u16)SN_FG_SLOT_END; ++i) {
        s_slot_rom[i] = 0u;
        g_k2ge_slot_ref[i] = 0u;
    }

    reset_free_slots();
    s_prev_tx = -1000;
    s_prev_ty = -1000;
}

void k2ge_stream_set_act(const SnActDesc *act) {
    sn_u16 i;
    s_act = act;
    if (!act) {
        return;
    }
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

void k2ge_stream_clear_scr1(void) {
    sn_u16 i;
    for (i = 0u; i < (sn_u16)(SCR_MAP_W * SCR_MAP_H); ++i) {
        HW_SCR1_MAP[i] = 0u;
    }
    for (i = 0u; i < SN_MAX_ACT_ROM_TILES; ++i) {
        g_k2ge_rom_to_vram[i] = 0u;
    }
    for (i = 0u; i < (sn_u16)SN_FG_SLOT_END; ++i) {
        s_slot_rom[i] = 0u;
        g_k2ge_slot_ref[i] = 0u;
    }
    reset_free_slots();
    s_prev_tx = -1000;
    s_prev_ty = -1000;
    HW_SCR1_OFS_X = 0u;
    HW_SCR1_OFS_Y = 0u;
}

void k2ge_stream_reset_view(sn_s16 cam_x, sn_s16 cam_y) {
    sn_s16 tx0 = cam_x >> 3;
    sn_s16 ty0 = cam_y >> 3;
    sn_s16 rows = 20;
    sn_s16 c;

    k2ge_stream_clear_scr1();
    if (!s_act) {
        return;
    }

    for (c = -1; c < 22; ++c) {
        draw_column(tx0 + c, ty0 - 1, rows + 2);
    }

    s_prev_tx = tx0;
    s_prev_ty = ty0;

    HW_SCR1_OFS_X = (u8)((sn_u16)cam_x & 0xFFu);
    HW_SCR1_OFS_Y = (u8)((sn_u16)cam_y & 0xFFu);
    HW_SCR2_OFS_X = 0u;
    HW_SCR2_OFS_Y = 0u;
}

void k2ge_stream_update(sn_s16 cam_x, sn_s16 cam_y) {
    sn_s16 tx0 = cam_x >> 3;
    sn_s16 ty0 = cam_y >> 3;
    sn_s16 dx = tx0 - s_prev_tx;
    sn_s16 dy = ty0 - s_prev_ty;
    sn_s16 rows = 20;

    if (!s_act) {
        return;
    }

    if (dx < -4 || dx > 4 || dy < -4 || dy > 4) {
        k2ge_stream_reset_view(cam_x, cam_y);
        return;
    }

    while (s_prev_tx < tx0) {
        ngpc_k2ge_release_col((sn_u16)(s_prev_tx - 1) & 31u, (sn_u16)(s_prev_ty - 1) & 31u, (sn_u16)(rows + 2));
        s_prev_tx++;
        draw_column(s_prev_tx + 21, ty0 - 1, rows + 2);
    }
    while (s_prev_tx > tx0) {
        ngpc_k2ge_release_col((sn_u16)(s_prev_tx + 21) & 31u, (sn_u16)(s_prev_ty - 1) & 31u, (sn_u16)(rows + 2));
        s_prev_tx--;
        draw_column(s_prev_tx - 1, ty0 - 1, rows + 2);
    }

    while (s_prev_ty < ty0) {
        ngpc_k2ge_release_row((sn_u16)(s_prev_tx - 1) & 31u, (sn_u16)(s_prev_ty - 1) & 31u, 23u);
        s_prev_ty++;
        draw_row(tx0 - 1, 23, s_prev_ty + rows);
    }
    while (s_prev_ty > ty0) {
        ngpc_k2ge_release_row((sn_u16)(s_prev_tx - 1) & 31u, (sn_u16)(s_prev_ty + rows) & 31u, 23u);
        s_prev_ty--;
        draw_row(tx0 - 1, 23, s_prev_ty - 1);
    }

    HW_SCR1_OFS_X = (u8)((sn_u16)cam_x & 0xFFu);
    HW_SCR1_OFS_Y = (u8)((sn_u16)cam_y & 0xFFu);
}
