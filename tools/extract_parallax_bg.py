#!/usr/bin/env python3
"""
extract_parallax_bg.py - Extract authentic SA1 Zone 1-3 SCR2 parallax backgrounds
from sa2-main.zip into K2GE 2bpp VRAM tiles (slots 256..319, max 64 tiles/zone)
and 32x16 scrolling tilemaps using SCR2 palettes 4..11 (leaving UI palettes 0..2 intact).
"""

from __future__ import annotations

import hashlib
import io
import pathlib
import struct
import sys
import zipfile
from typing import Dict, List, Tuple

from PIL import Image

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
SA2_ZIP = REPO_ROOT / "reference" / "sonic_advance" / "sa2-main.zip"
GEN_DIR = REPO_ROOT / "build" / "gen_assets"
PREV_DIR = REPO_ROOT / "build" / "ngpc_preview"

VRAM_BG_BASE = 256
VRAM_BG_MAX_TILES = 64
SCR2_PAL_BASE = 4  # Palettes 4..11 (8 palettes); 0..2 reserved for ui_overlay
BG_MAP_W = 32
BG_MAP_H = 16      # 256x128 px (covers 160x120 LetterBox cleanly)

ZONE_SPECS = [
    ("z1_nghz", 1, "e625309c5d0e2a01", 0),   # rows 0..15: sky, clouds, islands, ocean
    ("z2_sbz",  2, "928f20291134af44", 0),   # rows 0..15: Secret Base industrial interior
    ("z3_cpz",  3, "863271f2d15887c4", 0),   # rows 0..15: Casino Paradise night skyline & lights
    ("z4_imz",  4, "c028eac64a914f2a", 12),  # rows 12..27: Ice Mountain snow peaks & pines
]


def parse_jasc_pal(raw: bytes) -> List[Tuple[int, int, int]]:
    lines = [l.strip() for l in raw.decode("ascii", errors="replace").splitlines() if l.strip()]
    assert lines[0] == "JASC-PAL"
    cnt = int(lines[2])
    out: List[Tuple[int, int, int]] = []
    for l in lines[3 : 3 + cnt]:
        r, g, b = (int(x) for x in l.split()[:3])
        out.append((r, g, b))
    return out


def rgb_to_k2ge(r: int, g: int, b: int) -> int:
    r4 = min(15, (r + 8) >> 4)
    g4 = min(15, (g + 8) >> 4)
    b4 = min(15, (b + 8) >> 4)
    return (b4 << 8) | (g4 << 4) | r4


def k2ge_to_rgb(c: int) -> Tuple[int, int, int]:
    r = (c & 0xF) * 17
    g = ((c >> 4) & 0xF) * 17
    b = ((c >> 8) & 0xF) * 17
    return (r, g, b)


def rgb_dist2(a: Tuple[int, int, int], b: Tuple[int, int, int]) -> int:
    dr = a[0] - b[0]
    dg = a[1] - b[1]
    db = a[2] - b[2]
    return dr * dr * 2 + dg * dg * 4 + db * db * 3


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


def build_8_palettes(tiles_rgb: List[List[Tuple[int, int, int]]], backdrop_rgb: Tuple[int, int, int]) -> List[Tuple[int, int, int, int]]:
    """Derive 8 K2GE 3-color+transparent palettes by greedy error minimization across all cells."""
    bd_k = rgb_to_k2ge(*backdrop_rgb)
    # Collect unique candidate 3-color palettes from every tile's top-3 non-backdrop colors
    cand_set = set()
    freq: Dict[int, int] = {}
    tile_color_counts: List[List[Tuple[int, int]]] = []  # per tile: [(k2ge_color, count), ...]
    for trgb in tiles_rgb:
        counts: Dict[int, int] = {}
        for rgb in trgb:
            k = rgb_to_k2ge(*rgb)
            if k == bd_k:
                continue
            counts[k] = counts.get(k, 0) + 1
            freq[k] = freq.get(k, 0) + 1
        if counts:
            items = sorted(counts.items(), key=lambda x: -x[1])
            tile_color_counts.append(items)
            top3 = sorted(c for c, _ in items[:3])
            while len(top3) < 3:
                top3.append(top3[-1])
            cand_set.add((0, top3[0], top3[1], top3[2]))
            # Also add top-2 + 4th color if tile has 4+ colors (helps sky+cloud transitions)
            if len(items) >= 4:
                alt = sorted([items[0][0], items[1][0], items[3][0]])
                cand_set.add((0, alt[0], alt[1], alt[2]))

    candidates = sorted(cand_set)
    if not candidates:
        return [(0, 0, 0, 0)] * 8

    # Precompute K2GE color RGBs and pairwise distance cache
    all_k = sorted(freq.keys())
    k_rgb = {k: k2ge_to_rgb(k) for k in all_k}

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

    # Precompute cost matrix: cand_costs[ci][ti]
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

    top_global = [c for c, _ in sorted(freq.items(), key=lambda x: -x[1])]
    while len(chosen) < 8:
        c0 = top_global[0] if len(top_global) > 0 else 0x000
        c1 = top_global[1] if len(top_global) > 1 else c0
        c2 = top_global[2] if len(top_global) > 2 else c1
        chosen.append((0, c0, c1, c2))
    return chosen


