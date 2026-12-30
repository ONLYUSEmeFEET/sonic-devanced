/*
 * tcg_rename.c - Lifted EU Rename Screen (0x020076E4..0x02007F74).
 *
 * Verified against build/oracle/sa1eu_tcg.gba (Ghidra EU sa1eu-tcg).
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 * Zero C string literals in src/v2/.
 */
#include "tcg_rename.h"
#include "tcg_gfx_core.h"
#include "tcg_host.h"
#include "tcg_main.h"
#include "tcg_task.h"

/* EU 15x16 rename character grid @ 0x02018E3C (full katakana/ASCII/accented Latin) */
const u8 tcg_eu_rename_grid[240] = {
    0xA1u, 0xAAu, 0xB4u, 0xBEu, 0xC9u, 0xCEu, 0xDDu, 0xE3u, 0xE8u, 0xEEu, 0xEDu, 0xA0u, 0xE2u, 0xF3u, 0xF8u, 0xFCu,
    0xA3u, 0xACu, 0xB6u, 0xC0u, 0xCAu, 0xD1u, 0xDEu, 0x5Fu, 0xE9u, 0x5Fu, 0xC3u, 0xA2u, 0x5Fu, 0xF4u, 0xF9u, 0xFDu,
    0xA5u, 0xAEu, 0xB8u, 0xC2u, 0xCBu, 0xD4u, 0xDFu, 0xE5u, 0xEAu, 0xF1u, 0x5Fu, 0xA4u, 0xE4u, 0x5Fu, 0xFAu, 0x5Fu,
    0xA7u, 0xB0u, 0xBAu, 0xC5u, 0xCCu, 0xD7u, 0xE0u, 0x5Fu, 0xEBu, 0x5Fu, 0xF0u, 0xA6u, 0x5Fu, 0xF6u, 0xF7u, 0x5Fu,
    0xA9u, 0xB2u, 0xBCu, 0xC7u, 0xCDu, 0xDAu, 0xE1u, 0xE7u, 0xECu, 0xF2u, 0xEFu, 0xA8u, 0xE6u, 0xFBu, 0xF5u, 0x5Fu,
    0x5Fu, 0x01u, 0x02u, 0x03u, 0x04u, 0x05u, 0x06u, 0x07u, 0x08u, 0x09u, 0x0Au, 0x0Bu, 0x0Cu, 0x0Du, 0x0Eu, 0x0Fu,
    0x10u, 0x11u, 0x12u, 0x13u, 0x14u, 0x15u, 0x16u, 0x17u, 0x18u, 0x19u, 0x1Au, 0x1Bu, 0x1Cu, 0x1Du, 0x1Eu, 0x1Fu,
    0x20u, 0x21u, 0x22u, 0x23u, 0x24u, 0x25u, 0x26u, 0x27u, 0x28u, 0x29u, 0x2Au, 0x2Bu, 0x2Cu, 0x2Du, 0x2Eu, 0x2Fu,
    0x30u, 0x31u, 0x32u, 0x33u, 0x34u, 0x35u, 0x36u, 0x37u, 0x38u, 0x39u, 0x3Au, 0x3Bu, 0x3Cu, 0x3Du, 0x3Eu, 0x3Fu,
    0x40u, 0x41u, 0x42u, 0x43u, 0x44u, 0x45u, 0x46u, 0x47u, 0x48u, 0x49u, 0x4Au, 0x4Bu, 0x4Cu, 0x4Du, 0x4Eu, 0x4Fu,
    0x50u, 0x51u, 0x52u, 0x53u, 0x54u, 0x55u, 0x56u, 0x57u, 0x58u, 0x59u, 0x5Au, 0x5Bu, 0x5Cu, 0x5Du, 0x5Eu, 0x5Fu,
    0x60u, 0x61u, 0x62u, 0x63u, 0x64u, 0x65u, 0x66u, 0x67u, 0x68u, 0x69u, 0x6Au, 0x6Bu, 0x6Cu, 0x6Du, 0x6Eu, 0x6Fu,
    0x70u, 0x71u, 0x72u, 0x73u, 0x74u, 0x75u, 0x76u, 0x77u, 0x78u, 0x79u, 0x7Au, 0x7Bu, 0x7Cu, 0x7Du, 0x7Eu, 0x7Fu,
    0x80u, 0x81u, 0x82u, 0x83u, 0x84u, 0x85u, 0x86u, 0x87u, 0x88u, 0x89u, 0x8Au, 0x8Bu, 0x8Cu, 0x8Du, 0x8Eu, 0x8Fu,
    0x90u, 0x91u, 0x92u, 0x93u, 0x94u, 0x95u, 0x96u, 0x97u, 0x98u, 0x99u, 0x9Au, 0x9Bu, 0x9Cu, 0x9Du, 0x9Eu, 0x9Fu
};

