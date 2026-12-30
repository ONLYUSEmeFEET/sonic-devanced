/*
 * tcg_mg_shared.c - Lifted EU shared minigame routines (0x02008078-0x020088B8).
 *
 * Sole ground truth: build/oracle/sa1eu_tcg.gba (EU Sonic Advance TCG).
 * Strict C89 (-std=c89 -pedantic -Wall -Wextra -Werror).
 */
#include "tcg_mg_shared.h"
#include "tcg_task.h"

/* Compact global minigame state (union of Matching and RPS, ~236 B) */
TcgMgState g_tcg_mg;

/* Verbatim EU card-flip scale LUT (EU 0x02011CC8, 65 x u16) */
const u16 k_tcg_mg_flip_scale[65] = {
    0x0100u, 0x0100u, 0x0100u, 0x0100u, 0x0101u, 0x0101u, 0x0102u, 0x0103u,
    0x0105u, 0x0106u, 0x0107u, 0x0109u, 0x010Bu, 0x010Du, 0x010Fu, 0x0112u,
    0x0115u, 0x0118u, 0x011Bu, 0x011Eu, 0x0122u, 0x0126u, 0x012Au, 0x012Fu,
    0x0133u, 0x0139u, 0x013Eu, 0x0144u, 0x014Bu, 0x0152u, 0x0159u, 0x0161u,
    0x016Au, 0x0173u, 0x017Du, 0x0187u, 0x0193u, 0x01A0u, 0x01ADu, 0x01BCu,
    0x01CCu, 0x01DEu, 0x01F1u, 0x0207u, 0x021Fu, 0x0239u, 0x0256u, 0x0277u,
    0x029Cu, 0x02C7u, 0x02F7u, 0x0330u, 0x0371u, 0x03BFu, 0x041Du, 0x0490u,
    0x0520u, 0x05D9u, 0x06D0u, 0x082Bu, 0x0A33u, 0x0D97u, 0x1461u, 0x28BFu,
    0x7FFFu
};

/* Verbatim EU cosine quadrant table (EU 0x02011D4A, 65 x s16) */
static const s16 k_eu_cos_quad[65] = {
    16384, 16379, 16364, 16339, 16305, 16260, 16206, 16142,
    16069, 15985, 15892, 15790, 15678, 15557, 15426, 15286,
    15136, 14978, 14810, 14634, 14449, 14255, 14053, 13842,
    13622, 13395, 13159, 12916, 12665, 12406, 12139, 11866,
    11585, 11297, 11002, 10701, 10393, 10079,  9759,  9434,
     9102,  8765,  8423,  8075,  7723,  7366,  7005,  6639,
     6269,  5896,  5519,  5139,  4756,  4369,  3980,  3589,
     3196,  2801,  2404,  2005,  1605,  1205,   803,   402,
        0
};

