/*
 * tcg_menu.c - Lifted EU Garden START/Pause menu, text stream renderer,
 * message boxes, speech bubbles, and TCG_NGPC_MENU_EXT OPTION menu.
 *
 * Verified against build/oracle/sa1eu_tcg.gba (Ghidra EU sa1eu-tcg).
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 * Zero C string literals in src/v2/.
 */
#include "tcg_menu.h"
#include "tcg_gfx_core.h"
#include "tcg_main.h"
#include "tcg_save_v2.h"

/* EU 5-entry system message ID table @ 0x0201F6C8 */
static const u8 k_eu_sys_msg_ids[5] = {
    0x31u, 0x33u, 0x35u, 0x37u, 0x38u
};

/* EU 114-entry garden speech message ID table @ 0x02021E78 */
static const u8 k_eu_garden_msg_ids[114] = {
    0x39u, 0x3Au, 0x3Bu, 0x3Cu, 0x3Du, 0x3Eu, 0x3Fu, 0x40u,
    0x41u, 0x42u, 0x43u, 0x44u, 0x45u, 0x46u, 0x47u, 0x48u,
    0x49u, 0x4Au, 0x4Bu, 0x4Cu, 0x4Du, 0x4Eu, 0x4Fu, 0x50u,
    0x51u, 0x52u, 0x53u, 0x54u, 0x55u, 0x57u, 0x58u, 0x59u,
    0x5Au, 0x5Bu, 0x5Cu, 0x5Du, 0x5Eu, 0x5Fu, 0x60u, 0x61u,
    0x62u, 0x63u, 0x64u, 0x65u, 0x66u, 0x67u, 0x68u, 0x69u,
    0x6Au, 0x6Bu, 0x6Cu, 0x6Du, 0x6Eu, 0x6Fu, 0x70u, 0x71u,
    0x72u, 0x73u, 0x74u, 0x75u, 0x76u, 0x77u, 0x78u, 0x79u,
    0x7Au, 0x7Bu, 0x7Cu, 0x7Du, 0x7Eu, 0x7Fu, 0x80u, 0x81u,
    0x82u, 0x83u, 0x84u, 0x85u, 0x86u, 0x87u, 0x88u, 0x89u,
    0x8Au, 0x8Bu, 0x8Cu, 0x8Du, 0x8Eu, 0x8Fu, 0x90u, 0x91u,
    0x92u, 0x93u, 0x94u, 0x95u, 0x96u, 0x97u, 0x9Au, 0x9Cu,
    0x9Eu, 0xA0u, 0xA2u, 0xA4u, 0xA6u, 0xA8u, 0xAAu, 0xACu,
    0xAEu, 0xB0u, 0xB2u, 0xB4u, 0xB6u, 0xB8u, 0xBAu, 0xBCu,
    0xBEu, 0xC0u
};

/* EU retail pause cursor 2x2 tile frames @ 0x0201896A (2 frames x 4 u16) */
static const u16 k_eu_pause_cursor_tiles[8] = {
    0x0000u, 0x0001u, 0x0002u, 0x0003u,
    0x0004u, 0x0005u, 0x0006u, 0x0007u
};

static void menu_set_main_cb(TcgMainState *m, TcgMainCallbackFn fn) {
    m->main_cb = fn;
}

s32 tcg_v2_sdiv(s32 num, s32 den) {
    u32 unum;
    u32 uden;
    u32 q;
    u8 neg;

    if (den == 0) {
        return 0;
    }
    neg = 0u;
    if (num < 0) {
        unum = (u32)(-(num + 1)) + 1ul;
        neg ^= 1u;
    } else {
        unum = (u32)num;
    }
    if (den < 0) {
        uden = (u32)(-(den + 1)) + 1ul;
        neg ^= 1u;
    } else {
        uden = (u32)den;
    }
    q = unum / uden;
    if (neg != 0u) {
        return -(s32)q;
    }
    return (s32)q;
}

/*
 * @va 0x02001DBC
 * @status AB_PASS
 * EU GardenPauseMenuTask: waits for START button when garden is idle
 * ((state_flags & 0x7F) == 0), stops BGM, plays SE 0x0E, opens pause menu.
 */
