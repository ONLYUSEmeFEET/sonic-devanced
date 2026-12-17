#include "k2ge_stream.h"
#include "../hw/ngpc_regs.h"
#include "../../build/gen_assets/nghz_act1_coll.h"
#include "../../build/gen_assets/nghz_act1_gfx.h"

/*
 * Static RAM footprint (~3.0 KiB of 11 KiB NGPC user RAM):
 *   s_rom_to_vram[787] : 1,574 bytes (O(1) ROM tile -> K2GE VRAM slot 1..383)
 *   s_slot_rom[384]    :   768 bytes (reverse map: VRAM slot -> ROM tile)
 *   s_slot_ref[384]    :   768 bytes (exact reference count in live 32x32 HW_SCR1_MAP)
 * Old slot IDs are read directly from HW_SCR1_MAP[cell] & 0x01FFu in VBlank (zero shadow RAM).
 */
static sn_u16 s_rom_to_vram[NGHZ1_ROM_FG_TILE_COUNT];
static sn_u16 s_slot_rom[NGHZ1_FG_CACHE_BASE + NGHZ1_FG_CACHE_SIZE];
static sn_u16 s_slot_ref[NGHZ1_FG_CACHE_BASE + NGHZ1_FG_CACHE_SIZE];
static sn_u16 s_clock_hand;

static sn_s16 s_prev_tx;
static sn_s16 s_prev_ty;

static void release_map_cell(sn_u16 cell) {
    sn_u16 old_slot = HW_SCR1_MAP[cell] & 0x01FFu;
    if (old_slot != 0u && old_slot < (sn_u16)(NGHZ1_FG_CACHE_BASE + NGHZ1_FG_CACHE_SIZE) && s_slot_ref[old_slot] > 0u) {
        s_slot_ref[old_slot]--;
    }
    HW_SCR1_MAP[cell] = 0u;
}

static void upload_rom_tile_to_vram(sn_u16 vram_slot, sn_u16 rom_tid) {
    volatile u16 *dst = HW_TILE_DATA + ((u32)vram_slot << 3);
    const sn_u16 *src = g_nghz1_rom_fg_tiles + ((u32)rom_tid << 3);
    dst[0] = src[0];
    dst[1] = src[1];
    dst[2] = src[2];
    dst[3] = src[3];
    dst[4] = src[4];
    dst[5] = src[5];
    dst[6] = src[6];
    dst[7] = src[7];
}

static sn_u16 cache_get_or_load(sn_u16 rom_tid) {
    sn_u16 slot;
    sn_u16 tries;
    sn_u16 old_rom;

    if (rom_tid == 0u || rom_tid >= NGHZ1_ROM_FG_TILE_COUNT) {
        return 0u;
    }

    slot = s_rom_to_vram[rom_tid];
    if (slot != 0u) {
        return slot;
    }

    /* Reference-counted eviction: never evict a slot referenced by any live SCR1 map cell */
    slot = s_clock_hand;
    for (tries = 0u; tries < NGHZ1_FG_CACHE_SIZE; ++tries) {
        if (s_slot_ref[slot] == 0u) {
            break;
        }
        slot++;
        if (slot >= NGHZ1_FG_CACHE_BASE + NGHZ1_FG_CACHE_SIZE) {
            slot = NGHZ1_FG_CACHE_BASE;
        }
    }

    old_rom = s_slot_rom[slot];
    if (old_rom != 0u && old_rom < NGHZ1_ROM_FG_TILE_COUNT) {
        s_rom_to_vram[old_rom] = 0u;
    }

    s_slot_rom[slot] = rom_tid;
    s_rom_to_vram[rom_tid] = slot;

    s_clock_hand = slot + 1u;
    if (s_clock_hand >= NGHZ1_FG_CACHE_BASE + NGHZ1_FG_CACHE_SIZE) {
        s_clock_hand = NGHZ1_FG_CACHE_BASE;
    }

    upload_rom_tile_to_vram(slot, rom_tid);
    return slot;
}