/* Verbatim EU drum digit 4bpp tile strips (EU 0x02011DCC, 528 bytes) */
static const u8 k_eu_drum_digits[528] = {
    0x00u, 0x50u, 0x55u, 0x05u, 0x00u, 0x55u, 0x77u, 0x55u,
    0x00u, 0x75u, 0x55u, 0x57u, 0x00u, 0x75u, 0x55u, 0x57u,
    0x00u, 0x75u, 0x55u, 0x57u, 0x00u, 0x75u, 0x55u, 0x57u,
    0x00u, 0x75u, 0x55u, 0x57u, 0x00u, 0x75u, 0x55u, 0x57u,
    0x00u, 0x75u, 0x55u, 0x57u, 0x00u, 0x55u, 0x77u, 0x55u,
    0x00u, 0x50u, 0x55u, 0x05u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x00u, 0x55u, 0x05u, 0x00u, 0x50u, 0x75u, 0x05u,
    0x00u, 0x50u, 0x77u, 0x05u, 0x00u, 0x50u, 0x77u, 0x05u,
    0x00u, 0x50u, 0x75u, 0x05u, 0x00u, 0x00u, 0x75u, 0x05u,
    0x00u, 0x00u, 0x75u, 0x05u, 0x00u, 0x00u, 0x75u, 0x05u,
    0x00u, 0x00u, 0x75u, 0x05u, 0x00u, 0x00u, 0x75u, 0x05u,
    0x00u, 0x00u, 0x55u, 0x05u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x55u, 0x55u, 0x05u, 0x00u, 0x75u, 0x77u, 0x55u,
    0x00u, 0x55u, 0x55u, 0x57u, 0x00u, 0x00u, 0x50u, 0x57u,
    0x00u, 0x50u, 0x55u, 0x57u, 0x00u, 0x55u, 0x77u, 0x55u,
    0x00u, 0x75u, 0x55u, 0x05u, 0x00u, 0x75u, 0x05u, 0x00u,
    0x00u, 0x75u, 0x55u, 0x55u, 0x00u, 0x75u, 0x77u, 0x57u,
    0x00u, 0x55u, 0x55u, 0x55u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x55u, 0x55u, 0x05u, 0x00u, 0x75u, 0x77u, 0x55u,
    0x00u, 0x55u, 0x55u, 0x57u, 0x00u, 0x00u, 0x50u, 0x57u,
    0x00u, 0x50u, 0x55u, 0x57u, 0x00u, 0x50u, 0x77u, 0x55u,
    0x00u, 0x50u, 0x55u, 0x57u, 0x00u, 0x00u, 0x50u, 0x57u,
    0x00u, 0x55u, 0x55u, 0x57u, 0x00u, 0x75u, 0x77u, 0x55u,
    0x00u, 0x55u, 0x55u, 0x05u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x55u, 0x05u, 0x00u, 0x00u, 0x75u, 0x55u, 0x05u,
    0x00u, 0x75u, 0x75u, 0x05u, 0x00u, 0x75u, 0x75u, 0x05u,
    0x00u, 0x75u, 0x75u, 0x05u, 0x00u, 0x75u, 0x75u, 0x05u,
    0x00u, 0x75u, 0x75u, 0x55u, 0x00u, 0x75u, 0x77u, 0x57u,
    0x00u, 0x55u, 0x75u, 0x55u, 0x00u, 0x00u, 0x75u, 0x05u,
    0x00u, 0x00u, 0x55u, 0x05u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x55u, 0x55u, 0x05u, 0x00u, 0x75u, 0x77u, 0x05u,
    0x00u, 0x75u, 0x55u, 0x05u, 0x00u, 0x75u, 0x05u, 0x00u,
    0x00u, 0x75u, 0x55u, 0x05u, 0x00u, 0x75u, 0x77u, 0x55u,
    0x00u, 0x55u, 0x55u, 0x57u, 0x00u, 0x00u, 0x50u, 0x57u,
    0x00u, 0x55u, 0x55u, 0x57u, 0x00u, 0x75u, 0x77u, 0x55u,
    0x00u, 0x55u, 0x55u, 0x05u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x50u, 0x55u, 0x55u, 0x00u, 0x55u, 0x77u, 0x57u,
    0x00u, 0x75u, 0x55u, 0x55u, 0x00u, 0x75u, 0x05u, 0x00u,
    0x00u, 0x75u, 0x55u, 0x05u, 0x00u, 0x75u, 0x77u, 0x55u,
    0x00u, 0x75u, 0x55u, 0x57u, 0x00u, 0x75u, 0x55u, 0x57u,
    0x00u, 0x75u, 0x55u, 0x57u, 0x00u, 0x55u, 0x77u, 0x55u,
    0x00u, 0x50u, 0x55u, 0x05u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x55u, 0x55u, 0x55u, 0x00u, 0x75u, 0x77u, 0x57u,
    0x00u, 0x55u, 0x55u, 0x57u, 0x00u, 0x00u, 0x50u, 0x57u,
    0x00u, 0x00u, 0x55u, 0x57u, 0x00u, 0x00u, 0x75u, 0x55u,
    0x00u, 0x00u, 0x75u, 0x05u, 0x00u, 0x00u, 0x75u, 0x05u,
    0x00u, 0x00u, 0x75u, 0x05u, 0x00u, 0x00u, 0x75u, 0x05u,
    0x00u, 0x00u, 0x55u, 0x05u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x50u, 0x55u, 0x05u, 0x00u, 0x55u, 0x77u, 0x55u,
    0x00u, 0x75u, 0x55u, 0x57u, 0x00u, 0x75u, 0x55u, 0x57u,
    0x00u, 0x55u, 0x77u, 0x55u, 0x00u, 0x75u, 0x55u, 0x57u,
    0x00u, 0x75u, 0x55u, 0x57u, 0x00u, 0x75u, 0x55u, 0x57u,
    0x00u, 0x75u, 0x55u, 0x57u, 0x00u, 0x55u, 0x77u, 0x55u,
    0x00u, 0x50u, 0x55u, 0x05u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x50u, 0x55u, 0x05u, 0x00u, 0x55u, 0x77u, 0x55u,
    0x00u, 0x75u, 0x55u, 0x57u, 0x00u, 0x75u, 0x55u, 0x57u,
    0x00u, 0x75u, 0x55u, 0x57u, 0x00u, 0x55u, 0x77u, 0x57u,
    0x00u, 0x50u, 0x55u, 0x57u, 0x00u, 0x00u, 0x50u, 0x57u,
    0x00u, 0x50u, 0x55u, 0x57u, 0x00u, 0x50u, 0x77u, 0x55u,
    0x00u, 0x50u, 0x55u, 0x05u, 0x00u, 0x00u, 0x00u, 0x00u,
    0x00u, 0x50u, 0x55u, 0x05u, 0x00u, 0x55u, 0x77u, 0x55u,
    0x00u, 0x75u, 0x55u, 0x57u, 0x00u, 0x75u, 0x55u, 0x57u,
    0x00u, 0x75u, 0x55u, 0x57u, 0x00u, 0x75u, 0x55u, 0x57u,
    0x00u, 0x75u, 0x55u, 0x57u, 0x00u, 0x75u, 0x55u, 0x57u,
    0x00u, 0x75u, 0x55u, 0x57u, 0x00u, 0x55u, 0x77u, 0x55u,
    0x00u, 0x50u, 0x55u, 0x05u, 0x00u, 0x00u, 0x00u, 0x00u
};

