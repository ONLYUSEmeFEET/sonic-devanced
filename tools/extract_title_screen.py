#!/usr/bin/env python3
"""
extract_title_screen.py - Repurpose authentic Sonic Advance 1 title screen artwork
(sa1_title_bg + sa1_title_logo from sa2-main.zip) into a full-screen 160x152 K2GE
2bpp SCR1 tilemap (<= 255 VRAM tiles, 16 palettes) for Sonic Devanced's Splash Title.
"""
from __future__ import annotations

import collections
import io
import pathlib
import re
import struct
import zipfile
from typing import Dict, List, Tuple

from PIL import Image

REPO = pathlib.Path(__file__).resolve().parent.parent
SA2_ZIP = REPO / "reference" / "sonic_advance" / "sa2-main.zip"
GEN_DIR = REPO / "build" / "gen_assets"
PREV_DIR = REPO / "build" / "ngpc_preview"

TITLE_W_TILES = 20
TITLE_H_TILES = 19
MAX_VRAM_TILES = 380  # 100% lossless 20x19 screen in SCR1 VRAM slots 1..380 (UI font is 480..511)


def parse_header_bgr555_pal(header_text: str) -> List[Tuple[int, int, int]]:
    m = re.search(r"Palette_\w+\[\]\s*=\s*\{(.*?)\};", header_text, re.S)
    assert m, "Could not find Palette array in header.c"
    vals = [int(x, 0) for x in re.findall(r"0x[0-9A-Fa-f]+|\d+", m.group(1))]
    out: List[Tuple[int, int, int]] = []
    for c in vals:
        r = (c & 0x1F) * 255 // 31
        g = ((c >> 5) & 0x1F) * 255 // 31
        b = ((c >> 10) & 0x1F) * 255 // 31
        out.append((r, g, b))
    return out


