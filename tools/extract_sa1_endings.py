#!/usr/bin/env python3
"""
extract_sa1_endings.py - Extract Sonic Advance 1 Normal Ending and True Ending
artwork directly from hash-verified canonical retail files into Chip 1 (f_const2):
  - Sky-to-space descent BG (SA1 Europe ROM 0x6BBC34/0x6BBE34/0x6BE7B4)
  - Multi-size drifting clouds SCR1 layer (SA1_ANIM_SOME_CLOUD_XS..L, aid 790..793)
  - Tornado biplane side view (SA1_ANIM_FINAL_CUTSCENE_TORNADO_SIDE, aid 736 f0..f1)
  - Pilot cockpit faces (SA1_END_CUTSCENE_PILOT_FACE, aid 805 v0 Sonic / v1 Tails)
  - All 4 character falling & Tornado-wing poses (aid 85/88, 184/187, 284/287, 383/386)
  - Space vanishing sparkle (SA1_ANIM_FINAL_CUTSCENE_SPARKLE_B, aid 732 f0..f3)
  - "A few days later" title card (SA1_ANIM_A_FEW_DAYS_LATER_EN, aid 783)
  - Dual-plane SCR1+SCR2 full-screen 160x120 SA1 final illustrations
    (SA1_ANIM_FINAL_CUTSCENE_ART_A v0/v1 and ART_B v0/v1)

Outputs:
  - build/gen_assets/sa1_ending_gfx.h
  - build/gen_assets/sa1_ending_gfx.c (all arrays in Chip 1 f_const2)
  - build/ngpc_preview/sa1_endings_*.png (3x visual inspection sheets)
"""
from __future__ import annotations

import pathlib
import struct
import sys
from typing import Dict, List, Sequence, Tuple

from PIL import Image

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_ROOT / "tools"))

import extract_nghz_assets as ex
import k2ge_art_standard as kstd
import k2ge_palette_from_gba as kpal
import provenance

SA1_EU_ROM = (
    REPO_ROOT
    / "reference"
    / "sonic_advance"
    / "roms"
    / "Sonic Advance (Europe) (En,Ja,Fr,De,Es).gba"
)
SONICN_ROOT = REPO_ROOT / "reference" / "sonicn" / "retail_v1.0.14"
SONICN_APP = SONICN_ROOT / "system" / "apps" / "sonicn" / "sonicn.app"
SONICN_CHR4 = SONICN_ROOT / "system" / "apps" / "sonicn" / "action_char4.bin"

GEN_DIR = REPO_ROOT / "build" / "gen_assets"
PREV_DIR = REPO_ROOT / "build" / "ngpc_preview"

# Verified SA1 Europe (ASOP) ROM offsets for ending sky-to-space descent 8bpp BG
SKY_PAL_OFF = 0x6BBC34
SKY_TILES_OFF = 0x6BBE34
SKY_TILES_CNT = 0x2980 // 64
SKY_MAP_OFF = 0x6BE7B4

CHIP1_PRAGMA_BEGIN = """#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
#pragma section const f_const2
#endif"""

CHIP1_PRAGMA_END = """#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
#pragma section const f_const
#endif"""


def encode_k2ge_tile(idx64: Sequence[int]) -> List[int]:
    words: List[int] = []
    for y in range(8):
        w = 0
        for x in range(8):
            w |= (idx64[y * 8 + x] & 3) << (14 - x * 2)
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


def grid_to_k2ge(grid: List[List[int]], pal16: Sequence[int]) -> List[List[int]]:
    """Map a 4bpp palette-indexed sprite grid directly to a 12-bit K2GE grid (-1 = transparent)."""
    return [
        [(-1 if ci == 0 else pal16[ci]) for ci in row]
        for row in grid
    ]


def crop_tight_k2ge(grid_k: List[List[int]]) -> List[List[int]]:
    h = len(grid_k)
    w = len(grid_k[0]) if h else 0
    min_x, max_x, min_y, max_y = w, -1, h, -1
    for y in range(h):
        row = grid_k[y]
        for x in range(w):
            if row[x] >= 0:
                if x < min_x:
                    min_x = x
                if x > max_x:
                    max_x = x
                if y < min_y:
                    min_y = y
                if y > max_y:
                    max_y = y
    if max_x < min_x:
        return grid_k
    return [row[min_x : max_x + 1] for row in grid_k[min_y : max_y + 1]]


def choose_palettes_greedy(
    tile_color_counts: List[List[Tuple[int, int]]],
    max_pals: int,
    fallback_pal: Tuple[int, int, int, int] = (0, 0x000, 0x777, 0xFFF),
) -> List[Tuple[int, int, int, int]]:
    """Greedily pick up to max_pals 3-color K2GE palettes minimizing 2:4:3 K2GE squared error."""
    freq: Dict[int, int] = {}
    cand_set = set()
    non_empty = [items for items in tile_color_counts if items]
    for items in non_empty:
        counts = dict(items)
        for ck, cnt in items:
            freq[ck] = freq.get(ck, 0) + cnt
        top3 = [c for c, _ in items[:3]]
        while len(top3) < 3:
            top3.append(top3[-1])
        top3.sort(key=kstd.k2ge_luma)
        cand_set.add((0, top3[0], top3[1], top3[2]))
        if len(items) >= 4:
            cand_set.add(kpal.reduce_color_hist_to_3(counts))
            for drop_i in (1, 2):
                alt = [items[j][0] for j in range(4) if j != drop_i]
                alt.sort(key=kstd.k2ge_luma)
                cand_set.add((0, alt[0], alt[1], alt[2]))

    candidates = sorted(cand_set)

    def tile_err(items: List[Tuple[int, int]], p: Tuple[int, int, int, int]) -> int:
        p1, p2, p3 = p[1], p[2], p[3]
        tot = 0
        for ck, cnt in items:
            d1 = kstd.k2ge_dist2(ck, p1)
            d2 = kstd.k2ge_dist2(ck, p2)
            d3 = kstd.k2ge_dist2(ck, p3)
            m = d1 if d1 < d2 else d2
            if d3 < m:
                m = d3
            tot += m * cnt
        return tot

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
        chosen.append(fallback_pal)
    return chosen


def prune_tiles_l2(
    uniq_tiles: List[Tuple[int, ...]],
    cell_map: List[Tuple[int, int, int, int]],
    cell_k2ges: List[List[int]],
    pals: List[Tuple[int, int, int, int]],
    backdrop_k: int,
    max_tiles: int,
) -> Tuple[List[Tuple[int, ...]], List[Tuple[int, int, int, int]]]:
    """Iterative minimum-error tile pruning strictly in 12-bit K2GE 2:4:3 space."""
    n_u = len(uniq_tiles)
    if n_u <= max_tiles:
        return uniq_tiles, cell_map

    use_cnt = [0] * n_u
    tile_pal = [0] * n_u
    for u, pi, _hf, _vf in cell_map:
        if u >= 0:
            use_cnt[u] += 1
            tile_pal[u] = pi

    uniq_k2s = [
        [backdrop_k if ci == 0 else pals[tile_pal[u]][ci] for ci in uniq_tiles[u]]
        for u in range(n_u)
    ]
    dist_mat = [[0] * n_u for _ in range(n_u)]
    for i in range(n_u):
        ri = uniq_k2s[i]
        for j in range(i + 1, n_u):
            d = sum(kstd.k2ge_dist2(a, b) for a, b in zip(ri, uniq_k2s[j]))
            dist_mat[i][j] = d
            dist_mat[j][i] = d

    active = [True] * n_u
    weights = list(use_cnt)
    n_active = n_u
    while n_active > max_tiles:
        best_drop = -1
        best_tgt = -1
        best_cost = 1 << 62
        for i in range(n_u):
            if not active[i]:
                continue
            di = dist_mat[i]
            md = 1 << 60
            mj = -1
            for j in range(n_u):
                if j != i and active[j] and di[j] < md:
                    md = di[j]
                    mj = j
            c = weights[i] * md
            if c < best_cost:
                best_cost = c
                best_drop = i
                best_tgt = mj
        active[best_drop] = False
        weights[best_tgt] += weights[best_drop]
        n_active -= 1

    kept = [i for i in range(n_u) if active[i]]
    old_to_new = {old: ni for ni, old in enumerate(kept)}
    kept_k2s = [uniq_k2s[k] for k in kept]
    kept_pals = [tile_pal[k] for k in kept]

    new_cm: List[Tuple[int, int, int, int]] = []
    for ci, (u, pi, hf, vf) in enumerate(cell_map):
        if u < 0:
            new_cm.append((-1, 0, 0, 0))
        elif u in old_to_new:
            new_cm.append((old_to_new[u], pi, hf, vf))
        else:
            sk2 = cell_k2ges[ci]
            bd = 1 << 60
            be = (0, 0, 0, 0)
            for ni, dk2 in enumerate(kept_k2s):
                d = sum(kstd.k2ge_dist2(a, b) for a, b in zip(sk2, dk2))
                if d < bd:
                    bd = d
                    be = (ni, kept_pals[ni], 0, 0)
            new_cm.append(be)
    return [uniq_tiles[k] for k in kept], new_cm


