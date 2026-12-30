/*
 * tcg_sidebar.c - Lifted EU Garden Sidebar (ring counter, click-on-name
 * rename trigger, Chao type display, and 7 animated stat bars).
 *
 * Verified against build/oracle/sa1eu_tcg.gba (Ghidra EU sa1eu-tcg).
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 * Zero C string literals in src/v2/.
 */
#include "tcg_sidebar.h"
#include "tcg_gfx_core.h"
#include "tcg_main.h"
#include "tcg_menu.h"

/* EU spinning ring tilemap frames @ 0x020186FA (6 frames x 2x2 u16) */
static const u16 k_eu_ring_anim_tiles[24] = {
    0x0000u, 0x0001u, 0x0002u, 0x0003u,
    0x0004u, 0x0005u, 0x0006u, 0x0007u,
    0x0008u, 0x0009u, 0x000Au, 0x000Bu,
    0x000Cu, 0x000Du, 0x000Eu, 0x000Fu,
    0x0010u, 0x0011u, 0x0012u, 0x0013u,
    0x0014u, 0x0015u, 0x0016u, 0x0017u
};

/* EU ring smooth-counter thresholds and steps @ 0x02018E0C */
static const u16 k_eu_ring_steps[5][2] = {
    {     1u,     1u },
    {    20u,    10u },
    {   200u,   100u },
    {  2000u,  1000u },
    { 20000u, 10000u }
};

/* EU stat bar tilemaps @ 0x02018660 (11 fill levels x 7 u16) */
static const u16 k_eu_stat_bar_tiles[11][7] = {
    { 0x0000u, 0x0001u, 0x0401u, 0x0002u, 0x0003u, 0x0402u, 0x0004u },
    { 0x0005u, 0x0001u, 0x0401u, 0x0002u, 0x0003u, 0x0402u, 0x0004u },
    { 0x0005u, 0x0006u, 0x0401u, 0x0002u, 0x0003u, 0x0402u, 0x0004u },
    { 0x0005u, 0x0007u, 0x0008u, 0x0002u, 0x0003u, 0x0402u, 0x0004u },
    { 0x0005u, 0x0007u, 0x0407u, 0x0002u, 0x0003u, 0x0402u, 0x0004u },
    { 0x0005u, 0x0007u, 0x0407u, 0x0009u, 0x0003u, 0x0402u, 0x0004u },
    { 0x0005u, 0x0007u, 0x0407u, 0x000Au, 0x000Bu, 0x0402u, 0x0004u },
    { 0x0005u, 0x0007u, 0x0407u, 0x000Au, 0x000Cu, 0x0402u, 0x0004u },
    { 0x0005u, 0x0007u, 0x0407u, 0x000Au, 0x000Du, 0x000Eu, 0x0004u },
    { 0x0005u, 0x0007u, 0x0407u, 0x000Au, 0x000Du, 0x040Au, 0x0004u },
    { 0x0005u, 0x0007u, 0x0407u, 0x000Au, 0x000Du, 0x040Au, 0x000Fu }
};

