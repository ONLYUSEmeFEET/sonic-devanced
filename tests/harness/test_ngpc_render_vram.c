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
static int g_scr2_copy_calls = 0;

void ngpc_copy_words(volatile void *dst, const void *src, sn_u16 word_count) {
    volatile u16 *d = (volatile u16 *)dst;
    const u16 *s = (const u16 *)src;
    sn_u16 i;
    if (d >= g_mock_scr2_map && d < (g_mock_scr2_map + 1024)) {
        g_scr2_copy_calls++;
    }
    for (i = 0u; i < word_count; ++i) {
        d[i] = s[i];
    }
}

extern sn_u8 g_shadow_oam[256];
extern sn_u8 g_shadow_pal[64];

sn_u8 ngpc_put_metacells(sn_u16 spr_idx, sn_s16 ox, sn_s16 oy,
                         const sn_s8 *cdx, const sn_s8 *cdy, const sn_u8 *cpal,
                         sn_u16 count, sn_u16 vtile_fl1) {
    sn_u16 i;
    sn_u8 idx = (sn_u8)spr_idx;
    sn_u8 vtile = (sn_u8)(vtile_fl1 & 0xFFu);
    sn_u8 fl1 = (sn_u8)(vtile_fl1 >> 8);
    for (i = 0u; i < count && idx < SPR_MAX; ++i) {
        sn_s16 sx = (fl1 & SPR_HFLIP) ? (sn_s16)(ox - 8 - (cdx ? (sn_s16)cdx[i] : 0)) : (sn_s16)(ox + (cdx ? (sn_s16)cdx[i] : 0));
        sn_s16 sy = (sn_s16)(oy + (cdy ? (sn_s16)cdy[i] : 0));
        g_shadow_oam[((u16)idx << 2) + 0u] = vtile;
        g_shadow_oam[((u16)idx << 2) + 1u] = fl1;
        g_shadow_oam[((u16)idx << 2) + 2u] = (sn_u8)(sx & 0xFF);
        g_shadow_oam[((u16)idx << 2) + 3u] = (sn_u8)(sy & 0xFF);
        g_shadow_pal[idx] = cpal ? cpal[i] : 0u;
        vtile++;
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
#include "title_screen_gfx.c"
#include "spr_render.c"
#include "ui_overlay.c"

static int g_fail = 0;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (line %d)\n", (msg), __LINE__); \
        g_fail++; \
    } \
} while (0)

static sn_u16 encode_ui_row(const sn_u8 glyph[8], sn_u8 r) {
    sn_u8 bits = glyph[r];
    sn_u8 prev_r = (r > 0u) ? glyph[r - 1u] : 0u;
    sn_u8 next_r = (r < 7u) ? glyph[r + 1u] : 0u;
    sn_u8 band = (sn_u8)(prev_r | bits | next_r);
    sn_u8 out_bits = (sn_u8)(band | (sn_u8)(band << 1) | (sn_u8)(band >> 1));
    sn_u16 word = 0u;
    sn_u8 c;
    for (c = 0u; c < 8u; ++c) {
        sn_u16 ci = 0u;
        if (bits & 0x80u) ci = 3u;
        else if (out_bits & 0x80u) ci = 1u;
        word = (sn_u16)((word << 2) | ci);
        bits = (sn_u8)(bits << 1);
        out_bits = (sn_u8)(out_bits << 1);
    }
    return word;
}

static int verify_ui_font_tiles_intact(void) {
    sn_u8 g, r;
    for (g = 0u; g < 12u; ++g) {
        for (r = 0u; r < 8u; ++r) {
            sn_u16 got = g_mock_tile_data[(((u32)UI_DIG_FONT_BASE + (u32)g) << 3) + r];
            sn_u16 exp = encode_ui_row(s_dig_glyphs[g], r);
            if (got != exp) return 0;
        }
    }
    for (g = 0u; g < 10u; ++g) {
        for (r = 0u; r < 8u; ++r) {
            sn_u16 got = g_mock_tile_data[(((u32)UI_EXT_FONT_BASE + (u32)g) << 3) + r];
            sn_u16 exp = encode_ui_row(s_ext_glyphs[g], r);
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
            sn_u16 exp = g_sonic_life_icon_tiles[(u32)t * 8u + r];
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
    ui_overlay_draw_menu(&menu, 0u, 0u, (const SnTimeAttackSave *)0, 1u);
    CHECK(verify_ui_font_tiles_intact(),
          "Bug 1: initial menu draw loads clean UI font tiles 442..463 (V/W/X/Y/Z intact)");

    spr_render_init();
    CHECK(verify_life_icon_tiles_intact(),
          "Bug 1: second spr_render_init (splash exit) writes life icon into 459..463");

    ui_overlay_draw_menu(&menu, 0u, 0u, (const SnTimeAttackSave *)0, 1u);
    CHECK(verify_ui_font_tiles_intact(),
          "Bug 1: menu draw after spr_render_init reloads clean font tiles 442..463 (not clobbered by life icon)");

    /* 3. Entering gameplay restores the 5-tile Sonic life icon at 459..463 */
    ui_overlay_clear();
    spr_render_invalidate_obj_cache();
    CHECK(verify_life_icon_tiles_intact(),
          "Bug 1: gameplay start restores Sonic life icon into VRAM 459..463");

    /* 4. Pausing gameplay restores clean UI font tiles 442..463 */
    ui_overlay_draw_pause(0u, 0u, SN_ACT_AIZ_1, 12340UL, 0x55u, 0u);
    CHECK(verify_ui_font_tiles_intact(),
          "Bug 1: Pause overlay reloads clean UI font tiles 442..463");

    /* 5. Resuming gameplay restores Sonic life icon at 459..463 */
    ui_overlay_clear();
    spr_render_invalidate_obj_cache();
    CHECK(verify_life_icon_tiles_intact(),
          "Bug 1: Pause resume restores Sonic life icon into VRAM 459..463");

    /* 6. Returning to menu (or Act Clear) after dynamic object allocation reloads 442..463 */
    {
        SnDrawObj tmp_obj;
        sn_u8 tmp_idx = 0u;
        tmp_obj.x = 0;
        tmp_obj.y = 0;
        tmp_obj.spr_id = OBJ_SPR_AIZ_PLAT_HORZ;
        tmp_obj.hflip = 0u;
        prealloc_vis_list(&tmp_obj, &tmp_idx, 1u);
    }
    ui_overlay_draw_menu(&menu, 0x05u, 0u, (const SnTimeAttackSave *)0, 1u);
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

static int verify_scr2_text_at(sn_u8 x, sn_u8 y, const char *s, sn_u8 pal) {
    sn_u8 col = x;
    while (*s && col < 20u) {
        sn_u16 got = g_mock_scr2_map[((sn_u16)y << 5) | (sn_u16)col];
        if (*s == ' ') {
            if ((got & 0x1FFu) != 0u) return 0;
        } else {
            sn_u16 exp = SCR_ENTRY(char_to_tile(*s), pal, 0u, 0u);
            if (got != exp) return 0;
        }
        col++;
        s++;
    }
    return 1;
}

static void test_bug3_menu_banner_no_flicker(void) {
    SnMenuFlow menu;
    sn_u16 banner_snap[3 * 20];
    sn_u16 init_vram_gen;
    sn_u8 r, c;
    sn_u16 tick;

    memset((void *)g_mock_tile_data, 0, sizeof(g_mock_tile_data));
    memset((void *)g_mock_scr2_map, 0, sizeof(g_mock_scr2_map));
    sn_menu_flow_init(&menu, 0u, 1u);

    /* Mirror enter_menu(SN_MENU_TITLE) sequence */
    spr_render_init();
    ui_overlay_init();
    ui_overlay_clear();
    g_scr2_copy_calls = 0;
    ui_overlay_draw_menu(&menu, 0x05u, 0u, (const SnTimeAttackSave *)0, 1u);

    CHECK(g_scr2_copy_calls == 23,
          "Menu banner: initial Title draw clears 20 SCR2 rows + 3 prompt rows via fast word-copy");
    CHECK(verify_ui_font_tiles_intact(),
          "Menu banner: V/W/X/Y/Z and digit font tiles 442..463 intact on Title");
    CHECK(verify_scr2_text_at(4u, 16u, "PRESS START", 1u),
          "Menu banner: initial blink_on=1 displays PRESS START over SA1 Title");

    /* Run 128 Title frames including 4 PRESS START blink toggles */
    init_vram_gen = spr_render_vram_gen();
    for (tick = 1u; tick <= 128u; ++tick) {
        sn_u8 blink_on = (sn_u8)((tick & 32u) ? 0u : 1u);
        sn_u8 frame = (sn_u8)((tick & 64u) ? (SN_FRAME_RUN0 + ((tick >> 2) & 3u)) : SN_FRAME_IDLE);
        if ((tick & 31u) == 0u) {
            g_scr2_copy_calls = 0;
            ui_overlay_draw_menu(&menu, 0x05u, 0u, (const SnTimeAttackSave *)0, blink_on);
            CHECK(g_scr2_copy_calls == 3,
                  "Menu banner: Title blink toggle only clears 3 prompt rows (never full 20-row clear)");
            if (blink_on) {
                CHECK(verify_scr2_text_at(4u, 16u, "PRESS START", 1u),
                      "Menu banner: PRESS START visible on blink_on=1");
            } else {
                CHECK(g_mock_scr2_map[(16u << 5) | 4u] == g_title_gfx_s2_map[16u * 20u + 4u],
                      "Menu banner: PRESS START restores dual-plane title art on blink_on=0");
            }
        }
        spr_render_title_sonic(80, 50, frame, (sn_u8)tick);
    }

    CHECK(spr_render_vram_gen() == init_vram_gen,
          "Menu banner: title Sonic sprite animation does not bump vram_gen or trigger font reload");
    CHECK(verify_ui_font_tiles_intact(),
          "Menu banner: V/W/X/Y/Z font tiles remain intact after 128 Title frames");

    /* Screen transition Title -> Main Menu MUST trigger full redraw and draw SONIC ADVANCE header */
    sn_menu_flow_enter_screen(&menu, SN_MENU_MAIN);
    g_scr2_copy_calls = 0;
    ui_overlay_draw_menu(&menu, 0x05u, 0u, (const SnTimeAttackSave *)0, 1u);
    CHECK(g_scr2_copy_calls == 20,
          "Menu banner: Title -> Main Menu transition runs full SCR2 clear");
    CHECK(verify_scr2_text_at(3u, 2u, "SONIC DEVANCED", 1u),
          "Menu banner: SA1 Main Menu header drawn after transition");

    /* Snapshot rows 1..3 and verify cursor movement on Main Menu never clears SCR2 or rewrites header */
    for (r = 0u; r < 3u; ++r) {
        for (c = 0u; c < 20u; ++c) {
            banner_snap[r * 20u + c] = g_mock_scr2_map[(((sn_u16)(r + 1u)) << 5) | c];
        }
    }
    g_mock_scr2_map[(1u << 5) | 1u] = 0xCAFEu;
    g_scr2_copy_calls = 0;
    menu.main_cursor = 1u;
    ui_overlay_draw_menu(&menu, 0x05u, 0u, (const SnTimeAttackSave *)0, 1u);
    CHECK(g_scr2_copy_calls == 0,
          "Menu banner: Main Menu cursor move never clears SCR2");
    CHECK(g_mock_scr2_map[(1u << 5) | 1u] == 0xCAFEu,
          "Menu banner: Main Menu cursor move leaves top banner untouched");
    CHECK(verify_ui_font_tiles_intact(),
          "Menu banner: V/W/X/Y/Z font tiles stay intact across Main Menu updates");
    g_mock_scr2_map[(1u << 5) | 1u] = banner_snap[1];
    for (r = 0u; r < 3u; ++r) {
        for (c = 0u; c < 20u; ++c) {
            CHECK(g_mock_scr2_map[(((sn_u16)(r + 1u)) << 5) | c] == banner_snap[r * 20u + c],
                  "Menu banner: rows 1..3 byte-identical after Main Menu cursor moves");
        }
    }

    /* Transition back to Title restores PRESS START cleanly */
    sn_menu_flow_enter_screen(&menu, SN_MENU_TITLE);
    g_scr2_copy_calls = 0;
    ui_overlay_draw_menu(&menu, 0x05u, 0u, (const SnTimeAttackSave *)0, 1u);
    CHECK(g_scr2_copy_calls == 23,
          "Menu banner: Main Menu -> Title transition runs full SCR2 clear");
    CHECK(verify_scr2_text_at(4u, 16u, "PRESS START", 1u),
          "Menu banner: PRESS START restored cleanly on return to Title");
}

static void test_u16_spr_id_and_supersonic(void) {
    const SnActDesc *act = sn_act_get(SN_ACT_NGHZ_1);
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    sn_u16 base_invinc;
    sn_u16 base_xtra;
    sn_u8  i;

    memset((void *)g_mock_tile_data, 0, sizeof(g_mock_tile_data));
    memset((void *)g_mock_pal_spr, 0, sizeof(g_mock_pal_spr));
    memset(&tctx, 0, sizeof(tctx));
    memset(&p, 0, sizeof(p));
    memset(&w, 0, sizeof(w));
    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);
    sn_player_init(&p, &tctx, 160, 160);
    sn_entities_init(&w, act);
    spr_render_init();

    CHECK(NGHZ1_OBJ_SPR_COUNT > 255u,
          "u16 spr_id: NGHZ1_OBJ_SPR_COUNT widened past 255");
    CHECK(OBJ_SPR_ITEM_MAG_SHIELD == 255u && OBJ_SPR_ITEM_INVINC == 256u && OBJ_SPR_XTRA_TORSO_0 > 256u,
          "u16 spr_id: Zone 7 and deferred monitor sprite IDs live at >= 255");

    /* Verify normal shield (PAL 7 green) and magnetic shield (PAL 5 blue) use distinct palettes */
    CHECK(g_nghz1_obj_cell_pal[g_nghz1_obj_frame_start[OBJ_SPR_SHIELD]] == 7u &&
          g_nghz1_obj_cell_pal[g_nghz1_obj_frame_start[OBJ_SPR_MAG_SHIELD]] == 5u,
          "Shields: Normal Shield uses green PAL 7 distinct from blue Magnetic Shield PAL 5");

    /* Queue and commit sprites with spr_id >= 255 through spr_render_prepare / spr_render_commit */
    sn_camera_set_active_view(80, 100);
    p.cam_x = 80;
    p.cam_y = 100;
    sn_entities_begin_frame(&w);
    sn_entities_add_draw(&w, 120, 140, OBJ_SPR_ITEM_INVINC, 0u);
    sn_entities_add_draw(&w, 180, 140, OBJ_SPR_XTRA_TORSO_0, 0u);
    spr_render_prepare(&p, &w, act, 0u);
    spr_render_commit();

    base_invinc = g_spr_obj_vram_base[OBJ_SPR_ITEM_INVINC];
    base_xtra = g_spr_obj_vram_base[OBJ_SPR_XTRA_TORSO_0];
    CHECK(base_invinc >= NGHZ1_OBJ_VRAM_BASE && base_xtra > base_invinc,
          "u16 spr_id: spr_id >= 255 allocates distinct VRAM bases cleanly");
    CHECK(g_mock_tile_data[((u32)base_xtra << 3) + 0u] ==
          g_nghz1_obj_tiles[((u32)g_nghz1_obj_frame_start[OBJ_SPR_XTRA_TORSO_0] << 3) + 0u],
          "u16 spr_id: commit_pending_obj_tiles uploads exact tile words for spr_id >= 255");

    /* Verify reset_obj_vram_cache clears high spr_id >= 255 entries cleanly */
    spr_render_invalidate_obj_cache();
    CHECK(g_spr_obj_vram_base[OBJ_SPR_ITEM_INVINC] == 0u && g_spr_obj_vram_base[OBJ_SPR_XTRA_TORSO_0] == 0u,
          "u16 spr_id: cache reset clears cached_obj_ids >= 255");

    /* Verify Super Sonic frame + golden PAL 0 switching and restore */
    p.anim_frame = SN_FRAME_SUPER_FLY0;
    spr_render_prepare(&p, &w, act, 1u);
    spr_render_commit();
    for (i = 0u; i < 4u; ++i) {
        CHECK(g_mock_pal_spr[i] == g_supersonic_pal_a[i],
              "Super Sonic: golden PAL 0 uploaded on Super Sonic frame");
    }
    CHECK(s_loaded_sonic_frame == SN_FRAME_SUPER_FLY0,
          "Super Sonic: Super Sonic frame uploaded to Sonic VRAM slot");

    p.anim_frame = SN_FRAME_IDLE;
    spr_render_set_super(0u);
    spr_render_prepare(&p, &w, act, 2u);
    spr_render_commit();
    for (i = 0u; i < 4u; ++i) {
        CHECK(g_mock_pal_spr[i] == g_nghz1_spr_pals[i],
              "Super Sonic: normal Sonic PAL 0 restored when leaving Super Sonic mode");
    }
}

static void test_moon_priority_blink_and_vram_eviction(void) {
    const SnActDesc *act = sn_act_get(SN_ACT_Z7_2);
    SnTerrainCtx tctx;
    SnPlayerState p;
    SnEntityWorld w;
    int f;
    int invis_streak = 0;
    int max_invis_streak = 0;
    int saw_sonic_during_held_invuln = 0;
    int saw_laser = 0;
    int saw_rock = 0;
    int saw_cap = 0;
    int saw_head = 0;
    sn_u8 s;

    memset(&tctx, 0, sizeof(tctx));
    memset(&p, 0, sizeof(p));
    memset(&w, 0, sizeof(w));
    tctx.map = act->coll_map;
    sn_div12_caches_clear(&tctx);
    sn_player_init(&p, &tctx, 120, 180);
    sn_entities_init(&w, act);
    spr_render_init();
    spr_render_set_super(1u);
    p.anim_frame = SN_FRAME_SUPER_FLY0;
    p.ring_count = 25u;
    sn_camera_set_active_view(80, 120);
    p.cam_x = 80;
    p.cam_y = 120;

    /* 1. Held invuln_timer=30 (Moon Zone knockback spin) must blink on anim_tick,
     * never freezing Super Sonic invisible for 24+ consecutive frames. */
    p.invuln_timer = 30u;
    for (f = 0; f < 24; ++f) {
        int found_sonic = 0;
        sn_entities_begin_frame(&w);
        spr_render_prepare(&p, &w, act, (sn_u8)f);
        for (s = 0u; s < s_prev_spr_count; ++s) {
            sn_u8 tlo = g_shadow_oam[((u16)s << 2) + 0u];
            if (tlo >= (sn_u8)(NGHZ1_SONIC_VRAM_BASE & 0xFFu) &&
                tlo < (sn_u8)((NGHZ1_SONIC_VRAM_BASE + 31u) & 0xFFu)) {
                found_sonic = 1;
                break;
            }
        }
        if (found_sonic) {
            saw_sonic_during_held_invuln = 1;
            invis_streak = 0;
        } else {
            invis_streak++;
            if (invis_streak > max_invis_streak) max_invis_streak = invis_streak;
        }
    }
    CHECK(saw_sonic_during_held_invuln && max_invis_streak <= 2,
          "Moon blink: held invuln_timer=30 blinks smoothly (max invisible streak <= 2 frames)");

    /* 2. Critical hazards (laser, rock, capsule) + Boss Head always draw ahead of
     * decorative secondary sprites and scattered rings under OAM pressure. */
    p.invuln_timer = 0u;
    sn_entities_begin_frame(&w);
    sn_entities_add_draw(&w, 160, 170, OBJ_SPR_XTRA_HEAD_0, 0u);
    sn_entities_add_draw(&w, 170, 180, OBJ_SPR_XTRA_TORSO_0, 0u);
    sn_entities_add_draw(&w, 150, 180, OBJ_SPR_XTRA_ARM_0, 0u);
    sn_entities_mark_prio_end(&w);
    /* Decorative non-priority parts + critical hazards */
    sn_entities_add_draw(&w, 170, 196, OBJ_SPR_XTRA_LEG, 0u);
    sn_entities_add_draw(&w, 166, 196, OBJ_SPR_XTRA_LEG, 0u);
    sn_entities_add_draw(&w, 120, 180, OBJ_SPR_SUPER_DASH_0, 0u);
    sn_entities_add_draw(&w, 136, 180, OBJ_SPR_XTRA_LASER, 0u);
    sn_entities_add_draw(&w, 144, 170, OBJ_SPR_XTRA_ROCK_LG, 0u);
    sn_entities_add_draw(&w, 132, 164, OBJ_SPR_XTRA_CAPSULE, 0u);
    spr_render_prepare(&p, &w, act, 0u);
    spr_render_commit();

    for (s = 0u; s < s_prev_spr_count; ++s) {
        sn_u16 tile = (sn_u16)(256u + g_shadow_oam[((u16)s << 2) + 0u]);
        if (g_spr_obj_vram_base[OBJ_SPR_XTRA_LASER] && tile == g_spr_obj_vram_base[OBJ_SPR_XTRA_LASER]) saw_laser = 1;
        if (g_spr_obj_vram_base[OBJ_SPR_XTRA_ROCK_LG] && tile == g_spr_obj_vram_base[OBJ_SPR_XTRA_ROCK_LG]) saw_rock = 1;
        if (g_spr_obj_vram_base[OBJ_SPR_XTRA_CAPSULE] && tile == g_spr_obj_vram_base[OBJ_SPR_XTRA_CAPSULE]) saw_cap = 1;
        if (g_spr_obj_vram_base[OBJ_SPR_XTRA_HEAD_0] && tile == g_spr_obj_vram_base[OBJ_SPR_XTRA_HEAD_0]) saw_head = 1;
    }
    CHECK(saw_laser && saw_rock && saw_cap && saw_head,
          "OAM priority: Moon Zone laser, rock, capsule, and boss head all remain visible under load");

    /* 3. VRAM cache evicts stale sprites when s_cached_obj_cnt reaches 64 even if tiles <= 107. */
    spr_render_invalidate_obj_cache();
    {
        sn_u16 sid;
        SnDrawObj tmp_obj;
        sn_u8 tmp_idx = 0u;
        tmp_obj.x = 0;
        tmp_obj.y = 0;
        tmp_obj.hflip = 0u;
        for (sid = 0u; sid < NGHZ1_OBJ_SPR_COUNT && g_spr_cached_cnt < 64u; ++sid) {
            if (g_nghz1_obj_frame_count[sid] == 1u && sid != OBJ_SPR_XTRA_CHARGE) {
                tmp_obj.spr_id = sid;
                prealloc_vis_list(&tmp_obj, &tmp_idx, 1u);
                g_spr_pending_cnt = 0u;
            }
        }
        /* Fill remaining cache slots up to 64 with small sprites if needed */
        for (sid = 0u; sid < NGHZ1_OBJ_SPR_COUNT && g_spr_cached_cnt < 64u; ++sid) {
            if (g_spr_obj_vram_base[sid] == 0u && g_nghz1_obj_frame_count[sid] > 0u &&
                g_nghz1_obj_frame_count[sid] <= 2u && sid != OBJ_SPR_XTRA_CHARGE &&
                (sn_u16)g_spr_vram_used + (sn_u16)g_nghz1_obj_frame_count[sid] <= SN_OBJ_VRAM_POOL_CAP) {
                tmp_obj.spr_id = sid;
                prealloc_vis_list(&tmp_obj, &tmp_idx, 1u);
                g_spr_pending_cnt = 0u;
            }
        }
        sn_entities_begin_frame(&w);
        sn_entities_add_draw(&w, 140, 170, OBJ_SPR_XTRA_CHARGE, 0u);
        spr_render_prepare(&p, &w, act, 2u);
        spr_render_commit();
        CHECK(g_spr_obj_vram_base[OBJ_SPR_XTRA_CHARGE] >= NGHZ1_OBJ_VRAM_BASE,
              "VRAM eviction: stale cache evicts cleanly at 64-entry or 107-tile cap so new sprite allocates");
    }
}

static void test_7color_chaos_emeralds_menus_and_stage(void) {
    static const sn_u8 k_em_acts[7] = {
        SN_ACT_NGHZ_1, SN_ACT_SBZ_2, SN_ACT_CPZ_1, SN_ACT_IMZ_1,
        SN_ACT_IMZ_2, SN_ACT_AIZ_2, SN_ACT_Z6_2
    };
    SnMenuFlow menu;
    SnPlayerState p;
    SnEntityWorld w;
    sn_u8 i;
    int all_7_menu_pals_ok = 1;
    int all_7_empty_ok = 1;
    int all_7_stage_pals_ok = 1;
    int shield_pal7_untouched = 1;

    /* 1. Menus: Course Select + Pause Menu + Act Clear reuse 1 tile across 7 SCR2 palettes,
     * while Main Menu omits the bottom EMRLD row for cleaner vertical spacing */
    spr_render_init();
    ui_overlay_init();
    sn_menu_flow_init(&menu, 0u, 1u);
    sn_menu_flow_enter_screen(&menu, SN_MENU_MAIN);
    ui_overlay_draw_menu(&menu, 0x7Fu, 0xFFFFu, NULL, 1u);
    {
        int main_has_emerald = 0;
        for (i = 0u; i < 7u; ++i) {
            u16 e = g_mock_scr2_map[(16u << 5) | (9u + i)];
            u16 tid = (u16)((e & 0xFFu) | ((e & 0x100u)));
            if (tid == UI_EMERALD_TILE) {
                main_has_emerald = 1;
            }
        }
        CHECK(!main_has_emerald, "Main Menu: bottom EMRLD row removed");
    }

    sn_menu_flow_enter_screen(&menu, SN_MENU_COURSE_SELECT);
    ui_overlay_draw_menu(&menu, 0x7Fu, 0xFFFFu, NULL, 1u);

    /* Verify HW_PAL_SCR2[12..43] loaded with empty socket (PAL 3) + 7 distinct emerald hues (PAL 4..10) */
    for (i = 0u; i < 32u; ++i) {
        if (g_mock_pal_scr2[12u + i] != g_sa1_menu_emerald_pals[i]) {
            all_7_menu_pals_ok = 0;
        }
    }
    /* Verify all 7 slots on Course Select row 16 cols 9..15 use tile 441 with palettes 4..10 */
    for (i = 0u; i < 7u; ++i) {
        u16 e = g_mock_scr2_map[(16u << 5) | (9u + i)];
        u16 tid = (u16)((e & 0xFFu) | ((e & 0x100u)));
        u8  pal = (u8)((e >> 9) & 0xFu);
        if (tid != UI_EMERALD_TILE || pal != (u8)(UI_PAL_EMERALD_BASE + i)) {
            all_7_menu_pals_ok = 0;
        }
    }
    CHECK(all_7_menu_pals_ok,
          "Menus: single mini emerald tile (441) renders all 7 SA1 colors via SCR2 PAL 4..10");

    /* Uncollected slots use dim socket PAL 3 */
    ui_overlay_draw_menu(&menu, 0x00u, 0x0000u, NULL, 1u);
    for (i = 0u; i < 7u; ++i) {
        u16 e = g_mock_scr2_map[(16u << 5) | (9u + i)];
        u8  pal = (u8)((e >> 9) & 0xFu);
        if (pal != UI_PAL_EMERALD_EMPTY) {
            all_7_empty_ok = 0;
        }
    }
    CHECK(all_7_empty_ok,
          "Menus: uncollected emerald slots use dim empty socket SCR2 PAL 3");

    /* Pause Menu and Act Clear emerald acquisition badge */
    ui_overlay_draw_act_clear(SN_ACT_AIZ_2, (sn_u8)SN_CHAR_SONIC, 50u, 60u, 0u, 1u, 0u, 12340u, 0x20u, 0u, 0u, 0xFFFFu, 0u);
    {
        u16 acq = g_mock_scr2_map[(11u << 5) | 17u];
        u16 tid = (u16)((acq & 0xFFu) | (acq & 0x100u));
        u8  pal = (u8)((acq >> 9) & 0xFu);
        CHECK(tid == UI_EMERALD_TILE && pal == (u8)(UI_PAL_EMERALD_BASE + 5u),
              "Act Clear: Z5A2 emerald acquisition shows Purple mini emerald badge (PAL 9)");
    }

    /* Course Select per-act emerald badge for Z1A1 (Red, PAL 4) */
    sn_menu_flow_enter_screen(&menu, SN_MENU_COURSE_SELECT);
    menu.course_cursor = 0u;
    ui_overlay_draw_menu(&menu, 0x01u, (sn_u16)(1u << SN_ACT_NGHZ_1), NULL, 1u);
    {
        u16 cs = g_mock_scr2_map[(6u << 5) | 13u];
        u16 tid = (u16)((cs & 0xFFu) | (cs & 0x100u));
        u8  pal = (u8)((cs >> 9) & 0xFu);
        CHECK(tid == UI_EMERALD_TILE && pal == (u8)(UI_PAL_EMERALD_BASE + 0u),
              "Course Select: Z1A1 collected badge renders Red mini emerald (PAL 4)");
    }

    /* 2. In-stage OBJ_SPR_CHAOS_EMERALD swaps PAL 11 to act's emerald hue without touching PAL 7 */
    CHECK(g_nghz1_obj_cell_pal[g_nghz1_obj_frame_start[OBJ_SPR_CHAOS_EMERALD]] == 11u,
          "OBJ_SPR_CHAOS_EMERALD uses boss-only PAL 11 (never recolors shared green Normal Shield PAL 7)");

    memset(&p, 0, sizeof(p));
    p.qWorldX = SN_Q(100);
    p.qWorldY = SN_Q(100);
    sn_camera_set_active_view(20, 40);

    for (i = 0u; i < 7u; ++i) {
        const SnActDesc *act = sn_act_get(k_em_acts[i]);
        sn_u8 k;
        /* Seed HW_PAL_SPR from act->spr_pals (as k2ge_stream_set_act does) */
        for (k = 0u; k < 64u; ++k) {
            g_mock_pal_spr[k] = act->spr_pals[k];
        }
        spr_render_invalidate_obj_cache();
        sn_entities_init(&w, act);
        sn_entities_begin_frame(&w);
        sn_entities_add_draw(&w, 100, 100, OBJ_SPR_CHAOS_EMERALD, 0u);
        spr_render_frame(&p, &w, act, 0u);

        for (k = 0u; k < 4u; ++k) {
            if (g_mock_pal_spr[44u + k] != g_sa1_emerald_spr_pals[i * 4u + k]) {
                all_7_stage_pals_ok = 0;
            }
        }
        if (g_mock_pal_spr[28u + 2u] != 0x00A0u) {
            shield_pal7_untouched = 0;
        }

        /* Once emerald leaves screen or is collected, PAL 11 restores Eggman palette cleanly */
        sn_entities_begin_frame(&w);
        spr_render_frame(&p, &w, act, 1u);
        for (k = 0u; k < 4u; ++k) {
            if (g_mock_pal_spr[44u + k] != act->spr_pals[44u + k]) {
                all_7_stage_pals_ok = 0;
            }
        }
    }
    CHECK(all_7_stage_pals_ok,
          "In-stage: all 7 emerald acts load matching SA1 color into PAL 11 and restore Eggman offscreen");
    CHECK(shield_pal7_untouched,
          "In-stage: shared green Normal Shield PAL 7 (0x00A0) stays 100% untouched across all 7 acts");

    /* Verify Sonic frames >= 80 (SN_FRAME_VICTORY_SPIN0..5) keep normal blue Sonic PAL 0 (never Super Sonic gold) */
    {
        const SnActDesc *nghz = sn_act_get(SN_ACT_NGHZ_1);
        sn_u8 k;
        int blue_ok = 1;
        for (k = 0u; k < 64u; ++k) {
            g_mock_pal_spr[k] = nghz->spr_pals[k];
        }
        spr_render_invalidate_obj_cache();
        sn_entities_init(&w, nghz);
        sn_entities_begin_frame(&w);
        p.anim_frame = SN_FRAME_VICTORY_SPIN0;
        spr_render_frame(&p, &w, nghz, 0u);
        for (k = 0u; k < 4u; ++k) {
            if (g_mock_pal_spr[k] != nghz->spr_pals[k]) {
                blue_ok = 0;
            }
        }
        p.anim_frame = SN_FRAME_VICTORY_SPIN5;
        spr_render_frame(&p, &w, nghz, 1u);
        for (k = 0u; k < 4u; ++k) {
            if (g_mock_pal_spr[k] != nghz->spr_pals[k]) {
                blue_ok = 0;
            }
        }
        CHECK(blue_ok,
              "Victory spin frames (80..85) preserve normal blue Sonic PAL 0 and never swap Super Sonic gold");
    }
}

static void test_ending_vram_oam_and_finale_hygiene(void) {
    SnEndingState st;
    SnMenuFlow menu;
    sn_u16 gen_before;
    sn_u16 gen_after_sky;
    sn_u16 gen_after_space;
    sn_u8  i;
    int art_pals_preserved = 1;
    int unused_oam_hidden = 1;

    memset((void *)g_mock_tile_data, 0, sizeof(g_mock_tile_data));
    memset((void *)g_mock_scr2_map, 0, sizeof(g_mock_scr2_map));
    memset((void *)g_mock_pal_scr2, 0, sizeof(g_mock_pal_scr2));
    spr_render_init();
    ui_overlay_init();
    gen_before = spr_render_vram_gen();

    /* 1. Sky ending load bumps vram_gen and emits unified shadow-OAM sprites cleanly */
    spr_render_ending_load_sky((sn_u8)SN_CHAR_SONIC, (sn_u8)SN_CHAR_TAILS);
    gen_after_sky = spr_render_vram_gen();
    CHECK(gen_after_sky != gen_before,
          "Ending VRAM: spr_render_ending_load_sky bumps vram_pool_gen");

    sn_ending_start(&st, (sn_u8)SN_ENDING_NORMAL, (sn_u8)SN_CHAR_SONIC, 0x15u);
    for (i = 0u; i < 200u; ++i) {
        sn_ending_step(&st, 0u);
    }
    spr_render_ending_frame(&st);
    CHECK(s_prev_spr_count > 0u && s_prev_spr_count <= SPR_MAX,
          "Ending OAM: Normal Ending Tornado swoop emits sprites strictly within 64-sprite cap");
    for (i = s_prev_spr_count; i < SPR_MAX; ++i) {
        if (g_mock_spr_data[((u16)i << 2) + 1u] != 0u) {
            unused_oam_hidden = 0;
        }
    }
    CHECK(unused_oam_hidden,
          "Ending OAM: all unused OAM slots cleared to 0 after spr_render_ending_frame");

    /* 2. Space Sparkle load bumps vram_gen and draws Super Sonic + Sparkle B cleanly */
    spr_render_ending_load_space();
    gen_after_space = spr_render_vram_gen();
    CHECK(gen_after_space != gen_after_sky,
          "Ending VRAM: spr_render_ending_load_space bumps vram_pool_gen");

    /* 3. True Ending finale card preserves HW_PAL_SCR2[16..63] (ART_B palettes) while reloading UI font */
    for (i = 16u; i < 64u; ++i) {
        g_mock_pal_scr2[i] = (u16)(0x0A00u | i);
    }
    spr_render_bump_vram_gen();
    ui_overlay_draw_true_ending_finale((sn_u8)SN_CHAR_SONIC, 1u);
    for (i = 16u; i < 64u; ++i) {
        if (g_mock_pal_scr2[i] != (u16)(0x0A00u | i)) {
            art_pals_preserved = 0;
        }
    }
    CHECK(art_pals_preserved,
          "True Ending Finale: ui_overlay_draw_true_ending_finale preserves ART_B SCR2 palettes 4..15");
    CHECK(verify_ui_font_tiles_intact(),
          "True Ending Finale: UI extended font tiles 442..463 reloaded cleanly");
    CHECK(verify_scr2_text_at(2u, 12u, "CONGRATULATIONS", 1u) &&
          verify_scr2_text_at(6u, 13u, "THE END", 0u) &&
          verify_scr2_text_at(4u, 14u, "PRESS OPTION", 2u),
          "True Ending Finale: CONGRATULATIONS / THE END / PRESS OPTION rendered on rows 12..14");

    /* 4. Normal Ending emerald prompt renders COLLECT ALL 7 / CHAOS EMERALDS + 7-color tracker */
    ui_overlay_draw_ending_emeralds((sn_u8)SN_CHAR_SONIC, 0x15u, 1u);
    CHECK(verify_scr2_text_at(3u, 6u, "COLLECT ALL 7", 2u) &&
          verify_scr2_text_at(3u, 7u, "CHAOS EMERALDS", 2u) &&
          verify_scr2_text_at(15u, 9u, "3/7", 1u),
          "Normal Ending Emerald Prompt: header and 3/7 emerald count rendered cleanly");

    /* 5. Restore gameplay VRAM restores Sonic life icon + normal palettes + clean Menu transition */
    spr_render_restore_gameplay_vram();
    CHECK(verify_life_icon_tiles_intact(),
          "Ending Exit: spr_render_restore_gameplay_vram restores Sonic life icon at 459..463");
    sn_menu_flow_init(&menu, 0u, 1u);
    ui_overlay_draw_menu(&menu, 0x15u, 0u, (const SnTimeAttackSave *)0, 1u);
    CHECK(verify_ui_font_tiles_intact(),
          "Ending Exit: returning to Title Screen reloads clean UI font 442..463");
}

static void test_knuckles_render_palettes_and_life_icon(void) {
    const SnActDesc *act = sn_act_get(SN_ACT_AIZ_2);
    SnPlayerState p;
    SnEntityWorld w;
    sn_u16 i;
    int life_ok = 1;
    int pal_ok = 1;

    spr_render_init();
    ui_overlay_init();
    memset(&p, 0, sizeof(p));
    memset(&w, 0, sizeof(w));
    p.active_char = SN_CHAR_ID_KNUCKLES;
    p.qWorldX = SN_Q(100);
    p.qWorldY = SN_Q(80);
    p.anim_frame = SN_KFRAME_GLIDE0;
    sn_camera_set_active_view(20, 20);

    spr_render_set_char((sn_u8)SN_CHAR_KNUCKLES);
    spr_render_invalidate_obj_cache();
    for (i = 0u; i < 40u; ++i) {
        if (g_mock_tile_data[(((u32)SN_LIFE_VRAM_BASE) << 3) + i] != g_knux_life_icon_tiles[i]) {
            life_ok = 0;
            break;
        }
    }
    CHECK(life_ok, "Knuckles: spr_render_invalidate_obj_cache uploads Knuckles 5-tile life icon at 459..463");

    /* Seed AIZ palettes (Sonic PAL 0/1) as k2ge_stream_set_act does, then commit Knuckles frame */
    for (i = 0u; i < 64u; ++i) {
        g_mock_pal_spr[i] = act->spr_pals[i];
    }
    sn_entities_begin_frame(&w);
    sn_entities_add_draw(&w, 120, 80, OBJ_SPR_BOSS5_P1_PUNCH2_2, 0u);
    spr_render_frame(&p, &w, act, 0u);
    for (i = 0u; i < 4u; ++i) {
        if (g_mock_pal_spr[i] != g_knux_pal_a[i] || g_mock_pal_spr[4u + i] != g_knux_pal_b[i]) {
            pal_ok = 0;
        }
    }
    CHECK(pal_ok, "Knuckles: spr_render_commit loads g_knux_pal_a (PAL 0) and g_knux_pal_b (PAL 1)");
    CHECK(g_spr_obj_vram_base[OBJ_SPR_BOSS5_P1_PUNCH2_2] >= NGHZ1_OBJ_VRAM_BASE,
          "Boss 5 P1 rework: dual-layer OBJ_SPR_BOSS5_P1_PUNCH2_2 allocates cleanly into dynamic VRAM pool");

    /* Act Clear banner matches SA1 format: full character name + GOT THROUGH ACT 1/2/FINAL/EXTRA */
    ui_overlay_draw_act_clear(SN_ACT_NGHZ_1, (sn_u8)SN_CHAR_KNUCKLES, 25u, 45u, 0u, 0u, 0u, 5000u, 0u, 0u, 0u, 0xFFFFu, 0u);
    CHECK(verify_scr2_text_at(6u, 2u, "KNUCKLES", 1u) &&
          verify_scr2_text_at(1u, 3u, "GOT THROUGH ACT 1", 1u) &&
          verify_scr2_text_at(2u, 5u, "TIME BONUS", 0u) &&
          verify_scr2_text_at(2u, 7u, "RING BONUS", 0u) &&
          verify_scr2_text_at(2u, 9u, "SCORE", 2u),
          "Knuckles Act 1 Clear displays SA1 headline and bonus labels cleanly");
    ui_overlay_draw_act_clear(SN_ACT_NGHZ_2, (sn_u8)SN_CHAR_TAILS, 25u, 45u, 0u, 0u, 0u, 5000u, 0u, 0u, 0u, 0xFFFFu, 0u);
    CHECK(verify_scr2_text_at(7u, 2u, "TAILS", 1u) &&
          verify_scr2_text_at(1u, 3u, "GOT THROUGH ACT 2", 1u),
          "Tails Act 2 Clear displays GOT THROUGH ACT 2");
    ui_overlay_draw_act_clear(SN_ACT_Z7_1, (sn_u8)SN_CHAR_AMY, 25u, 45u, 0u, 0u, 0u, 5000u, 0u, 0u, 0u, 0xFFFFu, 0u);
    CHECK(verify_scr2_text_at(8u, 2u, "AMY", 1u) &&
          verify_scr2_text_at(1u, 3u, "GOT THROUGH FINAL", 1u),
          "Amy X-Zone Clear displays GOT THROUGH FINAL");
    ui_overlay_draw_act_clear(SN_ACT_Z7_2, (sn_u8)SN_CHAR_SONIC, 25u, 45u, 0u, 0u, 0u, 5000u, 0u, 0u, 0u, 0xFFFFu, 0u);
    CHECK(verify_scr2_text_at(7u, 2u, "SONIC", 1u) &&
          verify_scr2_text_at(1u, 3u, "GOT THROUGH EXTRA", 1u),
          "Sonic Moon Zone Clear displays GOT THROUGH EXTRA");

    /* Switching back to Sonic restores Sonic life icon & palettes */
    spr_render_set_char((sn_u8)SN_CHAR_SONIC);
    spr_render_invalidate_obj_cache();
    CHECK(verify_life_icon_tiles_intact(),
          "Sonic restore: spr_render_set_char(SONIC) restores Sonic 5-tile life icon");
}

static int scr2_has_any_box_fill(void) {
    sn_u16 i;
    for (i = 0u; i < 32u * 20u; ++i) {
        if ((g_mock_scr2_map[i] & 0x1FFu) == (NGHZ1_HUD_VRAM_BASE + 31u)) {
            return 1;
        }
    }
    return 0;
}

static void test_no_ui_boxes_anywhere(void) {
    SnMenuFlow menu;
    sn_u8 scr;
    sn_u16 r;
    int tile511_has_red_zero = 0;
    int tile511_solid_box = 1;

    memset((void *)g_mock_tile_data, 0, sizeof(g_mock_tile_data));
    memset((void *)g_mock_scr2_map, 0, sizeof(g_mock_scr2_map));
    spr_render_init();
    ui_overlay_init();

    for (r = 0u; r < 8u; ++r) {
        u16 w = g_mock_tile_data[((u32)(NGHZ1_HUD_VRAM_BASE + 31u) << 3) + r];
        if (w != 0u) {
            tile511_has_red_zero = 1;
        }
        if (w != 0xFFFFu && w != 0x5555u && w != 0xAAAAu) {
            tile511_solid_box = 0;
        }
    }
    CHECK(tile511_has_red_zero && !tile511_solid_box,
          "No-boxes: VRAM tile 511 holds red-ready '0' glyph (not a solid fill box)");

    /* Mini Chaos Emerald tile corners (top-left, top-right, bottom-left, bottom-right) are transparent (0) */
    CHECK((g_sa1_menu_emerald_tile[0] & 0xC003u) == 0u && (g_sa1_menu_emerald_tile[7] & 0xF00Fu) == 0u,
          "No-boxes: g_sa1_menu_emerald_tile has transparent corners (no solid background box)");

    /* All menu screens */
    sn_menu_flow_init(&menu, 0u, 1u);
    for (scr = 0u; scr <= (sn_u8)SN_MENU_DEBUG_SELECT; ++scr) {
        menu.screen = scr;
        ui_overlay_draw_menu(&menu, 0x55u, 0x0001u, (const SnTimeAttackSave *)0, 1u);
        CHECK(!scr2_has_any_box_fill(), "No-boxes: menu screen has zero solid box fill tiles");
    }

    /* Stage intro, Pause, Act Clear, Game Over, Normal Ending Emeralds, True Ending Finale */
    ui_overlay_draw_stage_intro(SN_ACT_NGHZ_1, 0u);
    CHECK(!scr2_has_any_box_fill(), "No-boxes: Stage Intro has zero solid box fill tiles");

    ui_overlay_draw_pause(0u, 0u, SN_ACT_NGHZ_1, 1000u, 0x15u, 0u);
    CHECK(!scr2_has_any_box_fill(), "No-boxes: Pause menu has zero solid box fill tiles");
    CHECK(verify_scr2_text_at(4u, 8u, "> RESUME", 0u) &&
          verify_scr2_text_at(4u, 10u, "  RESTART ACT", 0u),
          "Pause menu: displays RESUME and RESTART ACT without CTRL/BGM");

    /* Verify every A-Z and 0-9 glyph has complete top (row 0) and bottom (row 7) black outline */
    {
        const char *alpha = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
        int outline_ok = 1;
        while (*alpha) {
            sn_u16 tid = char_to_tile(*alpha++);
            const sn_u16 *td = &g_mock_tile_data[(u32)tid << 3];
            sn_u16 row0 = td[0];
            sn_u16 row7 = td[7];
            /* Must have at least one black outline pixel (01) in row 0 and row 7, and no white (11) in row 0/7 */
            if (row0 == 0u || row7 == 0u) outline_ok = 0;
            if (((row0 & 0xAAAAu) != 0u) || ((row7 & 0xAAAAu) != 0u)) outline_ok = 0;
        }
        CHECK(outline_ok, "Font outline: all A-Z and 0-9 glyphs have solid black outline on top (row 0) and bottom (row 7)");
    }

    ui_overlay_draw_act_clear(SN_ACT_NGHZ_1, (sn_u8)SN_CHAR_SONIC, 50u, 45u, 0u, 1u, 0u, 12340u, 0x01u, 0u, 0u, 0xFFFFu, 0u);
    CHECK(!scr2_has_any_box_fill(), "No-boxes: Act Clear has zero solid box fill tiles");

    ui_overlay_draw_game_over(0u, 5000u);
    CHECK(!scr2_has_any_box_fill(), "No-boxes: Game Over has zero solid box fill tiles");

    ui_overlay_draw_ending_emeralds((sn_u8)SN_CHAR_SONIC, 0x7Fu, 1u);
    CHECK(!scr2_has_any_box_fill(), "No-boxes: Normal Ending Emeralds has zero solid box fill tiles");

    ui_overlay_draw_true_ending_finale((sn_u8)SN_CHAR_SONIC, 1u);
    CHECK(!scr2_has_any_box_fill(), "No-boxes: True Ending Finale has zero solid box fill tiles");
}

static void test_vram_hole_sync_and_sbz_hang_align(void) {
    /* 1. Reproduce prealloc_vis_list -> hole alloc -> coalesce without stale s_cached_base aliasing */
    SnEntityWorld w;
    SnPlayerState p;
    SnActDesc act;
    sn_u16 sid;
    int overlap_found = 0;
    sn_u8 occ[512];
    sn_u16 i, k;
    sn_u16 seed_sids[] = {
        OBJ_SPR_SPRING_UP, OBJ_SPR_SPRING_RIGHT, OBJ_SPR_SPRING_DIAG,
        OBJ_SPR_BOOSTER, OBJ_SPR_CHECKPOINT, OBJ_SPR_ITEMBOX,
        OBJ_SPR_GOAL, OBJ_SPR_SHIELD
    };
    sn_u16 swap_a[] = { OBJ_SPR_SPRING_UP, OBJ_SPR_SHIELD, OBJ_SPR_GOAL, OBJ_SPR_CHECKPOINT };
    sn_u16 swap_b[] = { OBJ_SPR_SPRING_RIGHT, OBJ_SPR_SPRING_DIAG, OBJ_SPR_BOOSTER, OBJ_SPR_ITEMBOX, OBJ_SPR_KIKI };
    sn_u16 step;

    memset(&w, 0, sizeof(w));
    memset(&p, 0, sizeof(p));
    memset(&act, 0, sizeof(act));
    act.act_index = SN_ACT_NGHZ_1;
    p.qWorldX = SN_Q(80);
    p.qWorldY = SN_Q(80);
    p.off_x = 6;
    p.off_y = 14;
    spr_render_init();
    sn_camera_set_active_view(0, 0);
    spr_render_set_char((sn_u8)SN_CHAR_AMY);

    /* Fill pool, create hole, append via prealloc, then hole-alloc & coalesce repeatedly */
    for (step = 0u; step < 80u; ++step) {
        const sn_u16 *lst;
        sn_u16 cnt;
        if (step == 0u) {
            lst = seed_sids; cnt = 8u;
        } else if ((step & 3u) == 1u) {
            lst = swap_a; cnt = 4u;
        } else if ((step & 3u) == 2u) {
            lst = swap_b; cnt = 5u;
        } else if ((step & 3u) == 3u) {
            lst = seed_sids; cnt = 7u;
        } else {
            lst = swap_a; cnt = 3u;
        }
        w.draw_count = (sn_u8)cnt;
        for (i = 0u; i < cnt; ++i) {
            w.draw_objs[i].x = (sn_s16)(60 + i * 10);
            w.draw_objs[i].y = 80;
            w.draw_objs[i].spr_id = lst[i];
            w.draw_objs[i].hflip = 0u;
        }
        spr_render_frame(&p, &w, &act, (sn_u8)step);

        memset(occ, 0xFF, sizeof(occ));
        for (sid = 0u; sid < NGHZ1_OBJ_SPR_COUNT; ++sid) {
            sn_u16 b = g_spr_obj_vram_base[sid];
            if (b != 0u) {
                sn_u8 c = g_nghz1_obj_frame_count[sid];
                for (k = 0u; k < c; ++k) {
                    if (b + k >= 512u || occ[b + k] != 0xFFu) {
                        overlap_found = 1;
                    } else {
                        occ[b + k] = (sn_u8)(sid & 0xFFu);
                    }
                }
            }
        }
    }
    CHECK(!overlap_found, "VRAM pool: no overlapping live sprite tile ranges after prealloc/hole-alloc/coalesce");

    /* 2. Verify visual-only SBZ hang hand alignment across all 4 characters on hook rail, swinging hook, crane claw */
    {
        sn_u8 chars[4] = { (sn_u8)SN_CHAR_SONIC, (sn_u8)SN_CHAR_KNUCKLES, (sn_u8)SN_CHAR_TAILS, (sn_u8)SN_CHAR_AMY };
        sn_s16 hand_tops[4] = { -27, -29, -22, -22 };
        sn_u8 rkinds[3] = { 1u, 2u, 3u };
        sn_s16 bar_dys[3] = { -26, -8, -3 };
        sn_u8 ci, ri;
        int align_ok = 1;

        memset(&w, 0, sizeof(w));
        for (ci = 0u; ci < 4u; ++ci) {
            spr_render_set_char(chars[ci]);
            for (ri = 0u; ri < 3u; ++ri) {
                sn_s16 min_y = 999;
                sn_s16 expect_y = (sn_s16)(60 + bar_dys[ri]);
                sn_u8 si;
                w.ride_kind = rkinds[ri];
                p.qWorldX = SN_Q(80);
                p.qWorldY = SN_Q(60);
                /* Simulate sn_player_step_after_cam overwriting anim_frame when p->hanging == 0u */
                p.anim_frame = 0u;
                p.hanging = 0u;
                p.facing_left = 0u;
                p.in_air = 0u;
                p.rolling = 0u;
                p.hidden = 0u;
                p.invuln_timer = 0u;
                spr_render_frame(&p, &w, &act, 0u);
                if (s_pending_sonic_frame != SN_FRAME_HANG0) {
                    fprintf(stderr, "hang frame mismatch char=%u rk=%u: got frame=%u expect=%u\n",
                            (unsigned)chars[ci], (unsigned)rkinds[ri],
                            (unsigned)s_pending_sonic_frame, (unsigned)SN_FRAME_HANG0);
                    align_ok = 0;
                }
                for (si = 0u; si < SPR_MAX; ++si) {
                    sn_u8 fl = g_shadow_oam[((u16)si << 2) + 1u];
                    sn_u8 tl = g_shadow_oam[((u16)si << 2)];
                    if ((fl & SPR_FRONT) == SPR_FRONT &&
                        tl >= (sn_u8)(NGHZ1_SONIC_VRAM_BASE & 0xFFu) &&
                        tl < (sn_u8)((NGHZ1_SONIC_VRAM_BASE + 32u) & 0xFFu)) {
                        sn_s16 sy = (sn_s16)(sn_s8)g_shadow_oam[((u16)si << 2) + 3u];
                        if (sy < min_y) min_y = sy;
                    }
                }
                if (min_y != expect_y) {
                    fprintf(stderr, "hang align mismatch char=%u rk=%u: got min_y=%d expect=%d (hand_top=%d)\n",
                            (unsigned)chars[ci], (unsigned)rkinds[ri], (int)min_y, (int)expect_y, (int)hand_tops[ci]);
                    align_ok = 0;
                }
            }
        }
        CHECK(align_ok, "SBZ hang align: all 4 characters' HANG0 top aligns with hook rail, swinging hook, and crane claw");
    }
}

int main(void) {
    test_bug1_boot_menu_vram_font_integrity();
    test_bug2_ring_collection_disappearance();
    test_bug3_menu_banner_no_flicker();
    test_u16_spr_id_and_supersonic();
    test_moon_priority_blink_and_vram_eviction();
    test_7color_chaos_emeralds_menus_and_stage();
    test_ending_vram_oam_and_finale_hygiene();
    test_knuckles_render_palettes_and_life_icon();
    test_no_ui_boxes_anywhere();
    test_vram_hole_sync_and_sbz_hang_align();
    if (g_fail > 0) {
        fprintf(stderr, "test_ngpc_render_vram: %d failure(s)\n", g_fail);
        return 1;
    }
    printf("test_ngpc_render_vram: PASS\n");
    return 0;
}