static void draw_world_tile_pre(sn_s16 tx, sn_s16 ty, sn_s16 mx, sn_s16 rx, sn_s16 my, sn_s16 ry) {
    sn_u16 map_x = (sn_u16)tx & 31u;
    sn_u16 map_y = (sn_u16)ty & 31u;
    sn_u16 cell = (sn_u16)((map_y << 5) | map_x);
    sn_u16 old_slot;
    sn_u16 scr_entry;
    sn_u16 cid;
    sn_u32 cell_idx;
    const sn_u16 *tid_ptr;
    const sn_u8  *pal_ptr;
    sn_u16 tid_word;
    sn_u16 rom_tid;
    sn_u16 vram_tid = 0u;
    sn_u8  pal;
    sn_u8  hf;
    sn_u8  vf;

    /* Decrement old refcount directly from HW_SCR1_MAP so freed slots reclaim immediately */
    old_slot = HW_SCR1_MAP[cell] & 0x01FFu;
    if (old_slot != 0u && old_slot < (sn_u16)(NGHZ1_FG_CACHE_BASE + NGHZ1_FG_CACHE_SIZE) && s_slot_ref[old_slot] > 0u) {
        s_slot_ref[old_slot]--;
    }

    cid = g_nghz1_comp_map[(sn_u16)my * NGHZ1_MAP_W_META + (sn_u16)mx];
    cell_idx = (sn_u32)cid * 144u + (sn_u32)(ry * 12 + rx);
    tid_ptr = g_nghz1_fg_meta_tid + cell_idx;
    tid_word = *tid_ptr;
    rom_tid = tid_word & 0x0FFFu;

    if (rom_tid == 0u) {
        scr_entry = 0u;
    } else {
        vram_tid = cache_get_or_load(rom_tid);
        s_slot_ref[vram_tid]++;
        pal_ptr = g_nghz1_fg_meta_pal + cell_idx;
        pal = *pal_ptr;
        hf = (sn_u8)((tid_word >> 15) & 1u);
        vf = (sn_u8)((tid_word >> 14) & 1u);
        scr_entry = SCR_ENTRY(vram_tid, pal, hf, vf);
    }

    HW_SCR1_MAP[cell] = scr_entry;
}

static void draw_column(sn_s16 tx, sn_s16 ty0, sn_s16 rows) {
    sn_s16 r;
    sn_s16 mx;
    sn_s16 rx;
    sn_s16 my;
    sn_s16 ry;
    sn_s16 ty;
    sn_u16 map_x = (sn_u16)tx & 31u;

    if (tx < 0 || tx >= (sn_s16)(NGHZ1_MAP_W_META * 12u)) {
        for (r = 0; r < rows; ++r) {
            release_map_cell((sn_u16)((((sn_u16)(ty0 + r) & 31u) << 5) | map_x));
        }
        return;
    }

    mx = tx / 12;
    rx = tx - mx * 12;
    my = -1;
    ry = 0;

    for (r = 0; r < rows; ++r) {
        ty = ty0 + r;
        if (ty < 0 || ty >= (sn_s16)(NGHZ1_MAP_H_META * 12u)) {
            release_map_cell((sn_u16)((((sn_u16)ty & 31u) << 5) | map_x));
            my = -1;
            continue;
        }
        if (my < 0) {
            my = ty / 12;
            ry = ty - my * 12;
        } else {
            ry++;
            if (ry >= 12) {
                ry = 0;
                my++;
            }
        }
        draw_world_tile_pre(tx, ty, mx, rx, my, ry);
    }
}

static void draw_row(sn_s16 tx0, sn_s16 cols, sn_s16 ty) {
    sn_s16 c;
    sn_s16 mx;
    sn_s16 rx;
    sn_s16 my;
    sn_s16 ry;
    sn_s16 tx;
    sn_u16 map_y = (sn_u16)ty & 31u;

    if (ty < 0 || ty >= (sn_s16)(NGHZ1_MAP_H_META * 12u)) {
        for (c = 0; c < cols; ++c) {
            release_map_cell((sn_u16)((map_y << 5) | ((sn_u16)(tx0 + c) & 31u)));
        }
        return;
    }

    my = ty / 12;
    ry = ty - my * 12;
    mx = -1;
    rx = 0;

    for (c = 0; c < cols; ++c) {
        tx = tx0 + c;
        if (tx < 0 || tx >= (sn_s16)(NGHZ1_MAP_W_META * 12u)) {
            release_map_cell((sn_u16)((map_y << 5) | ((sn_u16)tx & 31u)));
            mx = -1;
            continue;
        }
        if (mx < 0) {
            mx = tx / 12;
            rx = tx - mx * 12;
        } else {
            rx++;
            if (rx >= 12) {
                rx = 0;
                mx++;
            }
        }
        draw_world_tile_pre(tx, ty, mx, rx, my, ry);
    }
}

