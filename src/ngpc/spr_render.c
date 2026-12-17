#include "spr_render.h"
#include "../hw/ngpc_regs.h"
#include "../../build/gen_assets/nghz_act1_gfx.h"
#include "../../build/gen_assets/nghz_act1_entities.h"

/*
 * High-speed K2GE sprite renderer for Sonic Devanced (160x152):
 *   - Zero divisions in VBlank (cached BCD HUD digits recomputed only on value change)
 *   - 32-bit u32 VRAM tile uploads (4 longwords per 8x8 tile)
 *   - Priority-preserving round-robin OAM flicker rotation:
 *       HUD (0..9) -> Sonic -> Boss (never flicker)
 *       Dynamic enemies/objects/rings rotate start order when dense
 */

static sn_u8  s_loaded_sonic_frame;
static sn_u16 s_obj_vram_base[NGHZ1_OBJ_SPR_COUNT];
static sn_u8  s_obj_vram_used;
static sn_u8  s_oam_rot;

/* Cached BCD HUD digits (updated only when rings/timer/lives change) */
static sn_u16 s_hud_ring_val;
static sn_u8  s_hud_r2;
static sn_u8  s_hud_r1;
static sn_u8  s_hud_r0;
static sn_u16 s_hud_sec_val;
static sn_u8  s_hud_m;
static sn_u8  s_hud_s10;
static sn_u8  s_hud_s1;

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

static void copy_tile_u32(volatile u16 *dst16, const sn_u16 *src16) {
    volatile u32 *d = (volatile u32 *)dst16;
    const u32 *s = (const u32 *)src16;
    d[0] = s[0];
    d[1] = s[1];
    d[2] = s[2];
    d[3] = s[3];
}

static void update_hud_ring_bcd(sn_u16 val) {
    sn_u8 h = 0u;
    sn_u8 t = 0u;
    if (val > 999u) val = 999u;
    s_hud_ring_val = val;
    while (val >= 100u) { val = (sn_u16)(val - 100u); h++; }
    while (val >= 10u)  { val = (sn_u16)(val - 10u);  t++; }
    s_hud_r2 = h;
    s_hud_r1 = t;
    s_hud_r0 = (sn_u8)val;
}

static void update_hud_sec_bcd(sn_u16 sec) {
    sn_u8 m = 0u;
    sn_u8 s10 = 0u;
    s_hud_sec_val = sec;
    while (sec >= 60u && m < 9u) { sec = (sn_u16)(sec - 60u); m++; }
    if (sec >= 60u) sec = 59u;
    while (sec >= 10u) { sec = (sn_u16)(sec - 10u); s10++; }
    s_hud_m = m;
    s_hud_s10 = s10;
    s_hud_s1 = (sn_u8)sec;
}