/* EU dakuten/handakuten base-kana table @ 0x020190B8 (21 valid entries + pad) */
const u8 tcg_eu_dakuten_table[24] = {
    0xA5u, 0xAAu, 0xACu, 0xAEu, 0xB0u, 0xB2u, 0xB4u, 0xB6u,
    0xB8u, 0xBAu, 0xBCu, 0xBEu, 0xC0u, 0xC2u, 0xC5u, 0xC7u,
    0xCEu, 0xD1u, 0xD4u, 0xD7u, 0xDAu, 0x00u, 0x00u, 0x00u
};

/* EU Rename screen IO init pairs @ 0x020190A0 (6 pairs) */
static const u16 k_eu_rename_io_pairs[12] = {
    0x0000u, 0x0000u,
    0x000Eu, 0x1B03u,
    0x001Cu, 0x0000u,
    0x001Eu, 0x0004u,
    0x0050u, 0x00FFu,
    0x0054u, 0x0010u
};

/* EU preview Chao body anim tables @ 0x0200EA5C..0x0200EA73 */
static const u8 k_eu_rename_anim_tile[4] = {
    0x00u, 0x09u, 0x00u, 0x12u
};

static const u8 k_eu_rename_costume_tile[4] = {
    0x00u, 0x1Bu, 0x36u, 0x1Bu
};

static const s8 k_eu_rename_head_offs[16] = {
     1, -22,  1, -23,
     1, -22,  1, -23,
    -7, -22, -7, -23,
    -7, -22, -7, -23
};

static void rename_io_write(void *ctx, u16 reg_off, u16 value) {
    TcgCoreState *core = (TcgCoreState *)ctx;
    const TcgPlatformOps *ops = tcg_host_get_ops();

    if (core != 0 && core->render_out != 0) {
        TcgRenderList *rl = core->render_out;
        switch (reg_off) {
            case 0x00u: rl->dispcnt = value; break;
            case 0x0Eu: rl->bg[3].bgcnt = value; break;
            case 0x1Cu: rl->bg[3].hofs = value; break;
            case 0x1Eu: rl->bg[3].vofs = value; break;
            case 0x50u: rl->bldcnt = value; break;
            case 0x54u: rl->bldy = value; break;
            default: break;
        }
    }
    if (ops->io_write16 != 0) {
        ops->io_write16(ops->user_ctx, reg_off, value);
    }
}

/* Portable GBA LZ77 (type 0x10) decompressor matching BIOS SWI 0x11 */
void tcg_v2_lz77_uncomp_wram(const u8 *src, u8 *dst) {
    u32 header;
    u32 out_len;
    u32 out_pos;

    if (src == 0 || dst == 0) {
        return;
    }
    header = tcg_rd_u32_le(src);
    src += 4;
    out_len = header >> 8;
    out_pos = 0ul;

    while (out_pos < out_len) {
        u8 flags = *src++;
        u8 bit;
        for (bit = 0u; bit < 8u && out_pos < out_len; ++bit) {
            if ((flags & 0x80u) == 0u) {
                dst[out_pos++] = *src++;
            } else {
                u8 b1 = *src++;
                u8 b2 = *src++;
                u32 len = (u32)(b1 >> 4) + 3ul;
                u32 disp = ((((u32)(b1 & 0x0Fu)) << 8) | (u32)b2) + 1ul;
                u32 k;
                for (k = 0ul; k < len && out_pos < out_len; ++k) {
                    u32 src_pos = (u32)(out_pos - disp);
                    dst[out_pos] = dst[src_pos];
                    out_pos++;
                }
            }
            flags = (u8)(flags << 1);
        }
    }
}