/* ---- Low-level hardware surface accessors ---- */

void tcg_v2_mg_oam_write32(u16 *oam, u32 slot_idx, u32 val)
{
    if (oam != 0 && slot_idx < 128ul) {
        u32 base = slot_idx * 4ul;
        oam[base + 0ul] = (u16)(val & 0xFFFFul);
        oam[base + 1ul] = (u16)((val >> 16) & 0xFFFFul);
    }
}

u32 tcg_v2_mg_oam_read32(const u16 *oam, u32 slot_idx)
{
    if (oam != 0 && slot_idx < 128ul) {
        u32 base = slot_idx * 4ul;
        return (u32)oam[base + 0ul] | ((u32)oam[base + 1ul] << 16);
    }
    return 0ul;
}

void tcg_v2_mg_io_write16(u16 *io, u16 reg_off, u16 val)
{
    if (io == 0) {
        return;
    }
    if (reg_off >= 0x0010u && reg_off <= 0x001Eu) {
        val = (u16)(val & 0x01FFu);
    } else if (reg_off == 0x0050u) {
        val = (u16)(val & 0x3FFFu);
    } else if (reg_off == 0x0052u) {
        val = (u16)(val & 0x1F1Fu);
    } else if (reg_off == 0x0054u) {
        val = (u16)(val & 0x001Fu);
    }
    io[reg_off >> 1] = val;
}

u16 tcg_v2_mg_io_read16(const u16 *io, u16 reg_off)
{
    if (io == 0) {
        return 0u;
    }
    return io[reg_off >> 1];
}

void tcg_v2_mg_vram_write16(u8 *vram, u32 byte_off, u16 val)
{
    if (vram != 0) {
        vram[byte_off + 0ul] = (u8)(val & 0xFFu);
        vram[byte_off + 1ul] = (u8)((val >> 8) & 0xFFu);
    }
}

u16 tcg_v2_mg_vram_read16(const u8 *vram, u32 byte_off)
{
    if (vram == 0) {
        return 0u;
    }
    return (u16)((u16)vram[byte_off + 0ul] | ((u16)vram[byte_off + 1ul] << 8));
}

/* Standard GBA BIOS Type 0x10 LZ77 decompressor */
void tcg_v2_mg_lz77_uncomp(const u8 *src, u8 *dst)
{
    u32 hdr;
    u32 out_len;
    u32 s_pos;
    u32 d_pos;

    if (src == 0 || dst == 0) {
        return;
    }
    hdr = tcg_rd_u32_le(src);
    out_len = hdr >> 8;
    s_pos = 4ul;
    d_pos = 0ul;
    while (d_pos < out_len) {
        u8 flags = src[s_pos++];
        u32 bit;
        for (bit = 0ul; bit < 8ul && d_pos < out_len; ++bit) {
            if ((flags & 0x80u) == 0u) {
                dst[d_pos++] = src[s_pos++];
            } else {
                u8 b1 = src[s_pos++];
                u8 b2 = src[s_pos++];
                u32 len = ((u32)(b1 >> 4) & 0x0Ful) + 3ul;
                u32 disp = ((((u32)b1 & 0x0Ful) << 8) | (u32)b2) + 1ul;
                u32 k;
                for (k = 0ul; k < len && d_pos < out_len; ++k) {
                    u32 src_pos = (u32)(d_pos - disp);
                    dst[d_pos] = dst[src_pos];
                    d_pos++;
                }
            }
            flags = (u8)(flags << 1);
        }
    }
}

/* GBA BIOS SWI 0x09 / 0x0A ArcTan polynomial */
static s16 mg_bios_arctan(s32 i)
{
    s32 a = -((i * i) >> 14);
    s32 b = ((0xA9l * a) >> 14) + 0x390l;
    b = ((b * a) >> 14) + 0x91Cl;
    b = ((b * a) >> 14) + 0xFB6l;
    b = ((b * a) >> 14) + 0x16AAl;
    b = ((b * a) >> 14) + 0x2081l;
    b = ((b * a) >> 14) + 0x3651l;
    b = ((b * a) >> 14) + 0xA2F9l;
    return (s16)((i * b) >> 16);
}