def extract_sky_bg(rom: bytes) -> Dict[str, object]:
    """Decode SA1 Europe ROM 0x6BBC34 sky-to-space descent BG into 20x32 (160x256) SCR2."""
    pal_raw = struct.unpack_from("<256H", rom, SKY_PAL_OFF)
    pal_k = [kstd.bgr555_to_k2ge(c) for c in pal_raw]

    tm = struct.unpack_from("<2048H", rom, SKY_MAP_OFF)
    # Source is 30 visible cols x 64 rows (240x512); scale strictly in 12-bit K2GE space -> 160x256
    src_k2 = [[0x0000] * 240 for _ in range(512)]
    for ty in range(64):
        for tx in range(30):
            e = tm[ty * 32 + tx]
            tid, hf, vf = e & 0x3FF, (e >> 10) & 1, (e >> 11) & 1
            if tid >= SKY_TILES_CNT:
                continue
            toff = SKY_TILES_OFF + tid * 64
            for y in range(8):
                sy = 7 - y if vf else y
                row = src_k2[ty * 8 + y]
                for x in range(8):
                    sx = 7 - x if hf else x
                    v = rom[toff + sy * 8 + sx]
                    if v != 0:
                        row[tx * 8 + x] = pal_k[v]

    scaled_k2 = kstd.downsample_k2ge_grid_outline_preserving(
        src_k2, 160, 256, transparent_val=-1, dark_luma_thresh=-1
    )
    backdrop_k = 0x0000  # pure space black at top rows

    cell_k2ges: List[List[int]] = []
    tile_counts: List[List[Tuple[int, int]]] = []
    for ty in range(32):
        for tx in range(20):
            tk2 = [scaled_k2[ty * 8 + y][tx * 8 + x] for y in range(8) for x in range(8)]
            cell_k2ges.append(tk2)
            cnts: Dict[int, int] = {}
            for k in tk2:
                if k == backdrop_k:
                    continue
                cnts[k] = cnts.get(k, 0) + 1
            tile_counts.append(sorted(cnts.items(), key=lambda z: (-z[1], z[0])))

    pals = choose_palettes_greedy(tile_counts, 8, (0, 0xF50, 0xFB4, 0xFFF))

    uniq_tiles: List[Tuple[int, ...]] = []
    tile_lut: Dict[Tuple[int, ...], Tuple[int, int, int]] = {}
    cell_map: List[Tuple[int, int, int, int]] = []
    for tk2 in cell_k2ges:
        best_err = 1 << 60
        best_idx = tuple([0] * 64)
        best_pi = 0
        for pi, pal in enumerate(pals):
            err = 0
            idxs = [0] * 64
            for k, ck in enumerate(tk2):
                bi, m = kstd.nearest_k2ge_index(ck, pal, include_bg=True, bg_k2ge=backdrop_k)
                idxs[k] = bi
                err += m
            if err < best_err:
                best_err = err
                best_idx = tuple(idxs)
                best_pi = pi
        if all(v == 0 for v in best_idx):
            cell_map.append((-1, 0, 0, 0))
            continue
        hit = tile_lut.get(best_idx)
        if hit is not None:
            cell_map.append((hit[0], best_pi, hit[1], hit[2]))
        else:
            utid = len(uniq_tiles)
            uniq_tiles.append(best_idx)
            for hf in (0, 1):
                for vf in (0, 1):
                    f = flip_idx64(best_idx, hf, vf)
                    if f not in tile_lut:
                        tile_lut[f] = (utid, hf, vf)
            cell_map.append((utid, best_pi, 0, 0))

    uniq_tiles, cell_map = prune_tiles_l2(
        uniq_tiles, cell_map, cell_k2ges, pals, backdrop_k, 64
    )

    # Emit SCR2 map words using SCR2 palettes 4..11 and VRAM base 1
    scr2_words: List[int] = []
    for u, pi, hf, vf in cell_map:
        if u < 0:
            scr2_words.append(0)
        else:
            tid = 1 + u
            pal = 4 + pi
            scr2_words.append((hf << 15) | (vf << 14) | ((pal & 0xF) << 9) | (tid & 0x1FF))

    tile_words: List[int] = []
    for t in uniq_tiles:
        tile_words.extend(encode_k2ge_tile(t))

    # Render preview image
    backdrop_rgb = kstd.k2ge_to_rgb8(backdrop_k)
    pal_rgbs = [[kstd.k2ge_to_rgb8(c) for c in p] for p in pals]
    prev = Image.new("RGB", (160, 256), backdrop_rgb)
    ppx = prev.load()
    for ty in range(32):
        for tx in range(20):
            u, pi, hf, vf = cell_map[ty * 20 + tx]
            if u < 0:
                continue
            t = flip_idx64(uniq_tiles[u], hf, vf)
            prgb = pal_rgbs[pi]
            for y in range(8):
                for x in range(8):
                    ci = t[y * 8 + x]
                    if ci != 0:
                        ppx[tx * 8 + x, ty * 8 + y] = prgb[ci]

    return {
        "pals": [c for p in pals for c in p],
        "tiles": tile_words,
        "tile_count": len(uniq_tiles),
        "map": scr2_words,
        "preview": prev,
    }


def extract_clouds_scr1(app: bytes, code_off: int, chr4: bytes) -> Dict[str, object]:
    """Compose retail SA1_ANIM_SOME_CLOUD_XS..L (aid 790..793) onto a seamless 32x16 SCR1 layer."""
    cloud_grids: Dict[str, List[List[int]]] = {}
    for name, aid, tw, th in (
        ("xs", 790, 32, 16),
        ("s", 791, 48, 24),
        ("m", 792, 64, 24),
        ("l", 793, 96, 32),
    ):
        g, pal16 = ex.decode_sonicn_oam_sprite(app, code_off, chr4, aid, 0, 0)
        raw_k2 = crop_tight_k2ge(grid_to_k2ge(g, pal16))
        cloud_grids[name] = kstd.downsample_k2ge_grid_outline_preserving(
            raw_k2, tw, th, transparent_val=-1, dark_luma_thresh=-1, op_thresh=0.40
        )

    # Compose 256x128 (32x16 tile) seamless horizontal wrap cloud bank strictly in 12-bit K2GE space
    canvas = [[-1] * 256 for _ in range(128)]
    placements = [
        ("l", 8, 88),
        ("l", 144, 92),
        ("m", 72, 48),
        ("m", 192, 56),
        ("s", 16, 16),
        ("s", 136, 20),
        ("xs", 96, 8),
        ("xs", 216, 16),
        ("xs", 24, 64),
        ("xs", 168, 76),
    ]
    for ck, cx, cy in placements:
        cg = cloud_grids[ck]
        ch = len(cg)
        cw = len(cg[0])
        for y in range(ch):
            dy = cy + y
            if not (0 <= dy < 128):
                continue
            dst = canvas[dy]
            src = cg[y]
            for x in range(cw):
                c = src[x]
                if c >= 0:
                    dst[(cx + x) & 0xFF] = c

    # Curated 3-color SA1 cloud palette from assets/palette_overrides.json
    cloud_pal = kpal.get_required_palettes("sa1_ending", "clouds", 1)[0]
    prgb = [kstd.k2ge_to_rgb8(c) for c in cloud_pal]

    uniq_tiles: List[Tuple[int, ...]] = []
    tile_lut: Dict[Tuple[int, ...], Tuple[int, int, int]] = {}
    cell_map: List[Tuple[int, int, int, int]] = []
    cell_k2ges: List[List[int]] = []
    sky_ref_k = 0x0F71
    sky_ref_rgb = kstd.k2ge_to_rgb8(sky_ref_k)

    for ty in range(16):
        for tx in range(32):
            idxs = [0] * 64
            tk2 = [sky_ref_k] * 64
            for y in range(8):
                for x in range(8):
                    ck = canvas[ty * 8 + y][tx * 8 + x]
                    if ck < 0:
                        continue
                    tk2[y * 8 + x] = ck
                    bi, _ = kstd.nearest_k2ge_index(ck, cloud_pal)
                    idxs[y * 8 + x] = bi
            cell_k2ges.append(tk2)
            t = tuple(idxs)
            if all(v == 0 for v in t):
                cell_map.append((-1, 0, 0, 0))
                continue
            hit = tile_lut.get(t)
            if hit is not None:
                cell_map.append((hit[0], 0, hit[1], hit[2]))
            else:
                utid = len(uniq_tiles)
                uniq_tiles.append(t)
                for hf in (0, 1):
                    for vf in (0, 1):
                        f = flip_idx64(t, hf, vf)
                        if f not in tile_lut:
                            tile_lut[f] = (utid, hf, vf)
                cell_map.append((utid, 0, 0, 0))

    uniq_tiles, cell_map = prune_tiles_l2(
        uniq_tiles, cell_map, cell_k2ges, [cloud_pal], sky_ref_k, 96
    )

    vram_base = 65
    scr1_words: List[int] = []
    for u, _pi, hf, vf in cell_map:
        if u < 0:
            scr1_words.append(0)
        else:
            tid = vram_base + u
            scr1_words.append((hf << 15) | (vf << 14) | (tid & 0x1FF))

    tile_words: List[int] = []
    for t in uniq_tiles:
        tile_words.extend(encode_k2ge_tile(t))

    prev = Image.new("RGB", (256, 128), sky_ref_rgb)
    ppx = prev.load()
    for ty in range(16):
        for tx in range(32):
            u, _pi, hf, vf = cell_map[ty * 32 + tx]
            if u < 0:
                continue
            t = flip_idx64(uniq_tiles[u], hf, vf)
            for y in range(8):
                for x in range(8):
                    ci = t[y * 8 + x]
                    if ci != 0:
                        ppx[tx * 8 + x, ty * 8 + y] = prgb[ci]

    return {
        "pal": list(cloud_pal),
        "vram_base": vram_base,
        "tiles": tile_words,
        "tile_count": len(uniq_tiles),
        "map": scr1_words,
        "preview": prev,
        "xs_k2ge": cloud_grids["xs"],
    }


