#!/usr/bin/env python3
"""
extract_parallax_bg.py - Extract GBA Sonic Advance (Europe ASOP) Zone 1-7 BG layers
directly from the hash-verified ROM into K2GE 2bpp VRAM tiles (slots 256..319, max 64
tiles/zone) and full 32x32 hardware SCR2 tilemaps using SCR2 palettes 4..11, paired with
retail GBA scroll modes (stage-proportional non-wrapping vistas vs 2D repeating interior walls).

All procedural programmer art has been removed; all zones extract GBA SA1 BG layers.
Zone 5 (Angel Island Zone), Zone 6 (Egg Rocket / Cosmic Angel), and Zone 7 (X-Zone /
The Moon Zone) arrays are placed in Chip 1 (f_const2).
Downsampling and tile pruning (to <= 64 VRAM tiles/zone) are logged in docs/divergences.md.
"""

from __future__ import annotations

import pathlib
import struct
import sys
from typing import Dict, List, Tuple

from PIL import Image

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_ROOT / "tools"))

import k2ge_palette_from_gba as kpal
import provenance

SA1_EU_ROM = REPO_ROOT / "reference" / "sonic_advance" / "roms" / "Sonic Advance (Europe) (En,Ja,Fr,De,Es).gba"
GEN_DIR = REPO_ROOT / "build" / "gen_assets"
PREV_DIR = REPO_ROOT / "build" / "ngpc_preview"

VRAM_BG_BASE = 256
VRAM_BG_MAX_TILES = 64
SCR2_PAL_BASE = 4  # Palettes 4..11 (8 palettes); 0..2 reserved for ui_overlay
BG_MAP_W = 32
BG_MAP_H = 32      # Full 256x256 px hardware SCR2 tilemap

BG_MODE_PROP = 0   # Retail GBA proportional non-wrapping stage vista
BG_MODE_REPEAT = 1 # Retail GBA 2D repeating interior wall ((cam >> 2) & 0xFF)

# Verified SA1 Europe (ASOP) ROM offsets for Zone 1-7 BG layers:
# (name, zone_key, tiles_off, tiles_bytes, tm_off, tm_w, tm_h, pal_off, row_start,
#  tile_period_cols, sky_key_dist2, mirror_half, col_start, chip1,
#  scroll_mode, base_x, span_x, base_y, span_y)
ZONE_ROM_SPECS = [
    ("z1_nghz",  "nghz",  0x634378,  6656, 0x635D78, 32, 32,  0x4AE574,  0, 32, 15000, False,  0, False, BG_MODE_PROP,    0, 96,  0,  32),
    ("z2_sbz",   "sbz",   0x636594,  5120, 0x637994, 32, 64,  0x4DD5D4, 40, 32,     0, False,  0, False, BG_MODE_PROP,    0, 96, 32,  16),
    ("z3_cpz",   "cpz",   0x6389B0,  4608, 0x639BB0, 32, 32,  0x50E08C,  0, 32,  4000, False,  0, False, BG_MODE_PROP,    0, 96,  0, 136),
    ("z4_imz",   "imz",   0x63A3CC, 16384, 0x63E3CC, 32, 64,  0x544840,  2, 32,     0, False,  0, False, BG_MODE_PROP,    0, 96,  0, 120),
    ("z5_aiz",   "aiz",   0x63F3E8,  9216, 0x6417E8, 30, 20,  0x57EF0C,  0, 32, 12000, False,  0, True,  BG_MODE_PROP,    0, 80,  0,  40),
    ("z6_erz",   "erz",   0x641CB4, 20480, 0x646CB4, 32, 128, 0x5B8D24,  0, 32,     0, False,  0, True,  BG_MODE_PROP,    0, 96,  0, 136),
    ("z6_caz",   "caz",   0x648CD0, 10240, 0x64B4D0, 64, 29,  0x5D7114,  0, 32,     0, False, 16, True,  BG_MODE_PROP,    0, 96,  0, 112),
    ("z7_xzone", "xzone", 0x64C36C, 20480, 0x65136C, 37, 23,  0x5F1574,  0, 32,     0, False,  5, True,  BG_MODE_PROP,    0, 96,  0,  56),
    ("z7_moon",  "moon",  0x651A30,  6656, 0x653430, 32, 20,  0x5F905C,  2, 32,     0, False,  0, True,  BG_MODE_PROP,   48,  0,  0,   0),
    ("z2_sbz2",  "sbz2",  0x636594,  5120, 0x637994, 32, 64,  0x4DD5D4,  0, 32,     0, False,  0, True,  BG_MODE_REPEAT,  0,  0,  0,   0),
    ("z4_imz_cavern", "imz_cavern", 0x63A3CC, 16384, 0x63E3CC, 32, 64, 0x544840, 32, 32, 0, False, 0, True, BG_MODE_PROP, 0, 96,  0, 120),
]

