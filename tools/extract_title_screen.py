#!/usr/bin/env python3
"""
extract_title_screen.py - Extract GBA Sonic Advance (Europe ASOP) title screen artwork
(sa1_title_bg + sa1_title_logo) directly from the hash-verified ROM into a 160x152 K2GE
2bpp SCR1 tilemap (<= 380 VRAM tiles, 16 palettes) with SHA-256 provenance headers.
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
            w |= (idx64[y * 8 + x] & 3) << (14 - x * 2)
        words.append(w)
    return words


def build_16_palettes(
    cell_rgbs: List[List[Tuple[int, int, int]]],
    backdrop_k: int,
) -> List[Tuple[int, int, int, int]]:
    """Greedy error-minimizing 16 K2GE palettes (3 opaque colors + transparent backdrop)."""
    cand_set = set()
    freq: Dict[int, int] = {}
    tile_color_counts: List[List[Tuple[int, int]]] = []
    for trgb in cell_rgbs:
        counts: Dict[int, int] = {}
        for rgb in trgb:
            k = kpal.rgb8_to_k2ge(*rgb)
            if k == backdrop_k:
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

    candidates = sorted(cand_set)
    k_rgb = {k: kpal.k2ge_to_rgb8(k) for k in freq}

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
    pal_rgb = [
        ((c & 31) * 255 // 31, ((c >> 5) & 31) * 255 // 31, ((c >> 10) & 31) * 255 // 31)
        for c in pal_raw
    ]
    pal_k2ge = [kpal.bgr555_to_k2ge(c) for c in pal_raw]

    # 1. Decode SA1 title background (240x160, 8bpp tiles)
    tm_bg = struct.unpack_from("<600H", rom, TITLE_BG_MAP_OFF)
    bg = Image.new("RGB", (240, 160), (0, 24, 96))
    bpx = bg.load()
    for ty in range(20):
        for tx in range(30):
            e = tm_bg[ty * 30 + tx]
            tid, hf, vf = e & 0x3FF, (e >> 10) & 1, (e >> 11) & 1
            if tid >= TITLE_BG_TILES_CNT:
                continue
            toff = TITLE_BG_TILES_OFF + tid * 64
            for y in range(8):
                sy = 7 - y if vf else y
                for x in range(8):
                    sx = 7 - x if hf else x
                    v = rom[toff + sy * 8 + sx]
                    if v != 0:
                        bpx[tx * 8 + x, ty * 8 + y] = pal_rgb[v]

    # 2. Decode SA1 title logo (192x80, 8bpp tiles) and flood-fill outer white border to transparent
    tm_lg = rom[TITLE_LOGO_MAP_OFF : TITLE_LOGO_MAP_OFF + 240]
    logo = Image.new("RGBA", (192, 80), (0, 0, 0, 0))
    lpx = logo.load()
    for ty in range(10):
        for tx in range(24):
            tid = tm_lg[ty * 24 + tx]
            if tid >= TITLE_LOGO_TILES_CNT:
                continue
            toff = TITLE_LOGO_TILES_OFF + tid * 64
            for y in range(8):
                for x in range(8):
                    v = rom[toff + y * 8 + x]
                    if v != 0:
                        r, g, b = pal_rgb[v]
                        lpx[tx * 8 + x, ty * 8 + y] = (r, g, b, 255)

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
        r, g, b, a = lpx[x, y]
        if a == 0 or (r >= 235 and g >= 235 and b >= 235):
            lpx[x, y] = (0, 0, 0, 0)
            for nx, ny in ((x - 1, y), (x + 1, y), (x, y - 1), (x, y + 1)):
                if 0 <= nx < 192 and 0 <= ny < 80 and not vis[ny][nx]:
                    q.append((nx, ny))

    # 3. Compose 160x152 NGPC title screen
    bg_crop = bg.crop((0, 0, 210, 160)).resize((160, 152), Image.LANCZOS)
    logo_scaled = logo.resize((152, 64), Image.BILINEAR)
    comp = bg_crop.convert("RGBA")
    comp.alpha_composite(logo_scaled, (4, 10))
    comp_rgb = comp.convert("RGB")
    cpx = comp_rgb.load()

    backdrop_k = kpal.derive_backdrop_k2ge(pal_k2ge, "title")
    backdrop_rgb = kpal.k2ge_to_rgb8(backdrop_k)
    cell_rgbs: List[List[Tuple[int, int, int]]] = []
    for ty in range(TITLE_H_TILES):
        for tx in range(TITLE_W_TILES):
            trgb = [cpx[tx * 8 + x, ty * 8 + y] for y in range(8) for x in range(8)]
            cell_rgbs.append(trgb)

    pals = build_16_palettes(cell_rgbs, backdrop_k)
    pal_rgbs = [[kpal.k2ge_to_rgb8(c) for c in p] for p in pals]

    cell_quant: List[Tuple[Tuple[int, ...], int]] = []
    for trgb in cell_rgbs:
        best_err = 1 << 60
        best_idx = tuple([0] * 64)
        best_pal = 0
        for pi, prgb in enumerate(pal_rgbs):
            err = 0
            idxs = [0] * 64
            for k, rgb in enumerate(trgb):
                d0 = rgb_dist2(rgb, backdrop_rgb)
                d1 = rgb_dist2(rgb, prgb[1])
                d2 = rgb_dist2(rgb, prgb[2])
                d3 = rgb_dist2(rgb, prgb[3])
                m, bi = d0, 0
                if d1 < m:
                    m, bi = d1, 1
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
        uniq_rgbs = [
            [backdrop_rgb if ci == 0 else pal_rgbs[tile_pal[u]][ci] for ci in uniq_tiles[u]]
            for u in range(n_u)
        ]
        dist_mat = [[0] * n_u for _ in range(n_u)]
        for i in range(n_u):
            ri = uniq_rgbs[i]
            for j in range(i + 1, n_u):
                d = sum(rgb_dist2(a, b) for a, b in zip(ri, uniq_rgbs[j]))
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
        kept_rgbs = [uniq_rgbs[k] for k in kept]
        kept_pals = [tile_pal[k] for k in kept]
        new_cm: List[Tuple[int, int]] = []
        for ci, (u, pi) in enumerate(cell_map):
            if u < 0:
                new_cm.append((-1, 0))
            elif u in old_to_new:
                new_cm.append((old_to_new[u], pi))
            else:
                srgb = cell_rgbs[ci]
                bd = 1 << 60
                be = (0, 0)
                for ni, drgb in enumerate(kept_rgbs):
                    d = sum(rgb_dist2(a, b) for a, b in zip(srgb, drgb))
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