static void rename_set_main_cb(TcgMainState *m, TcgMainCallbackFn fn) {
    m->main_cb = fn;
}

static void rename_set_task_fn(TcgTask *t, TcgTaskFn fn) {
    t->fn = fn;
}

/* Shared helper mirroring EU 0x02008078 (exit on state_flags & 2, else draw prio 0) */
static void rename_preview_draw_or_exit(
    TcgCoreState *core,
    TcgTask *task,
    u32 *task_fn_vas
) {
    if ((core->main.state_flags & 0x02u) != 0u) {
        rename_set_task_fn(task, tcg_v2_task_destroy);
        if (task_fn_vas != 0) {
            task_fn_vas[task->self_idx] = TCG_VA_TASK_DESTROY;
        }
    }
    tcg_v2_sprite_draw_list_add(core, task->self_idx, 0u);
}

/*
 * @va 0x020076E4
 * @status AB_PASS
 * EU RenameScreenInit: sets up rename screen IO/tilemap/grid/name buffer,
 * spawns cursor and fade-in tasks, and switches main_cb to RenameMainTick.
 */
void tcg_v2_rename_screen_init(
    TcgCoreState *core,
    const TcgRenameInitCtx *ctx
) {
    u16 *tbuf;
    u16 i;
    u8 row;
    u8 col;
    TcgTask *t_cur;
    TcgTask *t_fade;

    tcg_v2_io_reg_apply_pairs(k_eu_rename_io_pairs, 6u, rename_io_write, core);

    tbuf = (ctx != 0) ? ctx->tilemap_buf : 0;
    if (tbuf != 0 && ctx != 0) {
        if (ctx->bg_lz77_src != 0) {
            tcg_v2_lz77_uncomp_wram(ctx->bg_lz77_src, (u8 *)tbuf);
        }
        for (i = 0u; i < 0x2A0u; ++i) {
            tbuf[i] = (u16)(tbuf[i] + 0x820Fu);
        }

        if (ctx->box_frame_tiles != 0) {
            tcg_v2_tilemap_blit_rect(ctx->box_frame_tiles, tbuf + 0x35u, 7u, 6u, 0x920Fu);
        }
        if (ctx->name_bar_tiles != 0) {
            tcg_v2_tilemap_blit_rect(ctx->name_bar_tiles, tbuf + 0xF4u, 10u, 3u, 0x920Fu);
        }
        if (ctx->btn_del_tiles != 0) {
            tcg_v2_tilemap_blit_rect(ctx->btn_del_tiles, tbuf + 0x154u, 3u, 2u, 0xA20Fu);
        }
        if (ctx->btn_sp_tiles != 0) {
            tcg_v2_tilemap_blit_rect(ctx->btn_sp_tiles, tbuf + 0x15Au, 3u, 2u, 0xA20Fu);
        }
        if (ctx->btn_ok_tiles != 0) {
            tcg_v2_tilemap_blit_rect(ctx->btn_ok_tiles, tbuf + 0x194u, 3u, 2u, 0xA20Fu);
        }
        if (core->main.language == 0u) {
            if (ctx->btn_cancel_jp != 0) {
                tcg_v2_tilemap_blit_rect(ctx->btn_cancel_jp, tbuf + 0x197u, 6u, 2u, 0xA20Fu);
            }
            if (ctx->hints_jp != 0) {
                tcg_v2_tilemap_blit_rect(ctx->hints_jp, tbuf + 0x1F4u, 9u, 4u, 0xA20Fu);
            }
        } else {
            if (ctx->btn_cancel_en != 0) {
                tcg_v2_tilemap_blit_rect(ctx->btn_cancel_en, tbuf + 0x197u, 6u, 2u, 0xA20Fu);
            }
            if (ctx->hints_en != 0) {
                tcg_v2_tilemap_blit_rect(ctx->hints_en, tbuf + 0x1F4u, 9u, 4u, 0xA20Fu);
            }
        }

        /* Blit 15x16 rename character grid at tbuf + 0x62 (row 3, col 2) */
        for (row = 0u; row < 15u; ++row) {
            u16 *dst = tbuf + 0x62u + (u16)row * 32u;
            const u8 *src = &tcg_eu_rename_grid[(u16)row * 16u];
            for (col = 0u; col < 16u; ++col) {
                dst[col] = (u16)(0x82AFu + (u16)src[col]);
            }
        }
    }

    /* Copy Chao name into rename_buffer (0 -> 0x5F) and write display tiles */
    for (i = 0u; i < 7u; ++i) {
        u8 ch = core->save_sector[TCG_SAV_OFF_CHAO_NAME + i];
        if (ch == 0u) {
            ch = 0x5Fu;
        }
        core->garden.rename_buffer[i] = ch;
        if (tbuf != 0) {
            tbuf[0x115u + i] = (u16)(0x92AFu + (u16)ch);
        }
    }

    t_cur = tcg_v2_task_create(core, 0, &core->tasks[0], 0u);
    if (t_cur != 0 && ctx != 0 && ctx->task_fn_vas != 0) {
        ctx->task_fn_vas[t_cur->self_idx] = TCG_VA_RENAME_CURSOR_INIT;
    }

    t_fade = tcg_v2_task_create(core, 0, &core->tasks[0], 0u);
    if (t_fade != 0) {
        t_fade->param_a = 0x10u;
        if (ctx != 0 && ctx->task_fn_vas != 0) {
            ctx->task_fn_vas[t_fade->self_idx] = TCG_VA_RENAME_FADEIN_TASK;
        }
    }

    tcg_v2_io_queue_set_single(core, 0u, 0x1840u);
    core->main.state_flags = 0x91u;
    core->main.main_cb = 0;
    core->main.main_cb_va = TCG_VA_RENAME_MAIN_TICK;
}

