#include "spr_render.h"
#include "sn_menu_flow.h"
#include "../hw/ngpc_regs.h"
#include "../../build/gen_assets/nghz_act1_gfx.h"
#include "../../build/gen_assets/nghz_act1_entities.h"
#include "../../build/gen_assets/sa1_menu_gfx.h"
#include "../../build/gen_assets/sa1_ending_gfx.h"
#include "../../build/gen_assets/knuckles_gfx.h"
#include "../../build/gen_assets/tails_gfx.h"
#include "../../build/gen_assets/amy_gfx.h"

typedef struct SnSprClassCtx {
    sn_s16 cam_x;                /* +0  */
    sn_s16 cam_y;                /* +2  */
    sn_s16 sonic_wx;             /* +4  */
    sn_s16 sonic_wy;             /* +6  */
    sn_u8  draw_cnt;             /* +8  */
    sn_u8  prio_cnt;             /* +9  */
    sn_u8  gen;                  /* +10 */
    sn_u8  vis_crit_cnt;         /* +11 */
    sn_u8  vis_prio_cnt;         /* +12 */
    sn_u8  near_cnt;             /* +13 */
    sn_u8  far_cnt;              /* +14 */
    sn_u8  pad;                  /* +15 */
    sn_u16 vis_unique_tiles;     /* +16 */
    sn_u16 miss_tiles;           /* +18 */
    sn_u16 crit_prio_miss_tiles; /* +20 */
    sn_u16 miss_cnt;             /* +22 */
    sn_u16 crit_oam_total;       /* +24 */
    sn_u16 near_oam_total;       /* +26 */
    sn_u16 dyn_oam_total;        /* +28 */
    sn_u16 spr_count_lim;        /* +30 */
} SnSprClassCtx;

/* Hardware TLCS-900/H LDIRW copy, OAM metacell & ring emitters (src/ngpc/ngpc_fast_asm.asm) */
extern void   ngpc_copy_words(volatile void *dst, const void *src, sn_u16 word_count);
extern sn_u8  ngpc_put_metacells(sn_u16 spr_idx, sn_s16 ox, sn_s16 oy,
                                 const sn_s8 *cdx, const sn_s8 *cdy, const sn_u8 *cpal,
                                 sn_u16 count, sn_u16 vtile_fl1);
extern sn_u8  ngpc_put_ring16(sn_u16 idx, sn_s16 rsx, sn_s16 rsy, sn_u16 ring_tlo);
#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
extern void   ngpc_zero_bytes(void *dst, sn_u16 byte_count);
extern sn_u16 ngpc_bsearch_u16(const sn_u16 *arr, sn_u16 count, sn_s16 key);
extern sn_u8  ngpc_draw_obj_fast(sn_u16 idx, const SnDrawObj *obj,
                                 sn_s16 cam_x, sn_s16 cam_y, sn_u16 no_partial);
extern sn_u8  ngpc_draw_obj_list(sn_u16 idx, const SnDrawObj *objs,
                                 const sn_u8 *vis_list, sn_u16 vis_cnt,
                                 sn_s16 cam_x, sn_s16 cam_y);
extern sn_u8  ngpc_draw_obj_list_rot(sn_u16 idx, const SnDrawObj *objs,
                                     const sn_u8 *vis_list, sn_u16 vis_cnt,
                                     sn_u16 rot_off, sn_s16 cam_x, sn_s16 cam_y,
                                     sn_u16 dyn_start_idx);
extern void   ngpc_spr_classify_objs(const SnDrawObj *objs, SnSprClassCtx *ctx);
extern sn_u8  ngpc_emit_ring_span(sn_u16 idx, const sn_u16 *ring_x, const sn_u16 *ring_y,
                                  const sn_u8 *rbits, sn_u16 first, sn_u16 vis_count,
                                  sn_u16 cur_off, sn_s16 cam_x, sn_s16 cam_y, sn_u16 ring_tlo);
extern sn_u8  ngpc_emit_hud_oam(const sn_u8 *hud_vals);
extern sn_u8  ngpc_emit_scatter_rings(sn_u16 idx, const SnScatterRing *arr,
                                      sn_u16 rem_sc, sn_u16 sc_off,
                                      sn_s16 cam_x, sn_s16 cam_y, sn_u16 ring_tlo);
extern sn_u8  ngpc_prealloc_vis_list(const SnDrawObj *objs, const sn_u8 *vis, sn_u16 cnt,
                                     sn_u16 vram_base, sn_u16 vram_cap, sn_u16 spr_cnt_lim);
extern void   ngpc_commit_pending_obj_tiles(void);
#else
static void   ngpc_zero_bytes(void *dst, sn_u16 byte_count);
static sn_u16 ngpc_bsearch_u16(const sn_u16 *arr, sn_u16 count, sn_s16 key);
static sn_u8  ngpc_draw_obj_fast(sn_u16 idx, const SnDrawObj *obj,
                                 sn_s16 cam_x, sn_s16 cam_y, sn_u16 no_partial);
static sn_u8  ngpc_draw_obj_list(sn_u16 idx, const SnDrawObj *objs,
                                 const sn_u8 *vis_list, sn_u16 vis_cnt,
                                 sn_s16 cam_x, sn_s16 cam_y);
static sn_u8  ngpc_draw_obj_list_rot(sn_u16 idx, const SnDrawObj *objs,
                                     const sn_u8 *vis_list, sn_u16 vis_cnt,
                                     sn_u16 rot_off, sn_s16 cam_x, sn_s16 cam_y,
                                     sn_u16 dyn_start_idx);
static void   ngpc_spr_classify_objs(const SnDrawObj *objs, SnSprClassCtx *ctx);
static sn_u8  ngpc_emit_ring_span(sn_u16 idx, const sn_u16 *ring_x, const sn_u16 *ring_y,
                                  const sn_u8 *rbits, sn_u16 first, sn_u16 vis_count,
                                  sn_u16 cur_off, sn_s16 cam_x, sn_s16 cam_y, sn_u16 ring_tlo);
static sn_u8  ngpc_emit_hud_oam(const sn_u8 *hud_vals);
#endif

/*
 * High-speed K2GE sprite renderer for Sonic Devanced (160x152):
 *   - Direct running OAM pointer writes (zero per-sprite set_hw_sprite calls)
 *   - Delta OAM hide loop (clears only newly unused slots via s_prev_spr_count)
 *   - Generation-stamped seen table (zero per-frame 128-byte memset)
 *   - LDIRW hardware block upload for Sonic & dynamic object VRAM tiles
 *   - Zero divisions in VBlank (cached BCD HUD digits recomputed only on value change)
 */

/* Shadow OAM + palette buffers (overlaid with TCG RAM on NGPC via sn_ram_overlay.asm) */
#if defined(SN_HOST_TEST) || defined(SN_HOST_BUILD) || defined(__GNUC__) || defined(_MSC_VER)
sn_u8         g_shadow_oam[256];
sn_u8         g_shadow_pal[64];
#else
extern sn_u8  g_shadow_oam[256];
extern sn_u8  g_shadow_pal[64];
#endif

static sn_u8  s_loaded_sonic_frame;
static sn_u8  s_pending_sonic_frame;
static sn_u8  s_active_char;
static sn_u8  s_loaded_char;
static sn_u8  s_char_pal_loaded;
static sn_u8  s_super_mode;
static sn_u8  s_super_pal_loaded;
static sn_u8  s_pending_super_pal;
static sn_u8  s_emerald_pal_loaded;
static sn_u8  s_pending_emerald_pal;
static const sn_u16 *s_normal_spr_pals;
#if defined(SN_HOST_TEST) || defined(SN_HOST_BUILD) || defined(__GNUC__) || defined(_MSC_VER)
sn_u16        g_spr_pending_ids[24];
sn_u8         g_spr_pending_cnt;
sn_u16        g_spr_obj_vram_base[NGHZ1_OBJ_SPR_COUNT];
sn_u8         g_spr_crit_bits[(NGHZ1_OBJ_SPR_COUNT + 7u) >> 3];
sn_u16        g_spr_cached_ids[64];
sn_u8         g_spr_cached_cnt;
#else
extern sn_u16 g_spr_pending_ids[24];
sn_u8         g_spr_pending_cnt;
extern sn_u16 g_spr_obj_vram_base[NGHZ1_OBJ_SPR_COUNT];
extern sn_u8  g_spr_crit_bits[(NGHZ1_OBJ_SPR_COUNT + 7u) >> 3];
extern sn_u16 g_spr_cached_ids[64];
sn_u8         g_spr_cached_cnt;
#endif
static sn_u16 s_cached_base[64];
static sn_u8  s_cached_span[64];
static sn_u8  s_cached_synced_cnt;
static sn_u16 s_hole_base[8];
static sn_u8  s_hole_span[8];
static sn_u8  s_hole_cnt;
static sn_u8  s_rem_miss;
#if defined(SN_HOST_TEST) || defined(SN_HOST_BUILD) || defined(__GNUC__) || defined(_MSC_VER)
sn_u8         g_spr_seen_stamp[NGHZ1_OBJ_SPR_COUNT];
#else
extern sn_u8  g_spr_seen_stamp[NGHZ1_OBJ_SPR_COUNT];
#endif
static sn_u8  s_seen_gen;
sn_u8         g_spr_vram_used;
static sn_u16 s_vram_pool_gen;
static sn_u8  s_oam_rot;
static sn_u8  s_prev_spr_count;
static sn_u8  s_commit_spr_count;
#if defined(SN_HOST_TEST) || defined(SN_HOST_BUILD) || defined(__GNUC__) || defined(_MSC_VER)
sn_u8         g_spr_vis_crit[SN_MAX_DRAW_OBJS];
sn_u8         g_spr_vis_prio[SN_MAX_DRAW_OBJS];
sn_u8         g_spr_vis_near[SN_MAX_DRAW_OBJS];
sn_u8         g_spr_vis_far[SN_MAX_DRAW_OBJS];
#else
extern sn_u8  g_spr_vis_crit[SN_MAX_DRAW_OBJS];
extern sn_u8  g_spr_vis_prio[SN_MAX_DRAW_OBJS];
extern sn_u8  g_spr_vis_near[SN_MAX_DRAW_OBJS];
extern sn_u8  g_spr_vis_far[SN_MAX_DRAW_OBJS];
typedef char  sn_chk_ovl_vram_base[(sizeof(g_spr_obj_vram_base) <= 768u) ? 1 : -1];
typedef char  sn_chk_ovl_seen[(sizeof(g_spr_seen_stamp) <= 384u) ? 1 : -1];
typedef char  sn_chk_ovl_crit[(sizeof(g_spr_crit_bits) <= 48u) ? 1 : -1];
typedef char  sn_chk_ovl_vis[(SN_MAX_DRAW_OBJS <= 32u) ? 1 : -1];
#endif
static SnSprClassCtx s_spr_cls;

/* Cached BCD HUD digits (updated only when rings/timer/lives change) */
static sn_u16 s_hud_ring_val;
static sn_u16 s_hud_sec_val;
static sn_u8  s_hud_vals[8];
static sn_s8  s_prev_look_dir;
#if SN_DEBUG_BUILD
static sn_u8  s_perf_on;
static sn_u8  s_perf_d2;
static sn_u8  s_perf_d1;
static sn_u8  s_perf_d0;
static sn_u8  s_perf_vb;
static sn_u8  s_ps_p1, s_ps_p0, s_ps_e1, s_ps_e0, s_ps_s1, s_ps_s0, s_ps_k1, s_ps_k0;
#endif

/*
 * Compact 5-tile canonical SA1 16x16 dual-palette Sonic life icon at VRAM 459..463:
 *   - Source: sa2-main/graphics/sa1/ui/icon_lives/Sonic.png (flipped right, K2GE PAL 0 + PAL 1)
 *   - Dynamic object pool uses 352..458 (107 tiles during gameplay, +24 over previous 83-tile cap)
 *   - Sonic head lives icon uses 459..463 (re-uploaded on spr_render_init and spr_render_invalidate_obj_cache)
 *   - ui_overlay temp font uses 442..463 only while gameplay sprites are hidden (menus/pause/clear)
 *   - s_hud_glyphs[12] (tile 492) stays intact
 */
#define SN_LIFE_VRAM_BASE    459u
#define SN_OBJ_VRAM_POOL_CAP (NGHZ1_OBJ_VRAM_SIZE - 5u)

static const sn_u8 k_bit_mask[8] = { 1u, 2u, 4u, 8u, 16u, 32u, 64u, 128u };

/* All sprite tile indices (Sonic 320.., Obj 352.., Life 439.., Ring 464.., HUD 480..) live in tiles 256..511 (tile bit 8 == 1) */
#define PUT_SPR_HI(oam, pal_p, cnt, sx, sy, t_lo, pal, fl1) do { \
    (oam)[0] = (u8)(t_lo); \
    (oam)[1] = (u8)(fl1); \
    (oam)[2] = (u8)(sx); \
    (oam)[3] = (u8)(sy); \
    (oam) += 4; \
    *(pal_p)++ = (u8)(pal); \
    (cnt)++; \
} while (0)

