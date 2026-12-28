#!/usr/bin/env python3
"""
extract_title_screen.py - Extract GBA Sonic Advance (Europe ASOP) title screen artwork
(sa1_title_bg + sa1_title_logo) directly from the hash-verified ROM into a 160x152 K2GE
2bpp SCR1 tilemap (<= 380 VRAM tiles, 16 palettes) with SHA-256 provenance headers.

Complies with tools/k2ge_art_standard.py (ART-09): single-pass BGR555 -> 12-bit K2GE,
outline-preserving K2GE area resampling, and universal 2:4:3 perceptual distance.
"""
from __future__ import annotations

import collections
import pathlib
import struct
import sys
from typing import Dict, List, Tuple

from PIL import Image

REPO = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO / "tools"))

import k2ge_art_standard as kstd
import k2ge_palette_from_gba as kpal
import provenance

SA1_EU_ROM = REPO / "reference" / "sonic_advance" / "roms" / "Sonic Advance (Europe) (En,Ja,Fr,De,Es).gba"
GEN_DIR = REPO / "build" / "gen_assets"
PREV_DIR = REPO / "build" / "ngpc_preview"

TITLE_W_TILES = 20
TITLE_H_TILES = 19
MAX_VRAM_TILES = 380  # 20x19 screen in SCR1 VRAM slots 1..380 (UI font is 480..511)

# Verified SA1 Europe (ASOP) ROM offsets for title screen 8bpp art
TITLE_PAL_OFF = 0x0BB5E8         # 512 B (256 BGR555 colors)
TITLE_BG_TILES_OFF = 0x0C2940    # 33,600 B (525 8bpp tiles)
TITLE_BG_TILES_CNT = 525
TITLE_BG_MAP_OFF = 0x0CAC80      # 1,200 B (30x20 u16)
TITLE_LOGO_TILES_OFF = 0x0BEEB4  # 14,208 B (222 8bpp tiles)
TITLE_LOGO_TILES_CNT = 222
TITLE_LOGO_MAP_OFF = 0x0C2634    # 240 B (24x10 u8)


def encode_k2ge_tile(idx64: Tuple[int, ...]) -> List[int]:
    words: List[int] = []
    for y in range(8):
        w = 0
        for x in range(8):
            w |= (idx64[y * 8 + x] & 3) << (14 - x * 2)
        words.append(w)
    return words


def build_16_palettes(
    cell_k2ges: List[List[int]],
    backdrop_k: int,
) -> List[Tuple[int, int, int, int]]:
    """Greedy error-minimizing 16 K2GE palettes (3 opaque colors + transparent backdrop)."""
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
            top3 = sorted([c for c, _ in items[:3]], key=kstd.k2ge_luma)
            while len(top3) < 3:
                top3.append(top3[-1])
            cand_set.add((0, top3[0], top3[1], top3[2]))
            if len(items) >= 4:
                cand_set.add(kpal.reduce_color_hist_to_3(counts))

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

    cand_costs = [[tile_err(items, p) for items in tile_color_counts] for p in candidates]
    n_tiles = len(tile_color_counts)
    best_per_tile = [1 << 60] * n_tiles
    chosen: List[Tuple[int, int, int, int]] = []
    chosen_idx = set()

    for _ in range(min(16, len(candidates))):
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

    top_global = [c for c, _ in sorted(freq.items(), key=lambda x: (-x[1], x[0]))]
    while len(chosen) < 16:
        c0 = top_global[0] if len(top_global) > 0 else 0x000
        c1 = top_global[1] if len(top_global) > 1 else c0
        c2 = top_global[2] if len(top_global) > 2 else c1
        chosen.append((0, c0, c1, c2))
    return chosen


