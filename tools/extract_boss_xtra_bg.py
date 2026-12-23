#!/usr/bin/env python3
"""
Extract the full connected retail Sonic Advance / SonicN Super Egg Robo mech
for Moon Zone (SN_ACT_Z7_2) onto NGPC K2GE SCR1 (0 OAM sprites, Chip 1 f_const2).

Inputs (SHA-256 verified against manifests/canonical_sonicn_v1.0.14.sha256):
  - reference/sonicn/retail_v1.0.14/system/apps/sonicn/sonicn.app
  - reference/sonicn/retail_v1.0.14/system/apps/sonicn/action_char4.bin
  - reference/sonicn/retail_v1.0.14/system/apps/sonicn/action_char8.bin

Outputs:
  - build/gen_assets/boss_xtra_scr1.h
  - build/gen_assets/boss_xtra_scr1.c (placed in Chip 1 f_const2)
  - build/ngpc_preview/boss_xtra_scr1_3x.png
"""

from __future__ import annotations

import math
import pathlib
import struct
import sys
from typing import Dict, List, Sequence, Tuple

from PIL import Image

REPO = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO / "tools"))

import extract_nghz_assets as ex  # noqa: E402
import k2ge_palette_from_gba as kpal  # noqa: E402
import provenance  # noqa: E402


# Retail SA1/SonicN Super Egg Robo body parts composited onto SCR1
# (excludes articulated attacking arms/fists which remain dynamic OAM sprites)
BODY_SPECS = (
    ("head_v0",       665, 0, 0, False),  # SA1_ANIM_BOSS_XTRA_HEAD
    ("torso_f0",      666, 0, 0, True),   # SA1_ANIM_BOSS_XTRA_PALETTE (8bpp BG torso)
    ("hip_v0_fthigh", 667, 0, 0, False),  # SA1_ANIM_BOSS_XTRA_HIP front thigh
    ("hip_v1_bthigh", 667, 1, 0, False),  # SA1_ANIM_BOSS_XTRA_HIP back thigh
    ("hip_v2_ffoot",  667, 2, 0, False),  # SA1_ANIM_BOSS_XTRA_HIP front thruster boot
    ("hip_v3_bfoot",  667, 3, 0, False),  # SA1_ANIM_BOSS_XTRA_HIP back thruster boot
    ("prop_v0_fshin", 668, 0, 0, False),  # SA1_ANIM_BOSS_XTRA_PROPULSION front shin
    ("prop_v1_bshin", 668, 1, 0, False),  # SA1_ANIM_BOSS_XTRA_PROPULSION back shin
    ("bearing_v0",    669, 0, 0, False),  # SA1_ANIM_BOSS_XTRA_BEARING front hip joint
)

# Retail GBA kinematic parent tree and local pixel offsets (boss_xtra_super_egg_robot.c)
PART_PARENT = (0, 0, 0, 2, 3, 4, 5, 0, 7, 8, 9, 10, 0, 12, 13, 0, 15, 16)
PART_OX     = (0, 4, 11, 0, 0, 0, 0, -5, 0, 0, 0, 0, 2, -9, 3, -6, -9, 3)
PART_OY     = (0, -28, -23, 20, 18, 18, 8, -25, 20, 18, 18, 8, 5, 12, 27, 5, 11, 27)


def rgb_dist2(a: Tuple[int, int, int], b: Tuple[int, int, int]) -> int:
    dr = a[0] - b[0]
    dg = a[1] - b[1]
    db = a[2] - b[2]
    return dr * dr + dg * dg + db * db