/* EU Chao type/class names @ 0x02018A2E (8 JP + 8 EN, 7 bytes each) */
static const u8 k_eu_chao_type_names[16][7] = {
    /* JP (0..7) */
    { 0x5Fu, 0x5Fu, 0x5Fu, 0x00u, 0xB2u, 0xC8u, 0xE1u },
    { 0x5Fu, 0x5Fu, 0x00u, 0xCDu, 0x0Du, 0xDDu, 0xEAu },
    { 0x5Fu, 0x5Fu, 0x5Fu, 0x00u, 0xA9u, 0xE7u, 0xADu },
    { 0x5Fu, 0x5Fu, 0x5Fu, 0x00u, 0xD1u, 0xB2u, 0xA5u },
    { 0x5Fu, 0x5Fu, 0x5Fu, 0x00u, 0xCEu, 0xB6u, 0xE9u },
    { 0x5Fu, 0x5Fu, 0x5Fu, 0x00u, 0xC0u, 0xAAu, 0xE8u },
    { 0x5Fu, 0x5Fu, 0x5Fu, 0x00u, 0xAAu, 0xA9u, 0xB8u },
    { 0x5Fu, 0x5Fu, 0x1Fu, 0x1Fu, 0x1Fu, 0x5Fu, 0x5Fu },
    /* EN (8..15) */
    { 0x5Fu, 0x00u, 0x23u, 0x28u, 0x29u, 0x2Cu, 0x24u },
    { 0x00u, 0x2Eu, 0x2Fu, 0x32u, 0x2Du, 0x21u, 0x2Cu },
    { 0x5Fu, 0x5Fu, 0x00u, 0x33u, 0x37u, 0x29u, 0x2Du },
    { 0x5Fu, 0x5Fu, 0x5Fu, 0x00u, 0x26u, 0x2Cu, 0x39u },
    { 0x5Fu, 0x5Fu, 0x5Fu, 0x00u, 0x32u, 0x35u, 0x2Eu },
    { 0x5Fu, 0x00u, 0x30u, 0x2Fu, 0x37u, 0x25u, 0x32u },
    { 0x5Fu, 0x00u, 0x23u, 0x28u, 0x21u, 0x2Fu, 0x33u },
    { 0x5Fu, 0x5Fu, 0x1Fu, 0x1Fu, 0x1Fu, 0x5Fu, 0x5Fu }
};

static void sb_set_main_cb(TcgMainState *m, TcgMainCallbackFn fn) {
    m->main_cb = fn;
}

static void sidebar_update_rings(
    TcgCoreState *core,
    TcgTask *task,
    TcgSidebarState *sb,
    const TcgSidebarGfxCtx *gfx,
    u16 *bg3
) {
    u32 disp_rings;
    s32 ring_diff;
    u8 i;

    disp_rings = tcg_rd_u32_le(&task->work[3]);
    ring_diff = (s32)core->rings - (s32)disp_rings;
    if (ring_diff != 0) {
        u8 digits[8];
        const u16 *ring_src;
        u32 rings_be;

        rings_be = tcg_bswap32(core->rings);
        tcg_wr_u32_le(core->save_sector + TCG_SAV_OFF_RINGS_BE, rings_be);

        if (ring_diff < 0) {
            s32 adiff = -ring_diff;
            for (i = 0u; i < 5u; ++i) {
                if ((s32)k_eu_ring_steps[i][0] <= adiff) {
                    adiff -= (s32)k_eu_ring_steps[i][1];
                    disp_rings -= (u32)k_eu_ring_steps[i][1];
                }
            }
        } else {
            for (i = 0u; i < 5u; ++i) {
                if ((s32)k_eu_ring_steps[i][0] <= ring_diff) {
                    ring_diff -= (s32)k_eu_ring_steps[i][1];
                    disp_rings += (u32)k_eu_ring_steps[i][1];
                }
            }
        }
        tcg_wr_u32_le(&task->work[3], disp_rings);

        tcg_v2_format_decimal_with_base((s32)disp_rings, digits, 5u, 1u);
        for (i = 0u; i < 5u; ++i) {
            if (digits[i] == 0u) {
                sb->ring_tiles[i] = 0x00E1u;
            } else {
                sb->ring_tiles[i] = (u16)(0x2141u + (u16)digits[i]);
            }
        }
        if (sb->ring_tiles[0] == 0x00E1u) {
            sb->ring_tiles[0] = 0x0101u;
        }
        ring_src = (gfx != 0 && gfx->ring_buf_ptr != 0) ? gfx->ring_buf_ptr : sb->ring_tiles;
        tcg_v2_tilemap_queue_push(
            core,
            ring_src,
            (bg3 != 0) ? (bg3 + 0x263u) : 0,
            5u,
            1u,
            0u
        );
    }
}

static u8 sidebar_div_step(u8 val, u8 add, u8 step) {
    u16 v = (u16)((u16)val + (u16)add);
    u8 seg = 0u;
    while (v >= (u16)step) {
        v = (u16)(v - (u16)step);
        seg = (u8)(seg + 1u);
    }
    return seg;
}

