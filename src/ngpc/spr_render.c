#include "spr_render.h"
#include "../hw/ngpc_regs.h"
#include "../../build/gen_assets/nghz_act1_gfx.h"
#include "../../build/gen_assets/nghz_act1_entities.h"

static sn_u8  s_loaded_sonic_frame;
static sn_u16 s_obj_vram_base[NGHZ1_OBJ_SPR_COUNT];
static sn_u8  s_obj_vram_used;

/*
 * 32-tile resident HUD + Pause bitmap font (VRAM 480..511):
 *   0..9  : '0'..'9'
 *   10    : ':'
 *   11    : mini ring icon
 *   12    : mini Sonic life icon
 *   13..28: A B C D E G J L M N O P R S T U
 *   29    : '>'
 *   30    : '-'
 *   31    : solid panel fill (handled in upload_hud_font)
 */
static const sn_u8 s_hud_glyphs[31][8] = {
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
    { 0x00, 0x18, 0x18, 0x00, 0x18, 0x18, 0x00, 0x00 }, /* 10: ':' */
    { 0x3C, 0x66, 0xC3, 0xC3, 0xC3, 0xC3, 0x66, 0x3C }, /* 11: mini ring */
    { 0x1E, 0x3F, 0x7D, 0xFF, 0x7F, 0x3E, 0x1C, 0x00 }, /* 12: mini Sonic life head */
    { 0x3C, 0x66, 0x66, 0x7E, 0x66, 0x66, 0x66, 0x00 }, /* 13: A */
    { 0x7C, 0x66, 0x66, 0x7C, 0x66, 0x66, 0x7C, 0x00 }, /* 14: B */
    { 0x3C, 0x66, 0x60, 0x60, 0x60, 0x66, 0x3C, 0x00 }, /* 15: C */
    { 0x78, 0x6C, 0x66, 0x66, 0x66, 0x6C, 0x78, 0x00 }, /* 16: D */
    { 0x7E, 0x60, 0x60, 0x7C, 0x60, 0x60, 0x7E, 0x00 }, /* 17: E */
    { 0x3C, 0x66, 0x60, 0x6E, 0x66, 0x66, 0x3E, 0x00 }, /* 18: G */
    { 0x1E, 0x0C, 0x0C, 0x0C, 0x6C, 0x6C, 0x38, 0x00 }, /* 19: J */
    { 0x60, 0x60, 0x60, 0x60, 0x60, 0x60, 0x7E, 0x00 }, /* 20: L */
    { 0x63, 0x77, 0x7F, 0x6B, 0x63, 0x63, 0x63, 0x00 }, /* 21: M */
    { 0x66, 0x76, 0x7E, 0x7E, 0x6E, 0x66, 0x66, 0x00 }, /* 22: N */
    { 0x3C, 0x66, 0x66, 0x66, 0x66, 0x66, 0x3C, 0x00 }, /* 23: O */
    { 0x7C, 0x66, 0x66, 0x7C, 0x60, 0x60, 0x60, 0x00 }, /* 24: P */
    { 0x7C, 0x66, 0x66, 0x7C, 0x6C, 0x66, 0x66, 0x00 }, /* 25: R */
    { 0x3C, 0x66, 0x60, 0x3C, 0x06, 0x66, 0x3C, 0x00 }, /* 26: S */
    { 0x7E, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x00 }, /* 27: T */
    { 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x3C, 0x00 }, /* 28: U */
    { 0x30, 0x18, 0x0C, 0x06, 0x0C, 0x18, 0x30, 0x00 }, /* 29: > */
    { 0x00, 0x00, 0x00, 0x7E, 0x00, 0x00, 0x00, 0x00 }  /* 30: - */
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
    volatile u16 *dst;

    for (g = 0u; g < 31u; ++g) {
        sn_u8 fg_idx = (g == 11u || g == 12u || g == 29u) ? 2u : 3u;
        sn_u8 bg_idx = (g >= 13u) ? 1u : 0u; /* solid navy bg for SCR2 Pause letters, transparent+shadow for HUD */
        dst = HW_TILE_DATA + (((u32)NGHZ1_HUD_VRAM_BASE + (u32)g) << 3);
        for (r = 0u; r < 8u; ++r) {
            sn_u8 bits = s_hud_glyphs[g][r];
            sn_u8 drop = (g < 13u && r > 0u) ? (sn_u8)(s_hud_glyphs[g][r - 1u] >> 1) : 0u;
            sn_u16 word = 0u;
            for (c = 0u; c < 8u; ++c) {
                sn_u8 mask = (sn_u8)(0x80u >> c);
                sn_u16 ci = bg_idx;
                if (bits & mask) {
                    ci = fg_idx;
                } else if (drop & mask) {
                    ci = 1u;
                }
                word |= (sn_u16)(ci << (14u - (sn_u16)c * 2u));
            }
            dst[r] = word;
        }
    }

    /* Tile 31 (511): solid dark panel fill (color idx 1 = 0x5555) for SCR2 boxes */
    dst = HW_TILE_DATA + (((u32)NGHZ1_HUD_VRAM_BASE + 31u) << 3);
    for (r = 0u; r < 8u; ++r) {
        dst[r] = 0x5555u;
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

static void reset_obj_vram_cache(void) {
    sn_u8 i;
    for (i = 0u; i < NGHZ1_OBJ_SPR_COUNT; ++i) {
        s_obj_vram_base[i] = 0u;
    }
    s_obj_vram_used = 0u;
}

static sn_u16 ensure_obj_sprite_loaded(sn_u8 spr_id) {
    sn_u16 base;
    sn_u16 start;
    sn_u8  count;
    sn_u8  i;
    const sn_u16 *src;
    volatile u16 *dst;

    if (spr_id >= NGHZ1_OBJ_SPR_COUNT) {
        return 0u;
    }
    base = s_obj_vram_base[spr_id];
    if (base != 0u) {
        return base;
    }

    count = g_nghz1_obj_frame_count[spr_id];
    if (count == 0u || (sn_u16)s_obj_vram_used + (sn_u16)count > NGHZ1_OBJ_VRAM_SIZE) {
        return 0u;
    }

    base = (sn_u16)(NGHZ1_OBJ_VRAM_BASE + (sn_u16)s_obj_vram_used);
    start = g_nghz1_obj_frame_start[spr_id];
    for (i = 0u; i < count; ++i) {
        src = g_nghz1_obj_tiles + ((u32)(start + i) << 3);
        dst = HW_TILE_DATA + (((u32)base + (u32)i) << 3);
        dst[0] = src[0];
        dst[1] = src[1];
        dst[2] = src[2];
        dst[3] = src[3];
        dst[4] = src[4];
        dst[5] = src[5];
        dst[6] = src[6];
        dst[7] = src[7];
    }
    s_obj_vram_base[spr_id] = base;
    s_obj_vram_used = (sn_u8)(s_obj_vram_used + count);
    return base;
}

void spr_render_init(void) {
    sn_u8 i;
    HW_SPR_OFS_X = 0u;
    HW_SPR_OFS_Y = 0u;
    for (i = 0u; i < SPR_MAX; ++i) {
        hide_hw_sprite(i);
    }
    s_loaded_sonic_frame = 0xFFu;
    reset_obj_vram_cache();
    upload_hud_font();
    upload_sonic_frame(0u);
    upload_all_ring_frames();
}

static void draw_ring_16x16(sn_u8 *io_spr_idx, sn_s16 rsx, sn_s16 rsy, sn_u16 ring_vram) {
    sn_u8 idx = *io_spr_idx;
    if (rsx <= -16 || rsx >= 160 || rsy <= -16 || rsy >= 152) {
        return;
    }
    if (rsy > -8 && rsy < 152) {
        if (rsx > -8 && rsx < 160 && idx < SPR_MAX) {
            set_hw_sprite(idx++, (sn_u8)(rsx & 0xFF), (sn_u8)(rsy & 0xFF), (sn_u16)(ring_vram + 0u), 2u, SPR_FRONT);
        }
        if (rsx + 8 > -8 && rsx + 8 < 160 && idx < SPR_MAX) {
            set_hw_sprite(idx++, (sn_u8)((rsx + 8) & 0xFF), (sn_u8)(rsy & 0xFF), (sn_u16)(ring_vram + 1u), 2u, SPR_FRONT);
        }
    }
    if (rsy + 8 > -8 && rsy + 8 < 152) {
        if (rsx > -8 && rsx < 160 && idx < SPR_MAX) {
            set_hw_sprite(idx++, (sn_u8)(rsx & 0xFF), (sn_u8)((rsy + 8) & 0xFF), (sn_u16)(ring_vram + 2u), 2u, SPR_FRONT);
        }
        if (rsx + 8 > -8 && rsx + 8 < 160 && idx < SPR_MAX) {
            set_hw_sprite(idx++, (sn_u8)((rsx + 8) & 0xFF), (sn_u8)((rsy + 8) & 0xFF), (sn_u16)(ring_vram + 3u), 2u, SPR_FRONT);
        }
    }
    *io_spr_idx = idx;
}

void spr_render_hide_all(void) {
    sn_u8 i;
    for (i = 0u; i < SPR_MAX; ++i) {
        hide_hw_sprite(i);
    }
}

void spr_render_hide_gameplay(void) {
    sn_u8 i;
    /* Keep HUD sprites 0..9 visible, hide Sonic/objects/rings behind SCR2 Pause/Clear box */
    for (i = 10u; i < SPR_MAX; ++i) {
        hide_hw_sprite(i);
    }
}

void spr_render_invalidate_obj_cache(void) {
    reset_obj_vram_cache();
}

void spr_render_title_sonic(sn_s16 sx, sn_s16 sy, sn_u8 frame_idx, sn_u8 anim_tick) {
    sn_u8  spr_idx[1];
    sn_u16 start;
    sn_u8  count;
    sn_u8  i;
    sn_u16 ring_vram;

    spr_idx[0] = 0u;
    if (frame_idx >= NGHZ1_SONIC_FRAME_COUNT) {
        frame_idx = 0u;
    }
    upload_sonic_frame(frame_idx);
    start = g_nghz1_sonic_frame_start[frame_idx];
    count = g_nghz1_sonic_frame_count[frame_idx];
    for (i = 0u; i < count && spr_idx[0] < SPR_MAX; ++i) {
        sn_s16 dx = (sn_s16)g_nghz1_sonic_cell_dx[start + i];
        sn_s16 dy = (sn_s16)g_nghz1_sonic_cell_dy[start + i];
        sn_s16 px = sx - 8 - dx;
        sn_s16 py = sy + dy;
        if (px > -8 && px < 160 && py > -8 && py < 152) {
            set_hw_sprite(
                spr_idx[0]++,
                (sn_u8)(px & 0xFF),
                (sn_u8)(py & 0xFF),
                (sn_u16)(NGHZ1_SONIC_VRAM_BASE + i),
                g_nghz1_sonic_cell_pal[start + i],
                (sn_u8)(SPR_FRONT | SPR_HFLIP)
            );
        }
    }

    /* Two spinning Gold Rings flanking Sonic on the Title Screen */
    ring_vram = (sn_u16)(NGHZ1_RING_VRAM_BASE + (sn_u16)(((anim_tick >> 3) & 3u) << 2));
    draw_ring_16x16(spr_idx, sx - 38, sy - 6, ring_vram);
    draw_ring_16x16(spr_idx, sx + 22, sy - 6, ring_vram);

    while (spr_idx[0] < SPR_MAX) {
        hide_hw_sprite(spr_idx[0]++);
    }
}

void spr_render_frame(const SnPlayerState *p, const SnEntityWorld *world, const SnActDesc *act, sn_u8 anim_tick) {
    sn_u8  spr_idx[1];
    sn_s16 cam_x = p->cam_x;
    sn_s16 cam_y = p->cam_y;
    sn_s16 sonic_wx = (sn_s16)(p->qWorldX >> 8);
    sn_s16 sonic_wy = (sn_s16)(p->qWorldY >> 8);
    sn_u8  sonic_frame = p->anim_frame;
    sn_u16 start;
    sn_u8  count;
    sn_u8  i;
    sn_s16 sx_base;
    sn_s16 sy_base;
    sn_u8  flags;
    sn_u16 d_h;
    sn_u16 d_t;
    sn_u16 d_o;
    sn_u16 total_sec;
    sn_u16 mins;
    sn_u16 secs;
    sn_u16 lo;
    sn_u16 hi;
    sn_u16 mid;
    sn_u16 ring_vram;
    sn_u16 first;
    sn_u16 vis_count;
    sn_u16 cur_off;
    sn_u16 step;
    sn_s16 min_rx;
    sn_s16 max_rx;

    spr_idx[0] = 0u;
    upload_sonic_frame(sonic_frame);
    ring_vram = (sn_u16)(NGHZ1_RING_VRAM_BASE + (sn_u16)(((anim_tick >> 3) & 3u) << 2));

    /* 1. Compact 10-sprite HUD:
     *    Top-left  (4): Rings [icon + 3 digits]
     *    Top-right (4): Timer [M : S10 S1]
     *    Bottom-left (2): Lives [Sonic icon + digit] */
    d_h = (p->ring_count / 100u) % 10u;
    d_t = (p->ring_count / 10u) % 10u;
    d_o = p->ring_count % 10u;
    set_hw_sprite(spr_idx[0]++, 6u,  4u, (sn_u16)(NGHZ1_HUD_VRAM_BASE + 11u), 3u, SPR_FRONT);
    set_hw_sprite(spr_idx[0]++, 16u, 4u, (sn_u16)(NGHZ1_HUD_VRAM_BASE + d_h), 3u, SPR_FRONT);
    set_hw_sprite(spr_idx[0]++, 24u, 4u, (sn_u16)(NGHZ1_HUD_VRAM_BASE + d_t), 3u, SPR_FRONT);
    set_hw_sprite(spr_idx[0]++, 32u, 4u, (sn_u16)(NGHZ1_HUD_VRAM_BASE + d_o), 3u, SPR_FRONT);

    total_sec = p->timer_secs;
    mins = total_sec / 60u;
    if (mins > 9u) mins = 9u;
    secs = total_sec % 60u;
    set_hw_sprite(spr_idx[0]++, 122u, 4u, (sn_u16)(NGHZ1_HUD_VRAM_BASE + mins), 3u, SPR_FRONT);
    set_hw_sprite(spr_idx[0]++, 130u, 4u, (sn_u16)(NGHZ1_HUD_VRAM_BASE + 10u), 3u, SPR_FRONT);
    set_hw_sprite(spr_idx[0]++, 138u, 4u, (sn_u16)(NGHZ1_HUD_VRAM_BASE + (secs / 10u)), 3u, SPR_FRONT);
    set_hw_sprite(spr_idx[0]++, 146u, 4u, (sn_u16)(NGHZ1_HUD_VRAM_BASE + (secs % 10u)), 3u, SPR_FRONT);

    set_hw_sprite(spr_idx[0]++, 6u,  140u, (sn_u16)(NGHZ1_HUD_VRAM_BASE + 12u), 0u, SPR_FRONT);
    set_hw_sprite(spr_idx[0]++, 16u, 140u, (sn_u16)(NGHZ1_HUD_VRAM_BASE + (p->lives % 10u)), 3u, SPR_FRONT);

    /* 2. Dual-layer 6-color Sonic sprites (blink during invulnerability frames) */
    if (p->invuln_timer == 0u || (p->invuln_timer & 4u) == 0u) {
        sx_base = sonic_wx - cam_x;
        sy_base = sonic_wy - cam_y;
        flags = p->facing_left ? (sn_u8)SPR_FRONT : (sn_u8)(SPR_FRONT | SPR_HFLIP);

        if (sonic_frame >= NGHZ1_SONIC_FRAME_COUNT) {
            sonic_frame = 0u;
        }
        start = g_nghz1_sonic_frame_start[sonic_frame];
        count = g_nghz1_sonic_frame_count[sonic_frame];
        for (i = 0u; i < count && spr_idx[0] < SPR_MAX; ++i) {
            sn_s16 dx = (sn_s16)g_nghz1_sonic_cell_dx[start + i];
            sn_s16 dy = (sn_s16)g_nghz1_sonic_cell_dy[start + i];
            sn_s16 px = p->facing_left ? (sx_base + dx) : (sx_base - 8 - dx);
            sn_s16 py = sy_base + dy;
            if (px > -8 && px < 160 && py > -8 && py < 152) {
                set_hw_sprite(
                    spr_idx[0]++,
                    (sn_u8)(px & 0xFF),
                    (sn_u8)(py & 0xFF),
                    (sn_u16)(NGHZ1_SONIC_VRAM_BASE + i),
                    g_nghz1_sonic_cell_pal[start + i],
                    flags
                );
            }
        }
    }

    /* 3. Dynamic Stage Objects, Monitors, Badniks, Projectiles, and VFX (48-tile cache) */
    if (world) {
        /* Accumulate total newly needed tiles across distinct uncached sprites this frame */
        sn_u16 pending_tiles = (sn_u16)s_obj_vram_used;
        sn_u32 seen_mask = 0u;
        for (i = 0u; i < world->draw_count; ++i) {
            sn_u8 sid = world->draw_objs[i].spr_id;
            if (sid < NGHZ1_OBJ_SPR_COUNT && s_obj_vram_base[sid] == 0u) {
                sn_u32 bit = (sn_u32)1u << sid;
                if ((seen_mask & bit) == 0u) {
                    seen_mask |= bit;
                    pending_tiles = (sn_u16)(pending_tiles + (sn_u16)g_nghz1_obj_frame_count[sid]);
                }
            }
        }
        if (pending_tiles > NGHZ1_OBJ_VRAM_SIZE) {
            reset_obj_vram_cache();
        }

        for (i = 0u; i < world->draw_count && spr_idx[0] < SPR_MAX; ++i) {
            const SnDrawObj *obj = &world->draw_objs[i];
            sn_u16 vbase = ensure_obj_sprite_loaded(obj->spr_id);
            sn_u16 ostart;
            sn_u8  ocnt;
            sn_u8  c;
            sn_s16 ox = obj->x - cam_x;
            sn_s16 oy = obj->y - cam_y;
            sn_u8  oflags = obj->hflip ? (sn_u8)(SPR_FRONT | SPR_HFLIP) : (sn_u8)SPR_FRONT;

            if (vbase == 0u || ox < -40 || ox > 200 || oy < -48 || oy > 192) {
                continue;
            }
            ostart = g_nghz1_obj_frame_start[obj->spr_id];
            ocnt = g_nghz1_obj_frame_count[obj->spr_id];
            for (c = 0u; c < ocnt && spr_idx[0] < SPR_MAX; ++c) {
                sn_s16 dx = (sn_s16)g_nghz1_obj_cell_dx[ostart + c];
                sn_s16 dy = (sn_s16)g_nghz1_obj_cell_dy[ostart + c];
                sn_s16 px = obj->hflip ? (ox - 8 - dx) : (ox + dx);
                sn_s16 py = oy + dy;
                if (px > -8 && px < 160 && py > -8 && py < 152) {
                    set_hw_sprite(
                        spr_idx[0]++,
                        (sn_u8)(px & 0xFF),
                        (sn_u8)(py & 0xFF),
                        (sn_u16)(vbase + c),
                        g_nghz1_obj_cell_pal[ostart + c],
                        oflags
                    );
                }
            }
        }

        /* 4. Scattered bouncing rings (blink when about to vanish) */
        for (i = 0u; i < SN_MAX_SCATTER_RINGS && spr_idx[0] < SPR_MAX; ++i) {
            const SnScatterRing *sr = &world->scatter[i];
            if (!sr->active) continue;
            if (sr->timer < 60u && (sr->timer & 4u)) continue;
            draw_ring_16x16(
                spr_idx,
                (sn_s16)(sr->qx >> 8) - cam_x - 8,
                (sn_s16)(sr->qy >> 8) - cam_y - 8,
                ring_vram
            );
        }
    }

    /* 5. Visible uncollected stage Gold Rings (binary searched, OAM-rotated if >7) */
    if (act && act->ring_count > 0u) {
        min_rx = cam_x - 16;
        max_rx = cam_x + 176;
        lo = 0u;
        hi = act->ring_count;
        while (lo < hi) {
            mid = (sn_u16)((lo + hi) >> 1);
            if ((sn_s16)act->ring_x[mid] < min_rx) {
                lo = mid + 1u;
            } else {
                hi = mid;
            }
        }

        first = lo;
        vis_count = 0u;
        while (lo < act->ring_count && (sn_s16)act->ring_x[lo] <= max_rx) {
            vis_count++;
            lo++;
        }

        if (vis_count > 0u) {
            if (vis_count > 7u) {
                cur_off = (sn_u16)(anim_tick & 7u);
            } else {
                cur_off = 0u;
            }
            for (step = 0u; step < vis_count && spr_idx[0] < SPR_MAX; ++step) {
                sn_u16 idx = first + cur_off;
                cur_off++;
                if (cur_off >= vis_count) {
                    cur_off = 0u;
                }
                if (p->ring_bits[idx >> 3] & (sn_u8)(1u << (idx & 7u))) {
                    continue;
                }
                draw_ring_16x16(
                    spr_idx,
                    (sn_s16)act->ring_x[idx] - cam_x - 8,
                    (sn_s16)act->ring_y[idx] - cam_y - 8,
                    ring_vram
                );
            }
        }
    }

    /* Hide all unused hardware sprite slots */
    while (spr_idx[0] < SPR_MAX) {
        hide_hw_sprite(spr_idx[0]++);
    }
}