/* EU internal helper 0x020078C4: RenameMainTick */
void tcg_v2_rename_main_tick(
    TcgCoreState *core,
    u16 *tilemap_buf,
    u16 *bg3_vram_dst,
    TcgOamEntry *oam_shadow,
    TcgOamEntry *oam_hw_dst
) {
    u16 i;

    tcg_v2_io_queue_flush(core, rename_io_write, core);
    tcg_v2_oam_copy_to_hw(oam_shadow, oam_hw_dst, 0, 0);
    if (tilemap_buf != 0 && bg3_vram_dst != 0) {
        for (i = 0u; i < 0x2A0u; ++i) {
            bg3_vram_dst[i] = tilemap_buf[i];
        }
    }
    tcg_v2_tasks_run(core);
    tcg_v2_oam_build_from_draw_lists(core, oam_shadow);

    if ((core->main.state_flags & 0x02u) != 0u) {
        core->main.fade_counter = 0u;
        rename_set_main_cb(&core->main, tcg_v2_rename_fade_out_tick);
        core->main.main_cb_va = TCG_VA_RENAME_FADEOUT_TICK;
    }
}

/* EU internal helper 0x0200790C: RenameFadeOutTick */
void tcg_v2_rename_fade_out_tick(TcgCoreState *core) {
    s16 fc = (s16)(core->main.fade_counter + 1u);
    core->main.fade_counter = (u16)fc;
    rename_io_write(core, 0x54u, (u16)fc);
    if (fc > 0x0F) {
        rename_set_main_cb(&core->main, tcg_v2_garden_resume_from_rename);
        core->main.main_cb_va = TCG_VA_GARDEN_RESUME_RN;
    }
}

/*
 * @va 0x02007934
 * @status AB_PASS
 * EU RenameCursorInitTask: initializes rename cursor position and spawns
 * preview Chao head and body tasks.
 */