def extract_few_days_card(app: bytes, code_off: int, chr4: bytes) -> Dict[str, object]:
    """Extract native 112x16 (14x2 tile) SA1_ANIM_A_FEW_DAYS_LATER_EN (aid 783)."""
    g, pal16 = ex.decode_sonicn_oam_sprite(app, code_off, chr4, 783, 0, 0)
    h = len(g)
    w = len(g[0]) if h else 0
    assert w == 112 and h == 16, f"Unexpected A_FEW_DAYS_LATER size {w}x{h}"

    # Curated 3-color lettering palette from assets/palette_overrides.json
    pal = kpal.get_required_palettes("sa1_ending", "few_days", 1)[0]
    prgb = [kstd.k2ge_to_rgb8(c) for c in pal]

    tile_words: List[int] = []
    prev = Image.new("RGB", (112, 16), (0, 0, 0))
    ppx = prev.load()
    for ty in range(2):
        for tx in range(14):
            idxs = [0] * 64
            for y in range(8):
                for x in range(8):
                    ci_src = g[ty * 8 + y][tx * 8 + x]
                    if ci_src == 0:
                        continue
                    bi, _ = kstd.nearest_k2ge_index(pal16[ci_src], pal)
                    idxs[y * 8 + x] = bi
                    ppx[tx * 8 + x, ty * 8 + y] = prgb[bi]
            tile_words.extend(encode_k2ge_tile(idxs))

    return {
        "pal": list(pal),
        "tiles": tile_words,
        "tile_count": 28,
        "preview": prev,
    }


def _select_weighted_k2ge_medoid(counts: Dict[int, int], fallback: int = 0x0579) -> int:
    """Return the exact observed 12-bit K2GE color minimizing weighted 2:4:3 squared error."""
    if not counts:
        return fallback
    if len(counts) == 1:
        return next(iter(counts))
    items = list(counts.items())
    best_c = items[0][0]
    best_err = 1 << 60
    for cand, _ in items:
        err = sum(kstd.k2ge_dist2(cand, oc) * ow for oc, ow in items)
        if err < best_err or (err == best_err and cand < best_c):
            best_err = err
            best_c = cand
    return best_c


