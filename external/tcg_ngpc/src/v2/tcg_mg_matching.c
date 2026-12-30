/*
 * tcg_mg_matching.c - Lifted EU Matching minigame routines (0x02008C14-0x0200A5B2).
 *
 * Sole ground truth: build/oracle/sa1eu_tcg.gba (EU Sonic Advance TCG).
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 */
#include "tcg_mg_matching.h"
#include "tcg_rng.h"

/* Verbatim EU BG3 4x4 cell tile offsets (EU 0x02011FDC) */
static const u8 k_eu_match_bg3_pat[16] = {
    0u, 1u, 1u, 2u,
    3u, 4u, 4u, 5u,
    3u, 4u, 4u, 5u,
    6u, 7u, 7u, 8u
};

#ifdef TCG_NGPC_GAMEPLAY_EXT
/* NGPC standalone 5x5 symmetric Matching board (docs/divergences.md Section 12) */
#define TCG_MATCH_COLS         5
#define TCG_MATCH_MAX_COL      4
#define TCG_MATCH_BOARD_CELLS  25u

static const s8 k_ngpc_match_ring_outer[16][2] = {
    { 0, 0 }, { 1, 0 }, { 2, 0 }, { 3, 0 }, { 4, 0 },
    { 0, 1 }, { 4, 1 }, { 0, 2 }, { 4, 2 }, { 0, 3 }, { 4, 3 },
    { 0, 4 }, { 1, 4 }, { 2, 4 }, { 3, 4 }, { 4, 4 }
};

static const s8 k_ngpc_match_ring_mid[8][2] = {
    { 1, 1 }, { 2, 1 }, { 3, 1 },
    { 1, 2 }, { 3, 2 },
    { 1, 3 }, { 2, 3 }, { 3, 3 }
};

static const s8 k_ngpc_match_ring_inner[1][2] = {
    { 2, 2 }
};
#else
#define TCG_MATCH_COLS         6
#define TCG_MATCH_MAX_COL      5
#define TCG_MATCH_BOARD_CELLS  30u

/* Verbatim EU concentric card-flip coordinate tables (EU 0x02011FEC / 2034 / 205C) */
static const s8 k_eu_match_ring_outer[18][2] = {
    { 0, 0 }, { 1, 0 }, { 2, 0 }, { 3, 0 }, { 4, 0 }, { 5, 0 },
    { 0, 1 }, { 5, 1 }, { 0, 2 }, { 5, 2 }, { 0, 3 }, { 5, 3 },
    { 0, 4 }, { 1, 4 }, { 2, 4 }, { 3, 4 }, { 4, 4 }, { 5, 4 }
};

static const s8 k_eu_match_ring_mid[10][2] = {
    { 1, 1 }, { 2, 1 }, { 3, 1 }, { 4, 1 },
    { 1, 2 }, { 4, 2 },
    { 1, 3 }, { 2, 3 }, { 3, 3 }, { 4, 3 }
};

static const s8 k_eu_match_ring_inner[2][2] = {
    { 2, 2 }, { 3, 2 }
};
#endif

/* ---- Internal cursor helpers (EU 0x02008DF4-0x02008F58) ---- */

static s32 match_cursor_target_x(const TcgMatchState *m)
{
    s32 x = ((s32)m->cursor_col << 5) + 0x14l;
    if ((s32)m->cursor_pressed != 0l) {
        x -= 1l;
    }
    return x;
}

static s32 match_cursor_target_y(const TcgMatchState *m)
{
    s32 y = 0l;
    if ((s32)m->cursor_row > 0l) {
        y = ((s32)m->cursor_row << 5) - 8l;
    }
    if ((s32)m->cursor_pressed != 0l) {
        y += 4l;
    }
    return y;
}

static s32 match_ease_coord(s32 cur, s32 dst)
{
    s32 diff = cur - dst;
    if (diff == 0l) {
        return cur;
    }
    if ((u32)(diff + 4l) <= 8ul) {
        return dst;
    }
    if (diff > 32l) {
        return cur - 16l;
    }
    if (diff < -32l) {
        return cur + 16l;
    }
    return (cur + dst) / 2l;
}

static void match_cursor_hide(u16 *oam)
{
    if (oam != 0) {
        oam[0] = (u16)(oam[0] | 0x0200u);
    }
}

static void match_cursor_show(u16 *oam)
{
    if (oam != 0) {
        u32 w = tcg_v2_mg_oam_read32(oam, 0ul);
        tcg_v2_mg_oam_write32(oam, 0ul, w & 0xC1FFFCFFul);
    }
}

/* ---- Lifted EU Matching Functions ---- */

/* @va 0x02008C14 @status AB_PASS */
void tcg_v2_match_card_set_flip(s32 card_id, s32 frame, u16 *oam)
{
    u32 oam_slot;
    u32 attr2_idx;
    u32 w;

    if (oam == 0) {
        return;
    }
    oam_slot = (u32)(card_id + 11l);
    attr2_idx = oam_slot * 4ul + 2ul;

    if (frame <= 14l) {
        oam[attr2_idx] = (u16)((oam[attr2_idx] & 0x0C00u) | 0x506Fu);
        if (frame == 0l) {
            w = tcg_v2_mg_oam_read32(oam, oam_slot) & 0xC1FFFCFFul;
            tcg_v2_mg_oam_write32(oam, oam_slot, w);
        } else {
            s32 idx = ((frame << 7) + 15l) / 30l;
            oam[(u32)card_id * 16ul + 3ul] = k_tcg_mg_flip_scale[idx];
            w = (tcg_v2_mg_oam_read32(oam, oam_slot) & 0xC1FFFCFFul)
              | 0x00000100ul
              | (((u32)card_id) << 25);
            tcg_v2_mg_oam_write32(oam, oam_slot, w);
        }
    } else {
        u16 pal = (u16)(((card_id >> 2) + 2l) << 12);
        u16 tile = (u16)(((card_id >> 1) << 4) + 0x7Fl);
        oam[attr2_idx] = (u16)((oam[attr2_idx] & 0x0C00u) | pal | tile);
        if (frame == 29l) {
            w = tcg_v2_mg_oam_read32(oam, oam_slot) & 0xC1FFFCFFul;
            tcg_v2_mg_oam_write32(oam, oam_slot, w);
        } else {
            s32 idx = (((29l - frame) << 7) + 15l) / 30l;
            oam[(u32)card_id * 16ul + 3ul] = k_tcg_mg_flip_scale[idx];
            w = (tcg_v2_mg_oam_read32(oam, oam_slot) & 0xC1FFFCFFul)
              | 0x00000100ul
              | (((u32)card_id) << 25);
            tcg_v2_mg_oam_write32(oam, oam_slot, w);
        }
    }
}

