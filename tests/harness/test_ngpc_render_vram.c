/*
 * test_ngpc_render_vram.c - Host verification of NGPC K2GE VRAM font integrity
 * and stage ring draw culling directly against unmodified spr_render.c and ui_overlay.c.
 *
 * Covers live playtest Bug 1 (boot menu font tiles 442..463 clobbered by Sonic
 * life icon 459..463 on Splash -> Menu or Gameplay -> Menu transitions) and
 * Bug 2 (collected rings remaining drawn in spr_render_prepare).
 */
#include <stdio.h>
#include <string.h>
#include "sn_types.h"
#include "sn_act.h"
#include "sn_player.h"
#include "sn_entities.h"
#include "sn_menu_flow.h"
#include "nghz_act1_gfx.h"
#include "nghz_act1_entities.h"

/* Provide mock K2GE hardware registers before including spr_render.c / ui_overlay.c */
#define SONIC_DEVANCED_NGPC_REGS_H

typedef unsigned char  u8;
typedef signed char    s8;
typedef unsigned short u16;
typedef signed short   s16;
typedef unsigned long  u32;
typedef signed long    s32;

#define SCREEN_W        160
#define SCREEN_H        152
#define SCREEN_TW       20
#define SCREEN_TH       19
#define VIEW_WIN_Y      16u
#define VIEW_WIN_H      120u
#define SCR_MAP_W       32
#define SCR_MAP_H       32
#define SPR_MAX         64
#define TILE_MAX        512

#define SCR_ENTRY(tile, pal, hflip, vflip) \
    ((u16)((tile) & 0xFFu) | \
     (((u16)((hflip) & 1u)) << 15) | \
     (((u16)((vflip) & 1u)) << 14) | \
     (((u16)((pal) & 0xFu)) << 9) | \
     (((u16)(((tile) >> 8) & 1u)) << 8))
#define SCR_TILE(tile, pal) SCR_ENTRY((tile), (pal), 0, 0)

#define SPR_HIDE        0x00u
#define SPR_BEHIND      0x08u
#define SPR_MID         0x10u
#define SPR_FRONT       0x18u
#define SPR_HCHAIN      0x04u
#define SPR_VCHAIN      0x02u
#define SPR_VFLIP       0x40u
#define SPR_HFLIP       0x80u

static volatile u8  g_mock_spr_data[256];
static volatile u8  g_mock_spr_pal[64];
static volatile u16 g_mock_scr1_map[1024];
static volatile u16 g_mock_scr2_map[1024];
static volatile u16 g_mock_tile_data[512 * 8];
static volatile u16 g_mock_pal_spr[64];
static volatile u16 g_mock_pal_scr1[64];
static volatile u16 g_mock_pal_scr2[64];
static volatile u16 g_mock_pal_bg[8];
static volatile u8  g_mock_scr2_ofs_x;
static volatile u8  g_mock_scr2_ofs_y;
static volatile u8  g_mock_spr_ofs_x;
static volatile u8  g_mock_spr_ofs_y;
static volatile u8  g_mock_scr_prio;
static volatile u8  g_mock_win_x;
static volatile u8  g_mock_win_y;
static volatile u8  g_mock_win_w;
static volatile u8  g_mock_win_h;
static volatile u8  g_mock_bg_ctl;
static volatile u8  g_mock_lcd_ctl;
static volatile u16 g_mock_pal_win[8];

#define HW_SPR_DATA     g_mock_spr_data
#define HW_SPR_PAL      g_mock_spr_pal
#define HW_SCR1_MAP     g_mock_scr1_map
#define HW_SCR2_MAP     g_mock_scr2_map
#define HW_TILE_DATA    g_mock_tile_data
#define HW_PAL_SPR      g_mock_pal_spr
#define HW_PAL_SCR1     g_mock_pal_scr1
#define HW_PAL_SCR2     g_mock_pal_scr2
#define HW_PAL_BG       g_mock_pal_bg
#define HW_PAL_WIN      g_mock_pal_win
#define HW_SCR2_OFS_X   g_mock_scr2_ofs_x
#define HW_SCR2_OFS_Y   g_mock_scr2_ofs_y
#define HW_SPR_OFS_X    g_mock_spr_ofs_x
#define HW_SPR_OFS_Y    g_mock_spr_ofs_y
#define HW_SCR_PRIO     g_mock_scr_prio
#define HW_WIN_X        g_mock_win_x
#define HW_WIN_Y        g_mock_win_y
#define HW_WIN_W        g_mock_win_w
#define HW_WIN_H        g_mock_win_h
#define HW_BG_CTL       g_mock_bg_ctl
#define HW_LCD_CTL      g_mock_lcd_ctl

/* Ring emit capture log for Bug 2 verification */
typedef struct {
    sn_s16 rsx;
    sn_s16 rsy;
} RingEmitRec;

static RingEmitRec g_ring_emits[64];
static int g_ring_emit_count = 0;