void tcg_v2_garden_pause_menu_task(
    TcgCoreState *core,
    TcgTask *task,
    u32 *out_fn_va
) {
    u8 flags;

    flags = core->main.state_flags;
    if ((flags & 0x7Fu) != 0u) {
        return;
    }

    if (task->work0 != 0u) {
        task->work0 = (u8)(task->work0 - 1u);
        if (task->work0 != 0u) {
            core->main.state_flags = (u8)(core->main.state_flags & 0x7Fu);
            return;
        }
    }

    if ((core->input.new_pressed & TCG_BTN_START) != 0u) {
        m4aMPlayAllStop();
        m4aSongNumStart(TCG_SE_14);
        task->y_int = 0;
        task->work0 = 8u;
        if (out_fn_va != 0) {
            *out_fn_va = TCG_VA_PAUSE_ACTIVE;
        }
        core->main.state_flags = (u8)(core->main.state_flags | TCG_MAIN_FLAG_PAUSED);
    } else {
        core->main.state_flags = (u8)(core->main.state_flags & 0x7Fu);
    }
}

/*
 * EU internal helper 0x02001E24: active retail START menu handler
 * (CONTINUE / SAVE & EXIT, 2 items).
 */
void tcg_v2_garden_pause_menu_active_task(
    TcgCoreState *core,
    TcgTask *task,
    const TcgMenuGfxCtx *gfx
) {
    u16 new_p;
    u16 se_id;
    u8 is_en;
    const u16 *hl_src;
    const u16 *cur_src;
    const u16 *bg_src;
    u16 *bg0;
    s16 sel;

    if (task->work0 != 0u) {
        task->work0 = (u8)(task->work0 - 1u);
        if (task->work0 != 0u) {
            goto handle_dpad;
        }
    }

    new_p = core->input.new_pressed;
    if ((new_p & 0x000Bu) != 0u) {
        if ((core->input.held & TCG_BTN_B) != 0u) {
            se_id = TCG_SE_13;
        } else if (task->y_int == 1) {
            m4aSongNumStart(TCG_SE_12);
            task->work0 = 0x2Du;
            if (gfx != 0 && gfx->out_task_fn_va != 0) {
                *gfx->out_task_fn_va = TCG_VA_PAUSE_SAVE_WAIT;
            }
            return;
        } else {
            se_id = TCG_SE_12;
        }

        m4aMPlayAllContinue();
        m4aSongNumStart(se_id);
        task->work0 = 8u;
        if (gfx != 0 && gfx->out_task_fn_va != 0) {
            *gfx->out_task_fn_va = TCG_VA_PAUSE_IDLE;
        }
        bg0 = (gfx != 0) ? gfx->bg0_vram_base : 0;
        tcg_v2_tilemap_queue_push(core, 0, bg0, 0xFFu, 0u, 0u);
        return;
    }

handle_dpad:
    new_p = core->input.new_pressed;
    if ((new_p & TCG_BTN_DOWN) != 0u) {
        task->y_int = (s16)(task->y_int + 1);
        if (task->y_int > 1) {
            task->y_int = 1;
        } else {
            m4aSongNumStart(TCG_SE_11);
        }
    } else if ((new_p & TCG_BTN_UP) != 0u) {
        task->y_int = (s16)(task->y_int - 1);
        if (task->y_int < 0) {
            task->y_int = 0;
        } else {
            m4aSongNumStart(TCG_SE_11);
        }
    }

    sel = task->y_int;
    is_en = (core->main.language != 0u) ? 1u : 0u;
    bg0 = (gfx != 0) ? gfx->bg0_vram_base : 0;

    if (gfx != 0) {
        if (is_en != 0u) {
            hl_src = (sel == 0) ? gfx->pause_hl_en0 : gfx->pause_hl_en1;
            bg_src = gfx->pause_bg_en;
        } else {
            hl_src = (sel == 0) ? gfx->pause_hl_jp0 : gfx->pause_hl_jp1;
            bg_src = gfx->pause_bg_jp;
        }
        cur_src = (gfx->pause_cursor != 0) ? gfx->pause_cursor : k_eu_pause_cursor_tiles;
    } else {
        hl_src = 0;
        bg_src = 0;
        cur_src = k_eu_pause_cursor_tiles;
    }

    if ((core->main.frame_counter & 0x10ul) == 0ul) {
        cur_src = cur_src + 4;
    }

    /* Queue highlight (12x2), cursor (2x2), then BG window (16x6) */
    tcg_v2_tilemap_queue_push(
        core,
        hl_src,
        (bg0 != 0) ? (bg0 + 0x0Au + ((u32)(sel * 2 + 1) * 32u)) : 0,
        12u,
        2u,
        TCG_PAUSE_HL_TILE_OFF
    );
    tcg_v2_tilemap_queue_push(
        core,
        cur_src,
        (bg0 != 0) ? (bg0 + 0x08u + ((u32)(sel * 2 + 1) * 32u)) : 0,
        2u,
        2u,
        TCG_PAUSE_CURSOR_TILE_OFF
    );
    tcg_v2_tilemap_queue_push(
        core,
        bg_src,
        (bg0 != 0) ? (bg0 + 0x07u) : 0,
        16u,
        6u,
        TCG_PAUSE_BG_TILE_OFF
    );
}