def extract_dual_plane_art(
    name: str,
    src_k2ge: List[List[int]],
    max_scr1_tiles: int,
    max_scr2_tiles: int,
    sepia_k2ge: List[List[int]] | None = None,
    color_to_sepia_map: Dict[int, int] | None = None,
) -> Dict[str, object]:
    """
    Convert a 128x96 SA1 ending illustration to full-screen 160x120 (20x15) K2GE
    dual-plane SCR1 (16 palettes, front) + SCR2 (12 palettes 4..15, behind).
    Operates strictly in 12-bit K2GE space (zero LANCZOS/RGB8 round-trips).
    """
    # Replace any transparent (-1) pixels with 0x0000 before scaling full-bleed artwork
    src_opaque = [[(0x0000 if c < 0 else c) for c in row] for row in src_k2ge]
    scaled = kstd.downsample_k2ge_grid_outline_preserving(
        src_opaque, 160, 120, transparent_val=-1, dark_luma_thresh=24, dark_ratio=0.45
    )

    # Pick modal background color as K2GE backdrop
    bg_freq: Dict[int, int] = {}
    for y in range(120):
        row = scaled[y]
        for x in range(160):
            k = row[x]
            bg_freq[k] = bg_freq.get(k, 0) + 1
    backdrop_k = max(bg_freq.items(), key=lambda kv: kv[1])[0]

    # Pass 1: Choose 16 SCR1 palettes covering the dominant 3 colors of every 8x8 cell
    cell_k2ges: List[List[int]] = []
    cell_k_counts: List[List[Tuple[int, int]]] = []
    for ty in range(15):
        for tx in range(20):
            tk2 = [scaled[ty * 8 + y][tx * 8 + x] for y in range(8) for x in range(8)]
            cell_k2ges.append(tk2)
            cnts: Dict[int, int] = {}
            for k in tk2:
                if k == backdrop_k:
                    continue
                cnts[k] = cnts.get(k, 0) + 1
            cell_k_counts.append(sorted(cnts.items(), key=lambda z: (-z[1], z[0])))

    scr1_pals = choose_palettes_greedy(cell_k_counts, 16, (0, 0x000, 0x777, 0xFFF))

    # Assign each cell's best SCR1 palette and collect residual pixels (> threshold error) for SCR2.
    # Threshold 10 in 4-bit K2GE 2:4:3 space matches 2800 / 289 in 8-bit RGB space.
    RESID_THRESH = 10
    s1_best_pal: List[int] = []
    s2_resid_counts: List[List[Tuple[int, int]]] = []
    for tk2 in cell_k2ges:
        best_pi = 0
        best_err = 1 << 60
        for pi, pal in enumerate(scr1_pals):
            err = 0
            for ck in tk2:
                _, m = kstd.nearest_k2ge_index(ck, pal, include_bg=True, bg_k2ge=backdrop_k)
                err += m
            if err < best_err:
                best_err = err
                best_pi = pi
        s1_best_pal.append(best_pi)
        pal = scr1_pals[best_pi]
        rcnts: Dict[int, int] = {}
        for ck in tk2:
            _, m = kstd.nearest_k2ge_index(ck, pal, include_bg=True, bg_k2ge=backdrop_k)
            if m > RESID_THRESH and ck != backdrop_k:
                rcnts[ck] = rcnts.get(ck, 0) + 1
        s2_resid_counts.append(sorted(rcnts.items(), key=lambda z: (-z[1], z[0])))

    # Pass 2: Choose 12 SCR2 palettes (hardware slots 4..15, keeping 0..3 for UI finale text)
    scr2_pals = choose_palettes_greedy(s2_resid_counts, 12, scr1_pals[0])

    # Jointly quantize each cell onto (SCR1 pal, SCR2 pal)
    s1_uniq: List[Tuple[int, ...]] = []
    s1_lut: Dict[Tuple[int, ...], Tuple[int, int, int]] = {}
    s1_cmap: List[Tuple[int, int, int, int]] = []
    s1_cell_k2s: List[List[int]] = []

    s2_uniq: List[Tuple[int, ...]] = []
    s2_lut: Dict[Tuple[int, ...], Tuple[int, int, int]] = {}
    s2_cmap: List[Tuple[int, int, int, int]] = []
    s2_cell_k2s: List[List[int]] = []

    for ci, tk2 in enumerate(cell_k2ges):
        p1i = s1_best_pal[ci]
        pal1 = scr1_pals[p1i]
        best_p2i = 0
        best_pair_err = 1 << 60
        for p2i, pal2 in enumerate(scr2_pals):
            err = 0
            for ck in tk2:
                m = kstd.k2ge_dist2(ck, backdrop_k)
                for c in (pal1[1], pal1[2], pal1[3], pal2[1], pal2[2], pal2[3]):
                    d = kstd.k2ge_dist2(ck, c)
                    if d < m:
                        m = d
                err += m
            if err < best_pair_err:
                best_pair_err = err
                best_p2i = p2i

        pal2 = scr2_pals[best_p2i]
        idx1 = [0] * 64
        idx2 = [0] * 64
        k1 = [backdrop_k] * 64
        k2 = [backdrop_k] * 64
        for k, ck in enumerate(tk2):
            d_bg = kstd.k2ge_dist2(ck, backdrop_k)
            b1_i, b1_d = kstd.nearest_k2ge_index(ck, pal1)
            b2_i, b2_d = kstd.nearest_k2ge_index(ck, pal2)
            if d_bg <= b1_d and d_bg <= b2_d:
                pass
            elif b1_d <= b2_d + 1:
                idx1[k] = b1_i
                k1[k] = pal1[b1_i]
            else:
                idx2[k] = b2_i
                k2[k] = pal2[b2_i]

        t1 = tuple(idx1)
        t2 = tuple(idx2)
        s1_cell_k2s.append(k1)
        s2_cell_k2s.append(k2)

        if all(v == 0 for v in t1):
            s1_cmap.append((-1, 0, 0, 0))
        else:
            hit = s1_lut.get(t1)
            if hit is not None:
                s1_cmap.append((hit[0], p1i, hit[1], hit[2]))
            else:
                u = len(s1_uniq)
                s1_uniq.append(t1)
                for hf in (0, 1):
                    for vf in (0, 1):
                        f = flip_idx64(t1, hf, vf)
                        if f not in s1_lut:
                            s1_lut[f] = (u, hf, vf)
                s1_cmap.append((u, p1i, 0, 0))

        if all(v == 0 for v in t2):
            s2_cmap.append((-1, 0, 0, 0))
        else:
            hit = s2_lut.get(t2)
            if hit is not None:
                s2_cmap.append((hit[0], best_p2i, hit[1], hit[2]))
            else:
                u = len(s2_uniq)
                s2_uniq.append(t2)
                for hf in (0, 1):
                    for vf in (0, 1):
                        f = flip_idx64(t2, hf, vf)
                        if f not in s2_lut:
                            s2_lut[f] = (u, hf, vf)
                s2_cmap.append((u, best_p2i, 0, 0))

    s1_uniq, s1_cmap = prune_tiles_l2(
        s1_uniq, s1_cmap, s1_cell_k2s, scr1_pals, backdrop_k, max_scr1_tiles
    )
    s2_uniq, s2_cmap = prune_tiles_l2(
        s2_uniq, s2_cmap, s2_cell_k2s, scr2_pals, backdrop_k, max_scr2_tiles
    )

    total_tiles = len(s1_uniq) + len(s2_uniq)
    assert total_tiles <= 438, f"{name}: {total_tiles} > 438 VRAM tiles"

    # SCR1 tiles live at 1..len(s1_uniq), SCR2 tiles live right after at 1+len(s1_uniq)..
    s2_base = 1 + len(s1_uniq)
    s1_words: List[int] = []
    for u, pi, hf, vf in s1_cmap:
        if u < 0:
            s1_words.append(0)
        else:
            tid = 1 + u
            s1_words.append((hf << 15) | (vf << 14) | ((pi & 0xF) << 9) | (tid & 0x1FF))

    s2_words: List[int] = []
    for u, pi, hf, vf in s2_cmap:
        if u < 0:
            s2_words.append(0)
        else:
            tid = s2_base + u
            pal = 4 + pi
            s2_words.append((hf << 15) | (vf << 14) | ((pal & 0xF) << 9) | (tid & 0x1FF))

    tile_words: List[int] = []
    for t in s1_uniq:
        tile_words.extend(encode_k2ge_tile(t))
    for t in s2_uniq:
        tile_words.extend(encode_k2ge_tile(t))

    # Optional sepia palette re-mapping for ART_B v0 -> v1 instant zero-tile reveal
    sepia_out = None
    if color_to_sepia_map is not None:
        map_keys = list(color_to_sepia_map.keys())

        def map_k2ge_to_sepia(ck: int) -> int:
            if ck in color_to_sepia_map:
                return color_to_sepia_map[ck]
            best_k = min(map_keys, key=lambda mk: kstd.k2ge_dist2(ck, mk))
            return color_to_sepia_map[best_k]

        sep_s1 = [
            (0, map_k2ge_to_sepia(p[1]), map_k2ge_to_sepia(p[2]), map_k2ge_to_sepia(p[3]))
            for p in scr1_pals
        ]
        sep_s2 = [
            (0, map_k2ge_to_sepia(p[1]), map_k2ge_to_sepia(p[2]), map_k2ge_to_sepia(p[3]))
            for p in scr2_pals
        ]
        sep_bg = map_k2ge_to_sepia(backdrop_k)
        sepia_out = {
            "bg": sep_bg,
            "s1_pals": [c for p in sep_s1 for c in p],
            "s2_pals": [c for p in sep_s2 for c in p],
            "s1_prgb": [[kstd.k2ge_to_rgb8(c) for c in p] for p in sep_s1],
            "s2_prgb": [[kstd.k2ge_to_rgb8(c) for c in p] for p in sep_s2],
        }
    elif sepia_k2ge is not None:
        sep_opaque = [[(0x0000 if c < 0 else c) for c in row] for row in sepia_k2ge]
        s_scaled = kstd.downsample_k2ge_grid_outline_preserving(
            sep_opaque, 160, 120, transparent_val=-1, dark_luma_thresh=24, dark_ratio=0.45
        )

        def fit_sepia_pals(cmap1, uniq1, cmap2, uniq2):
            hists1: List[List[Dict[int, int]]] = [[{} for _ in range(4)] for _ in range(16)]
            hists2: List[List[Dict[int, int]]] = [[{} for _ in range(4)] for _ in range(12)]
            bg_hist: Dict[int, int] = {}
            for ty in range(15):
                for tx in range(20):
                    ci_cell = ty * 20 + tx
                    u1, p1i, hf1, vf1 = cmap1[ci_cell]
                    u2, p2i, hf2, vf2 = cmap2[ci_cell]
                    t1 = flip_idx64(uniq1[u1], hf1, vf1) if u1 >= 0 else None
                    t2 = flip_idx64(uniq2[u2], hf2, vf2) if u2 >= 0 else None
                    for y in range(8):
                        for x in range(8):
                            sk = s_scaled[ty * 8 + y][tx * 8 + x]
                            v1 = t1[y * 8 + x] if t1 is not None else 0
                            v2 = t2[y * 8 + x] if t2 is not None else 0
                            if v1 > 0:
                                h = hists1[p1i][v1]
                                h[sk] = h.get(sk, 0) + 1
                            elif v2 > 0:
                                h = hists2[p2i][v2]
                                h[sk] = h.get(sk, 0) + 1
                            else:
                                bg_hist[sk] = bg_hist.get(sk, 0) + 1

            def finish(hists, n_pals, color_pals):
                out_p = []
                for pi in range(n_pals):
                    p4 = [0]
                    for cv in (1, 2, 3):
                        orig_c = color_pals[pi][cv]
                        # ART-06: keep pure/near-white sclera slots matched to warm cream sep_bg
                        # so dual-plane eye interiors never split into mismatched grey patches.
                        r4, g4, b4 = kstd.k2ge_channels(orig_c)
                        if r4 >= 14 and g4 >= 14 and b4 >= 14:
                            p4.append(0x0DEF)
                        else:
                            p4.append(_select_weighted_k2ge_medoid(hists[pi][cv], 0x0579))
                    out_p.append(tuple(p4))
                return out_p

            bg_k = _select_weighted_k2ge_medoid(bg_hist, 0x0579)
            br4, bg4, bb4 = kstd.k2ge_channels(backdrop_k)
            if br4 >= 14 and bg4 >= 14 and bb4 >= 14:
                bg_k = 0x0DEF
            return finish(hists1, 16, scr1_pals), finish(hists2, 12, scr2_pals), bg_k

        sep_s1, sep_s2, sep_bg = fit_sepia_pals(s1_cmap, s1_uniq, s2_cmap, s2_uniq)
        sepia_out = {
            "bg": sep_bg,
            "s1_pals": [c for p in sep_s1 for c in p],
            "s2_pals": [c for p in sep_s2 for c in p],
            "s1_prgb": [[kstd.k2ge_to_rgb8(c) for c in p] for p in sep_s1],
            "s2_prgb": [[kstd.k2ge_to_rgb8(c) for c in p] for p in sep_s2],
        }

    def render_prev(bg_c, pr1_list, pr2_list) -> Image.Image:
        im_p = Image.new("RGB", (160, 120), bg_c)
        ppx = im_p.load()
        for ty in range(15):
            for tx in range(20):
                ci_c = ty * 20 + tx
                u2, p2i, hf2, vf2 = s2_cmap[ci_c]
                if u2 >= 0:
                    t2 = flip_idx64(s2_uniq[u2], hf2, vf2)
                    pr2 = pr2_list[p2i]
                    for y in range(8):
                        for x in range(8):
                            v = t2[y * 8 + x]
                            if v != 0:
                                ppx[tx * 8 + x, ty * 8 + y] = pr2[v]
                u1, p1i, hf1, vf1 = s1_cmap[ci_c]
                if u1 >= 0:
                    t1 = flip_idx64(s1_uniq[u1], hf1, vf1)
                    pr1 = pr1_list[p1i]
                    for y in range(8):
                        for x in range(8):
                            v = t1[y * 8 + x]
                            if v != 0:
                                ppx[tx * 8 + x, ty * 8 + y] = pr1[v]
        return im_p

    backdrop_rgb = kstd.k2ge_to_rgb8(backdrop_k)
    scr1_prgb = [[kstd.k2ge_to_rgb8(c) for c in p] for p in scr1_pals]
    scr2_prgb = [[kstd.k2ge_to_rgb8(c) for c in p] for p in scr2_pals]
    prev_color = render_prev(backdrop_rgb, scr1_prgb, scr2_prgb)
    prev_sepia = (
        render_prev(
            kstd.k2ge_to_rgb8(sepia_out["bg"]),
            sepia_out["s1_prgb"],
            sepia_out["s2_prgb"],
        )
        if sepia_out
        else None
    )

    return {
        "name": name,
        "bg": backdrop_k,
        "s1_pals": [c for p in scr1_pals for c in p],
        "s2_pals": [c for p in scr2_pals for c in p],
        "s1_tile_count": len(s1_uniq),
        "s2_tile_count": len(s2_uniq),
        "total_tiles": total_tiles,
        "tiles": tile_words,
        "s1_map": s1_words,
        "s2_map": s2_words,
        "preview": prev_color,
        "sepia": sepia_out,
        "preview_sepia": prev_sepia,
    }