static const sn_u8 s_hud_glyphs[31][8] = {
    { 0x00, 0x3C, 0x66, 0x6E, 0x76, 0x66, 0x3C, 0x00 }, /* 0 */
    { 0x00, 0x18, 0x38, 0x18, 0x18, 0x18, 0x7E, 0x00 }, /* 1 */
    { 0x00, 0x3C, 0x66, 0x0C, 0x18, 0x30, 0x7E, 0x00 }, /* 2 */
    { 0x00, 0x3C, 0x66, 0x1C, 0x06, 0x66, 0x3C, 0x00 }, /* 3 */
    { 0x00, 0x0C, 0x1C, 0x3C, 0x6C, 0x7E, 0x0C, 0x00 }, /* 4 */
    { 0x00, 0x7E, 0x60, 0x7C, 0x06, 0x66, 0x3C, 0x00 }, /* 5 */
    { 0x00, 0x3C, 0x60, 0x7C, 0x66, 0x66, 0x3C, 0x00 }, /* 6 */
    { 0x00, 0x7E, 0x06, 0x0C, 0x18, 0x30, 0x30, 0x00 }, /* 7 */
    { 0x00, 0x3C, 0x66, 0x3C, 0x66, 0x66, 0x3C, 0x00 }, /* 8 */
    { 0x00, 0x3C, 0x66, 0x3E, 0x06, 0x0C, 0x38, 0x00 }, /* 9 */
    { 0x00, 0x00, 0x18, 0x18, 0x00, 0x18, 0x18, 0x00 }, /* 10: ':' */
    { 0x0E, 0x1F, 0x33, 0x66, 0x66, 0xCC, 0xF8, 0x70 }, /* 11: tilted SA1 mini ring */
    { 0x1E, 0x3F, 0x7D, 0xFF, 0x7F, 0x3E, 0x1C, 0x00 }, /* 12: mini Sonic life head */
    { 0x00, 0x3C, 0x66, 0x7E, 0x66, 0x66, 0x66, 0x00 }, /* 13: A */
    { 0x00, 0x7C, 0x66, 0x7C, 0x66, 0x66, 0x7C, 0x00 }, /* 14: B */
    { 0x00, 0x3C, 0x66, 0x60, 0x60, 0x66, 0x3C, 0x00 }, /* 15: C */
    { 0x00, 0x78, 0x6C, 0x66, 0x66, 0x6C, 0x78, 0x00 }, /* 16: D */
    { 0x00, 0x7E, 0x60, 0x7C, 0x60, 0x60, 0x7E, 0x00 }, /* 17: E */
    { 0x00, 0x3C, 0x60, 0x6E, 0x66, 0x66, 0x3E, 0x00 }, /* 18: G */
    { 0x00, 0x1E, 0x0C, 0x0C, 0x6C, 0x6C, 0x38, 0x00 }, /* 19: J */
    { 0x00, 0x60, 0x60, 0x60, 0x60, 0x60, 0x7E, 0x00 }, /* 20: L */
    { 0x00, 0x42, 0x66, 0x7E, 0x5A, 0x42, 0x42, 0x00 }, /* 21: M */
    { 0x00, 0x66, 0x76, 0x7E, 0x6E, 0x66, 0x66, 0x00 }, /* 22: N */
    { 0x00, 0x3C, 0x66, 0x66, 0x66, 0x66, 0x3C, 0x00 }, /* 23: O */
    { 0x00, 0x7C, 0x66, 0x7C, 0x60, 0x60, 0x60, 0x00 }, /* 24: P */
    { 0x00, 0x7C, 0x66, 0x7C, 0x6C, 0x66, 0x66, 0x00 }, /* 25: R */
    { 0x00, 0x3C, 0x60, 0x3C, 0x06, 0x66, 0x3C, 0x00 }, /* 26: S */
    { 0x00, 0x7E, 0x18, 0x18, 0x18, 0x18, 0x18, 0x00 }, /* 27: T */
    { 0x00, 0x66, 0x66, 0x66, 0x66, 0x66, 0x3C, 0x00 }, /* 28: U */
    { 0x00, 0x30, 0x18, 0x0C, 0x18, 0x30, 0x00, 0x00 }, /* 29: > */
    { 0x00, 0x00, 0x00, 0x7E, 0x00, 0x00, 0x00, 0x00 }  /* 30: - */
};

static void update_hud_ring_bcd(sn_u16 val) {
    sn_u8 h = 0u;
    sn_u8 t = 0u;
    if (val > 999u) val = 999u;
    s_hud_ring_val = val;
    while (val >= 100u) { val = (sn_u16)(val - 100u); h++; }
    while (val >= 10u)  { val = (sn_u16)(val - 10u);  t++; }
    s_hud_vals[1] = h;
    s_hud_vals[2] = t;
    s_hud_vals[3] = (sn_u8)val;
}

static void update_hud_sec_bcd(sn_u16 sec) {
    sn_u8 m = 0u;
    sn_u8 s10 = 0u;
    s_hud_sec_val = sec;
    while (sec >= 60u && m < 9u) { sec = (sn_u16)(sec - 60u); m++; }
    if (sec >= 60u) sec = 59u;
    while (sec >= 10u) { sec = (sn_u16)(sec - 10u); s10++; }
    s_hud_vals[4] = m;
    s_hud_vals[5] = s10;
    s_hud_vals[6] = (sn_u8)sec;
}

static void upload_life_icon(void) {
    const sn_u16 *src;
    if (s_active_char == (sn_u8)SN_CHAR_KNUCKLES) {
        src = g_knux_life_icon_tiles;
    } else if (s_active_char == (sn_u8)SN_CHAR_TAILS) {
        src = g_tails_life_icon_tiles;
    } else if (s_active_char == (sn_u8)SN_CHAR_AMY) {
        src = g_amy_life_icon_tiles;
    } else {
        src = g_sonic_life_icon_tiles;
    }
    ngpc_copy_words(
        HW_TILE_DATA + ((u32)SN_LIFE_VRAM_BASE << 3),
        src,
        40u
    );
    s_vram_pool_gen++;
}