/*
 * @va 0x02001F94
 * @status AB_PASS
 * EU GardenPauseSaveWaitTask: blinks cursor for 45 frames after selecting
 * SAVE & EXIT, then runs SaveGameState and starts fade-out to reset.
 */
void tcg_v2_garden_pause_save_wait_task(
    TcgCoreState *core,
    TcgTask *task,
    const TcgMenuGfxCtx *gfx
) {
    const u16 *cur_src;
    u16 *bg0;
    s16 sel;

    cur_src = (gfx != 0 && gfx->pause_cursor != 0)
                  ? gfx->pause_cursor
                  : k_eu_pause_cursor_tiles;
    if ((core->main.frame_counter & 0x10ul) == 0ul) {
        cur_src = cur_src + 4;
    }

    bg0 = (gfx != 0) ? gfx->bg0_vram_base : 0;
    sel = task->y_int;
    tcg_v2_tilemap_queue_push(
        core,
        cur_src,
        (bg0 != 0) ? (bg0 + 0x08u + ((u32)(sel * 2 + 1) * 32u)) : 0,
        2u,
        2u,
        TCG_PAUSE_CURSOR_TILE_OFF
    );

    if (task->work0 == 0u) {
        tcg_v2_save_game_state(core);
        core->main.next_cb = 0;
        core->main.next_cb_va = 0ul;
        menu_set_main_cb(&core->main, tcg_v2_start_fade_out_black);
        core->main.main_cb_va = TCG_VA_START_FADE_BLACK;
        core->main.state_flags = (u8)(core->main.state_flags | 0x03u);
    } else {
        task->work0 = (u8)(task->work0 - 1u);
    }
}

/*
 * @va 0x02002004
 * @status AB_PASS
 * EU TextRenderGlyphStream: decodes retail 0x5F control-escaped / 0xFF
 * page-toggled glyph stream into tilemap_buf starting at column 1.
 */
void tcg_v2_text_render_glyph_stream(
    const u8 *stream,
    u8 stride_tiles,
    u8 line_count,
    u8 start_row,
    u16 *tilemap_buf
) {
    u16 pal_bits;
    u16 page_off;
    u8 line;

    if (stream == 0 || tilemap_buf == 0 || line_count == 0u) {
        return;
    }

    pal_bits = 0u;
    page_off = 0u;
    for (line = 0u; line < line_count; ++line) {
        u16 *dst = tilemap_buf + 1u + (u16)(line + start_row) * (u16)stride_tiles;
        for (;;) {
            u8 b = *stream++;
            if (b == 0x5Fu) {
                b = *stream++;
                if ((b & 0x80u) != 0u) {
                    break;
                }
                pal_bits = (u16)((u16)(b & 0x0Fu) << 12);
            } else if (b == 0xFFu) {
                page_off = (page_off == 0u) ? 0x0100u : 0u;
            } else {
                *dst++ = (u16)(pal_bits + page_off + (u16)b + TCG_TEXT_BASE_TILE);
            }
        }
    }
}

/*
 * @va 0x02002090
 * @status PORT_LIFT
 * EU MsgBoxDrawSystem: draws rounded system message box (0x01ED..0x0DED)
 * for one of the 5 system message IDs into tilemap_buf.
 */