void tcg_v2_rename_cursor_init_task(
    TcgCoreState *core,
    TcgTask *task,
    u32 *task_fn_vas
) {
    TcgTask *t_head;
    TcgTask *t_body;
    u8 head_idx;

    task->x_int = 2;
    task->y_int = 1;
    task->y_frac = 7u;
    task->param_a = 0u;
    task->work0 = 6u;

    if (core->garden.rename_buffer[6] == 0x5Fu) {
        s8 i = 5;
        while (i >= 0 && core->garden.rename_buffer[i] == 0x5Fu) {
            task->work0 = (u8)(task->work0 - 1u);
            i--;
        }
    }

    t_head = tcg_v2_task_create(core, 0, task, 0u);
    head_idx = (t_head != 0) ? t_head->self_idx : 0u;
    if (t_head != 0 && task_fn_vas != 0) {
        task_fn_vas[head_idx] = TCG_VA_RENAME_HEAD_TASK;
    }
    task->work[3] = head_idx;

    t_body = tcg_v2_task_create(core, 0, task, 0u);
    if (t_body != 0) {
        t_body->param_b = head_idx;
        task->work[6] = t_body->self_idx;
        if (task_fn_vas != 0) {
            task_fn_vas[t_body->self_idx] = TCG_VA_RENAME_BODY_INIT;
        }
    }

    if (task_fn_vas != 0) {
        task_fn_vas[task->self_idx] = TCG_VA_RENAME_SCREEN_TASK;
    }
}

/*
 * @va 0x02007BE8
 * @status AB_PASS
 * EU RenameHighlightCell: toggles highlight palette bits on currently selected
 * grid cell or action button in tilemap_buf.
 */
void tcg_v2_rename_highlight_cell(
    const TcgTask *task,
    u8 active,
    u16 *tilemap_buf
) {
    u8 col;
    u8 row;
    u8 w;
    u8 h;
    u16 pal;
    u8 r;
    u8 c;
    u16 *dst;

    if (tilemap_buf == 0) {
        return;
    }

    if (task->x_int == 0) {
        col = (u8)((task->x_frac & 0xFFu) + 2u);
        row = (u8)((task->y_frac & 0xFFu) + 3u);
        w = 1u;
        h = 1u;
        pal = (active != 0u) ? 0xA000u : 0x8000u;
    } else {
        col = 0x14u;
        w = 3u;
        h = 2u;
        pal = (active != 0u) ? 0xB000u : 0xA000u;
        if (task->y_int == 0) {
            row = 10u;
            if (task->x_int == 2) {
                col = 0x1Au;
            }
        } else {
            row = 12u;
            if (task->x_int == 2) {
                col = 0x17u;
                w = 6u;
            }
        }
    }

    dst = tilemap_buf + (u16)row * 32u + (u16)col;
    for (r = 0u; r < h; ++r) {
        for (c = 0u; c < w; ++c) {
            dst[c] = (u16)((dst[c] & 0x0FFFu) | pal);
        }
        dst += 32u;
    }
}

/*
 * @va 0x02007D30
 * @status AB_PASS
 * EU RenameApplyDakuten: applies dakuten (0xEF) or handakuten (0xF0) to a
 * katakana base glyph in rename_buffer.
 */
void tcg_v2_rename_apply_dakuten(
    TcgCoreState *core,
    TcgTask *task,
    u8 mark,
    u8 back_off,
    u8 advance
) {
    u8 pos;
    u8 base;
    u8 idx;
    u8 new_ch;

    pos = (u8)(task->work0 - back_off);
    base = core->garden.rename_buffer[pos];

    if (mark == 0xEFu) {
        for (idx = 0u; idx <= 0x14u; ++idx) {
            if (tcg_eu_dakuten_table[idx] == base) {
                break;
            }
        }
        if (idx > 0x14u) {
            m4aSongNumStart(TCG_SE_14);
            return;
        }
        if (base == 0xA5u) {
            new_ch = 0xFEu;
        } else if (base == 0xC2u) {
            new_ch = 0xC4u;
        } else {
            new_ch = (u8)(base + 1u);
        }
    } else {
        for (idx = 0x10u; idx <= 0x14u; ++idx) {
            if (tcg_eu_dakuten_table[idx] == base) {
                break;
            }
        }
        if (idx > 0x14u) {
            m4aSongNumStart(TCG_SE_14);
            return;
        }
        new_ch = (u8)(base + 2u);
    }

    m4aSongNumStart(TCG_SE_12);
    core->tasks[task->work[3]].flags = 0x14u;
    core->garden.rename_buffer[pos] = new_ch;
    task->work0 = (u8)(task->work0 + advance);
    if (task->work0 > 6u) {
        task->work0 = 6u;
    }
}