static void upload_hud_font(void) {
    sn_u8 g;
    sn_u8 r;
    sn_u8 c;
    volatile u16 *dst;

    for (g = 0u; g < 31u; ++g) {
        sn_u8 fg_idx = (g == 11u || g == 12u || g == 29u) ? 2u : 3u;
        dst = HW_TILE_DATA + (((u32)NGHZ1_HUD_VRAM_BASE + (u32)g) << 3);
        for (r = 0u; r < 8u; ++r) {
            sn_u8 bits = s_hud_glyphs[g][r];
            sn_u8 prev_r = (r > 0u) ? s_hud_glyphs[g][r - 1u] : 0u;
            sn_u8 next_r = (r < 7u) ? s_hud_glyphs[g][r + 1u] : 0u;
            sn_u8 out_bits;
            sn_u16 word = 0u;
            if (g == 11u || g == 12u) {
                out_bits = (sn_u8)(prev_r >> 1);
            } else {
                sn_u8 band = (sn_u8)(prev_r | bits | next_r);
                out_bits = (sn_u8)(band | (sn_u8)(band << 1) | (sn_u8)(band >> 1));
            }
            for (c = 0u; c < 8u; ++c) {
                sn_u16 ci = 0u;
                if (bits & 0x80u) {
                    ci = fg_idx;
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

    /* Tile 31 (NGHZ1_HUD_VRAM_BASE + 31, tile 511): red-ready '0' glyph for 0-ring PAL 4 flash (ci=2 red) */
    dst = HW_TILE_DATA + (((u32)NGHZ1_HUD_VRAM_BASE + 31u) << 3);
    for (r = 0u; r < 8u; ++r) {
        sn_u8 bits = s_hud_glyphs[0][r];
        sn_u8 prev_r = (r > 0u) ? s_hud_glyphs[0][r - 1u] : 0u;
        sn_u8 next_r = (r < 7u) ? s_hud_glyphs[0][r + 1u] : 0u;
        sn_u8 band = (sn_u8)(prev_r | bits | next_r);
        sn_u8 out_bits = (sn_u8)(band | (sn_u8)(band << 1) | (sn_u8)(band >> 1));
        sn_u16 word = 0u;
        for (c = 0u; c < 8u; ++c) {
            sn_u16 ci = 0u;
            if (bits & 0x80u) {
                ci = 2u;
            } else if (out_bits & 0x80u) {
                ci = 1u;
            }
            word = (sn_u16)((word << 2) | ci);
            bits = (sn_u8)(bits << 1);
            out_bits = (sn_u8)(out_bits << 1);
        }
        dst[r] = word;
    }

    /* Dedicated tile 351 (NGHZ1_SONIC_VRAM_BASE + 31, unused gap before OBJ_VRAM_BASE 352):
     * shimmering transparent-background water surface wave crest for IMZ water overlay */
    dst = HW_TILE_DATA + (((u32)NGHZ1_SONIC_VRAM_BASE + 31u) << 3);
    dst[0] = 0x0000u;
    dst[1] = 0x3C0Fu; /* bright foam peaks */
    dst[2] = 0xEAAFu; /* mid-blue + white wave crest */
    dst[3] = 0x5A5Au; /* translucent cyan ripple */
    dst[4] = 0x0000u;
    dst[5] = 0x0000u;
    dst[6] = 0x0000u;
    dst[7] = 0x0000u;

    upload_life_icon();
}

static void upload_sonic_frame_ex(sn_u8 frame_idx, sn_u8 char_tag) {
    sn_u16 start;
    sn_u8  count;

    if (char_tag == (sn_u8)SN_CHAR_KNUCKLES) {
        if (frame_idx >= KNUX_FRAME_COUNT) {
            frame_idx = 0u;
        }
    } else if (char_tag == (sn_u8)SN_CHAR_TAILS) {
        if (frame_idx >= TAILS_FRAME_COUNT) {
            frame_idx = 0u;
        }
    } else if (char_tag == (sn_u8)SN_CHAR_AMY) {
        if (frame_idx >= AMY_FRAME_COUNT) {
            frame_idx = 0u;
        }
    } else {
        char_tag = (sn_u8)SN_CHAR_SONIC;
        if (frame_idx >= NGHZ1_SONIC_FRAME_COUNT) {
            frame_idx = 0u;
        }
    }
    if (frame_idx == s_loaded_sonic_frame && char_tag == s_loaded_char) {
        return;
    }

    if (char_tag == (sn_u8)SN_CHAR_KNUCKLES) {
        start = g_knux_frame_start[frame_idx];
        count = g_knux_frame_count[frame_idx];
        if (count > 0u) {
            ngpc_copy_words(
                HW_TILE_DATA + ((u32)NGHZ1_SONIC_VRAM_BASE << 3),
                g_knux_tiles + ((u32)start << 3),
                (sn_u16)((sn_u16)count << 3)
            );
        }
    } else if (char_tag == (sn_u8)SN_CHAR_TAILS) {
        start = g_tails_frame_start[frame_idx];
        count = g_tails_frame_count[frame_idx];
        if (count > 0u) {
            ngpc_copy_words(
                HW_TILE_DATA + ((u32)NGHZ1_SONIC_VRAM_BASE << 3),
                g_tails_tiles + ((u32)start << 3),
                (sn_u16)((sn_u16)count << 3)
            );
        }
    } else if (char_tag == (sn_u8)SN_CHAR_AMY) {
        start = g_amy_frame_start[frame_idx];
        count = g_amy_frame_count[frame_idx];
        if (count > 0u) {
            ngpc_copy_words(
                HW_TILE_DATA + ((u32)NGHZ1_SONIC_VRAM_BASE << 3),
                g_amy_tiles + ((u32)start << 3),
                (sn_u16)((sn_u16)count << 3)
            );
        }
    } else {
        start = g_nghz1_sonic_frame_start[frame_idx];
        count = g_nghz1_sonic_frame_count[frame_idx];
        if (count > 0u) {
            ngpc_copy_words(
                HW_TILE_DATA + ((u32)NGHZ1_SONIC_VRAM_BASE << 3),
                g_nghz1_sonic_tiles + ((u32)start << 3),
                (sn_u16)((sn_u16)count << 3)
            );
        }
    }
    s_loaded_sonic_frame = frame_idx;
    s_loaded_char = char_tag;
}

static void upload_sonic_frame(sn_u8 frame_idx) {
    sn_u8 c = s_super_mode ? (sn_u8)SN_CHAR_SONIC : s_active_char;
    upload_sonic_frame_ex(frame_idx, c);
}

static void upload_all_ring_frames(void) {
    ngpc_copy_words(
        HW_TILE_DATA + ((u32)NGHZ1_RING_VRAM_BASE << 3),
        g_nghz1_ring_tiles,
        128u
    );
}

static void reset_obj_vram_cache(void) {
    sn_u8 i;
    for (i = 0u; i < g_spr_cached_cnt; ++i) {
        sn_u16 sid = g_spr_cached_ids[i];
        if (sid < NGHZ1_OBJ_SPR_COUNT) {
            g_spr_obj_vram_base[sid] = 0u;
        }
    }
    g_spr_cached_cnt = 0u;
    s_cached_synced_cnt = 0u;
    s_hole_cnt = 0u;
    g_spr_vram_used = 0u;
    g_spr_pending_cnt = 0u;
}

static void sync_cached_meta(void) {
    while (s_cached_synced_cnt < g_spr_cached_cnt) {
        sn_u8 idx = s_cached_synced_cnt;
        sn_u16 sid = g_spr_cached_ids[idx];
        s_cached_base[idx] = g_spr_obj_vram_base[sid];
        s_cached_span[idx] = g_nghz1_obj_frame_count[sid];
        s_cached_synced_cnt++;
    }
}

static void add_free_vram_hole(sn_u16 base, sn_u8 span) {
    sn_u8 j;
    sn_u16 end = (sn_u16)(base + (sn_u16)span);
    for (j = 0u; j < s_hole_cnt; ++j) {
        if ((sn_u16)(s_hole_base[j] + (sn_u16)s_hole_span[j]) == base) {
            s_hole_span[j] = (sn_u8)(s_hole_span[j] + span);
            return;
        }
        if (end == s_hole_base[j]) {
            s_hole_base[j] = base;
            s_hole_span[j] = (sn_u8)(s_hole_span[j] + span);
            return;
        }
    }
    if (s_hole_cnt < 8u) {
        s_hole_base[s_hole_cnt] = base;
        s_hole_span[s_hole_cnt] = span;
        s_hole_cnt++;
    }
}

static void trim_unseen_vram_tail(sn_u8 gen) {
    sn_u16 vtop;
    if (g_spr_pending_cnt != 0u) {
        return;
    }
    sync_cached_meta();
    vtop = (sn_u16)(NGHZ1_OBJ_VRAM_BASE + (sn_u16)g_spr_vram_used);
    while (g_spr_cached_cnt > 0u) {
        sn_u8  tail = (sn_u8)(g_spr_cached_cnt - 1u);
        sn_u16 sid = g_spr_cached_ids[tail];
        if (g_spr_seen_stamp[sid] == gen) {
            break;
        }
        if ((sn_u16)(s_cached_base[tail] + (sn_u16)s_cached_span[tail]) != vtop) {
            break;
        }
        g_spr_obj_vram_base[sid] = 0u;
        g_spr_vram_used = (sn_u8)(g_spr_vram_used - s_cached_span[tail]);
        vtop = s_cached_base[tail];
        g_spr_cached_cnt = tail;
        s_cached_synced_cnt = tail;
    }
}

static void coalesce_unseen_vram_holes(sn_u8 gen) {
    sn_u8  r;
    sn_u8  w = 0u;
    sn_u8  reclaimed;
    sn_u16 vtop;
    if (g_spr_pending_cnt != 0u) {
        return;
    }
    sync_cached_meta();
    for (r = 0u; r < g_spr_cached_cnt; ++r) {
        sn_u16 sid = g_spr_cached_ids[r];
        sn_u16 base = s_cached_base[r];
        sn_u8  span = s_cached_span[r];
        if (g_spr_seen_stamp[sid] == gen) {
            if (w != r) {
                g_spr_cached_ids[w] = sid;
                s_cached_base[w] = base;
                s_cached_span[w] = span;
            }
            w++;
        } else {
            g_spr_obj_vram_base[sid] = 0u;
            add_free_vram_hole(base, span);
        }
    }
    g_spr_cached_cnt = w;
    s_cached_synced_cnt = w;

    /* Reclaim any free holes touching the top of the bump pool */
    vtop = (sn_u16)(NGHZ1_OBJ_VRAM_BASE + (sn_u16)g_spr_vram_used);
    do {
        sn_u8 j;
        reclaimed = 0u;
        for (j = 0u; j < s_hole_cnt; ++j) {
            if ((sn_u16)(s_hole_base[j] + (sn_u16)s_hole_span[j]) == vtop) {
                g_spr_vram_used = (sn_u8)(g_spr_vram_used - s_hole_span[j]);
                vtop = s_hole_base[j];
                s_hole_cnt--;
                if (j < s_hole_cnt) {
                    s_hole_base[j] = s_hole_base[s_hole_cnt];
                    s_hole_span[j] = s_hole_span[s_hole_cnt];
                }
                reclaimed = 1u;
                break;
            }
        }
    } while (reclaimed != 0u);
}

static void alloc_from_holes_vis_list(const SnDrawObj *objs, const sn_u8 *vis, sn_u8 cnt) {
    sn_u8 i;
    if (s_hole_cnt == 0u || s_rem_miss == 0u) {
        return;
    }
    /* Sync entries appended by prealloc_vis_list before bumping s_cached_synced_cnt. */
    sync_cached_meta();
    for (i = 0u; i < cnt && s_hole_cnt > 0u && s_rem_miss > 0u; ++i) {
        sn_u16 sid = objs[vis[i]].spr_id;
        sn_u8  oc;
        sn_u8  h;
        sn_u8  best = 0xFFu;
        sn_u8  best_slack = 0xFFu;
        if (sid >= NGHZ1_OBJ_SPR_COUNT || g_spr_obj_vram_base[sid] != 0u) {
            continue;
        }
        oc = g_nghz1_obj_frame_count[sid];
        if (oc == 0u || g_spr_pending_cnt >= 24u || g_spr_cached_cnt >= 64u) {
            continue;
        }
        for (h = 0u; h < s_hole_cnt; ++h) {
            if (s_hole_span[h] >= oc) {
                sn_u8 slack = (sn_u8)(s_hole_span[h] - oc);
                if (slack < best_slack) {
                    best = h;
                    best_slack = slack;
                    if (slack == 0u) {
                        break;
                    }
                }
            }
        }
        if (best != 0xFFu) {
            sn_u16 base = s_hole_base[best];
            sn_u8  cidx = g_spr_cached_cnt;
            g_spr_obj_vram_base[sid] = base;
            g_spr_cached_ids[cidx] = sid;
            s_cached_base[cidx] = base;
            s_cached_span[cidx] = oc;
            g_spr_cached_cnt = (sn_u8)(cidx + 1u);
            s_cached_synced_cnt = g_spr_cached_cnt;

            if (s_hole_span[best] == oc) {
                s_hole_cnt--;
                if (best < s_hole_cnt) {
                    s_hole_base[best] = s_hole_base[s_hole_cnt];
                    s_hole_span[best] = s_hole_span[s_hole_cnt];
                }
            } else {
                s_hole_base[best] = (sn_u16)(base + (sn_u16)oc);
                s_hole_span[best] = (sn_u8)(s_hole_span[best] - oc);
            }
            g_spr_pending_ids[g_spr_pending_cnt] = sid;
            g_spr_pending_cnt++;
            s_vram_pool_gen++;
            s_rem_miss--;
        }
    }
}

static sn_u8 has_uncached_vis(const SnDrawObj *objs, const sn_u8 *vis, sn_u8 cnt) {
    sn_u8 i;
    for (i = 0u; i < cnt; ++i) {
        sn_u16 sid = objs[vis[i]].spr_id;
        if (sid < NGHZ1_OBJ_SPR_COUNT && g_nghz1_obj_frame_count[sid] > 0u &&
            g_spr_obj_vram_base[sid] == 0u) {
            return 1u;
        }
    }
    return 0u;
}

static void commit_pending_obj_tiles(void) {
#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
    ngpc_commit_pending_obj_tiles();
#else
    sn_u8 i;
    for (i = 0u; i < g_spr_pending_cnt; ++i) {
        sn_u16 spr_id = g_spr_pending_ids[i];
        sn_u16 base   = g_spr_obj_vram_base[spr_id];
        sn_u16 start  = g_nghz1_obj_frame_start[spr_id];
        sn_u8  count  = g_nghz1_obj_frame_count[spr_id];
        if (base != 0u && count > 0u) {
            ngpc_copy_words(
                HW_TILE_DATA + ((u32)base << 3),
                g_nghz1_obj_tiles + ((u32)start << 3),
                (sn_u16)((sn_u16)count << 3)
            );
        }
    }
    g_spr_pending_cnt = 0u;
#endif
}

static sn_u8 is_critical_hazard_spr(sn_u16 sid);

void spr_render_init(void) {
    sn_u8 i;
    sn_u16 si;
    volatile u8 *oam = HW_SPR_DATA;
    HW_SPR_OFS_X = 0u;
    HW_SPR_OFS_Y = 0u;
    for (i = 0u; i < SPR_MAX; ++i) {
        oam[1] = 0u;
        oam += 4;
        g_shadow_oam[((u16)i << 2) + 1u] = 0u;
        g_shadow_pal[i] = 0u;
    }
    s_prev_spr_count = SPR_MAX;
    s_commit_spr_count = SPR_MAX;
    s_loaded_sonic_frame = 0xFFu;
    s_pending_sonic_frame = 0u;
    s_active_char = (sn_u8)SN_CHAR_SONIC;
    s_loaded_char = 0xFFu;
    s_char_pal_loaded = 0xFFu;
    s_super_mode = 0u;
    s_super_pal_loaded = 0u;
    s_pending_super_pal = 0u;
    s_emerald_pal_loaded = 0xFFu;
    s_pending_emerald_pal = 0xFFu;
    s_normal_spr_pals = g_nghz1_spr_pals;
    g_spr_pending_cnt = 0u;
    s_oam_rot = 0u;
    s_seen_gen = 0u;
    g_spr_cached_cnt = 0u;
    for (si = 0u; si < (sn_u16)((NGHZ1_OBJ_SPR_COUNT + 7u) >> 3); ++si) {
        g_spr_crit_bits[si] = 0u;
    }
    for (si = 0u; si < NGHZ1_OBJ_SPR_COUNT; ++si) {
        g_spr_seen_stamp[si] = 0u;
        g_spr_obj_vram_base[si] = 0u;
        if (is_critical_hazard_spr(si)) {
            g_spr_crit_bits[si >> 3] |= k_bit_mask[si & 7u];
        }
    }
    s_hud_ring_val = 0xFFFFu;
    s_hud_sec_val = 0xFFFFu;
    s_hud_vals[0] = (sn_u8)(NGHZ1_HUD_VRAM_BASE & 0xFFu);
    s_hud_vals[7] = 3u;
    s_prev_look_dir = 0;
    update_hud_ring_bcd(0u);
    update_hud_sec_bcd(0u);
    reset_obj_vram_cache();
    upload_hud_font();
    upload_sonic_frame(0u);
    upload_all_ring_frames();
}

#define draw_ring_16x16(idx, rsx, rsy, ring_tlo) \
    ngpc_put_ring16((sn_u16)(idx), (rsx), (rsy), (sn_u16)(ring_tlo))

/* Gameplay-critical incoming projectiles, boss weapons, and Moon Zone hazards/capsules */
static sn_u8 is_critical_hazard_spr(sn_u16 sid) {
    if (sid >= OBJ_SPR_XTRA_CAPSULE) {
        return (sn_u8)(sid == OBJ_SPR_XTRA_CAPSULE ||
                       sid == OBJ_SPR_XTRA_CAP_OPEN ||
                       sid == OBJ_SPR_XTRA_LASER ||
                       sid == OBJ_SPR_XTRA_CHARGE ||
                       sid == OBJ_SPR_XTRA_ROCK_LG ||
                       sid == OBJ_SPR_XTRA_ROCK_MD ||
                       sid == OBJ_SPR_CHAOS_EMERALD);
    }
    if (sid >= OBJ_SPR_BOSS6_SPIKE) {
        return (sn_u8)(sid == OBJ_SPR_BOSS6_SPIKE ||
                       sid == OBJ_SPR_BOSS6_LASER ||
                       sid == OBJ_SPR_BOSS6_PROJ_0 ||
                       sid == OBJ_SPR_BOSS6_PROJ_1 ||
                       sid == OBJ_SPR_BOSSX1_BALL_0 ||
                       sid == OBJ_SPR_BOSSX1_BALL_1 ||
                       sid == OBJ_SPR_BOSSX2_DRILL_0 ||
                       sid == OBJ_SPR_BOSSX2_DRILL_1 ||
                       sid == OBJ_SPR_BOSSX3_ORB);
    }
    if (sid == OBJ_SPR_PROJ_BOMB || sid == OBJ_SPR_PROJ_STING || sid == OBJ_SPR_PROJ_CLAW ||
        sid == OBJ_SPR_BOSS3_SPIKEBALL || sid == OBJ_SPR_BOSS4_ICICLE || sid == OBJ_SPR_BOSS5_ROCKET ||
        sid == OBJ_SPR_SBZ_SENBON_SPK || sid == OBJ_SPR_SBZ_FIREBALL_0 || sid == OBJ_SPR_SBZ_FIREBALL_1 ||
        sid == OBJ_SPR_CPZ_HANABII_PRJ || sid == OBJ_SPR_CPZ_SLOT_PRJ ||
        sid == OBJ_SPR_IMZ_SNOWBALL || sid == OBJ_SPR_IMZ_DRISAME_ICE ||
        sid == OBJ_SPR_IMZ_KURAA_ZAP || sid == OBJ_SPR_IMZ_PEN_PROJ ||
        sid == OBJ_SPR_AIZ_BOULDER || sid == OBJ_SPR_Z6_PLASMA_0 || sid == OBJ_SPR_Z6_PLASMA_1) {
        return 1u;
    }
    return 0u;
}

static sn_u8 draw_scatter_rings(sn_u8 idx, const SnEntityWorld *world, sn_s16 cam_x, sn_s16 cam_y, sn_u8 ring_tlo) {
    sn_u8 sc_mask;
    sn_u8 sc_off;
    if (!world || world->scatter_active == 0u || idx > (SPR_MAX - 4u)) {
        return idx;
    }
    sc_mask = (world->scatter_active <= 8u) ? 7u : 31u;
    sc_off = (sn_u8)(s_oam_rot & sc_mask);
#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
    return ngpc_emit_scatter_rings(
        (sn_u16)idx, world->scatter, (sn_u16)world->scatter_active, (sn_u16)sc_off,
        cam_x, cam_y, (sn_u16)ring_tlo
    );
#else
    {
        sn_u8 rem_sc = world->scatter_active;
        sn_u8 i;
        for (i = 0u; i < SN_MAX_SCATTER_RINGS && rem_sc > 0u && idx <= (SPR_MAX - 4u); ++i) {
            const SnScatterRing *sr = &world->scatter[(sn_u8)((sc_off + i) & 31u)];
            if (!sr->active) continue;
            rem_sc--;
            if (sr->timer < 60u && (sr->timer & 4u)) continue;
            idx = draw_ring_16x16(
                idx,
                (sn_s16)(sr->qx >> 8) - cam_x - 8,
                (sn_s16)(sr->qy >> 8) - cam_y - 16,
                ring_tlo
            );
        }
        return idx;
    }
#endif
}

static void prealloc_vis_list(const SnDrawObj *objs, const sn_u8 *vis, sn_u8 cnt) {
#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
    if (ngpc_prealloc_vis_list(objs, vis, (sn_u16)cnt,
                               NGHZ1_OBJ_VRAM_BASE, SN_OBJ_VRAM_POOL_CAP, NGHZ1_OBJ_SPR_COUNT)) {
        s_vram_pool_gen++;
    }
#else
    sn_u8 i;
    sn_u8 used = g_spr_vram_used;
    sn_u8 ccnt = g_spr_cached_cnt;
    sn_u8 pcnt = g_spr_pending_cnt;
    for (i = 0u; i < cnt; ++i) {
        sn_u16 sid = objs[vis[i]].spr_id;
        if (sid < NGHZ1_OBJ_SPR_COUNT && g_spr_obj_vram_base[sid] == 0u) {
            sn_u8 oc = g_nghz1_obj_frame_count[sid];
            if (oc != 0u && pcnt < 24u && ccnt < 64u &&
                (sn_u16)used + (sn_u16)oc <= SN_OBJ_VRAM_POOL_CAP) {
                g_spr_obj_vram_base[sid] = (sn_u16)(NGHZ1_OBJ_VRAM_BASE + (sn_u16)used);
                g_spr_cached_ids[ccnt++] = sid;
                used = (sn_u8)(used + oc);
                g_spr_pending_ids[pcnt++] = sid;
            }
        }
    }
    if (pcnt != g_spr_pending_cnt) {
        g_spr_vram_used = used;
        g_spr_cached_cnt = ccnt;
        g_spr_pending_cnt = pcnt;
        s_vram_pool_gen++;
    }
#endif
}

void spr_render_hide_all(void) {
    sn_u8 i;
    volatile u8 *oam = HW_SPR_DATA;
    for (i = 0u; i < SPR_MAX; ++i) {
        oam[1] = 0u;
        oam += 4;
        g_shadow_oam[((u16)i << 2) + 1u] = 0u;
    }
    s_prev_spr_count = 0u;
}

void spr_render_hide_gameplay(void) {
    sn_u8 i;
    volatile u8 *oam = HW_SPR_DATA + 48;
    for (i = 12u; i < SPR_MAX; ++i) {
        oam[1] = 0u;
        oam += 4;
        g_shadow_oam[((u16)i << 2) + 1u] = 0u;
    }
    s_prev_spr_count = 12u;
}

void spr_render_invalidate_obj_cache(void) {
    reset_obj_vram_cache();
    ngpc_zero_bytes(g_spr_seen_stamp, NGHZ1_OBJ_SPR_COUNT);
    s_seen_gen = 0u;
    s_emerald_pal_loaded = 0xFFu;
    s_char_pal_loaded = 0xFFu;
    upload_life_icon();
}

void spr_render_set_char(sn_u8 active_char) {
    sn_u8 c = (sn_u8)SN_CHAR_SONIC;
    if (active_char == (sn_u8)SN_CHAR_TAILS) {
        c = (sn_u8)SN_CHAR_TAILS;
    } else if (active_char == (sn_u8)SN_CHAR_KNUCKLES) {
        c = (sn_u8)SN_CHAR_KNUCKLES;
    } else if (active_char == (sn_u8)SN_CHAR_AMY) {
        c = (sn_u8)SN_CHAR_AMY;
    }
    s_active_char = c;
    s_loaded_sonic_frame = 0xFFu;
    s_loaded_char = 0xFFu;
    s_char_pal_loaded = 0xFFu;
}

void spr_render_set_super(sn_u8 is_super) {
    sn_u8 next = is_super ? 1u : 0u;
    if (next != s_super_mode) {
        s_super_mode = next;
        s_char_pal_loaded = 0xFFu;
    }
}

sn_u16 spr_render_vram_gen(void) {
    return s_vram_pool_gen;
}

void spr_render_bump_vram_gen(void) {
    s_vram_pool_gen++;
}

void spr_render_restore_gameplay_vram(void) {
    sn_u16 i;
    spr_render_hide_all();
    s_loaded_sonic_frame = 0xFFu;
    s_loaded_char = 0xFFu;
    s_char_pal_loaded = 0xFFu;
    s_super_mode = 0u;
    s_super_pal_loaded = 0u;
    s_pending_super_pal = 0u;
    s_emerald_pal_loaded = 0xFFu;
    s_pending_emerald_pal = 0xFFu;
    s_normal_spr_pals = g_nghz1_spr_pals;
    for (i = 0u; i < (sn_u16)(NGHZ1_SPR_PAL_COUNT * 4u); ++i) {
        HW_PAL_SPR[i] = g_nghz1_spr_pals[i];
    }
    upload_hud_font();
    upload_all_ring_frames();
    spr_render_invalidate_obj_cache();
}

/* VRAM layout for ending sprite modes:
 *   Sky mode   : all 159 ending sprite tiles loaded at 256..414 (below UI 441..511)
 *   Space mode : Super Sonic stays at 320..350; Sparkle B frames (0..3) loaded at 360..399
 */
#define END_SPACE_SPARKLE_VRAM_BASE 360u

static sn_u16 s_end_vram_base[END_SPR_COUNT];

static sn_u16 upload_ending_spr(sn_u8 spr_id, sn_u16 cur_vram) {
    sn_u16 start;
    sn_u8  count;

    if (spr_id >= END_SPR_COUNT) {
        return cur_vram;
    }
    start = g_end_spr_frame_start[spr_id];
    count = g_end_spr_frame_count[spr_id];
    s_end_vram_base[spr_id] = cur_vram;
    ngpc_copy_words(
        HW_TILE_DATA + ((u32)cur_vram << 3),
        g_end_spr_tiles + ((u32)start << 3),
        (sn_u16)((sn_u16)count << 3)
    );
    return (sn_u16)(cur_vram + (sn_u16)count);
}

static sn_u8 emit_ending_spr(sn_u8 idx, sn_u8 spr_id, sn_s16 ox, sn_s16 oy, sn_u16 vram_tile) {
    sn_u16 start;
    sn_u8  count;
    sn_u8  i;
    sn_u8 *oam;
    sn_u8 *pal_p;
    sn_u8  fl1 = (sn_u8)(SPR_FRONT | 1u);
    sn_u8  vtile;

    if (spr_id >= END_SPR_COUNT || idx >= SPR_MAX) {
        return idx;
    }
    start = g_end_spr_frame_start[spr_id];
    count = g_end_spr_frame_count[spr_id];
    vtile = (sn_u8)(vram_tile & 0xFFu);
    oam = g_shadow_oam + ((u16)idx << 2);
    pal_p = g_shadow_pal + idx;
    for (i = 0u; i < count && idx < SPR_MAX; ++i) {
        sn_s16 px = (sn_s16)(ox + (sn_s16)g_end_spr_cell_dx[start + i]);
        sn_s16 py = (sn_s16)(oy + (sn_s16)g_end_spr_cell_dy[start + i]);
        if (px > -8 && px < 160 && py > -8 && py < 120) {
            PUT_SPR_HI(oam, pal_p, idx, px, py, vtile, g_end_spr_cell_pal[start + i], fl1);
        }
        vtile++;
    }
    return idx;
}

void spr_render_ending_load_sky(sn_u8 active_char, sn_u8 pilot_char) {
    sn_u16 cur_vram = 256u;
    sn_u8  cbase = sn_ending_char_spr_base(active_char);
    sn_u8  pspr = (pilot_char == (sn_u8)SN_CHAR_TAILS) ? END_SPR_PILOT_TAILS : END_SPR_PILOT_SONIC;

    spr_render_hide_all();
    ngpc_copy_words(HW_PAL_SPR, g_end_spr_pals, END_SPR_PAL_WORDS);
    cur_vram = upload_ending_spr(END_SPR_TORNADO_0, cur_vram);
    cur_vram = upload_ending_spr(END_SPR_TORNADO_1, cur_vram);
    cur_vram = upload_ending_spr(END_SPR_CLOUD_XS, cur_vram);
    cur_vram = upload_ending_spr(pspr, cur_vram);
    cur_vram = upload_ending_spr((sn_u8)(cbase + 0u), cur_vram);
    cur_vram = upload_ending_spr((sn_u8)(cbase + 1u), cur_vram);
    cur_vram = upload_ending_spr((sn_u8)(cbase + 2u), cur_vram);
    (void)cur_vram;
    s_loaded_sonic_frame = 0xFFu;
    s_super_pal_loaded = 0xFFu;
    s_emerald_pal_loaded = 0xFFu;
    s_vram_pool_gen++;
}

void spr_render_ending_load_space(void) {
    sn_u16 sp_start = g_end_spr_frame_start[END_SPR_SPARKLE_0];
    sn_u16 sp_end = (sn_u16)(g_end_spr_frame_start[END_SPR_SPARKLE_3] +
                             (sn_u16)g_end_spr_frame_count[END_SPR_SPARKLE_3]);
    sn_u16 sp_tiles = (sn_u16)(sp_end - sp_start);

    spr_render_hide_all();
    /* PAL 0 = Super Sonic gold, PAL 1 = Sonic peach/red shoes, PAL END_SPR_PAL_SPARKLE = cyan-white Sparkle B */
    ngpc_copy_words(HW_PAL_SPR, g_supersonic_pal_a, 4u);
    ngpc_copy_words(HW_PAL_SPR + 4u, g_nghz1_spr_pals + 4u, 4u);
    ngpc_copy_words(HW_PAL_SPR + ((sn_u16)END_SPR_PAL_SPARKLE << 2),
                    g_end_spr_pals + ((sn_u16)END_SPR_PAL_SPARKLE << 2), 4u);
    ngpc_copy_words(
        HW_TILE_DATA + ((u32)END_SPACE_SPARKLE_VRAM_BASE << 3),
        g_end_spr_tiles + ((u32)sp_start << 3),
        (sn_u16)(sp_tiles << 3)
    );
    s_loaded_sonic_frame = 0xFFu;
    s_super_pal_loaded = 1u;
    s_emerald_pal_loaded = 0xFFu;
    s_vram_pool_gen++;
}

void spr_render_ending_frame(const SnEndingState *st) {
    sn_u8  idx = 0u;
    sn_u8  i;
    sn_u8 *oam;

    if (!st) {
        spr_render_hide_all();
        return;
    }

    if (st->kind == (sn_u8)SN_ENDING_TRUE && st->phase == (sn_u8)SN_TEND_SPACE_SPARKLE) {
        /* 1. Sparkle B drawn first (lower OAM index = in front of Super Sonic) */
        if (st->sparkle_vis) {
            sn_u8  sf = (sn_u8)(st->sparkle_frame & 3u);
            sn_u8  sid = (sn_u8)(END_SPR_SPARKLE_0 + sf);
            sn_u16 vtile = (sn_u16)(END_SPACE_SPARKLE_VRAM_BASE +
                                    (g_end_spr_frame_start[sid] - g_end_spr_frame_start[END_SPR_SPARKLE_0]));
            idx = emit_ending_spr(idx, sid, st->sparkle_x, st->sparkle_y, vtile);
        }
        /* 2. Shimmering Super Sonic hover above Earth */
        if (st->char_vis && st->char_pose == SN_END_POSE_SUPER_HOVER) {
            sn_u8  frame_idx = (sn_u8)(SN_FRAME_SUPER_FLY0 + ((st->phase_timer >> 2) & 3u));
            sn_u16 start;
            sn_u8  count;
            sn_u8  vtile = (sn_u8)(NGHZ1_SONIC_VRAM_BASE & 0xFFu);
            sn_u8  fl1 = (sn_u8)(SPR_FRONT | SPR_HFLIP | 1u);
            sn_u8 *pal_p = g_shadow_pal + idx;
            /* ART-01: cycle between base gold and bright radiant gold shimmer in PAL 0
               (never swap Layer B shoe/skin g_supersonic_pal_b into PAL 0). */
            static const sn_u16 s_supersonic_pal_a_hi[4] = { 0x0000u, 0x008Bu, 0x06FFu, 0x0FFFu };
            const sn_u16 *spal = ((st->phase_timer >> 2) & 1u) ? s_supersonic_pal_a_hi : g_supersonic_pal_a;

            ngpc_copy_words(HW_PAL_SPR, spal, 4u);
            upload_sonic_frame_ex(frame_idx, 0u);
            start = g_nghz1_sonic_frame_start[frame_idx];
            count = g_nghz1_sonic_frame_count[frame_idx];
            oam = g_shadow_oam + ((u16)idx << 2);
            for (i = 0u; i < count && idx < SPR_MAX; ++i) {
                sn_s16 px = (sn_s16)(st->char_x - 8 - (sn_s16)g_nghz1_sonic_cell_dx[start + i]);
                sn_s16 py = (sn_s16)(st->char_y + (sn_s16)g_nghz1_sonic_cell_dy[start + i]);
                if (px > -8 && px < 160 && py > -8 && py < 120) {
                    PUT_SPR_HI(oam, pal_p, idx, px, py, vtile, g_nghz1_sonic_cell_pal[start + i], fl1);
                }
                vtile++;
            }
        }
    } else {
        /* Sky/Tornado scenes: draw foreground cloud -> character -> pilot -> Tornado */
        if (st->fg_cloud_vis) {
            idx = emit_ending_spr(idx, END_SPR_CLOUD_XS, st->fg_cloud_x, st->fg_cloud_y,
                                  s_end_vram_base[END_SPR_CLOUD_XS]);
        }
        if (st->char_vis && st->char_pose <= SN_END_POSE_WING) {
            sn_u8 cspr = (sn_u8)(sn_ending_char_spr_base(st->active_char) + st->char_pose);
            idx = emit_ending_spr(idx, cspr, st->char_x, st->char_y, s_end_vram_base[cspr]);
        }
        if (st->tornado_vis) {
            sn_u8 pspr = (st->pilot_char == (sn_u8)SN_CHAR_TAILS) ? END_SPR_PILOT_TAILS : END_SPR_PILOT_SONIC;
            sn_u8 tspr = (sn_u8)(END_SPR_TORNADO_0 + (st->tornado_frame & 1u));
            idx = emit_ending_spr(idx, pspr, (sn_s16)(st->tornado_x + 2), (sn_s16)(st->tornado_y - 12),
                                  s_end_vram_base[pspr]);
            idx = emit_ending_spr(idx, tspr, st->tornado_x, st->tornado_y, s_end_vram_base[tspr]);
        }
    }

    oam = g_shadow_oam + ((u16)idx << 2);
    for (i = idx; i < SPR_MAX; ++i) {
        oam[1] = 0u;
        oam += 4;
    }
    ngpc_copy_words(HW_SPR_DATA, g_shadow_oam, 128u);
    ngpc_copy_words(HW_SPR_PAL, g_shadow_pal, 32u);
    s_prev_spr_count = idx;
}

#if SN_DEBUG_BUILD
void spr_render_set_perf(sn_u8 enabled, sn_u16 scanlines, sn_u8 vblanks) {
    sn_u8 h = 0u;
    sn_u8 t = 0u;
    s_perf_on = enabled;
    if (!enabled) {
        return;
    }
    if (scanlines > 999u) scanlines = 999u;
    while (scanlines >= 100u) { scanlines = (sn_u16)(scanlines - 100u); h++; }
    while (scanlines >= 10u)  { scanlines = (sn_u16)(scanlines - 10u);  t++; }
    s_perf_d2 = h;
    s_perf_d1 = t;
    s_perf_d0 = (sn_u8)scanlines;
    s_perf_vb = (vblanks <= 9u) ? vblanks : 9u;
}

static void split2(sn_u16 v, sn_u8 *hi, sn_u8 *lo) {
    sn_u8 t = 0u;
    if (v > 99u) v = 99u;
    while (v >= 10u) { v = (sn_u16)(v - 10u); t++; }
    *hi = t;
    *lo = (sn_u8)v;
}

void spr_render_set_perf_split(sn_u16 dp, sn_u16 de, sn_u16 ds, sn_u16 dk) {
    /* Store in units of 4 scanlines (00..99 -> 0..396 scanlines) so 2 digits never saturate */
    split2((sn_u16)(dp >> 2), &s_ps_p1, &s_ps_p0);
    split2((sn_u16)(de >> 2), &s_ps_e1, &s_ps_e0);
    split2((sn_u16)(ds >> 2), &s_ps_s1, &s_ps_s0);
    split2((sn_u16)(dk >> 2), &s_ps_k1, &s_ps_k0);
}
#endif

void spr_render_title_char(sn_s16 sx, sn_s16 sy, sn_u8 char_id, sn_u8 frame_idx, sn_u8 anim_tick) {
    sn_u8  idx = 0u;
    sn_u16 start;
    sn_u8  count;
    sn_u8  i;
    sn_u8  ring_tlo;
    sn_u8  use_char = (sn_u8)SN_CHAR_SONIC;
    sn_u8 *oam = g_shadow_oam;
    sn_u8 *pal_p = g_shadow_pal;
    sn_u8  fl1 = (sn_u8)(SPR_FRONT | SPR_HFLIP | 1u);
    sn_u8  vtile = (sn_u8)(NGHZ1_SONIC_VRAM_BASE & 0xFFu);
    const sn_u16 *fstart;
    const sn_u8  *fcount;
    const sn_s8  *cdx;
    const sn_s8  *cdy;
    const sn_u8  *cpal;

    if (char_id == (sn_u8)SN_CHAR_TAILS) {
        use_char = (sn_u8)SN_CHAR_TAILS;
        if (frame_idx >= TAILS_FRAME_COUNT) frame_idx = 0u;
        fstart = g_tails_frame_start;
        fcount = g_tails_frame_count;
        cdx = g_tails_cell_dx;
        cdy = g_tails_cell_dy;
        cpal = g_tails_cell_pal;
    } else if (char_id == (sn_u8)SN_CHAR_KNUCKLES) {
        use_char = (sn_u8)SN_CHAR_KNUCKLES;
        if (frame_idx >= KNUX_FRAME_COUNT) frame_idx = 0u;
        fstart = g_knux_frame_start;
        fcount = g_knux_frame_count;
        cdx = g_knux_cell_dx;
        cdy = g_knux_cell_dy;
        cpal = g_knux_cell_pal;
    } else if (char_id == (sn_u8)SN_CHAR_AMY) {
        use_char = (sn_u8)SN_CHAR_AMY;
        if (frame_idx >= AMY_FRAME_COUNT) frame_idx = 0u;
        fstart = g_amy_frame_start;
        fcount = g_amy_frame_count;
        cdx = g_amy_cell_dx;
        cdy = g_amy_cell_dy;
        cpal = g_amy_cell_pal;
    } else {
        if (frame_idx >= NGHZ1_SONIC_FRAME_COUNT) frame_idx = 0u;
        fstart = g_nghz1_sonic_frame_start;
        fcount = g_nghz1_sonic_frame_count;
        cdx = g_nghz1_sonic_cell_dx;
        cdy = g_nghz1_sonic_cell_dy;
        cpal = g_nghz1_sonic_cell_pal;
    }

    /* Call ngpc_copy_words directly per branch (avoid NgpCraft 0.1.0-alpha dropping local pal_a pointer) */
    if (s_char_pal_loaded != use_char) {
        if (use_char == (sn_u8)SN_CHAR_TAILS) {
            ngpc_copy_words(HW_PAL_SPR, g_tails_pal_a, 4u);
            ngpc_copy_words(HW_PAL_SPR + 4u, g_tails_pal_b, 4u);
        } else if (use_char == (sn_u8)SN_CHAR_KNUCKLES) {
            ngpc_copy_words(HW_PAL_SPR, g_knux_pal_a, 4u);
            ngpc_copy_words(HW_PAL_SPR + 4u, g_knux_pal_b, 4u);
        } else if (use_char == (sn_u8)SN_CHAR_AMY) {
            ngpc_copy_words(HW_PAL_SPR, g_amy_pal_a, 4u);
            ngpc_copy_words(HW_PAL_SPR + 4u, g_amy_pal_b, 4u);
        } else {
            ngpc_copy_words(HW_PAL_SPR, g_nghz1_spr_pals, 8u);
        }
        s_char_pal_loaded = use_char;
    }
    upload_sonic_frame_ex(frame_idx, use_char);
    start = fstart[frame_idx];
    count = fcount[frame_idx];
    for (i = 0u; i < count && idx < SPR_MAX; ++i) {
        sn_s16 px = sx - 8 - (sn_s16)cdx[start + i];
        sn_s16 py = sy + (sn_s16)cdy[start + i];
        if (px > -8 && px < 160 && py > -8 && py < 152) {
            PUT_SPR_HI(oam, pal_p, idx, px, py, vtile, cpal[start + i], fl1);
        }
        vtile++;
    }

    ring_tlo = (sn_u8)((NGHZ1_RING_VRAM_BASE & 0xFFu) + (((anim_tick >> 3) & 3u) << 2));
    idx = draw_ring_16x16(idx, sx - 44, sy - 6, ring_tlo);
    idx = draw_ring_16x16(idx, sx + 28, sy - 6, ring_tlo);

    oam = g_shadow_oam + ((u16)idx << 2);
    for (i = idx; i < SPR_MAX; ++i) {
        oam[1] = 0u;
        oam += 4;
    }
    ngpc_copy_words(HW_SPR_DATA, g_shadow_oam, 128u);
    ngpc_copy_words(HW_SPR_PAL, g_shadow_pal, 32u);
    s_prev_spr_count = idx;
}

void spr_render_title_sonic(sn_s16 sx, sn_s16 sy, sn_u8 frame_idx, sn_u8 anim_tick) {
    spr_render_title_char(sx, sy, (sn_u8)SN_CHAR_SONIC, frame_idx, anim_tick);
}

void spr_render_prepare(const SnPlayerState *p, const SnEntityWorld *world, const SnActDesc *act, sn_u8 anim_tick) {
    sn_u8  idx = 0u;
    sn_u8  used_cnt;
    sn_u8 *oam;
    sn_u8 *pal_p;
    sn_s16 cam_x;
    sn_s16 cam_y;
    sn_s16 sonic_wx = (sn_s16)(p->qWorldX >> 8);
    sn_s16 sonic_wy = (sn_s16)(p->qWorldY >> 8);
    sn_u8  sonic_frame = p->anim_frame;
    sn_u16 start;
    sn_u8  count;
    sn_s16 sx_base;
    sn_s16 sy_base;
    sn_u8  fl1;
    sn_u8  hud_fl1 = (sn_u8)(SPR_FRONT | 1u);
    sn_u8  hud_base = (sn_u8)(NGHZ1_HUD_VRAM_BASE & 0xFFu);
    sn_u8  lives_d;
    sn_u16 lo;
    sn_u8  ring_tlo;
    sn_u16 first;
    sn_u16 vis_count;
    sn_u16 cur_off;
    sn_s16 min_rx;
    sn_s16 max_rx;

    sn_camera_get_active_view(&cam_x, &cam_y);
    if (p->looking_up || p->crouching || s_prev_look_dir != 0) {
        sn_s8 look_dir = 0;
        if (!p->in_air && !p->cutscene_lock && !p->ia_override && !p->dead_timer) {
            if (p->looking_up) {
                look_dir = (p->stage_flags & SN_STG_GRAVITY_INV) ? 1 : -1;
            } else if (p->crouching) {
                look_dir = (p->stage_flags & SN_STG_GRAVITY_INV) ? -1 : 1;
            }
        }
        if (look_dir != s_prev_look_dir) {
            s_prev_look_dir = look_dir;
            sn_camera_set_look_dir(look_dir);
        }
    }
    s_oam_rot++;
    /* Hook Rail (ride_kind=1) clears p->hanging for SA1 moveState parity, so sn_player_step_after_cam
     * overwrites p->anim_frame with walk/run/idle. Force visual HANG0/HANG1 for all SBZ hanging rides. */
    if (world && (world->ride_kind == 1u || world->ride_kind == 2u ||
                  world->ride_kind == 3u || world->ride_kind == 6u)) {
        sonic_frame = ((anim_tick >> 3) & 1u) ? SN_FRAME_HANG1 : SN_FRAME_HANG0;
    }
    s_pending_sonic_frame = sonic_frame;
    s_normal_spr_pals = (act && act->spr_pals) ? act->spr_pals : g_nghz1_spr_pals;
    s_pending_super_pal = (sn_u8)((s_super_mode ||
                                   (s_active_char == (sn_u8)SN_CHAR_SONIC &&
                                    sonic_frame >= SN_FRAME_SUPER_FLY0 && sonic_frame <= SN_FRAME_SUPER_TRANS1) ||
                                   (act && act->spr_pals == g_moon_spr_pals)) ? 1u : 0u);
    s_pending_emerald_pal = 0xFFu;
    ring_tlo = (sn_u8)((NGHZ1_RING_VRAM_BASE & 0xFFu) + (((anim_tick >> 3) & 3u) << 2));

    /* 1. Fixed 12..14-sprite Essential HUD (in front on K2GE; ASM fast emit) */
    if (p->ring_count != s_hud_ring_val) {
        update_hud_ring_bcd(p->ring_count);
    }
    if (p->timer_secs != s_hud_sec_val) {
        update_hud_sec_bcd(p->timer_secs);
    }
    lives_d = (p->lives <= 9u) ? p->lives : 9u;
    s_hud_vals[7] = lives_d;
    idx = ngpc_emit_hud_oam(s_hud_vals);
    if (s_hud_ring_val == 0u && (anim_tick & 16u) != 0u) {
        g_shadow_pal[0] = 4u; /* mini ring: PAL 3 gold -> PAL 4 red (0x004F) */
        g_shadow_oam[4] = (sn_u8)((NGHZ1_HUD_VRAM_BASE + 31u) & 0xFFu); /* red-ready '0' */
        g_shadow_pal[1] = 4u; /* '0' digit: PAL 4 red (0x004F) */
    }

    /* 2. Dual-layer 6-color Sonic / Super Sonic ALWAYS drawn first among gameplay sprites.
     * Blink on anim_tick (not invuln_timer) so held invuln_timer during Moon Zone
     * knockback spin never freezes Super Sonic invisible for 24+ consecutive frames. */
    if (p->invuln_timer == 0u || (anim_tick & 2u) == 0u) {
        sn_u8 hf = 0u;
        sn_u8 vf = 0u;
        const sn_s8 *cdx;
        const sn_s8 *cdy;
        const sn_u8 *cpal;
        sn_u8 vtile = (sn_u8)(NGHZ1_SONIC_VRAM_BASE & 0xFFu);

        sx_base = sonic_wx - cam_x;
        sy_base = sonic_wy - cam_y;

        if (!p->in_air && !p->rolling && p->ground_mode == 3u &&
            p->rotation >= 0xA0u && p->rotation <= 0xD0u) {
            hf = 0u;
            vf = (p->qSpeedGround < 0) ? 1u : 0u;
        } else if (!p->in_air && !p->rolling && p->ground_mode == 1u &&
                   p->rotation >= 0x30u && p->rotation < 0x60u) {
            hf = 1u;
            vf = (p->qSpeedGround >= 0) ? 1u : 0u;
            sx_base = (sn_s16)(sx_base + 1);
        } else if (!p->in_air && !p->rolling && p->ground_mode == 2u) {
            hf = p->facing_left ? 1u : 0u;
            vf = 1u;
        } else {
            hf = p->facing_left ? 0u : 1u;
            vf = 0u;
        }

        if (p->stage_flags & SN_STG_GRAVITY_INV) {
            vf = (sn_u8)(vf ^ 1u);
        }

        /* Spin frames are anchored for off_y=9 (rolling/spindash); ground combo SN_ATK_ROLL keeps off_y=14. */
        if (sonic_frame >= SN_FRAME_SPIN0 && sonic_frame <= (sn_u8)(SN_FRAME_SPIN0 + 3u) &&
            !p->in_air && (p->off_y == 0 || p->off_y > 9)) {
            sn_s16 cur_oy = (sn_s16)(p->off_y ? p->off_y : 14);
            sn_s16 roll_dy = (sn_s16)(cur_oy - 9);
            sy_base = (sn_s16)(vf ? (sy_base - roll_dy) : (sy_base + roll_dy));
        } else if ((sonic_frame == SN_FRAME_HANG0 || sonic_frame == SN_FRAME_HANG1) &&
                   world && !vf &&
                   (world->ride_kind == 1u || world->ride_kind == 2u ||
                    world->ride_kind == 3u || world->ride_kind == 6u)) {
            /* Visual-only hand alignment to SBZ hook grab bar (dy=+10) and crane prongs (dy=+13). */
            sn_s16 hand_top = -27;
            sn_s16 bar_dy = -26;
            if (!s_pending_super_pal) {
                if (s_active_char == (sn_u8)SN_CHAR_KNUCKLES) {
                    hand_top = -29;
                } else if (s_active_char == (sn_u8)SN_CHAR_TAILS ||
                           s_active_char == (sn_u8)SN_CHAR_AMY) {
                    hand_top = -22;
                }
            }
            if (world->ride_kind == 2u) {
                /* Swinging hook drawn at hy (bar hy+10), player physics py=hy+18. */
                bar_dy = -8;
            } else if (world->ride_kind == 3u) {
                /* Crane claw drawn at cy+40 (prongs cy+53), player physics py=cy+56. */
                bar_dy = -3;
            }
            sy_base = (sn_s16)(sy_base + (bar_dy - hand_top));
        }

        fl1 = p->hidden ? (sn_u8)(SPR_BEHIND | 1u) : (sn_u8)(SPR_FRONT | 1u);
        if (hf) fl1 = (sn_u8)(fl1 | SPR_HFLIP);
        if (vf) fl1 = (sn_u8)(fl1 | SPR_VFLIP);

        if (s_active_char == (sn_u8)SN_CHAR_KNUCKLES && !s_pending_super_pal) {
            if (sonic_frame >= KNUX_FRAME_COUNT) {
                sonic_frame = 0u;
            }
            start = g_knux_frame_start[sonic_frame];
            count = g_knux_frame_count[sonic_frame];
            cdx = g_knux_cell_dx + start;
            cdy = g_knux_cell_dy + start;
            cpal = g_knux_cell_pal + start;
        } else if (s_active_char == (sn_u8)SN_CHAR_TAILS && !s_pending_super_pal) {
            if (sonic_frame >= TAILS_FRAME_COUNT) {
                sonic_frame = 0u;
            }
            start = g_tails_frame_start[sonic_frame];
            count = g_tails_frame_count[sonic_frame];
            cdx = g_tails_cell_dx + start;
            cdy = g_tails_cell_dy + start;
            cpal = g_tails_cell_pal + start;
        } else if (s_active_char == (sn_u8)SN_CHAR_AMY && !s_pending_super_pal) {
            if (sonic_frame >= AMY_FRAME_COUNT) {
                sonic_frame = 0u;
            }
            start = g_amy_frame_start[sonic_frame];
            count = g_amy_frame_count[sonic_frame];
            cdx = g_amy_cell_dx + start;
            cdy = g_amy_cell_dy + start;
            cpal = g_amy_cell_pal + start;
        } else {
            if (sonic_frame >= NGHZ1_SONIC_FRAME_COUNT) {
                sonic_frame = 0u;
            }
            start = g_nghz1_sonic_frame_start[sonic_frame];
            count = g_nghz1_sonic_frame_count[sonic_frame];
            cdx = g_nghz1_sonic_cell_dx + start;
            cdy = g_nghz1_sonic_cell_dy + start;
            cpal = g_nghz1_sonic_cell_pal + start;
        }

#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
        {
            sn_u16 cnt_arg = (sn_u16)count;
            if (!s_pending_super_pal) {
                if (s_active_char == (sn_u8)SN_CHAR_KNUCKLES) {
                    cnt_arg = (sn_u16)(cnt_arg | 0x0100u);
                } else if (s_active_char == (sn_u8)SN_CHAR_TAILS) {
                    cnt_arg = (sn_u16)(cnt_arg | 0x0200u);
                } else if (s_active_char == (sn_u8)SN_CHAR_AMY) {
                    cnt_arg = (sn_u16)(cnt_arg | 0x0300u);
                }
            }
            idx = ngpc_put_metacells(
                (sn_u16)idx, sx_base, sy_base,
                cdx, cdy, cpal, cnt_arg,
                (sn_u16)((NGHZ1_SONIC_VRAM_BASE & 0xFFu) | ((sn_u16)fl1 << 8))
            );
        }
#else
        if (!vf) {
            idx = ngpc_put_metacells(
                (sn_u16)idx, sx_base, sy_base,
                cdx, cdy, cpal, (sn_u16)count,
                (sn_u16)((NGHZ1_SONIC_VRAM_BASE & 0xFFu) | ((sn_u16)fl1 << 8))
            );
        } else {
            sn_u8 i;
            oam = g_shadow_oam + ((u16)idx << 2);
            pal_p = g_shadow_pal + idx;
            for (i = 0u; i < count && idx < SPR_MAX; ++i) {
                sn_s16 dx = (sn_s16)(*cdx++);
                sn_s16 dy = (sn_s16)(*cdy++);
                sn_s16 px = hf ? (sx_base - 8 - dx) : (sx_base + dx);
                sn_s16 py = (sn_s16)(sy_base - 7 - dy);
                sn_u8  cp = *cpal++;
                if (px > -8 && px < 160 && py > -8 && py < 120) {
                    PUT_SPR_HI(oam, pal_p, idx, px, py, vtile, cp, fl1);
                }
                vtile++;
            }
        }
#endif
    }

    /* 2b. Underwater 5-4-3-2-1-0 drowning countdown above player's head (SA1 player.c:4361-4379: 2s per digit) */
    if (p->underwater && p->air_timer >= 1140u && !p->dead_timer && idx < SPR_MAX) {
        sn_u8 cd = 5u;
        sn_s16 cdx_s = (sn_s16)(sonic_wx - cam_x - 4);
        sn_s16 cdy_s = (sn_s16)(sonic_wy - cam_y - 26);
        if (p->air_timer >= 1740u)      cd = 0u;
        else if (p->air_timer >= 1620u) cd = 1u;
        else if (p->air_timer >= 1500u) cd = 2u;
        else if (p->air_timer >= 1380u) cd = 3u;
        else if (p->air_timer >= 1260u) cd = 4u;
        if ((anim_tick & 8u) == 0u && cdx_s >= 0 && cdx_s < 152 && cdy_s >= 0 && cdy_s < 112) {
            oam = g_shadow_oam + ((u16)idx << 2);
            pal_p = g_shadow_pal + idx;
            PUT_SPR_HI(oam, pal_p, idx, (sn_u8)cdx_s, (sn_u8)cdy_s, (sn_u8)(hud_base + cd), 3u, hud_fl1);
        }
    }

    /* 3. Dynamic Stage Objects, Badniks, Boss, and VFX (ASM Pass 1 classify + ASM fast draw) */
    if (world && world->draw_count > 0u) {
        sn_u8  draw_cnt = world->draw_count;
        sn_u8  prio_cnt = world->prio_draw_count;
        sn_u8  vis_crit_cnt;
        sn_u8  vis_prio_cnt;
        sn_u8  near_cnt;
        sn_u8  far_cnt;
        sn_u8  dyn_start_idx;
        sn_u8  gen;
        sn_u8  r_idx;

        s_seen_gen++;
        if (s_seen_gen == 0u) {
            ngpc_zero_bytes(g_spr_seen_stamp, NGHZ1_OBJ_SPR_COUNT);
            s_seen_gen = 1u;
        }
        gen = s_seen_gen;

        if (draw_cnt > SN_MAX_DRAW_OBJS) {
            draw_cnt = SN_MAX_DRAW_OBJS;
        }
        if (prio_cnt > draw_cnt) {
            prio_cnt = draw_cnt;
        }

        s_spr_cls.cam_x = cam_x;
        s_spr_cls.cam_y = cam_y;
        s_spr_cls.sonic_wx = sonic_wx;
        s_spr_cls.sonic_wy = sonic_wy;
        s_spr_cls.draw_cnt = draw_cnt;
        s_spr_cls.prio_cnt = prio_cnt;
        s_spr_cls.gen = gen;
#if defined(__GNUC__) || defined(_MSC_VER) || defined(SN_HOST_BUILD) || defined(SN_HOST_TEST)
        ngpc_zero_bytes(&s_spr_cls.vis_crit_cnt, 19u);
#endif
        s_spr_cls.spr_count_lim = NGHZ1_OBJ_SPR_COUNT;
        ngpc_spr_classify_objs(world->draw_objs, &s_spr_cls);

        vis_crit_cnt = s_spr_cls.vis_crit_cnt;
        vis_prio_cnt = s_spr_cls.vis_prio_cnt;
        near_cnt = s_spr_cls.near_cnt;
        far_cnt = s_spr_cls.far_cnt;

        /* Evict stale VRAM entries in-place when needed; skip all checks on cache-hit frames */
        if (s_spr_cls.miss_cnt > 0u) {
            s_rem_miss = (sn_u8)((s_spr_cls.miss_cnt < 255u) ? s_spr_cls.miss_cnt : 255u);
            if (s_hole_cnt > 0u) {
                if (vis_crit_cnt > 0u) alloc_from_holes_vis_list(world->draw_objs, g_spr_vis_crit, vis_crit_cnt);
                if (vis_prio_cnt > 0u) alloc_from_holes_vis_list(world->draw_objs, g_spr_vis_prio, vis_prio_cnt);
                if (near_cnt > 0u)     alloc_from_holes_vis_list(world->draw_objs, g_spr_vis_near, near_cnt);
                if (far_cnt > 0u)      alloc_from_holes_vis_list(world->draw_objs, g_spr_vis_far, far_cnt);
            }
            if (s_rem_miss > 0u) {
                if (((sn_u16)g_spr_vram_used + s_spr_cls.miss_tiles > SN_OBJ_VRAM_POOL_CAP) ||
                    ((sn_u16)g_spr_cached_cnt + s_rem_miss > 64u) ||
                    ((sn_u16)g_spr_pending_cnt + s_rem_miss > 24u)) {
                    trim_unseen_vram_tail(gen);
                    if (((sn_u16)g_spr_vram_used + s_spr_cls.miss_tiles > SN_OBJ_VRAM_POOL_CAP) ||
                        ((sn_u16)g_spr_cached_cnt + s_rem_miss > 64u) ||
                        ((sn_u16)g_spr_pending_cnt + s_rem_miss > 24u)) {
                        coalesce_unseen_vram_holes(gen);
                        if (s_hole_cnt > 0u) {
                            if (vis_crit_cnt > 0u) alloc_from_holes_vis_list(world->draw_objs, g_spr_vis_crit, vis_crit_cnt);
                            if (vis_prio_cnt > 0u) alloc_from_holes_vis_list(world->draw_objs, g_spr_vis_prio, vis_prio_cnt);
                            if (near_cnt > 0u)     alloc_from_holes_vis_list(world->draw_objs, g_spr_vis_near, near_cnt);
                            if (far_cnt > 0u)      alloc_from_holes_vis_list(world->draw_objs, g_spr_vis_far, far_cnt);
                        }
                    }
                }
            }
            if (s_rem_miss > 0u) {
                if (vis_crit_cnt > 0u) prealloc_vis_list(world->draw_objs, g_spr_vis_crit, vis_crit_cnt);
                if (vis_prio_cnt > 0u) prealloc_vis_list(world->draw_objs, g_spr_vis_prio, vis_prio_cnt);
                if (near_cnt > 0u)     prealloc_vis_list(world->draw_objs, g_spr_vis_near, near_cnt);
                if (far_cnt > 0u)      prealloc_vis_list(world->draw_objs, g_spr_vis_far, far_cnt);
                if (s_spr_cls.crit_prio_miss_tiles > 0u && s_spr_cls.vis_unique_tiles <= SN_OBJ_VRAM_POOL_CAP) {
                    if (has_uncached_vis(world->draw_objs, g_spr_vis_crit, vis_crit_cnt) ||
                        has_uncached_vis(world->draw_objs, g_spr_vis_prio, vis_prio_cnt)) {
                        reset_obj_vram_cache();
                        if (vis_crit_cnt > 0u) prealloc_vis_list(world->draw_objs, g_spr_vis_crit, vis_crit_cnt);
                        if (vis_prio_cnt > 0u) prealloc_vis_list(world->draw_objs, g_spr_vis_prio, vis_prio_cnt);
                        if (near_cnt > 0u)     prealloc_vis_list(world->draw_objs, g_spr_vis_near, near_cnt);
                        if (far_cnt > 0u)      prealloc_vis_list(world->draw_objs, g_spr_vis_far, far_cnt);
                    }
                }
            }
        }

        /* 3a. Critical incoming hazards, projectiles, Hidden Chaos Emerald, and Moon Zone capsules */
        if (vis_crit_cnt > 0u && idx < SPR_MAX) {
            if (act && act->emerald_bit < SA1_MENU_EMERALD_COUNT) {
                sn_u8 ci;
                for (ci = 0u; ci < vis_crit_cnt; ++ci) {
                    if (world->draw_objs[g_spr_vis_crit[ci]].spr_id == OBJ_SPR_CHAOS_EMERALD) {
                        s_pending_emerald_pal = act->emerald_bit;
                        break;
                    }
                }
            }
            if ((sn_u16)idx + s_spr_cls.crit_oam_total <= SPR_MAX) {
                idx = ngpc_draw_obj_list((sn_u16)idx, world->draw_objs, g_spr_vis_crit, (sn_u16)vis_crit_cnt, cam_x, cam_y);
            } else {
                sn_u8 rot_off = (sn_u8)(s_oam_rot & 7u);
                while (rot_off >= vis_crit_cnt) {
                    rot_off = (sn_u8)(rot_off - vis_crit_cnt);
                }
                idx = ngpc_draw_obj_list_rot(
                    (sn_u16)idx, world->draw_objs, g_spr_vis_crit,
                    (sn_u16)vis_crit_cnt, (sn_u16)rot_off, cam_x, cam_y, 0xFFu
                );
            }
        }

        /* 3b. Active Boss core / weakpoint drawn next in priority order */
        if (vis_prio_cnt > 0u && idx < SPR_MAX) {
            idx = ngpc_draw_obj_list((sn_u16)idx, world->draw_objs, g_spr_vis_prio, (sn_u16)vis_prio_cnt, cam_x, cam_y);
        }

        /* 3b-moon. In Moon Zone, capsule scattered rings are Super Sonic's lifebar */
        if (s_pending_super_pal && world->scatter_active > 0u) {
            idx = draw_scatter_rings(idx, world, cam_x, cam_y, ring_tlo);
        }

        /* 3c. Secondary boss parts, interactables, badniks, and VFX: near-Sonic first, rotate only on overflow */
        dyn_start_idx = idx;
        if ((sn_u16)idx + s_spr_cls.dyn_oam_total <= SPR_MAX) {
            if (near_cnt > 0u && idx < SPR_MAX) {
                idx = ngpc_draw_obj_list((sn_u16)idx, world->draw_objs, g_spr_vis_near, (sn_u16)near_cnt, cam_x, cam_y);
            }
            if (far_cnt > 0u && idx < SPR_MAX) {
                idx = ngpc_draw_obj_list((sn_u16)idx, world->draw_objs, g_spr_vis_far, (sn_u16)far_cnt, cam_x, cam_y);
            }
        } else {
            if (near_cnt > 0u) {
                if ((sn_u16)idx + s_spr_cls.near_oam_total <= SPR_MAX) {
                    idx = ngpc_draw_obj_list((sn_u16)idx, world->draw_objs, g_spr_vis_near, (sn_u16)near_cnt, cam_x, cam_y);
                } else {
                    sn_u8 rot_off = (sn_u8)(s_oam_rot & 7u);
                    while (rot_off >= near_cnt) {
                        rot_off = (sn_u8)(rot_off - near_cnt);
                    }
                    idx = ngpc_draw_obj_list_rot(
                        (sn_u16)idx, world->draw_objs, g_spr_vis_near,
                        (sn_u16)near_cnt, (sn_u16)rot_off, cam_x, cam_y, (sn_u16)dyn_start_idx
                    );
                }
            }
            if (far_cnt > 0u && idx < SPR_MAX) {
                sn_u8 rot_off = 0u;
                if (far_cnt > 1u) {
                    rot_off = (sn_u8)(s_oam_rot & 7u);
                    while (rot_off >= far_cnt) {
                        rot_off = (sn_u8)(rot_off - far_cnt);
                    }
                }
                idx = ngpc_draw_obj_list_rot(
                    (sn_u16)idx, world->draw_objs, g_spr_vis_far,
                    (sn_u16)far_cnt, (sn_u16)rot_off, cam_x, cam_y, (sn_u16)dyn_start_idx
                );
            }
        }
    }

    /* 3d. Optional water-surface wave line (after Player, HUD, Boss/objects; sparse during Boss 4 lock) */
    if (p->water_level > 0 && idx < SPR_MAX) {
        sn_u8 is_boss4_lock = (sn_u8)(act && act->has_boss && act->zone_id == SN_ZONE_IMZ &&
                                      p->cam.max_x <= act->boss_spawn_x);
        sn_s16 wy = (sn_s16)(p->water_level - cam_y);
        if (wy >= -4 && wy < 120) {
            sn_u8 wx_off = (sn_u8)((anim_tick >> 2) & 7u);
            sn_u8 wy_u = (wy < 2) ? 0u : (sn_u8)(wy - 2);
            sn_u8 wave_tlo = (sn_u8)((NGHZ1_SONIC_VRAM_BASE + 31u) & 0xFFu);
            sn_u8 wcnt = is_boss4_lock ? 5u : 10u;
            sn_u8 wshift = is_boss4_lock ? 5u : 4u;
            sn_u8 wcol;
            oam = g_shadow_oam + ((u16)idx << 2);
            pal_p = g_shadow_pal + idx;
            for (wcol = 0u; wcol < wcnt && idx < SPR_MAX; ++wcol) {
                sn_u8 wx = (sn_u8)((wcol << wshift) + wx_off);
                PUT_SPR_HI(oam, pal_p, idx, wx, wy_u, wave_tlo, 5u, hud_fl1);
            }
        }
    }

    /* 4. Scattered bouncing rings (non-Moon zones; Moon Zone drew them at 3b-moon or when draw_count==0) */
    if (world && world->scatter_active > 0u && (!s_pending_super_pal || world->draw_count == 0u)) {
        idx = draw_scatter_rings(idx, world, cam_x, cam_y, ring_tlo);
    }

#if SN_DEBUG_BUILD
    /* 4b. Debug PERF HUD placed strictly after Player, Boss, Hazards, and Scattered Rings
     * so turning PERF ON never starves gameplay objects or rings. */
    if (s_perf_on && idx <= (SPR_MAX - 5u)) {
        oam = g_shadow_oam + ((u16)idx << 2);
        pal_p = g_shadow_pal + idx;
        PUT_SPR_HI(oam, pal_p, idx, 58u,  4u,  (sn_u8)(hud_base + s_perf_d2), 3u, hud_fl1);
        PUT_SPR_HI(oam, pal_p, idx, 66u,  4u,  (sn_u8)(hud_base + s_perf_d1), 3u, hud_fl1);
        PUT_SPR_HI(oam, pal_p, idx, 74u,  4u,  (sn_u8)(hud_base + s_perf_d0), 3u, hud_fl1);
        PUT_SPR_HI(oam, pal_p, idx, 82u,  4u,  (sn_u8)(hud_base + 10u),       3u, hud_fl1);
        PUT_SPR_HI(oam, pal_p, idx, 90u,  4u,  (sn_u8)(hud_base + s_perf_vb), 3u, hud_fl1);
        if (idx <= (SPR_MAX - 8u)) {
            PUT_SPR_HI(oam, pal_p, idx, 34u,  14u, (sn_u8)(hud_base + s_ps_p1),   3u, hud_fl1);
            PUT_SPR_HI(oam, pal_p, idx, 42u,  14u, (sn_u8)(hud_base + s_ps_p0),   3u, hud_fl1);
            PUT_SPR_HI(oam, pal_p, idx, 54u,  14u, (sn_u8)(hud_base + s_ps_e1),   3u, hud_fl1);
            PUT_SPR_HI(oam, pal_p, idx, 62u,  14u, (sn_u8)(hud_base + s_ps_e0),   3u, hud_fl1);
            PUT_SPR_HI(oam, pal_p, idx, 74u,  14u, (sn_u8)(hud_base + s_ps_s1),   3u, hud_fl1);
            PUT_SPR_HI(oam, pal_p, idx, 82u,  14u, (sn_u8)(hud_base + s_ps_s0),   3u, hud_fl1);
            PUT_SPR_HI(oam, pal_p, idx, 94u,  14u, (sn_u8)(hud_base + s_ps_k1),   3u, hud_fl1);
            PUT_SPR_HI(oam, pal_p, idx, 102u, 14u, (sn_u8)(hud_base + s_ps_k0),   3u, hud_fl1);
        }
    }
#endif

    /* 5. Visible uncollected stage Gold Rings (drawn last, ASM X binary search + Y cull + OAM emit) */
    if (act && act->ring_count > 0u && idx <= (SPR_MAX - 4u)) {
        const sn_u16 *ring_x = act->ring_x;
        sn_u16 rcnt = act->ring_count;
        min_rx = cam_x - 7;
        max_rx = cam_x + 167;
        if (max_rx >= (sn_s16)ring_x[0] && min_rx <= (sn_s16)ring_x[rcnt - 1u]) {
            first = ngpc_bsearch_u16(ring_x, rcnt, min_rx);
            lo = ngpc_bsearch_u16(ring_x, rcnt, (sn_s16)(max_rx + 1));
            vis_count = (lo > first) ? (sn_u16)(lo - first) : 0u;

            if (vis_count > 0u) {
                if (vis_count > 4u && (sn_u16)idx + (sn_u16)(vis_count << 2) > SPR_MAX) {
                    cur_off = (sn_u16)(s_oam_rot & 7u);
                    while (cur_off >= vis_count) {
                        cur_off = (sn_u16)(cur_off - vis_count);
                    }
                } else {
                    cur_off = 0u;
                }
                idx = ngpc_emit_ring_span(
                    (sn_u16)idx, ring_x, act->ring_y, p->ring_bits,
                    first, vis_count, cur_off, cam_x, cam_y, (sn_u16)ring_tlo
                );
            }
        }
    }

    /* Hide only newly unused shadow OAM slots (delta clear) */
    used_cnt = idx;
    s_commit_spr_count = (used_cnt >= s_prev_spr_count) ? used_cnt : s_prev_spr_count;
    if (idx < s_prev_spr_count) {
        oam = g_shadow_oam + ((u16)idx << 2);
        while (idx < s_prev_spr_count) {
            oam[1] = 0u;
            oam += 4;
            idx++;
        }
    }
    s_prev_spr_count = used_cnt;
}

void spr_render_commit(void) {
    sn_u8 want_char_pal = s_pending_super_pal ? 0xFEu : s_active_char;
    if (s_pending_super_pal != s_super_pal_loaded || want_char_pal != s_char_pal_loaded) {
        if (s_pending_super_pal) {
            ngpc_copy_words(HW_PAL_SPR, g_supersonic_pal_a, 4u);
            ngpc_copy_words(HW_PAL_SPR + 4u, s_normal_spr_pals + 4u, 4u);
        } else if (s_active_char == (sn_u8)SN_CHAR_KNUCKLES) {
            ngpc_copy_words(HW_PAL_SPR, g_knux_pal_a, 4u);
            ngpc_copy_words(HW_PAL_SPR + 4u, g_knux_pal_b, 4u);
        } else if (s_active_char == (sn_u8)SN_CHAR_TAILS) {
            ngpc_copy_words(HW_PAL_SPR, g_tails_pal_a, 4u);
            ngpc_copy_words(HW_PAL_SPR + 4u, g_tails_pal_b, 4u);
        } else if (s_active_char == (sn_u8)SN_CHAR_AMY) {
            ngpc_copy_words(HW_PAL_SPR, g_amy_pal_a, 4u);
            ngpc_copy_words(HW_PAL_SPR + 4u, g_amy_pal_b, 4u);
        } else {
            ngpc_copy_words(HW_PAL_SPR, s_normal_spr_pals, 8u);
        }
        s_super_pal_loaded = s_pending_super_pal;
        s_char_pal_loaded = want_char_pal;
    }
    if (s_pending_emerald_pal != s_emerald_pal_loaded) {
        s_emerald_pal_loaded = s_pending_emerald_pal;
        if (s_emerald_pal_loaded < SA1_MENU_EMERALD_COUNT) {
            ngpc_copy_words(HW_PAL_SPR + 44u,
                            g_sa1_emerald_spr_pals + ((sn_u16)s_emerald_pal_loaded << 2), 4u);
        } else {
            ngpc_copy_words(HW_PAL_SPR + 44u, s_normal_spr_pals + 44u, 4u);
        }
    }
    upload_sonic_frame_ex(s_pending_sonic_frame, s_pending_super_pal ? (sn_u8)SN_CHAR_SONIC : s_active_char);
    if (g_spr_pending_cnt > 0u) {
        commit_pending_obj_tiles();
    }
    if (s_commit_spr_count > 0u) {
        ngpc_copy_words(HW_SPR_DATA, g_shadow_oam, (sn_u16)((sn_u16)s_commit_spr_count << 1));
        ngpc_copy_words(HW_SPR_PAL, g_shadow_pal, (sn_u16)(((sn_u16)s_commit_spr_count + 1u) >> 1));
    }
}

void spr_render_frame(const SnPlayerState *p, const SnEntityWorld *world, const SnActDesc *act, sn_u8 anim_tick) {
    spr_render_prepare(p, world, act, anim_tick);
    spr_render_commit();
}

#if defined(__GNUC__) || defined(_MSC_VER) || defined(SN_HOST_BUILD) || defined(SN_HOST_TEST)
static void ngpc_zero_bytes(void *dst, sn_u16 byte_count) {
    sn_u8 *p = (sn_u8 *)dst;
    sn_u16 i;
    for (i = 0u; i < byte_count; ++i) p[i] = 0u;
}

static sn_u16 ngpc_bsearch_u16(const sn_u16 *arr, sn_u16 count, sn_s16 key) {
    sn_u16 lo = 0u, hi = count;
    while (lo < hi) {
        sn_u16 mid = (sn_u16)((lo + hi) >> 1);
        if ((sn_s16)arr[mid] < key) lo = (sn_u16)(mid + 1u);
        else hi = mid;
    }
    return lo;
}

static sn_u8 ngpc_emit_hud_oam(const sn_u8 *hv) {
    sn_u8 idx = 0u;
    sn_u8 *oam = g_shadow_oam;
    sn_u8 *pal = g_shadow_pal;
    sn_u8 hb = hv[0];
    sn_u8 fl = (sn_u8)(SPR_FRONT | 1u);
    PUT_SPR_HI(oam, pal, idx, 6u, 4u, (sn_u8)(hb + 11u), 3u, fl);
    if (hv[1] > 0u) {
        PUT_SPR_HI(oam, pal, idx, 16u, 4u, (sn_u8)(hb + hv[1]), 3u, fl);
        PUT_SPR_HI(oam, pal, idx, 24u, 4u, (sn_u8)(hb + hv[2]), 3u, fl);
        PUT_SPR_HI(oam, pal, idx, 32u, 4u, (sn_u8)(hb + hv[3]), 3u, fl);
    } else if (hv[2] > 0u) {
        PUT_SPR_HI(oam, pal, idx, 16u, 4u, (sn_u8)(hb + hv[2]), 3u, fl);
        PUT_SPR_HI(oam, pal, idx, 24u, 4u, (sn_u8)(hb + hv[3]), 3u, fl);
    } else {
        PUT_SPR_HI(oam, pal, idx, 16u, 4u, (sn_u8)(hb + hv[3]), 3u, fl);
    }
    PUT_SPR_HI(oam, pal, idx, 122u, 4u, (sn_u8)(hb + hv[4]), 3u, fl);
    PUT_SPR_HI(oam, pal, idx, 130u, 4u, (sn_u8)(hb + 10u), 3u, fl);
    PUT_SPR_HI(oam, pal, idx, 138u, 4u, (sn_u8)(hb + hv[5]), 3u, fl);
    PUT_SPR_HI(oam, pal, idx, 146u, 4u, (sn_u8)(hb + hv[6]), 3u, fl);
    PUT_SPR_HI(oam, pal, idx, 4u,  100u, (sn_u8)(SN_LIFE_VRAM_BASE & 0xFFu), 0u, fl);
    PUT_SPR_HI(oam, pal, idx, 12u, 100u, (sn_u8)((SN_LIFE_VRAM_BASE + 1u) & 0xFFu), 0u, fl);
    PUT_SPR_HI(oam, pal, idx, 4u,  108u, (sn_u8)((SN_LIFE_VRAM_BASE + 2u) & 0xFFu), 0u, fl);
    PUT_SPR_HI(oam, pal, idx, 12u, 108u, (sn_u8)((SN_LIFE_VRAM_BASE + 3u) & 0xFFu), 0u, fl);
    PUT_SPR_HI(oam, pal, idx, 10u, 108u, (sn_u8)((SN_LIFE_VRAM_BASE + 4u) & 0xFFu), 1u, fl);
    PUT_SPR_HI(oam, pal, idx, 22u, 106u, (sn_u8)(hb + hv[7]), 3u, fl);
    return idx;
}

static void ngpc_spr_classify_objs(const SnDrawObj *objs, SnSprClassCtx *ctx) {
    sn_u8 i;
    for (i = 0u; i < ctx->draw_cnt; ++i) {
        const SnDrawObj *o = &objs[i];
        sn_s16 ox = (sn_s16)(o->x - ctx->cam_x);
        sn_s16 oy = (sn_s16)(o->y - ctx->cam_y);
        sn_u16 sid = o->spr_id;
        sn_u8 ocnt;
        sn_u8 is_crit;
        if (ox < -24 || ox > 184) continue;
        if ((o->hflip & 2u) ? (oy < -40 || oy > 168) : (oy < -24 || oy > 168)) continue;
        if (sid >= ctx->spr_count_lim) continue;
        ocnt = g_nghz1_obj_frame_count[sid];
        if (ocnt == 0u) continue;
        is_crit = (sn_u8)((g_spr_crit_bits[sid >> 3] >> (sid & 7u)) & 1u);
        if (g_spr_seen_stamp[sid] != ctx->gen) {
            g_spr_seen_stamp[sid] = ctx->gen;
            ctx->vis_unique_tiles = (sn_u16)(ctx->vis_unique_tiles + ocnt);
            if (g_spr_obj_vram_base[sid] == 0u) {
                ctx->miss_tiles = (sn_u16)(ctx->miss_tiles + ocnt);
                ctx->miss_cnt++;
                if (is_crit || i < ctx->prio_cnt) {
                    ctx->crit_prio_miss_tiles = (sn_u16)(ctx->crit_prio_miss_tiles + ocnt);
                }
            }
        }
        if (is_crit) {
            g_spr_vis_crit[ctx->vis_crit_cnt++] = i;
            ctx->crit_oam_total = (sn_u16)(ctx->crit_oam_total + ocnt);
        } else if (i < ctx->prio_cnt) {
            g_spr_vis_prio[ctx->vis_prio_cnt++] = i;
        } else {
            sn_s16 dx = (sn_s16)(o->x - ctx->sonic_wx);
            sn_s16 dy = (sn_s16)(o->y - ctx->sonic_wy);
            ctx->dyn_oam_total = (sn_u16)(ctx->dyn_oam_total + ocnt);
            if (dx >= -56 && dx <= 56 && dy >= -48 && dy <= 48) {
                g_spr_vis_near[ctx->near_cnt++] = i;
                ctx->near_oam_total = (sn_u16)(ctx->near_oam_total + ocnt);
            } else {
                g_spr_vis_far[ctx->far_cnt++] = i;
            }
        }
    }
}

static sn_u8 ngpc_draw_obj_fast(sn_u16 idx16, const SnDrawObj *obj, sn_s16 cam_x, sn_s16 cam_y, sn_u16 no_partial) {
    sn_u8 idx = (sn_u8)idx16;
    sn_u16 sid = obj->spr_id;
    sn_s16 ox = (sn_s16)(obj->x - cam_x);
    sn_s16 oy = (sn_s16)(obj->y - cam_y);
    sn_u8 hf = (sn_u8)(obj->hflip & 1u);
    sn_u8 vf = (sn_u8)(obj->hflip & 2u);
    sn_u8 fl1 = (sn_u8)(SPR_FRONT | 1u | (hf ? SPR_HFLIP : 0u) | (vf ? SPR_VFLIP : 0u));
    sn_u8 ocnt;
    sn_u16 vbase;
    sn_u16 ostart;
    if (idx >= SPR_MAX || sid >= NGHZ1_OBJ_SPR_COUNT) return idx;
    ocnt = g_nghz1_obj_frame_count[sid];
    if (ocnt == 0u) return idx;
    if (no_partial && (sn_u16)idx + (sn_u16)ocnt > SPR_MAX &&
        ox >= 12 && ox <= 148 && oy >= 12 && oy <= 108) return idx;
    vbase = g_spr_obj_vram_base[sid];
    if (vbase == 0u) return 0xFFu;
    ostart = g_nghz1_obj_frame_start[sid];
    if (!vf) {
        return ngpc_put_metacells(
            (sn_u16)idx, ox, oy,
            g_nghz1_obj_cell_dx + ostart, g_nghz1_obj_cell_dy + ostart,
            g_nghz1_obj_cell_pal + ostart, (sn_u16)ocnt,
            (sn_u16)((vbase & 0xFFu) | ((sn_u16)fl1 << 8))
        );
    }
    {
        sn_u8 i;
        sn_u8 *oam = g_shadow_oam + ((u16)idx << 2);
        sn_u8 *pal_p = g_shadow_pal + idx;
        sn_u8 vtile = (sn_u8)(vbase & 0xFFu);
        for (i = 0u; i < ocnt && idx < SPR_MAX; ++i) {
            sn_s16 dx = (sn_s16)g_nghz1_obj_cell_dx[ostart + i];
            sn_s16 dy = (sn_s16)g_nghz1_obj_cell_dy[ostart + i];
            sn_s16 px = hf ? (sn_s16)(ox - 8 - dx) : (sn_s16)(ox + dx);
            sn_s16 py = (sn_s16)(oy - 8 - dy);
            if (px > -8 && px < 160 && py > -8 && py < 120) {
                PUT_SPR_HI(oam, pal_p, idx, px, py, vtile, g_nghz1_obj_cell_pal[ostart + i], fl1);
            }
            vtile++;
        }
    }
    return idx;
}

static sn_u8 ngpc_draw_obj_list(sn_u16 idx, const SnDrawObj *objs, const sn_u8 *vis_list,
                                sn_u16 vis_cnt, sn_s16 cam_x, sn_s16 cam_y) {
    sn_u16 i;
    sn_u8 cur = (sn_u8)idx;
    for (i = 0u; i < vis_cnt && cur < SPR_MAX; ++i) {
        sn_u8 r = ngpc_draw_obj_fast((sn_u16)cur, &objs[vis_list[i]], cam_x, cam_y, 0u);
        if (r != 0xFFu) cur = r;
    }
    return cur;
}

static sn_u8 ngpc_draw_obj_list_rot(sn_u16 idx, const SnDrawObj *objs, const sn_u8 *vis_list,
                                    sn_u16 vis_cnt, sn_u16 rot_off, sn_s16 cam_x, sn_s16 cam_y,
                                    sn_u16 dyn_start_idx) {
    sn_u16 i;
    sn_u16 off = rot_off;
    sn_u8 cur = (sn_u8)idx;
    for (i = 0u; i < vis_cnt && cur < SPR_MAX; ++i) {
        sn_u8 r = ngpc_draw_obj_fast((sn_u16)cur, &objs[vis_list[off]], cam_x, cam_y,
                                     (sn_u16)(cur > dyn_start_idx ? 1u : 0u));
        if (r != 0xFFu) cur = r;
        off++;
        if (off >= vis_cnt) off = 0u;
    }
    return cur;
}

static sn_u8 ngpc_emit_ring_span(sn_u16 idx, const sn_u16 *ring_x, const sn_u16 *ring_y,
                                 const sn_u8 *rbits, sn_u16 first, sn_u16 vis_count,
                                 sn_u16 cur_off, sn_s16 cam_x, sn_s16 cam_y, sn_u16 ring_tlo) {
    sn_u16 step;
    sn_u16 off = cur_off;
    sn_u8 cur = (sn_u8)idx;
    for (step = 0u; step < vis_count && cur <= (SPR_MAX - 4u); ++step) {
        sn_u16 ridx = (sn_u16)(first + off);
        sn_s16 rsy = (sn_s16)((sn_s16)ring_y[ridx] - cam_y - 16);
        off++;
        if (off >= vis_count) off = 0u;
        if (rsy <= -16 || rsy >= 120) continue;
        if ((ridx >> 3) < SN_RING_BITS_BYTES && (rbits[ridx >> 3] & (sn_u8)(1u << (ridx & 7u)))) continue;
        cur = ngpc_put_ring16((sn_u16)cur, (sn_s16)((sn_s16)ring_x[ridx] - cam_x - 8), rsy, ring_tlo);
    }
    return cur;
}
#endif