u16 tcg_v2_mg_arctan2(s16 x_in, s16 y_in)
{
    s32 x = (s32)x_in;
    s32 y = (s32)y_in;

    if (y == 0l) {
        return (x >= 0l) ? 0x0000u : 0x8000u;
    }
    if (x == 0l) {
        return (y >= 0l) ? 0x4000u : 0xC000u;
    }
    if (y >= 0l) {
        if (x >= 0l) {
            if (x >= y) {
                return (u16)mg_bios_arctan((y << 14) / x);
            }
        } else if (-x >= y) {
            return (u16)((s32)mg_bios_arctan((y << 14) / x) + 0x8000l);
        }
        return (u16)(0x4000l - (s32)mg_bios_arctan((x << 14) / y));
    }
    if (x <= 0l) {
        if (-x > -y) {
            return (u16)((s32)mg_bios_arctan((y << 14) / x) + 0x8000l);
        }
    } else if (x >= -y) {
        return (u16)((s32)mg_bios_arctan((y << 14) / x) + 0x10000l);
    }
    return (u16)(0xC000l - (s32)mg_bios_arctan((x << 14) / y));
}

/* ---- Lifted EU Shared Functions ---- */

/* @va 0x02008078 @status AB_PASS */
void tcg_v2_mg_sprite_task(TcgCoreState *core, TcgTask *task, u32 *out_fn_va)
{
    if ((core->main.state_flags & 0x02u) != 0u) {
        task->fn = tcg_v2_task_destroy;
        if (out_fn_va != 0) {
            *out_fn_va = 0x02000D91ul;
        }
    }
    tcg_v2_sprite_draw_list_add(core, task->self_idx, 0u);
}

/* @va 0x020080A0 @status AB_PASS */
s16 tcg_v2_mg_cos_scaled(s32 angle, s32 period)
{
    s32 num = (angle << 7) + period;
    s32 den = period << 1;
    s32 idx = (num / den) & 0xFFl;

    if (idx <= 0x3Fl) {
        return k_eu_cos_quad[idx];
    }
    if (idx <= 0x7Fl) {
        return (s16)(-k_eu_cos_quad[idx ^ 0x7Fl]);
    }
    if (idx <= 0xBFl) {
        return (s16)(-k_eu_cos_quad[idx ^ 0x80l]);
    }
    return k_eu_cos_quad[idx ^ 0xFFl];
}

/* @va 0x02008100 @status AB_PASS */
void tcg_v2_mg_draw_drum_digit(s32 vram_tile, s32 digit, s32 scroll, u8 *vram)
{
    u32 src_off;
    u32 dst_off;
    u32 i;

    if (vram == 0) {
        return;
    }
    src_off = (u32)(digit * 48l + scroll * 4l);
    dst_off = 0x0010ul + (u32)(vram_tile << 5);
    /* EU calls CpuSet(src, dst, 0x18) = 24 halfwords = 48 bytes */
    for (i = 0ul; i < 48ul; ++i) {
        vram[dst_off + i] = k_eu_drum_digits[src_off + i];
    }
}

/* @va 0x0200812C @status AB_PASS */
void tcg_v2_mg_rings_render(const TcgMgState *mg, u8 *vram)
{
    s32 val = (s32)mg->ring_shown;
    s32 ones = (s32)(s8)(val % 10l);
    s32 tens = (s32)(s8)(val / 10l);
    s32 tens_scroll = (ones == 9l) ? (s32)mg->ring_scroll : 0l;

    tcg_v2_mg_draw_drum_digit(3l, tens, tens_scroll, vram);
    tcg_v2_mg_draw_drum_digit(1l, ones, (s32)mg->ring_scroll, vram);
}

/* @va 0x02008180 @status AB_PASS */
void tcg_v2_mg_rings_init(TcgMgState *mg, u8 *vram)
{
    mg->ring_target = 0;
    mg->ring_shown = 0;
    mg->ring_delay = 0;
    mg->ring_scroll = 0;
    tcg_v2_mg_rings_render(mg, vram);
}

/* @va 0x020081AC @status AB_PASS */
void tcg_v2_mg_rings_tick(TcgMgState *mg, u8 *vram)
{
    s8 shown = mg->ring_shown;

    if ((s32)shown == (s32)mg->ring_target) {
        return;
    }
    mg->ring_delay = (s8)(mg->ring_delay + 1);
    if ((s32)mg->ring_delay > 1l || (s32)mg->ring_target >= (s32)shown + 6l) {
        mg->ring_delay = 0;
        mg->ring_scroll = (s8)(mg->ring_scroll + 1);
        if ((s32)mg->ring_scroll == 12l) {
            mg->ring_scroll = 0;
            mg->ring_shown = (s8)(shown + 1);
        }
        tcg_v2_mg_rings_render(mg, vram);
    }
}

/* @va 0x02008214 @status AB_PASS */
void tcg_v2_mg_rings_add(TcgMgState *mg, s32 delta)
{
    s8 nv = (s8)((s32)mg->ring_target + delta);
    if ((s32)nv > 99l) {
        nv = 99;
    }
    mg->ring_target = nv;
}