def get_dim_info(app: bytes, code_off: int, aid: int, var: int = 0, fi: int = 0) -> Tuple[int, int, int, int]:
    def rd_va(va: int, fmt: str):
        return struct.unpack_from(fmt, app, code_off + (va - 0x10000000))

    vtab_va = rd_va(ex.VA_SPR_ANIMS + aid * 4, "<I")[0]
    scr_va = rd_va(vtab_va + var * 4, "<I")[0]
    cmds = rd_va(scr_va, "<48I")
    tile_idx = 0
    pal_id = 0
    frames = []
    i = 0
    while i < 44:
        c = cmds[i]
        if c == 0xFFFFFFFF:
            tile_idx = cmds[i + 1] & 0x7FFFFFFF
            i += 3
        elif c == 0xFFFFFFFE:
            pal_id = cmds[i + 1]
            i += 3
        elif c == 0xFFFFFFFA:
            i += 3
        elif c == 0xFFFFFFFB:
            i += 2
        elif c >= 0xFFFFFFF0:
            break
        else:
            frames.append((tile_idx, pal_id, cmds[i + 1]))
            i += 2
    _t_idx, _p_id, oam_fi = frames[min(fi, len(frames) - 1)]
    dim_tab_va = rd_va(ex.VA_SPR_DIMS + aid * 4, "<I")[0]
    _oam_idx_f, _num_sub, w, h, ox, oy = rd_va(dim_tab_va + oam_fi * 12, "<4H2h")
    return w, h, ox, oy


def lift_dark_outline_k2ge(k: int) -> int:
    """
    Against Moon Zone black space (0x0000), pure-black (0x000) pixels inside the
    mech silhouette would disappear into space. Lift pure 0x000 interior outline
    pixels to a deep dark steel-blue (0x411) so the mech silhouette stays crisp.
    """
    if k == 0x000:
        return 0x411
    return k


def choose_scr1_palettes(
    tile_color_counts: List[List[Tuple[int, int]]],
    max_pals: int = 16,
) -> List[Tuple[int, int, int, int]]:
    """Greedily pick up to 16 K2GE 2bpp palettes minimizing total squared RGB error."""
    freq: Dict[int, int] = {}
    cand_set = set()
    for items in tile_color_counts:
        if not items:
            continue
        counts = dict(items)
        for ck, cnt in items:
            freq[ck] = freq.get(ck, 0) + cnt
        top3 = [c for c, _ in items[:3]]
        while len(top3) < 3:
            top3.append(top3[-1])
        top3.sort(key=kpal.k2ge_luma)
        cand_set.add((0, top3[0], top3[1], top3[2]))
        if len(items) >= 4:
            cand_set.add(kpal.reduce_color_hist_to_3(counts))
            for drop_i in (1, 2):
                alt = [items[j][0] for j in range(4) if j != drop_i]
                alt.sort(key=kpal.k2ge_luma)
                cand_set.add((0, alt[0], alt[1], alt[2]))

    candidates = sorted(cand_set)
    all_k = sorted(freq.keys())
    k_rgb = {k: kpal.k2ge_to_rgb8(k) for k in all_k}

    def tile_err(items: List[Tuple[int, int]], p: Tuple[int, int, int, int]) -> int:
        p1, p2, p3 = k_rgb[p[1]], k_rgb[p[2]], k_rgb[p[3]]
        tot = 0
        for ck, cnt in items:
            c = k_rgb[ck]
            d1 = rgb_dist2(c, p1)
            d2 = rgb_dist2(c, p2)
            d3 = rgb_dist2(c, p3)
            m = d1 if d1 < d2 else d2
            if d3 < m:
                m = d3
            tot += m * cnt
        return tot

    non_empty = [items for items in tile_color_counts if items]
    cand_costs = [[tile_err(items, p) for items in non_empty] for p in candidates]
    n_tiles = len(non_empty)
    best_per_tile = [1 << 60] * n_tiles
    chosen: List[Tuple[int, int, int, int]] = []
    chosen_idx = set()

    for _ in range(min(max_pals, len(candidates))):
        best_ci = -1
        best_tot = 1 << 62
        for ci in range(len(candidates)):
            if ci in chosen_idx:
                continue
            costs = cand_costs[ci]
            tot = 0
            for ti in range(n_tiles):
                c = costs[ti]
                b = best_per_tile[ti]
                tot += c if c < b else b
            if tot < best_tot:
                best_tot = tot
                best_ci = ci
        if best_ci < 0:
            break
        chosen_idx.add(best_ci)
        chosen.append(candidates[best_ci])
        costs = cand_costs[best_ci]
        for ti in range(n_tiles):
            if costs[ti] < best_per_tile[ti]:
                best_per_tile[ti] = costs[ti]

    while len(chosen) < max_pals:
        chosen.append((0, 0x411, 0xBBB, 0xFFF))
    return chosen


