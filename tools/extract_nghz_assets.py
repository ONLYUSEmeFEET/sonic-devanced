#!/usr/bin/env python3
"""
extract_nghz_assets.py - Exact script-extracted Neo Green Hill Zone Act 1
collision and K2GE 2bpp graphics pipeline for Sonic Devanced (NGPC).

Inputs (verified against canonical SonicN Retail v1.0.14 SHA-256 hashes):
  - reference/sonicn/retail_v1.0.14/system/apps/sonicn/etcdata.bin
  - reference/sonicn/retail_v1.0.14/system/apps/sonicn/action_char4.bin
  - reference/sonicn/retail_v1.0.14/system/apps/sonicn/sonicn.app

Outputs (generated locally under build/, never committed to public Git):
  - build/gen_assets/nghz_act1_coll.h / .c   (bit-exact SnCollisionMap)
  - build/gen_assets/nghz_act1_gfx.h  / .c   (K2GE 2bpp tiles, palettes, maps, sprites)
  - build/gen_assets/nghz_act1_manifest.json (budget & provenance audit)
  - build/ngpc_preview/*.png                 (offline K2GE 160x152 LetterBox previews)
"""

from __future__ import annotations

import hashlib
import json
import pathlib
import struct
import sys
from collections import Counter
from typing import Dict, List, Sequence, Tuple

from PIL import Image

def load_canonical_manifest(repo: pathlib.Path) -> Dict[str, str]:
    manifest_path = repo / "manifests/canonical_sonicn_v1.0.14.sha256"
    if not manifest_path.is_file():
        raise FileNotFoundError(f"Missing canonical SHA-256 manifest: {manifest_path}")
    out: Dict[str, str] = {}
    for line in manifest_path.read_text(encoding="utf-8").splitlines():
        s = line.strip()
        if not s or s.startswith("#"):
            continue
        parts = s.split()
        if len(parts) >= 2:
            out[parts[1]] = parts[0].lower()
    return out

# Verified retail etcdata.bin offsets for Neo Green Hill Zone Act 1 (from sonicn.app 0x1014BF48 & 0x1014C5F0)
OFF_FG_PAL       = 0x064340  # 512 bytes (256 BGR555 colors)
OFF_FG_TILES     = 0x064540  # 31,424 static bytes (982 4bpp tiles) + 4*0x1C0 anim
FG_STATIC_TILES  = 982
OFF_COLL_HMAP    = 0x06C700  # SonicN LZ/RLE -> 7,856 bytes
OFF_COLL_ROT     = 0x06CD30  # SonicN LZ/RLE -> 982 bytes
OFF_METATILES    = 0x06CE70  # SonicN LZ/RLE -> 50,976 bytes (177 metatiles x 12x12 u16)
OFF_MAP_FRONT    = 0x070210  # SonicN LZ/RLE -> 1,904 bytes (136x14)
OFF_MAP_BACK     = 0x070330  # SonicN LZ/RLE -> 1,904 bytes (136x14)
OFF_COLL_FLAGS   = 0x070590  # SonicN LZ/RLE -> 246 bytes

OFF_BG_TILES     = 0x120850  # 6,656 bytes (208 4bpp tiles)
BG_TILE_COUNT    = 208
OFF_BG_MAP       = 0x122250  # SonicN LZ/RLE -> 2,048 bytes (32x32 u16)

OFF_SONIC_PAL    = 0x013D20  # 32 bytes (16 BGR555 colors)
OFF_RING_PAL     = 0x013C80  # 32 bytes (16 BGR555 colors)

# Verified retail action_char4.bin offsets for Sonic & Ring frames
SONIC_FRAMES_SPEC = [
    ("idle_0", 0x000000, 32, 40),
    ("walk_0", 0x006180, 64, 64),
    ("walk_1", 0x007180, 64, 64),
    ("walk_2", 0x008180, 64, 64),
    ("walk_3", 0x009180, 64, 64),
    ("run_0",  0x00A180, 64, 64),
    ("run_1",  0x00A980, 64, 64),
    ("run_2",  0x00B180, 64, 64),
    ("run_3",  0x00B980, 64, 64),
    ("spin_0", 0x00D120, 32, 32),
    ("spin_1", 0x00D320, 32, 32),
    ("spin_2", 0x00D520, 32, 32),
    ("spin_3", 0x00D720, 32, 32),
]

RING_FRAMES_SPEC = [
    ("ring_0", 0x2A2480, 16, 16),
    ("ring_1", 0x2A2500, 16, 16),
    ("ring_2", 0x2A2580, 16, 16),
    ("ring_3", 0x2A2600, 16, 16),
]

MAP_W_META = 136
MAP_H_META = 14
PX_WIDTH   = 0x3300  # 13,056
PX_HEIGHT  = 0x0540  # 1,344

# K2GE hardware limits
K2GE_MAX_TILES   = 512
K2GE_MAX_PALS    = 16
VRAM_RESERVE_SPR = 72   # Dynamic slots above static pool: Sonic (<=48) + Ring (4) + HUD/font (20)
VRAM_MAX_BG      = 96   # Budget for SCR2 parallax sky/ocean/islands (incl. blank tile 0)
VRAM_MAX_BG_FG   = K2GE_MAX_TILES - VRAM_RESERVE_SPR  # 440 static BG + FG tiles


def verify_and_load(retail_root: pathlib.Path, rel_path: str, manifest: Dict[str, str]) -> Tuple[bytes, str]:
    p = retail_root / rel_path
    if not p.is_file():
        raise FileNotFoundError(f"Missing canonical retail file: {p}")
    data = p.read_bytes()
    sha = hashlib.sha256(data).hexdigest()
    exp = manifest[rel_path]
    if sha != exp:
        raise ValueError(f"SHA-256 mismatch for {rel_path}: got {sha}, expected {exp}")
    return data, sha


def sn_etc_decomp(buf: bytes, off: int) -> bytes:
    """Exact SonicN retail LZ/RLE decompressor (sonicn.app VA 0x1000A190..0x1000A350)."""
    clen = struct.unpack_from("<I", buf, off)[0]
    p = off + 4
    end = p + clen
    out = bytearray()
    while p < end:
        b = buf[p]
        p += 1
        tag = b & 0xC0
        if tag == 0x00:
            cnt = (b & 0x3F) + 1
            out.extend(buf[p : p + cnt])
            p += cnt
        elif tag == 0x40:
            cnt = (b & 0x3F) + 3
            val = buf[p]
            p += 1
            out.extend([val] * cnt)
        elif tag == 0x80:
            cnt = (b & 0x3F) + 3
            disp = buf[p] + 3
            p += 1
            for _ in range(cnt):
                out.append(out[-disp])
        else:
            raise ValueError(f"Unexpected compression tag 0x{b:02X} at 0x{p-1:X}")
    return bytes(out)


def bgr555_to_k2ge(c15: int) -> int:
    """Convert GBA 15-bit BGR555 to NGPC K2GE 12-bit 0x0BGR."""
    r4 = (c15 & 0x1F) >> 1
    g4 = ((c15 >> 5) & 0x1F) >> 1
    b4 = ((c15 >> 10) & 0x1F) >> 1
    return (b4 << 8) | (g4 << 4) | r4