void ngpc_copy_words(volatile void *dst, const void *src, sn_u16 word_count) {
    volatile u16 *d = (volatile u16 *)dst;
    const u16 *s = (const u16 *)src;
    sn_u16 i;
    for (i = 0u; i < word_count; ++i) {
        d[i] = s[i];
    }
}

sn_u8 ngpc_put_metacells(sn_u16 spr_idx, sn_s16 ox, sn_s16 oy,
                         const sn_s8 *cdx, const sn_s8 *cdy, const sn_u8 *cpal,
                         sn_u16 count, sn_u16 vtile_fl1) {
    sn_u16 i;
    sn_u8 idx = (sn_u8)spr_idx;
    (void)ox;
    (void)oy;
    (void)cdx;
    (void)cdy;
    (void)cpal;
    (void)vtile_fl1;
    for (i = 0u; i < count && idx < SPR_MAX; ++i) {
        idx++;
    }
    return idx;
}

sn_u8 ngpc_put_ring16(sn_u16 idx, sn_s16 rsx, sn_s16 rsy, sn_u16 ring_tlo) {
    (void)ring_tlo;
    if (g_ring_emit_count < 64) {
        g_ring_emits[g_ring_emit_count].rsx = rsx;
        g_ring_emits[g_ring_emit_count].rsy = rsy;
        g_ring_emit_count++;
    }
    if (idx + 4u <= SPR_MAX) {
        return (sn_u8)(idx + 4u);
    }
    return (sn_u8)idx;
}

/* Include unmodified production NGPC renderers directly */
#include "spr_render.c"
#include "ui_overlay.c"

static int g_fail = 0;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (line %d)\n", (msg), __LINE__); \
        g_fail++; \
    } \
} while (0)

static sn_u16 encode_ui_row(sn_u8 bits) {
    sn_u16 word = 0u;
    sn_u8 c;
    for (c = 0u; c < 8u; ++c) {
        sn_u16 ci = (bits & (sn_u8)(0x80u >> c)) ? 3u : 1u;
        word |= (sn_u16)(ci << (14u - (sn_u16)c * 2u));
    }
    return word;
}

static int verify_ui_font_tiles_intact(void) {
    sn_u8 g, r;
    for (g = 0u; g < 12u; ++g) {
        for (r = 0u; r < 8u; ++r) {
            sn_u16 got = g_mock_tile_data[(((u32)UI_DIG_FONT_BASE + (u32)g) << 3) + r];
            sn_u16 exp = encode_ui_row(s_dig_glyphs[g][r]);
            if (got != exp) return 0;
        }
    }
    for (g = 0u; g < 10u; ++g) {
        for (r = 0u; r < 8u; ++r) {
            sn_u16 got = g_mock_tile_data[(((u32)UI_EXT_FONT_BASE + (u32)g) << 3) + r];
            sn_u16 exp = encode_ui_row(s_ext_glyphs[g][r]);
            if (got != exp) return 0;
        }
    }
    return 1;
}

static int verify_life_icon_tiles_intact(void) {
    sn_u8 t, r;
    for (t = 0u; t < 5u; ++t) {
        for (r = 0u; r < 8u; ++r) {
            sn_u16 got = g_mock_tile_data[(((u32)SN_LIFE_VRAM_BASE + (u32)t) << 3) + r];
            sn_u16 exp = s_life_icon_tiles[t][r];
            if (got != exp) return 0;
        }
    }
    return 1;
}

static void test_bug1_boot_menu_vram_font_integrity(void) {
    SnMenuFlow menu;

    memset((void *)g_mock_tile_data, 0, sizeof(g_mock_tile_data));
    sn_menu_flow_init(&menu, 0u, 1u);

    /* 1. Boot init (mirrors main.c): spr_render_init -> ui_overlay_init */
    spr_render_init();
    ui_overlay_init();
    CHECK(verify_life_icon_tiles_intact(),
          "Bug 1: spr_render_init uploads Sonic life icon into VRAM 459..463");

    /* 2. Simulate Splash -> spr_render_init() WITHOUT ui_overlay_init() -> Menu draw.
     * Even without ui_overlay_init(), spr_render_vram_gen() MUST detect that
     * spr_render_init() overwrote 459..463 and force load_ext_font() to reload V/W/X/Y/Z! */
    ui_overlay_draw_menu(&menu, 0u, 1u);
    CHECK(verify_ui_font_tiles_intact(),
          "Bug 1: initial menu draw loads clean UI font tiles 442..463 (V/W/X/Y/Z intact)");

    spr_render_init();
    CHECK(verify_life_icon_tiles_intact(),
          "Bug 1: second spr_render_init (splash exit) writes life icon into 459..463");

    ui_overlay_draw_menu(&menu, 0u, 1u);
    CHECK(verify_ui_font_tiles_intact(),
          "Bug 1: menu draw after spr_render_init reloads clean font tiles 442..463 (not clobbered by life icon)");

    /* 3. Entering gameplay restores the 5-tile Sonic life icon at 459..463 */
    ui_overlay_clear();
    spr_render_invalidate_obj_cache();
    CHECK(verify_life_icon_tiles_intact(),
          "Bug 1: gameplay start restores Sonic life icon into VRAM 459..463");

    /* 4. Pausing gameplay restores clean UI font tiles 442..463 */
    ui_overlay_draw_pause(0u, 0u, 1u, 0u, SN_ACT_AIZ_1, 12340UL);
    CHECK(verify_ui_font_tiles_intact(),
          "Bug 1: Pause overlay reloads clean UI font tiles 442..463");

    /* 5. Resuming gameplay restores Sonic life icon at 459..463 */
    ui_overlay_clear();
    spr_render_invalidate_obj_cache();
    CHECK(verify_life_icon_tiles_intact(),
          "Bug 1: Pause resume restores Sonic life icon into VRAM 459..463");

    /* 6. Returning to menu (or Act Clear) after dynamic object allocation reloads 442..463 */
    alloc_obj_sprite_queued(OBJ_SPR_AIZ_PLAT_HORZ);
    ui_overlay_draw_menu(&menu, 0x05u, 1u);
    CHECK(verify_ui_font_tiles_intact(),
          "Bug 1: menu re-entry after dynamic object VRAM alloc restores clean font tiles 442..463");
}

