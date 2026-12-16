#include "spr_render.h"
#include "../hw/ngpc_regs.h"
#include "../../build/gen_assets/nghz_act1_gfx.h"

static sn_u8 s_loaded_sonic_frame;

/* Clean 8x8 1bpp bitmap font for HUD digits '0'..'9' and mini ring icon (11 glyphs) */
static const sn_u8 s_hud_glyphs[11][8] = {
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
    { 0x3C, 0x66, 0xC3, 0xC3, 0xC3, 0xC3, 0x66, 0x3C }  /* mini ring icon */
};

static void set_hw_sprite(sn_u8 id, sn_u8 x, sn_u8 y, sn_u16 tile, sn_u8 pal, sn_u8 flags) {
    volatile u8 *s = HW_SPR_DATA + ((u16)id << 2);
    s[0] = (u8)(tile & 0xFFu);
    s[1] = (u8)(flags | (u8)((tile >> 8) & 1u));
    s[2] = x;
    s[3] = y;
    HW_SPR_PAL[id] = (u8)(pal & 0x0Fu);
}

static void hide_hw_sprite(sn_u8 id) {
    HW_SPR_DATA[((u16)id << 2) + 1u] = 0u;
}

static void upload_hud_font(void) {
    sn_u8 g;
    sn_u8 r;
    sn_u8 c;
    for (g = 0u; g < 11u; ++g) {
        volatile u16 *dst = HW_TILE_DATA + (((u32)NGHZ1_HUD_VRAM_BASE + (u32)g) << 3);
        sn_u8 fg_idx = (g == 10u) ? 2u : 3u; /* gold for mini ring, white for digits */
        for (r = 0u; r < 8u; ++r) {
            sn_u8 bits = s_hud_glyphs[g][r];
            sn_u8 drop = (r > 0u) ? (sn_u8)(s_hud_glyphs[g][r - 1u] >> 1) : 0u;
            sn_u16 word = 0u;
            for (c = 0u; c < 8u; ++c) {
                sn_u8 mask = (sn_u8)(0x80u >> c);
                sn_u16 ci = 0u;
                if (bits & mask) {
                    ci = fg_idx;
                } else if (drop & mask) {
                    ci = 1u; /* dark drop shadow for legibility on bright sky */
                }
                word |= (sn_u16)(ci << (14u - (sn_u16)c * 2u));
            }
            dst[r] = word;
        }
    }
}

static void upload_sonic_frame(sn_u8 frame_idx) {
    sn_u16 start;
    sn_u8  count;
    sn_u8  i;
    const sn_u16 *src;
    volatile u16 *dst;

    if (frame_idx >= NGHZ1_SONIC_FRAME_COUNT) {
        frame_idx = 0u;
    }
    if (frame_idx == s_loaded_sonic_frame) {
        return;
    }

    start = g_nghz1_sonic_frame_start[frame_idx];
    count = g_nghz1_sonic_frame_count[frame_idx];
    for (i = 0u; i < count; ++i) {
        src = g_nghz1_sonic_tiles + ((u32)(start + i) << 3);
        dst = HW_TILE_DATA + (((u32)NGHZ1_SONIC_VRAM_BASE + (u32)i) << 3);
        dst[0] = src[0];
        dst[1] = src[1];
        dst[2] = src[2];
        dst[3] = src[3];
        dst[4] = src[4];
        dst[5] = src[5];
        dst[6] = src[6];
        dst[7] = src[7];
    }
    s_loaded_sonic_frame = frame_idx;
}

static void upload_all_ring_frames(void) {
    sn_u8 i;
    const sn_u16 *src;
    volatile u16 *dst;

    /* Pre-upload all 4 animated Gold Ring frames (16 tiles: 480..495) once at boot */
    for (i = 0u; i < 16u; ++i) {
        src = g_nghz1_ring_tiles + ((u32)i << 3);
        dst = HW_TILE_DATA + (((u32)NGHZ1_RING_VRAM_BASE + (u32)i) << 3);
        dst[0] = src[0];
        dst[1] = src[1];
        dst[2] = src[2];
        dst[3] = src[3];
        dst[4] = src[4];
        dst[5] = src[5];
        dst[6] = src[6];
        dst[7] = src[7];
    }
}