def quantize_metacells(
    grid_k2: List[List[int]],
    pals: List[Tuple[int, int, int, int]],
    allowed_pals: Sequence[int],
    ox: int,
    oy: int,
    *,
    phase_opt: bool = False,
) -> Tuple[List[List[int]], List[int], List[int], List[int], Image.Image]:
    """Slice a 12-bit K2GE sprite grid into non-empty 8x8 K2GE metasprite cells."""
    h = len(grid_k2)
    w = len(grid_k2[0]) if h else 0
    pal_rgbs = [[kstd.k2ge_to_rgb8(c) for c in p] for p in pals]

    best_ox = 0
    best_oy = 0
    if phase_opt and h > 0 and w > 0:
        best_cnt = 1 << 30
        for poy in range(8):
            for pox in range(8):
                cnt = 0
                for ty in range(-poy, h, 8):
                    for tx in range(-pox, w, 8):
                        any_op = False
                        for y in range(8):
                            gy = ty + y
                            if 0 <= gy < h:
                                row = grid_k2[gy]
                                for x in range(8):
                                    gx = tx + x
                                    if 0 <= gx < w and row[gx] >= 0:
                                        any_op = True
                                        break
                            if any_op:
                                break
                        if any_op:
                            cnt += 1
                if cnt < best_cnt:
                    best_cnt = cnt
                    best_ox = pox
                    best_oy = poy

    tiles: List[List[int]] = []
    cdx: List[int] = []
    cdy: List[int] = []
    cpal: List[int] = []

    pw = max(8, w)
    ph = max(8, h)
    prev = Image.new("RGBA", (pw, ph), (0, 0, 0, 0))
    ppx = prev.load()

    for ty in range(-best_oy, h, 8):
        for tx in range(-best_ox, w, 8):
            cell_k2: List[int] = []
            any_op = False
            for y in range(8):
                gy = ty + y
                for x in range(8):
                    gx = tx + x
                    if 0 <= gx < w and 0 <= gy < h:
                        ck = grid_k2[gy][gx]
                        if ck >= 0:
                            cell_k2.append(ck)
                            any_op = True
                            continue
                    cell_k2.append(-1)
            if not any_op:
                continue

            best_pi = allowed_pals[0]
            best_err = 1 << 60
            best_idxs = [0] * 64
            for pi in allowed_pals:
                pal = pals[pi]
                err = 0
                idxs = [0] * 64
                for k, ck in enumerate(cell_k2):
                    if ck < 0:
                        continue
                    bi, m = kstd.nearest_k2ge_index(ck, pal)
                    idxs[k] = bi
                    err += m
                if err < best_err:
                    best_err = err
                    best_pi = pi
                    best_idxs = idxs

            tiles.append(encode_k2ge_tile(best_idxs))
            cdx.append(tx - ox)
            cdy.append(ty - oy)
            cpal.append(best_pi)
            prgb = pal_rgbs[best_pi]
            for y in range(8):
                gy = ty + y
                if not (0 <= gy < ph):
                    continue
                for x in range(8):
                    gx = tx + x
                    if not (0 <= gx < pw):
                        continue
                    ci = best_idxs[y * 8 + x]
                    if ci != 0:
                        r, g, b = prgb[ci]
                        ppx[gx, gy] = (r, g, b, 255)

    return tiles, cdx, cdy, cpal, prev


def quantize_dual_layer_char(
    grid: List[List[int]],
    layer_a_map: Dict[int, int],
    layer_b_map: Dict[int, int],
    pal_a_slot: int,
    pal_b_slot: int,
    pals: List[Tuple[int, int, int, int]],
    ox: int,
    oy: int,
) -> Tuple[List[List[int]], List[int], List[int], List[int], Image.Image]:
    """
    Split a 4bpp indexed character grid into K2GE Dual-Layer 6-Color OAM cells
    (matching gameplay Sonic/Tails/Knuckles/Amy PAL A + PAL B layering) with
    8x8 tile-phase optimization to minimize total OAM cells.
    """
    h = len(grid)
    w = len(grid[0]) if h else 0
    best_ox = 0
    best_oy = 0
    best_cnt = 1 << 30
    for poy in range(8):
        for pox in range(8):
            cnt = 0
            for ty in range(-poy, h, 8):
                for tx in range(-pox, w, 8):
                    ha = False
                    hb = False
                    for y in range(8):
                        gy = ty + y
                        if 0 <= gy < h:
                            row = grid[gy]
                            for x in range(8):
                                gx = tx + x
                                if 0 <= gx < w:
                                    p = row[gx]
                                    if p in layer_a_map:
                                        ha = True
                                    elif p in layer_b_map:
                                        hb = True
                    if ha:
                        cnt += 1
                    if hb:
                        cnt += 1
            if cnt < best_cnt:
                best_cnt = cnt
                best_ox = pox
                best_oy = poy

    tiles: List[List[int]] = []
    cdx: List[int] = []
    cdy: List[int] = []
    cpal: List[int] = []
    prgb_a = [kstd.k2ge_to_rgb8(c) for c in pals[pal_a_slot]]
    prgb_b = [kstd.k2ge_to_rgb8(c) for c in pals[pal_b_slot]]
    prev = Image.new("RGBA", (max(8, w), max(8, h)), (0, 0, 0, 0))
    ppx = prev.load()

    cells_a: List[Tuple[List[int], int, int]] = []
    cells_b: List[Tuple[List[int], int, int]] = []
    for ty in range(-best_oy, h, 8):
        for tx in range(-best_ox, w, 8):
            idx_a = [0] * 64
            idx_b = [0] * 64
            has_a = False
            has_b = False
            for y in range(8):
                gy = ty + y
                if not (0 <= gy < h):
                    continue
                row = grid[gy]
                for x in range(8):
                    gx = tx + x
                    if not (0 <= gx < w):
                        continue
                    p = row[gx]
                    if p in layer_a_map:
                        ci = layer_a_map[p]
                        idx_a[y * 8 + x] = ci
                        has_a = True
                        r, g, b = prgb_a[ci]
                        ppx[gx, gy] = (r, g, b, 255)
                    elif p in layer_b_map:
                        ci = layer_b_map[p]
                        idx_b[y * 8 + x] = ci
                        has_b = True
                        r, g, b = prgb_b[ci]
                        ppx[gx, gy] = (r, g, b, 255)
            if has_a:
                cells_a.append((idx_a, tx - ox, ty - oy))
            if has_b:
                cells_b.append((idx_b, tx - ox, ty - oy))

    # Emit Layer A first, then Layer B (disjoint pixels, matches gameplay order)
    for idx_a, dx, dy in cells_a:
        tiles.append(encode_k2ge_tile(idx_a))
        cdx.append(dx)
        cdy.append(dy)
        cpal.append(pal_a_slot)
    for idx_b, dx, dy in cells_b:
        tiles.append(encode_k2ge_tile(idx_b))
        cdx.append(dx)
        cdy.append(dy)
        cpal.append(pal_b_slot)

    return tiles, cdx, cdy, cpal, prev