def k2ge_to_rgb8(c12: int) -> Tuple[int, int, int]:
    r = (c12 & 0xF) * 17
    g = ((c12 >> 4) & 0xF) * 17
    b = ((c12 >> 8) & 0xF) * 17
    return (r, g, b)


def k2ge_dist2(a: int, b: int) -> int:
    dr = (a & 0xF) - (b & 0xF)
    dg = ((a >> 4) & 0xF) - ((b >> 4) & 0xF)
    db = ((a >> 8) & 0xF) - ((b >> 8) & 0xF)
    # Perceptual luma weighting (2R, 4G, 1B) in 4-bit space
    return 2 * dr * dr + 4 * dg * dg + db * db


def decode_4bpp_tile(buf: bytes, off: int) -> List[int]:
    """Decode one GBA 8x8 4bpp tile (32 bytes) to 64 palette indices (0..15)."""
    px = [0] * 64
    for i in range(32):
        b = buf[off + i]
        px[i * 2] = b & 0x0F
        px[i * 2 + 1] = (b >> 4) & 0x0F
    return px


def encode_k2ge_tile(idx64: Sequence[int]) -> Tuple[int, ...]:
    """Encode 64 2-bit indices (0..3) to 8 K2GE u16 row words (MSB = x=0)."""
    words = []
    for row in range(8):
        w = 0
        base = row * 8
        for col in range(8):
            w |= (idx64[base + col] & 3) << (14 - col * 2)
        words.append(w)
    return tuple(words)


def flip_tile_indices(idx64: Sequence[int], hflip: bool, vflip: bool) -> Tuple[int, ...]:
    out = [0] * 64
    for y in range(8):
        sy = 7 - y if vflip else y
        for x in range(8):
            sx = 7 - x if hflip else x
            out[y * 8 + x] = idx64[sy * 8 + sx]
    return tuple(out)


def build_layer_palettes(
    tile_rgb_lists: List[List[int]],
    max_pals: int = K2GE_MAX_PALS,
) -> List[Tuple[int, int, int, int]]:
    """
    Build up to max_pals K2GE palettes (color 0 = transparent 0x000, colors 1..3 opaque)
    by greedily selecting representative 3-color palettes from high-weight tile histograms
    and refining with Lloyd-style assignment.
    """
    # Compute top-3 color tuple per non-empty tile
    tile_triples: List[Tuple[Tuple[int, ...], int]] = []
    triple_weights: Counter = Counter()
    for cols in tile_rgb_lists:
        opaque = [c for c in cols if c >= 0]
        if not opaque:
            continue
        hist = Counter(opaque)
        # Pick up to 3 distinct colors maximizing pixel coverage + diversity
        chosen: List[int] = []
        # First pick most frequent color
        c0 = hist.most_common(1)[0][0]
        chosen.append(c0)
        rem = [c for c in hist if c != c0]
        while len(chosen) < 3 and rem:
            # Pick color maximizing freq * min_dist_to_chosen
            best_c = max(rem, key=lambda c: hist[c] * (min(k2ge_dist2(c, x) for x in chosen) + 4))
            chosen.append(best_c)
            rem.remove(best_c)
        while len(chosen) < 3:
            chosen.append(chosen[-1])
        key = tuple(sorted(chosen))
        triple_weights[key] += len(opaque)
        tile_triples.append((key, len(opaque)))

    # Seed up to max_pals diverse palettes using weighted farthest-first
    candidates = [k for k, _w in triple_weights.most_common()]
    if not candidates:
        return [(0, 0, 0, 0)]

    pals: List[Tuple[int, int, int]] = [candidates[0]]
    while len(pals) < max_pals and len(pals) < len(candidates):
        def pal_err(tr: Tuple[int, int, int], pal: Tuple[int, int, int]) -> int:
            return sum(min(k2ge_dist2(c, p) for p in pal) for c in tr)

        best_cand = None
        best_score = -1
        for cand in candidates:
            if cand in pals:
                continue
            min_e = min(pal_err(cand, p) for p in pals)
            if min_e == 0:
                continue
            score = min_e * triple_weights[cand]
            if score > best_score:
                best_score = score
                best_cand = cand
        if best_cand is None:
            break
        pals.append(best_cand)

    # Sort palette entries by luma (dark -> mid -> light) for clean visual coherence
    def luma(c12: int) -> int:
        return 2 * (c12 & 0xF) + 4 * ((c12 >> 4) & 0xF) + ((c12 >> 8) & 0xF)

    out_pals: List[Tuple[int, int, int, int]] = []
    for p in pals:
        sp = tuple(sorted(p, key=luma))
        out_pals.append((0, sp[0], sp[1], sp[2]))
    return out_pals


def quantize_tile_to_best_pal(
    cols64: Sequence[int],
    pals: Sequence[Tuple[int, int, int, int]],
) -> Tuple[int, Tuple[int, ...], int]:
    """Map a 64-pixel tile (-1 = transparent, >=0 = K2GE 0x0BGR) to best palette & 2bpp indices."""
    best_pal = 0
    best_err = 1 << 30
    best_idx = [0] * 64
    for pi, pal in enumerate(pals):
        err = 0
        idxs = [0] * 64
        for i, c in enumerate(cols64):
            if c < 0:
                idxs[i] = 0
            else:
                d1 = k2ge_dist2(c, pal[1])
                d2 = k2ge_dist2(c, pal[2])
                d3 = k2ge_dist2(c, pal[3])
                if d1 <= d2 and d1 <= d3:
                    idxs[i] = 1
                    err += d1
                elif d2 <= d3:
                    idxs[i] = 2
                    err += d2
                else:
                    idxs[i] = 3
                    err += d3
        if err < best_err:
            best_err = err
            best_pal = pi
            best_idx = idxs
    return best_pal, tuple(best_idx), best_err


class TilePool:
    """Shared K2GE 512-tile VRAM pool with exact H/V-flip deduplication."""

    def __init__(self) -> None:
        self.tiles: List[Tuple[int, ...]] = [tuple([0] * 8)]  # tile 0 = blank transparent
        self.lookup: Dict[Tuple[int, ...], Tuple[int, int, int]] = {
            tuple([0] * 8): (0, 0, 0)
        }
        self.raw_idx: List[Tuple[int, ...]] = [tuple([0] * 64)]

    def add_or_find(self, idx64: Sequence[int]) -> Tuple[int, int, int]:
        """Returns (tile_id, hflip, vflip)."""
        words = encode_k2ge_tile(idx64)
        if words in self.lookup:
            return self.lookup[words]
        # Register new tile and all 4 flip variants
        tid = len(self.tiles)
        self.tiles.append(words)
        self.raw_idx.append(tuple(idx64))
        for vf in (0, 1):
            for hf in (0, 1):
                fw = encode_k2ge_tile(flip_tile_indices(idx64, bool(hf), bool(vf)))
                if fw not in self.lookup:
                    self.lookup[fw] = (tid, hf, vf)
        return (tid, 0, 0)