void spr_render_init(void) {
    sn_u8 i;
    HW_SPR_OFS_X = 0u;
    HW_SPR_OFS_Y = 0u;
    for (i = 0u; i < SPR_MAX; ++i) {
        hide_hw_sprite(i);
    }
    s_loaded_sonic_frame = 0xFFu;
    upload_hud_font();
    upload_sonic_frame(0u);
    upload_all_ring_frames();
}

void spr_render_frame(sn_s16 cam_x, sn_s16 cam_y, sn_u8 win_y, sn_u8 win_h,
                      sn_s16 sonic_wx, sn_s16 sonic_wy, sn_u8 sonic_frame, sn_u8 facing_left,
                      const sn_u8 *ring_collected_bits, sn_u16 ring_count, sn_u8 anim_tick) {
    sn_u8  spr_idx = 0u;
    sn_u16 start;
    sn_u8  count;
    sn_u8  i;
    sn_s16 sx_base;
    sn_s16 sy_base;
    sn_u8  flags;
    sn_u16 d_h;
    sn_u16 d_t;
    sn_u16 d_o;
    sn_u16 lo;
    sn_u16 hi;
    sn_u16 mid;
    sn_u16 ring_vram;
    sn_u16 first;
    sn_u16 vis_count;
    sn_u16 cur_off;
    sn_u16 step;
    sn_s16 win_top = (sn_s16)win_y;
    sn_s16 win_bot = (sn_s16)win_y + (sn_s16)win_h;
    sn_s16 min_rx;
    sn_s16 max_rx;

    upload_sonic_frame(sonic_frame);
    ring_vram = (sn_u16)(NGHZ1_RING_VRAM_BASE + (sn_u16)(((anim_tick >> 3) & 3u) << 2));

    /* 1. HUD ring counter (4 sprites at top-left inside active LetterBox window) */
    d_h = (ring_count / 100u) % 10u;
    d_t = (ring_count / 10u) % 10u;
    d_o = ring_count % 10u;
    set_hw_sprite(spr_idx++, 6u,  (sn_u8)(win_y + 4u), (sn_u16)(NGHZ1_HUD_VRAM_BASE + 10u), 3u, SPR_FRONT);
    set_hw_sprite(spr_idx++, 16u, (sn_u8)(win_y + 4u), (sn_u16)(NGHZ1_HUD_VRAM_BASE + d_h), 3u, SPR_FRONT);
    set_hw_sprite(spr_idx++, 24u, (sn_u8)(win_y + 4u), (sn_u16)(NGHZ1_HUD_VRAM_BASE + d_t), 3u, SPR_FRONT);
    set_hw_sprite(spr_idx++, 32u, (sn_u8)(win_y + 4u), (sn_u16)(NGHZ1_HUD_VRAM_BASE + d_o), 3u, SPR_FRONT);

    /* 2. Dual-layer 6-color Sonic sprites (retail action_char4.bin art faces LEFT by default,
     *    so mirror horizontally when facing RIGHT!) */
    sx_base = sonic_wx - cam_x;
    sy_base = (sonic_wy - cam_y) + (sn_s16)win_y;
    flags = facing_left ? (sn_u8)SPR_FRONT : (sn_u8)(SPR_FRONT | SPR_HFLIP);

    if (sonic_frame >= NGHZ1_SONIC_FRAME_COUNT) {
        sonic_frame = 0u;
    }
    start = g_nghz1_sonic_frame_start[sonic_frame];
    count = g_nghz1_sonic_frame_count[sonic_frame];
    for (i = 0u; i < count && spr_idx < SPR_MAX; ++i) {
        sn_s16 dx = (sn_s16)g_nghz1_sonic_cell_dx[start + i];
        sn_s16 dy = (sn_s16)g_nghz1_sonic_cell_dy[start + i];
        sn_s16 px = facing_left ? (sx_base + dx) : (sx_base - 8 - dx);
        sn_s16 py = sy_base + dy;
        if (px > -8 && px < 160 && py > win_top - 8 && py < win_bot) {
            set_hw_sprite(
                spr_idx++,
                (sn_u8)(px & 0xFF),
                (sn_u8)(py & 0xFF),
                (sn_u16)(NGHZ1_SONIC_VRAM_BASE + i),
                g_nghz1_sonic_cell_pal[start + i],
                flags
            );
        }
    }

    /* 3. Visible uncollected Gold Rings (OAM-rotated & per-tile clipped to minimize CHAR_OVR) */
    min_rx = cam_x - 16;
    max_rx = cam_x + 176;
    lo = 0u;
    hi = NGHZ1_RING_SPAWN_COUNT;
    while (lo < hi) {
        mid = (sn_u16)((lo + hi) >> 1);
        if ((sn_s16)g_nghz1_ring_spawn_x[mid] < min_rx) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }

    first = lo;
    vis_count = 0u;
    while (lo < NGHZ1_RING_SPAWN_COUNT && (sn_s16)g_nghz1_ring_spawn_x[lo] <= max_rx) {
        vis_count++;
        lo++;
    }

    if (vis_count > 0u) {
        if (vis_count > 7u) {
            cur_off = (sn_u16)(anim_tick & 7u);
            while (cur_off >= vis_count) {
                cur_off -= vis_count;
            }
        } else {
            cur_off = 0u;
        }
        for (step = 0u; step < vis_count && spr_idx < SPR_MAX; ++step) {
            sn_u16 idx = first + cur_off;
            sn_s16 rwx;
            sn_s16 rwy;
            sn_s16 rsx;
            sn_s16 rsy;
            cur_off++;
            if (cur_off >= vis_count) {
                cur_off = 0u;
            }
            if (ring_collected_bits[idx >> 3] & (sn_u8)(1u << (idx & 7u))) {
                continue;
            }
            rwx = (sn_s16)g_nghz1_ring_spawn_x[idx];
            rwy = (sn_s16)g_nghz1_ring_spawn_y[idx];
            rsx = rwx - cam_x - 8;
            rsy = (rwy - cam_y - 8) + win_top;
            if (rsx <= -16 || rsx >= 160 || rsy <= win_top - 16 || rsy >= win_bot) {
                continue;
            }
            if (rsy > win_top - 8 && rsy < win_bot) {
                if (rsx > -8 && rsx < 160 && spr_idx < SPR_MAX) {
                    set_hw_sprite(spr_idx++, (sn_u8)(rsx & 0xFF), (sn_u8)(rsy & 0xFF), (sn_u16)(ring_vram + 0u), 2u, SPR_FRONT);
                }
                if (rsx + 8 > -8 && rsx + 8 < 160 && spr_idx < SPR_MAX) {
                    set_hw_sprite(spr_idx++, (sn_u8)((rsx + 8) & 0xFF), (sn_u8)(rsy & 0xFF), (sn_u16)(ring_vram + 1u), 2u, SPR_FRONT);
                }
            }
            if (rsy + 8 > win_top - 8 && rsy + 8 < win_bot) {
                if (rsx > -8 && rsx < 160 && spr_idx < SPR_MAX) {
                    set_hw_sprite(spr_idx++, (sn_u8)(rsx & 0xFF), (sn_u8)((rsy + 8) & 0xFF), (sn_u16)(ring_vram + 2u), 2u, SPR_FRONT);
                }
                if (rsx + 8 > -8 && rsx + 8 < 160 && spr_idx < SPR_MAX) {
                    set_hw_sprite(spr_idx++, (sn_u8)((rsx + 8) & 0xFF), (sn_u8)((rsy + 8) & 0xFF), (sn_u16)(ring_vram + 3u), 2u, SPR_FRONT);
                }
            }
        }
    }

    /* Hide all unused hardware sprite slots */
    while (spr_idx < SPR_MAX) {
        hide_hw_sprite(spr_idx++);
    }
}