/* @va 0x02008D0C @status AB_PASS */
void tcg_v2_match_card_set_pos(s32 card_id, s32 x, s32 y, u16 *oam)
{
    u32 oam_slot;
    u32 w;

    if (oam == 0) {
        return;
    }
    oam_slot = (u32)(card_id + 11l);
    w = (tcg_v2_mg_oam_read32(oam, oam_slot) & 0xFE00FF00ul)
      | (((u32)x) << 16)
      | ((u32)y);
    tcg_v2_mg_oam_write32(oam, oam_slot, w);
}

/* Flat 1D board accessors (avoids NgpCraft 0.1.0-alpha 2D-array pointer doubling) */
static s8 match_board_get(const TcgMatchState *m, s32 r, s32 c)
{
    const s8 *flat = &m->board[0][0];
    u16 idx = (u16)((u16)r * (u16)TCG_MATCH_COLS + (u16)c);
    return flat[idx];
}

static void match_board_set(TcgMatchState *m, s32 r, s32 c, s8 val)
{
    s8 *flat = &m->board[0][0];
    u16 idx = (u16)((u16)r * (u16)TCG_MATCH_COLS + (u16)c);
    flat[idx] = val;
}

/* @va 0x02008D30 @status AB_PASS */
void tcg_v2_match_board_deal(TcgMgState *mg, u32 *rng_state, u16 *oam)
{
    TcgMatchState *m = &mg->u.match;
    s8 *flat = &m->board[0][0];
    u16 idx;
    s32 r;
    s32 c;
    s32 card;

    for (idx = 0u; idx < TCG_MATCH_BOARD_CELLS; ++idx) {
        flat[idx] = -1;
    }

    for (card = 0l; card < 14l; ++card) {
        if (oam != 0) {
            u32 base = (u32)card * 16ul;
            oam[base + 3ul] = 0x0100u;
            oam[base + 7ul] = 0x0000u;
            oam[base + 11ul] = 0x0000u;
            oam[base + 15ul] = 0x0100u;
        }
        for (;;) {
            s32 rr = ((s32)(s16)tcg_v2_rng_next(rng_state) >> 7) % 5l;
            s32 cc = ((s32)(s16)tcg_v2_rng_next(rng_state) >> 7) % (s32)TCG_MATCH_COLS;
            if ((s32)match_board_get(m, rr, cc) < 0l) {
                r = rr;
                c = cc;
                break;
            }
        }
        match_board_set(m, r, c, (s8)card);
        tcg_v2_match_card_set_pos(card, c << 5, r << 5, oam);
        tcg_v2_match_card_set_flip(card, 29l, oam);
    }
}

/* @va 0x02008EA4 @status AB_PASS */
void tcg_v2_match_cursor_update(TcgMgState *mg, u16 *oam)
{
    TcgMatchState *m = &mg->u.match;
    s32 nx = match_ease_coord((s32)m->cursor_x, match_cursor_target_x(m));
    s32 ny = match_ease_coord((s32)m->cursor_y, match_cursor_target_y(m));

    m->cursor_x = (s16)nx;
    m->cursor_y = (s16)ny;
    if (oam != 0) {
        u32 w = (tcg_v2_mg_oam_read32(oam, 0ul) & 0xFE00FF00ul)
              | (((u32)(s32)m->cursor_x) << 16)
              | ((u32)ny & 0xFFul);
        tcg_v2_mg_oam_write32(oam, 0ul, w);
    }
}

/* @va 0x02008EFC @status AB_PASS */
void tcg_v2_match_cursor_init(TcgMgState *mg, u16 *oam)
{
    TcgMatchState *m = &mg->u.match;

    m->cursor_pressed = 0;
    m->cursor_col = 2;
    m->cursor_row = 2;
    m->cursor_x = (s16)match_cursor_target_x(m);
    m->cursor_y = (s16)match_cursor_target_y(m);
    tcg_v2_match_cursor_update(mg, oam);
    match_cursor_show(oam);
}

/* @va 0x02008F64 @status AB_PASS */
void tcg_v2_match_draw_heart(s32 idx, s32 broken, u8 *vram)
{
    u32 base;
    u16 tile;
    u32 r;
    u32 c;

    if (vram == 0) {
        return;
    }
    base = 0xCC76ul - (u32)((idx * 3l) << 6);
    tile = (broken != 0l) ? 0x00C4u : 0x00BBu;
    for (r = 0ul; r < 3ul; ++r) {
        u32 row_off = base + (r << 6);
        for (c = 0ul; c < 3ul; ++c) {
            tcg_v2_mg_vram_write16(vram, row_off + (c << 1), (u16)(tile | 0x2000u));
            tile = (u16)(tile + 1u);
        }
    }
}

/* @va 0x02008FA8 @status AB_PASS */
void tcg_v2_match_chao_pick_steps(TcgMgState *mg, u32 *rng_state, u16 *oam)
{
    TcgMatchState *m = &mg->u.match;
    s32 r = (s32)(s16)tcg_v2_rng_next(rng_state) >> 7;
    s32 span;

    switch (m->chao_dir) {
    case 0:
        span = (s32)m->chao_row;
        m->chao_steps_left = (s8)(((r * span) >> 8) + 1l);
        break;
    case 1:
        span = 4l - (s32)m->chao_row;
        m->chao_steps_left = (s8)(((r * span) >> 8) + 1l);
        break;
    case 2:
        tcg_v2_mg_chao_set_flip(mg, 0l, oam);
        span = (s32)m->chao_col;
        m->chao_steps_left = (s8)(((r * span) >> 8) + 1l);
        break;
    case 3:
        tcg_v2_mg_chao_set_flip(mg, 1l, oam);
        span = (s32)TCG_MATCH_MAX_COL - (s32)m->chao_col;
        m->chao_steps_left = (s8)(((r * span) >> 8) + 1l);
        break;
    default:
        break;
    }
}