def make_hurt_flash_pal(p: Tuple[int, int, int, int]) -> Tuple[int, int, int, int]:
    """Bright high-contrast white/gold hurt-flash variant of a K2GE 2bpp palette."""
    out = [0]
    for ci in (1, 2, 3):
        c = p[ci]
        r = c & 0xF
        g = (c >> 4) & 0xF
        b = (c >> 8) & 0xF
        # Blend strongly toward warm bright white-gold (0x8FF / 0xFFF) while preserving contrast
        r2 = min(15, 11 + (r >> 2))
        g2 = min(15, 10 + (g >> 2))
        b2 = min(15, 6 + (b >> 1))
        if ci == 3:
            r2, g2, b2 = 15, 15, 15
        out.append((b2 << 8) | (g2 << 4) | r2)
    return (out[0], out[1], out[2], out[3])


def encode_tile_words(idx64: Sequence[int]) -> List[int]:
    words = []
    for r in range(8):
        w = 0
        for c in range(8):
            w |= (idx64[r * 8 + c] & 3) << (14 - 2 * c)
        words.append(w)
    return words


def flip_idx64(idx64: Sequence[int], hf: int, vf: int) -> Tuple[int, ...]:
    out = [0] * 64
    for r in range(8):
        sr = (7 - r) if vf else r
        for c in range(8):
            sc = (7 - c) if hf else c
            out[r * 8 + c] = idx64[sr * 8 + sc]
    return tuple(out)