/*
 * @va 0x02002990
 * @status AB_PASS
 * EU SidebarUpdateStatBar: updates bar tilemap and level-up digit blink for
 * stat_idx 0..1 (Mood/Belly) or 2..6 (Swim/Fly/Run/Power/Stamina).
 * Returns 1 if bar segments increased (caller plays SE 0x16), else 0.
 */
u8 tcg_v2_sidebar_update_stat_bar(
    TcgCoreState *core,
    TcgSidebarState *sb,
    u8 stat_idx,
    const TcgSidebarGfxCtx *gfx
) {
    TcgSidebarStat *st;
    const u16 *bar_tbl;
    u16 *bg3;
    u8 seg;
    u8 increased;

    stat_idx = (u8)(stat_idx & 0xFFu);
    increased = 0u;
    if (stat_idx >= 7u) {
        return 0u;
    }

    st = &sb->stats[stat_idx];
    bar_tbl = (gfx != 0 && gfx->stat_bar_tiles != 0)
                  ? gfx->stat_bar_tiles
                  : &k_eu_stat_bar_tiles[0][0];
    bg3 = (gfx != 0) ? gfx->bg3_vram_base : 0;

    if (stat_idx < 2u) {
        seg = sidebar_div_step(st->displayed_val, 10u, 20u);
        if (seg != st->drawn_segments) {
            tcg_v2_tilemap_queue_push(
                core,
                bar_tbl + (u32)seg * 7u,
                (bg3 != 0) ? (bg3 + 0xA1u + (u32)stat_idx * 0x40u) : 0,
                7u,
                1u,
                0x211Au
            );
            increased = (st->drawn_segments < seg) ? 1u : 0u;
            st->drawn_segments = seg;
        }
    } else {
        if (st->dirty != 0u) {
            st->dirty = 0u;
            seg = sidebar_div_step(st->displayed_val, 9u, 10u);
            if (seg != st->drawn_segments) {
                tcg_v2_tilemap_queue_push(
                    core,
                    bar_tbl + (u32)seg * 7u,
                    (bg3 != 0) ? (bg3 + 0xA1u + (u32)stat_idx * 0x40u) : 0,
                    7u,
                    1u,
                    0x111Au
                );
                increased = (st->drawn_segments < seg) ? 1u : 0u;
                st->drawn_segments = seg;
            }
        }
        if (st->blink_timer != 0u) {
            st->blink_timer = (u8)(st->blink_timer - 1u);
            if ((st->blink_timer & 8u) == 0u) {
                const u16 *lvl_src = (gfx != 0 && gfx->stat_level_ptrs[stat_idx] != 0)
                                         ? gfx->stat_level_ptrs[stat_idx]
                                         : &st->level;
                tcg_v2_tilemap_queue_push(
                    core,
                    lvl_src,
                    (bg3 != 0) ? (bg3 + 0x87u + (u32)stat_idx * 0x40u) : 0,
                    1u,
                    1u,
                    0x007Cu
                );
            } else {
                tcg_v2_tilemap_queue_push(
                    core,
                    0,
                    (bg3 != 0) ? (bg3 + 0x87u + (u32)stat_idx * 0x40u) : 0,
                    1u,
                    1u,
                    0x00E1u
                );
            }
        }
    }

    return increased;
}

/*
 * @va 0x02002554
 * @status AB_PASS
 * EU GardenSidebarTask: animates spinning ring icon, smoothly updates ring
 * digits, detects click-on-name rename entry, displays Chao name/type, and
 * smoothly ticks all 7 Chao stat bars and level-ups.
 */