u8 tcg_v2_msgbox_draw_system(
    u8 msg_id,
    u8 language,
    u8 *out_w,
    u8 *out_h,
    u16 *tilemap_buf,
    TcgMsgLookupFn lookup,
    void *lookup_ctx
) {
    u8 idx;
    const u8 *msg;
    u8 w;
    u8 h;
    u8 x;
    u8 y;
    u16 *dst;

    for (idx = 0u; idx < 5u; ++idx) {
        if (k_eu_sys_msg_ids[idx] == msg_id) {
            break;
        }
    }
    if (idx >= 5u || lookup == 0 || tilemap_buf == 0) {
        return 0u;
    }

    msg = lookup(lookup_ctx, 0u, idx, language);
    if (msg == 0) {
        return 0u;
    }

    w = msg[0];
    h = msg[1];
    dst = tilemap_buf;

    *dst++ = 0x01EDu;
    for (x = 0u; x < w; ++x) {
        *dst++ = 0x01EEu;
    }
    *dst++ = 0x05EDu;

    for (y = 0u; y < h; ++y) {
        *dst++ = 0x01EFu;
        for (x = 0u; x < w; ++x) {
            *dst++ = 0x01F0u;
        }
        *dst++ = 0x05EFu;
    }

    *dst++ = 0x09EDu;
    for (x = 0u; x < w; ++x) {
        *dst++ = 0x09EEu;
    }
    *dst = 0x0DEDu;

    tcg_v2_text_render_glyph_stream(msg + 2, (u8)(w + 2u), h, 1u, tilemap_buf);
    if (out_w != 0) {
        *out_w = (u8)(w + 2u);
    }
    if (out_h != 0) {
        *out_h = (u8)(h + 2u);
    }
    return 1u;
}

/*
 * @va 0x020021DC
 * @status PORT_LIFT
 * EU MsgBoxDrawFrame: draws double-bordered banner box (0x01F1..0x01FD)
 * for one of the 5 system message IDs into tilemap_buf.
 */
u8 tcg_v2_msgbox_draw_frame(
    u8 msg_id,
    u8 language,
    u8 *out_w,
    u8 *out_h,
    u16 *tilemap_buf,
    TcgMsgLookupFn lookup,
    void *lookup_ctx
) {
    u8 idx;
    const u8 *msg;
    u8 w;
    u8 h;
    u16 inner_w;
    u16 x;
    u8 y;
    u16 *dst;

    for (idx = 0u; idx < 5u; ++idx) {
        if (k_eu_sys_msg_ids[idx] == msg_id) {
            break;
        }
    }
    if (idx >= 5u || lookup == 0 || tilemap_buf == 0) {
        return 0u;
    }

    msg = lookup(lookup_ctx, 0u, idx, language);
    if (msg == 0) {
        return 0u;
    }

    w = msg[0];
    h = msg[1];
    inner_w = (u16)w + 1u;
    dst = tilemap_buf;

    *dst++ = 0x01F1u;
    for (x = 0u; x < inner_w; ++x) {
        *dst++ = 0x01F2u;
    }
    *dst++ = 0x01F3u;

    *dst++ = 0x01F4u;
    for (x = 0u; x < inner_w; ++x) {
        *dst++ = 0x01F5u;
    }
    *dst++ = 0x01F6u;

    for (y = 0u; y < h; ++y) {
        *dst++ = 0x01F7u;
        for (x = 0u; x < inner_w; ++x) {
            *dst++ = 0x01F8u;
        }
        *dst++ = 0x01F6u;
    }

    *dst++ = 0x01F9u;
    for (x = 0u; x < inner_w; ++x) {
        *dst++ = 0x01FAu;
    }
    *dst++ = 0x01F6u;

    *dst++ = 0x01FBu;
    for (x = 0u; x < inner_w; ++x) {
        *dst++ = 0x01FCu;
    }
    *dst = 0x01FDu;

    tcg_v2_text_render_glyph_stream(msg + 2, (u8)(w + 3u), h, 2u, tilemap_buf);
    if (out_w != 0) {
        *out_w = (u8)(w + 3u);
    }
    if (out_h != 0) {
        *out_h = (u8)(h + 4u);
    }
    return 1u;
}