def decode_4bpp_as_8bpp_tiles(png_bytes: bytes) -> List[bytes]:
    img = Image.open(io.BytesIO(png_bytes)).convert("L")
    px = list(img.getdata())
    # gbagfx exports 4bpp grayscale PNGs inverted: 255 = nibble 0, 0 = nibble 15!
    raw = bytearray()
    for i in range(0, len(px), 2):
        lo = (15 - (px[i] // 17)) & 0xF
        hi = (15 - (px[i + 1] // 17)) & 0xF
        raw.append(lo | (hi << 4))
    n = len(raw) // 64
    return [bytes(raw[t * 64 : (t + 1) * 64]) for t in range(n)]


def rgb_to_k2ge(r: int, g: int, b: int) -> int:
    r4 = min(15, (r + 8) >> 4)
    g4 = min(15, (g + 8) >> 4)
    b4 = min(15, (b + 8) >> 4)
    return (b4 << 8) | (g4 << 4) | r4


def k2ge_to_rgb(c: int) -> Tuple[int, int, int]:
    return ((c & 0xF) * 17, ((c >> 4) & 0xF) * 17, ((c >> 8) & 0xF) * 17)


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
            k = rgb_to_k2ge(*rgb)
            if k == backdrop_k:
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

    candidates = sorted(cand_set)
    k_rgb = {k: k2ge_to_rgb(k) for k in freq}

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

    top_global = [c for c, _ in sorted(freq.items(), key=lambda x: -x[1])]
    while len(chosen) < 16:
        c0 = top_global[0] if len(top_global) > 0 else 0x000
        c1 = top_global[1] if len(top_global) > 1 else c0
        c2 = top_global[2] if len(top_global) > 2 else c1
        chosen.append((0, c0, c1, c2))
    return chosen


def main() -> int:
    with zipfile.ZipFile(SA2_ZIP) as z:
        # 1. Decode SA1 title background (240x160) using exact header.c BGR555 palette
        base_bg = "sa2-main/data/sa2/tilemaps/sa1_title_bg/"
        pal_bg = parse_header_bgr555_pal(z.read(base_bg + "header.c").decode("ascii", errors="replace"))
        tiles_bg = decode_4bpp_as_8bpp_tiles(z.read(base_bg + "tiles.png"))
        tm_bg = struct.unpack("<600H", z.read(base_bg + "tilemap.tilemap2"))
        bg = Image.new("RGB", (240, 160), (0, 24, 96))
        bpx = bg.load()
        for ty in range(20):
            for tx in range(30):
                e = tm_bg[ty * 30 + tx]
                tid, hf, vf = e & 0x3FF, (e >> 10) & 1, (e >> 11) & 1
                if tid >= len(tiles_bg):
                    continue
                t = tiles_bg[tid]
                for y in range(8):
                    sy = 7 - y if vf else y
                    for x in range(8):
                        sx = 7 - x if hf else x
                        v = t[sy * 8 + sx]
                        if v != 0:
                            bpx[tx * 8 + x, ty * 8 + y] = pal_bg[v]

        # 2. Decode SA1 title logo (192x80) and flood-fill outer white margin to transparent
        base_lg = "sa2-main/data/sa2/tilemaps/sa1_title_logo/"
        pal_lg = parse_header_bgr555_pal(z.read(base_lg + "header.c").decode("ascii", errors="replace"))
        tiles_lg = decode_4bpp_as_8bpp_tiles(z.read(base_lg + "tiles.png"))
        tm_lg = z.read(base_lg + "tilemap.tilemap2")
        logo = Image.new("RGBA", (192, 80), (0, 0, 0, 0))
        lpx = logo.load()
        for ty in range(10):
            for tx in range(24):
                tid = tm_lg[ty * 24 + tx]
                if tid >= len(tiles_lg):
                    continue
                t = tiles_lg[tid]
                for y in range(8):
                    for x in range(8):
                        v = t[y * 8 + x]
                        if v != 0:
                            r, g, b = pal_lg[v]
                            lpx[tx * 8 + x, ty * 8 + y] = (r, g, b, 255)

        # Flood-fill near-white border pixels of logo to transparent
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

    # 3. Compose 160x152 NGPC title screen:
    # Crop/resize Sonic portrait + checkered bg cleanly to 160x152, overlay crisp SA1 logo
    bg_crop = bg.crop((0, 0, 210, 160)).resize((160, 152), Image.LANCZOS)
    logo_scaled = logo.resize((152, 64), Image.BILINEAR)
    comp = bg_crop.convert("RGBA")
    comp.alpha_composite(logo_scaled, (4, 10))
    comp_rgb = comp.convert("RGB")
    cpx = comp_rgb.load()

    # Extract 20x19 = 380 cells (8x8 RGB)
    backdrop_k = 0x0400  # deep royal blue backdrop
    backdrop_rgb = k2ge_to_rgb(backdrop_k)
    cell_rgbs: List[List[Tuple[int, int, int]]] = []
    for ty in range(TITLE_H_TILES):
        for tx in range(TITLE_W_TILES):
            trgb = [cpx[tx * 8 + x, ty * 8 + y] for y in range(8) for x in range(8)]
            cell_rgbs.append(trgb)

    pals = build_16_palettes(cell_rgbs, backdrop_k)
    pal_rgbs = [[k2ge_to_rgb(c) for c in p] for p in pals]

    # Quantize every cell to best of 16 palettes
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

    # Deduplicate tiles
    uniq_tiles: List[Tuple[int, ...]] = []
    tile_map: Dict[Tuple[int, ...], int] = {}
    cell_map: List[Tuple[int, int]] = []  # (utid, pal)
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

    # If > MAX_VRAM_TILES, iteratively prune lowest-error tiles (keeping all logo/face detail!)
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

    # Build SCR1 map words (VRAM slots 1..len(uniq_tiles), palettes 0..15)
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

    # Render 3x preview PNG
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

    # Emit build/gen_assets/title_screen_gfx.{h,c}
    GEN_DIR.mkdir(parents=True, exist_ok=True)
    (GEN_DIR / "title_screen_gfx.h").write_text(
        f"""#ifndef TITLE_SCREEN_GFX_H
#define TITLE_SCREEN_GFX_H

/* Generated by tools/extract_title_screen.py from SA1 retail title screen art. */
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

    def fmt_arr(name: str, arr: List[int], per_line: int = 16) -> str:
        lines = [f"const sn_u16 {name}[{len(arr)}] = {{"]
        for i in range(0, len(arr), per_line):
            lines.append("    " + ", ".join(f"0x{v:04X}u" for v in arr[i : i + per_line]) + ",")
        lines.append("};")
        return "\n".join(lines)

    (GEN_DIR / "title_screen_gfx.c").write_text(
        '#include "title_screen_gfx.h"\n\n'
        + fmt_arr("g_title_gfx_pals", flat_pals, 4) + "\n\n"
        + fmt_arr("g_title_gfx_tiles", tile_words, 16) + "\n\n"
        + fmt_arr("g_title_gfx_map", scr1_words, 16) + "\n",
        encoding="utf-8",
        newline="\n",
    )
    print(f"[title_gfx] {len(uniq_tiles)}/{MAX_VRAM_TILES} VRAM tiles ({len(tile_words)*2} B), map {len(scr1_words)*2} B")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