static void test_bug2_ring_collection_disappearance(void) {
    /* Test both AIZ1 early rings and AIZ2 late-act ring (> 255) */
    static const sn_u8 k_acts[2] = { SN_ACT_AIZ_1, SN_ACT_AIZ_2 };
    int k;

    for (k = 0; k < 2; ++k) {
        const SnActDesc *act = sn_act_get(k_acts[k]);
        SnTerrainCtx tctx;
        SnPlayerState p;
        SnEntityWorld w;
        sn_u16 target_idx = (k == 0) ? 0u : (sn_u16)(act->ring_count - 1u);
        sn_s16 rx = (sn_s16)act->ring_x[target_idx];
        sn_s16 ry = (sn_s16)act->ring_y[target_idx];
        sn_s16 cam_x = (sn_s16)(rx - 80);
        sn_s16 cam_y = (sn_s16)(ry - 60);
        sn_s16 exp_rsx = (sn_s16)(rx - cam_x - 8);
        sn_s16 exp_rsy = (sn_s16)(ry - cam_y - 16);
        int before_count;
        int after_count;
        int found_before = 0;
        int found_after = 0;
        int i;

        memset(&tctx, 0, sizeof(tctx));
        memset(&p, 0, sizeof(p));
        memset(&w, 0, sizeof(w));
        tctx.map = act->coll_map;
        sn_div12_caches_clear(&tctx);
        sn_player_init(&p, &tctx, rx, (sn_s16)(ry - 8));
        sn_entities_init(&w, act);
        spr_render_init();

        /* Pin viewport camera directly around target ring */
        sn_camera_set_active_view(cam_x, cam_y);
        p.cam_x = cam_x;
        p.cam_y = cam_y;

        /* Render BEFORE collection: target ring MUST be emitted */
        g_ring_emit_count = 0;
        spr_render_prepare(&p, &w, act, 0u);
        before_count = g_ring_emit_count;
        for (i = 0; i < before_count; ++i) {
            if (g_ring_emits[i].rsx == exp_rsx && g_ring_emits[i].rsy == exp_rsy) {
                found_before = 1;
            }
        }
        CHECK(found_before, "Bug 2: uncollected stage ring is emitted by spr_render_prepare");

        /* Collect the ring at (rx, ry - 8) */
        p.qWorldX = SN_Q(rx);
        p.qWorldY = SN_Q(ry - 8);
        sn_player_collect_rings(&p, act->ring_x, act->ring_y, act->ring_count);
        CHECK((p.ring_bits[target_idx >> 3] & (sn_u8)(1u << (target_idx & 7u))) != 0u,
              "Bug 2: collecting ring sets its bit in p.ring_bits");
        CHECK(p.ring_count >= 1u, "Bug 2: collecting ring increments p.ring_count");

        /* Render AFTER collection: collected ring MUST NOT be emitted on subsequent frames */
        g_ring_emit_count = 0;
        spr_render_prepare(&p, &w, act, 4u);
        after_count = g_ring_emit_count;
        for (i = 0; i < after_count; ++i) {
            if (g_ring_emits[i].rsx == exp_rsx && g_ring_emits[i].rsy == exp_rsy) {
                found_after = 1;
            }
        }
        CHECK(!found_after && after_count < before_count,
              "Bug 2: collected ring is skipped by spr_render_prepare and disappears on subsequent frames");
    }
}

int main(void) {
    test_bug1_boot_menu_vram_font_integrity();
    test_bug2_ring_collection_disappearance();
    if (g_fail > 0) {
        fprintf(stderr, "test_ngpc_render_vram: %d failure(s)\n", g_fail);
        return 1;
    }
    printf("test_ngpc_render_vram: PASS\n");
    return 0;
}