void tcg_v2_garden_sidebar_task(
    TcgCoreState *core,
    TcgTask *task,
    TcgSidebarState *sb,
    const TcgSidebarGfxCtx *gfx
) {
    u16 *bg3;
    s8 present;
    u8 i;

    bg3 = (gfx != 0) ? gfx->bg3_vram_base : 0;

    /* 1. Spinning ring icon (6 frames, 6 ticks per frame) */
    task->param_a = (u8)(task->param_a - 1u);
    if (task->param_a == 0u) {
        const u16 *ring_anim = (gfx != 0 && gfx->ring_anim_tiles != 0)
                                   ? gfx->ring_anim_tiles
                                   : k_eu_ring_anim_tiles;
        task->param_a = 6u;
        task->work0 = (u8)(task->work0 + 1u);
        if (task->work0 > 5u) {
            task->work0 = 0u;
        }
        tcg_v2_tilemap_queue_push(
            core,
            ring_anim + (u32)task->work0 * 4u,
            (bg3 != 0) ? (bg3 + 0x241u) : 0,
            2u,
            2u,
            0x712Au
        );
    }

    /* 2. Smooth ring counter animation toward core->rings */
    sidebar_update_rings(core, task, sb, gfx, bg3);

    /* 3. Chao presence transition vs steady-state updates */
    present = core->garden.chao_present;
    if ((s8)task->flags != present) {
        task->flags = (u8)present;
        if (present == (s8)-1) {
            tcg_v2_tilemap_queue_push(
                core,
                0,
                (bg3 != 0) ? (bg3 + 0x21u) : 0,
                7u,
                2u,
                0x00E1u
            );
            for (i = 0u; i < 7u; ++i) {
                sb->stats[i].displayed_val = 0u;
                sb->stats[i].level = 0u;
                sb->stats[i].dirty = 1u;
                sb->stats[i].blink_timer = 1u;
                sb->stats[i].drawn_segments = 0xFFu;
                (void)tcg_v2_sidebar_update_stat_bar(core, sb, i, gfx);
            }
        } else {
            u32 ctype;
            s32 div_q;
            s32 div_r;
            u8 lang_off;
            const u8 *tname;
            const u16 *name_src;
            const u16 *type_src;

            for (i = 0u; i < 7u; ++i) {
                sb->name_tiles[i] =
                    (u16)(TCG_TEXT_BASE_TILE + (u16)core->save_sector[TCG_SAV_OFF_CHAO_NAME + i]);
            }
            name_src = (gfx != 0 && gfx->name_buf_ptr != 0) ? gfx->name_buf_ptr : sb->name_tiles;
            tcg_v2_tilemap_queue_push(
                core,
                name_src,
                (bg3 != 0) ? (bg3 + 0x21u) : 0,
                7u,
                1u,
                0u
            );

            /* EU Chao type index @ save_sector[0x71] */
            ctype = (u32)core->save_sector[0x71u];
            if (ctype > 0x12ul) {
                ctype = 0x13ul;
            }
            if (ctype != 0ul) {
                ctype += 2ul;
            }
            div_q = tcg_v2_sdiv((s32)ctype, 3);
            div_r = (s32)ctype - div_q * 3;
            lang_off = (core->main.language != 0u) ? 8u : 0u;
            tname = k_eu_chao_type_names[(u32)div_q + lang_off];
            for (i = 0u; i < 7u; ++i) {
                u8 ch = tname[i];
                if (ch == 0u) {
                    sb->type_tiles[i] = (u16)(((u16)(div_r & 0xFF) + 0x1E68u) & 0xFFFFu);
                } else {
                    sb->type_tiles[i] = (u16)ch;
                }
            }
            type_src = (gfx != 0 && gfx->type_buf_ptr != 0) ? gfx->type_buf_ptr : sb->type_tiles;
            tcg_v2_tilemap_queue_push(
                core,
                type_src,
                (bg3 != 0) ? (bg3 + 0x41u) : 0,
                7u,
                1u,
                TCG_TEXT_BASE_TILE
            );

            for (i = 0u; i < 7u; ++i) {
                if (i < 2u) {
                    sb->stats[i].displayed_val = core->save_sector[TCG_SAV_OFF_CHAO_MOOD + i];
                } else {
                    sb->stats[i].level = (u16)core->save_sector[TCG_SAV_OFF_CHAO_LEVELS + (i - 2u)];
                    sb->stats[i].displayed_val = core->save_sector[TCG_SAV_OFF_CHAO_EXP + (i - 2u)];
                }
                sb->stats[i].dirty = 1u;
                sb->stats[i].blink_timer = 1u;
                sb->stats[i].drawn_segments = 0xFFu;
                (void)tcg_v2_sidebar_update_stat_bar(core, sb, i, gfx);
            }
        }
        return;
    }

    if (present == (s8)-1) {
        return;
    }

    /* 4. Click-on-name rename hover & trigger (hand_x > 0xBA, hand_y < 8) */
    if ((core->main.state_flags & 0x95u) == 0u && gfx != 0) {
        if (gfx->hand_x > 0xB5) {
            u16 pal_hl = 0u;
            const u16 *name_src;
            if (gfx->hand_x > 0xBA &&
                gfx->hand_y < 8 &&
                (core->main.state_flags & 0x20u) == 0u &&
                core->garden.cursor_lock == 0u) {
                pal_hl = 0xA000u;
            }
            name_src = (gfx->name_buf_ptr != 0) ? gfx->name_buf_ptr : sb->name_tiles;
            tcg_v2_tilemap_queue_push(
                core,
                name_src,
                (bg3 != 0) ? (bg3 + 0x21u) : 0,
                7u,
                1u,
                pal_hl
            );
            if (pal_hl != 0u &&
                (core->input.new_pressed & TCG_BTN_A) != 0u &&
                (core->input.held & 0x00F0u) == 0u &&
                (core->main.state_flags & 0x02u) == 0u) {
                m4aSongNumStart(TCG_SE_12);
                core->main.next_cb = 0;
                core->main.next_cb_va = TCG_VA_RENAME_SCREEN_INIT;
                sb_set_main_cb(&core->main, tcg_v2_start_fade_out_white);
                core->main.main_cb_va = TCG_VA_START_FADE_WHITE;
                core->main.state_flags = (u8)(core->main.state_flags | 0x03u);
            }
        }
    }

    /* 5. Smooth stat bar & level-up updates */
    if ((core->main.state_flags & 0xD3u) == 0u) {
        for (i = 0u; i < 2u; ++i) {
            u8 target = core->save_sector[TCG_SAV_OFF_CHAO_MOOD + i];
            u8 cur = sb->stats[i].displayed_val;
            if (target != cur) {
                sb->stats[i].displayed_val = (u8)((cur < target) ? (cur + 1u) : (cur - 1u));
                if (tcg_v2_sidebar_update_stat_bar(core, sb, i, gfx) != 0u) {
                    m4aSongNumStart(TCG_SE_22);
                }
            }
        }
        for (i = 2u; i < 7u; ++i) {
            if ((core->main.frame_counter & 1ul) != 0ul) {
                u16 target_lvl = (u16)core->save_sector[TCG_SAV_OFF_CHAO_LEVELS + (i - 2u)];
                if (sb->stats[i].level < target_lvl) {
                    sb->stats[i].displayed_val = (u8)(sb->stats[i].displayed_val + 1u);
                    if (sb->stats[i].displayed_val > 99u) {
                        sb->stats[i].displayed_val = 0u;
                        sb->stats[i].level = (u16)(sb->stats[i].level + 1u);
                        sb->stats[i].blink_timer = 0x78u;
                        m4aSongNumStart(TCG_SE_35);
                    }
                    sb->stats[i].dirty = 1u;
                } else {
                    u8 target_exp = core->save_sector[TCG_SAV_OFF_CHAO_EXP + (i - 2u)];
                    u8 cur_exp = sb->stats[i].displayed_val;
                    if (target_exp != cur_exp) {
                        sb->stats[i].displayed_val =
                            (u8)((cur_exp < target_exp) ? (cur_exp + 1u) : (cur_exp - 1u));
                        sb->stats[i].dirty = 1u;
                    }
                }
            }
            if ((sb->stats[i].dirty != 0u || sb->stats[i].blink_timer != 0u) &&
                tcg_v2_sidebar_update_stat_bar(core, sb, i, gfx) != 0u) {
                m4aSongNumStart(TCG_SE_22);
            }
        }
    }
}