/* @va 0x02008230 @status AB_PASS */
void tcg_v2_mg_rings_add_immediate(TcgMgState *mg, s32 delta, u8 *vram)
{
    tcg_v2_mg_rings_add(mg, delta);
    mg->ring_shown = mg->ring_target;
    mg->ring_scroll = 0;
    tcg_v2_mg_rings_render(mg, vram);
}

/* @va 0x02008258 @status AB_PASS */
void tcg_v2_mg_rings_payout(const TcgMgState *mg, u32 *rings)
{
    u32 total = *rings + (u32)(s32)mg->ring_target;
    if (total > TCG_RING_MAX) {
        total = TCG_RING_MAX;
    }
    *rings = total;
}

/* @va 0x0200827C @status AB_PASS */
void tcg_v2_mg_chao_set_oam_base(TcgMgState *mg, s32 base_slot)
{
    mg->chao_oam_base = base_slot;
}

/* @va 0x02008288 @status AB_PASS */
void tcg_v2_mg_chao_hide(const TcgMgState *mg, u16 *oam)
{
    u32 base;
    u32 i;

    if (oam == 0) {
        return;
    }
    base = (u32)mg->chao_oam_base;
    for (i = 0ul; i < 5ul; ++i) {
        oam[(base + i) * 4ul] = (u16)(oam[(base + i) * 4ul] | 0x0200u);
    }
}

/* @va 0x020082F0 @status AB_PASS */
void tcg_v2_mg_chao_set_flip(TcgMgState *mg, s32 flip, u16 *oam)
{
    u32 base;
    u32 flip_bits;
    u32 i;

    mg->chao_flip = flip;
    if (oam == 0) {
        return;
    }
    base = (u32)mg->chao_oam_base;
    flip_bits = ((u32)flip) << 28;
    for (i = 0ul; i < 5ul; ++i) {
        u32 w = tcg_v2_mg_oam_read32(oam, base + i);
        w = (w & 0xC1FFFCFFul) | flip_bits;
        tcg_v2_mg_oam_write32(oam, base + i, w);
    }
}

/* @va 0x02008370 @status AB_PASS */
void tcg_v2_mg_chao_set_body_tile(TcgMgState *mg, s32 tile, u16 *oam)
{
    static const u16 k_off[4] = { 0u, 4u, 6u, 8u };
    u32 base;
    u32 i;

    mg->chao_body_tile = tile;
    if (oam == 0) {
        return;
    }
    base = (u32)mg->chao_oam_base;
    for (i = 0ul; i < 4ul; ++i) {
        u32 idx = (base + i) * 4ul + 2ul;
        oam[idx] = (u16)((oam[idx] & 0xFC00u) | (u16)((u32)tile + k_off[i]));
    }
}

/* @va 0x020083E8 @status AB_PASS */
void tcg_v2_mg_chao_set_ball_tile(TcgMgState *mg, s32 tile, u16 *oam)
{
    u32 idx;

    mg->chao_ball_tile = tile;
    if (oam == 0) {
        return;
    }
    idx = ((u32)mg->chao_oam_base + 4ul) * 4ul + 2ul;
    oam[idx] = (u16)((oam[idx] & 0xFC00u) | (u16)tile);
}

/* @va 0x02008410 @status AB_PASS */
void tcg_v2_mg_chao_set_pos(const TcgMgState *mg, s32 x, s32 y, u16 *oam)
{
    u32 base;
    u32 x0;
    u32 x1;
    u32 x4;
    u32 y0;
    u32 y2;
    u32 y4;
    u32 w;

    if (oam == 0) {
        return;
    }
    base = (u32)mg->chao_oam_base;
    y0 = (u32)y & 0xFFul;
    y2 = (u32)(y + 16l) & 0xFFul;
    y4 = (u32)(y - 8l) & 0xFFul;

    if (mg->chao_flip != 0l) {
        x0 = (u32)(x + 8l) & 0x1FFul;
        x1 = (u32)x & 0x1FFul;
        x4 = (u32)(x + 4l) & 0x1FFul;
    } else {
        x0 = (u32)x & 0x1FFul;
        x1 = (u32)(x + 16l) & 0x1FFul;
        x4 = (u32)(x + 12l) & 0x1FFul;
    }

    w = (tcg_v2_mg_oam_read32(oam, base + 0ul) & 0xFE00FF00ul) | (x0 << 16) | y0;
    tcg_v2_mg_oam_write32(oam, base + 0ul, w);

    w = (tcg_v2_mg_oam_read32(oam, base + 1ul) & 0xFE00FF00ul) | (x1 << 16) | y0;
    tcg_v2_mg_oam_write32(oam, base + 1ul, w);

    w = (tcg_v2_mg_oam_read32(oam, base + 2ul) & 0xFE00FF00ul) | (x0 << 16) | y2;
    tcg_v2_mg_oam_write32(oam, base + 2ul, w);

    w = (tcg_v2_mg_oam_read32(oam, base + 3ul) & 0xFE00FF00ul) | (x1 << 16) | y2;
    tcg_v2_mg_oam_write32(oam, base + 3ul, w);

    w = (tcg_v2_mg_oam_read32(oam, base + 4ul) & 0xFE00FF00ul) | (x4 << 16) | y4;
    tcg_v2_mg_oam_write32(oam, base + 4ul, w);
}