def extract_zone_bg(z: zipfile.ZipFile, name: str, znum: int, sha_prefix: str, row_start: int):
    base = f"sa2-main/data/sa1/maps/zone_{znum}/act_1/tilemaps/"
    png_bytes = z.read(base + "bg/tiles.png")
    got_sha = hashlib.sha256(png_bytes).hexdigest()
    if not got_sha.startswith(sha_prefix):
        raise RuntimeError(f"{name} bg/tiles.png SHA mismatch: {got_sha} vs {sha_prefix}")

    pal256 = parse_jasc_pal(z.read(base + "fg/palette.pal"))
    if znum == 4:
        # Zone 4 GBA BG uses bg/palette.pal[0] alpine sky blue (0,139,213) and fills SP4[1..3]
        # with snow-white clouds/peaks at runtime via zone_4.inc.c
        bg_pal = parse_jasc_pal(z.read(base + "bg/palette.pal"))
        sky_rgb = bg_pal[0]
        pal256[0] = sky_rgb
        pal256[4 * 16 + 1] = (255, 255, 255)
        pal256[4 * 16 + 2] = (213, 230, 255)
        pal256[4 * 16 + 3] = (172, 197, 255)
        pal256[4 * 16 + 4] = sky_rgb
        pal256[5 * 16 + 1] = (255, 255, 255)
        pal256[5 * 16 + 2] = (213, 230, 255)
        pal256[5 * 16 + 3] = (172, 197, 255)
        pal256[5 * 16 + 4] = (115, 180, 230)
    tm_raw = z.read(base + "bg/tilemap.tilemap2")
    tm = struct.unpack(f"<{len(tm_raw)//2}H", tm_raw)
    img = Image.open(io.BytesIO(png_bytes)).convert("L")
    px_data = list(img.getdata())
    n_src_tiles = img.height // 8

    # Render 32x16 tiles into RGB lists
    backdrop_rgb = pal256[0]
    bd_k = rgb_to_k2ge(*backdrop_rgb)
    cell_rgbs: List[List[Tuple[int, int, int]]] = []
    for ty in range(BG_MAP_H):
        for tx in range(BG_MAP_W):
            e = tm[(row_start + ty) * BG_MAP_W + tx]
            tid = e & 0x3FF
            hf = (e >> 10) & 1
            vf = (e >> 11) & 1
            sp = (e >> 12) & 0xF
            trgb: List[Tuple[int, int, int]] = []
            if tid >= n_src_tiles:
                trgb = [backdrop_rgb] * 64
            else:
                base_y = tid * 8
                for y in range(8):
                    sy = 7 - y if vf else y
                    row_off = (base_y + sy) * 8
                    for x in range(8):
                        sx = 7 - x if hf else x
                        ci = px_data[row_off + sx] // 17
                        if ci == 0:
                            trgb.append(backdrop_rgb)
                        else:
                            trgb.append(pal256[sp * 16 + ci])
            cell_rgbs.append(trgb)

    pals = build_8_palettes(cell_rgbs, backdrop_rgb)
    pal_rgbs = [[k2ge_to_rgb(c) for c in p] for p in pals]

    # Quantize every cell to best palette (only exact backdrop pixels use index 0 transparent,
    # so clouds on darker sky gradient bands never get bright cyan rectangular cutouts!)
    cell_quant: List[Tuple[Tuple[int, ...], int]] = []
    for trgb in cell_rgbs:
        if all(rgb_to_k2ge(*c) == bd_k for c in trgb):
            cell_quant.append((tuple([0] * 64), 0))
            continue
        best_err = 1 << 60
        best_idx = tuple([0] * 64)
        best_pal = 0
        for pi, prgb in enumerate(pal_rgbs):
            err = 0
            idxs = [0] * 64
            for k, rgb in enumerate(trgb):
                if rgb_to_k2ge(*rgb) == bd_k:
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
            if err < best_err:
                best_err = err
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

    # If > 64 unique tiles, iteratively prune the tile with minimum total visual error increase
    # (preserves distinct cloud/island silhouettes while merging near-identical wave/sky tiles!)
    if len(uniq_tiles) > VRAM_BG_MAX_TILES:
        n_u = len(uniq_tiles)
        use_cnt = [0] * n_u
        tile_pal_sample = [0] * n_u
        for utid, pi, _, _ in cell_map:
            if utid >= 0:
                use_cnt[utid] += 1
                tile_pal_sample[utid] = pi

        # Precompute RGB pixels for every unique tile (with its representative palette)
        uniq_rgbs = [
            [backdrop_rgb if ci == 0 else pal_rgbs[tile_pal_sample[u]][ci] for ci in uniq_tiles[u]]
            for u in range(n_u)
        ]

        # Pairwise symmetric distance matrix (considering H-flip too)
        dist_mat: List[List[int]] = [[0] * n_u for _ in range(n_u)]
        uniq_rgbs_hf = [
            [uniq_rgbs[u][y * 8 + (7 - x)] for y in range(8) for x in range(8)]
            for u in range(n_u)
        ]
        for i in range(n_u):
            ri = uniq_rgbs[i]
            for j in range(i + 1, n_u):
                rj = uniq_rgbs[j]
                d0 = sum(rgb_dist2(a, b) for a, b in zip(ri, rj))
                dh = sum(rgb_dist2(a, b) for a, b in zip(ri, uniq_rgbs_hf[j]))
                d = d0 if d0 < dh else dh
                dist_mat[i][j] = d
                dist_mat[j][i] = d

        active = [True] * n_u
        weights = list(use_cnt)
        n_active = n_u
        while n_active > VRAM_BG_MAX_TILES:
            best_drop = -1
            best_target = -1
            best_cost = 1 << 62
            for i in range(n_u):
                if not active[i]:
                    continue
                di = dist_mat[i]
                min_d = 1 << 60
                min_j = -1
                for j in range(n_u):
                    if j != i and active[j] and di[j] < min_d:
                        min_d = di[j]
                        min_j = j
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
        kept_pals = [tile_pal_sample[k] for k in kept]
        # Precompute RGB for kept tiles (normal and H-flipped) with their representative palette
        kept_variants: List[Tuple[int, int, int, List[Tuple[int, int, int]]]] = []
        for new_i, k_old in enumerate(kept):
            t = uniq_tiles[k_old]
            kp = kept_pals[new_i]
            prgb = pal_rgbs[kp]
            kept_variants.append((new_i, kp, 0, [backdrop_rgb if ci == 0 else prgb[ci] for ci in t]))
            th = flip_idx64(t, 1, 0)
            kept_variants.append((new_i, kp, 1, [backdrop_rgb if ci == 0 else prgb[ci] for ci in th]))

        old_to_new = {old: new_i for new_i, old in enumerate(kept)}
        new_cell_map: List[Tuple[int, int, int, int]] = []
        for cell_i, (u, p, hf, vf) in enumerate(cell_map):
            if u < 0:
                new_cell_map.append((-1, 0, 0, 0))
            elif u in old_to_new:
                new_cell_map.append((old_to_new[u], p, hf, vf))
            else:
                src_rgb = cell_rgbs[cell_i]
                best_d = 1 << 60
                best_entry = (0, 0, 0, 0)
                for new_i, kp, khf, dst_rgb in kept_variants:
                    d = sum(rgb_dist2(a, b) for a, b in zip(src_rgb, dst_rgb))
                    if d < best_d:
                        best_d = d
                        best_entry = (new_i, kp, khf, 0)
                new_cell_map.append(best_entry)
        uniq_tiles = kept_tiles
        cell_map = new_cell_map

    # Build K2GE SCR2 map words (tile 0 for transparent, else VRAM_BG_BASE + utid)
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

    # Render preview PNG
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

    print(f"[parallax] {name}: {len(uniq_tiles)}/{VRAM_BG_MAX_TILES} VRAM tiles ({len(tile_words)*2} B), map {len(scr2_words)*2} B")
    return name, len(uniq_tiles), flat_pals, tile_words, scr2_words