/*
 * @va 0x0200237C
 * @status AB_PASS
 * EU MsgBoxDrawSpeech: draws Chao speech bubble (0x0160..0x016A) with
 * directional tail pointing toward Chao (chao_x, chao_y) into tilemap_buf.
 */
u8 tcg_v2_msgbox_draw_speech(
    u8 msg_id,
    u8 language,
    s16 chao_x,
    s16 chao_y,
    u8 *out_w,
    u8 *out_h,
    u16 *tilemap_buf,
    TcgMsgLookupFn lookup,
    void *lookup_ctx
) {
    u8 idx;
    const u8 *msg;
    u8 w;
    u8 h;
    u8 total_w;
    u8 x;
    u8 y;
    s32 tail_x;
    u16 *dst;

    for (idx = 0u; idx < 114u; ++idx) {
        if (k_eu_garden_msg_ids[idx] == msg_id) {
            break;
        }
    }
    if (idx >= 114u || lookup == 0 || tilemap_buf == 0) {
        return 0u;
    }

    msg = lookup(lookup_ctx, 1u, idx, language);
    if (msg == 0) {
        return 0u;
    }

    w = msg[0];
    h = msg[1];
    total_w = (u8)(w + 2u);
    dst = tilemap_buf;

    *dst++ = 0x0160u;
    for (x = 0u; x < w; ++x) {
        *dst++ = 0x0161u;
    }
    *dst++ = 0x0163u;

    for (y = 0u; y < h; ++y) {
        *dst++ = 0x0164u;
        for (x = 0u; x < w; ++x) {
            *dst++ = 0x0165u;
        }
        *dst++ = 0x0166u;
    }

    *dst++ = 0x0167u;
    for (x = 0u; x < w; ++x) {
        *dst++ = 0x0168u;
    }
    *dst = 0x016Au;

    tail_x = (s32)(w >> 1) + tcg_v2_sdiv((s32)chao_x - 0x58, 8);
    if (tail_x < 0) {
        tail_x = 0;
    } else if (tail_x >= (s32)w) {
        tail_x = (s32)w - 1;
    }

    if (chao_y < 0x60) {
        tilemap_buf[tail_x + 1] = 0x0162u;
    } else {
        tilemap_buf[(u32)(h + 1u) * (u32)total_w + (u32)(tail_x + 1)] = 0x0169u;
    }

    tcg_v2_text_render_glyph_stream(msg + 2, total_w, h, 1u, tilemap_buf);
    if (out_w != 0) {
        *out_w = total_w;
    }
    if (out_h != 0) {
        *out_h = (u8)(h + 2u);
    }
    return 1u;
}

#ifdef TCG_NGPC_MENU_EXT
/*
 * Verified EU charset (0x02019FF4) glyph-index arrays emitted by
 * tools/extract_tcg_text.py for NGPC OPTION menu items (zero C string literals):
 *   0: CONTINUE    -> 0x23, 0x2F, 0x2E, 0x34, 0x29, 0x2E, 0x35, 0x25
 *   1: SHOP        -> 0x33, 0x28, 0x2F, 0x30
 *   2: RENAME      -> 0x32, 0x25, 0x2E, 0x21, 0x2D, 0x25
 *   3: SAVE & EXIT -> 0x33, 0x21, 0x36, 0x25, 0x00, 0x06, 0x00, 0x25, 0x38, 0x29, 0x34
 */
static const u8 k_ngpc_opt_glyph_blob[29] = {
    0x23u, 0x2Fu, 0x2Eu, 0x34u, 0x29u, 0x2Eu, 0x35u, 0x25u,
    0x33u, 0x28u, 0x2Fu, 0x30u,
    0x32u, 0x25u, 0x2Eu, 0x21u, 0x2Du, 0x25u,
    0x33u, 0x21u, 0x36u, 0x25u, 0x00u, 0x06u, 0x00u, 0x25u, 0x38u, 0x29u, 0x34u
};

static const u8 k_ngpc_opt_offsets[TCG_NGPC_MENU_ITEM_COUNT] = {
    0u, 8u, 12u, 18u
};

static const u8 k_ngpc_opt_lengths[TCG_NGPC_MENU_ITEM_COUNT] = {
    8u, 4u, 6u, 11u
};