/* @va 0x0200903C @status AB_PASS */
void tcg_v2_match_chao_init(TcgMgState *mg, u32 *rng_state, u16 *oam)
{
    TcgMatchState *m = &mg->u.match;
#ifdef TCG_NGPC_GAMEPLAY_EXT
    s32 edge = ((s32)(s16)tcg_v2_rng_next(rng_state) >> 7) % 20l;

    if (edge <= 4l) {
        m->chao_dir = 1l;
        m->chao_row = 0;
        m->chao_col = (s8)edge;
    } else if (edge <= 9l) {
        m->chao_dir = 0l;
        m->chao_row = 4;
        m->chao_col = (s8)(edge - 5l);
    } else if (edge <= 14l) {
        m->chao_dir = 3l;
        m->chao_row = (s8)(edge - 10l);
        m->chao_col = 0;
    } else {
        m->chao_dir = 2l;
        m->chao_row = (s8)(edge - 15l);
        m->chao_col = 4;
    }
#else
    s32 edge = ((s32)(s16)tcg_v2_rng_next(rng_state) >> 7) % 22l;

    if (edge <= 5l) {
        m->chao_dir = 1l;
        m->chao_row = 0;
        m->chao_col = (s8)edge;
    } else if (edge <= 11l) {
        m->chao_dir = 0l;
        m->chao_row = 4;
        m->chao_col = (s8)(edge - 6l);
    } else if (edge <= 16l) {
        m->chao_dir = 3l;
        m->chao_row = (s8)(edge - 12l);
        m->chao_col = 0;
    } else {
        m->chao_dir = 2l;
        m->chao_row = (s8)(edge - 17l);
        m->chao_col = 5;
    }
#endif

    m->chao_moves_left = 15;
    m->chao_step_px = 32;
    m->chao_anim_cnt = 0;
    tcg_v2_mg_chao_set_oam_base(mg, 6l);
    tcg_v2_mg_chao_set_ball_tile(mg, 0x6Cl, oam);
    tcg_v2_mg_chao_set_pos(mg, 0l, 0xA0l, oam);
    tcg_v2_mg_chao_set_flip(mg, 0l, oam);
    tcg_v2_match_chao_pick_steps(mg, rng_state, oam);
    m->push_card = -1;
    m->chao_peek_state = 0;
}

/* @va 0x02009134 @status AB_PASS */
void tcg_v2_match_chao_turn(TcgMgState *mg, u32 *rng_state, u16 *oam)
{
    TcgMatchState *m = &mg->u.match;
    s32 r = (s32)(s16)tcg_v2_rng_next(rng_state);

    if ((u32)m->chao_dir <= 1ul) {
        if (r * (s32)TCG_MATCH_MAX_COL < ((s32)m->chao_col << 15)) {
            m->chao_dir = 2l;
        } else {
            m->chao_dir = 3l;
        }
    } else if ((u32)m->chao_dir <= 3ul) {
        if (r * 4l < ((s32)m->chao_row << 15)) {
            m->chao_dir = 0l;
        } else {
            m->chao_dir = 1l;
        }
    }
    tcg_v2_match_chao_pick_steps(mg, rng_state, oam);
}

/* @va 0x02009194 @status AB_PASS */
void tcg_v2_match_reset_state(TcgMgState *mg)
{
    mg->u.match.paused = 0;
    mg->u.match.phase = 0l;
}

/* @va 0x020091AC @status AB_PASS */
void tcg_v2_match_exit_to_garden(TcgMgState *mg, TcgCoreState *core)
{
    tcg_v2_mg_rings_payout(mg, &core->rings);
    tcg_v2_match_reset_state(mg);
    core->main.main_cb_va = TCG_VA_GARDEN_RESUME_MG;
}

/* @va 0x020091C8 @status AB_PASS */
void tcg_v2_match_init(TcgMgState *mg)
{
    tcg_v2_match_reset_state(mg);
}

/* ---- Matching Main Loop Phase Helpers (keeps every function < 4 KiB) ---- */