def fmt_u16(name: str, arr: List[int], per_line: int = 16) -> str:
    lines = [f"const sn_u16 {name}[{len(arr)}] = {{"]
    for i in range(0, len(arr), per_line):
        lines.append("    " + ", ".join(f"0x{v:04X}u" for v in arr[i : i + per_line]) + ",")
    lines.append("};")
    return "\n".join(lines)


def _pack_clean_scene(
    name: str,
    backdrop_k2ge: int,
    pals: List[Tuple[int, int, int, int]],
    cell_grid: List[Tuple[Tuple[int, ...], int]],
) -> Tuple[str, int, List[int], List[int], List[int]]:
    """Deduplicate a hand-composed 32x16 K2GE tile scene (asserting <= 64 tiles, ZERO lossy merges!)."""
    assert len(pals) == 8
    assert len(cell_grid) == BG_MAP_W * BG_MAP_H
    backdrop_rgb = k2ge_to_rgb(backdrop_k2ge)
    pal_rgbs = [[k2ge_to_rgb(c) for c in p] for p in pals]

    uniq_tiles: List[Tuple[int, ...]] = []
    tile_lookup: Dict[Tuple[int, ...], Tuple[int, int, int]] = {}
    cell_map: List[Tuple[int, int, int, int]] = []

    for idx64, pi in cell_grid:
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

    assert len(uniq_tiles) <= VRAM_BG_MAX_TILES, f"{name} exceeded 64 tiles ({len(uniq_tiles)})!"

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
    print(f"[parallax] {name} (clean): {len(uniq_tiles)}/{VRAM_BG_MAX_TILES} VRAM tiles ({len(tile_words)*2} B), map {len(scr2_words)*2} B")
    return name, len(uniq_tiles), flat_pals, tile_words, scr2_words