/*
 * @va 0x02007C98
 * @status AB_PASS
 * EU RenameInsertChar: inserts glyph or applies dakuten/handakuten to name.
 */
void tcg_v2_rename_insert_char(
    TcgCoreState *core,
    TcgTask *task,
    u8 ch
) {
    if ((u8)(ch + 0x11u) < 2u) {
        if (core->garden.rename_buffer[task->work0] == 0x5Fu) {
            if (task->work0 == 0u) {
                m4aSongNumStart(TCG_SE_14);
            } else {
                tcg_v2_rename_apply_dakuten(core, task, ch, 1u, 0u);
            }
        } else {
            tcg_v2_rename_apply_dakuten(core, task, ch, 0u, 1u);
        }
    } else {
        u16 se = TCG_SE_13;
        u8 pos;
        if (ch != 0x5Fu) {
            se = TCG_SE_12;
            core->tasks[task->work[3]].flags = 0x14u;
        }
        m4aSongNumStart(se);
        pos = task->work0;
        task->work0 = (u8)(pos + 1u);
        core->garden.rename_buffer[pos] = ch;
        if (task->work0 > 6u) {
            task->work0 = 6u;
        }
    }
}

/*
 * @va 0x02007E00
 * @status AB_PASS
 * EU RenameDeleteChar: deletes current or previous glyph in rename_buffer.
 */
void tcg_v2_rename_delete_char(
    TcgCoreState *core,
    TcgTask *task
) {
    u16 se = TCG_SE_13;
    u8 pos = task->work0;

    if (pos == 0u) {
        if (core->garden.rename_buffer[0] == 0x5Fu) {
            se = TCG_SE_14;
        } else {
            core->garden.rename_buffer[0] = 0x5Fu;
        }
    } else {
        core->garden.rename_buffer[pos - 1u] = core->garden.rename_buffer[pos];
        task->work0 = (u8)(pos - 1u);
        core->garden.rename_buffer[pos] = 0x5Fu;
    }
    m4aSongNumStart(se);
}

/*
 * @va 0x02007E54
 * @status AB_PASS
 * EU RenameCancel: plays cancel SE, destroys task, and triggers rename exit.
 */
void tcg_v2_rename_cancel(
    TcgCoreState *core,
    TcgTask *task
) {
    m4aSongNumStart(TCG_SE_13);
    tcg_v2_task_destroy(core, task);
    core->main.state_flags = (u8)(core->main.state_flags | 0x02u);
}

/*
 * @va 0x02007E78
 * @status AB_PASS
 * EU RenameConfirm: strips trailing 0x5F spaces, saves 7-byte Chao name to
 * save_sector, marks renamed flag, plays confirm SE, and exits rename screen.
 */
void tcg_v2_rename_confirm(
    TcgCoreState *core,
    TcgTask *task
) {
    s8 i;

    for (i = 6; i >= 0 && core->garden.rename_buffer[i] == 0x5Fu; --i) {
        core->garden.rename_buffer[i] = 0u;
    }
    for (i = 0; i < 7; ++i) {
        core->save_sector[TCG_SAV_OFF_CHAO_NAME + i] = core->garden.rename_buffer[i];
    }
    m4aSongNumStart(TCG_SE_12);
    tcg_v2_task_destroy(core, task);
    core->main.state_flags = (u8)(core->main.state_flags | 0x02u);
    core->save_sector[0xCDu] = 1u;
}

/*
 * @va 0x020079B4
 * @status AB_PASS
 * EU RenameScreenTask: processes START/B/A/D-pad repeat on the 15x16 charset
 * grid + DEL/SP/OK/CANCEL buttons, updates highlight and blinking name slot.
 */