static void match_phase0_init(
    TcgMgState *mg,
    TcgCoreState *core,
    const TcgMgHw *hw
)
{
    u32 i;
    u32 r;
    u32 c;

    if (hw != 0 && hw->io != 0) {
        tcg_v2_mg_io_write16(hw->io, 0x0000u, 0x1E40u);
    }
    if (hw != 0 && hw->vram != 0) {
        for (i = 0ul; i < 0x2000ul; ++i) {
            hw->vram[0xC000ul + i] = 0u;
        }
    }
    if (hw != 0 && hw->io != 0) {
        tcg_v2_mg_io_write16(hw->io, 0x0054u, 0x0010u);
        tcg_v2_mg_io_write16(hw->io, 0x0050u, 0x00BFu);
    }
    if (hw != 0 && hw->load_asset != 0) {
        if (hw->palette != 0) {
            hw->load_asset(hw->ctx, TCG_MG_ASSET_MATCH_BG_PAL, (u8 *)hw->palette);
        }
        if (hw->vram != 0) {
            hw->load_asset(hw->ctx, TCG_MG_ASSET_SHARED_BG_TILES, hw->vram);
            hw->load_asset(hw->ctx, TCG_MG_ASSET_MATCH_BG_TILES, hw->vram + 0x1300ul);
            if (core->main.language != 0u) {
                hw->load_asset(hw->ctx, TCG_MG_ASSET_SHARED_FONT_EN, hw->vram + 0x0F00ul);
                hw->load_asset(hw->ctx, TCG_MG_ASSET_MATCH_TXT_EN, hw->vram + 0x19A0ul);
            } else {
                hw->load_asset(hw->ctx, TCG_MG_ASSET_SHARED_FONT_JP, hw->vram + 0x0F00ul);
                hw->load_asset(hw->ctx, TCG_MG_ASSET_MATCH_TXT_JP, hw->vram + 0x19A0ul);
            }
        }
    }

    if (hw != 0 && hw->io != 0) {
        tcg_v2_mg_io_write16(hw->io, 0x000Eu, 0x1B03u);
        tcg_v2_mg_io_write16(hw->io, 0x001Cu, 0u);
        tcg_v2_mg_io_write16(hw->io, 0x001Eu, 0u);
    }

    /* Populate BG3 5x6 colored zone board at 0x0600D800 */
    if (hw != 0 && hw->vram != 0) {
        for (r = 0ul; r < 5ul; ++r) {
            for (c = 0ul; c < 6ul; ++c) {
                u16 base_tile = 0x0098u;
                u32 ty;
                u32 tx;
                if (r >= 1ul && r <= 3ul && c >= 1ul && c <= 4ul) {
                    base_tile = 0x00A1u;
                    if (r == 2ul && c >= 2ul && c <= 3ul) {
                        base_tile = 0x00AAu;
                    }
                }
                for (ty = 0ul; ty < 4ul; ++ty) {
                    u32 dst_row = 0xD800ul + (((r << 2) + ty) << 6) + ((c << 2) << 1);
                    for (tx = 0ul; tx < 4ul; ++tx) {
                        u16 tv = (u16)(base_tile + (u16)k_eu_match_bg3_pat[ty * 4ul + tx]);
                        tcg_v2_mg_vram_write16(hw->vram, dst_row + (tx << 1), tv);
                    }
                }
            }
        }
    }

    if (hw != 0 && hw->io != 0) {
        tcg_v2_mg_io_write16(hw->io, 0x000Cu, 0x1A02u);
        tcg_v2_mg_io_write16(hw->io, 0x0018u, 0u);
        tcg_v2_mg_io_write16(hw->io, 0x001Au, 0u);
    }
    if (hw != 0 && hw->load_asset != 0 && hw->wram_tmp != 0 && hw->vram != 0) {
        hw->load_asset(hw->ctx, TCG_MG_ASSET_MATCH_BG2_MAP, hw->wram_tmp);
        for (r = 0ul; r < 20ul; ++r) {
            for (i = 0ul; i < 12ul; ++i) {
                hw->vram[0xD030ul + r * 0x40ul + i] = hw->wram_tmp[r * 12ul + i];
            }
        }
    }

    if (hw != 0 && hw->io != 0) {
        tcg_v2_mg_io_write16(hw->io, 0x000Au, 0x1901u);
        tcg_v2_mg_io_write16(hw->io, 0x0014u, 0u);
        tcg_v2_mg_io_write16(hw->io, 0x0016u, 0u);
    }
    if (hw != 0 && hw->load_asset != 0 && hw->wram_tmp != 0 && hw->vram != 0) {
        hw->load_asset(hw->ctx, TCG_MG_ASSET_MATCH_BG1_MAP, hw->wram_tmp);
        for (r = 0ul; r < 20ul; ++r) {
            for (i = 0ul; i < 12ul; ++i) {
                hw->vram[0xC830ul + r * 0x40ul + i] = hw->wram_tmp[r * 12ul + i];
            }
        }
    }

    if (hw != 0 && hw->load_asset != 0) {
        if (hw->palette != 0) {
            hw->load_asset(hw->ctx, TCG_MG_ASSET_MATCH_OBJ_PAL, (u8 *)hw->palette + 0x240ul);
        }
        if (hw->vram != 0) {
            hw->load_asset(hw->ctx, TCG_MG_ASSET_SHARED_OBJ_TILES, hw->vram + 0x10000ul);
            hw->load_asset(hw->ctx, TCG_MG_ASSET_MATCH_OBJ_TILES, hw->vram + 0x10DE0ul);
        }
    }
    if (hw != 0 && hw->oam != 0) {
        for (i = 0ul; i < 512ul; ++i) {
            hw->oam[i] = 0x02A0u;
        }
        if (hw->load_asset != 0) {
            hw->load_asset(hw->ctx, TCG_MG_ASSET_MATCH_OAM_INIT, (u8 *)hw->oam);
        }
    }

    tcg_v2_mg_rings_init(mg, (hw != 0) ? hw->vram : 0);
    tcg_v2_mg_banner_start_fade_in(mg);
    mg->u.match.phase = 1l;
    mg->u.match.can_pause = 0;
    m4aSongNumStart(4u);
}

static void match_phase1_fade_in(
    TcgMgState *mg,
    TcgCoreState *core,
    const TcgMgHw *hw
)
{
    TcgMatchState *m = &mg->u.match;
    if (tcg_v2_mg_banner_update(mg, &core->input, hw) != 0l) {
        m->can_pause = 1;
        m->phase = 2l;
        m->sub_state = 0l;
        m->timer = 0l;
    }
}

static void match_phase2_zone_intro(
    TcgMgState *mg,
    TcgCoreState *core,
    const TcgMgHw *hw
)
{
    static const u16 k_pal_bright[3][3] = {
        { 0x7E07u, 0x7EAFu, 0x7F59u },
        { 0x5439u, 0x6CBFu, 0x7E3Fu },
        { 0x1016u, 0x001Bu, 0x21FDu }
    };
    static const u16 k_pal_dim[3][3] = {
        { 0x7E8Du, 0x7F35u, 0x7FDDu },
        { 0x5CBDu, 0x71BFu, 0x7EDFu },
        { 0x1018u, 0x001Eu, 0x467Eu }
    };
    static const u32 k_pal_off[3] = { 2ul, 5ul, 8ul };
    static const u32 k_oam_xy[3] = { 0x00500000ul, 0x00500020ul, 0x00500040ul };
    TcgMatchState *m = &mg->u.match;
    u16 *oam = (hw != 0) ? hw->oam : 0;
    u16 *pal = (hw != 0) ? hw->palette : 0;
    (void)core;

    if (m->sub_state == 0l || m->sub_state == 2l || m->sub_state == 4l) {
        u32 idx = (u32)(m->sub_state >> 1);
        u32 slot = 3ul + idx;
        if (oam != 0) {
            u32 w = (tcg_v2_mg_oam_read32(oam, slot) & 0xFE00FF00ul) | k_oam_xy[idx];
            w &= 0xC1FFFCFFul;
            tcg_v2_mg_oam_write32(oam, slot, w);
        }
        m->timer = 0l;
        m->sub_state += 1l;
    } else if (m->sub_state == 1l || m->sub_state == 3l || m->sub_state == 5l) {
        u32 idx = (u32)((m->sub_state - 1l) >> 1);
        s32 old_t = m->timer;
        m->timer = old_t + 1l;
        if (old_t == 7l || old_t == 23l) {
            if (pal != 0) {
                pal[k_pal_off[idx] + 0ul] = k_pal_bright[idx][0];
                pal[k_pal_off[idx] + 1ul] = k_pal_bright[idx][1];
                pal[k_pal_off[idx] + 2ul] = k_pal_bright[idx][2];
            }
        } else if (old_t == 15l || old_t == 31l) {
            if (pal != 0) {
                pal[k_pal_off[idx] + 0ul] = k_pal_dim[idx][0];
                pal[k_pal_off[idx] + 1ul] = k_pal_dim[idx][1];
                pal[k_pal_off[idx] + 2ul] = k_pal_dim[idx][2];
            }
        } else if (old_t == 47l) {
            if (m->sub_state < 5l) {
                m->sub_state += 1l;
            } else {
                if (oam != 0) {
                    oam[3ul * 4ul] = (u16)(oam[3ul * 4ul] | 0x0200u);
                    oam[4ul * 4ul] = (u16)(oam[4ul * 4ul] | 0x0200u);
                    oam[5ul * 4ul] = (u16)(oam[5ul * 4ul] | 0x0200u);
                }
                m->phase = 3l;
            }
        }
    }
}