# Per-zone layout and border-continuity-aware L1 pruning rules matching retail GBA scroll laws:
ZONE_EXTRACTION_TUNING = {
    "z1_nghz": {
        "sky_key_max_row": 11,
        "split_row": 11,
        "region_split": True,
        "border_w": 3,
        "weight_fn": lambda ty, tx: 2.5 if (5 <= ty <= 10) else 1.0,
    },
    "z2_sbz": {
        "row_map": list(range(40, 60)) + [59] * 12,
        "border_w": 3,
        "weight_fn": lambda ty, tx: 3.0 if (10 <= ty <= 17) else 1.0,
    },
    "z2_sbz2": {
        # Retail StageBgUpdate_Zone2_Interior repeats rows 0..7 (64 px) vertically across BG3
        "row_map": list(range(0, 8)) * 4,
        "border_w": 4,
    },
    "z3_cpz": {
        "sky_key_max_row": 12,
        "split_row": 16,
        "region_split": True,
        "border_w": 6,
        "weight_fn": lambda ty, tx: 3.5 if (4 <= ty <= 11 and 3 <= tx <= 9) else (2.0 if (4 <= ty <= 7 or ty >= 24) else 1.0),
    },
    "z4_imz": {
        "row_map": list(range(2, 32)) + [31, 31],
        "split_row": 16,
        "region_split": True,
        "same_pal_remap": True,
        "border_w": 4,
        "weight_fn": lambda ty, tx: 0.4 if ty < 5 else (2.5 if 12 <= ty <= 24 else 1.5),
    },
    "z5_aiz": {
        # Native unpadded 30x20 (240x160) GBA vista; off-range cols 30..31 & rows 20..31 left empty
        "col_map": list(range(0, 30)) + [-1, -1],
        "row_map": list(range(0, 20)) + [-1] * 12,
        "sky_key_max_row": 10,
        "same_pal_remap": True,
        "border_w": 3,
        "weight_fn": lambda ty, tx: 4.0 if (ty >= 10 and tx >= 23) else (2.5 if (ty >= 10 and tx <= 14) else 1.0),
    },
    "z6_erz": {
        # Vertical rocket climb composite: 15 rows deep space stars (full 120px screen at space top)
        # -> 3 rows cloud deck -> 3 rows golden dusk -> 9 rows sunset + Egg Rocket tower -> 2 rows base
        "row_map": list(range(10, 25)) + list(range(34, 37)) + list(range(66, 69)) + list(range(98, 107)) + [107, 107],
        "split_row": 15,
        "region_split": True,
        "border_w": 3,
        "weight_fn": lambda ty, tx: 4.0 if (21 <= ty <= 29 and (16 <= tx <= 24 or 2 <= tx <= 7)) else 1.2,
    },
    "z6_caz": {
        # Centered 32x29 Cosmic Angel dome + reactor belts (cols 16..47, rows 0..28)
        "row_map": list(range(0, 29)) + [-1, -1, -1],
        "split_row": 12,
        "region_split": True,
        "border_w": 3,
        "weight_fn": lambda ty, tx: 2.0 if ty < 12 else 1.0,
    },
    "z4_imz_cavern": {
        "split_row": 17,
        "region_split": True,
        "same_pal_remap": True,
        "border_w": 4,
    },
    "z7_xzone": {
        # Unmirrored retail cols 5..36, rows 0..22: single Full Moon (tx=27..30, ty=1..3) + orbital continent coastline (ty=14..22)
        "row_map": list(range(0, 23)) + [-1] * 9,
        "split_row": 8,
        "region_split": True,
        "border_w": 4,
        "weight_fn": lambda ty, tx: 6.0 if (ty < 5 and tx >= 26) else (2.0 if ty >= 14 else 1.5),
    },
    "z7_moon": {
        "row_map": list(range(2, 20)) + [19] * 6 + [-1] * 8,
        "split_row": 9,
        "region_split": True,
        "border_w": 3,
        "weight_fn": lambda ty, tx: 2.5 if (ty < 9 and 11 <= tx <= 20) else 1.0,
    },
}

CHIP1_PRAGMA_BEGIN = """#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
#pragma section const f_const2
#endif"""

CHIP1_PRAGMA_END = """#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
#pragma section const f_const
#endif"""


def rgb_dist2(a: Tuple[int, int, int], b: Tuple[int, int, int]) -> int:
    dr = a[0] - b[0]
    dg = a[1] - b[1]
    db = a[2] - b[2]
    return dr * dr * 2 + dg * dg * 4 + db * db * 3