/* @va 0x020085AC @status AB_PASS */
void tcg_v2_mg_pause_draw_cursor(const TcgMgState *mg, u8 *vram)
{
    s32 cur = (s32)mg->pause_cursor;
    u32 clear_off;
    u32 cur_off;
    u16 tile;
    u16 pal_top;
    u16 pal_bot;
    u32 col_off;
    u32 i;

    if (vram == 0) {
        return;
    }
    /* Clear unselected arrow (0x0600C0C2 - cur * 0x80) */
    clear_off = 0xC0C2ul - (u32)(cur << 7);
    tcg_v2_mg_vram_write16(vram, clear_off, 0x306Fu);
    tcg_v2_mg_vram_write16(vram, clear_off + 2ul, 0x306Fu);
    tcg_v2_mg_vram_write16(vram, clear_off + 0x40ul, 0x306Fu);
    tcg_v2_mg_vram_write16(vram, clear_off + 0x42ul, 0x306Fu);

    /* Draw blinking cursor arrow (0x0600C042 + cur * 0x80) */
    cur_off = 0xC042ul + (u32)(cur << 7);
    tile = ((s32)mg->pause_blink > 29l) ? 0x3074u : 0x3070u;
    tcg_v2_mg_vram_write16(vram, cur_off, tile);
    tcg_v2_mg_vram_write16(vram, cur_off + 2ul, (u16)(tile + 1u));
    tcg_v2_mg_vram_write16(vram, cur_off + 0x40ul, (u16)(tile + 2u));
    tcg_v2_mg_vram_write16(vram, cur_off + 0x42ul, (u16)(tile + 3u));

    /* Highlight selected menu text palette (pal 4 vs pal 3) */
    if (cur == 0l) {
        pal_top = 0x4000u;
        pal_bot = 0x3000u;
    } else {
        pal_top = 0x3000u;
        pal_bot = 0x4000u;
    }
    col_off = 0xC046ul;
    for (i = 0ul; i < 8ul; ++i) {
        u16 v0 = (u16)((tcg_v2_mg_vram_read16(vram, col_off) & 0x0FFFu) | pal_top);
        u16 v1 = (u16)((tcg_v2_mg_vram_read16(vram, col_off + 0x40ul) & 0x0FFFu) | pal_top);
        u16 v2 = (u16)((tcg_v2_mg_vram_read16(vram, col_off + 0x80ul) & 0x0FFFu) | pal_bot);
        u16 v3 = (u16)((tcg_v2_mg_vram_read16(vram, col_off + 0xC0ul) & 0x0FFFu) | pal_bot);
        tcg_v2_mg_vram_write16(vram, col_off, v0);
        tcg_v2_mg_vram_write16(vram, col_off + 0x40ul, v1);
        tcg_v2_mg_vram_write16(vram, col_off + 0x80ul, v2);
        tcg_v2_mg_vram_write16(vram, col_off + 0xC0ul, v3);
        col_off += 2ul;
    }
}

/* @va 0x020086C8 @status AB_PASS */
void tcg_v2_mg_pause_open(TcgMgState *mg, const TcgMgHw *hw)
{
    u32 i;

    if (hw != 0 && hw->vram != 0) {
        /* Clear 2048 bytes at BG0 screenblock 0x0600C000 */
        for (i = 0ul; i < 0x800ul; ++i) {
            hw->vram[0xC000ul + i] = 0u;
        }
        if (hw->load_asset != 0 && hw->wram_tmp != 0) {
            u32 row;
            hw->load_asset(hw->ctx, TCG_MG_ASSET_PAUSE_MAP, hw->wram_tmp);
            for (row = 0ul; row < 6ul; ++row) {
                u32 k;
                for (k = 0ul; k < 24ul; ++k) {
                    hw->vram[0xC000ul + row * 0x40ul + k] =
                        hw->wram_tmp[row * 24ul + k];
                }
            }
        }
    }
    if (hw != 0 && hw->io != 0) {
        u16 dispcnt;
        tcg_v2_mg_io_write16(hw->io, 0x0008u, 0x1800u);
        tcg_v2_mg_io_write16(hw->io, 0x0010u, 0x00C0u);
        tcg_v2_mg_io_write16(hw->io, 0x0012u, 0x00C8u);
        dispcnt = tcg_v2_mg_io_read16(hw->io, 0x0000u);
        tcg_v2_mg_io_write16(hw->io, 0x0000u, (u16)(dispcnt | 0x0100u));
    }

    mg->pause_blink = 0;
    mg->pause_cursor = 0;
    tcg_v2_mg_pause_draw_cursor(mg, (hw != 0) ? hw->vram : 0);
    m4aMPlayAllStop();
    m4aSongNumStart(14u);
}