void tcg_ngpc_menu_ext_render(
    u16 *out_tilemap,
    s16 cursor_idx,
    u32 frame_counter
) {
    u8 row;
    u8 col;
    u8 item;
    u8 ch;
    const u16 *cur;
    u16 base_row;

    if (out_tilemap == 0) {
        return;
    }
    if (cursor_idx < 0) {
        cursor_idx = 0;
    } else if (cursor_idx >= TCG_NGPC_MENU_ITEM_COUNT) {
        cursor_idx = TCG_NGPC_MENU_ITEM_COUNT - 1;
    }

    /* Draw retail pause window border (EU 0x020187EA tile layout + 0x316B) */
    for (row = 0u; row < TCG_NGPC_MENU_WIN_H; ++row) {
        u16 *rptr = out_tilemap + (u16)row * TCG_NGPC_MENU_WIN_W;
        if (row == 0u) {
            rptr[0] = (u16)(0x0000u + TCG_PAUSE_BG_TILE_OFF);
            for (col = 1u; col < TCG_NGPC_MENU_WIN_W - 1u; ++col) {
                rptr[col] = (u16)(0x0001u + TCG_PAUSE_BG_TILE_OFF);
            }
            rptr[TCG_NGPC_MENU_WIN_W - 1u] = (u16)(0x0400u + TCG_PAUSE_BG_TILE_OFF);
        } else if (row == TCG_NGPC_MENU_WIN_H - 1u) {
            rptr[0] = (u16)(0x0800u + TCG_PAUSE_BG_TILE_OFF);
            for (col = 1u; col < TCG_NGPC_MENU_WIN_W - 1u; ++col) {
                rptr[col] = (u16)(0x0801u + TCG_PAUSE_BG_TILE_OFF);
            }
            rptr[TCG_NGPC_MENU_WIN_W - 1u] = (u16)(0x0C00u + TCG_PAUSE_BG_TILE_OFF);
        } else {
            rptr[0] = (u16)(0x0002u + TCG_PAUSE_BG_TILE_OFF);
            for (col = 1u; col < TCG_NGPC_MENU_WIN_W - 1u; ++col) {
                rptr[col] = (u16)(0x0003u + TCG_PAUSE_BG_TILE_OFF);
            }
            rptr[TCG_NGPC_MENU_WIN_W - 1u] = (u16)(0x0402u + TCG_PAUSE_BG_TILE_OFF);
        }
    }

    /* Draw all 4 OPTION menu labels using extracted EU glyph indices (0x02AF) */
    for (item = 0u; item < TCG_NGPC_MENU_ITEM_COUNT; ++item) {
        u16 pal = ((s16)item == cursor_idx) ? 0xA000u : 0x8000u;
        u8 off = k_ngpc_opt_offsets[item];
        u8 len = k_ngpc_opt_lengths[item];
        u16 label_row = (u16)(1u + (u16)item * 2u);
        u16 *dst = out_tilemap + label_row * TCG_NGPC_MENU_WIN_W + 3u;
        for (ch = 0u; ch < len; ++ch) {
            dst[ch] = (u16)(pal + TCG_TEXT_BASE_TILE + (u16)k_ngpc_opt_glyph_blob[off + ch]);
        }
    }

    /* Draw retail animated 2x2 cursor art (EU 0x0201896A + 0x31E5) */
    cur = k_eu_pause_cursor_tiles;
    if ((frame_counter & 0x10ul) == 0ul) {
        cur = cur + 4;
    }
    base_row = (u16)(1u + (u16)cursor_idx * 2u);
    out_tilemap[base_row * TCG_NGPC_MENU_WIN_W + 1u] =
        (u16)(cur[0] + TCG_PAUSE_CURSOR_TILE_OFF);
    out_tilemap[base_row * TCG_NGPC_MENU_WIN_W + 2u] =
        (u16)(cur[1] + TCG_PAUSE_CURSOR_TILE_OFF);
    out_tilemap[(base_row + 1u) * TCG_NGPC_MENU_WIN_W + 1u] =
        (u16)(cur[2] + TCG_PAUSE_CURSOR_TILE_OFF);
    out_tilemap[(base_row + 1u) * TCG_NGPC_MENU_WIN_W + 2u] =
        (u16)(cur[3] + TCG_PAUSE_CURSOR_TILE_OFF);
}