def reduce_tiles_to_budget(
    base_vram_idx: int,
    entries: Dict[Tuple, Tuple[int, Tuple[int, ...], int]],
    usage: Counter,
    pals: Sequence[Tuple[int, int, int, int]],
    max_total_tiles: int,
    label: str = "FG",
) -> Tuple[List[Tuple[int, ...]], Dict[Tuple, Tuple[int, int, int, int]]]:
    """
    Pack quantized 2bpp tiles into remaining K2GE VRAM slots using exact
    flip-deduplication first, then true RGB444 palette-aware nearest-neighbor
    merging (matching actual rendered K2GE colors, not raw palette indices).
    """
    pool = TilePool()
    key_to_local: Dict[Tuple, Tuple[int, int, int, int]] = {}
    local_weights: Counter = Counter()
    # Track most common palette per local tile pattern for accurate color comparison
    local_pal_counts: Dict[int, Counter] = {}

    for key, (kpal, idx64, _err) in entries.items():
        ltid, hf, vf = pool.add_or_find(idx64)
        key_to_local[key] = (ltid, hf, vf, kpal)
        w = usage.get(key, 1)
        local_weights[ltid] += w
        if ltid not in local_pal_counts:
            local_pal_counts[ltid] = Counter()
        local_pal_counts[ltid][kpal] += w

    budget = max_total_tiles - base_vram_idx
    unique_cnt = len(pool.tiles) - 1  # exclude blank tile 0
    print(f"[extract] {label} unique 2bpp tiles after flip-dedupe: {unique_cnt} (budget: {budget})")

    if unique_cnt <= budget:
        remap = {i: (0 if i == 0 else base_vram_idx + i - 1) for i in range(len(pool.tiles))}
        out_tiles = pool.tiles[1:]
        out_map = {}
        for key, (ltid, hf, vf, kpal) in key_to_local.items():
            out_map[key] = (remap[ltid], kpal, hf, vf)
        return out_tiles, out_map

    ranked = [tid for tid, _w in local_weights.most_common() if tid != 0]
    for tid in range(1, len(pool.tiles)):
        if tid not in local_weights:
            ranked.append(tid)

    kept = ranked[:budget]
    dropped = ranked[budget:]
    print(f"[extract] {label}: merging {len(dropped)} rare tiles into {len(kept)} kept VRAM tiles...")

    # Precompute 4-flip raw 2bpp patterns + dominant palette for kept tiles
    kept_patterns: List[Tuple[int, int, int, Tuple[int, ...]]] = []
    for ktid in kept:
        base_idx = pool.raw_idx[ktid]
        for vf in (0, 1):
            for hf in (0, 1):
                kept_patterns.append((ktid, hf, vf, flip_tile_indices(base_idx, bool(hf), bool(vf))))

    # Note: a dropped tile keeps its OWN palette kpal when drawn via a merged tile pattern,
    # so we evaluate error using the dropped tile's own palette (dpal[didx[i]] vs dpal[kidx[i]]).
    # Penalize transparency mismatch heavily and prefer exact silhouette & luma structure.
    merge_map: Dict[int, Tuple[int, int, int]] = {0: (0, 0, 0)}
    for ktid in kept:
        merge_map[ktid] = (ktid, 0, 0)

    for dtid in dropped:
        didx = pool.raw_idx[dtid]
        dom_pal = local_pal_counts[dtid].most_common(1)[0][0]
        dpal = pals[dom_pal]
        best_choice = (kept[0], 0, 0)
        best_cost = 1 << 30
        for ktid, hf, vf, kidx in kept_patterns:
            cost = 0
            for i in range(64):
                a, b = didx[i], kidx[i]
                if a != b:
                    if (a == 0) != (b == 0):
                        cost += 250
                    else:
                        cost += k2ge_dist2(dpal[a], dpal[b]) + 2
                if cost >= best_cost:
                    break
            if cost < best_cost:
                best_cost = cost
                best_choice = (ktid, hf, vf)
        merge_map[dtid] = best_choice

    kept_to_vram = {0: 0}
    out_tiles = []
    for i, ktid in enumerate(kept):
        kept_to_vram[ktid] = base_vram_idx + i
        out_tiles.append(pool.tiles[ktid])

    out_map = {}
    for key, (ltid, hf, vf, kpal) in key_to_local.items():
        mtid, mhf, mvf = merge_map[ltid]
        out_map[key] = (kept_to_vram[mtid], kpal, hf ^ mhf, vf ^ mvf)
    return out_tiles, out_map


def decode_sprite_frame_4bpp(buf: bytes, off: int, w: int, h: int) -> List[List[int]]:
    """Decode a GBA 4bpp sprite sheet of size (w, h) into a 2D pixel grid [y][x] in 0..15."""
    grid = [[0] * w for _ in range(h)]
    pos = off
    for ty in range(0, h, 8):
        for tx in range(0, w, 8):
            tpx = decode_4bpp_tile(buf, pos)
            pos += 32
            for r in range(8):
                for c in range(8):
                    grid[ty + r][tx + c] = tpx[r * 8 + c]
    return grid


