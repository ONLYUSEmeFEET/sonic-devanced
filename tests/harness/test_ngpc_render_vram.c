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
    (void)ox;
    (void)oy;
    (void)cdx;
    (void)cdy;
    for (i = 0u; i < count && idx < SPR_MAX; ++i) {
        g_shadow_oam[((u16)idx << 2) + 0u] = vtile;
        g_shadow_oam[((u16)idx << 2) + 1u] = fl1;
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
    ui_overlay_draw_pause(0u, 0u, 1u, 0u, SN_ACT_AIZ_1, 12340UL, 0x55u);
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

static int verify_scr2_text_at(sn_u8 x, sn_u8 y, const char *s, sn_u8 pal) {
    sn_u8 col = x;
    while (*s && col < 20u) {
        sn_u16 exp = SCR_ENTRY(char_to_tile(*s), pal, 0u, 0u);
        sn_u16 got = g_mock_scr2_map[((sn_u16)y << 5) | (sn_u16)col];
        if (got != exp) return 0;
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
    ui_overlay_draw_menu(&menu, 0x05u, 1u);

    CHECK(g_scr2_copy_calls == 20,
          "Menu banner: initial Title draw clears 20 SCR2 rows via fast word-copy");
    CHECK(verify_ui_font_tiles_intact(),
          "Menu banner: V/W/X/Y/Z and digit font tiles 442..463 intact on Title");
    CHECK(verify_scr2_text_at(3u, 2u, "SONIC DEVANCED", 1u),
          "Menu banner: row 2 displays SONIC DEVANCED with palette 1");
    CHECK(verify_scr2_text_at(4u, 12u, "PRESS START", 1u),
          "Menu banner: initial blink_on=1 displays PRESS START");

    /* Snapshot rows 1..3 banner tiles and plant a sentinel at (1, 1) */
    for (r = 0u; r < 3u; ++r) {
        for (c = 0u; c < 20u; ++c) {
            banner_snap[r * 20u + c] = g_mock_scr2_map[(((sn_u16)(r + 1u)) << 5) | c];
        }
    }
    init_vram_gen = spr_render_vram_gen();
    g_mock_scr2_map[(1u << 5) | 1u] = 0xBEEFu;

    /* Run 128 Title frames including 4 PRESS START blink toggles and title Sonic anim */
    g_scr2_copy_calls = 0;
    for (tick = 1u; tick <= 128u; ++tick) {
        sn_u8 blink_on = (sn_u8)((tick & 32u) ? 0u : 1u);
        sn_u8 frame = (sn_u8)((tick & 64u) ? (SN_FRAME_RUN0 + ((tick >> 2) & 3u)) : SN_FRAME_IDLE);
        if ((tick & 31u) == 0u) {
            ui_overlay_draw_menu(&menu, 0x05u, blink_on);
            CHECK(g_scr2_copy_calls == 0,
                  "Menu banner: Title blink toggle never calls clear_scr2_keep_font()");
            CHECK(g_mock_scr2_map[(1u << 5) | 1u] == 0xBEEFu,
                  "Menu banner: Title blink toggle never clears or rewrites banner rows 1..3");
            CHECK(verify_scr2_text_at(3u, 2u, "SONIC DEVANCED", 1u),
                  "Menu banner: SONIC DEVANCED stays intact across blink toggles");
            if (blink_on) {
                CHECK(verify_scr2_text_at(4u, 12u, "PRESS START", 1u),
                      "Menu banner: PRESS START visible on blink_on=1");
            } else {
                CHECK(g_mock_scr2_map[(12u << 5) | 4u] == SCR_ENTRY(UI_TILE_FILL, 0u, 0u, 0u),
                      "Menu banner: PRESS START erased to box fill on blink_on=0");
            }
        }
        spr_render_title_sonic(80, 50, frame, (sn_u8)tick);
    }

    CHECK(spr_render_vram_gen() == init_vram_gen,
          "Menu banner: title Sonic sprite animation does not bump vram_gen or trigger font reload");
    CHECK(verify_ui_font_tiles_intact(),
          "Menu banner: V/W/X/Y/Z font tiles remain intact after 128 Title frames");

    /* Restore sentinel cell and verify rows 1..3 match initial snapshot identically */
    g_mock_scr2_map[(1u << 5) | 1u] = banner_snap[1];
    for (r = 0u; r < 3u; ++r) {
        for (c = 0u; c < 20u; ++c) {
            CHECK(g_mock_scr2_map[(((sn_u16)(r + 1u)) << 5) | c] == banner_snap[r * 20u + c],
                  "Menu banner: rows 1..3 byte-identical after 128 Title frames");
        }
    }

    /* Screen transition Title -> Main Menu MUST trigger full redraw and clear old banner */
    sn_menu_flow_enter_screen(&menu, SN_MENU_MAIN);
    g_scr2_copy_calls = 0;
    ui_overlay_draw_menu(&menu, 0x05u, 1u);
    CHECK(g_scr2_copy_calls == 20,
          "Menu banner: Title -> Main Menu transition runs full SCR2 clear");
    CHECK(verify_scr2_text_at(5u, 2u, "MAIN MENU", 1u),
          "Menu banner: Main Menu header drawn after transition");

    /* Cursor movement on Main Menu MUST NOT clear SCR2 or rewrite banner rows 1..3 */
    g_mock_scr2_map[(1u << 5) | 1u] = 0xCAFEu;
    g_scr2_copy_calls = 0;
    menu.main_cursor = 1u;
    ui_overlay_draw_menu(&menu, 0x05u, 1u);
    CHECK(g_scr2_copy_calls == 0,
          "Menu banner: Main Menu cursor move never clears SCR2");
    CHECK(g_mock_scr2_map[(1u << 5) | 1u] == 0xCAFEu,
          "Menu banner: Main Menu cursor move leaves top banner untouched");
    CHECK(verify_ui_font_tiles_intact(),
          "Menu banner: V/W/X/Y/Z font tiles stay intact across Main Menu updates");

    /* Transition back to Title restores SONIC DEVANCED cleanly */
    sn_menu_flow_enter_screen(&menu, SN_MENU_TITLE);
    g_scr2_copy_calls = 0;
    ui_overlay_draw_menu(&menu, 0x05u, 1u);
    CHECK(g_scr2_copy_calls == 20,
          "Menu banner: Main Menu -> Title transition runs full SCR2 clear");
    CHECK(verify_scr2_text_at(3u, 2u, "SONIC DEVANCED", 1u),
          "Menu banner: SONIC DEVANCED restored cleanly on return to Title");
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
        for (sid = 0u; sid < NGHZ1_OBJ_SPR_COUNT && s_cached_obj_cnt < 64u; ++sid) {
            if (g_nghz1_obj_frame_count[sid] == 1u && sid != OBJ_SPR_XTRA_CHARGE) {
                tmp_obj.spr_id = sid;
                prealloc_vis_list(&tmp_obj, &tmp_idx, 1u);
                s_pending_obj_cnt = 0u;
            }
        }
        /* Fill remaining cache slots up to 64 with small sprites if needed */
        for (sid = 0u; sid < NGHZ1_OBJ_SPR_COUNT && s_cached_obj_cnt < 64u; ++sid) {
            if (g_spr_obj_vram_base[sid] == 0u && g_nghz1_obj_frame_count[sid] > 0u &&
                g_nghz1_obj_frame_count[sid] <= 2u && sid != OBJ_SPR_XTRA_CHARGE &&
                (sn_u16)s_obj_vram_used + (sn_u16)g_nghz1_obj_frame_count[sid] <= SN_OBJ_VRAM_POOL_CAP) {
                tmp_obj.spr_id = sid;
                prealloc_vis_list(&tmp_obj, &tmp_idx, 1u);
                s_pending_obj_cnt = 0u;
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

int main(void) {
    test_bug1_boot_menu_vram_font_integrity();
    test_bug2_ring_collection_disappearance();
    test_bug3_menu_banner_no_flicker();
    test_u16_spr_id_and_supersonic();
    test_moon_priority_blink_and_vram_eviction();
    if (g_fail > 0) {
        fprintf(stderr, "test_ngpc_render_vram: %d failure(s)\n", g_fail);
        return 1;
    }
    printf("test_ngpc_render_vram: PASS\n");
    return 0;
}
