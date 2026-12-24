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


def rgb_dist2(a: Tuple[int, int, int], b: Tuple[int, int, int]) -> int:
    dr = a[0] - b[0]
    dg = a[1] - b[1]
    db = a[2] - b[2]
    return dr * dr * 2 + dg * dg * 4 + db * db * 3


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


def grid_to_rgba(grid: List[List[int]], pal16: List[int]) -> Image.Image:
    h = len(grid)
    w = len(grid[0]) if h else 0
    im = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    px = im.load()
    for y in range(h):
        row = grid[y]
        for x in range(w):
            ci = row[x]
            if ci != 0:
                r, g, b = kpal.k2ge_to_rgb8(pal16[ci])
                px[x, y] = (r, g, b, 255)
    return im


def crop_tight_rgba(im: Image.Image) -> Image.Image:
    bbox = im.getbbox()
    if not bbox:
        return im
    return im.crop(bbox)


def downsample_outline_preserving(im: Image.Image, target_w: int, target_h: int) -> Image.Image:
    """Area downsample preserving dark outline pixels so scaled sprites stay crisp on K2GE."""
    src_w, src_h = im.size
    if src_w == target_w and src_h == target_h:
        return im.copy()
    spx = im.load()
    out = Image.new("RGBA", (target_w, target_h), (0, 0, 0, 0))
    opx = out.load()
    for dy in range(target_h):
        sy0 = (dy * src_h) // target_h
        sy1 = max(sy0 + 1, ((dy + 1) * src_h + target_h - 1) // target_h)
        for dx in range(target_w):
            sx0 = (dx * src_w) // target_w
            sx1 = max(sx0 + 1, ((dx + 1) * src_w + target_w - 1) // target_w)
            opaque = []
            tot = 0
            for sy in range(sy0, min(sy1, src_h)):
                for sx in range(sx0, min(sx1, src_w)):
                    tot += 1
                    r, g, b, a = spx[sx, sy]
                    if a >= 128:
                        opaque.append((r, g, b))
            if not opaque or len(opaque) * 5 < tot * 2:
                continue
            # Prefer dark outline only when clearly dominant (>= 50% of opaque pixels)
            dark = [c for c in opaque if (c[0] + c[1] + c[2]) <= 96]
            if dark and len(dark) * 2 >= len(opaque):
                r = sum(c[0] for c in dark) // len(dark)
                g = sum(c[1] for c in dark) // len(dark)
                b = sum(c[2] for c in dark) // len(dark)
            else:
                r = sum(c[0] for c in opaque) // len(opaque)
                g = sum(c[1] for c in opaque) // len(opaque)
                b = sum(c[2] for c in opaque) // len(opaque)
            opx[dx, dy] = (r, g, b, 255)
    return out


def choose_palettes_greedy(
    tile_color_counts: List[List[Tuple[int, int]]],
    max_pals: int,
    fallback_pal: Tuple[int, int, int, int] = (0, 0x000, 0x777, 0xFFF),
) -> List[Tuple[int, int, int, int]]:
    """Greedily pick up to max_pals 3-color K2GE palettes minimizing squared RGB error."""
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
        top3.sort(key=kpal.k2ge_luma)
        cand_set.add((0, top3[0], top3[1], top3[2]))
        if len(items) >= 4:
            cand_set.add(kpal.reduce_color_hist_to_3(counts))
            for drop_i in (1, 2):
                alt = [items[j][0] for j in range(4) if j != drop_i]
                alt.sort(key=kpal.k2ge_luma)
                cand_set.add((0, alt[0], alt[1], alt[2]))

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
    cell_rgbs: List[List[Tuple[int, int, int]]],
    pal_rgbs: List[List[Tuple[int, int, int]]],
    backdrop_rgb: Tuple[int, int, int],
    max_tiles: int,
) -> Tuple[List[Tuple[int, ...]], List[Tuple[int, int, int, int]]]:
    """Iterative minimum-error tile pruning (preserving palette alignment on remap)."""
    n_u = len(uniq_tiles)
    if n_u <= max_tiles:
        return uniq_tiles, cell_map

    use_cnt = [0] * n_u
    tile_pal = [0] * n_u
    for u, pi, _hf, _vf in cell_map:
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
    kept_rgbs = [uniq_rgbs[k] for k in kept]
    kept_pals = [tile_pal[k] for k in kept]

    new_cm: List[Tuple[int, int, int, int]] = []
    for ci, (u, pi, hf, vf) in enumerate(cell_map):
        if u < 0:
            new_cm.append((-1, 0, 0, 0))
        elif u in old_to_new:
            new_cm.append((old_to_new[u], pi, hf, vf))
        else:
            srgb = cell_rgbs[ci]
            bd = 1 << 60
            be = (0, 0, 0, 0)
            for ni, drgb in enumerate(kept_rgbs):
                d = sum(rgb_dist2(a, b) for a, b in zip(srgb, drgb))
                if d < bd:
                    bd = d
                    be = (ni, kept_pals[ni], 0, 0)
            new_cm.append(be)
    return [uniq_tiles[k] for k in kept], new_cm


def extract_sky_bg(rom: bytes) -> Dict[str, object]:
    """Decode SA1 Europe ROM 0x6BBC34 sky-to-space descent BG into 20x32 (160x256) SCR2."""
    pal_raw = struct.unpack_from("<256H", rom, SKY_PAL_OFF)
    pal_k = [kpal.bgr555_to_k2ge(c) for c in pal_raw]
    pal_rgb = [kpal.k2ge_to_rgb8(c) for c in pal_k]

    tm = struct.unpack_from("<2048H", rom, SKY_MAP_OFF)
    # Source is 30 visible cols x 64 rows (240x512); crop right 2 padding cols (240x512) -> 160x256
    src = Image.new("RGB", (240, 512), (0, 0, 0))
    spx = src.load()
    for ty in range(64):
        for tx in range(30):
            e = tm[ty * 32 + tx]
            tid, hf, vf = e & 0x3FF, (e >> 10) & 1, (e >> 11) & 1
            if tid >= SKY_TILES_CNT:
                continue
            toff = SKY_TILES_OFF + tid * 64
            for y in range(8):
                sy = 7 - y if vf else y
                for x in range(8):
                    sx = 7 - x if hf else x
                    v = rom[toff + sy * 8 + sx]
                    if v != 0:
                        spx[tx * 8 + x, ty * 8 + y] = pal_rgb[v]

    # Resize to 160x256 (20x32 tiles) preserving crisp cloud band & smooth blue sky gradient
    scaled = src.resize((160, 256), Image.LANCZOS)
    px = scaled.load()
    backdrop_k = 0x0000  # pure space black at top rows
    backdrop_rgb = (0, 0, 0)

    cell_rgbs: List[List[Tuple[int, int, int]]] = []
    tile_counts: List[List[Tuple[int, int]]] = []
    for ty in range(32):
        for tx in range(20):
            trgb = [px[tx * 8 + x, ty * 8 + y] for y in range(8) for x in range(8)]
            cell_rgbs.append(trgb)
            cnts: Dict[int, int] = {}
            for rgb in trgb:
                k = kpal.rgb8_to_k2ge(*rgb)
                if k == backdrop_k:
                    continue
                cnts[k] = cnts.get(k, 0) + 1
            tile_counts.append(sorted(cnts.items(), key=lambda z: (-z[1], z[0])))

    pals = choose_palettes_greedy(tile_counts, 8, (0, 0xF50, 0xFB4, 0xFFF))
    pal_rgbs = [[kpal.k2ge_to_rgb8(c) for c in p] for p in pals]

    uniq_tiles: List[Tuple[int, ...]] = []
    tile_lut: Dict[Tuple[int, ...], Tuple[int, int, int]] = {}
    cell_map: List[Tuple[int, int, int, int]] = []
    for trgb in cell_rgbs:
        best_err = 1 << 60
        best_idx = tuple([0] * 64)
        best_pi = 0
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
                    bi = 3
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
        uniq_tiles, cell_map, cell_rgbs, pal_rgbs, backdrop_rgb, 64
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
    cloud_imgs: Dict[str, Image.Image] = {}
    for name, aid, tw, th in (
        ("xs", 790, 32, 16),
        ("s", 791, 48, 24),
        ("m", 792, 64, 24),
        ("l", 793, 96, 32),
    ):
        g, pal16 = ex.decode_sonicn_oam_sprite(app, code_off, chr4, aid, 0, 0)
        raw = crop_tight_rgba(grid_to_rgba(g, pal16))
        cloud_imgs[name] = raw.resize((tw, th), Image.BILINEAR)

    # Compose 256x128 (32x16 tile) seamless horizontal wrap cloud bank
    canvas = Image.new("RGBA", (256, 128), (0, 0, 0, 0))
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
        im = cloud_imgs[ck]
        canvas.alpha_composite(im, (cx, cy))
        if cx + im.width > 256:
            canvas.alpha_composite(im, (cx - 256, cy))

    # Crisp 3-color SA1 cloud palette: soft sky-blue underside, pale cyan midtone, pure white top
    cloud_pal = (0x0000, 0x0FA6, 0x0FDA, 0x0FFF)
    prgb = [kpal.k2ge_to_rgb8(c) for c in cloud_pal]

    px = canvas.load()
    uniq_tiles: List[Tuple[int, ...]] = []
    tile_lut: Dict[Tuple[int, ...], Tuple[int, int, int]] = {}
    cell_map: List[Tuple[int, int, int, int]] = []
    cell_rgbs: List[List[Tuple[int, int, int]]] = []
    sky_ref = kpal.k2ge_to_rgb8(0x0F71)

    for ty in range(16):
        for tx in range(32):
            idxs = [0] * 64
            trgb = [sky_ref] * 64
            for y in range(8):
                for x in range(8):
                    r, g, b, a = px[tx * 8 + x, ty * 8 + y]
                    if a < 110:
                        continue
                    rgb = (r, g, b)
                    trgb[y * 8 + x] = rgb
                    d1 = rgb_dist2(rgb, prgb[1])
                    d2 = rgb_dist2(rgb, prgb[2])
                    d3 = rgb_dist2(rgb, prgb[3])
                    bi, m = 1, d1
                    if d2 < m:
                        bi, m = 2, d2
                    if d3 < m:
                        bi = 3
                    idxs[y * 8 + x] = bi
            cell_rgbs.append(trgb)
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
        uniq_tiles, cell_map, cell_rgbs, [prgb], sky_ref, 96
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

    prev = Image.new("RGB", (256, 128), sky_ref)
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
        "xs_rgba": cloud_imgs["xs"],
    }