def main() -> int:
    retail_root = REPO / "reference/sonicn/retail_v1.0.14"
    app_p = retail_root / "system/apps/sonicn/sonicn.app"
    chr4_p = retail_root / "system/apps/sonicn/action_char4.bin"
    chr8_p = retail_root / "system/apps/sonicn/action_char8.bin"

    app, sha_app = provenance.verify_and_read(app_p, "sonicn")
    chr4, sha_chr4 = provenance.verify_and_read(chr4_p, "sonicn")
    chr8, sha_chr8 = provenance.verify_and_read(chr8_p, "sonicn")
    code_off = struct.unpack_from("<I", app, 25 * 4)[0]

    decoded = {}
    for name, aid, var, fi, is8 in BODY_SPECS:
        w, h, ox, oy = get_dim_info(app, code_off, aid, var, fi)
        if is8:
            g, pal = ex.decode_sonicn_oam_sprite_8bpp(app, code_off, chr8, aid, var, fi)
        else:
            g, pal = ex.decode_sonicn_oam_sprite(app, code_off, chr4, aid, var, fi)
        decoded[name] = [g, pal, w, h, ox, oy]
    # hip_v3_bfoot inherits the shared Super Egg Robo body palette (pal_id 106)
    decoded["hip_v3_bfoot"][1] = decoded["torso_f0"][1]

    # Standing combat pose (all joint local angles 0: upright torso, grounded legs)
    u76 = [0] * 18
    u70 = [0] * 18
    px = [0.0] * 18
    py = [0.0] * 18
    u70[0] = u76[0]
    for i in range(1, 18):
        pr = PART_PARENT[i]
        ang = (u70[pr] & 0xFFFF) * 2.0 * math.pi / 65536.0
        ca, sa = math.cos(ang), math.sin(ang)
        px[i] = px[pr] + PART_OX[i] * ca - PART_OY[i] * sa
        py[i] = py[pr] + PART_OX[i] * sa + PART_OY[i] * ca
        u70[i] = (u70[pr] + u76[i]) & 0xFFFF

    # Composite onto working canvas storing exact K2GE 12-bit color (-1 = transparent)
    CW, CH = 128, 128
    cx, cy = 64, 60
    canvas: List[List[int]] = [[-1] * CW for _ in range(CH)]

    def blit_part(name: str, x: float, y: float, ang_u16: int) -> None:
        g, pal, w, h, ox, oy = decoded[name]
        ang = (ang_u16 & 0xFFFF) * 2.0 * math.pi / 65536.0
        ca, sa = math.cos(ang), math.sin(ang)
        for dy in range(-64, 65):
            for dx in range(-64, 65):
                sx = dx * ca + dy * sa + ox
                sy = -dx * sa + dy * ca + oy
                ix, iy = int(round(sx)), int(round(sy))
                if 0 <= ix < w and 0 <= iy < h:
                    ci = g[iy][ix]
                    if ci != 0:
                        tx, ty = int(round(x + dx)), int(round(y + dy))
                        if 0 <= tx < CW and 0 <= ty < CH:
                            canvas[ty][tx] = lift_dark_outline_k2ge(pal[ci])

    # Back-to-front retail GBA priority order
    blit_part("hip_v3_bfoot",  cx + px[17], cy + py[17], u70[17])
    blit_part("hip_v1_bthigh", cx + px[15], cy + py[15], u70[15])
    blit_part("prop_v1_bshin", cx + px[16], cy + py[16], u70[16])
    blit_part("head_v0",       cx + px[1],  cy + py[1],  u70[1])
    blit_part("torso_f0",      cx + px[0],  cy + py[0],  u70[0])
    blit_part("hip_v0_fthigh", cx + px[12], cy + py[12], u70[12])
    blit_part("bearing_v0",    cx + px[12], cy + py[12], u70[12])
    blit_part("prop_v0_fshin", cx + px[13], cy + py[13], u70[13])
    blit_part("hip_v2_ffoot",  cx + px[14], cy + py[14], u70[14])

    # Tight bounding box -> pad to 8x8 tile boundaries
    min_x, max_x, min_y, max_y = CW, -1, CH, -1
    for y in range(CH):
        for x in range(CW):
            if canvas[y][x] >= 0:
                if x < min_x: min_x = x
                if x > max_x: max_x = x
                if y < min_y: min_y = y
                if y > max_y: max_y = y

    raw_w = max_x - min_x + 1
    raw_h = max_y - min_y + 1
    map_w = (raw_w + 7) // 8
    map_h = (raw_h + 7) // 8
    pw = map_w * 8
    ph = map_h * 8
    pad_l = (pw - raw_w) // 2
    pad_t = (ph - raw_h) // 2

    grid: List[List[int]] = [[-1] * pw for _ in range(ph)]
    for y in range(raw_h):
        for x in range(raw_w):
            grid[pad_t + y][pad_l + x] = canvas[min_y + y][min_x + x]

    # Torso world anchor (part[0] center) relative to top-left of SCR1 tilemap
    anchor_ox = (cx - min_x) + pad_l
    anchor_oy = (cy - min_y) + pad_t

    # Gather per-tile color histograms and choose up to 16 optimal K2GE palettes
    tile_hists: List[List[Tuple[int, int]]] = []
    for ty in range(map_h):
        for tx in range(map_w):
            cnt: Dict[int, int] = {}
            for r in range(8):
                for c in range(8):
                    k = grid[ty * 8 + r][tx * 8 + c]
                    if k >= 0:
                        cnt[k] = cnt.get(k, 0) + 1
            tile_hists.append(sorted(cnt.items(), key=lambda x: (-x[1], x[0])))

    pals = choose_scr1_palettes(tile_hists, max_pals=16)
    pals_flash = [make_hurt_flash_pal(p) for p in pals]
    pal_rgbs = [[kpal.k2ge_to_rgb8(c) for c in p] for p in pals]

    # Quantize each 8x8 tile to its minimum-error SCR1 palette and deduplicate with H/V flip
    unique_tiles: List[List[int]] = []
    tile_lookup: Dict[Tuple[int, ...], Tuple[int, int, int]] = {}
    map_entries: List[int] = []

    for ty in range(map_h):
        for tx in range(map_w):
            has_px = False
            for r in range(8):
                for c in range(8):
                    if grid[ty * 8 + r][tx * 8 + c] >= 0:
                        has_px = True
                        break
                if has_px:
                    break
            if not has_px:
                map_entries.append(0)
                continue

            best_pi = 0
            best_err = 1 << 60
            best_idx64: List[int] = [0] * 64
            for pi in range(len(pals)):
                prgb = pal_rgbs[pi]
                err = 0
                idx64 = [0] * 64
                for r in range(8):
                    for c in range(8):
                        k = grid[ty * 8 + r][tx * 8 + c]
                        if k < 0:
                            idx64[r * 8 + c] = 0
                        else:
                            crgb = kpal.k2ge_to_rgb8(k)
                            d1 = rgb_dist2(crgb, prgb[1])
                            d2 = rgb_dist2(crgb, prgb[2])
                            d3 = rgb_dist2(crgb, prgb[3])
                            if d1 <= d2 and d1 <= d3:
                                idx64[r * 8 + c] = 1
                                err += d1
                            elif d2 <= d3:
                                idx64[r * 8 + c] = 2
                                err += d2
                            else:
                                idx64[r * 8 + c] = 3
                                err += d3
                if err < best_err:
                    best_err = err
                    best_pi = pi
                    best_idx64 = idx64

            key = tuple(best_idx64)
            if key in tile_lookup:
                tid, hf, vf = tile_lookup[key]
            else:
                tid = len(unique_tiles) + 1  # Slot 0 is transparent blank tile
                unique_tiles.append(encode_tile_words(best_idx64))
                hf, vf = 0, 0
                for f_v in (0, 1):
                    for f_h in (0, 1):
                        fk = flip_idx64(best_idx64, f_h, f_v)
                        if fk not in tile_lookup:
                            tile_lookup[fk] = (tid, f_h, f_v)

            # K2GE SCR_ENTRY(tile, pal, hflip, vflip)
            entry = (tid & 0x1FF) | ((best_pi & 0xF) << 9) | ((vf & 1) << 14) | ((hf & 1) << 15)
            map_entries.append(entry)

    tile_count = len(unique_tiles)
    assert tile_count <= 255, f"SCR1 tile count {tile_count} exceeds 255 VRAM slots!"

    # Emit build/gen_assets/boss_xtra_scr1.{h,c}
    out_dir = REPO / "build/gen_assets"
    out_dir.mkdir(parents=True, exist_ok=True)
    h_path = out_dir / "boss_xtra_scr1.h"
    c_path = out_dir / "boss_xtra_scr1.c"

    sources = [
        (app_p, sha_app),
        (chr4_p, sha_chr4),
        (chr8_p, sha_chr8),
    ]
    prov = provenance.format_header(
        "tools/extract_boss_xtra_bg.py",
        sources,
        notes=[f"Moon Zone Giant Super Egg Robo SCR1 ({pw}x{ph} px, {tile_count} tiles, 16 pals, Chip 1 f_const2)"],
    )

    h_text = f"""{prov}
#ifndef SN_BOSS_XTRA_SCR1_H
#define SN_BOSS_XTRA_SCR1_H

#include "../../src/core/sn_types.h"

#define BOSS_XTRA_SCR1_MAP_W      {map_w}u
#define BOSS_XTRA_SCR1_MAP_H      {map_h}u
#define BOSS_XTRA_SCR1_PX_W       {pw}
#define BOSS_XTRA_SCR1_PX_H       {ph}
#define BOSS_XTRA_SCR1_OX         {anchor_ox}
#define BOSS_XTRA_SCR1_OY         {anchor_oy}
#define BOSS_XTRA_SCR1_TILE_COUNT {tile_count}u
#define BOSS_XTRA_SCR1_PAL_WORDS  64u

extern const sn_u16 g_boss_xtra_scr1_pals[64];
extern const sn_u16 g_boss_xtra_scr1_pals_flash[64];
extern const sn_u16 g_boss_xtra_scr1_tiles[{tile_count * 8}u];
extern const sn_u16 g_boss_xtra_scr1_map[{map_w * map_h}u];

#endif /* SN_BOSS_XTRA_SCR1_H */
"""

    def fmt_u16_array(vals: Sequence[int], cols: int = 8) -> str:
        lines = []
        for i in range(0, len(vals), cols):
            chunk = vals[i : i + cols]
            lines.append("    " + ", ".join(f"0x{v:04X}u" for v in chunk) + ",")
        return "\n".join(lines)

    flat_pals = [c for p in pals for c in p]
    flat_flash = [c for p in pals_flash for c in p]
    flat_tiles = [w for t in unique_tiles for w in t]

    c_text = f"""{prov}
#include "boss_xtra_scr1.h"

/* Place Moon Zone giant boss SCR1 art in Chip 1 (CS1) to preserve Chip 0 headroom. */
#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
#pragma section const f_const2
#endif

const sn_u16 g_boss_xtra_scr1_pals[64] = {{
{fmt_u16_array(flat_pals, 8)}
}};

const sn_u16 g_boss_xtra_scr1_pals_flash[64] = {{
{fmt_u16_array(flat_flash, 8)}
}};

const sn_u16 g_boss_xtra_scr1_tiles[{tile_count * 8}u] = {{
{fmt_u16_array(flat_tiles, 8)}
}};

const sn_u16 g_boss_xtra_scr1_map[{map_w * map_h}u] = {{
{fmt_u16_array(map_entries, map_w)}
}};

#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
#pragma section const f_const
#endif
"""

    h_path.write_text(h_text, encoding="utf-8", newline="\n")
    c_path.write_text(c_text, encoding="utf-8", newline="\n")

    # Render K2GE-accurate 3x preview (normal over Moon Zone Earth+lunar floor | hurt flash)
    prev_dir = REPO / "build/ngpc_preview"
    prev_dir.mkdir(parents=True, exist_ok=True)
    bg_path = prev_dir / "parallax_z7_moon_wrap2x_3x.png"
    panel_w, panel_h = 160, 120
    sheet = Image.new("RGB", (panel_w * 2, panel_h), (0, 0, 0))

    if bg_path.exists():
        bg_3x = Image.open(bg_path).convert("RGB")
        bg_1x = bg_3x.resize((bg_3x.width // 3, bg_3x.height // 3), Image.NEAREST)
        crop = bg_1x.crop((24, 0, 24 + panel_w, panel_h))
        sheet.paste(crop, (0, 0))
        sheet.paste(crop, (panel_w, 0))

    def draw_boss_scr1(dst: Image.Image, ox_scr: int, oy_scr: int, pal_set: List[Tuple[int, int, int, int]]) -> None:
        for ty in range(map_h):
            for tx in range(map_w):
                e = map_entries[ty * map_w + tx]
                tid = e & 0x1FF
                if tid == 0:
                    continue
                pi = (e >> 9) & 0xF
                vf = (e >> 14) & 1
                hf = (e >> 15) & 1
                twords = unique_tiles[tid - 1]
                for r in range(8):
                    sr = (7 - r) if vf else r
                    w = twords[sr]
                    for c in range(8):
                        sc = (7 - c) if hf else c
                        ci = (w >> (14 - 2 * sc)) & 3
                        if ci == 0:
                            continue
                        px_x = ox_scr + tx * 8 + c
                        px_y = oy_scr + ty * 8 + r
                        if 0 <= px_x < dst.width and 0 <= px_y < dst.height:
                            dst.putpixel((px_x, px_y), kpal.k2ge_to_rgb8(pal_set[pi][ci]))

    draw_boss_scr1(sheet, 82, 4, pals)
    draw_boss_scr1(sheet, panel_w + 82, 4, pals_flash)
    prev_out = prev_dir / "boss_xtra_scr1_3x.png"
    sheet.resize((panel_w * 6, panel_h * 3), Image.NEAREST).save(prev_out)

    total_bytes = (64 + 64 + tile_count * 8 + map_w * map_h) * 2
    print(
        f"[extract_boss_xtra_bg] OK: {pw}x{ph} px ({map_w}x{map_h} tiles), "
        f"{tile_count}/255 unique SCR1 tiles, anchor=({anchor_ox},{anchor_oy}), "
        f"Chip1 size={total_bytes} B -> {prev_out}"
    )
    try:
        import sprite_studio
        sprite_studio.apply_saved_overrides(("boss_xtra",))
    except Exception as exc:
        print(f"[extract_boss_xtra_bg] Warning: sprite_studio override pass skipped: {exc}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