u8 tcg_ngpc_menu_ext_step(
    TcgCoreState *core,
    TcgTask *task,
    u16 *out_tilemap,
    const TcgNgpcMenuExtCallbacks *cbs
) {
    u16 new_p;
    u8 action;

    action = TCG_NGPC_MENU_ACT_NONE;

    if (task->work0 != 0u) {
        task->work0 = (u8)(task->work0 - 1u);
        if (task->work0 != 0u) {
            goto ngpc_dpad;
        }
    }

    new_p = core->input.new_pressed;
    if ((new_p & 0x000Bu) != 0u) {
        /* B or OPTION (START) closes the menu safely without confirming the highlighted row */
        if ((new_p & (TCG_BTN_B | TCG_BTN_START)) != 0u ||
            (core->input.held & TCG_BTN_B) != 0u) {
            m4aMPlayAllContinue();
            m4aSongNumStart(TCG_SE_13);
            task->work0 = 8u;
            core->main.state_flags = (u8)(core->main.state_flags & 0x7Fu);
            return TCG_NGPC_MENU_ACT_CONTINUE;
        }

        if (task->y_int == TCG_NGPC_MENU_ITEM_CONTINUE) {
            m4aMPlayAllContinue();
            m4aSongNumStart(TCG_SE_12);
            task->work0 = 8u;
            core->main.state_flags = (u8)(core->main.state_flags & 0x7Fu);
            return TCG_NGPC_MENU_ACT_CONTINUE;
        }

        if (task->y_int == TCG_NGPC_MENU_ITEM_SHOP) {
            m4aMPlayAllContinue();
            m4aSongNumStart(TCG_SE_12);
            task->work0 = 8u;
            core->main.state_flags = (u8)(core->main.state_flags & 0x7Fu);
            if (cbs != 0 && cbs->on_toggle_shop != 0) {
                cbs->on_toggle_shop(core, cbs->ctx);
            }
            return TCG_NGPC_MENU_ACT_SHOP;
        }

        if (task->y_int == TCG_NGPC_MENU_ITEM_RENAME) {
            if (core->garden.chao_present == (s8)-1) {
                m4aSongNumStart(TCG_SE_14);
                action = TCG_NGPC_MENU_ACT_BLOCKED;
                goto ngpc_render;
            }
            m4aMPlayAllContinue();
            m4aSongNumStart(TCG_SE_12);
            task->work0 = 8u;
            {
                u8 next_sf = (u8)(core->main.state_flags & 0x7Fu);
                core->main.state_flags = (u8)(next_sf | 0x03u);
            }
            core->main.next_cb = 0;
            core->main.next_cb_va = TCG_VA_RENAME_SCREEN_INIT;
            menu_set_main_cb(&core->main, tcg_v2_start_fade_out_white);
            core->main.main_cb_va = TCG_VA_START_FADE_WHITE;
            if (cbs != 0 && cbs->on_open_rename != 0) {
                cbs->on_open_rename(core, cbs->ctx);
            }
            return TCG_NGPC_MENU_ACT_RENAME;
        }

        if (task->y_int == TCG_NGPC_MENU_ITEM_SAVE_EXIT) {
            m4aSongNumStart(TCG_SE_12);
            task->work0 = 0x2Du;
            return TCG_NGPC_MENU_ACT_SAVE_EXIT;
        }
    }

ngpc_dpad:
    new_p = core->input.new_pressed;
    if ((new_p & TCG_BTN_DOWN) != 0u) {
        task->y_int = (s16)(task->y_int + 1);
        if (task->y_int >= TCG_NGPC_MENU_ITEM_COUNT) {
            task->y_int = TCG_NGPC_MENU_ITEM_COUNT - 1;
        } else {
            m4aSongNumStart(TCG_SE_11);
        }
    } else if ((new_p & TCG_BTN_UP) != 0u) {
        task->y_int = (s16)(task->y_int - 1);
        if (task->y_int < 0) {
            task->y_int = 0;
        } else {
            m4aSongNumStart(TCG_SE_11);
        }
    }

ngpc_render:
    if (out_tilemap != 0) {
        tcg_ngpc_menu_ext_render(out_tilemap, task->y_int, core->main.frame_counter);
    }
    return action;
}
#endif /* TCG_NGPC_MENU_EXT */