def extract_dual_layer_sonic_frame(
    chr4: bytes,
    off: int,
    w: int,
    h: int,
    sonic_pal12: Sequence[int],
) -> Dict:
    """
    Split a retail 4bpp Sonic frame into K2GE Dual-Layer 6-Color sprites:
      - Layer A (PAL_SPR 0): Navy/Black outline (idx 1), Sonic Blue (idx 2), White gloves/eyes (idx 3)
      - Layer B (PAL_SPR 1): Dark brown/shadow (idx 1), Peach tan skin (idx 2), Red shoe (idx 3)
    Trims empty 8x8 cells so only active non-empty 8x8 tiles are stored and drawn!
    """
    # Exact K2GE 12-bit Sonic palettes derived from retail etcdata.bin @ 0x013D20
    # Retail Sonic palette indices:
    #   0=transparent, 1=light gray, 2=dark blue, 3=royal blue, 4=navy/outline,
    #   5=green eye, 6=cream, 7=gold buckle, 8=dark brown, 9=peach skin,
    #   10=dark red, 11=bright red, 12=dark gray/outline, 13=white, 14=mid gray, 15=cyan highlight
    pal_a = (0, sonic_pal12[4], sonic_pal12[3], sonic_pal12[13])   # outline/navy, Sonic blue, white
    pal_b = (0, sonic_pal12[8], sonic_pal12[9], sonic_pal12[11])   # dark brown, peach skin, bright red

    # Explicit semantic channel split matching retail Sonic Advance 16-color palette
    # (prevents blue/red bleeding across layers!)
    layer_a_map = {
        1: 3,   # light gray -> white/highlight
        2: 1,   # dark blue -> navy
        3: 2,   # royal blue -> Sonic blue
        4: 1,   # dark navy -> navy
        5: 2,   # green eye -> blue/mid (or could go to dark)
        12: 1,  # dark outline -> navy/dark
        13: 3,  # white -> white
        14: 1,  # mid gray -> navy
        15: 2,  # cyan highlight -> Sonic blue
    }
    layer_b_map = {
        6: 2,   # cream/light skin -> peach skin
        7: 2,   # gold buckle -> peach/gold
        8: 1,   # dark brown -> dark brown
        9: 2,   # peach skin -> peach skin
        10: 1,  # dark red -> dark brown/red shadow
        11: 3,  # bright red -> red shoe
    }

    grid = decode_sprite_frame_4bpp(chr4, off, w, h)
    # Find bounding box of non-zero pixels to center sprite cleanly
    min_x, max_x, min_y, max_y = w, -1, h, -1
    for y in range(h):
        for x in range(w):
            if grid[y][x] != 0:
                if x < min_x: min_x = x
                if x > max_x: max_x = x
                if y < min_y: min_y = y
                if y > max_y: max_y = y

    # Align crop origin to 8x8 tile boundaries and anchor feet consistently at y = +16
    cx0 = (min_x // 8) * 8
    cy0 = (min_y // 8) * 8
    cx1 = ((max_x // 8) + 1) * 8
    cy1 = ((max_y // 8) + 1) * 8
    # Horizontal center on sprite mass; vertical anchor puts feet at +15 px below player center
    anchor_x = (min_x + max_x + 1) // 2
    anchor_y = (max_y + 1) - 15

    cells = []
    for ty in range(cy0, cy1, 8):
        for tx in range(cx0, cx1, 8):
            idx_a = [0] * 64
            idx_b = [0] * 64
            has_a = False
            has_b = False
            for r in range(8):
                for c in range(8):
                    p = grid[ty + r][tx + c]
                    if p in layer_a_map:
                        idx_a[r * 8 + c] = layer_a_map[p]
                        has_a = True
                    elif p in layer_b_map:
                        idx_b[r * 8 + c] = layer_b_map[p]
                        has_b = True
            if has_a:
                cells.append({
                    "dx": tx - anchor_x,
                    "dy": ty - anchor_y,
                    "pal": 0,
                    "words": encode_k2ge_tile(idx_a),
                    "idx64": tuple(idx_a),
                })
            if has_b:
                cells.append({
                    "dx": tx - anchor_x,
                    "dy": ty - anchor_y,
                    "pal": 1,
                    "words": encode_k2ge_tile(idx_b),
                    "idx64": tuple(idx_b),
                })
    return {
        "pal_a": pal_a,
        "pal_b": pal_b,
        "cells": cells,
        "bbox": (cx0 - anchor_x, cy0 - anchor_y, cx1 - cx0, cy1 - cy0),
    }


def extract_ring_frame(chr4: bytes, off: int, ring_pal12: Sequence[int]) -> Dict:
    """Extract 16x16 Gold Ring frame mapped to PAL_SPR 2 (bronze outline, classic gold, bright shine)."""
    grid = decode_sprite_frame_4bpp(chr4, off, 16, 16)
    # Exact retail ring palette indices from etcdata.bin @ 0x013C80:
    #   [8]=0x46A bronze shadow, [4]=0x0CF rich Sonic gold, [2]=0x9FF bright yellow-white shine
    pal_r = (0, ring_pal12[8], ring_pal12[4], ring_pal12[2])

    cells = []
    for ty in (0, 8):
        for tx in (0, 8):
            idx = [0] * 64
            has_px = False
            for r in range(8):
                for c in range(8):
                    p = grid[ty + r][tx + c]
                    if p != 0:
                        c12 = ring_pal12[p]
                        d1 = k2ge_dist2(c12, pal_r[1])
                        d2 = k2ge_dist2(c12, pal_r[2])
                        d3 = k2ge_dist2(c12, pal_r[3])
                        idx[r * 8 + c] = 1 if (d1 <= d2 and d1 <= d3) else (2 if d2 <= d3 else 3)
                        has_px = True
            if has_px:
                cells.append({
                    "dx": tx - 8,
                    "dy": ty - 8,
                    "pal": 2,
                    "words": encode_k2ge_tile(idx),
                    "idx64": tuple(idx),
                })
    return {"pal": pal_r, "cells": cells}


def render_k2ge_preview(
    out_png: pathlib.Path,
    cam_x: int,
    cam_y: int,
    bg_color12: int,
    vram_tiles: Sequence[Tuple[int, ...]],
    scr2_pals: Sequence[Tuple[int, int, int, int]],
    scr1_pals: Sequence[Tuple[int, int, int, int]],
    spr_pals: Sequence[Tuple[int, int, int, int]],
    bg_map_entries: Sequence[Tuple[int, int, int, int]],
    fg_comp_meta_entries: Sequence[Tuple[int, int, int, int]],
    comp_map: Sequence[int],
    sonic_frame: Dict,
    sonic_sx: int,
    sonic_sy: int,
    ring_frame: Dict,
    rings_screen: Sequence[Tuple[int, int]],
) -> None:
    """
    Pixel-accurate software simulation of NGPC K2GE rendering at 160x152
    with hardware LetterBox window Y=16..135 (160x120 active, 16px black bars top/bottom).
    """
    img = Image.new("RGB", (160, 152), (0, 0, 0))
    px = img.load()

    def draw_tile_pixel(words: Tuple[int, ...], lx: int, ly: int, hf: int, vf: int) -> int:
        sy = (7 - ly) if vf else ly
        sx = (7 - lx) if hf else lx
        return (words[sy] >> (14 - sx * 2)) & 3

    bg_rgb = k2ge_to_rgb8(bg_color12)

    # Render active 160x120 LetterBox window (y_lcd = 16..135)
    for y_win in range(120):
        y_lcd = y_win + 16
        # Parallax BG (SCR2): horizontal 1/4 scroll, vertical anchored to sky/clouds/horizon
        bg_sy = (y_win + 20) & 0xFF
        for x_lcd in range(160):
            # 1. Backdrop color
            rgb = bg_rgb

            # 2. SCR2 (BG parallax sky/ocean/mountains)
            bg_sx = ((cam_x >> 2) + x_lcd) & 0xFF
            btx, bty = bg_sx >> 3, bg_sy >> 3
            btid, bpal, bhf, bvf = bg_map_entries[bty * 32 + btx]
            bc = draw_tile_pixel(vram_tiles[btid], bg_sx & 7, bg_sy & 7, bhf, bvf)
            if bc != 0:
                rgb = k2ge_to_rgb8(scr2_pals[bpal][bc])

            # 3. SCR1 (FG pre-composited front-over-back metatiles, single lookup!)
            wx = cam_x + x_lcd
            wy = cam_y + y_win
            if 0 <= wx < PX_WIDTH and 0 <= wy < PX_HEIGHT:
                tx, ty = wx >> 3, wy >> 3
                mx, rx = divmod(tx, 12)
                my, ry = divmod(ty, 12)
                cid = comp_map[my * MAP_W_META + mx]
                ftid, fpal, fhf, fvf = fg_comp_meta_entries[cid * 144 + ry * 12 + rx]
                if ftid != 0:
                    fc = draw_tile_pixel(vram_tiles[ftid], wx & 7, wy & 7, fhf, fvf)
                    if fc != 0:
                        rgb = k2ge_to_rgb8(scr1_pals[fpal][fc])

            px[x_lcd, y_lcd] = rgb

    # 4. SPR layer (Rings + Dual-layer 6-color Sonic) clipped to LetterBox Y=16..135
    def blit_sprite_cells(cells: Sequence[Dict], cx: int, cy: int) -> None:
        for cell in cells:
            pal = spr_pals[cell["pal"]]
            words = cell["words"]
            bx = cx + cell["dx"]
            by = cy + cell["dy"]
            for ly in range(8):
                y_lcd = by + ly + 16
                if y_lcd < 16 or y_lcd >= 136:
                    continue
                for lx in range(8):
                    x_lcd = bx + lx
                    if x_lcd < 0 or x_lcd >= 160:
                        continue
                    ci = (words[ly] >> (14 - lx * 2)) & 3
                    if ci != 0:
                        px[x_lcd, y_lcd] = k2ge_to_rgb8(pal[ci])

    for rx, ry in rings_screen:
        blit_sprite_cells(ring_frame["cells"], rx, ry)
    blit_sprite_cells(sonic_frame["cells"], sonic_sx, sonic_sy)

    # Save both 1x (160x152) and 3x crisp nearest-neighbor for easy visual inspection
    out_png.parent.mkdir(parents=True, exist_ok=True)
    img.save(out_png)
    img.resize((480, 456), Image.NEAREST).save(out_png.with_name(out_png.stem + "_3x.png"))


def format_c_array_u8(name: str, data: Sequence[int], per_line: int = 16) -> str:
    lines = [f"const sn_u8 {name}[{len(data)}] = {{"]
    for i in range(0, len(data), per_line):
        chunk = data[i : i + per_line]
        row = ", ".join(f"0x{b:02X}u" for b in chunk)
        comma = "," if i + per_line < len(data) else ""
        lines.append(f"    {row}{comma}")
    lines.append("};")
    return "\n".join(lines)


def format_c_array_s8(name: str, data: bytes, per_line: int = 16) -> str:
    vals = struct.unpack(f"<{len(data)}b", data)
    lines = [f"const sn_s8 {name}[{len(vals)}] = {{"]
    for i in range(0, len(vals), per_line):
        chunk = vals[i : i + per_line]
        row = ", ".join(f"{v:4d}" for v in chunk)
        comma = "," if i + per_line < len(vals) else ""
        lines.append(f"    {row}{comma}")
    lines.append("};")
    return "\n".join(lines)


def format_c_array_u16(name: str, data: Sequence[int], per_line: int = 8) -> str:
    lines = [f"const sn_u16 {name}[{len(data)}] = {{"]
    for i in range(0, len(data), per_line):
        chunk = data[i : i + per_line]
        row = ", ".join(f"0x{v:04X}u" for v in chunk)
        comma = "," if i + per_line < len(data) else ""
        lines.append(f"    {row}{comma}")
    lines.append("};")
    return "\n".join(lines)


def main() -> int:
    repo = pathlib.Path(__file__).resolve().parent.parent
    retail_root = repo / "reference/sonicn/retail_v1.0.14"
    out_gen = repo / "build/gen_assets"
    out_prev = repo / "build/ngpc_preview"
    out_gen.mkdir(parents=True, exist_ok=True)
    out_prev.mkdir(parents=True, exist_ok=True)

    # 1. Canonical SHA-256 verification against manifests/canonical_sonicn_v1.0.14.sha256
    canon = load_canonical_manifest(repo)
    _app, sha_app = verify_and_load(retail_root, "system/apps/sonicn/sonicn.app", canon)
    etc, sha_etc = verify_and_load(retail_root, "system/apps/sonicn/etcdata.bin", canon)
    chr4, sha_chr4 = verify_and_load(retail_root, "system/apps/sonicn/action_char4.bin", canon)
    print("[extract] Canonical SHA-256 verified (sonicn.app, etcdata.bin, action_char4.bin)")

    # 2. Decompress exact NGHZ Act 1 collision & map structures from etcdata.bin
    coll_hmap = sn_etc_decomp(etc, OFF_COLL_HMAP)
    coll_rot  = sn_etc_decomp(etc, OFF_COLL_ROT)
    metatiles_raw = sn_etc_decomp(etc, OFF_METATILES)
    map_front = sn_etc_decomp(etc, OFF_MAP_FRONT)
    map_back  = sn_etc_decomp(etc, OFF_MAP_BACK)
    coll_flags_raw = sn_etc_decomp(etc, OFF_COLL_FLAGS)
    bg_map_raw = sn_etc_decomp(etc, OFF_BG_MAP)

    assert len(coll_hmap) == FG_STATIC_TILES * 8, f"hmap len {len(coll_hmap)}"
    assert len(coll_rot) == FG_STATIC_TILES, f"rot len {len(coll_rot)}"
    assert len(metatiles_raw) % 288 == 0
    num_metatiles = len(metatiles_raw) // 288
    assert len(map_front) == MAP_W_META * MAP_H_META
    assert len(map_back) == MAP_W_META * MAP_H_META
    assert len(bg_map_raw) == 32 * 32 * 2

    # Pad coll_flags to even u16 count (982 tiles -> 123 u16 words = 246 bytes)
    if len(coll_flags_raw) % 2:
        coll_flags_raw += b"\x00"
    coll_flags_u16 = list(struct.unpack(f"<{len(coll_flags_raw)//2}H", coll_flags_raw))
    metatiles_u16 = list(struct.unpack(f"<{len(metatiles_raw)//2}H", metatiles_raw))
    bg_map_u16 = list(struct.unpack("<1024H", bg_map_raw))

    # Decode 256-color GBA BGR555 FG/BG palette to K2GE 12-bit 0x0BGR
    pal256_bgr555 = struct.unpack_from("<256H", etc, OFF_FG_PAL)
    pal256_k2ge = [bgr555_to_k2ge(c) for c in pal256_bgr555]
    bg_backdrop_k2ge = pal256_k2ge[0]

    # 3. Extract & quantize BG Parallax Sky/Ocean/Mountains (SCR2)
    bg_tile_4bpp = [decode_4bpp_tile(etc, OFF_BG_TILES + i * 32) for i in range(BG_TILE_COUNT)]
    bg_used_keys: Counter = Counter()
    for e in bg_map_u16:
        tid = e & 0x3FF
        gpal = (e >> 12) & 0xF
        if tid < BG_TILE_COUNT:
            bg_used_keys[(tid, gpal)] += 1

    bg_key_rgb: Dict[Tuple[int, int], List[int]] = {}
    for (tid, gpal) in bg_used_keys:
        tpx = bg_tile_4bpp[tid]
        bg_key_rgb[(tid, gpal)] = [(-1 if p == 0 else pal256_k2ge[gpal * 16 + p]) for p in tpx]

    scr2_pals = build_layer_palettes(list(bg_key_rgb.values()), K2GE_MAX_PALS)
    bg_quant: Dict[Tuple[int, int], Tuple[int, Tuple[int, ...], int]] = {}
    for key, cols in bg_key_rgb.items():
        bg_quant[key] = quantize_tile_to_best_pal(cols, scr2_pals)

    # Budget BG parallax tiles to VRAM_MAX_BG (96 tiles incl. blank tile 0) so FG keeps ~344 tiles!
    bg_vram_tiles, bg_key_mapped = reduce_tiles_to_budget(
        1, bg_quant, bg_used_keys, scr2_pals, VRAM_MAX_BG, label="SCR2 BG"
    )
    bg_pool_tiles = [tuple([0] * 8)] + bg_vram_tiles

    bg_map_k2ge_tuples: List[Tuple[int, int, int, int]] = []
    bg_map_k2ge_words: List[int] = []
    for e in bg_map_u16:
        tid = e & 0x3FF
        ehf = (e >> 10) & 1
        evf = (e >> 11) & 1
        gpal = (e >> 12) & 0xF
        if (tid, gpal) in bg_key_mapped:
            vtid, kpal, thf, tvf = bg_key_mapped[(tid, gpal)]
            hf, vf = ehf ^ thf, evf ^ tvf
        else:
            vtid, kpal, hf, vf = 0, 0, 0, 0
        bg_map_k2ge_tuples.append((vtid, kpal, hf, vf))
        word = (vtid & 0xFF) | (((vtid >> 8) & 1) << 8) | ((kpal & 0xF) << 9) | (vf << 14) | (hf << 15)
        bg_map_k2ge_words.append(word)

    bg_vram_count = len(bg_pool_tiles)  # includes blank tile 0
    print(f"[extract] SCR2 BG: {bg_vram_count} VRAM tiles (incl. blank 0), {len(scr2_pals)} palettes")

    # 4. Extract & pixel-composite FG Terrain Metatiles (map_front OVER map_back -> single SCR1 plane!)
    fg_tile_4bpp = [decode_4bpp_tile(etc, OFF_FG_TILES + i * 32) for i in range(FG_STATIC_TILES)]

    def eval_gba_tile_rgb(entry_u16: int) -> Tuple[int, ...]:
        tid = entry_u16 & 0x3FF
        if tid >= FG_STATIC_TILES:
            return tuple([-1] * 64)
        hf = bool((entry_u16 >> 10) & 1)
        vf = bool((entry_u16 >> 11) & 1)
        gpal = (entry_u16 >> 12) & 0xF
        raw = fg_tile_4bpp[tid]
        out = [-1] * 64
        for y in range(8):
            sy = 7 - y if vf else y
            for x in range(8):
                sx = 7 - x if hf else x
                p = raw[sy * 8 + sx]
                if p != 0:
                    out[y * 8 + x] = pal256_k2ge[gpal * 16 + p]
        return tuple(out)

    # Deduplicate unique (mid_front, mid_back) pairs actually appearing on the 136x14 NGHZ Act 1 map
    pair_to_cid: Dict[Tuple[int, int], int] = {}
    pair_list: List[Tuple[int, int]] = []
    pair_weights: Counter = Counter()
    comp_map: List[int] = []
    for idx in range(MAP_W_META * MAP_H_META):
        pair = (map_front[idx], map_back[idx])
        if pair not in pair_to_cid:
            pair_to_cid[pair] = len(pair_list)
            pair_list.append(pair)
        cid = pair_to_cid[pair]
        comp_map.append(cid)
        pair_weights[cid] += 1
    print(f"[extract] Unique composited (front, back) metatiles in NGHZ Act 1: {len(pair_list)}")

    # Pixel-composite each 8x8 tile (front pixel wins over back pixel when front != transparent)
    # Keyed by canonical RGB444 64-pixel tuple (so identical composited tiles deduplicate automatically!)
    comp_cell_rgb_keys: List[Tuple[int, ...]] = []
    fg_rgb_usage: Counter = Counter()
    tile_rgb_cache: Dict[int, Tuple[int, ...]] = {}

    def get_cached_rgb(entry_u16: int) -> Tuple[int, ...]:
        if entry_u16 not in tile_rgb_cache:
            tile_rgb_cache[entry_u16] = eval_gba_tile_rgb(entry_u16)
        return tile_rgb_cache[entry_u16]

    empty_rgb = tuple([-1] * 64)
    for cid, (mf_id, mb_id) in enumerate(pair_list):
        w = pair_weights[cid]
        fbase = mf_id * 144
        bbase = mb_id * 144
        for j in range(144):
            ef = metatiles_u16[fbase + j]
            eb = metatiles_u16[bbase + j]
            rf = get_cached_rgb(ef)
            rb = get_cached_rgb(eb)
            if rf == empty_rgb:
                comb = rb
            elif rb == empty_rgb:
                comb = rf
            else:
                comb = tuple(rf[k] if rf[k] >= 0 else rb[k] for k in range(64))
            comp_cell_rgb_keys.append(comb)
            if comb != empty_rgb:
                fg_rgb_usage[comb] += w

    scr1_pals = build_layer_palettes(list(fg_rgb_usage.keys()), K2GE_MAX_PALS)
    fg_quant: Dict[Tuple[int, ...], Tuple[int, Tuple[int, ...], int]] = {}
    for rgb_key in fg_rgb_usage:
        fg_quant[rgb_key] = quantize_tile_to_best_pal(rgb_key, scr1_pals)

    fg_vram_tiles, fg_key_mapped = reduce_tiles_to_budget(
        bg_vram_count, fg_quant, fg_rgb_usage, scr1_pals, VRAM_MAX_BG_FG, label="SCR1 FG"
    )
    all_static_vram_tiles = list(bg_pool_tiles) + fg_vram_tiles
    assert len(all_static_vram_tiles) <= VRAM_MAX_BG_FG, (
        f"Static VRAM tile overflow: {len(all_static_vram_tiles)} > {VRAM_MAX_BG_FG}"
    )

    fg_meta_k2ge_tuples: List[Tuple[int, int, int, int]] = []
    fg_meta_k2ge_words: List[int] = []
    for comb in comp_cell_rgb_keys:
        if comb != empty_rgb and comb in fg_key_mapped:
            vtid, kpal, hf, vf = fg_key_mapped[comb]
        else:
            vtid, kpal, hf, vf = 0, 0, 0, 0
        fg_meta_k2ge_tuples.append((vtid, kpal, hf, vf))
        word = (vtid & 0xFF) | (((vtid >> 8) & 1) << 8) | ((kpal & 0xF) << 9) | (vf << 14) | (hf << 15)
        fg_meta_k2ge_words.append(word)

    # 5. Extract Dual-Layer 6-Color Sonic & Gold Ring Sprites from action_char4.bin
    sonic_pal12 = [bgr555_to_k2ge(c) for c in struct.unpack_from("<16H", etc, OFF_SONIC_PAL)]
    ring_pal12  = [bgr555_to_k2ge(c) for c in struct.unpack_from("<16H", etc, OFF_RING_PAL)]

    sonic_frames = []
    max_sonic_cells = 0
    max_sonic_per_scanline = 0
    for name, off, sw, sh in SONIC_FRAMES_SPEC:
        fr = extract_dual_layer_sonic_frame(chr4, off, sw, sh, sonic_pal12)
        fr["name"] = name
        sonic_frames.append(fr)
        if len(fr["cells"]) > max_sonic_cells:
            max_sonic_cells = len(fr["cells"])
        # Verify K2GE hardware per-scanline sprite limit (<= 16 sprites/scanline)
        for scan_y in range(-64, 64):
            cnt = sum(1 for c in fr["cells"] if c["dy"] <= scan_y < c["dy"] + 8)
            if cnt > max_sonic_per_scanline:
                max_sonic_per_scanline = cnt

    ring_frames = []
    for name, off, rw, rh in RING_FRAMES_SPEC:
        fr = extract_ring_frame(chr4, off, ring_pal12)
        assert len(fr["cells"]) == 4, f"Ring frame {name} has {len(fr['cells'])} cells (expected 4)"
        fr["name"] = name
        ring_frames.append(fr)

    spr_pals = [
        sonic_frames[0]["pal_a"],
        sonic_frames[0]["pal_b"],
        ring_frames[0]["pal"],
        (0, 0x0222, 0x00BF, 0x0FFF),  # PAL_SPR 3: HUD text/digits
    ]

    total_vram_peak = len(all_static_vram_tiles) + max_sonic_cells + 4 + 16
    print(
        f"[extract] Total static BG+FG tiles: {len(all_static_vram_tiles)} / {VRAM_MAX_BG_FG} "
        f"| Sonic peak: {max_sonic_cells} cells, {max_sonic_per_scanline}/16 per scanline "
        f"| Peak VRAM total: {total_vram_peak} / {K2GE_MAX_TILES}"
    )
    assert total_vram_peak <= K2GE_MAX_TILES, f"Peak VRAM {total_vram_peak} exceeds 512!"
    assert max_sonic_cells <= 36, f"Sonic dual-layer sprite count {max_sonic_cells} too high for 64-sprite budget!"
    assert max_sonic_per_scanline <= 16, f"Sonic per-scanline sprites {max_sonic_per_scanline} exceeds 16!"

    # 6. Emit build/gen_assets/nghz_act1_coll.{h,c}
    (out_gen / "nghz_act1_coll.h").write_text(
        f"""#ifndef NGHZ_ACT1_COLL_H
#define NGHZ_ACT1_COLL_H

/*
 * Generated by tools/extract_nghz_assets.py from canonical SonicN Retail v1.0.14.
 *   etcdata.bin SHA-256: {sha_etc}
 *   sonicn.app  SHA-256: {sha_app}
 * Do NOT edit by hand. Do NOT commit generated data to public Git.
 */
#include "sn_terrain.h"

#define NGHZ1_MAP_W_META  {MAP_W_META}u
#define NGHZ1_MAP_H_META  {MAP_H_META}u
#define NGHZ1_PX_WIDTH    {PX_WIDTH}u
#define NGHZ1_PX_HEIGHT   {PX_HEIGHT}u
#define NGHZ1_NUM_META    {num_metatiles}u

extern const sn_s8  g_nghz1_height_map[{len(coll_hmap)}];
extern const sn_u8  g_nghz1_tile_rot[{len(coll_rot)}];
extern const sn_u16 g_nghz1_metatiles[{len(metatiles_u16)}];
extern const sn_u8  g_nghz1_map_front[{len(map_front)}];
extern const sn_u8  g_nghz1_map_back[{len(map_back)}];
extern const sn_u16 g_nghz1_coll_flags[{len(coll_flags_u16)}];
extern const SnCollisionMap g_nghz1_coll_map;

#endif /* NGHZ_ACT1_COLL_H */
""",
        encoding="utf-8",
    )

    (out_gen / "nghz_act1_coll.c").write_text(
        "\n\n".join([
            '#include "nghz_act1_coll.h"',
            format_c_array_s8("g_nghz1_height_map", coll_hmap),
            format_c_array_u8("g_nghz1_tile_rot", coll_rot),
            format_c_array_u16("g_nghz1_metatiles", metatiles_u16),
            format_c_array_u8("g_nghz1_map_front", map_front),
            format_c_array_u8("g_nghz1_map_back", map_back),
            format_c_array_u16("g_nghz1_coll_flags", coll_flags_u16),
            f"""const SnCollisionMap g_nghz1_coll_map = {{
    g_nghz1_height_map,
    g_nghz1_tile_rot,
    g_nghz1_metatiles,
    g_nghz1_map_front,
    g_nghz1_map_back,
    g_nghz1_coll_flags,
    NGHZ1_MAP_W_META,
    NGHZ1_MAP_H_META,
    NGHZ1_PX_WIDTH,
    NGHZ1_PX_HEIGHT
}};
""",
        ]),
        encoding="utf-8",
    )

    # 7. Emit build/gen_assets/nghz_act1_gfx.{h,c}
    flat_vram_words = [w for tile in all_static_vram_tiles for w in tile]
    flat_scr1_pals = [c for p in scr1_pals for c in p]
    flat_scr2_pals = [c for p in scr2_pals for c in p]
    flat_spr_pals  = [c for p in spr_pals  for c in p]

    # Flatten Sonic frames into compact cell tables + tile word blob
    sonic_cell_dx: List[int] = []
    sonic_cell_dy: List[int] = []
    sonic_cell_pal: List[int] = []
    sonic_tile_words: List[int] = []
    sonic_frame_start: List[int] = []
    sonic_frame_count: List[int] = []
    for fr in sonic_frames:
        sonic_frame_start.append(len(sonic_cell_dx))
        sonic_frame_count.append(len(fr["cells"]))
        for cell in fr["cells"]:
            sonic_cell_dx.append(cell["dx"])
            sonic_cell_dy.append(cell["dy"])
            sonic_cell_pal.append(cell["pal"])
            sonic_tile_words.extend(cell["words"])

    ring_tile_words = [w for fr in ring_frames for cell in fr["cells"] for w in cell["words"]]

    (out_gen / "nghz_act1_gfx.h").write_text(
        f"""#ifndef NGHZ_ACT1_GFX_H
#define NGHZ_ACT1_GFX_H

/*
 * Generated by tools/extract_nghz_assets.py from canonical SonicN Retail v1.0.14.
 *   etcdata.bin      SHA-256: {sha_etc}
 *   action_char4.bin SHA-256: {sha_chr4}
 *   sonicn.app       SHA-256: {sha_app}
 * Do NOT edit by hand. Do NOT commit generated data to public Git.
 */
#include "sn_types.h"

#define NGHZ1_BG_BACKDROP_COLOR 0x{bg_backdrop_k2ge:04X}u
#define NGHZ1_STATIC_TILE_COUNT {len(all_static_vram_tiles)}u
#define NGHZ1_SCR1_PAL_COUNT    {len(scr1_pals)}u
#define NGHZ1_SCR2_PAL_COUNT    {len(scr2_pals)}u
#define NGHZ1_SPR_PAL_COUNT     {len(spr_pals)}u
#define NGHZ1_SONIC_VRAM_BASE   {len(all_static_vram_tiles)}u
#define NGHZ1_SONIC_MAX_CELLS   {max_sonic_cells}u
#define NGHZ1_SONIC_FRAME_COUNT {len(sonic_frames)}u
#define NGHZ1_RING_VRAM_BASE    {len(all_static_vram_tiles) + max_sonic_cells}u
#define NGHZ1_HUD_VRAM_BASE     {len(all_static_vram_tiles) + max_sonic_cells + 4}u
#define NGHZ1_COMP_META_COUNT   {len(pair_list)}u

extern const sn_u16 g_nghz1_vram_tiles[{len(flat_vram_words)}];
extern const sn_u16 g_nghz1_scr1_pals[{len(flat_scr1_pals)}];
extern const sn_u16 g_nghz1_scr2_pals[{len(flat_scr2_pals)}];
extern const sn_u16 g_nghz1_spr_pals[{len(flat_spr_pals)}];
extern const sn_u16 g_nghz1_bg_map[{len(bg_map_k2ge_words)}];
extern const sn_u16 g_nghz1_fg_meta_k2ge[{len(fg_meta_k2ge_words)}];
extern const sn_u16 g_nghz1_comp_map[{len(comp_map)}];

extern const sn_u16 g_nghz1_sonic_frame_start[{len(sonic_frame_start)}];
extern const sn_u8  g_nghz1_sonic_frame_count[{len(sonic_frame_count)}];
extern const sn_s8  g_nghz1_sonic_cell_dx[{len(sonic_cell_dx)}];
extern const sn_s8  g_nghz1_sonic_cell_dy[{len(sonic_cell_dy)}];
extern const sn_u8  g_nghz1_sonic_cell_pal[{len(sonic_cell_pal)}];
extern const sn_u16 g_nghz1_sonic_tiles[{len(sonic_tile_words)}];
extern const sn_u16 g_nghz1_ring_tiles[{len(ring_tile_words)}];

#endif /* NGHZ_ACT1_GFX_H */
""",
        encoding="utf-8",
    )

    (out_gen / "nghz_act1_gfx.c").write_text(
        "\n\n".join([
            '#include "nghz_act1_gfx.h"',
            format_c_array_u16("g_nghz1_vram_tiles", flat_vram_words),
            format_c_array_u16("g_nghz1_scr1_pals", flat_scr1_pals, 4),
            format_c_array_u16("g_nghz1_scr2_pals", flat_scr2_pals, 4),
            format_c_array_u16("g_nghz1_spr_pals", flat_spr_pals, 4),
            format_c_array_u16("g_nghz1_bg_map", bg_map_k2ge_words),
            format_c_array_u16("g_nghz1_fg_meta_k2ge", fg_meta_k2ge_words),
            format_c_array_u16("g_nghz1_comp_map", comp_map),
            format_c_array_u16("g_nghz1_sonic_frame_start", sonic_frame_start),
            format_c_array_u8("g_nghz1_sonic_frame_count", sonic_frame_count),
            format_c_array_s8("g_nghz1_sonic_cell_dx", struct.pack(f"<{len(sonic_cell_dx)}b", *sonic_cell_dx)),
            format_c_array_s8("g_nghz1_sonic_cell_dy", struct.pack(f"<{len(sonic_cell_dy)}b", *sonic_cell_dy)),
            format_c_array_u8("g_nghz1_sonic_cell_pal", sonic_cell_pal),
            format_c_array_u16("g_nghz1_sonic_tiles", sonic_tile_words),
            format_c_array_u16("g_nghz1_ring_tiles", ring_tile_words),
        ]) + "\n",
        encoding="utf-8",
    )

    # 8. Write audit manifest JSON
    manifest = {
        "sources": {
            "sonicn.app":       sha_app,
            "etcdata.bin":      sha_etc,
            "action_char4.bin": sha_chr4,
        },
        "vram_budget": {
            "max_tiles": K2GE_MAX_TILES,
            "bg_tiles_incl_blank": bg_vram_count,
            "fg_tiles": len(fg_vram_tiles),
            "static_total": len(all_static_vram_tiles),
            "sonic_peak_cells_per_frame": max_sonic_cells,
            "ring_slot_tiles": 4,
            "hud_slot_tiles": 16,
            "peak_total": total_vram_peak,
        },
        "palettes": {
            "scr1_count": len(scr1_pals),
            "scr2_count": len(scr2_pals),
            "spr_count": len(spr_pals),
            "backdrop_k2ge": f"0x{bg_backdrop_k2ge:04X}",
        },
        "sonic_frames": [
            {"name": fr["name"], "cells": len(fr["cells"]), "bbox": fr["bbox"]}
            for fr in sonic_frames
        ],
    }
    (out_gen / "nghz_act1_manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")

    # 9. Render offline K2GE 160x152 (160x120 LetterBox Y=16) visual previews!
    # Find NGHZ Act 1 ground surface Y directly from coll_hmap on map_back (Layer 1, where Sonic spawns)!
    def find_surface_y(wx: int, start_y: int = 280) -> int:
        for wy in range(start_y, PX_HEIGHT - 8):
            tx, ty = wx >> 3, wy >> 3
            mx, rx = divmod(tx, 12)
            my, ry = divmod(ty, 12)
            for layer_map in (map_back, map_front):
                mid = layer_map[my * MAP_W_META + mx]
                e = metatiles_u16[mid * 144 + ry * 12 + rx]
                tid = e & 0x3FF
                if tid != 0 and tid < FG_STATIC_TILES:
                    col = (7 - (wx & 7)) if (e & 0x400) else (wx & 7)
                    h = struct.unpack_from("<b", coll_hmap, tid * 8 + col)[0] >> 4
                    if h == -8:
                        h = 8
                    if h != 0:
                        return wy
        return 440

    y_spawn = find_surface_y(112, 280)
    cam_x0 = 40
    cam_y0 = max(0, y_spawn - 76)
    render_k2ge_preview(
        out_prev / "nghz_act1_spawn_160x152.png",
        cam_x0, cam_y0, bg_backdrop_k2ge, all_static_vram_tiles,
        scr2_pals, scr1_pals, spr_pals, bg_map_k2ge_tuples, fg_meta_k2ge_tuples,
        comp_map, sonic_frames[0], 112 - cam_x0, (y_spawn - 16) - cam_y0,
        ring_frames[0], [(140 - cam_x0, y_spawn - 12 - cam_y0), (160 - cam_x0, y_spawn - 12 - cam_y0)],
    )

    y_hill = find_surface_y(680, 280)
    cam_x1 = 600
    cam_y1 = max(0, y_hill - 76)
    render_k2ge_preview(
        out_prev / "nghz_act1_run_160x152.png",
        cam_x1, cam_y1, bg_backdrop_k2ge, all_static_vram_tiles,
        scr2_pals, scr1_pals, spr_pals, bg_map_k2ge_tuples, fg_meta_k2ge_tuples,
        comp_map, sonic_frames[5], 680 - cam_x1, (y_hill - 16) - cam_y1,
        ring_frames[1], [(712 - cam_x1, y_hill - 14 - cam_y1), (732 - cam_x1, y_hill - 22 - cam_y1)],
    )

    print(f"[extract] Wrote C assets to {out_gen} and K2GE previews to {out_prev}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