def extract_few_days_card(app: bytes, code_off: int, chr4: bytes) -> Dict[str, object]:
    """Extract native 112x16 (14x2 tile) SA1_ANIM_A_FEW_DAYS_LATER_EN (aid 783)."""
    g, pal16 = ex.decode_sonicn_oam_sprite(app, code_off, chr4, 783, 0, 0)
    im = grid_to_rgba(g, pal16)
    w, h = im.size
    assert w == 112 and h == 16, f"Unexpected A_FEW_DAYS_LATER size {w}x{h}"

    # Crisp 3-color white-to-blue shaded lettering with dark blue-grey outline on black BG
    pal = (0x0000, 0x0421, 0x0B86, 0x0FFF)
    prgb = [kpal.k2ge_to_rgb8(c) for c in pal]
    px = im.load()

    tile_words: List[int] = []
    prev = Image.new("RGB", (112, 16), (0, 0, 0))
    ppx = prev.load()
    for ty in range(2):
        for tx in range(14):
            idxs = [0] * 64
            for y in range(8):
                for x in range(8):
                    r, g0, b, a = px[tx * 8 + x, ty * 8 + y]
                    if a < 128:
                        continue
                    rgb = (r, g0, b)
                    d1 = rgb_dist2(rgb, prgb[1])
                    d2 = rgb_dist2(rgb, prgb[2])
                    d3 = rgb_dist2(rgb, prgb[3])
                    bi, m = 1, d1
                    if d2 < m:
                        bi, m = 2, d2
                    if d3 < m:
                        bi = 3
                    idxs[y * 8 + x] = bi
                    ppx[tx * 8 + x, ty * 8 + y] = prgb[bi]
            tile_words.extend(encode_k2ge_tile(idxs))

    return {
        "pal": list(pal),
        "tiles": tile_words,
        "tile_count": 28,
        "preview": prev,
    }