void tcg_v2_rename_screen_task(
    TcgCoreState *core,
    TcgTask *task,
    u16 *tilemap_buf
) {
    u16 new_p;
    u16 rep;
    u8 blink;
    u8 i;

    if ((core->main.state_flags & 0x01u) != 0u) {
        return;
    }

    new_p = core->input.new_pressed;
    if ((new_p & TCG_BTN_START) != 0u) {
        if (task->x_int != 2 || task->y_int != 1) {
            tcg_v2_rename_confirm(core, task);
        } else {
            tcg_v2_rename_cancel(core, task);
        }
        return;
    }

    if ((new_p & TCG_BTN_B) != 0u) {
        tcg_v2_rename_delete_char(core, task);
    } else if ((new_p & TCG_BTN_A) != 0u) {
        if (task->x_int == 0) {
            if (task->x_frac == 0x0Du && task->y_frac == 2u) {
                core->tasks[task->work[6]].flags = 1u;
            }
            tcg_v2_rename_insert_char(
                core,
                task,
                tcg_eu_rename_grid[(u16)task->y_frac * 16u + (u16)task->x_frac]
            );
        } else if (task->x_int == 1) {
            if (task->y_int != 0) {
                tcg_v2_rename_confirm(core, task);
                return;
            }
            tcg_v2_rename_delete_char(core, task);
        } else {
            if (task->y_int != 0) {
                tcg_v2_rename_cancel(core, task);
                return;
            }
            if (task->work0 == 6u && core->garden.rename_buffer[6] == 0x5Fu) {
                m4aSongNumStart(TCG_SE_14);
            } else {
                tcg_v2_rename_insert_char(core, task, 0x5Fu);
            }
        }
    }

    tcg_v2_rename_highlight_cell(task, 0u, tilemap_buf);

    rep = core->input.repeat;
    if (task->x_int == 0) {
        if ((rep & TCG_BTN_UP) != 0u) {
            task->y_frac = (u16)(task->y_frac - 1u);
            if (task->y_frac > 0x0Eu) {
                task->y_frac = 0x0Eu;
            }
        } else if ((rep & TCG_BTN_DOWN) != 0u) {
            task->y_frac = (u16)(task->y_frac + 1u);
            if (task->y_frac > 0x0Eu) {
                task->y_frac = 0u;
            }
        }

        if ((rep & TCG_BTN_LEFT) != 0u) {
            task->x_frac = (u16)(task->x_frac - 1u);
            if (task->x_frac >= 0x10u) {
                task->x_int = 2;
            }
        } else if ((rep & TCG_BTN_RIGHT) != 0u) {
            task->x_frac = (u16)(task->x_frac + 1u);
            if (task->x_frac >= 0x10u) {
                task->x_int = 1;
            }
        }
    } else {
        if ((rep & (TCG_BTN_UP | TCG_BTN_DOWN)) != 0u) {
            task->y_int = (task->y_int == 0) ? 1 : 0;
        }
        if ((rep & TCG_BTN_LEFT) != 0u) {
            task->x_int = (s16)(task->x_int - 1);
            if (task->x_int == 0) {
                task->x_frac = 0x0Fu;
            }
        } else if ((rep & TCG_BTN_RIGHT) != 0u) {
            task->x_int = (s16)(task->x_int + 1);
            if (task->x_int > 2) {
                task->x_frac = 0u;
                task->x_int = 0;
            }
        }
    }

    if ((rep & 0x00F0u) != 0u) {
        m4aSongNumStart(TCG_SE_11);
        task->param_a = 0u;
    }

    blink = task->param_a;
    task->param_a = (u8)(blink + 1u);
    if ((blink & 0x10u) == 0u) {
        tcg_v2_rename_highlight_cell(task, 1u, tilemap_buf);
    }

    if (tilemap_buf != 0) {
        u16 *name_dst = tilemap_buf + 0x115u;
        for (i = 0u; i < 7u; ++i) {
            name_dst[i] = (u16)(0x92AFu + (u16)core->garden.rename_buffer[i]);
        }
        if ((core->main.frame_counter & 0x10ul) != 0ul) {
            name_dst[task->work0] = (u16)((name_dst[task->work0] & 0x0FFFu) | 0xA000u);
        }
    }
}