# Canonical gameplay 16-color -> Dual-Layer 6-Color pixel maps (matches extract_*_assets.py)
_CHAR_DUAL_MAPS = {
    "sonic": (
        {1: 3, 2: 1, 3: 2, 4: 1, 5: 2, 12: 1, 13: 3, 14: 1, 15: 2},
        {6: 2, 7: 2, 8: 1, 9: 2, 10: 3, 11: 3},
        3,
        4,
    ),
    "tails": (
        {1: 3, 2: 2, 3: 2, 5: 3, 8: 3, 9: 1, 12: 1, 13: 3, 14: 1, 15: 2},
        {4: 1, 6: 3, 7: 3, 10: 2, 11: 2},
        5,
        6,
    ),
    "knux": (
        {1: 3, 2: 2, 3: 2, 4: 1, 5: 1, 12: 1, 13: 3, 14: 1, 15: 2},
        {6: 2, 7: 2, 8: 1, 9: 2, 10: 3, 11: 3},
        7,
        8,
    ),
    "amy": (
        {1: 3, 2: 2, 3: 2, 4: 1, 5: 1, 6: 1, 7: 3, 12: 1, 13: 3},
        {8: 1, 9: 1, 10: 2, 11: 2, 14: 1, 15: 3},
        9,
        10,
    ),
}