def main() -> int:
    rom, rom_sha = provenance.verify_and_read(SA1_EU_ROM, "sa1")
    sources = [
        (SA1_EU_ROM, rom_sha),
        kpal.DEFAULT_OVERRIDES_PATH,
    ]

    pal_raw = struct.unpack_from("<256H", rom, TITLE_PAL_OFF)
    pal_k2ge = [kstd.bgr555_to_k2ge(c) for c in pal_raw]
    backdrop_k = kpal.derive_backdrop_k2ge(pal_k2ge, "title")

    # 1. Decode SA1 title background (240x160, 8bpp tiles) directly in 12-bit K2GE space
    tm_bg = struct.unpack_from("<600H", rom, TITLE_BG_MAP_OFF)
    bg_grid = [[backdrop_k] * 240 for _ in range(160)]
    for ty in range(20):
        for tx in range(30):
            e = tm_bg[ty * 30 + tx]
            tid, hf, vf = e & 0x3FF, (e >> 10) & 1, (e >> 11) & 1
            if tid >= TITLE_BG_TILES_CNT:
                continue
            toff = TITLE_BG_TILES_OFF + tid * 64
            for y in range(8):
                sy = 7 - y if vf else y
                row = bg_grid[ty * 8 + y]
                for x in range(8):
                    sx = 7 - x if hf else x
                    v = rom[toff + sy * 8 + sx]
                    if v != 0:
                        row[tx * 8 + x] = pal_k2ge[v]

    # 2. Decode SA1 title logo (192x80, 8bpp tiles) in 12-bit K2GE space and flood-fill
    # outer white border (r4>=14, g4>=14, b4>=14) to transparent (-1).
    tm_lg = rom[TITLE_LOGO_MAP_OFF : TITLE_LOGO_MAP_OFF + 240]
    logo_grid = [[-1] * 192 for _ in range(80)]
    for ty in range(10):
        for tx in range(24):
            tid = tm_lg[ty * 24 + tx]
            if tid >= TITLE_LOGO_TILES_CNT:
                continue
            toff = TITLE_LOGO_TILES_OFF + tid * 64
            for y in range(8):
                row = logo_grid[ty * 8 + y]
                for x in range(8):
                    v = rom[toff + y * 8 + x]
                    if v != 0:
                        row[tx * 8 + x] = pal_k2ge[v]

    vis = [[False] * 192 for _ in range(80)]
    q: collections.deque[Tuple[int, int]] = collections.deque()
    for x in range(192):
        for y in (0, 79):
            q.append((x, y))
    for y in range(80):
        for x in (0, 191):
            q.append((x, y))
    while q:
        x, y = q.popleft()
        if vis[y][x]:
            continue
        vis[y][x] = True
        c = logo_grid[y][x]
        is_border = c < 0
        if not is_border:
            r4, g4, b4 = kstd.k2ge_channels(c)
            if r4 >= 14 and g4 >= 14 and b4 >= 14:
                is_border = True
        if is_border:
            logo_grid[y][x] = -1
            for nx, ny in ((x - 1, y), (x + 1, y), (x, y - 1), (x, y + 1)):
                if 0 <= nx < 192 and 0 <= ny < 80 and not vis[ny][nx]:
                    q.append((nx, ny))

    # Optional user-authored Title Screen mock-up drop-in (PLACEHOLDER_MOCKUP replacement).
    # If assets/title_mockup.png exists, convert it directly into 160x152 K2GE SCR1 tiles.
    mockup_path = REPO / "assets" / "title_mockup.png"
    used_mockup = False
    if mockup_path.is_file():
        m_img = Image.open(mockup_path).convert("RGBA")
        if m_img.size != (160, 152):
            m_img = m_img.resize((160, 152), Image.NEAREST)
        m_px = m_img.load()
        comp = [[-1] * 160 for _ in range(152)]
        bg_votes: Dict[int, int] = {}
        for y in range(152):
            for x in range(160):
                r8, g8, b8, a8 = m_px[x, y]
                if a8 < 128:
                    comp[y][x] = -1
                else:
                    k = ((b8 >> 4) << 8) | ((g8 >> 4) << 4) | (r8 >> 4)
                    comp[y][x] = k
                    if x in (0, 159) or y in (0, 151):
                        bg_votes[k] = bg_votes.get(k, 0) + 1
        if bg_votes:
            backdrop_k = max(bg_votes.items(), key=lambda kv: kv[1])[0]
        used_mockup = True
        print(f"[title] Using drop-in mock-up: {mockup_path}")
    else:
        # 3. Compose 160x152 NGPC title screen strictly in 12-bit K2GE space (zero LANCZOS/BILINEAR)
        bg_crop = [row[:210] for row in bg_grid]
        bg_scaled = kstd.downsample_k2ge_grid_outline_preserving(
            bg_crop, 160, 152, transparent_val=-1, dark_luma_thresh=24, dark_ratio=0.45
        )
        logo_scaled = kstd.downsample_k2ge_grid_outline_preserving(
            logo_grid, 152, 64, transparent_val=-1, dark_luma_thresh=24, dark_ratio=0.40, op_thresh=0.38
        )

        comp = [list(row) for row in bg_scaled]
        for y in range(64):
            lrow = logo_scaled[y]
            crow = comp[10 + y]
            for x in range(152):
                c = lrow[x]
                if c >= 0:
                    crow[4 + x] = c

    cell_k2ges: List[List[int]] = []
    for ty in range(TITLE_H_TILES):
        for tx in range(TITLE_W_TILES):
            tk2 = [comp[ty * 8 + y][tx * 8 + x] for y in range(8) for x in range(8)]
            cell_k2ges.append(tk2)

    pals = build_16_palettes(cell_k2ges, backdrop_k)

    cell_quant: List[Tuple[Tuple[int, ...], int]] = []
    for tk2 in cell_k2ges:
        best_err = 1 << 60
        best_idx = tuple([0] * 64)
        best_pal = 0
        for pi, pal in enumerate(pals):
            err = 0
            idxs = [0] * 64
            for k, c in enumerate(tk2):
                bi, m = kstd.nearest_k2ge_index(c, pal, include_bg=True, bg_k2ge=backdrop_k)
                idxs[k] = bi
                err += m
            if err < best_err:
                best_err = err
                best_idx = tuple(idxs)
                best_pal = pi
        cell_quant.append((best_idx, best_pal))

    uniq_tiles: List[Tuple[int, ...]] = []
    tile_map: Dict[Tuple[int, ...], int] = {}
    cell_map: List[Tuple[int, int]] = []
    for idx64, pi in cell_quant:
        if all(v == 0 for v in idx64):
            cell_map.append((-1, 0))
            continue
        hit = tile_map.get(idx64)
        if hit is not None:
            cell_map.append((hit, pi))
        else:
            utid = len(uniq_tiles)
            uniq_tiles.append(idx64)
            tile_map[idx64] = utid
            cell_map.append((utid, pi))

    if len(uniq_tiles) > MAX_VRAM_TILES:
        n_u = len(uniq_tiles)
        use_cnt = [0] * n_u
        tile_pal = [0] * n_u
        for u, pi in cell_map:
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
        while n_active > MAX_VRAM_TILES:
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
        new_cm: List[Tuple[int, int]] = []
        for ci, (u, pi) in enumerate(cell_map):
            if u < 0:
                new_cm.append((-1, 0))
            elif u in old_to_new:
                new_cm.append((old_to_new[u], pi))
            else:
                sk2 = cell_k2ges[ci]
                bd = 1 << 60
                be = (0, 0)
                for ni, dk2 in enumerate(kept_k2s):
                    d = sum(kstd.k2ge_dist2(a, b) for a, b in zip(sk2, dk2))
                    if d < bd:
                        bd = d
                        be = (ni, kept_pals[ni])
                new_cm.append(be)
        uniq_tiles = [uniq_tiles[k] for k in kept]
        cell_map = new_cm

    scr1_words: List[int] = []
    for u, pi in cell_map:
        if u < 0:
            scr1_words.append(0)
        else:
            tid = 1 + u
            scr1_words.append(((pi & 0xF) << 9) | (tid & 0x1FF))

    tile_words: List[int] = []
    for t in uniq_tiles:
        tile_words.extend(encode_k2ge_tile(t))
    flat_pals = [c for p in pals for c in p]

    PREV_DIR.mkdir(parents=True, exist_ok=True)
    backdrop_rgb = kstd.k2ge_to_rgb8(backdrop_k)
    pal_rgbs = [[kstd.k2ge_to_rgb8(c) for c in p] for p in pals]
    prev = Image.new("RGB", (160, 152), backdrop_rgb)
    ppx = prev.load()
    for ty in range(TITLE_H_TILES):
        for tx in range(TITLE_W_TILES):
            u, pi = cell_map[ty * TITLE_W_TILES + tx]
            if u < 0:
                continue
            t = uniq_tiles[u]
            prgb = pal_rgbs[pi]
            for y in range(8):
                for x in range(8):
                    ci = t[y * 8 + x]
                    if ci != 0:
                        ppx[tx * 8 + x, ty * 8 + y] = prgb[ci]
    prev.resize((480, 456), Image.NEAREST).save(PREV_DIR / "title_screen_ngpc_3x.png")

    GEN_DIR.mkdir(parents=True, exist_ok=True)
    h_path = GEN_DIR / "title_screen_gfx.h"
    c_path = GEN_DIR / "title_screen_gfx.c"

    h_path.write_text(
        f"""#ifndef TITLE_SCREEN_GFX_H
#define TITLE_SCREEN_GFX_H

#include "../../src/core/sn_types.h"

#define TITLE_GFX_BACKDROP_COLOR 0x{backdrop_k:04X}u
#define TITLE_GFX_TILE_COUNT     {len(uniq_tiles)}u
#define TITLE_GFX_MAP_LEN        {len(scr1_words)}u

extern const sn_u16 g_title_gfx_pals[{len(flat_pals)}];
extern const sn_u16 g_title_gfx_tiles[{len(tile_words)}];
extern const sn_u16 g_title_gfx_map[{len(scr1_words)}];

#endif /* TITLE_SCREEN_GFX_H */
""",
        encoding="utf-8",
        newline="\n",
    )
    provenance.stamp(h_path, sources, generator="tools/extract_title_screen.py")

    def fmt_arr(name: str, arr: List[int], per_line: int = 16) -> str:
        lines = [f"const sn_u16 {name}[{len(arr)}] = {{"]
        for i in range(0, len(arr), per_line):
            lines.append("    " + ", ".join(f"0x{v:04X}u" for v in arr[i : i + per_line]) + ",")
        lines.append("};")
        return "\n".join(lines)

    c_path.write_text(
        '#include "title_screen_gfx.h"\n\n'
        + fmt_arr("g_title_gfx_pals", flat_pals, 4) + "\n\n"
        + fmt_arr("g_title_gfx_tiles", tile_words, 16) + "\n\n"
        + fmt_arr("g_title_gfx_map", scr1_words, 16) + "\n",
        encoding="utf-8",
        newline="\n",
    )
    provenance.stamp(c_path, sources, generator="tools/extract_title_screen.py")
    print(f"[title_gfx] {len(uniq_tiles)}/{MAX_VRAM_TILES} VRAM tiles ({len(tile_words)*2} B), map {len(scr1_words)*2} B")
    try:
        import sprite_studio
        sprite_studio.apply_saved_overrides(("title_gfx",))
    except Exception as exc:
        print(f"[title_gfx] Warning: sprite_studio override pass skipped: {exc}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