/* @va 0x02008764 @status AB_PASS */
s32 tcg_v2_mg_pause_update(
    TcgMgState *mg,
    const TcgInputState *in,
    const TcgMgHw *hw
)
{
    s32 result = 0l;
    u8 *vram = (hw != 0) ? hw->vram : 0;

    mg->pause_blink = (s8)(mg->pause_blink + 1);
    if ((s32)mg->pause_blink == 60l) {
        mg->pause_blink = 0;
        tcg_v2_mg_pause_draw_cursor(mg, vram);
    } else if ((s32)mg->pause_blink == 30l) {
        tcg_v2_mg_pause_draw_cursor(mg, vram);
    }

    if ((s32)mg->pause_cursor == 0l) {
        if ((in->new_pressed & TCG_BTN_DOWN) != 0u) {
            mg->pause_cursor = 1;
            tcg_v2_mg_pause_draw_cursor(mg, vram);
            m4aSongNumStart(11u);
        }
    } else {
        if ((in->new_pressed & TCG_BTN_UP) != 0u) {
            mg->pause_cursor = 0;
            tcg_v2_mg_pause_draw_cursor(mg, vram);
            m4aSongNumStart(11u);
        }
    }

    if ((in->new_pressed & (TCG_BTN_A | TCG_BTN_START)) != 0u) {
        m4aSongNumStart(12u);
        if ((s32)mg->pause_cursor == 0l) {
            result = 2l;
        } else {
            result = 1l;
        }
    } else if ((in->new_pressed & TCG_BTN_B) != 0u) {
        m4aSongNumStart(13u);
        result = 2l;
    }

    if (result != 0l && hw != 0 && hw->io != 0) {
        u16 dispcnt = tcg_v2_mg_io_read16(hw->io, 0x0000u);
        tcg_v2_mg_io_write16(hw->io, 0x0000u, (u16)(dispcnt & 0xFEFFu));
    }
    return result;
}

/* @va 0x02008830 @status AB_PASS */
void tcg_v2_mg_banner_start_gameover(TcgMgState *mg)
{
    mg->banner_phase = 2;
    mg->banner_subphase = 0;
}

/* Internal helper (EU 0x02008848): CLEAR banner entry */
void tcg_v2_mg_banner_start_clear(TcgMgState *mg)
{
    mg->banner_phase = 3;
    mg->banner_subphase = 0;
}

/* @va 0x02008860 @status AB_PASS */
void tcg_v2_mg_banner_start_wait(TcgMgState *mg)
{
    mg->banner_phase = 4;
    mg->banner_timer = 0;
}

/* @va 0x02008878 @status AB_PASS */
void tcg_v2_mg_banner_start_fade_in(TcgMgState *mg)
{
    mg->banner_phase = 1;
    mg->banner_timer = 0;
}

/* @va 0x02008890 @status AB_PASS */
void tcg_v2_mg_banner_start_fade_out(TcgMgState *mg)
{
    mg->banner_phase = 5;
    mg->banner_timer = 0;
    m4aMPlayFadeOut(&gMPlayInfo_BGM, 1u);
}

/* Internal helper for banner subphase 0 (BG0 clear + tile strip + IO) */
static void mg_banner_setup_bg0(
    TcgMgState *mg,
    const TcgMgHw *hw,
    u16 start_tile,
    u32 cols,
    u16 hofs,
    u16 vofs,
    u16 song_id
)
{
    u32 i;
    u32 r;
    u32 c;
    u16 tile = start_tile;

    if (hw != 0 && hw->vram != 0) {
        for (i = 0ul; i < 0x800ul; ++i) {
            hw->vram[0xC000ul + i] = 0u;
        }
        for (r = 0ul; r < 3ul; ++r) {
            for (c = 0ul; c < cols; ++c) {
                tcg_v2_mg_vram_write16(
                    hw->vram,
                    0xC000ul + (r << 6) + (c << 1),
                    tile
                );
                tile = (u16)(tile + 1u);
            }
        }
    }
    if (hw != 0 && hw->io != 0) {
        u16 dispcnt;
        tcg_v2_mg_io_write16(hw->io, 0x0008u, 0x1800u);
        tcg_v2_mg_io_write16(hw->io, 0x0010u, hofs);
        tcg_v2_mg_io_write16(hw->io, 0x0012u, vofs);
        dispcnt = tcg_v2_mg_io_read16(hw->io, 0x0000u);
        tcg_v2_mg_io_write16(hw->io, 0x0000u, (u16)(dispcnt | 0x0100u));
    }
    mg->banner_subphase = 1;
    mg->banner_timer = 0;
    m4aSongNumStart(song_id);
}