static void upload_hud_font(void) {
    sn_u8 g;
    sn_u8 r;
    sn_u8 c;
    volatile u16 *dst;

    for (g = 0u; g < 31u; ++g) {
        sn_u8 fg_idx = (g == 11u || g == 12u || g == 29u) ? 2u : 3u;
        sn_u8 bg_idx = (g >= 13u) ? 1u : 0u;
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

    dst = HW_TILE_DATA + (((u32)NGHZ1_HUD_VRAM_BASE + 31u) << 3);
    for (r = 0u; r < 8u; ++r) {
        dst[r] = 0x5555u;
    }
}

static void upload_sonic_frame(sn_u8 frame_idx) {
    sn_u16 start;
    sn_u8  count;
    sn_u8  i;

    if (frame_idx >= NGHZ1_SONIC_FRAME_COUNT) {
        frame_idx = 0u;
    }
    if (frame_idx == s_loaded_sonic_frame) {
        return;
    }

    start = g_nghz1_sonic_frame_start[frame_idx];
    count = g_nghz1_sonic_frame_count[frame_idx];
    for (i = 0u; i < count; ++i) {
        copy_tile_u32(
            HW_TILE_DATA + (((u32)NGHZ1_SONIC_VRAM_BASE + (u32)i) << 3),
            g_nghz1_sonic_tiles + ((u32)(start + i) << 3)
        );
    }
    s_loaded_sonic_frame = frame_idx;
}

static void upload_all_ring_frames(void) {
    sn_u8 i;
    for (i = 0u; i < 16u; ++i) {
        copy_tile_u32(
            HW_TILE_DATA + (((u32)NGHZ1_RING_VRAM_BASE + (u32)i) << 3),
            g_nghz1_ring_tiles + ((u32)i << 3)
        );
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
        copy_tile_u32(
            HW_TILE_DATA + (((u32)base + (u32)i) << 3),
            g_nghz1_obj_tiles + ((u32)(start + i) << 3)
        );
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
    s_oam_rot = 0u;
    s_hud_ring_val = 0xFFFFu;
    s_hud_sec_val = 0xFFFFu;
    update_hud_ring_bcd(0u);
    update_hud_sec_bcd(0u);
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

static void draw_one_obj(sn_u8 *io_spr_idx, const SnDrawObj *obj, sn_s16 cam_x, sn_s16 cam_y) {
    sn_u16 vbase;
    sn_u16 ostart;
    sn_u8  ocnt;
    sn_u8  c;
    sn_s16 ox = obj->x - cam_x;
    sn_s16 oy = obj->y - cam_y;
    sn_u8  oflags = obj->hflip ? (sn_u8)(SPR_FRONT | SPR_HFLIP) : (sn_u8)SPR_FRONT;

    if (ox < -32 || ox > 192 || oy < -40 || oy > 188) {
        return;
    }
    vbase = ensure_obj_sprite_loaded(obj->spr_id);
    if (vbase == 0u) {
        return;
    }
    ostart = g_nghz1_obj_frame_start[obj->spr_id];
    ocnt = g_nghz1_obj_frame_count[obj->spr_id];
    for (c = 0u; c < ocnt && io_spr_idx[0] < SPR_MAX; ++c) {
        sn_s16 dx = (sn_s16)g_nghz1_obj_cell_dx[ostart + c];
        sn_s16 dy = (sn_s16)g_nghz1_obj_cell_dy[ostart + c];
        sn_s16 px = obj->hflip ? (ox - 8 - dx) : (ox + dx);
        sn_s16 py = oy + dy;
        if (px > -8 && px < 160 && py > -8 && py < 152) {
            set_hw_sprite(
                io_spr_idx[0]++,
                (sn_u8)(px & 0xFF),
                (sn_u8)(py & 0xFF),
                (sn_u16)(vbase + c),
                g_nghz1_obj_cell_pal[ostart + c],
                oflags
            );
        }
    }
}

void spr_render_hide_all(void) {
    sn_u8 i;
    for (i = 0u; i < SPR_MAX; ++i) {
        hide_hw_sprite(i);
    }
}

void spr_render_hide_gameplay(void) {
    sn_u8 i;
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
    sn_u8  lives_d;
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
    sn_s16 min_ry;
    sn_s16 max_ry;

    spr_idx[0] = 0u;
    s_oam_rot++;
    upload_sonic_frame(sonic_frame);
    ring_vram = (sn_u16)(NGHZ1_RING_VRAM_BASE + (sn_u16)(((anim_tick >> 3) & 3u) << 2));

    /* 1. Compact 10-sprite HUD (zero divisions; cached BCD digits) */
    if (p->ring_count != s_hud_ring_val) {
        update_hud_ring_bcd(p->ring_count);
    }
    if (p->timer_secs != s_hud_sec_val) {
        update_hud_sec_bcd(p->timer_secs);
    }
    lives_d = (p->lives <= 9u) ? p->lives : 9u;

    set_hw_sprite(spr_idx[0]++, 6u,  4u, (sn_u16)(NGHZ1_HUD_VRAM_BASE + 11u), 3u, SPR_FRONT);
    set_hw_sprite(spr_idx[0]++, 16u, 4u, (sn_u16)(NGHZ1_HUD_VRAM_BASE + s_hud_r2), 3u, SPR_FRONT);
    set_hw_sprite(spr_idx[0]++, 24u, 4u, (sn_u16)(NGHZ1_HUD_VRAM_BASE + s_hud_r1), 3u, SPR_FRONT);
    set_hw_sprite(spr_idx[0]++, 32u, 4u, (sn_u16)(NGHZ1_HUD_VRAM_BASE + s_hud_r0), 3u, SPR_FRONT);

    set_hw_sprite(spr_idx[0]++, 122u, 4u, (sn_u16)(NGHZ1_HUD_VRAM_BASE + s_hud_m), 3u, SPR_FRONT);
    set_hw_sprite(spr_idx[0]++, 130u, 4u, (sn_u16)(NGHZ1_HUD_VRAM_BASE + 10u), 3u, SPR_FRONT);
    set_hw_sprite(spr_idx[0]++, 138u, 4u, (sn_u16)(NGHZ1_HUD_VRAM_BASE + s_hud_s10), 3u, SPR_FRONT);
    set_hw_sprite(spr_idx[0]++, 146u, 4u, (sn_u16)(NGHZ1_HUD_VRAM_BASE + s_hud_s1), 3u, SPR_FRONT);

    set_hw_sprite(spr_idx[0]++, 6u,  140u, (sn_u16)(NGHZ1_HUD_VRAM_BASE + 12u), 0u, SPR_FRONT);
    set_hw_sprite(spr_idx[0]++, 16u, 140u, (sn_u16)(NGHZ1_HUD_VRAM_BASE + lives_d), 3u, SPR_FRONT);

    /* 2. Dual-layer 6-color Sonic sprites (4-quadrant loop orientation; never flickers) */
    if (p->invuln_timer == 0u || (p->invuln_timer & 4u) == 0u) {
        sn_u8 hf = 0u;
        sn_u8 vf = 0u;
        sx_base = sonic_wx - cam_x;
        sy_base = sonic_wy - cam_y;

        if (!p->in_air && !p->rolling && p->ground_mode == 3u) {
            /* Right wall (SN_FRAME_WALL_RUN0..3): feet on +X wall */
            hf = 0u;
            vf = (p->qSpeedGround < 0) ? 1u : 0u;
        } else if (!p->in_air && !p->rolling && p->ground_mode == 1u) {
            /* Left wall (SN_FRAME_WALL_RUN0..3 mirrored): feet on -X wall */
            hf = 1u;
            vf = (p->qSpeedGround >= 0) ? 1u : 0u;
        } else if (!p->in_air && !p->rolling && p->ground_mode == 2u) {
            /* Upside-down ceiling: V-flip + invert horizontal facing */
            hf = p->facing_left ? 1u : 0u;
            vf = 1u;
        } else {
            /* Normal floor / air: raw retail frames face left, so H-flip when facing right */
            hf = p->facing_left ? 0u : 1u;
            vf = 0u;
        }

        flags = p->hidden ? (sn_u8)SPR_BEHIND : (sn_u8)SPR_FRONT;
        if (hf) flags = (sn_u8)(flags | SPR_HFLIP);
        if (vf) flags = (sn_u8)(flags | SPR_VFLIP);

        if (sonic_frame >= NGHZ1_SONIC_FRAME_COUNT) {
            sonic_frame = 0u;
        }
        start = g_nghz1_sonic_frame_start[sonic_frame];
        count = g_nghz1_sonic_frame_count[sonic_frame];
        for (i = 0u; i < count && spr_idx[0] < SPR_MAX; ++i) {
            sn_s16 dx = (sn_s16)g_nghz1_sonic_cell_dx[start + i];
            sn_s16 dy = (sn_s16)g_nghz1_sonic_cell_dy[start + i];
            sn_s16 px = hf ? (sx_base - 8 - dx) : (sx_base + dx);
            sn_s16 py = vf ? (sy_base - 8 - dy) : (sy_base + dy);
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

    /* 3. Dynamic Stage Objects, Badniks, Boss, and VFX (48-tile cache + priority OAM rotation) */
    if (world) {
        sn_u16 pending_tiles = (sn_u16)s_obj_vram_used;
        sn_u8  seen_flag[NGHZ1_OBJ_SPR_COUNT];
        sn_u8  prio_cnt = world->prio_draw_count;
        sn_u8  dyn_cnt;

        for (i = 0u; i < NGHZ1_OBJ_SPR_COUNT; ++i) {
            seen_flag[i] = 0u;
        }
        if (prio_cnt > world->draw_count) {
            prio_cnt = world->draw_count;
        }
        for (i = 0u; i < world->draw_count; ++i) {
            sn_u8 sid = world->draw_objs[i].spr_id;
            if (sid < NGHZ1_OBJ_SPR_COUNT && s_obj_vram_base[sid] == 0u && seen_flag[sid] == 0u) {
                seen_flag[sid] = 1u;
                pending_tiles = (sn_u16)(pending_tiles + (sn_u16)g_nghz1_obj_frame_count[sid]);
            }
        }
        if (pending_tiles > NGHZ1_OBJ_VRAM_SIZE) {
            reset_obj_vram_cache();
        }

        /* 3a. High-priority prefix (Boss 1) always drawn first, never flickers */
        for (i = 0u; i < prio_cnt && spr_idx[0] < SPR_MAX; ++i) {
            draw_one_obj(spr_idx, &world->draw_objs[i], cam_x, cam_y);
        }

        /* 3b. Dynamic badniks/objects/particles with round-robin OAM rotation under dense load */
        dyn_cnt = (sn_u8)(world->draw_count - prio_cnt);
        if (dyn_cnt > 0u) {
            sn_u8 rot_off = 0u;
            if (dyn_cnt > 3u) {
                rot_off = (sn_u8)(s_oam_rot & 7u);
                while (rot_off >= dyn_cnt) {
                    rot_off = (sn_u8)(rot_off - dyn_cnt);
                }
            }
            for (i = 0u; i < dyn_cnt && spr_idx[0] < SPR_MAX; ++i) {
                sn_u8 idx = (sn_u8)(prio_cnt + rot_off);
                rot_off++;
                if (rot_off >= dyn_cnt) {
                    rot_off = 0u;
                }
                draw_one_obj(spr_idx, &world->draw_objs[idx], cam_x, cam_y);
            }
        }

        /* 4. Scattered bouncing rings (rotated start index so dense drops flicker cleanly) */
        {
            sn_u8 sc_off = (sn_u8)(s_oam_rot & 15u);
            for (i = 0u; i < SN_MAX_SCATTER_RINGS && spr_idx[0] < SPR_MAX; ++i) {
                const SnScatterRing *sr = &world->scatter[(sn_u8)((sc_off + i) & 15u)];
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
    }

    /* 5. Visible uncollected stage Gold Rings (X binary searched + Y culled + OAM rotated) */
    if (act && act->ring_count > 0u) {
        min_rx = cam_x - 16;
        max_rx = cam_x + 176;
        min_ry = cam_y - 16;
        max_ry = cam_y + 168;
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
            if (vis_count > 4u) {
                cur_off = (sn_u16)(s_oam_rot & 7u);
                while (cur_off >= vis_count) {
                    cur_off = (sn_u16)(cur_off - vis_count);
                }
            } else {
                cur_off = 0u;
            }
            for (step = 0u; step < vis_count && spr_idx[0] < SPR_MAX; ++step) {
                sn_u16 idx = (sn_u16)(first + cur_off);
                sn_s16 ry;
                cur_off++;
                if (cur_off >= vis_count) {
                    cur_off = 0u;
                }
                if (p->ring_bits[idx >> 3] & (sn_u8)(1u << (idx & 7u))) {
                    continue;
                }
                ry = (sn_s16)act->ring_y[idx];
                if (ry < min_ry || ry > max_ry) {
                    continue;
                }
                draw_ring_16x16(
                    spr_idx,
                    (sn_s16)act->ring_x[idx] - cam_x - 8,
                    ry - cam_y - 8,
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