def rgb_l1(a: Tuple[int, int, int], b: Tuple[int, int, int]) -> int:
    return abs(a[0] - b[0]) * 2 + abs(a[1] - b[1]) * 4 + abs(a[2] - b[2]) * 3


def encode_k2ge_tile(idx64: Tuple[int, ...]) -> List[int]:
    words: List[int] = []
    for y in range(8):
        w = 0
        for x in range(8):
            px = idx64[y * 8 + x] & 3
            w |= px << (14 - x * 2)
        words.append(w)
    return words


def flip_idx64(idx64: Tuple[int, ...], hf: int, vf: int) -> Tuple[int, ...]:
    out = [0] * 64
    for y in range(8):
        sy = 7 - y if vf else y
        for x in range(8):
            sx = 7 - x if hf else x
            out[y * 8 + x] = idx64[sy * 8 + sx]
    return tuple(out)


def decode_4bpp_tile(buf: bytes, off: int) -> List[int]:
    px = [0] * 64
    for i in range(32):
        b = buf[off + i]
        px[i * 2] = b & 0x0F
        px[i * 2 + 1] = (b >> 4) & 0x0F
    return px


def build_8_palettes(
    cell_k2ges: List[List[int]],
    backdrop_k: int,
) -> List[Tuple[int, int, int, int]]:
    """Derive 8 K2GE 3-color+transparent palettes by greedy squared-RGB error minimization.

    Consumes exact 12-bit K2GE indices from cell_k2ges directly to avoid
    nibble-rounding drift (which shifted 0xFC0 -> 0xFD0 and polluted cloud palettes).
    """
    cand_set = set()
    freq: Dict[int, int] = {}
    tile_color_counts: List[List[Tuple[int, int]]] = []
    for tk2 in cell_k2ges:
        counts: Dict[int, int] = {}
        for k in tk2:
            if k < 0 or k == backdrop_k:
                continue
            counts[k] = counts.get(k, 0) + 1
            freq[k] = freq.get(k, 0) + 1
        if counts:
            items = sorted(counts.items(), key=lambda x: (-x[1], x[0]))
            tile_color_counts.append(items)
            top3 = sorted([c for c, _ in items[:3]], key=kpal.k2ge_luma)
            while len(top3) < 3:
                top3.append(top3[-1])
            cand_set.add((0, top3[0], top3[1], top3[2]))
            if len(items) >= 4:
                alt = sorted([items[0][0], items[1][0], items[3][0]], key=kpal.k2ge_luma)
                cand_set.add((0, alt[0], alt[1], alt[2]))
                cand_set.add(kpal.reduce_color_hist_to_3(counts))

    candidates = sorted(cand_set)
    if not candidates:
        return [(0, 0, 0, 0)] * 8

    all_k = sorted(freq.keys())
    k_rgb = {k: kpal.k2ge_to_rgb8(k) for k in all_k}

    def tile_err_for_pal(items: List[Tuple[int, int]], p: Tuple[int, int, int, int]) -> int:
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

    cand_costs: List[List[int]] = [
        [tile_err_for_pal(items, p) for items in tile_color_counts]
        for p in candidates
    ]

    n_tiles = len(tile_color_counts)
    best_per_tile = [1 << 60] * n_tiles
    chosen: List[Tuple[int, int, int, int]] = []
    chosen_idx = set()

    for _ in range(min(8, len(candidates))):
        best_ci = -1
        best_total = 1 << 62
        for ci in range(len(candidates)):
            if ci in chosen_idx:
                continue
            costs = cand_costs[ci]
            tot = 0
            for ti in range(n_tiles):
                c = costs[ti]
                b = best_per_tile[ti]
                tot += c if c < b else b
            if tot < best_total:
                best_total = tot
                best_ci = ci
        if best_ci < 0:
            break
        chosen_idx.add(best_ci)
        chosen.append(candidates[best_ci])
        costs = cand_costs[best_ci]
        for ti in range(n_tiles):
            if costs[ti] < best_per_tile[ti]:
                best_per_tile[ti] = costs[ti]

    top_global = [c for c, _ in sorted(freq.items(), key=lambda x: (-x[1], x[0]))]
    while len(chosen) < 8:
        c0 = top_global[0] if len(top_global) > 0 else 0x000
        c1 = top_global[1] if len(top_global) > 1 else c0
        c2 = top_global[2] if len(top_global) > 2 else c1
        chosen.append((0, c0, c1, c2))
    return chosen