/*
 * @va 0x02007EE8
 * @status AB_PASS
 * EU RenameFadeInTask: decrements BLDY from 16 to 0 and clears fading flag.
 */
void tcg_v2_rename_fade_in_task(
    TcgCoreState *core,
    TcgTask *task
) {
    task->param_a = (u8)(task->param_a - 1u);
    tcg_v2_io_queue_push(core, 0x54u, (u16)task->param_a);
    if (task->param_a == 0u) {
        tcg_v2_task_destroy(core, task);
        core->main.state_flags = (u8)(core->main.state_flags & 0xFEu);
    }
}

/*
 * @va 0x02007F1C
 * @status AB_PASS
 * EU RenamePreviewHeadTask: updates Chao preview head sprite expression.
 */
void tcg_v2_rename_preview_head_task(
    TcgCoreState *core,
    TcgTask *task,
    u32 *task_fn_vas,
    u32 *task_oam_vas
) {
    u32 oam_va = TCG_VA_RENAME_OAM_HEAD_0;

    task->base_tile = 0x016Cu;
    if (task->flags != 0u) {
        task->flags = (u8)(task->flags - 1u);
        oam_va = TCG_VA_RENAME_OAM_HEAD_1;
    }
    if (task_oam_vas != 0) {
        task_oam_vas[task->self_idx] = oam_va;
    }
    rename_preview_draw_or_exit(core, task, task_fn_vas);
}

/* EU internal helper 0x02007F4C: RenamePreviewBodyInitTask */
void tcg_v2_rename_preview_body_init_task(
    TcgCoreState *core,
    TcgTask *task,
    u32 *task_fn_vas,
    u32 *task_oam_vas
) {
    task->x_int = 0xC5;
    task->y_int = 0x2B;
    task->param_a = 1u;
    task->work[6] = 0u;
    if (task_fn_vas != 0) {
        task_fn_vas[task->self_idx] = TCG_VA_RENAME_BODY_TASK;
    }
    tcg_v2_rename_preview_body_task(core, task, task_fn_vas, task_oam_vas);
}

/*
 * @va 0x02007F74
 * @status AB_PASS
 * EU RenamePreviewBodyTask: animates Chao preview body/costume and positions
 * linked preview head task.
 */
void tcg_v2_rename_preview_body_task(
    TcgCoreState *core,
    TcgTask *task,
    u32 *task_fn_vas,
    u32 *task_oam_vas
) {
    u8 costume;
    u8 frame;
    TcgTask *head;
    u8 off_idx;

    if (task->flags != 0u) {
        task->flags = 0u;
        task->work[6] = (u8)(task->work[6] + 1u);
        if (task->work[6] > 3u) {
            task->work[6] = 0u;
        }
    }

    costume = task->work[6];
    if (task_oam_vas != 0) {
        task_oam_vas[task->self_idx] =
            (costume == 3u) ? TCG_VA_RENAME_OAM_BODY_3 : TCG_VA_RENAME_OAM_BODY_0;
    }

    task->param_a = (u8)(task->param_a - 1u);
    if (task->param_a == 0u) {
        task->param_a = 0x12u;
        task->work0 = (u8)(task->work0 + 1u);
        if (task->work0 > 3u) {
            task->work0 = 0u;
        }
    }

    frame = task->work0;
    task->base_tile = (u16)((u16)k_eu_rename_anim_tile[frame] +
                            (u16)k_eu_rename_costume_tile[costume] + 0x01A4u);

    head = &core->tasks[task->param_b];
    off_idx = (u8)(((frame & 1u) * 2u) + (costume * 4u));
    head->x_int = (s16)((s16)k_eu_rename_head_offs[off_idx] + task->x_int);
    head->y_int = (s16)((s16)k_eu_rename_head_offs[off_idx + 1u] + task->y_int);

    rename_preview_draw_or_exit(core, task, task_fn_vas);
}