def build_clean_z1_nghz() -> Tuple[str, int, List[int], List[int], List[int]]:
    """Clean, zero-patchwork Neo Green Hill parallax (128px repeating cloud bank + islands + ocean)."""
    # Authentic SA1 NGHZ K2GE 0x0BGR colors:
    # Backdrop = 0x0FC0 (bright tropical sky cyan)
    # Pal 0: Sky gradient (0=sky_top 0x0FC0, 1=sky_mid 0x0FA0, 2=sky_deep 0x0F80, 3=horizon_mint 0x0CC8)
    # Pal 1: Cloud on sky_deep (1=sky_deep 0x0F80, 2=cloud_cream 0x0CFF, 3=cloud_tan 0x0ADE)
    # Pal 2: Cloud body & shadow on horizon_mint (1=horizon_mint 0x0CC8, 2=cloud_cream 0x0CFF, 3=cloud_shadow 0x09A7)
    # Pal 3: Cloud transition (1=cloud_cream 0x0CFF, 2=cloud_tan 0x0ADE, 3=cloud_shadow 0x09A7)
    # Pal 4: Distant island on horizon_mint (1=horizon_mint 0x0CC8, 2=island_blue 0x0FA4, 3=island_crest 0x0FFF)
    # Pal 5: Ocean waves (1=ocean_white 0x0FFF, 2=ocean_cyan 0x0FD4, 3=ocean_deep 0x0FA0)
    # Pal 6: Upper wispy cloud on sky_mid (1=sky_mid 0x0FA0, 2=cloud_cream 0x0CFF, 3=cloud_tan 0x0ADE)
    # Pal 7: Horizon mist + ocean foam (1=ocean_white 0x0FFF, 2=ocean_cyan 0x0FD4, 3=horizon_mint 0x0CC8)
    pals = [
        (0, 0x0FA0, 0x0F80, 0x0CC8),  # 0: sky gradient
        (0, 0x0F80, 0x0CFF, 0x0ADE),  # 1: cloud top against deep sky
        (0, 0x0CC8, 0x0CFF, 0x09A7),  # 2: cloud base against mint horizon
        (0, 0x0CFF, 0x0ADE, 0x09A7),  # 3: cloud interior (cream/tan/shadow)
        (0, 0x0CC8, 0x0FA4, 0x0FFF),  # 4: distant ocean island
        (0, 0x0FFF, 0x0FD4, 0x0FA0),  # 5: sparkling ocean waves
        (0, 0x0FA0, 0x0CFF, 0x0ADE),  # 6: high cirrus cloud on mid sky
        (0, 0x0FFF, 0x0FD4, 0x0CC8),  # 7: horizon surf
    ]

    # Compose a crisp 128x128 repeating pixel canvas (tiles repeat every 16 cols -> guaranteed <= 64 tiles!)
    W, H = 128, 128
    # Semantic color codes per pixel:
    # 0=sky_top, 1=sky_mid, 2=sky_deep, 3=horizon_mint, 4=cloud_cream, 5=cloud_tan, 6=cloud_shadow,
    # 7=island_blue, 8=island_crest, 9=ocean_white, 10=ocean_cyan, 11=ocean_deep
    canvas = [[0] * W for _ in range(H)]

    # 1. Smooth horizontal sky gradient + clean Bayer-2 dither transitions (rows 0..87)
    for y in range(88):
        for x in range(W):
            if y < 12:
                c = 0
            elif y < 16:
                c = 1 if ((x + y) & 1) == 0 else 0
            elif y < 28:
                c = 1
            elif y < 32:
                c = 2 if ((x + y) & 1) == 0 else 1
            elif y < 48:
                c = 2
            elif y < 52:
                c = 3 if ((x + y) & 1) == 0 else 2
            else:
                c = 3
            canvas[y][x] = c

    # 2. Clean billowing cumulus cloud bank (repeating smoothly over W=128)
    # Profile of cloud top y(x) using rounded parabolic domes
    domes = [
        (24, 52, 22, 14),
        (46, 44, 24, 18),
        (70, 48, 26, 16),
        (94, 56, 20, 12),
        (114, 60, 18, 10),
        (-14, 60, 18, 10),  # wrap-around partner
    ]
    for x in range(W):
        top_y = 76
        for cx, cy, rx, ry in domes:
            dx = (x - cx) / rx
            if abs(dx) < 1.0:
                dy = int(ry * ((1.0 - dx * dx) ** 0.5))
                cand = cy - dy
                if cand < top_y:
                    top_y = cand
        # Fill cloud from top_y down to y=78
        for y in range(max(32, top_y), 78):
            depth = y - top_y
            if depth <= 3:
                canvas[y][x] = 4  # bright cream rim
            elif depth <= 10:
                # Soft sculpted tan mid-tone with bright puffs
                puff = ((x + (y >> 1)) % 16) < 6 and depth < 8
                canvas[y][x] = 4 if puff else 5
            elif y >= 71:
                canvas[y][x] = 6  # soft flat teal-grey cloud underside
            elif y >= 67 and ((x + (y & 1) * 4) % 8 < 5):
                canvas[y][x] = 6  # gentle rounded shadow band
            else:
                canvas[y][x] = 5  # smooth warm tan cloud body

    # 3. Distant blue tropical island domes sitting on the horizon (y=74..87, tile-aligned for H-flip reuse)
    islands = [(24, 88, 16, 10), (104, 88, 16, 10)]
    for x in range(W):
        for cx, by, rx, ry in islands:
            dx = (x - cx) / rx
            if abs(dx) < 1.0:
                h = int(ry * ((1.0 - dx * dx) ** 0.5))
                top_y = by - h
                for y in range(top_y, 88):
                    if y - top_y <= 2 and dx < 0.2:
                        canvas[y][x] = 8  # sunlit white crest
                    else:
                        canvas[y][x] = 7  # azure island body

    # 4. Crisp sparkling SA1 ocean waves (y=88..127, 32px horizontal repeat)
    for y in range(88, 128):
        row = y - 88
        for x in range(W):
            if row < 3:
                # Bright horizon surf line
                canvas[y][x] = 9 if ((x + row * 3) % 8) < 5 else 10
            else:
                # Perspective-widening sparkling wave bars (16px tileable repeat)
                band = row // 4
                phase = (x + band * 5) % 16
                if (row & 1) == 0 and phase < (4 + band // 2):
                    canvas[y][x] = 9  # white sparkle
                elif ((x + row * 5) % 8) < 3:
                    canvas[y][x] = 11  # deep blue wave trough
                else:
                    canvas[y][x] = 10  # bright cyan water

    # Map each 8x8 tile cell in the 16x16 repeating block to its exact matching palette (0..7)
    pal_semantic = [
        (0, 1, 2, 3),    # Pal 0
        (0, 2, 4, 5),    # Pal 1
        (0, 3, 4, 6),    # Pal 2
        (0, 4, 5, 6),    # Pal 3
        (0, 3, 7, 8),    # Pal 4
        (0, 9, 10, 11),  # Pal 5
        (0, 1, 4, 5),    # Pal 6
        (0, 9, 10, 3),   # Pal 7
    ]
    sem_rgb = [
        k2ge_to_rgb(0x0FC0), k2ge_to_rgb(0x0FA0), k2ge_to_rgb(0x0F80), k2ge_to_rgb(0x0CC8),
        k2ge_to_rgb(0x0CFF), k2ge_to_rgb(0x0ADE), k2ge_to_rgb(0x09A7),
        k2ge_to_rgb(0x0FA4), k2ge_to_rgb(0x0FFF),
        k2ge_to_rgb(0x0FFF), k2ge_to_rgb(0x0FD4), k2ge_to_rgb(0x0FA0),
    ]

    cell_grid: List[Tuple[Tuple[int, ...], int]] = []
    for ty in range(BG_MAP_H):
        for tx in range(BG_MAP_W):
            sx0 = (tx % 16) * 8
            sy0 = ty * 8
            t_sem = [canvas[sy0 + y][sx0 + x] for y in range(8) for x in range(8)]
            if all(v == 0 for v in t_sem):
                cell_grid.append((tuple([0] * 64), 0))
                continue
            # Pick palette with minimal RGB error (exact 0 error on well-separated layers!)
            best_err = 1 << 60
            best_pi = 0
            best_idx = tuple([0] * 64)
            for pi, psem in enumerate(pal_semantic):
                err = 0
                idxs = [0] * 64
                for k, sv in enumerate(t_sem):
                    if sv == 0:
                        idxs[k] = 0
                        continue
                    if sv == psem[1]:
                        idxs[k] = 1
                    elif sv == psem[2]:
                        idxs[k] = 2
                    elif sv == psem[3]:
                        idxs[k] = 3
                    else:
                        rgb = sem_rgb[sv]
                        d1 = rgb_dist2(rgb, sem_rgb[psem[1]])
                        d2 = rgb_dist2(rgb, sem_rgb[psem[2]])
                        d3 = rgb_dist2(rgb, sem_rgb[psem[3]])
                        m, bi = d1, 1
                        if d2 < m:
                            m, bi = d2, 2
                        if d3 < m:
                            m, bi = d3, 3
                        idxs[k] = bi
                        err += m
                if err < best_err:
                    best_err = err
                    best_pi = pi
                    best_idx = tuple(idxs)
            cell_grid.append((best_idx, best_pi))

    return _pack_clean_scene("z1_nghz", 0x0FC0, pals, cell_grid)


def build_clean_z4_imz() -> Tuple[str, int, List[int], List[int], List[int]]:
    """Clean, zero-patchwork Ice Mountain parallax (alpine sky + snow peaks + pine ridge + glacier)."""
    # Authentic SA1 IMZ K2GE 0x0BGR colors (from bg/palette.pal & fg/palette.pal):
    # Backdrop = 0x0E94 (crisp arctic sky blue)
    pals = [
        (0, 0x0E94, 0x0EB8, 0x0EDC),  # 0: alpine sky gradient
        (0, 0x0EB8, 0x0FFF, 0x0FED),  # 1: snow peaks against sky_mid (exact 3-color match!)
        (0, 0x0FED, 0x0DC9, 0x0B75),  # 2: shaded mountain slopes
        (0, 0x0060, 0x0291, 0x05C4),  # 3: distant evergreen pine forest
        (0, 0x0EB8, 0x0060, 0x0291),  # 4: pine treeline against sky_mid
        (0, 0x0FFF, 0x0FCA, 0x0C84),  # 5: frozen lake & glacier ice
        (0, 0x0EB8, 0x0FED, 0x0DC9),  # 6: mountain shoulder against sky_mid (exact 3-color!)
        (0, 0x0B75, 0x0060, 0x0291),  # 7: mountain base into pines
    ]

    # 64px-wide repeating mountain + pine + lake pattern (8 tile columns -> guaranteed <= 54 unique tiles!)
    W, H = 64, 128
    # Semantic colors:
    # 0=sky_top(0x0E94), 1=sky_mid(0x0EB8), 2=sky_mist(0x0EDC),
    # 3=snow_white(0x0FFF), 4=ice_light(0x0FED), 5=ice_mid(0x0DC9), 6=ice_shadow(0x0B75),
    # 7=pine_dark(0x0060), 8=pine_mid(0x0291), 9=pine_frost(0x05C4),
    # 10=lake_cyan(0x0FCA), 11=lake_deep(0x0C84)
    canvas = [[0] * W for _ in range(H)]

    # 1. Clean alpine sky gradient (rows 0..79; solid sky_mid behind peaks so 0 palette clash!)
    for y in range(80):
        for x in range(W):
            if y < 16:
                c = 0
            elif y < 20:
                c = 1 if ((x + y) & 1) == 0 else 0
            else:
                c = 1
            canvas[y][x] = c

    # 2. Sharp snow-capped alpine peaks (two peaks per 64px repeat, seamless wrap)
    for x in range(W):
        # Peak 1 centered at x=20 (height y=24), Peak 2 centered at x=52 (height y=34)
        d1 = min(abs(x - 20), W - abs(x - 20))
        d2 = min(abs(x - 52), W - abs(x - 52))
        y1 = 24 + d1 * 2
        y2 = 34 + int(d2 * 1.7)
        peak_y = min(y1, y2)
        is_left = (x < 20 or (36 <= x < 52))
        for y in range(max(24, peak_y), 80):
            depth = y - peak_y
            if depth < 7:
                canvas[y][x] = 3 if is_left else 4  # sunlit snow vs cool ice side
            elif depth < 18:
                canvas[y][x] = 4 if is_left else 5
            else:
                canvas[y][x] = 5 if is_left else 6

    # 3. Crisp evergreen pine treeline (y=72..95, 16px tree repeat)
    for x in range(W):
        tx = x % 16
        dist = abs(tx - 8)
        tree_top = 74 + dist * 2 - (2 if (x // 16) % 2 == 0 else 0)
        for y in range(max(72, tree_top), 96):
            if y - tree_top < 3 and dist <= 2:
                canvas[y][x] = 9  # frosted pine tip
            elif ((x + y) & 3) == 0:
                canvas[y][x] = 8  # mid pine needle highlight
            else:
                canvas[y][x] = 7  # deep evergreen

    # 4. Frozen alpine lake & glacier reflection (y=96..127)
    for y in range(96, 128):
        row = y - 96
        for x in range(W):
            if row < 2:
                canvas[y][x] = 3  # snow bank edge
            elif (row % 5 == 0) and ((x + row * 3) % 16 < 5):
                canvas[y][x] = 3  # ice glint
            elif ((x + row * 2) % 8) < 3:
                canvas[y][x] = 11  # deep glacial water
            else:
                canvas[y][x] = 10  # crisp cyan ice

    pal_semantic = [
        (0, 0, 1, 2),
        (0, 1, 3, 4),
        (0, 4, 5, 6),
        (0, 7, 8, 9),
        (0, 1, 7, 8),
        (0, 3, 10, 11),
        (0, 1, 4, 5),
        (0, 6, 7, 8),
    ]
    sem_rgb = [
        k2ge_to_rgb(0x0E94), k2ge_to_rgb(0x0EB8), k2ge_to_rgb(0x0EDC),
        k2ge_to_rgb(0x0FFF), k2ge_to_rgb(0x0FED), k2ge_to_rgb(0x0DC9), k2ge_to_rgb(0x0B75),
        k2ge_to_rgb(0x0060), k2ge_to_rgb(0x0291), k2ge_to_rgb(0x05C4),
        k2ge_to_rgb(0x0FCA), k2ge_to_rgb(0x0C84),
    ]

    cell_grid: List[Tuple[Tuple[int, ...], int]] = []
    for ty in range(BG_MAP_H):
        for tx in range(BG_MAP_W):
            sx0 = (tx % 8) * 8
            sy0 = ty * 8
            t_sem = [canvas[sy0 + y][sx0 + x] for y in range(8) for x in range(8)]
            if all(v == 0 for v in t_sem):
                cell_grid.append((tuple([0] * 64), 0))
                continue
            best_err = 1 << 60
            best_pi = 0
            best_idx = tuple([0] * 64)
            for pi, psem in enumerate(pal_semantic):
                err = 0
                idxs = [0] * 64
                for k, sv in enumerate(t_sem):
                    if sv == 0:
                        idxs[k] = 0
                        continue
                    if sv == psem[1]:
                        idxs[k] = 1
                    elif sv == psem[2]:
                        idxs[k] = 2
                    elif sv == psem[3]:
                        idxs[k] = 3
                    else:
                        rgb = sem_rgb[sv]
                        d1 = rgb_dist2(rgb, sem_rgb[psem[1]])
                        d2 = rgb_dist2(rgb, sem_rgb[psem[2]])
                        d3 = rgb_dist2(rgb, sem_rgb[psem[3]])
                        m, bi = d1, 1
                        if d2 < m:
                            m, bi = d2, 2
                        if d3 < m:
                            m, bi = d3, 3
                        idxs[k] = bi
                        err += m
                if err < best_err:
                    best_err = err
                    best_pi = pi
                    best_idx = tuple(idxs)
            cell_grid.append((best_idx, best_pi))

    return _pack_clean_scene("z4_imz", 0x0E94, pals, cell_grid)


def main() -> int:
    if not SA2_ZIP.is_file():
        print(f"[FAIL] Missing {SA2_ZIP}", file=sys.stderr)
        return 1

    results = []
    with zipfile.ZipFile(SA2_ZIP) as z:
        for spec in ZONE_SPECS:
            name, znum, _, _ = spec
            if znum == 1:
                results.append(build_clean_z1_nghz())
            elif znum == 4:
                results.append(build_clean_z4_imz())
            else:
                results.append(extract_zone_bg(z, *spec))

    GEN_DIR.mkdir(parents=True, exist_ok=True)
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
        "",
        "typedef struct SnParallaxBgDesc {",
        "    const sn_u16 *pals;       /* 8 palettes x 4 BGR444 = 32 u16 */",
        "    const sn_u16 *tiles;      /* tile_count x 8 u16 */",
        "    sn_u16        tile_count;",
        "    const sn_u16 *map;        /* 32x16 ready-to-write SCR2 entries */",
        "} SnParallaxBgDesc;",
        "",
        f"extern const SnParallaxBgDesc g_sn_parallax_bgs[{len(results)}];",
        "",
        "#endif /* ZONE_PARALLAX_BG_H */",
        "",
    ]
    (GEN_DIR / "zone_parallax_bg.h").write_text("\n".join(h_lines), encoding="utf-8", newline="\n")

    c_parts = [
        "/* Auto-generated by tools/extract_parallax_bg.py for Zones 1-4 SCR2 parallax */",
        '#include "zone_parallax_bg.h"',
    ]
    for name, ntiles, pals, tiles, smap in results:
        c_parts.append(fmt_u16(f"s_bg_{name}_pals", pals, 4))
        c_parts.append(fmt_u16(f"s_bg_{name}_tiles", tiles, 16))
        c_parts.append(fmt_u16(f"s_bg_{name}_map", smap, 16))

    desc_lines = [f"const SnParallaxBgDesc g_sn_parallax_bgs[{len(results)}] = {{"]
    for name, ntiles, _p, _t, _m in results:
        desc_lines.append(f"    {{ s_bg_{name}_pals, s_bg_{name}_tiles, {ntiles}u, s_bg_{name}_map }},")
    desc_lines.append("};")
    c_parts.append("\n".join(desc_lines))
    (GEN_DIR / "zone_parallax_bg.c").write_text("\n\n".join(c_parts) + "\n", encoding="utf-8", newline="\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