static void match_phase3_deal(
    TcgMgState *mg,
    TcgCoreState *core,
    const TcgMgHw *hw
)
{
    TcgMatchState *m = &mg->u.match;
    tcg_v2_match_board_deal(mg, &core->rng_state, (hw != 0) ? hw->oam : 0);
    m->phase = 4l;
    m->can_pause = 0;
    m->sub_state = 0l;
}

static void match_phase4_flip_rings(
    TcgMgState *mg,
    TcgCoreState *core,
    const TcgMgHw *hw
)
{
    TcgMatchState *m = &mg->u.match;
    u16 *oam = (hw != 0) ? hw->oam : 0;
    (void)core;

    if (m->sub_state == 1l || m->sub_state == 3l || m->sub_state == 5l) {
#ifdef TCG_NGPC_GAMEPLAY_EXT
        const s8 (*coords)[2] = k_ngpc_match_ring_inner;
        u32 count = 1ul;
        s32 flip_f = 29l - m->timer;
        u32 i;

        if (m->sub_state == 5l) {
            coords = k_ngpc_match_ring_outer;
            count = 16ul;
        } else if (m->sub_state == 3l) {
            coords = k_ngpc_match_ring_mid;
            count = 8ul;
        }
#else
        const s8 (*coords)[2] = k_eu_match_ring_inner;
        u32 count = 2ul;
        s32 flip_f = 29l - m->timer;
        u32 i;

        if (m->sub_state == 5l) {
            coords = k_eu_match_ring_outer;
            count = 18ul;
        } else if (m->sub_state == 3l) {
            coords = k_eu_match_ring_mid;
            count = 10ul;
        }
#endif
        for (i = 0ul; i < count; ++i) {
            s32 card = (s32)match_board_get(m, (s32)coords[i][1], (s32)coords[i][0]);
            if (card >= 0l) {
                tcg_v2_match_card_set_flip(card, flip_f, oam);
            }
        }
        m->timer += 1l;
        if (m->timer == 30l) {
            m->timer = 0l;
            m->sub_state += 1l;
            if (m->sub_state == 6l) {
                m->phase = 5l;
                m->sub_state = 0l;
            }
        }
    } else {
        m->timer += 1l;
        if (m->timer == 60l) {
            m->timer = 0l;
            m->sub_state += 1l;
        }
    }
}

static void match_phase5_chao_peek(TcgMgState *mg, u16 *oam)
{
    TcgMatchState *m = &mg->u.match;
    s32 t = m->timer;

    switch (t) {
    case 0:
        m4aSongNumStart(0x11u);
        tcg_v2_mg_chao_set_body_tile(mg, 0x51l, oam);
        break;
    case 20:
        tcg_v2_mg_chao_set_body_tile(mg, 0x5Al, oam);
        break;
    case 40:
        tcg_v2_mg_chao_set_body_tile(mg, 0x63l, oam);
        tcg_v2_mg_chao_set_ball_tile(mg, 0x6Dl, oam);
        break;
    case 60:
    case 80:
    case 100:
    case 120:
        tcg_v2_mg_chao_set_ball_tile(mg, 0x6Dl, oam);
        break;
    case 50:
    case 70:
    case 90:
    case 110:
    case 130:
        tcg_v2_mg_chao_set_ball_tile(mg, 0x6Eu, oam);
        break;
    case 150:
        tcg_v2_mg_chao_set_body_tile(mg, 0x36l, oam);
        tcg_v2_mg_chao_set_ball_tile(mg, 0x6Cu, oam);
        break;
    case 190:
        m->chao_peek_state = 2;
        break;
    default:
        break;
    }

    if ((s32)m->push_card >= 0l) {
        if ((u32)(m->timer - 10l) <= 29ul) {
            tcg_v2_match_card_set_flip((s32)m->push_card, m->timer - 10l, oam);
        }
        if ((u32)(m->timer - 150l) <= 29ul) {
            tcg_v2_match_card_set_flip((s32)m->push_card, 179l - m->timer, oam);
        }
    }
    m->timer += 1l;
}