/* Internal helper for shared banner bounce + white flash (subphases 2 & 3) */
static void mg_banner_bounce_flash(TcgMgState *mg, const TcgMgHw *hw)
{
    u16 *io = (hw != 0) ? hw->io : 0;

    if ((s32)mg->banner_subphase == 2l) {
        tcg_v2_mg_io_write16(io, 0x0012u, (u16)((s32)mg->banner_timer + 0xB8l));
        mg->banner_timer = (s16)(mg->banner_timer + 1);
        if ((s32)mg->banner_timer == 8l) {
            tcg_v2_mg_io_write16(io, 0x0054u, 0u);
            tcg_v2_mg_io_write16(io, 0x0050u, 0x0081u);
            mg->banner_subphase = 3;
            mg->banner_timer = 0;
        }
    } else {
        tcg_v2_mg_io_write16(io, 0x0054u, (u16)mg->banner_timer);
        mg->banner_timer = (s16)(mg->banner_timer + 1);
        if ((s32)mg->banner_timer == 16l) {
            mg->banner_subphase = 4;
        }
    }
}

/* @va 0x020088B8 @status AB_PASS */
s32 tcg_v2_mg_banner_update(
    TcgMgState *mg,
    const TcgInputState *in,
    const TcgMgHw *hw
)
{
    s32 ret = 0l;
    u16 *io = (hw != 0) ? hw->io : 0;
    s32 phase = (s32)mg->banner_phase;

    switch (phase) {
    case 0:
    default:
        ret = 1l;
        break;

    case 1: {
        s32 t = (s32)mg->banner_timer;
        tcg_v2_mg_io_write16(io, 0x0054u, (u16)(16l - t));
        if (t == 16l) {
            tcg_v2_mg_io_write16(io, 0x0050u, 0u);
            ret = 1l;
        }
        if ((s32)mg->banner_timer == 0l) {
            tcg_v2_mg_io_write16(io, 0x0050u, 0x00BFu);
        }
        mg->banner_timer = (s16)(mg->banner_timer + 1);
        break;
    }

    case 2:
        switch ((s32)mg->banner_subphase) {
        case 0:
            mg_banner_setup_bg0(mg, hw, 0x5009u, 20ul, 0x00F0u, 0x0018u, 0x17u);
            break;
        case 1: {
            s32 t = (s32)mg->banner_timer;
            s32 v = 0x118l - ((t * t) / 4l);
            mg->banner_timer = (s16)(t + 1l);
            if (v <= 0xB7l) {
                v = 0xB8l;
                mg->banner_subphase = 2;
                mg->banner_timer = 0;
            }
            tcg_v2_mg_io_write16(io, 0x0012u, (u16)v);
            break;
        }
        case 2:
        case 3:
            mg_banner_bounce_flash(mg, hw);
            break;
        case 4: {
            s32 t = (s32)mg->banner_timer;
            tcg_v2_mg_io_write16(io, 0x0054u, (u16)t);
            t -= 1l;
            mg->banner_timer = (s16)t;
            if (t < 0l) {
                tcg_v2_mg_io_write16(io, 0x0050u, 0u);
                tcg_v2_mg_banner_start_wait(mg);
            }
            break;
        }
        default:
            break;
        }
        break;

    case 3:
        switch ((s32)mg->banner_subphase) {
        case 0:
            mg_banner_setup_bg0(mg, hw, 0x6045u, 13ul, 0x00D0u, 0x0060u, 0x23u);
            break;
        case 1: {
            s32 t = (s32)mg->banner_timer;
            s32 v = ((t * t) / 4l) + 0x60l;
            mg->banner_timer = (s16)(t + 1l);
            if (v > 0xB8l) {
                v = 0xB8l;
                mg->banner_subphase = 2;
                mg->banner_timer = 0;
            }
            tcg_v2_mg_io_write16(io, 0x0012u, (u16)v);
            break;
        }
        case 2:
        case 3:
            mg_banner_bounce_flash(mg, hw);
            break;
        case 4: {
            s32 t = (s32)mg->banner_timer;
            tcg_v2_mg_io_write16(io, 0x0054u, (u16)t);
            t -= 1l;
            mg->banner_timer = (s16)t;
            if (t < 0l) {
                tcg_v2_mg_io_write16(io, 0x0050u, 0u);
                ret = 1l;
            }
            break;
        }
        default:
            break;
        }
        break;

    case 4:
        if ((in->new_pressed & (TCG_BTN_A | TCG_BTN_START)) != 0u) {
            tcg_v2_mg_banner_start_fade_out(mg);
        } else {
            mg->banner_timer = (s16)(mg->banner_timer + 1);
            if ((s32)mg->banner_timer == 180l) {
                tcg_v2_mg_banner_start_fade_out(mg);
            }
        }
        break;

    case 5: {
        s32 t = (s32)mg->banner_timer;
        tcg_v2_mg_io_write16(io, 0x0054u, (u16)t);
        if (t == 16l) {
            ret = 1l;
        }
        if ((s32)mg->banner_timer == 0l) {
            tcg_v2_mg_io_write16(io, 0x0050u, 0x00BFu);
        }
        mg->banner_timer = (s16)(mg->banner_timer + 1);
        break;
    }
    }

    return ret;
}