void k2ge_stream_init(void) {
    sn_u16 i;

    /* Clear blank tile 0 in K2GE tile RAM */
    for (i = 0u; i < 8u; ++i) {
        HW_TILE_DATA[i] = 0u;
    }

    /* Clear both scroll plane tilemaps (SCR2 stays blank for Option A solid sky) */
    for (i = 0u; i < (sn_u16)(SCR_MAP_W * SCR_MAP_H); ++i) {
        HW_SCR1_MAP[i] = 0u;
        HW_SCR2_MAP[i] = 0u;
    }

    /* Load Option A tropical sky backdrop, SCR1 and SPR palettes */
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

    /* SCR2 palette 0 for crisp Pause & Act Clear overlays (dark panel, gold, white) */
    HW_PAL_SCR2[0] = 0x0000u;
    HW_PAL_SCR2[1] = 0x0410u; /* deep navy panel fill */
    HW_PAL_SCR2[2] = 0x00DFu; /* bright gold accent */
    HW_PAL_SCR2[3] = 0x0FFFu; /* crisp white text */

    /* Reset dynamic FG VRAM cache and reference counts */
    for (i = 0u; i < NGHZ1_ROM_FG_TILE_COUNT; ++i) {
        s_rom_to_vram[i] = 0u;
    }
    for (i = 0u; i < (sn_u16)(NGHZ1_FG_CACHE_BASE + NGHZ1_FG_CACHE_SIZE); ++i) {
        s_slot_rom[i] = 0u;
        s_slot_ref[i] = 0u;
    }

    s_clock_hand = NGHZ1_FG_CACHE_BASE;
    s_prev_tx = -1000;
    s_prev_ty = -1000;
}

void k2ge_stream_reset_view(sn_s16 cam_x, sn_s16 cam_y) {
    sn_s16 tx0 = cam_x >> 3;
    sn_s16 ty0 = cam_y >> 3;
    sn_s16 rows = 20; /* 152 px / 8 = 19 rows + 1 partial scroll row */
    sn_u16 i;
    sn_s16 c;

    /* Clear all 1,024 SCR1 cells and reset cache tables so stale off-screen cells never pin slots */
    for (i = 0u; i < (sn_u16)(SCR_MAP_W * SCR_MAP_H); ++i) {
        HW_SCR1_MAP[i] = 0u;
    }
    for (i = 0u; i < NGHZ1_ROM_FG_TILE_COUNT; ++i) {
        s_rom_to_vram[i] = 0u;
    }
    for (i = 0u; i < (sn_u16)(NGHZ1_FG_CACHE_BASE + NGHZ1_FG_CACHE_SIZE); ++i) {
        s_slot_rom[i] = 0u;
        s_slot_ref[i] = 0u;
    }
    s_clock_hand = NGHZ1_FG_CACHE_BASE;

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

    /* Full redraw on teleport or respawn */
    if (dx < -4 || dx > 4 || dy < -4 || dy > 4) {
        k2ge_stream_reset_view(cam_x, cam_y);
        return;
    }

    /* Stream newly entered columns */
    while (s_prev_tx < tx0) {
        s_prev_tx++;
        draw_column(s_prev_tx + 21, ty0 - 1, rows + 2);
    }
    while (s_prev_tx > tx0) {
        s_prev_tx--;
        draw_column(s_prev_tx - 1, ty0 - 1, rows + 2);
    }

    /* Stream newly entered rows */
    while (s_prev_ty < ty0) {
        s_prev_ty++;
        draw_row(tx0 - 1, 23, s_prev_ty + rows);
    }
    while (s_prev_ty > ty0) {
        s_prev_ty--;
        draw_row(tx0 - 1, 23, s_prev_ty - 1);
    }

    HW_SCR1_OFS_X = (u8)((sn_u16)cam_x & 0xFFu);
    HW_SCR1_OFS_Y = (u8)((sn_u16)cam_y & 0xFFu);
}