static void match_phase5_chao_walk(
    TcgMgState *mg,
    TcgCoreState *core,
    const TcgMgHw *hw
)
{
    TcgMatchState *m = &mg->u.match;
    u16 *oam = (hw != 0) ? hw->oam : 0;
    s32 px;
    s32 py;
    s32 body_tile;
    s32 anim;

    if (m->sub_state == 0l) {
        tcg_v2_match_chao_init(mg, &core->rng_state, oam);
        m->can_pause = 1;
        m->sub_state = 1l;
        m->timer = 0l;
    }

    if ((s32)m->chao_peek_state == 1l) {
        match_phase5_chao_peek(mg, oam);
        return;
    }

    m->chao_step_px = (s16)(m->chao_step_px - 1);
    if (m->sub_state == 2l) {
#ifdef TCG_NGPC_GAMEPLAY_EXT
        if ((s32)m->chao_x <= -24l || (s32)m->chao_x >= 160l ||
            (s32)m->chao_y <= -24l || (s32)m->chao_y >= 160l) {
#else
        if ((u16)((u16)m->chao_x + 0x1Fu) > 0xDEu ||
            (s32)m->chao_y <= -32l ||
            (s32)m->chao_y > 0x9Fl) {
#endif
            tcg_v2_mg_chao_hide(mg, oam);
            m->phase = 6l;
            m->turn_state = 0l;
            tcg_v2_match_cursor_init(mg, oam);
            m->mistakes = 0;
            m->pairs_found = 0;
            m->can_pause = 1;
#ifdef TCG_NGPC_GAMEPLAY_EXT
            return;
#endif
        }
    } else {
        if (m->chao_step_px == 0) {
            m->chao_moves_left = (s8)(m->chao_moves_left - 1);
            if (m->chao_moves_left == 0) {
                m->sub_state = 2l;
            } else {
                m->chao_steps_left = (s8)(m->chao_steps_left - 1);
                if (m->chao_steps_left == 0) {
                    tcg_v2_match_chao_turn(mg, &core->rng_state, oam);
                }
                if (m->chao_dir == 0l) {
                    m->chao_row = (s8)(m->chao_row - 1);
                } else if (m->chao_dir == 1l) {
                    m->chao_row = (s8)(m->chao_row + 1);
                } else if (m->chao_dir == 2l) {
                    m->chao_col = (s8)(m->chao_col - 1);
                } else if (m->chao_dir == 3l) {
                    m->chao_col = (s8)(m->chao_col + 1);
                }
                m->chao_step_px = 32;
            }
        }
        if ((s32)m->chao_step_px == 20l) {
            s32 cc = (s32)m->chao_col;
            s32 rr = (s32)m->chao_row;
            s32 card = (s32)match_board_get(m, rr, cc);
            if (card >= 0l) {
                s32 rval = (s32)(s16)tcg_v2_rng_next(&core->rng_state);
                if (rval <= 0x5FFFl) {
                    s32 nc = cc;
                    s32 nr = rr;
                    if (m->chao_dir == 0l) {
                        nr = rr - 1l;
                    } else if (m->chao_dir == 1l) {
                        nr = rr + 1l;
                    } else if (m->chao_dir == 2l) {
                        nc = cc - 1l;
                    } else if (m->chao_dir == 3l) {
                        nc = cc + 1l;
                    }
                    if ((u32)nr <= 4ul && nc >= 0l && nc <= (s32)TCG_MATCH_MAX_COL &&
                        (s32)match_board_get(m, nr, nc) < 0l) {
                        m->push_card = (s8)card;
                        m->push_x = (s16)(cc << 5);
                        m->push_y = (s16)(rr << 5);
                        m->push_timer = 32;
                        m->push_dir = m->chao_dir;
                        match_board_set(m, nr, nc, (s8)card);
                        match_board_set(m, rr, cc, -1);
                    }
                }
            }
        }
    }

    if ((m->chao_step_px & 0x0F) == 0) {
        m4aSongNumStart(15u);
    }

    px = ((s32)m->chao_col << 5) + 4l;
    py = ((s32)m->chao_row << 5) + 4l;
    if (m->chao_dir == 1l) {
        py -= (s32)m->chao_step_px;
        body_tile = 0l;
    } else if (m->chao_dir == 2l) {
        px += (s32)m->chao_step_px;
        body_tile = 0x36l;
    } else if (m->chao_dir == 3l) {
        px -= (s32)m->chao_step_px;
        body_tile = 0x36l;
    } else {
        py += (s32)m->chao_step_px;
        body_tile = 0x1Bl;
    }

    anim = ((s32)m->chao_anim_cnt >> 3) & 3l;
    if (anim == 1l) {
        body_tile += 9l;
    } else if (anim == 3l) {
        body_tile += 18l;
    }
    tcg_v2_mg_chao_set_body_tile(mg, body_tile, oam);
    tcg_v2_mg_chao_set_pos(mg, px, py, oam);
    m->chao_anim_cnt = (s8)(m->chao_anim_cnt + 1);
    m->chao_x = (s16)px;
    m->chao_y = (s16)py;

    if ((s32)m->push_card >= 0l) {
        if (m->push_dir == 0l) {
            m->push_y = (s16)(m->push_y - 1);
        } else if (m->push_dir == 1l) {
            m->push_y = (s16)(m->push_y + 1);
        } else if (m->push_dir == 2l) {
            m->push_x = (s16)(m->push_x - 1);
        } else if (m->push_dir == 3l) {
            m->push_x = (s16)(m->push_x + 1);
        }
        tcg_v2_match_card_set_pos((s32)m->push_card, (s32)m->push_x, (s32)m->push_y, oam);
        m->push_timer = (s8)(m->push_timer - 1);
        if (m->push_timer == 0) {
            m->push_card = -1;
            m->timer = 0l;
        }
    }

    if ((core->input.new_pressed & (TCG_BTN_A | TCG_BTN_B)) != 0u &&
        (u32)(m->chao_dir - 2l) <= 1ul &&
        (s32)m->chao_peek_state == 0l) {
        m->chao_peek_state = 1;
        m->timer = 0l;
    }
}

static void match_phase6_player_turn(
    TcgMgState *mg,
    TcgCoreState *core,
    const TcgMgHw *hw
)
{
    TcgMatchState *m = &mg->u.match;
    const TcgInputState *in = &core->input;
    u16 *oam = (hw != 0) ? hw->oam : 0;
    u8 *vram = (hw != 0) ? hw->vram : 0;

    switch (m->turn_state) {
    case 0:
    case 1:
        if ((in->new_pressed & TCG_BTN_UP) != 0u) {
            m->cursor_row = (s8)(m->cursor_row - 1);
            if ((s32)m->cursor_row < 0l) {
                m->cursor_row = 4;
            }
            m4aSongNumStart(11u);
        }
        if ((in->new_pressed & TCG_BTN_DOWN) != 0u) {
            m->cursor_row = (s8)(m->cursor_row + 1);
            if ((s32)m->cursor_row > 4l) {
                m->cursor_row = 0;
            }
            m4aSongNumStart(11u);
        }
        if ((in->new_pressed & TCG_BTN_LEFT) != 0u) {
            m->cursor_col = (s8)(m->cursor_col - 1);
            if ((s32)m->cursor_col < 0l) {
                m->cursor_col = (s8)TCG_MATCH_MAX_COL;
            }
            m4aSongNumStart(11u);
        }
        if ((in->new_pressed & TCG_BTN_RIGHT) != 0u) {
            m->cursor_col = (s8)(m->cursor_col + 1);
            if ((s32)m->cursor_col > (s32)TCG_MATCH_MAX_COL) {
                m->cursor_col = 0;
            }
            m4aSongNumStart(11u);
        }
        if ((in->new_pressed & TCG_BTN_A) != 0u) {
            s32 card = (s32)match_board_get(m, (s32)m->cursor_row, (s32)m->cursor_col);
            if (card >= 0l) {
                if (m->turn_state == 0l) {
                    m->picks[0].card_id = (s8)card;
                    m->picks[0].flip_frame = 0;
                    m->picks[0].col = m->cursor_col;
                    m->picks[0].row = m->cursor_row;
                    m->turn_state = 1l;
                    m4aSongNumStart(0x1Du);
                } else if (card != (s32)m->picks[0].card_id) {
                    m->picks[1].card_id = (s8)card;
                    m->picks[1].flip_frame = 0;
                    m->picks[1].col = m->cursor_col;
                    m->picks[1].row = m->cursor_row;
                    m->turn_state = 2l;
                    m4aSongNumStart(0x1Du);
                }
            }
        }
        break;

    case 2:
        if ((s32)m->picks[1].flip_frame == 30l) {
            match_cursor_hide(oam);
            if (((s32)m->picks[0].card_id >> 1) == ((s32)m->picks[1].card_id >> 1)) {
                m->turn_state = 5l;
                m4aSongNumStart(0x1Bu);
            } else {
                m->turn_state = 3l;
                m4aSongNumStart(0x1Cu);
            }
            m->timer = 0l;
        }
        break;

    case 3:
        if (m->timer == 0l) {
            match_cursor_hide(oam);
            tcg_v2_match_draw_heart((s32)m->mistakes, 1l, vram);
        } else if (m->timer == 40l || m->timer == 80l) {
            tcg_v2_match_draw_heart((s32)m->mistakes, 1l, vram);
        } else if (m->timer == 20l || m->timer == 60l) {
            tcg_v2_match_draw_heart((s32)m->mistakes, 0l, vram);
        }
        m->timer += 1l;
        if (m->timer == 84l) {
            m->mistakes = (s8)(m->mistakes + 1);
            m->turn_state = 4l;
        }
        break;

    case 4:
        if ((s32)m->picks[0].flip_frame == 0l) {
            if ((s32)m->mistakes == 3l) {
                m->phase = 8l;
                m->sub_state = 0l;
                m->timer = 0l;
            } else {
                match_cursor_show(oam);
                m->turn_state = 0l;
            }
        }
        break;

    case 5: {
        s32 t = m->timer;
        if (t == 0l) {
            u32 i;
            if (oam != 0) {
                oam[31ul * 16ul + 3ul] = 0xFFFFu;
                oam[31ul * 16ul + 7ul] = 0x0000u;
                oam[31ul * 16ul + 11ul] = 0x0000u;
                oam[31ul * 16ul + 15ul] = 0xFFFFu;
            }
            for (i = 0ul; i < 2ul; ++i) {
                TcgMatchPick *pk = &m->picks[i];
                s32 sc = 1l;
                u8 cc = (u8)pk->col;
                s32 rr = (s32)pk->row;
#ifdef TCG_NGPC_GAMEPLAY_EXT
                if (cc >= 1u && cc <= 3u && rr >= 1l && rr <= 3l) {
                    sc = 3l;
                    if (cc == 2u && rr == 2l) {
                        sc = 5l;
                    }
                }
#else
                if ((u8)(cc - 1u) <= 3u && rr > 0l && rr <= 3l) {
                    sc = 3l;
                    if ((u8)(cc - 2u) <= 1u && rr > 1l && rr <= 2l) {
                        sc = 5l;
                    }
                }
#endif
                pk->score = (s8)sc;
                match_board_set(m, rr, (s32)pk->col, -1);
                if (oam != 0) {
                    u32 slot = i + 1ul;
                    u32 attr2_idx = slot * 4ul + 2ul;
                    u32 w;
                    oam[attr2_idx] = (u16)((oam[attr2_idx] & 0xFC00u) |
                                           (u16)((sc << 2) + 0xEBl));
                    w = (tcg_v2_mg_oam_read32(oam, slot) & 0xFE00FF00ul)
                      | (((u32)(((s32)pk->col << 5) + 6l)) << 16)
                      | ((u32)(rr << 5));
                    w = (w & 0xC1FFFCFFul) | 0x3E000100ul;
                    tcg_v2_mg_oam_write32(oam, slot, w);
                }
            }
        } else if (oam != 0) {
            u16 sc = (u16)(4096l / t);
            oam[31ul * 16ul + 3ul] = sc;
            oam[31ul * 16ul + 15ul] = sc;
        }
        m->timer = t + 1l;
        if (m->timer == 17l) {
            if (oam != 0) {
                tcg_v2_mg_oam_write32(oam, 1ul, tcg_v2_mg_oam_read32(oam, 1ul) & 0xC1FFFCFFul);
                tcg_v2_mg_oam_write32(oam, 2ul, tcg_v2_mg_oam_read32(oam, 2ul) & 0xC1FFFCFFul);
            }
            m->timer = 0l;
            m->turn_state = 6l;
        }
        break;
    }

    case 6: {
        s32 frac = (m->timer << 16) / 20l;
        u32 i;
        for (i = 0ul; i < 2ul; ++i) {
            s32 sx = ((s32)m->picks[i].col << 5) + 6l;
            s32 sy = (s32)m->picks[i].row << 5;
            s32 tx = (i == 0ul) ? 0xDAl : 0xC2l;
            s32 cx = sx + (((tx - sx) * frac) >> 16);
            s32 cy = sy + (((0x10l - sy) * frac) >> 16);
            if (oam != 0) {
                u32 slot = i + 1ul;
                u32 w = (tcg_v2_mg_oam_read32(oam, slot) & 0xFE00FF00ul)
                      | (((u32)cx) << 16)
                      | ((u32)cy);
                tcg_v2_mg_oam_write32(oam, slot, w);
            }
        }
        m->timer += 1l;
        if (m->timer == 21l) {
            m->turn_state = 7l;
        }
        break;
    }

    case 7:
        tcg_v2_mg_rings_add(mg, (s32)m->picks[0].score + (s32)m->picks[1].score);
        m->turn_state = 8l;
        m4aSongNumStart(0x18u);
        break;

    case 8:
        m->pairs_found = (s8)(m->pairs_found + 1);
        if ((s32)m->pairs_found == 7l) {
            m->phase = 7l;
            m->sub_state = 0l;
        } else {
            match_cursor_show(oam);
            m->turn_state = 0l;
        }
        break;

    default:
        break;
    }

    if (m->turn_state == 2l) {
        s32 f1 = (s32)m->picks[1].flip_frame;
        if (f1 <= 29l) {
            m->picks[1].flip_frame = (s8)(f1 + 1l);
            tcg_v2_match_card_set_flip((s32)m->picks[1].card_id, f1, oam);
        }
    }
    if (m->turn_state == 1l || m->turn_state == 2l) {
        s32 f0 = (s32)m->picks[0].flip_frame;
        if (f0 <= 29l) {
            m->picks[0].flip_frame = (s8)(f0 + 1l);
            tcg_v2_match_card_set_flip((s32)m->picks[0].card_id, f0, oam);
        }
    } else if (m->turn_state == 4l) {
        u32 i;
        for (i = 0ul; i < 2ul; ++i) {
            m->picks[i].flip_frame = (s8)(m->picks[i].flip_frame - 1);
            if ((s32)m->picks[i].flip_frame >= 0l) {
                tcg_v2_match_card_set_flip(
                    (s32)m->picks[i].card_id,
                    (s32)m->picks[i].flip_frame,
                    oam
                );
            }
        }
    }

    m->cursor_pressed = (s8)((in->held & TCG_BTN_A) != 0u ? 1 : 0);
    tcg_v2_match_cursor_update(mg, oam);
}

static void match_phase7_clear(
    TcgMgState *mg,
    TcgCoreState *core,
    const TcgMgHw *hw
)
{
    TcgMatchState *m = &mg->u.match;
    const TcgInputState *in = &core->input;
    u8 *vram = (hw != 0) ? hw->vram : 0;

    if (m->sub_state == 0l) {
        m->sub_state = 1l;
        m->can_pause = 0;
        tcg_v2_mg_banner_start_clear(mg);
    }

    if (m->sub_state == 1l) {
        if (tcg_v2_mg_banner_update(mg, in, hw) != 0l) {
            m->sub_state = (s32)m->mistakes + 2l;
            m->timer = 0l;
        }
    } else if (m->sub_state >= 2l && m->sub_state <= 4l) {
        s32 old_t = m->timer;
        m->timer = old_t + 1l;
        if (old_t == 0l) {
            s32 bonus;
            m4aSongNumStart(0x18u);
            tcg_v2_match_draw_heart(m->sub_state - 2l, 1l, vram);
            if (m->sub_state == 2l) {
                bonus = 30l;
            } else if (m->sub_state == 3l) {
                bonus = 20l;
            } else {
                bonus = 10l;
            }
            tcg_v2_mg_rings_add_immediate(mg, bonus, vram);
        }
        if (old_t == 40l) {
            m->timer = 0l;
            m->sub_state += 1l;
        }
    } else if (m->sub_state == 5l) {
        tcg_v2_mg_banner_start_wait(mg);
        m->phase = 9l;
    }
}

static void match_phase8_gameover(
    TcgMgState *mg,
    TcgCoreState *core,
    const TcgMgHw *hw
)
{
    TcgMatchState *m = &mg->u.match;
    u16 *oam = (hw != 0) ? hw->oam : 0;
    s32 flip_f;
    s32 r;
    s32 c;

    if (m->sub_state == 0l) {
        m->sub_state = 1l;
        tcg_v2_mg_banner_start_gameover(mg);
        m->can_pause = 0;
    }

    m->timer += 1l;
    if (m->timer == 58l) {
        m->timer = 0l;
    }
    flip_f = (m->timer <= 28l) ? m->timer : (58l - m->timer);
    for (r = 0l; r < 5l; ++r) {
        for (c = 0l; c < (s32)TCG_MATCH_COLS; ++c) {
            s32 card = (s32)match_board_get(m, r, c);
            if (card >= 0l) {
                tcg_v2_match_card_set_flip(card, flip_f, oam);
            }
        }
    }

    if (tcg_v2_mg_banner_update(mg, &core->input, hw) != 0l) {
        tcg_v2_match_exit_to_garden(mg, core);
    }
}

/* Tail pause check and ring drum tick (internal tail label @va 0x0200A58C of 0x020091D4) */
static void match_tail_pause_check(
    TcgMgState *mg,
    const TcgInputState *in,
    const TcgMgHw *hw
)
{
    TcgMatchState *m = &mg->u.match;

    if ((s32)m->can_pause != 0l && (in->new_pressed & TCG_BTN_START) != 0u) {
        m->paused = 1;
        tcg_v2_mg_pause_open(mg, hw);
    }
    tcg_v2_mg_rings_tick(mg, (hw != 0) ? hw->vram : 0);
}

static void match_phase9_exit(
    TcgMgState *mg,
    TcgCoreState *core,
    const TcgMgHw *hw
)
{
    if (tcg_v2_mg_banner_update(mg, &core->input, hw) != 0l) {
        tcg_v2_match_exit_to_garden(mg, core);
    }
}

typedef void (*TcgMatchPhaseFn)(
    TcgMgState *mg,
    TcgCoreState *core,
    const TcgMgHw *hw
);

static const TcgMatchPhaseFn k_match_phase_table[10] = {
    match_phase0_init,
    match_phase1_fade_in,
    match_phase2_zone_intro,
    match_phase3_deal,
    match_phase4_flip_rings,
    match_phase5_chao_walk,
    match_phase6_player_turn,
    match_phase7_clear,
    match_phase8_gameover,
    match_phase9_exit
};

/*
 * Matching minigame main callback (EU 0x020091D4, tail epilogue @va 0x0200A5B2).
 */
void tcg_v2_match_main(
    TcgMgState *mg,
    TcgCoreState *core,
    const TcgMgHw *hw
)
{
    TcgMatchState *m = &mg->u.match;

    if ((s32)m->paused != 0l) {
        s32 res = tcg_v2_mg_pause_update(mg, &core->input, hw);
        if (res == 1l) {
            m->paused = 0;
            m->can_pause = 0;
            m->phase = 9l;
            tcg_v2_mg_banner_start_fade_out(mg);
        } else if (res == 2l) {
            m->paused = 0;
            m4aMPlayAllContinue();
        }
        return;
    }

    if ((u32)m->phase < 10ul) {
        k_match_phase_table[m->phase](mg, core, hw);
    }

    match_tail_pause_check(mg, &core->input, hw);
}