def extract_ending_sprites(
    app: bytes, code_off: int, chr4: bytes, xs_cloud_k2ge: List[List[int]]
) -> Dict[str, object]:
    """Extract all ending OAM sprites with centralized 13-slot dual-palette K2GE palettes."""
    spr_pals = kpal.get_required_palettes("sa1_ending", "spr", 13)

    def dec_scaled_k2ge(aid: int, var: int, fi: int, tw: int, th: int) -> List[List[int]]:
        g, pal16 = ex.decode_sonicn_oam_sprite(app, code_off, chr4, aid, var, fi)
        ds = kstd.downsample_indexed_grid_outline_preserving(
            g, pal16, tw, th, crop_tight=True, dark_luma_thresh=24, dark_ratio=0.45, op_thresh=0.40
        )
        return grid_to_k2ge(ds, pal16)

    def dec_scaled_char(aid: int, var: int, fi: int, scale: float) -> Tuple[List[List[int]], int, int]:
        g, pal16 = ex.decode_sonicn_oam_sprite(app, code_off, chr4, aid, var, fi)
        h = len(g)
        w = len(g[0]) if h else 0
        xs = [x for y in range(h) for x in range(w) if g[y][x] != 0]
        ys = [y for y in range(h) for x in range(w) if g[y][x] != 0]
        tw = max(12, int(round((max(xs) - min(xs) + 1) * scale)))
        th = max(12, int(round((max(ys) - min(ys) + 1) * scale)))
        ds = kstd.downsample_indexed_grid_outline_preserving(
            g, pal16, tw, th, crop_tight=True, dark_luma_thresh=24, dark_ratio=0.45, op_thresh=0.40
        )
        return ds, tw, th

    def dec_native(aid: int, var: int, fi: int) -> List[List[int]]:
        g, pal16 = ex.decode_sonicn_oam_sprite(app, code_off, chr4, aid, var, fi)
        return grid_to_k2ge(g, pal16)

    xs_cloud_small = kstd.downsample_k2ge_grid_outline_preserving(
        xs_cloud_k2ge, 16, 12, transparent_val=-1, dark_luma_thresh=-1, op_thresh=0.40
    )

    # Ordered sprite IDs matching defines in sa1_ending_gfx.h
    # Mode "k2ge": (name, "k2ge", grid_k2, allowed_pals, ox, oy, phase_opt)
    # Mode "dual": (name, "dual", aid, var, fi, char_key, scale, anchor_mode)
    specs = [
        ("END_SPR_TORNADO_0",   "k2ge", dec_scaled_k2ge(736, 0, 0, 76, 40), (0, 1, 2), 38, 20, True),
        ("END_SPR_TORNADO_1",   "k2ge", dec_scaled_k2ge(736, 0, 1, 76, 40), (0, 1, 2), 38, 20, True),
        ("END_SPR_PILOT_SONIC", "dual", 805, 0, 0, "sonic", 0.78, "center"),
        ("END_SPR_PILOT_TAILS", "dual", 805, 1, 0, "tails", 0.78, "center"),
        ("END_SPR_SPARKLE_0",   "k2ge", dec_native(732, 0, 0),              (11,),     16, 16, False),
        ("END_SPR_SPARKLE_1",   "k2ge", dec_native(732, 0, 1),              (11,),     16, 16, False),
        ("END_SPR_SPARKLE_2",   "k2ge", dec_native(732, 0, 2),              (11,),     16, 16, False),
        ("END_SPR_SPARKLE_3",   "k2ge", dec_native(732, 0, 3),              (11,),     16, 16, False),
        ("END_SPR_CLOUD_XS",    "k2ge", xs_cloud_small,                     (12,),      8,  6, True),
        ("END_SPR_SONIC_FALL0", "dual",  85, 0, 0, "sonic", 0.78, "center"),
        ("END_SPR_SONIC_FALL1", "dual",  85, 0, 1, "sonic", 0.78, "center"),
        ("END_SPR_SONIC_WING",  "dual",  88, 0, 0, "sonic", 0.78, "bottom"),
        ("END_SPR_TAILS_FALL0", "dual", 184, 0, 0, "tails", 0.74, "center"),
        ("END_SPR_TAILS_FALL1", "dual", 184, 0, 1, "tails", 0.74, "center"),
        ("END_SPR_TAILS_WING",  "dual", 187, 0, 0, "tails", 0.78, "bottom"),
        ("END_SPR_KNUX_FALL0",  "dual", 284, 0, 0, "knux",  0.78, "center"),
        ("END_SPR_KNUX_FALL1",  "dual", 284, 0, 1, "knux",  0.78, "center"),
        ("END_SPR_KNUX_WING",   "dual", 287, 0, 0, "knux",  0.78, "bottom"),
        ("END_SPR_AMY_FALL0",   "dual", 383, 0, 0, "amy",   0.78, "center"),
        ("END_SPR_AMY_FALL1",   "dual", 383, 0, 1, "amy",   0.78, "center"),
        ("END_SPR_AMY_WING",    "dual", 386, 0, 0, "amy",   0.78, "bottom"),
    ]

    all_tile_words: List[int] = []
    frame_start: List[int] = []
    frame_count: List[int] = []
    cell_dx: List[int] = []
    cell_dy: List[int] = []
    cell_pal: List[int] = []
    previews: List[Tuple[str, Image.Image]] = []

    for spec in specs:
        name, mode = spec[0], spec[1]
        if mode == "k2ge":
            _, _, gk2, apals, ox, oy, popt = spec
            tiles, dx, dy, cp, pim = quantize_metacells(gk2, spr_pals, apals, ox, oy, phase_opt=popt)
        else:
            _, _, aid, var, fi, ch_key, sc, amode = spec
            ds, tw, th = dec_scaled_char(aid, var, fi, sc)
            la, lb, pa_slot, pb_slot = _CHAR_DUAL_MAPS[ch_key]
            ox = tw // 2
            oy = th if amode == "bottom" else (th // 2)
            tiles, dx, dy, cp, pim = quantize_dual_layer_char(
                ds, la, lb, pa_slot, pb_slot, spr_pals, ox, oy
            )
        frame_start.append(len(cell_dx))
        frame_count.append(len(tiles))
        for tw_words in tiles:
            all_tile_words.extend(tw_words)
        cell_dx.extend(dx)
        cell_dy.extend(dy)
        cell_pal.extend(cp)
        previews.append((name, pim))

    return {
        "names": [s[0] for s in specs],
        "pals": [c for p in spr_pals for c in p],
        "tile_words": all_tile_words,
        "tile_count": len(cell_dx),
        "frame_start": frame_start,
        "frame_count": frame_count,
        "cell_dx": cell_dx,
        "cell_dy": cell_dy,
        "cell_pal": cell_pal,
        "previews": previews,
    }


def fmt_u16(name: str, arr: Sequence[int], per_line: int = 16) -> str:
    lines = [f"const sn_u16 {name}[{len(arr)}] = {{"]
    for i in range(0, len(arr), per_line):
        lines.append("    " + ", ".join(f"0x{v & 0xFFFF:04X}u" for v in arr[i : i + per_line]) + ",")
    lines.append("};")
    return "\n".join(lines)


def fmt_u8(name: str, arr: Sequence[int], per_line: int = 16) -> str:
    lines = [f"const sn_u8 {name}[{len(arr)}] = {{"]
    for i in range(0, len(arr), per_line):
        lines.append("    " + ", ".join(f"{v & 0xFF}u" for v in arr[i : i + per_line]) + ",")
    lines.append("};")
    return "\n".join(lines)


def fmt_s8(name: str, arr: Sequence[int], per_line: int = 16) -> str:
    lines = [f"const sn_s8 {name}[{len(arr)}] = {{"]
    for i in range(0, len(arr), per_line):
        lines.append("    " + ", ".join(f"{v}" for v in arr[i : i + per_line]) + ",")
    lines.append("};")
    return "\n".join(lines)


def main() -> int:
    rom, rom_sha = provenance.verify_and_read(SA1_EU_ROM, "sa1")
    app, app_sha = provenance.verify_and_read(SONICN_APP, "sonicn")
    chr4, chr4_sha = provenance.verify_and_read(SONICN_CHR4, "sonicn")
    code_off = struct.unpack_from("<I", app, 25 * 4)[0]

    sources = [
        (SA1_EU_ROM, rom_sha),
        (SONICN_APP, app_sha),
        (SONICN_CHR4, chr4_sha),
        kpal.DEFAULT_OVERRIDES_PATH,
    ]

    sky = extract_sky_bg(rom)
    clouds = extract_clouds_scr1(app, code_off, chr4)
    few_days = extract_few_days_card(app, code_off, chr4)
    sprs = extract_ending_sprites(app, code_off, chr4, clouds["xs_k2ge"])

    # Decode SA1 ending illustrations (128x96) and convert to dual-plane 160x120 K2GE
    g_a0, p_a0 = ex.decode_sonicn_oam_sprite(app, code_off, chr4, 733, 0, 0)
    g_a1, p_a1 = ex.decode_sonicn_oam_sprite(app, code_off, chr4, 733, 1, 0)
    g_b0, p_b0 = ex.decode_sonicn_oam_sprite(app, code_off, chr4, 734, 0, 0)
    g_b1, p_b1 = ex.decode_sonicn_oam_sprite(app, code_off, chr4, 734, 1, 0)

    art_a0 = extract_dual_plane_art("art_a0", grid_to_k2ge(g_a0, p_a0), 260, 150)
    art_a1 = extract_dual_plane_art("art_a1", grid_to_k2ge(g_a1, p_a1), 280, 155)
    art_b_sepia_map = {p_b1[i]: p_b0[i] for i in range(1, 16)}
    art_b = extract_dual_plane_art(
        "art_b",
        grid_to_k2ge(g_b1, p_b1),
        270,
        160,
        sepia_k2ge=grid_to_k2ge(g_b0, p_b0),
        color_to_sepia_map=art_b_sepia_map,
    )

    # Save visual 3x inspection sheets to build/ngpc_preview/ (gitignored)
    PREV_DIR.mkdir(parents=True, exist_ok=True)
    # 1. Illustrations sheet (2x2: ART_A v0, ART_A v1, ART_B sepia, ART_B color)
    art_sheet = Image.new("RGB", (336, 256), (12, 16, 24))
    art_sheet.paste(art_a0["preview"], (4, 4))
    art_sheet.paste(art_a1["preview"], (172, 4))
    art_sheet.paste(art_b["preview_sepia"], (4, 132))
    art_sheet.paste(art_b["preview"], (172, 132))
    art_sheet.resize((336 * 2, 256 * 2), Image.NEAREST).save(PREV_DIR / "sa1_endings_art_2x.png")

    # 2. Sky + Clouds + Sprites + "A few days later" sheet
    sc_sheet = Image.new("RGB", (460, 300), (20, 44, 96))
    sc_sheet.paste(sky["preview"], (4, 4))
    sc_sheet.paste(clouds["preview"], (172, 4))
    sc_sheet.paste(few_days["preview"], (172, 140))
    sx, sy, rh = 172, 162, 0
    for _sn, pim in sprs["previews"]:
        w, h = pim.size
        if sx + w + 4 > 456:
            sx = 172
            sy += rh + 4
            rh = 0
        sc_sheet.paste(pim, (sx, sy), pim)
        sx += w + 4
        rh = max(rh, h)
    sc_sheet.resize((460 * 2, 300 * 2), Image.NEAREST).save(PREV_DIR / "sa1_endings_sprites_2x.png")

    # 3. Dedicated 3x zoomed dual-palette ending sprites contact sheet for crisp inspection
    spr_only = Image.new("RGB", (320, 160), (24, 96, 208))
    sx, sy, rh = 6, 6, 0
    for _sn, pim in sprs["previews"]:
        w, h = pim.size
        if sx + w + 6 > 316:
            sx = 6
            sy += rh + 6
            rh = 0
        spr_only.paste(pim, (sx, sy), pim)
        sx += w + 6
        rh = max(rh, h)
    spr_only.resize((320 * 3, 160 * 3), Image.NEAREST).save(PREV_DIR / "sa1_endings_sprites_3x.png")

    GEN_DIR.mkdir(parents=True, exist_ok=True)
    h_path = GEN_DIR / "sa1_ending_gfx.h"
    c_path = GEN_DIR / "sa1_ending_gfx.c"

    spr_defs = "\n".join(
        f"#define {name:22s} {i}u" for i, name in enumerate(sprs["names"])
    )
    h_text = f"""#ifndef SA1_ENDING_GFX_H
#define SA1_ENDING_GFX_H

#include "../../src/core/sn_types.h"

/* Ending sky-to-space descent BG (SCR2, 20x32 tiles, palettes 4..11, VRAM 1..64) */
#define END_SKY_TILE_COUNT      {sky['tile_count']}u
#define END_SKY_MAP_W           20u
#define END_SKY_MAP_H           32u
#define END_SKY_MAP_LEN         {len(sky['map'])}u

/* Ending drifting multi-size clouds (SCR1, 32x16 tiles, palette 0, VRAM 65..160) */
#define END_CLOUDS_VRAM_BASE    {clouds['vram_base']}u
#define END_CLOUDS_TILE_COUNT   {clouds['tile_count']}u
#define END_CLOUDS_MAP_W        32u
#define END_CLOUDS_MAP_H        16u
#define END_CLOUDS_MAP_LEN      {len(clouds['map'])}u

/* Retail "A few days later" title card (SCR1, 14x2 tiles, palette 0, VRAM 1..28) */
#define END_FEW_DAYS_TILE_COUNT {few_days['tile_count']}u

/* Ending OAM sprites (per-character active set loaded into VRAM 256..438 during endings) */
{spr_defs}
#define END_SPR_COUNT           {len(sprs['names'])}u
#define END_SPR_TOTAL_TILES     {sprs['tile_count']}u
#define END_SPR_PAL_WORDS       {len(sprs['pals'])}u
#define END_SPR_PAL_SPARKLE     11u

/* Full-screen 160x120 dual-plane SCR1+SCR2 SA1 ending illustrations (VRAM 1..438) */
#define END_ART_MAP_LEN         300u
#define END_ART_A0_BG           0x{art_a0['bg']:04X}u
#define END_ART_A0_TILES        {art_a0['total_tiles']}u
#define END_ART_A1_BG           0x{art_a1['bg']:04X}u
#define END_ART_A1_TILES        {art_a1['total_tiles']}u
#define END_ART_B_BG            0x{art_b['bg']:04X}u
#define END_ART_B_SEPIA_BG      0x{art_b['sepia']['bg']:04X}u
#define END_ART_B_TILES         {art_b['total_tiles']}u

extern const sn_u16 g_end_sky_pals[{len(sky['pals'])}];
extern const sn_u16 g_end_sky_tiles[{len(sky['tiles'])}];
extern const sn_u16 g_end_sky_map[{len(sky['map'])}];

extern const sn_u16 g_end_clouds_pal[4];
extern const sn_u16 g_end_clouds_tiles[{len(clouds['tiles'])}];
extern const sn_u16 g_end_clouds_map[{len(clouds['map'])}];

extern const sn_u16 g_end_few_days_pal[4];
extern const sn_u16 g_end_few_days_tiles[{len(few_days['tiles'])}];

extern const sn_u16 g_end_spr_pals[{len(sprs['pals'])}];
extern const sn_u16 g_end_spr_tiles[{len(sprs['tile_words'])}];
extern const sn_u16 g_end_spr_frame_start[{len(sprs['frame_start'])}];
extern const sn_u8  g_end_spr_frame_count[{len(sprs['frame_count'])}];
extern const sn_s8  g_end_spr_cell_dx[{len(sprs['cell_dx'])}];
extern const sn_s8  g_end_spr_cell_dy[{len(sprs['cell_dy'])}];
extern const sn_u8  g_end_spr_cell_pal[{len(sprs['cell_pal'])}];

extern const sn_u16 g_end_art_a0_s1_pals[64];
extern const sn_u16 g_end_art_a0_s2_pals[48];
extern const sn_u16 g_end_art_a0_tiles[{len(art_a0['tiles'])}];
extern const sn_u16 g_end_art_a0_s1_map[END_ART_MAP_LEN];
extern const sn_u16 g_end_art_a0_s2_map[END_ART_MAP_LEN];

extern const sn_u16 g_end_art_a1_s1_pals[64];
extern const sn_u16 g_end_art_a1_s2_pals[48];
extern const sn_u16 g_end_art_a1_tiles[{len(art_a1['tiles'])}];
extern const sn_u16 g_end_art_a1_s1_map[END_ART_MAP_LEN];
extern const sn_u16 g_end_art_a1_s2_map[END_ART_MAP_LEN];

extern const sn_u16 g_end_art_b_s1_pals[64];
extern const sn_u16 g_end_art_b_s2_pals[48];
extern const sn_u16 g_end_art_b_sepia_s1_pals[64];
extern const sn_u16 g_end_art_b_sepia_s2_pals[48];
extern const sn_u16 g_end_art_b_tiles[{len(art_b['tiles'])}];
extern const sn_u16 g_end_art_b_s1_map[END_ART_MAP_LEN];
extern const sn_u16 g_end_art_b_s2_map[END_ART_MAP_LEN];

#endif /* SA1_ENDING_GFX_H */
"""
    h_path.write_text(h_text, encoding="utf-8", newline="\n")
    provenance.stamp(
        h_path,
        sources,
        generator="tools/extract_sa1_endings.py",
        notes=[
            f"sky={sky['tile_count']}t clouds={clouds['tile_count']}t spr={sprs['tile_count']}t "
            f"art_a0={art_a0['total_tiles']}t art_a1={art_a1['total_tiles']}t art_b={art_b['total_tiles']}t"
        ],
    )

    c_parts = [
        '#include "sa1_ending_gfx.h"',
        CHIP1_PRAGMA_BEGIN,
        fmt_u16("g_end_sky_pals", sky["pals"], 4),
        fmt_u16("g_end_sky_tiles", sky["tiles"], 16),
        fmt_u16("g_end_sky_map", sky["map"], 20),
        fmt_u16("g_end_clouds_pal", clouds["pal"], 4),
        fmt_u16("g_end_clouds_tiles", clouds["tiles"], 16),
        fmt_u16("g_end_clouds_map", clouds["map"], 16),
        fmt_u16("g_end_few_days_pal", few_days["pal"], 4),
        fmt_u16("g_end_few_days_tiles", few_days["tiles"], 16),
        fmt_u16("g_end_spr_pals", sprs["pals"], 4),
        fmt_u16("g_end_spr_tiles", sprs["tile_words"], 16),
        fmt_u16("g_end_spr_frame_start", sprs["frame_start"], 16),
        fmt_u8("g_end_spr_frame_count", sprs["frame_count"], 16),
        fmt_s8("g_end_spr_cell_dx", sprs["cell_dx"], 16),
        fmt_s8("g_end_spr_cell_dy", sprs["cell_dy"], 16),
        fmt_u8("g_end_spr_cell_pal", sprs["cell_pal"], 16),
        fmt_u16("g_end_art_a0_s1_pals", art_a0["s1_pals"], 4),
        fmt_u16("g_end_art_a0_s2_pals", art_a0["s2_pals"], 4),
        fmt_u16("g_end_art_a0_tiles", art_a0["tiles"], 16),
        fmt_u16("g_end_art_a0_s1_map", art_a0["s1_map"], 20),
        fmt_u16("g_end_art_a0_s2_map", art_a0["s2_map"], 20),
        fmt_u16("g_end_art_a1_s1_pals", art_a1["s1_pals"], 4),
        fmt_u16("g_end_art_a1_s2_pals", art_a1["s2_pals"], 4),
        fmt_u16("g_end_art_a1_tiles", art_a1["tiles"], 16),
        fmt_u16("g_end_art_a1_s1_map", art_a1["s1_map"], 20),
        fmt_u16("g_end_art_a1_s2_map", art_a1["s2_map"], 20),
        fmt_u16("g_end_art_b_s1_pals", art_b["s1_pals"], 4),
        fmt_u16("g_end_art_b_s2_pals", art_b["s2_pals"], 4),
        fmt_u16("g_end_art_b_sepia_s1_pals", art_b["sepia"]["s1_pals"], 4),
        fmt_u16("g_end_art_b_sepia_s2_pals", art_b["sepia"]["s2_pals"], 4),
        fmt_u16("g_end_art_b_tiles", art_b["tiles"], 16),
        fmt_u16("g_end_art_b_s1_map", art_b["s1_map"], 20),
        fmt_u16("g_end_art_b_s2_map", art_b["s2_map"], 20),
        CHIP1_PRAGMA_END,
    ]
    c_path.write_text("\n\n".join(c_parts) + "\n", encoding="utf-8", newline="\n")

    total_b = (
        2
        * (
            len(sky["pals"])
            + len(sky["tiles"])
            + len(sky["map"])
            + 4
            + len(clouds["tiles"])
            + len(clouds["map"])
            + 4
            + len(few_days["tiles"])
            + len(sprs["pals"])
            + len(sprs["tile_words"])
            + len(sprs["frame_start"])
            + 64 + 48 + len(art_a0["tiles"]) + 600
            + 64 + 48 + len(art_a1["tiles"]) + 600
            + 64 + 48 + 64 + 48 + len(art_b["tiles"]) + 600
        )
        + len(sprs["frame_count"])
        + len(sprs["cell_dx"])
        + len(sprs["cell_dy"])
        + len(sprs["cell_pal"])
    )
    provenance.stamp(
        c_path,
        sources,
        generator="tools/extract_sa1_endings.py",
        notes=[f"chip1:f_const2 total={total_b} B"],
    )

    print(
        f"[sa1_endings] sky={sky['tile_count']}t clouds={clouds['tile_count']}t "
        f"few_days=28t spr={sprs['tile_count']}t ({len(sprs['names'])} sprites) "
        f"art_a0={art_a0['s1_tile_count']}+{art_a0['s2_tile_count']}t "
        f"art_a1={art_a1['s1_tile_count']}+{art_a1['s2_tile_count']}t "
        f"art_b={art_b['s1_tile_count']}+{art_b['s2_tile_count']}t "
        f"-> {total_b:,d} B [chip1:f_const2]"
    )
    try:
        import sprite_studio
        sprite_studio.apply_saved_overrides(("sa1_ending",))
    except Exception as exc:
        print(f"[sa1_endings] Warning: sprite_studio override pass skipped: {exc}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