def extract_dual_plane_art(
    name: str,
    im_src: Image.Image,
    max_scr1_tiles: int,
    max_scr2_tiles: int,
    sepia_im: Image.Image | None = None,
) -> Dict[str, object]:
    """
    Convert a 128x96 SA1 ending illustration to full-screen 160x120 (20x15) K2GE
    dual-plane SCR1 (16 palettes, front) + SCR2 (12 palettes 4..15, behind).
    Each 8x8 tile can display up to 6 distinct colors (3 on SCR1 + 3 on SCR2) + backdrop.
    """
    scaled = im_src.convert("RGB").resize((160, 120), Image.LANCZOS)
    px = scaled.load()

    # Pick modal background color as K2GE backdrop
    bg_freq: Dict[int, int] = {}
    for y in range(120):
        for x in range(160):
            k = kpal.rgb8_to_k2ge(*px[x, y])
            bg_freq[k] = bg_freq.get(k, 0) + 1
    backdrop_k = max(bg_freq.items(), key=lambda kv: kv[1])[0]
    backdrop_rgb = kpal.k2ge_to_rgb8(backdrop_k)

    # Pass 1: Choose 16 SCR1 palettes covering the dominant 3 colors of every 8x8 cell
    cell_rgbs: List[List[Tuple[int, int, int]]] = []
    cell_k_counts: List[List[Tuple[int, int]]] = []
    for ty in range(15):
        for tx in range(20):
            trgb = [px[tx * 8 + x, ty * 8 + y] for y in range(8) for x in range(8)]
            cell_rgbs.append(trgb)
            cnts: Dict[int, int] = {}
            for rgb in trgb:
                k = kpal.rgb8_to_k2ge(*rgb)
                if k == backdrop_k:
                    continue
                cnts[k] = cnts.get(k, 0) + 1
            cell_k_counts.append(sorted(cnts.items(), key=lambda z: (-z[1], z[0])))

    scr1_pals = choose_palettes_greedy(cell_k_counts, 16, (0, 0x000, 0x777, 0xFFF))
    scr1_prgb = [[kpal.k2ge_to_rgb8(c) for c in p] for p in scr1_pals]

    # Assign each cell's best SCR1 palette and collect residual pixels (> threshold error) for SCR2
    RESID_THRESH = 2800
    s1_best_pal: List[int] = []
    s2_resid_counts: List[List[Tuple[int, int]]] = []
    for ci, trgb in enumerate(cell_rgbs):
        best_pi = 0
        best_err = 1 << 60
        for pi, prgb in enumerate(scr1_prgb):
            err = 0
            for rgb in trgb:
                d0 = rgb_dist2(rgb, backdrop_rgb)
                d1 = rgb_dist2(rgb, prgb[1])
                d2 = rgb_dist2(rgb, prgb[2])
                d3 = rgb_dist2(rgb, prgb[3])
                m = d0
                if d1 < m: m = d1
                if d2 < m: m = d2
                if d3 < m: m = d3
                err += m
            if err < best_err:
                best_err = err
                best_pi = pi
        s1_best_pal.append(best_pi)
        prgb = scr1_prgb[best_pi]
        rcnts: Dict[int, int] = {}
        for rgb in trgb:
            d0 = rgb_dist2(rgb, backdrop_rgb)
            d1 = rgb_dist2(rgb, prgb[1])
            d2 = rgb_dist2(rgb, prgb[2])
            d3 = rgb_dist2(rgb, prgb[3])
            m = min(d0, d1, d2, d3)
            if m > RESID_THRESH:
                k = kpal.rgb8_to_k2ge(*rgb)
                if k != backdrop_k:
                    rcnts[k] = rcnts.get(k, 0) + 1
        s2_resid_counts.append(sorted(rcnts.items(), key=lambda z: (-z[1], z[0])))

    # Pass 2: Choose 12 SCR2 palettes (hardware slots 4..15, keeping 0..3 for UI finale text)
    scr2_pals = choose_palettes_greedy(s2_resid_counts, 12, scr1_pals[0])
    scr2_prgb = [[kpal.k2ge_to_rgb8(c) for c in p] for p in scr2_pals]

    # Jointly quantize each cell onto (SCR1 pal, SCR2 pal)
    s1_uniq: List[Tuple[int, ...]] = []
    s1_lut: Dict[Tuple[int, ...], Tuple[int, int, int]] = {}
    s1_cmap: List[Tuple[int, int, int, int]] = []
    s1_cell_rgbs: List[List[Tuple[int, int, int]]] = []

    s2_uniq: List[Tuple[int, ...]] = []
    s2_lut: Dict[Tuple[int, ...], Tuple[int, int, int]] = {}
    s2_cmap: List[Tuple[int, int, int, int]] = []
    s2_cell_rgbs: List[List[Tuple[int, int, int]]] = []

    for ci, trgb in enumerate(cell_rgbs):
        p1i = s1_best_pal[ci]
        pr1 = scr1_prgb[p1i]
        # Find best SCR2 palette to pair with pr1
        best_p2i = 0
        best_pair_err = 1 << 60
        for p2i, pr2 in enumerate(scr2_prgb):
            err = 0
            for rgb in trgb:
                m = rgb_dist2(rgb, backdrop_rgb)
                for c in (pr1[1], pr1[2], pr1[3], pr2[1], pr2[2], pr2[3]):
                    d = rgb_dist2(rgb, c)
                    if d < m:
                        m = d
                err += m
            if err < best_pair_err:
                best_pair_err = err
                best_p2i = p2i

        pr2 = scr2_prgb[best_p2i]
        idx1 = [0] * 64
        idx2 = [0] * 64
        rgb1 = [backdrop_rgb] * 64
        rgb2 = [backdrop_rgb] * 64
        for k, rgb in enumerate(trgb):
            # Prefer SCR1 unless SCR2 is strictly closer (by > 256) so SCR2 stays sparse/reusable
            d_bg = rgb_dist2(rgb, backdrop_rgb)
            c1 = [(rgb_dist2(rgb, pr1[i]), i) for i in (1, 2, 3)]
            c2 = [(rgb_dist2(rgb, pr2[i]), i) for i in (1, 2, 3)]
            b1_d, b1_i = min(c1)
            b2_d, b2_i = min(c2)
            if d_bg <= b1_d and d_bg <= b2_d:
                pass
            elif b1_d <= b2_d + 256:
                idx1[k] = b1_i
                rgb1[k] = pr1[b1_i]
            else:
                idx2[k] = b2_i
                rgb2[k] = pr2[b2_i]

        t1 = tuple(idx1)
        t2 = tuple(idx2)
        s1_cell_rgbs.append(rgb1)
        s2_cell_rgbs.append(rgb2)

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
        s1_uniq, s1_cmap, s1_cell_rgbs, scr1_prgb, backdrop_rgb, max_scr1_tiles
    )
    s2_uniq, s2_cmap = prune_tiles_l2(
        s2_uniq, s2_cmap, s2_cell_rgbs, scr2_prgb, backdrop_rgb, max_scr2_tiles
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
    if sepia_im is not None:
        s_scaled = sepia_im.convert("RGB").resize((160, 120), Image.LANCZOS)
        spx = s_scaled.load()
        # Average sepia RGB per (plane, pal_idx, color_idx) across all pixels assigned to that slot
        def fit_sepia_pals(cmap1, uniq1, cmap2, uniq2):
            sums1 = [[[0, 0, 0, 0] for _ in range(4)] for _ in range(16)]
            sums2 = [[[0, 0, 0, 0] for _ in range(4)] for _ in range(12)]
            bg_sum = [0, 0, 0, 0]
            for ty in range(15):
                for tx in range(20):
                    ci_cell = ty * 20 + tx
                    u1, p1i, hf1, vf1 = cmap1[ci_cell]
                    u2, p2i, hf2, vf2 = cmap2[ci_cell]
                    t1 = flip_idx64(uniq1[u1], hf1, vf1) if u1 >= 0 else None
                    t2 = flip_idx64(uniq2[u2], hf2, vf2) if u2 >= 0 else None
                    for y in range(8):
                        for x in range(8):
                            sr, sg, sb = spx[tx * 8 + x, ty * 8 + y]
                            v1 = t1[y * 8 + x] if t1 is not None else 0
                            v2 = t2[y * 8 + x] if t2 is not None else 0
                            if v1 > 0:
                                st = sums1[p1i][v1]
                                st[0] += sr; st[1] += sg; st[2] += sb; st[3] += 1
                            elif v2 > 0:
                                st = sums2[p2i][v2]
                                st[0] += sr; st[1] += sg; st[2] += sb; st[3] += 1
                            else:
                                bg_sum[0] += sr; bg_sum[1] += sg; bg_sum[2] += sb; bg_sum[3] += 1

            def finish(sums, n_pals):
                out_p = []
                for pi in range(n_pals):
                    p4 = [0]
                    for cv in (1, 2, 3):
                        st = sums[pi][cv]
                        if st[3] > 0:
                            k = kpal.rgb8_to_k2ge(st[0] // st[3], st[1] // st[3], st[2] // st[3])
                        else:
                            k = 0x579
                        p4.append(k)
                    out_p.append(tuple(p4))
                return out_p

            bg_k = kpal.rgb8_to_k2ge(
                bg_sum[0] // max(1, bg_sum[3]),
                bg_sum[1] // max(1, bg_sum[3]),
                bg_sum[2] // max(1, bg_sum[3]),
            )
            return finish(sums1, 16), finish(sums2, 12), bg_k

        sep_s1, sep_s2, sep_bg = fit_sepia_pals(s1_cmap, s1_uniq, s2_cmap, s2_uniq)
        sepia_out = {
            "bg": sep_bg,
            "s1_pals": [c for p in sep_s1 for c in p],
            "s2_pals": [c for p in sep_s2 for c in p],
            "s1_prgb": [[kpal.k2ge_to_rgb8(c) for c in p] for p in sep_s1],
            "s2_prgb": [[kpal.k2ge_to_rgb8(c) for c in p] for p in sep_s2],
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

    prev_color = render_prev(backdrop_rgb, scr1_prgb, scr2_prgb)
    prev_sepia = (
        render_prev(
            kpal.k2ge_to_rgb8(sepia_out["bg"]),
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
    im: Image.Image,
    pals: List[Tuple[int, int, int, int]],
    allowed_pals: Sequence[int],
    ox: int,
    oy: int,
) -> Tuple[List[List[int]], List[int], List[int], List[int], Image.Image]:
    """Slice an RGBA sprite into non-empty 8x8 K2GE metasprite cells picking the best palette per cell."""
    w, h = im.size
    tw = (w + 7) // 8
    th = (h + 7) // 8
    px = im.load()
    pal_rgbs = [[kpal.k2ge_to_rgb8(c) for c in p] for p in pals]

    tiles: List[List[int]] = []
    cdx: List[int] = []
    cdy: List[int] = []
    cpal: List[int] = []
    prev = Image.new("RGBA", (tw * 8, th * 8), (0, 0, 0, 0))
    ppx = prev.load()

    for ty in range(th):
        for tx in range(tw):
            cell_px: List[Tuple[int, int, int] | None] = []
            any_op = False
            for y in range(8):
                gy = ty * 8 + y
                for x in range(8):
                    gx = tx * 8 + x
                    if gx < w and gy < h:
                        r, g, b, a = px[gx, gy]
                        if a >= 128:
                            cell_px.append((r, g, b))
                            any_op = True
                            continue
                    cell_px.append(None)
            if not any_op:
                continue

            best_pi = allowed_pals[0]
            best_err = 1 << 60
            best_idxs = [0] * 64
            for pi in allowed_pals:
                prgb = pal_rgbs[pi]
                err = 0
                idxs = [0] * 64
                for k, rgb in enumerate(cell_px):
                    if rgb is None:
                        continue
                    d1 = rgb_dist2(rgb, prgb[1])
                    d2 = rgb_dist2(rgb, prgb[2])
                    d3 = rgb_dist2(rgb, prgb[3])
                    bi, m = 1, d1
                    if d2 < m:
                        bi, m = 2, d2
                    if d3 < m:
                        bi = 3
                    idxs[k] = bi
                    err += m
                if err < best_err:
                    best_err = err
                    best_pi = pi
                    best_idxs = idxs

            tiles.append(encode_k2ge_tile(best_idxs))
            cdx.append(tx * 8 - ox)
            cdy.append(ty * 8 - oy)
            cpal.append(best_pi)
            prgb = pal_rgbs[best_pi]
            for y in range(8):
                for x in range(8):
                    ci = best_idxs[y * 8 + x]
                    if ci != 0:
                        r, g, b = prgb[ci]
                        ppx[tx * 8 + x, ty * 8 + y] = (r, g, b, 255)

    return tiles, cdx, cdy, cpal, prev


def extract_ending_sprites(
    app: bytes, code_off: int, chr4: bytes, xs_cloud_rgba: Image.Image
) -> Dict[str, object]:
    """Extract all ending OAM sprites with dedicated crisp K2GE sprite palettes (slots 0..9)."""
    # Ending OAM palettes (10 slots -> 40 u16 words, loaded into HW_PAL_SPR[0..39])
    # Slot 0: Tornado red body + gold wing stripe + dark outline
    # Slot 1: Tornado white tail/propeller + grey engine + cyan thrust/outline
    # Slot 2: Sonic (blue, peach/white, dark outline)
    # Slot 3: Sonic shoes / red accent + peach + dark outline
    # Slot 4: Tails (golden orange, white, dark brown outline)
    # Slot 5: Knuckles (crimson red, peach/white, dark outline)
    # Slot 6: Amy (vivid pink, white/peach, dark outline)
    # Slot 7: Sparkle B (pure white, bright cyan, deep sky glow)
    # Slot 8: Foreground XS cloud (pure white, pale cyan, sky blue shadow)
    # Slot 9: Super Sonic gold (bright yellow, white, warm amber outline)
    spr_pals: List[Tuple[int, int, int, int]] = [
        (0x0000, 0x0112, 0x002F, 0x00CF),  # 0: Tornado red fuselage + gold wing stripe
        (0x0000, 0x0333, 0x0EBB, 0x0FFF),  # 1: Tornado metallic engine + cyan thrust + white
        (0x0000, 0x0112, 0x0F40, 0x0FFF),  # 2: Sonic blue + white
        (0x0000, 0x0112, 0x002E, 0x08BF),  # 3: Sonic red shoes + peach
        (0x0000, 0x0136, 0x009F, 0x0FFF),  # 4: Tails golden orange + white
        (0x0000, 0x0114, 0x012E, 0x08BF),  # 5: Knuckles red + peach
        (0x0000, 0x0214, 0x0A5F, 0x0FFF),  # 6: Amy pink + white
        (0x0000, 0x0D82, 0x0FEA, 0x0FFF),  # 7: Space sparkle cyan-white
        (0x0000, 0x0FA6, 0x0FDA, 0x0FFF),  # 8: Foreground cloud XS
        (0x0000, 0x0057, 0x00FF, 0x0FFF),  # 9: Super Sonic golden glow
        (0x0000, 0x0112, 0x002F, 0x0FFF),  # 10: Tornado red + crisp white SONIC tail stripe
    ]

    def dec_scaled(aid: int, var: int, fi: int, tw: int, th: int) -> Image.Image:
        g, pal16 = ex.decode_sonicn_oam_sprite(app, code_off, chr4, aid, var, fi)
        im = crop_tight_rgba(grid_to_rgba(g, pal16))
        return downsample_outline_preserving(im, tw, th)

    def dec_native(aid: int, var: int, fi: int) -> Image.Image:
        g, pal16 = ex.decode_sonicn_oam_sprite(app, code_off, chr4, aid, var, fi)
        return grid_to_rgba(g, pal16)

    # Ordered sprite IDs matching defines in sa1_ending_gfx.h
    # 0..1  : Tornado side f0, f1 (64x32, centered at 32, 16)
    # 2..3  : Pilot face Sonic (v0), Tails (v1) (16x16, centered at 8, 8)
    # 4..7  : Sparkle B f0..f3 (native 32x32, centered at 16, 16)
    # 8     : Foreground drifting cloud XS (32x16, centered at 16, 8)
    # 9..11 : Char 0 Sonic  (fall0, fall1, wing) (16x24, centered at 8, 12)
    # 12..14: Char 1 Tails  (fall0, fall1, wing) (16x24, centered at 8, 12)
    # 15..17: Char 2 Knux   (fall0, fall1, wing) (16x24, centered at 8, 12)
    # 18..20: Char 3 Amy    (fall0, fall1, wing) (16x24, centered at 8, 12)
    specs = [
        ("END_SPR_TORNADO_0",   dec_scaled(736, 0, 0, 64, 32), (0, 1, 10), 32, 16),
        ("END_SPR_TORNADO_1",   dec_scaled(736, 0, 1, 64, 32), (0, 1, 10), 32, 16),
        ("END_SPR_PILOT_SONIC", dec_scaled(805, 0, 0, 16, 16), (2, 3),  8,  8),
        ("END_SPR_PILOT_TAILS", dec_scaled(805, 1, 0, 16, 16), (4,),    8,  8),
        ("END_SPR_SPARKLE_0",   dec_native(732, 0, 0),         (7,),   16, 16),
        ("END_SPR_SPARKLE_1",   dec_native(732, 0, 1),         (7,),   16, 16),
        ("END_SPR_SPARKLE_2",   dec_native(732, 0, 2),         (7,),   16, 16),
        ("END_SPR_SPARKLE_3",   dec_native(732, 0, 3),         (7,),   16, 16),
        ("END_SPR_CLOUD_XS",    xs_cloud_rgba,                 (8,),   16,  8),
        ("END_SPR_SONIC_FALL0", dec_scaled(85,  0, 0, 16, 24), (2, 3),  8, 12),
        ("END_SPR_SONIC_FALL1", dec_scaled(85,  0, 1, 16, 24), (2, 3),  8, 12),
        ("END_SPR_SONIC_WING",  dec_scaled(88,  0, 0, 16, 24), (2, 3),  8, 12),
        ("END_SPR_TAILS_FALL0", dec_scaled(184, 0, 0, 16, 24), (4,),    8, 12),
        ("END_SPR_TAILS_FALL1", dec_scaled(184, 0, 1, 16, 24), (4,),    8, 12),
        ("END_SPR_TAILS_WING",  dec_scaled(187, 0, 0, 16, 24), (4,),    8, 12),
        ("END_SPR_KNUX_FALL0",  dec_scaled(284, 0, 0, 16, 24), (5,),    8, 12),
        ("END_SPR_KNUX_FALL1",  dec_scaled(284, 0, 1, 16, 24), (5,),    8, 12),
        ("END_SPR_KNUX_WING",   dec_scaled(287, 0, 0, 16, 24), (5,),    8, 12),
        ("END_SPR_AMY_FALL0",   dec_scaled(383, 0, 0, 16, 24), (6,),    8, 12),
        ("END_SPR_AMY_FALL1",   dec_scaled(383, 0, 1, 16, 24), (6,),    8, 12),
        ("END_SPR_AMY_WING",    dec_scaled(386, 0, 0, 16, 24), (6,),    8, 12),
    ]

    all_tile_words: List[int] = []
    frame_start: List[int] = []
    frame_count: List[int] = []
    cell_dx: List[int] = []
    cell_dy: List[int] = []
    cell_pal: List[int] = []
    previews: List[Tuple[str, Image.Image]] = []

    for name, im, apals, ox, oy in specs:
        tiles, dx, dy, cp, pim = quantize_metacells(im, spr_pals, apals, ox, oy)
        frame_start.append(len(cell_dx))
        frame_count.append(len(tiles))
        for tw in tiles:
            all_tile_words.extend(tw)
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
    ]

    sky = extract_sky_bg(rom)
    clouds = extract_clouds_scr1(app, code_off, chr4)
    few_days = extract_few_days_card(app, code_off, chr4)
    sprs = extract_ending_sprites(app, code_off, chr4, clouds["xs_rgba"])

    # Decode SA1 ending illustrations (128x96) and convert to dual-plane 160x120 K2GE
    g_a0, p_a0 = ex.decode_sonicn_oam_sprite(app, code_off, chr4, 733, 0, 0)
    g_a1, p_a1 = ex.decode_sonicn_oam_sprite(app, code_off, chr4, 733, 1, 0)
    g_b0, p_b0 = ex.decode_sonicn_oam_sprite(app, code_off, chr4, 734, 0, 0)
    g_b1, p_b1 = ex.decode_sonicn_oam_sprite(app, code_off, chr4, 734, 1, 0)

    art_a0 = extract_dual_plane_art("art_a0", grid_to_rgba(g_a0, p_a0), 260, 150)
    art_a1 = extract_dual_plane_art("art_a1", grid_to_rgba(g_a1, p_a1), 280, 155)
    art_b = extract_dual_plane_art(
        "art_b",
        grid_to_rgba(g_b1, p_b1),
        270,
        160,
        sepia_im=grid_to_rgba(g_b0, p_b0),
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
    sc_sheet = Image.new("RGB", (440, 264), (20, 44, 96))
    sc_sheet.paste(sky["preview"], (4, 4))
    sc_sheet.paste(clouds["preview"], (172, 4))
    sc_sheet.paste(few_days["preview"], (172, 140))
    sx, sy, rh = 172, 164, 0
    for _sn, pim in sprs["previews"]:
        w, h = pim.size
        if sx + w + 4 > 436:
            sx = 172
            sy += rh + 4
            rh = 0
        sc_sheet.paste(pim, (sx, sy), pim)
        sx += w + 4
        rh = max(rh, h)
    sc_sheet.resize((440 * 2, 264 * 2), Image.NEAREST).save(PREV_DIR / "sa1_endings_sprites_2x.png")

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

/* Ending OAM sprites (loaded dynamically into VRAM 256..438 during endings) */
{spr_defs}
#define END_SPR_COUNT           {len(sprs['names'])}u
#define END_SPR_TOTAL_TILES     {sprs['tile_count']}u
#define END_SPR_PAL_WORDS       {len(sprs['pals'])}u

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