def extract_zone_bg_from_rom(
    rom: bytes,
    name: str,
    zone_key: str,
    tiles_off: int,
    tiles_bytes: int,
    tm_off: int,
    tm_w: int,
    tm_h: int,
    pal_off: int,
    row_start: int,
    tile_period_cols: int = 32,
    sky_key_dist2: int = 0,
    mirror_half: bool = False,
    col_start: int = 0,
    chip1: bool = False,
    scroll_mode: int = BG_MODE_PROP,
    base_x: int = 0,
    span_x: int = 96,
    base_y: int = 0,
    span_y: int = 0,
) -> Tuple[str, int, List[int], List[int], List[int], int, bool, int, int, int, int, int]:
    """Extract a 32x32 SCR2 parallax tilemap directly from the SA1 Europe GBA ROM."""
    pal256_raw = struct.unpack_from("<256H", rom, pal_off)
    pal256_k2ge = [kpal.bgr555_to_k2ge(c) for c in pal256_raw]
    pal256_rgb = [kpal.k2ge_to_rgb8(k) for k in pal256_k2ge]
    bd_k = kpal.derive_backdrop_k2ge(pal256_k2ge, zone_key)

    n_src_tiles = tiles_bytes // 32
    tm = struct.unpack_from(f"<{tm_w * tm_h}H", rom, tm_off)

    # For opaque GBA BG layers (or Z2 exterior night city where pal256[0] is interior black 0x000
    # while exterior sky is 0x0211), derive the backdrop color accurately for clean transparency.
    if name == "z2_sbz":
        bd_k = 0x0211
    elif zone_key in ("caz", "xzone", "moon") and not kpal.get_override_map(zone_key, "backdrop"):
        opaque_counts: Dict[int, int] = {}
        has_trans = False
        tmp_cache: Dict[int, List[int]] = {}
        for e in tm:
            tid = e & 0x3FF
            sp = (e >> 12) & 0xF
            if tid >= n_src_tiles:
                has_trans = True
                break
            tpx = tmp_cache.get(tid)
            if tpx is None:
                tpx = decode_4bpp_tile(rom, tiles_off + tid * 32)
                tmp_cache[tid] = tpx
            for ci in tpx:
                if ci == 0:
                    has_trans = True
                else:
                    kc = pal256_k2ge[sp * 16 + ci]
                    opaque_counts[kc] = opaque_counts.get(kc, 0) + 1
        if not has_trans and opaque_counts:
            bd_k = max(opaque_counts.items(), key=lambda kv: (kv[1], -kv[0]))[0]

    backdrop_rgb = kpal.k2ge_to_rgb8(bd_k)

    tuning = ZONE_EXTRACTION_TUNING.get(name, {})
    sky_key_max_row = int(tuning.get("sky_key_max_row", BG_MAP_H))
    split_row = int(tuning.get("split_row", BG_MAP_H))
    col_map_split_row = int(tuning.get("col_map_split_row", split_row))
    region_split = bool(tuning.get("region_split", False))
    col_map = tuning.get("col_map")
    row_map = tuning.get("row_map")
    col_map_top = tuning.get("col_map_top")
    col_map_bot = tuning.get("col_map_bot")
    cell_overrides = tuning.get("cell_overrides", {})
    border_w = int(tuning.get("border_w", 3))
    weight_fn = tuning.get("weight_fn")
    same_pal_remap = bool(tuning.get("same_pal_remap", False))
    px_w = [
        border_w if (x == 0 or x == 7 or y == 0 or y == 7) else 1
        for y in range(8)
        for x in range(8)
    ]

    # Decode 32x32 cell grid into RGB lists from native GBA 4bpp tiles
    cell_rgbs: List[List[Tuple[int, int, int]]] = []
    cell_k2ges: List[List[int]] = []
    tile_cache: Dict[int, List[int]] = {}
    for ty in range(BG_MAP_H):
        row_sky_d2 = sky_key_dist2 if ty < sky_key_max_row else 0
        mapped_row = row_map[ty] if row_map is not None else (row_start + ty)
        for tx in range(BG_MAP_W):
            mir = 0
            abs_row = mapped_row
            if (ty, tx) in cell_overrides:
                ov_ty, src_tx, mir = cell_overrides[(ty, tx)]
                abs_row = row_start + ov_ty
            elif col_map is not None:
                col_entry = col_map[tx]
                src_tx, mir = col_entry if isinstance(col_entry, tuple) else (col_entry, 0)
            elif col_map_top is not None and ty < col_map_split_row:
                col_entry = col_map_top[tx]
                src_tx, mir = col_entry if isinstance(col_entry, tuple) else (col_entry, 0)
            elif col_map_bot is not None and ty >= col_map_split_row:
                col_entry = col_map_bot[tx]
                src_tx, mir = col_entry if isinstance(col_entry, tuple) else (col_entry, 0)
            elif mirror_half and ((tx // tile_period_cols) & 1):
                src_tx = col_start + (tile_period_cols - 1) - (tx % tile_period_cols)
                mir = 1
            else:
                src_tx = col_start + (tx % tile_period_cols)
            if abs_row < 0 or abs_row >= tm_h or src_tx < 0:
                cell_rgbs.append([backdrop_rgb] * 64)
                cell_k2ges.append([-1] * 64)
                continue
            src_tx %= tm_w
            e = tm[abs_row * tm_w + src_tx]
            tid = e & 0x3FF
            hf = ((e >> 10) & 1) ^ mir
            vf = (e >> 11) & 1
            sp = (e >> 12) & 0xF
            if tid >= n_src_tiles:
                cell_rgbs.append([backdrop_rgb] * 64)
                cell_k2ges.append([-1] * 64)
                continue
            tpx = tile_cache.get(tid)
            if tpx is None:
                tpx = decode_4bpp_tile(rom, tiles_off + tid * 32)
                tile_cache[tid] = tpx
            trgb: List[Tuple[int, int, int]] = []
            tk2: List[int] = []
            for y in range(8):
                sy = 7 - y if vf else y
                for x in range(8):
                    sx = 7 - x if hf else x
                    ci = tpx[sy * 8 + sx]
                    if ci == 0:
                        trgb.append(backdrop_rgb)
                        tk2.append(-1)
                    else:
                        kc = pal256_k2ge[sp * 16 + ci]
                        rgb = pal256_rgb[sp * 16 + ci]
                        if kc == bd_k or (row_sky_d2 > 0 and rgb_dist2(rgb, backdrop_rgb) <= row_sky_d2):
                            trgb.append(backdrop_rgb)
                            tk2.append(-1)
                        else:
                            trgb.append(rgb)
                            tk2.append(kc)
            cell_rgbs.append(trgb)
            cell_k2ges.append(tk2)

    pals = build_8_palettes(cell_k2ges, bd_k)
    pal_rgbs = [[kpal.k2ge_to_rgb8(c) for c in p] for p in pals]

    # Global color frequency so equal-error palette ties prefer the scene's dominant family
    global_k_freq: Dict[int, int] = {}
    for tk2 in cell_k2ges:
        for kc in tk2:
            if kc >= 0:
                global_k_freq[kc] = global_k_freq.get(kc, 0) + 1
    pal_fam_score = [sum(global_k_freq.get(p[c], 0) for c in (1, 2, 3)) for p in pals]

    # Quantize every cell to its lowest-error K2GE palette (tie-break by dominant color family)
    cell_quant: List[Tuple[Tuple[int, ...], int]] = []
    for trgb, tk2 in zip(cell_rgbs, cell_k2ges):
        if all(k < 0 for k in tk2):
            cell_quant.append((tuple([0] * 64), 0))
            continue
        best_err = 1 << 60
        best_fam = -1
        best_idx = tuple([0] * 64)
        best_pal = 0
        for pi, prgb in enumerate(pal_rgbs):
            err = 0
            idxs = [0] * 64
            for k, rgb in enumerate(trgb):
                if tk2[k] < 0:
                    idxs[k] = 0
                    continue
                d1 = rgb_dist2(rgb, prgb[1])
                d2 = rgb_dist2(rgb, prgb[2])
                d3 = rgb_dist2(rgb, prgb[3])
                m = d1
                bi = 1
                if d2 < m:
                    m, bi = d2, 2
                if d3 < m:
                    m, bi = d3, 3
                idxs[k] = bi
                err += m
            if err < best_err or (err == best_err and pal_fam_score[pi] > best_fam):
                best_err = err
                best_fam = pal_fam_score[pi]
                best_idx = tuple(idxs)
                best_pal = pi
        cell_quant.append((best_idx, best_pal))

    # Deduplicate with H/V flip into unique tiles
    uniq_tiles: List[Tuple[int, ...]] = []
    tile_lookup: Dict[Tuple[int, ...], Tuple[int, int, int]] = {}
    cell_map: List[Tuple[int, int, int, int]] = []  # (tid_or_-1, pal, hf, vf)
    for idx64, pi in cell_quant:
        if all(v == 0 for v in idx64):
            cell_map.append((-1, 0, 0, 0))
            continue
        hit = tile_lookup.get(idx64)
        if hit is not None:
            utid, hf, vf = hit
            cell_map.append((utid, pi, hf, vf))
        else:
            utid = len(uniq_tiles)
            uniq_tiles.append(idx64)
            for vf in (0, 1):
                for hf in (0, 1):
                    f = flip_idx64(idx64, hf, vf)
                    if f not in tile_lookup:
                        tile_lookup[f] = (utid, hf, vf)
            cell_map.append((utid, pi, 0, 0))

    pre_prune_count = len(uniq_tiles)

    # Iteratively prune lowest visual-error tiles until <= VRAM_BG_MAX_TILES (64).
    # Evaluate tile replacement error under tile i's own palette using border-weighted L1
    # perceptual error so sparse high-contrast stars cannot punch dark 8x8 cutout holes into
    # dithered sky/nebula/slope bands.
    if len(uniq_tiles) > VRAM_BG_MAX_TILES:
        n_u = len(uniq_tiles)
        use_w = [0.0] * n_u
        tile_pal_counts: List[Dict[int, int]] = [{} for _ in range(n_u)]
        tile_reg_counts: List[List[int]] = [[0, 0] for _ in range(n_u)]
        for ci, (utid, pi, _, _) in enumerate(cell_map):
            if utid >= 0:
                ty, tx = ci // BG_MAP_W, ci % BG_MAP_W
                use_w[utid] += float(weight_fn(ty, tx)) if weight_fn else 1.0
                tile_pal_counts[utid][pi] = tile_pal_counts[utid].get(pi, 0) + 1
                tile_reg_counts[utid][0 if ty < split_row else 1] += 1

        tile_pal = [max(d.items(), key=lambda kv: (kv[1], -kv[0]))[0] for d in tile_pal_counts]
        tile_reg = [0 if c[0] >= c[1] else 1 for c in tile_reg_counts]

        flips_idx = [
            [flip_idx64(uniq_tiles[u], hf, vf) for vf in (0, 1) for hf in (0, 1)]
            for u in range(n_u)
        ]

        dist_mat: List[List[float]] = [[1e30] * n_u for _ in range(n_u)]
        for i in range(n_u):
            pi = tile_pal[i]
            prgb = pal_rgbs[pi]
            c4 = [backdrop_rgb, prgb[1], prgb[2], prgb[3]]
            lut = [[rgb_l1(c4[a], c4[b]) for b in range(4)] for a in range(4)]
            ti_idx = uniq_tiles[i]
            for j in range(n_u):
                if i == j:
                    continue
                if region_split and tile_reg[i] != tile_reg[j]:
                    continue
                best_d = 1 << 60
                for jf in flips_idx[j]:
                    d = 0
                    for k in range(64):
                        d += lut[ti_idx[k]][jf[k]] * px_w[k]
                        if d >= best_d:
                            break
                    if d < best_d:
                        best_d = d
                dist_mat[i][j] = float(best_d)

        active = [True] * n_u
        weights = list(use_w)
        n_active = n_u
        while n_active > VRAM_BG_MAX_TILES:
            best_drop = -1
            best_target = -1
            best_cost = 1e30
            for i in range(n_u):
                if not active[i]:
                    continue
                di = dist_mat[i]
                min_d = 1e30
                min_j = -1
                for j in range(n_u):
                    if j != i and active[j] and di[j] < min_d:
                        min_d = di[j]
                        min_j = j
                if min_j < 0:
                    continue
                cost = weights[i] * min_d
                if cost < best_cost:
                    best_cost = cost
                    best_drop = i
                    best_target = min_j
            active[best_drop] = False
            weights[best_target] += weights[best_drop]
            n_active -= 1

        kept = [i for i in range(n_u) if active[i]]
        kept_tiles = [uniq_tiles[k] for k in kept]
        kept_regs = [tile_reg[k] for k in kept]

        reg_pals: List[set] = [set(), set()]
        for ci, (u, p, _, _) in enumerate(cell_map):
            if u >= 0:
                reg_pals[0 if (ci // BG_MAP_W) < split_row else 1].add(p)

        kept_variants: List[Tuple[int, int, int, int, int, List[Tuple[int, int, int]]]] = []
        for new_i, k_old in enumerate(kept):
            t = uniq_tiles[k_old]
            kreg = kept_regs[new_i]
            for vf in (0, 1):
                for hf in (0, 1):
                    tf = flip_idx64(t, hf, vf)
                    for kp in range(len(pal_rgbs)):
                        prgb = pal_rgbs[kp]
                        kept_variants.append((new_i, kp, hf, vf, kreg, [backdrop_rgb if ci == 0 else prgb[ci] for ci in tf]))

        old_to_new = {old: new_i for new_i, old in enumerate(kept)}
        new_cell_map: List[Tuple[int, int, int, int]] = []
        for cell_i, (u, p, hf, vf) in enumerate(cell_map):
            if u < 0:
                new_cell_map.append((-1, 0, 0, 0))
            elif u in old_to_new:
                new_cell_map.append((old_to_new[u], p, hf, vf))
            else:
                src_rgb = cell_rgbs[cell_i]
                creg = 0 if (cell_i // BG_MAP_W) < split_row else 1
                best_d = 1 << 60
                best_entry = (0, 0, 0, 0)
                found_restricted = False
                for new_i, kp, khf, kvf, kreg, dst_rgb in kept_variants:
                    if same_pal_remap and kp != p:
                        continue
                    if region_split and (kp not in reg_pals[creg] or kreg != creg):
                        continue
                    d = 0
                    for k in range(64):
                        d += rgb_l1(src_rgb[k], dst_rgb[k]) * px_w[k]
                        if d >= best_d:
                            break
                    if d < best_d:
                        best_d = d
                        best_entry = (new_i, kp, khf, kvf)
                        found_restricted = True
                if not found_restricted:
                    for new_i, kp, khf, kvf, _kreg, dst_rgb in kept_variants:
                        d = 0
                        for k in range(64):
                            d += rgb_l1(src_rgb[k], dst_rgb[k]) * px_w[k]
                            if d >= best_d:
                                break
                        if d < best_d:
                            best_d = d
                            best_entry = (new_i, kp, khf, kvf)
                new_cell_map.append(best_entry)
        uniq_tiles = kept_tiles
        cell_map = new_cell_map

    scr2_words: List[int] = []
    for utid, pi, hf, vf in cell_map:
        if utid < 0:
            scr2_words.append(0)
        else:
            tid = VRAM_BG_BASE + utid
            pal = SCR2_PAL_BASE + pi
            scr2_words.append((hf << 15) | (vf << 14) | ((pal & 0xF) << 9) | (tid & 0x1FF))

    tile_words: List[int] = []
    for t in uniq_tiles:
        tile_words.extend(encode_k2ge_tile(t))
    flat_pals: List[int] = []
    for p in pals:
        flat_pals.extend(p)

    PREV_DIR.mkdir(parents=True, exist_ok=True)
    prev = Image.new("RGB", (BG_MAP_W * 8, BG_MAP_H * 8), backdrop_rgb)
    ppx = prev.load()
    for ty in range(BG_MAP_H):
        for tx in range(BG_MAP_W):
            utid, pi, hf, vf = cell_map[ty * BG_MAP_W + tx]
            if utid < 0:
                continue
            t = flip_idx64(uniq_tiles[utid], hf, vf)
            prgb = pal_rgbs[pi]
            for y in range(8):
                for x in range(8):
                    ci = t[y * 8 + x]
                    if ci != 0:
                        ppx[tx * 8 + x, ty * 8 + y] = prgb[ci]
    prev.save(PREV_DIR / f"parallax_{name}.png")
    wrap2x = Image.new("RGB", (BG_MAP_W * 16, BG_MAP_H * 8), backdrop_rgb)
    wrap2x.paste(prev, (0, 0))
    wrap2x.paste(prev, (BG_MAP_W * 8, 0))
    wrap2x.resize((BG_MAP_W * 16 * 3, BG_MAP_H * 8 * 3), Image.NEAREST).save(
        PREV_DIR / f"parallax_{name}_wrap2x_3x.png"
    )

    print(
        f"[parallax] {name}: {len(uniq_tiles)}/{VRAM_BG_MAX_TILES} VRAM tiles "
        f"(pruned from {pre_prune_count}), {len(tile_words)*2} B tiles, {len(scr2_words)*2} B map "
        f"[mode={'REPEAT' if scroll_mode == BG_MODE_REPEAT else 'PROP'} x={base_x}+{span_x} y={base_y}+{span_y}]"
        + (" [chip1:f_const2]" if chip1 else "")
    )
    return name, len(uniq_tiles), flat_pals, tile_words, scr2_words, pre_prune_count, chip1, scroll_mode, base_x, span_x, base_y, span_y


def fmt_u8(name: str, arr: List[int]) -> str:
    body = ", ".join(f"{v}u" for v in arr)
    return f"const sn_u8 {name}[{len(arr)}] = {{ {body} }};"


def fmt_u16(name: str, arr: List[int], per_line: int = 16) -> str:
    lines = [f"const sn_u16 {name}[{len(arr)}] = {{"]
    for i in range(0, len(arr), per_line):
        lines.append("    " + ", ".join(f"0x{v:04X}u" for v in arr[i : i + per_line]) + ",")
    lines.append("};")
    return "\n".join(lines)


def main() -> int:
    rom, rom_sha = provenance.verify_and_read(SA1_EU_ROM, "sa1")
    sources = [
        (SA1_EU_ROM, rom_sha),
        kpal.DEFAULT_OVERRIDES_PATH,
    ]

    results = []
    prune_notes: List[str] = []
    for spec in ZONE_ROM_SPECS:
        name, ntiles, pals, tiles, smap, pre_cnt, chip1, smode, bx, sx, by, sy = extract_zone_bg_from_rom(rom, *spec)
        results.append((name, ntiles, pals, tiles, smap, chip1, smode, bx, sx, by, sy))
        prune_notes.append(f"{name}: {pre_cnt} -> {ntiles} tiles (max {VRAM_BG_MAX_TILES})")

    GEN_DIR.mkdir(parents=True, exist_ok=True)
    h_path = GEN_DIR / "zone_parallax_bg.h"
    c_path = GEN_DIR / "zone_parallax_bg.c"

    h_lines = [
        "#ifndef ZONE_PARALLAX_BG_H",
        "#define ZONE_PARALLAX_BG_H",
        "",
        '#include "../../src/core/sn_types.h"',
        "",
        f"#define SN_BG_VRAM_BASE   {VRAM_BG_BASE}u",
        f"#define SN_BG_PAL_BASE    {SCR2_PAL_BASE}u",
        f"#define SN_BG_MAP_W       {BG_MAP_W}u",
        f"#define SN_BG_MAP_H       {BG_MAP_H}u",
        f"#define SN_BG_ZONE_COUNT  {len(results)}u",
        "#define SN_BG_Z6_ERZ      5u",
        "#define SN_BG_Z6_CAZ      6u",
        "#define SN_BG_Z7_XZONE    7u",
        "#define SN_BG_Z7_MOON     8u",
        "#define SN_BG_Z2_SBZ2     9u",
        "#define SN_BG_Z4_IMZ_CAVERN 10u",
        "",
        "#define SN_BG_MODE_PROP   0u",
        "#define SN_BG_MODE_REPEAT 1u",
        "",
        "typedef struct SnParallaxBgDesc {",
        "    const sn_u16 *pals;       /* 8 palettes x 4 BGR444 = 32 u16 */",
        "    const sn_u16 *tiles;      /* tile_count x 8 u16 */",
        "    sn_u16        tile_count;",
        "    const sn_u16 *map;        /* 32x32 ready-to-write SCR2 entries */",
        "} SnParallaxBgDesc;",
        "",
        f"extern const SnParallaxBgDesc g_sn_parallax_bgs[{len(results)}];",
        f"extern const sn_u8 g_sn_bg_mode[{len(results)}];",
        f"extern const sn_u8 g_sn_bg_base_x[{len(results)}];",
        f"extern const sn_u8 g_sn_bg_span_x[{len(results)}];",
        f"extern const sn_u8 g_sn_bg_base_y[{len(results)}];",
        f"extern const sn_u8 g_sn_bg_span_y[{len(results)}];",
        "",
        "#endif /* ZONE_PARALLAX_BG_H */",
        "",
    ]
    h_path.write_text("\n".join(h_lines), encoding="utf-8", newline="\n")
    provenance.stamp(h_path, sources, generator="tools/extract_parallax_bg.py", notes=prune_notes)

    c_parts = [
        '#include "zone_parallax_bg.h"',
    ]
    for name, ntiles, pals, tiles, smap, chip1, _sm, _bx, _sx, _by, _sy in results:
        if chip1:
            c_parts.append(CHIP1_PRAGMA_BEGIN)
        c_parts.append(fmt_u16(f"s_bg_{name}_pals", pals, 4))
        c_parts.append(fmt_u16(f"s_bg_{name}_tiles", tiles, 16))
        c_parts.append(fmt_u16(f"s_bg_{name}_map", smap, 16))
        if chip1:
            c_parts.append(CHIP1_PRAGMA_END)

    desc_lines = [f"const SnParallaxBgDesc g_sn_parallax_bgs[{len(results)}] = {{"]
    for name, ntiles, _p, _t, _m, _c1, _sm, _bx, _sx, _by, _sy in results:
        desc_lines.append(f"    {{ s_bg_{name}_pals, s_bg_{name}_tiles, {ntiles}u, s_bg_{name}_map }},")
    desc_lines.append("};")
    c_parts.append("\n".join(desc_lines))
    c_parts.append(fmt_u8("g_sn_bg_mode", [r[6] for r in results]))
    c_parts.append(fmt_u8("g_sn_bg_base_x", [r[7] for r in results]))
    c_parts.append(fmt_u8("g_sn_bg_span_x", [r[8] for r in results]))
    c_parts.append(fmt_u8("g_sn_bg_base_y", [r[9] for r in results]))
    c_parts.append(fmt_u8("g_sn_bg_span_y", [r[10] for r in results]))
    c_path.write_text("\n\n".join(c_parts) + "\n", encoding="utf-8", newline="\n")
    provenance.stamp(c_path, sources, generator="tools/extract_parallax_bg.py", notes=prune_notes)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
