#!/usr/bin/env python3
"""
extract_nghz_assets.py - Exact script-extracted Neo Green Hill Zone Act 1
collision and K2GE 2bpp graphics pipeline for Sonic Devanced (NGPC).

Visual Architecture (Option A - Native 160x152 NGPC):
  - Backdrop (HW_PAL_BG): Solid vibrant tropical sky blue (0x0FC0), 0 BG tiles used.
  - SCR1 (FG Terrain):    Lossless 2bpp flip-deduplicated tile ROM bank streamed on
                          scroll into a 447-slot K2GE VRAM cache (0 lossy tile merges;
                          full 160x152 screen uses well under half the cache).
                          Uses 16 curated material-coherent K2GE palettes derived from
                          canonical etcdata.bin @ 0x064340.
  - SPR (Characters):     Dual-layer 6-color Sonic (13 frames: idle, walk, run, spin)
                          with disconnected <=3px motion-blur dust pruned from run frames,
                          plus 4-frame Gold Ring sprites.

Inputs (verified against manifests/canonical_sonicn_v1.0.14.sha256):
  - reference/sonicn/retail_v1.0.14/system/apps/sonicn/sonicn.app
  - reference/sonicn/retail_v1.0.14/system/apps/sonicn/etcdata.bin
  - reference/sonicn/retail_v1.0.14/system/apps/sonicn/action_char4.bin

Outputs (generated locally under build/, never committed to public Git):
  - build/gen_assets/nghz_act1_coll.h / .c   (SnCollisionMap)
  - build/gen_assets/nghz_act1_gfx.h  / .c   (K2GE 2bpp ROM tile bank, palettes, maps, sprites)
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
from k2ge_slot_color import color_fg_slots, pack_fg_meta_word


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


# Verified retail etcdata.bin offsets for Neo Green Hill Zone Act 1 (from sonicn.app 0x1014BF48)
OFF_FG_PAL       = 0x064340  # 512 bytes (256 BGR555 colors)
OFF_FG_TILES     = 0x064540  # 31,424 static bytes (982 4bpp tiles) + 4*0x1C0 anim
FG_STATIC_TILES  = 982
OFF_COLL_HMAP    = 0x06C700  # SonicN LZ/RLE -> 7,856 bytes
OFF_COLL_ROT     = 0x06CD30  # SonicN LZ/RLE -> 982 bytes
OFF_METATILES    = 0x06CE70  # SonicN LZ/RLE -> 50,976 bytes (177 metatiles x 12x12 u16)
OFF_MAP_FRONT    = 0x070210  # SonicN LZ/RLE -> 1,904 bytes (136x14)
OFF_MAP_BACK     = 0x070330  # SonicN LZ/RLE -> 1,904 bytes (136x14)
OFF_COLL_FLAGS   = 0x070590  # SonicN LZ/RLE -> 246 bytes
OFF_ENEMIES_ACT1 = 0x13C440  # SonicN LZ/RLE -> 1,451 bytes (51x6 regions, 27 enemies)
OFF_ITEMS_ACT1   = 0x13C590  # SonicN LZ/RLE -> 1,288 bytes (51x6 regions, 13 itemboxes)
OFF_IAS_ACT1     = 0x13C630  # SonicN LZ/RLE -> 2,103 bytes (51x6 regions, 115 interactables)
OFF_RINGS_ENTITY = 0x13CA60  # SonicN LZ/RLE -> 1,886 bytes (51x6 regions, 291 rings)

# Verified retail etcdata.bin offsets for Neo Green Hill Zone Act 2 (from sonicn.app 0x1014C04C)
OFF_ACT2_FG_PAL    = 0x0705C0  # 512 bytes (256 BGR555 colors)
OFF_ACT2_FG_TILES  = 0x0707C0  # 31,424 static bytes (982 4bpp tiles)
OFF_ACT2_COLL_HMAP = 0x078980  # SonicN LZ/RLE -> 7,856 bytes
OFF_ACT2_COLL_ROT  = 0x079030  # SonicN LZ/RLE -> 982 bytes
OFF_ACT2_METATILES = 0x079200  # SonicN LZ/RLE -> 48,384 bytes (168 metatiles x 12x12 u16)
OFF_ACT2_MAP_FRONT = 0x07C9D0  # SonicN LZ/RLE -> 1,800 bytes (120x15)
OFF_ACT2_MAP_BACK  = 0x07CAD0  # SonicN LZ/RLE -> 1,800 bytes (120x15)
OFF_ACT2_COLL_FLG  = 0x07CD50  # SonicN LZ/RLE -> 246 bytes
OFF_ENEMIES_ACT2   = 0x13CE30  # SonicN LZ/RLE -> 45x6 regions, 25 enemies (incl. Boss 1)
OFF_ITEMS_ACT2     = 0x13CF70  # SonicN LZ/RLE -> 45x6 regions, 15 itemboxes
OFF_IAS_ACT2       = 0x13D010  # SonicN LZ/RLE -> 45x6 regions, 172 interactables
OFF_RINGS_ACT2     = 0x13D5A0  # SonicN LZ/RLE -> 45x6 regions, 305 rings

ACT2_MAP_W_META = 120
ACT2_MAP_H_META = 15
ACT2_PX_WIDTH   = ACT2_MAP_W_META * 96  # 11,520
ACT2_PX_HEIGHT  = ACT2_MAP_H_META * 96  # 1,440

OFF_SONIC_PAL    = 0x013D20  # 32 bytes (16 BGR555 colors)
OFF_RING_PAL     = 0x013C80  # 32 bytes (16 BGR555 colors)

# Verified canonical retail sonicn.app (v1.0.14) gRefSpriteTables @ VA 0x10123FF0
VA_SPR_ANIMS     = 0x100ED808
VA_SPR_DIMS      = 0x10116CC4
VA_SPR_OAM       = 0x10124008
VA_SPR_PALS      = 0x10133B28

# Verified retail action_char4.bin offsets for Sonic & Ring frames
SONIC_FRAMES_SPEC = [
    ("idle_0", 0x000000, 32, 40),
    ("walk_0", 0x006180, 64, 64),
    ("walk_1", 0x006980, 64, 64),
    ("walk_2", 0x007180, 64, 64),
    ("walk_3", 0x007980, 64, 64),
    ("walk_4", 0x008180, 64, 64),
    ("walk_5", 0x008980, 64, 64),
    ("walk_6", 0x009180, 64, 64),
    ("walk_7", 0x009980, 64, 64),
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

# K2GE hardware limits (Option A: solid sky backdrop = 0 BG tiles)
K2GE_MAX_TILES     = 512
K2GE_MAX_PALS      = 16
VRAM_FG_CACHE_BASE = 1    # Tile 0 = blank transparent; 1..319 = 319 dynamic FG cache slots
VRAM_FG_CACHE_SIZE = 255  # Tiles 1..255 offline-colored FG cache (frees 256..319 for SCR2 parallax!)
VRAM_SONIC_BASE    = 320  # 32 dynamic Sonic slots (320..351)
VRAM_OBJ_BASE      = 352  # 112 dynamic object/badnik/boss/VFX slots (352..463)
VRAM_OBJ_SIZE      = 112
VRAM_RING_BASE     = 464  # 16 resident Ring slots (464..479: all 4 animation frames)
VRAM_HUD_BASE      = 480  # 32 resident HUD + Pause font slots (480..511)

BG_SKY_BACKDROP_K2GE = 0x0FC0  # Clean tropical blue sky (0, 204, 255) from etcdata.bin[0x064340]

# 16 curated material-coherent K2GE 0x0BGR palettes derived from canonical etcdata.bin @ 0x064340.
# Separating palm trunks, lush leaves, pink beach umbrellas, and uniform beach sand prevents
# palette bleeding and 8x8 color seams across terrain transitions.
SCR1_MATERIAL_PALS: List[Tuple[int, int, int, int]] = [
    (0, 0x09CC, 0x0BEE, 0x0FFF),  #  0: Bright beach sand (ref: sonicn.app subpal 2)
    (0, 0x07AB, 0x0BEE, 0x0FFF),  #  1: Shaded beach sand / soft contour edge (seamless with pal 0)
    (0, 0x0324, 0x06AD, 0x0ADF),  #  2: Palm tree trunk & warm wood (subpal 4)
    (0, 0x0151, 0x0194, 0x03FB),  #  3: Lush palm fronds & green bushes (subpal 4)
    (0, 0x051C, 0x064E, 0x0DEF),  #  4: Pink beach umbrella canopy (subpal 3)
    (0, 0x0019, 0x057F, 0x0FFF),  #  5: Red/white checkered track & accents (subpal 3)
    (0, 0x015A, 0x037C, 0x06AE),  #  6: Brown cliff / rock wall / totem (subpal 0)
    (0, 0x0041, 0x0463, 0x06E9),  #  7: Deep grass / vines / turf (subpal 1)
    (0, 0x015A, 0x04AD, 0x0FFF),  #  8: Metallic / white bridge / loop trim (subpal 5)
    (0, 0x0270, 0x03F9, 0x01DF),  #  9: Yellow/green flowers & signs (subpal 6)
    (0, 0x0039, 0x028D, 0x05BF),  # 10: Warm orange/amber wood & ramps (subpal 7/8)
    (0, 0x0024, 0x038D, 0x09FF),  # 11: Bright golden/yellow rock & highlights (subpal 9)
    (0, 0x0900, 0x0F66, 0x0FFF),  # 12: Blue/cyan water & waterfall accents (subpal 10)
    (0, 0x0000, 0x0699, 0x0DEE),  # 13: Neutral stone / outlines
    (0, 0x0324, 0x0BEE, 0x0FFF),  # 14: Dark brown accent on uniform bright sand
    (0, 0x0172, 0x0BEE, 0x0FFF),  # 15: Green bush base on uniform bright sand
]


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
    """SonicN retail LZ/RLE decompressor (sonicn.app VA 0x1000A190..0x1000A350)."""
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
    r4 = (c15 & 0x1F) >> 1
    g4 = ((c15 >> 5) & 0x1F) >> 1
    b4 = ((c15 >> 10) & 0x1F) >> 1
    return (b4 << 8) | (g4 << 4) | r4


def k2ge_to_rgb8(c12: int) -> Tuple[int, int, int]:
    return ((c12 & 0xF) * 17, ((c12 >> 4) & 0xF) * 17, ((c12 >> 8) & 0xF) * 17)


def k2ge_dist2(a: int, b: int) -> int:
    dr = (a & 0xF) - (b & 0xF)
    dg = ((a >> 4) & 0xF) - ((b >> 4) & 0xF)
    db = ((a >> 8) & 0xF) - ((b >> 8) & 0xF)
    return 2 * dr * dr + 4 * dg * dg + db * db


def decode_4bpp_tile(buf: bytes, off: int) -> List[int]:
    px = [0] * 64
    for i in range(32):
        b = buf[off + i]
        px[i * 2] = b & 0x0F
        px[i * 2 + 1] = (b >> 4) & 0x0F
    return px


def encode_k2ge_tile(idx64: Sequence[int]) -> Tuple[int, ...]:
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


def quantize_tile_to_best_pal(
    cols64: Sequence[int],
    pals: Sequence[Tuple[int, int, int, int]],
) -> Tuple[int, Tuple[int, ...]]:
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
    return best_pal, tuple(best_idx)


class TilePool:
    """Lossless ROM 2bpp tile pool with exact H/V-flip deduplication (zero tile merging)."""

    def __init__(self) -> None:
        self.tiles: List[Tuple[int, ...]] = [tuple([0] * 8)]  # tile 0 = blank transparent
        self.lookup: Dict[Tuple[int, ...], Tuple[int, int, int]] = {
            tuple([0] * 8): (0, 0, 0)
        }

    def add_or_find(self, idx64: Sequence[int]) -> Tuple[int, int, int]:
        words = encode_k2ge_tile(idx64)
        if words in self.lookup:
            return self.lookup[words]
        tid = len(self.tiles)
        self.tiles.append(words)
        for vf in (0, 1):
            for hf in (0, 1):
                fw = encode_k2ge_tile(flip_tile_indices(idx64, bool(hf), bool(vf)))
                if fw not in self.lookup:
                    self.lookup[fw] = (tid, hf, vf)
        return (tid, 0, 0)


def decode_sprite_frame_4bpp(buf: bytes, off: int, w: int, h: int) -> List[List[int]]:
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


def prune_detached_specks(grid: List[List[int]], max_speck_px: int = 3) -> int:
    """
    Remove disconnected <= max_speck_px motion-blur dust pixels (e.g., detached
    1-3px specks trailing behind Sonic's quills in retail run_0..3) while leaving
    Sonic's entire connected body 100% untouched.
    """
    h = len(grid)
    w = len(grid[0])
    vis = [[False] * w for _ in range(h)]
    removed = 0
    for y in range(h):
        for x in range(w):
            if grid[y][x] != 0 and not vis[y][x]:
                stack = [(x, y)]
                vis[y][x] = True
                pts = []
                while stack:
                    cx, cy = stack.pop()
                    pts.append((cx, cy))
                    for dy in (-1, 0, 1):
                        for dx in (-1, 0, 1):
                            nx, ny = cx + dx, cy + dy
                            if 0 <= nx < w and 0 <= ny < h and grid[ny][nx] != 0 and not vis[ny][nx]:
                                vis[ny][nx] = True
                                stack.append((nx, ny))
                if len(pts) <= max_speck_px:
                    for px_x, px_y in pts:
                        grid[px_y][px_x] = 0
                    removed += len(pts)
    return removed


def extract_dual_layer_sonic_grid(
    grid: List[List[int]],
    sonic_pal12: Sequence[int],
    anchor_mode: str = "floor",
) -> Dict:
    """
    Split a decoded 4bpp Sonic pixel grid into K2GE Dual-Layer 6-Color sprites:
      - Layer A (PAL_SPR 0): Navy/Outline (idx 1), Sonic Blue (idx 2), White gloves/eyes (idx 3)
      - Layer B (PAL_SPR 1): Dark brown/shadow (idx 1), Peach skin (idx 2), Red shoe (idx 3)
    Prunes disconnected <= 3px speed-blur dust specks and anchors feet at y = +15 px
    (or x = +15 px for 90-degree CCW wall-run frames).
    """
    pal_a = (0, sonic_pal12[4], sonic_pal12[3], sonic_pal12[13])
    pal_b = (0, sonic_pal12[8], sonic_pal12[9], sonic_pal12[11])

    layer_a_map = {
        1: 3, 2: 1, 3: 2, 4: 1, 5: 2, 12: 1, 13: 3, 14: 1, 15: 2,
    }
    layer_b_map = {
        6: 2, 7: 2, 8: 1, 9: 2, 10: 1, 11: 3,
    }

    h = len(grid)
    w = len(grid[0])
    specks_pruned = prune_detached_specks(grid, max_speck_px=3)

    min_x, max_x, min_y, max_y = w, -1, h, -1
    for y in range(h):
        for x in range(w):
            if grid[y][x] != 0:
                if x < min_x: min_x = x
                if x > max_x: max_x = x
                if y < min_y: min_y = y
                if y > max_y: max_y = y

    cx0 = min_x
    cy0 = min_y
    cx1 = max_x + 1
    cy1 = max_y + 1
    if anchor_mode == "wall_right":
        anchor_x = (max_x + 1) - 15
        anchor_y = (min_y + max_y + 1) // 2
    else:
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
                gy = ty + r
                if gy >= h:
                    continue
                for c in range(8):
                    gx = tx + c
                    if gx >= w:
                        continue
                    p = grid[gy][gx]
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
                })
            if has_b:
                cells.append({
                    "dx": tx - anchor_x,
                    "dy": ty - anchor_y,
                    "pal": 1,
                    "words": encode_k2ge_tile(idx_b),
                })
    return {
        "pal_a": pal_a,
        "pal_b": pal_b,
        "cells": cells,
        "specks_pruned": specks_pruned,
        "bbox": (cx0 - anchor_x, cy0 - anchor_y, cx1 - cx0, cy1 - cy0),
    }


def extract_dual_layer_sonic_frame(
    chr4: bytes,
    off: int,
    w: int,
    h: int,
    sonic_pal12: Sequence[int],
) -> Dict:
    grid = decode_sprite_frame_4bpp(chr4, off, w, h)
    return extract_dual_layer_sonic_grid(grid, sonic_pal12)


OAM_DIMS_TABLE = {
    (0, 0): (8, 8),   (0, 1): (16, 16), (0, 2): (32, 32), (0, 3): (64, 64),
    (1, 0): (16, 8),  (1, 1): (32, 8),  (1, 2): (32, 16), (1, 3): (64, 32),
    (2, 0): (8, 16),  (2, 1): (8, 32),  (2, 2): (16, 32), (2, 3): (32, 64),
}


def decode_sonicn_oam_sprite(
    app: bytes,
    code_off: int,
    chr4: bytes,
    aid: int,
    variant: int = 0,
    frame_idx: int = 0,
) -> Tuple[List[List[int]], List[int]]:
    """
    Assemble a retail SonicN GBA OAM sprite frame directly from canonical sonicn.app
    (gRefSpriteTables) and action_char4.bin. Returns (4bpp pixel grid, 16-entry K2GE palette).
    """
    def rd_va(va: int, fmt: str):
        return struct.unpack_from(fmt, app, code_off + (va - 0x10000000))

    vtab_va = rd_va(VA_SPR_ANIMS + aid * 4, "<I")[0]
    scr_va = rd_va(vtab_va + variant * 4, "<I")[0]
    cmds = rd_va(scr_va, "<48I")
    tile_idx = 0
    pal_id = 0
    frames = []
    i = 0
    while i < 44:
        c = cmds[i]
        if c == 0xFFFFFFFF:
            tile_idx = cmds[i + 1]
            i += 3
        elif c == 0xFFFFFFFE:
            pal_id = cmds[i + 1]
            i += 3
        elif c == 0xFFFFFFFA:
            i += 3
        elif c >= 0xFFFFFFF0:
            break
        else:
            frames.append((tile_idx, pal_id, cmds[i + 1]))
            i += 2
    t_idx, p_id, oam_fi = frames[min(frame_idx, len(frames) - 1)]

    dim_tab_va = rd_va(VA_SPR_DIMS + aid * 4, "<I")[0]
    # Canonical SpriteOffset entry is 12 bytes: (u8 flip, u8 oam_idx, u16 num_sub, u16 w, u16 h, s16 ox, s16 oy)
    oam_idx_f, num_sub, w, h = rd_va(dim_tab_va + oam_fi * 12, "<4H")
    oam_idx = (oam_idx_f >> 8) & 0xFF
    oam_tab_va = rd_va(VA_SPR_OAM + aid * 4, "<I")[0]

    grid = [[0] * w for _ in range(h)]
    for s in range(num_sub):
        a0, a1, a2 = rd_va(oam_tab_va + (oam_idx + s) * 6, "<3H")
        sw, sh = OAM_DIMS_TABLE[((a0 >> 14) & 3, (a1 >> 14) & 3)]
        oy = a0 & 0xFF
        ox = a1 & 0x1FF
        hflip = (a1 >> 12) & 1
        vflip = (a1 >> 13) & 1
        rel_tile = a2 & 0x3FF
        tx_n, ty_n = sw // 8, sh // 8
        for ty in range(ty_n):
            for tx in range(tx_n):
                ti = t_idx + rel_tile + ty * tx_n + tx
                toff = ti * 32
                for r in range(8):
                    for c2 in range(4):
                        b = chr4[toff + r * 4 + c2]
                        for nib, ci in enumerate((b & 0xF, b >> 4)):
                            if ci == 0:
                                continue
                            lx = tx * 8 + c2 * 2 + nib
                            ly = ty * 8 + r
                            if hflip:
                                lx = sw - 1 - lx
                            if vflip:
                                ly = sh - 1 - ly
                            gx, gy = ox + lx, oy + ly
                            if 0 <= gx < w and 0 <= gy < h:
                                grid[gy][gx] = ci

    pal_raw = rd_va(VA_SPR_PALS + p_id * 32, "<16H")
    pal16_k2ge = [bgr555_to_k2ge(c) for c in pal_raw]
    return grid, pal16_k2ge


def extract_single_layer_obj_frame(
    grid: List[List[int]],
    src_pal12: Sequence[int],
    dst_pal4: Tuple[int, int, int, int],
    pal_slot: int,
    anchor_mode: str = "center",
) -> Dict:
    """
    Quantize a retail 4bpp object/badnik sprite onto a dedicated 3-color + transparent
    K2GE sprite palette (PAL_SPR 2..9) and pack only non-empty 8x8 cells.
    """
    h = len(grid)
    w = len(grid[0])
    prune_detached_specks(grid, max_speck_px=2)

    dst_rgb = [k2ge_to_rgb8(c) for c in dst_pal4]
    col_map = {0: 0}
    for ci in range(1, 16):
        sr, sg, sb = k2ge_to_rgb8(src_pal12[ci])
        best_i = 1
        best_d = 10**9
        for di in (1, 2, 3):
            dr = sr - dst_rgb[di][0]
            dg = sg - dst_rgb[di][1]
            db = sb - dst_rgb[di][2]
            d = dr * dr + dg * dg + db * db
            if d < best_d:
                best_d = d
                best_i = di
        col_map[ci] = best_i

    min_x, max_x, min_y, max_y = w, -1, h, -1
    for y in range(h):
        for x in range(w):
            if grid[y][x] != 0:
                if x < min_x: min_x = x
                if x > max_x: max_x = x
                if y < min_y: min_y = y
                if y > max_y: max_y = y

    if max_x < min_x:
        return {"cells": [], "pal": pal_slot}

    # Tight-bbox 8x8 tile packing (0 lost pixels, eliminates wasted 1-2px edge tiles)
    cx0 = min_x
    cy0 = min_y
    cx1 = max_x + 1
    cy1 = max_y + 1
    ax = (min_x + max_x + 1) // 2
    ay = (max_y + 1) if anchor_mode == "bottom" else ((min_y + max_y + 1) // 2)

    cells = []
    for ty in range(cy0, cy1, 8):
        for tx in range(cx0, cx1, 8):
            idx = [0] * 64
            non_zero = False
            for r in range(8):
                gy = ty + r
                if gy >= h:
                    continue
                for c in range(8):
                    gx = tx + c
                    if gx >= w:
                        continue
                    v = col_map[grid[gy][gx]]
                    idx[r * 8 + c] = v
                    if v != 0:
                        non_zero = True
            if non_zero:
                cells.append({
                    "dx": tx - ax,
                    "dy": ty - ay,
                    "pal": pal_slot,
                    "words": encode_k2ge_tile(idx),
                })
    return {"cells": cells, "pal": pal_slot}


def composite_itembox_rgb(
    shell_grid: List[List[int]],
    shell_pal12: Sequence[int],
    icon_grid: List[List[int]],
    icon_pal12: Sequence[int],
    dst_pal4: Tuple[int, int, int, int],
    pal_slot: int,
    dst_w: int = 24,
    dst_h: int = 24,
) -> Dict:
    """
    Composite a retail SonicN 706 power-up icon centered inside the retail 705
    hexagonal ItemBox shell and quantize onto dst_pal4 with tight-bbox packing.
    """
    sh = downsample_grid_nearest(shell_grid, dst_w, dst_h)
    ic_w = min(14, dst_w - 8)
    ic_h = min(14, dst_h - 8)
    ic = downsample_grid_nearest(icon_grid, ic_w, ic_h)
    ox = (dst_w - ic_w) // 2
    oy = (dst_h - ic_h) // 2

    dst_rgb = [k2ge_to_rgb8(c) for c in dst_pal4]
    def best_idx(c12: int) -> int:
        sr, sg, sb = k2ge_to_rgb8(c12)
        bi, bd = 1, 10**9
        for di in (1, 2, 3):
            dr = sr - dst_rgb[di][0]
            dg = sg - dst_rgb[di][1]
            db = sb - dst_rgb[di][2]
            d = dr * dr + dg * dg + db * db
            if d < bd:
                bd = d
                bi = di
        return bi

    qgrid = [[0] * dst_w for _ in range(dst_h)]
    for y in range(dst_h):
        for x in range(dst_w):
            v = sh[y][x]
            if v != 0:
                qgrid[y][x] = best_idx(shell_pal12[v])
    for y in range(ic_h):
        for x in range(ic_w):
            v = ic[y][x]
            if v != 0:
                qgrid[oy + y][ox + x] = best_idx(icon_pal12[v])

    cells = []
    ax = dst_w // 2
    ay = dst_h
    for ty in range(0, dst_h, 8):
        for tx in range(0, dst_w, 8):
            idx = [0] * 64
            non_zero = False
            for r in range(8):
                for c in range(8):
                    v = qgrid[ty + r][tx + c]
                    idx[r * 8 + c] = v
                    if v != 0:
                        non_zero = True
            if non_zero:
                cells.append({
                    "dx": tx - ax,
                    "dy": ty - ay,
                    "pal": pal_slot,
                    "words": encode_k2ge_tile(idx),
                })
    return {"cells": cells, "pal": pal_slot}


def downsample_grid_nearest(grid: List[List[int]], dst_w: int, dst_h: int) -> List[List[int]]:
    """Crop tight non-zero bbox of a 4bpp sprite grid and nearest-resample to dst_w x dst_h."""
    h = len(grid)
    w = len(grid[0])
    min_x, max_x, min_y, max_y = w, -1, h, -1
    for y in range(h):
        for x in range(w):
            if grid[y][x] != 0:
                if x < min_x: min_x = x
                if x > max_x: max_x = x
                if y < min_y: min_y = y
                if y > max_y: max_y = y
    if max_x < min_x:
        return [[0] * dst_w for _ in range(dst_h)]
    src_w = max_x - min_x + 1
    src_h = max_y - min_y + 1
    out = [[0] * dst_w for _ in range(dst_h)]
    for dy in range(dst_h):
        sy = min_y + (dy * src_h) // dst_h
        for dx in range(dst_w):
            sx = min_x + (dx * src_w) // dst_w
            out[dy][dx] = grid[sy][sx]
    return out


def parse_etc_ring_grid(rings_raw: bytes) -> List[Tuple[int, int]]:
    """Decode SonicN / SA1 region-indexed ring table into sorted (wx, wy) list."""
    _rw0, ring_rw, ring_rh = struct.unpack_from("<III", rings_raw, 0)
    coords: List[Tuple[int, int]] = []
    for rry in range(ring_rh):
        for rrx in range(ring_rw):
            rel = struct.unpack_from("<I", rings_raw, 12 + (rry * ring_rw + rrx) * 4)[0]
            if rel == 0:
                continue
            pos = rel + 4
            while pos + 1 < len(rings_raw):
                rtx = rings_raw[pos]
                if rtx == 0xFF:
                    break
                rty = rings_raw[pos + 1]
                coords.append((rrx * 256 + rtx * 8, rry * 256 + rty * 8))
                pos += 2
    coords.sort()
    return coords


def parse_etc_entity_grid(dec: bytes, stride: int) -> List[Tuple[int, int, bytes]]:
    """Decode SonicN / SA1 region-indexed entity table (interactables, enemies, itemboxes)."""
    _sz, gw, gh = struct.unpack_from("<III", dec, 0)
    ptrs = struct.unpack_from(f"<{gw * gh}I", dec, 12)
    out: List[Tuple[int, int, bytes]] = []
    for idx, rel in enumerate(ptrs):
        if rel == 0:
            continue
        rx, ry = idx % gw, idx // gw
        p = rel + 4
        while p < len(dec) and dec[p] != 0xFF:
            raw = dec[p : p + stride]
            wx = rx * 256 + raw[0] * 8
            wy = ry * 256 + raw[1] * 8
            out.append((wx, wy, raw[2:]))
            p += stride
    out.sort(key=lambda t: (t[0], t[1]))
    return out


def extract_ring_frame(chr4: bytes, off: int, ring_pal12: Sequence[int]) -> Dict:
    """Extract 16x16 Gold Ring frame mapped to PAL_SPR 2 (bronze outline, classic gold, bright shine)."""
    grid = decode_sprite_frame_4bpp(chr4, off, 16, 16)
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
                })
    return {"pal": pal_r, "cells": cells}


def render_k2ge_preview(
    out_png: pathlib.Path,
    cam_x: int,
    cam_y: int,
    bg_color12: int,
    rom_fg_tiles: Sequence[Tuple[int, ...]],
    scr1_pals: Sequence[Tuple[int, int, int, int]],
    spr_pals: Sequence[Tuple[int, int, int, int]],
    fg_meta_entries: Sequence[Tuple[int, int, int, int]],
    comp_map: Sequence[int],
    sonic_frame: Dict,
    sonic_sx: int,
    sonic_sy: int,
    ring_frame: Dict,
    rings_screen: Sequence[Tuple[int, int]],
) -> int:
    """
    Pixel-accurate K2GE Option A preview at native 160x152 full-screen.
    Returns the exact number of unique dynamic FG VRAM tiles used on screen.
    """
    img = Image.new("RGB", (160, 152), (0, 0, 0))
    px = img.load()
    bg_rgb = k2ge_to_rgb8(bg_color12)
    active_fg_tids = set()

    for y_lcd in range(152):
        for x_lcd in range(160):
            rgb = bg_rgb
            wx = cam_x + x_lcd
            wy = cam_y + y_lcd
            if 0 <= wx < PX_WIDTH and 0 <= wy < PX_HEIGHT:
                tx, ty = wx >> 3, wy >> 3
                mx, rx = divmod(tx, 12)
                my, ry = divmod(ty, 12)
                cid = comp_map[my * MAP_W_META + mx]
                rtid, fpal, fhf, fvf = fg_meta_entries[cid * 144 + ry * 12 + rx]
                if rtid != 0:
                    active_fg_tids.add(rtid)
                    words = rom_fg_tiles[rtid]
                    sy = (7 - (wy & 7)) if fvf else (wy & 7)
                    sx = (7 - (wx & 7)) if fhf else (wx & 7)
                    fc = (words[sy] >> (14 - sx * 2)) & 3
                    if fc != 0:
                        rgb = k2ge_to_rgb8(scr1_pals[fpal][fc])
            px[x_lcd, y_lcd] = rgb

    def blit_sprite_cells(cells: Sequence[Dict], cx: int, cy: int) -> None:
        for cell in cells:
            pal = spr_pals[cell["pal"]]
            words = cell["words"]
            bx = cx + cell["dx"]
            by = cy + cell["dy"]
            for ly in range(8):
                y_lcd = by + ly
                if y_lcd < 0 or y_lcd >= 152:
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

    out_png.parent.mkdir(parents=True, exist_ok=True)
    img.save(out_png)
    img.resize((480, 456), Image.NEAREST).save(out_png.with_name(out_png.stem + "_3x.png"))
    return len(active_fg_tids)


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
    app, sha_app = verify_and_load(retail_root, "system/apps/sonicn/sonicn.app", canon)
    etc, sha_etc = verify_and_load(retail_root, "system/apps/sonicn/etcdata.bin", canon)
    chr4, sha_chr4 = verify_and_load(retail_root, "system/apps/sonicn/action_char4.bin", canon)
    app_code_off = struct.unpack_from("<I", app, 25 * 4)[0]
    print("[extract] Canonical SHA-256 verified (sonicn.app, etcdata.bin, action_char4.bin)")

    # 2. Decompress exact NGHZ Act 1 collision & map structures from etcdata.bin
    coll_hmap = sn_etc_decomp(etc, OFF_COLL_HMAP)
    coll_rot  = sn_etc_decomp(etc, OFF_COLL_ROT)
    metatiles_raw = sn_etc_decomp(etc, OFF_METATILES)
    map_front = sn_etc_decomp(etc, OFF_MAP_FRONT)
    map_back  = sn_etc_decomp(etc, OFF_MAP_BACK)
    coll_flags_raw = sn_etc_decomp(etc, OFF_COLL_FLAGS)
    rings_raw = sn_etc_decomp(etc, OFF_RINGS_ENTITY)
    ias_raw   = sn_etc_decomp(etc, OFF_IAS_ACT1)
    items_raw = sn_etc_decomp(etc, OFF_ITEMS_ACT1)
    enems_raw = sn_etc_decomp(etc, OFF_ENEMIES_ACT1)

    act1_ias   = parse_etc_entity_grid(ias_raw, 7)
    act1_items = parse_etc_entity_grid(items_raw, 3)
    act1_enems = parse_etc_entity_grid(enems_raw, 7)
    assert len(act1_ias) == 115, f"Expected 115 NGHZ Act 1 interactables, got {len(act1_ias)}"
    assert len(act1_items) == 13, f"Expected 13 NGHZ Act 1 itemboxes, got {len(act1_items)}"
    assert len(act1_enems) == 27, f"Expected 27 NGHZ Act 1 enemies, got {len(act1_enems)}"

    # Parse all 291 exact NGHZ Act 1 ring positions sorted by world X
    _rw0, ring_rw, ring_rh = struct.unpack_from("<III", rings_raw, 0)
    ring_coords: List[Tuple[int, int]] = []
    for rry in range(ring_rh):
        for rrx in range(ring_rw):
            rel = struct.unpack_from("<I", rings_raw, 12 + (rry * ring_rw + rrx) * 4)[0]
            if rel == 0:
                continue
            pos = rel + 4
            while pos + 1 < len(rings_raw):
                rtx = rings_raw[pos]
                if rtx == 0xFF:
                    break
                rty = rings_raw[pos + 1]
                ring_coords.append((rrx * 256 + rtx * 8, rry * 256 + rty * 8))
                pos += 2
    ring_coords.sort()
    ring_x_u16 = [p[0] for p in ring_coords]
    ring_y_u16 = [p[1] for p in ring_coords]
    assert len(ring_coords) == 291, f"Expected 291 NGHZ Act 1 rings, got {len(ring_coords)}"

    assert len(coll_hmap) == FG_STATIC_TILES * 8
    assert len(coll_rot) == FG_STATIC_TILES
    assert len(metatiles_raw) % 288 == 0
    num_metatiles = len(metatiles_raw) // 288
    assert len(map_front) == MAP_W_META * MAP_H_META
    assert len(map_back) == MAP_W_META * MAP_H_META

    if len(coll_flags_raw) % 2:
        coll_flags_raw += b"\x00"
    coll_flags_u16 = list(struct.unpack(f"<{len(coll_flags_raw)//2}H", coll_flags_raw))
    metatiles_u16 = list(struct.unpack(f"<{len(metatiles_raw)//2}H", metatiles_raw))

    pal256_bgr555 = struct.unpack_from("<256H", etc, OFF_FG_PAL)
    pal256_k2ge = [bgr555_to_k2ge(c) for c in pal256_bgr555]

    # 3. Pixel-composite FG Terrain Metatiles (map_front OVER map_back) into LOSSLESS ROM 2bpp tile bank
    # Zero lossy tile merging: every unique 8x8 FG tile in the act is preserved exactly and streamed
    # on scroll into K2GE's 447-slot dynamic FG VRAM cache (Option A solid sky uses 0 BG tiles).
    fg_tile_4bpp = [decode_4bpp_tile(etc, OFF_FG_TILES + i * 32) for i in range(FG_STATIC_TILES)]
    empty_rgb = tuple([-1] * 64)
    tile_rgb_cache: Dict[int, Tuple[int, ...]] = {}

    def get_cached_rgb(entry_u16: int) -> Tuple[int, ...]:
        if entry_u16 in tile_rgb_cache:
            return tile_rgb_cache[entry_u16]
        tid = entry_u16 & 0x3FF
        if tid >= FG_STATIC_TILES:
            tile_rgb_cache[entry_u16] = empty_rgb
            return empty_rgb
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
        res = tuple(out)
        tile_rgb_cache[entry_u16] = res
        return res

    pair_to_cid: Dict[Tuple[int, int], int] = {}
    pair_list: List[Tuple[int, int]] = []
    comp_map: List[int] = []
    for idx in range(MAP_W_META * MAP_H_META):
        pair = (map_front[idx], map_back[idx])
        if pair not in pair_to_cid:
            pair_to_cid[pair] = len(pair_list)
            pair_list.append(pair)
        comp_map.append(pair_to_cid[pair])

    def tile_is_solid(entry_u16: int) -> bool:
        tid = entry_u16 & 0x3FF
        if tid >= FG_STATIC_TILES:
            return False
        base = tid * 8
        for i in range(8):
            if coll_hmap[base + i] != 0:
                return True
        return False

    rom_fg_pool = TilePool()
    rgb_to_rom_entry: Dict[Tuple[int, ...], Tuple[int, int, int, int]] = {}
    fg_meta_tuples: List[Tuple[int, int, int, int]] = []
    floor_props_stripped = 0
    for mf_id, mb_id in pair_list:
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
            elif not tile_is_solid(ef) and sum(1 for c in rb if c >= 0) >= 48:
                # Strip non-solid decorative map_front floor clutter sitting over solid map_back ground
                # (coconuts, ground shadow boxes, pebbles) while keeping trunks planted flush on surface edges.
                comb = rb
                floor_props_stripped += 1
            else:
                comb = tuple(rf[k] if rf[k] >= 0 else rb[k] for k in range(64))

            if comb == empty_rgb:
                fg_meta_tuples.append((0, 0, 0, 0))
            else:
                if comb not in rgb_to_rom_entry:
                    kpal, idx64 = quantize_tile_to_best_pal(comb, SCR1_MATERIAL_PALS)
                    rtid, hf, vf = rom_fg_pool.add_or_find(idx64)
                    rgb_to_rom_entry[comb] = (rtid, kpal, hf, vf)
                fg_meta_tuples.append(rgb_to_rom_entry[comb])

    # 3b. Also decompress & pool NGHZ Act 2 FG terrain into the SAME shared Zone 1 lossless ROM bank
    a2_coll_hmap = sn_etc_decomp(etc, OFF_ACT2_COLL_HMAP)
    a2_coll_rot  = sn_etc_decomp(etc, OFF_ACT2_COLL_ROT)
    a2_meta_raw  = sn_etc_decomp(etc, OFF_ACT2_METATILES)
    a2_map_front = sn_etc_decomp(etc, OFF_ACT2_MAP_FRONT)
    a2_map_back  = sn_etc_decomp(etc, OFF_ACT2_MAP_BACK)
    a2_cflg_raw  = sn_etc_decomp(etc, OFF_ACT2_COLL_FLG)
    a2_rings_raw = sn_etc_decomp(etc, OFF_RINGS_ACT2)
    a2_ias_raw   = sn_etc_decomp(etc, OFF_IAS_ACT2)
    a2_items_raw = sn_etc_decomp(etc, OFF_ITEMS_ACT2)
    a2_enems_raw = sn_etc_decomp(etc, OFF_ENEMIES_ACT2)

    act2_ias   = parse_etc_entity_grid(a2_ias_raw, 7)
    act2_items = parse_etc_entity_grid(a2_items_raw, 3)
    act2_enems = parse_etc_entity_grid(a2_enems_raw, 7)
    a2_ring_coords = parse_etc_ring_grid(a2_rings_raw)
    assert len(act2_ias) == 172, f"Expected 172 NGHZ Act 2 interactables, got {len(act2_ias)}"
    assert len(act2_items) == 15, f"Expected 15 NGHZ Act 2 itemboxes, got {len(act2_items)}"
    assert len(act2_enems) == 25, f"Expected 25 NGHZ Act 2 enemies, got {len(act2_enems)}"
    assert len(a2_ring_coords) == 305, f"Expected 305 NGHZ Act 2 rings, got {len(a2_ring_coords)}"
    assert len(a2_coll_hmap) == FG_STATIC_TILES * 8
    assert len(a2_coll_rot) == FG_STATIC_TILES
    assert len(a2_map_front) == ACT2_MAP_W_META * ACT2_MAP_H_META
    assert len(a2_map_back) == ACT2_MAP_W_META * ACT2_MAP_H_META

    if len(a2_cflg_raw) % 2:
        a2_cflg_raw += b"\x00"
    a2_coll_flags_u16 = list(struct.unpack(f"<{len(a2_cflg_raw)//2}H", a2_cflg_raw))
    a2_metatiles_u16  = list(struct.unpack(f"<{len(a2_meta_raw)//2}H", a2_meta_raw))
    a2_num_metatiles  = len(a2_meta_raw) // 288

    a2_pal256_k2ge = [bgr555_to_k2ge(c) for c in struct.unpack_from("<256H", etc, OFF_ACT2_FG_PAL)]
    a2_fg_tile_4bpp = [decode_4bpp_tile(etc, OFF_ACT2_FG_TILES + i * 32) for i in range(FG_STATIC_TILES)]
    a2_tile_rgb_cache: Dict[int, Tuple[int, ...]] = {}

    def a2_get_cached_rgb(entry_u16: int) -> Tuple[int, ...]:
        if entry_u16 in a2_tile_rgb_cache:
            return a2_tile_rgb_cache[entry_u16]
        tid = entry_u16 & 0x3FF
        if tid >= FG_STATIC_TILES:
            a2_tile_rgb_cache[entry_u16] = empty_rgb
            return empty_rgb
        hf = bool((entry_u16 >> 10) & 1)
        vf = bool((entry_u16 >> 11) & 1)
        gpal = (entry_u16 >> 12) & 0xF
        raw = a2_fg_tile_4bpp[tid]
        out = [-1] * 64
        for y in range(8):
            sy = 7 - y if vf else y
            for x in range(8):
                sx = 7 - x if hf else x
                p = raw[sy * 8 + sx]
                if p != 0:
                    out[y * 8 + x] = a2_pal256_k2ge[gpal * 16 + p]
        res = tuple(out)
        a2_tile_rgb_cache[entry_u16] = res
        return res

    def a2_tile_is_solid(entry_u16: int) -> bool:
        tid = entry_u16 & 0x3FF
        if tid >= FG_STATIC_TILES:
            return False
        base = tid * 8
        for i in range(8):
            if a2_coll_hmap[base + i] != 0:
                return True
        return False

    a2_pair_to_cid: Dict[Tuple[int, int], int] = {}
    a2_pair_list: List[Tuple[int, int]] = []
    a2_comp_map: List[int] = []
    for idx in range(ACT2_MAP_W_META * ACT2_MAP_H_META):
        pair = (a2_map_front[idx], a2_map_back[idx])
        if pair not in a2_pair_to_cid:
            a2_pair_to_cid[pair] = len(a2_pair_list)
            a2_pair_list.append(pair)
        a2_comp_map.append(a2_pair_to_cid[pair])

    a2_rom_fg_pool = TilePool()
    a2_rgb_to_rom_entry: Dict[Tuple[int, ...], Tuple[int, int, int, int]] = {}
    a2_fg_meta_tuples: List[Tuple[int, int, int, int]] = []
    a2_props_stripped = 0
    for mf_id, mb_id in a2_pair_list:
        fbase = mf_id * 144
        bbase = mb_id * 144
        for j in range(144):
            ef = a2_metatiles_u16[fbase + j]
            eb = a2_metatiles_u16[bbase + j]
            rf = a2_get_cached_rgb(ef)
            rb = a2_get_cached_rgb(eb)
            if rf == empty_rgb:
                comb = rb
            elif rb == empty_rgb:
                comb = rf
            elif not a2_tile_is_solid(ef) and sum(1 for c in rb if c >= 0) >= 48:
                comb = rb
                a2_props_stripped += 1
            else:
                comb = tuple(rf[k] if rf[k] >= 0 else rb[k] for k in range(64))

            if comb == empty_rgb:
                a2_fg_meta_tuples.append((0, 0, 0, 0))
            else:
                if comb not in a2_rgb_to_rom_entry:
                    kpal, idx64 = quantize_tile_to_best_pal(comb, SCR1_MATERIAL_PALS)
                    rtid, hf, vf = a2_rom_fg_pool.add_or_find(idx64)
                    a2_rgb_to_rom_entry[comb] = (rtid, kpal, hf, vf)
                a2_fg_meta_tuples.append(a2_rgb_to_rom_entry[comb])

    a2_fg_meta_tid_u16 = [
        pack_fg_meta_word(rtid, pal, hf, vf)
        for (rtid, pal, hf, vf) in a2_fg_meta_tuples
    ]

    rom_fg_tile_count = len(rom_fg_pool.tiles)
    a2_rom_fg_tile_count = len(a2_rom_fg_pool.tiles)
    assert rom_fg_tile_count <= 1024, f"Act 1 ROM FG tile count {rom_fg_tile_count} exceeds 1024"
    assert a2_rom_fg_tile_count <= 1024, f"Act 2 ROM FG tile count {a2_rom_fg_tile_count} exceeds 1024"

    fg_meta_tid_u16 = [
        pack_fg_meta_word(rtid, pal, hf, vf)
        for (rtid, pal, hf, vf) in fg_meta_tuples
    ]
    nghz1_rom_to_slot, nghz1_slots_used = color_fg_slots(
        fg_meta_tid_u16, comp_map, MAP_W_META, MAP_H_META, rom_fg_tile_count, VRAM_FG_CACHE_SIZE
    )
    nghz2_rom_to_slot, nghz2_slots_used = color_fg_slots(
        a2_fg_meta_tid_u16, a2_comp_map, ACT2_MAP_W_META, ACT2_MAP_H_META, a2_rom_fg_tile_count, VRAM_FG_CACHE_SIZE
    )
    print(
        f"[extract] Offline VRAM coloring: Act1 {nghz1_slots_used}/{VRAM_FG_CACHE_SIZE} slots "
        f"| Act2 {nghz2_slots_used}/{VRAM_FG_CACHE_SIZE} slots (packed u16 meta)"
    )

    # Scan worst-case simultaneous unique FG tiles across BOTH Act 1 and Act 2 in 160x152 windows
    peak_screen_fg = 0
    for (pw, ph, mw, mh, cmap, mtuples) in [
        (PX_WIDTH, PX_HEIGHT, MAP_W_META, MAP_H_META, comp_map, fg_meta_tuples),
        (ACT2_PX_WIDTH, ACT2_PX_HEIGHT, ACT2_MAP_W_META, ACT2_MAP_H_META, a2_comp_map, a2_fg_meta_tuples),
    ]:
        for wx0 in range(0, pw - 160, 64):
            for wy0 in range(0, ph - 152, 64):
                seen = set()
                for ty in range(wy0 >> 3, (wy0 + 159) >> 3):
                    my, ry = divmod(ty, 12)
                    if my >= mh:
                        continue
                    for tx in range(wx0 >> 3, (wx0 + 167) >> 3):
                        mx, rx = divmod(tx, 12)
                        if mx >= mw:
                            continue
                        cid = cmap[my * mw + mx]
                        rtid = mtuples[cid * 144 + ry * 12 + rx][0]
                        if rtid != 0:
                            seen.add(rtid)
                if len(seen) > peak_screen_fg:
                    peak_screen_fg = len(seen)
    assert peak_screen_fg <= VRAM_FG_CACHE_SIZE, (
        f"Peak screen FG tiles {peak_screen_fg} exceeds dynamic cache {VRAM_FG_CACHE_SIZE}!"
    )

    # 4. Extract Dual-Layer 6-Color Sonic (with detached speck pruning) & Gold Ring Sprites
    sonic_pal12 = [bgr555_to_k2ge(c) for c in struct.unpack_from("<16H", etc, OFF_SONIC_PAL)]
    ring_pal12  = [bgr555_to_k2ge(c) for c in struct.unpack_from("<16H", etc, OFF_RING_PAL)]

    sonic_frames = []
    max_sonic_cells = 0
    max_sonic_per_scanline = 0
    total_specks_pruned = 0
    for name, off, sw, sh in SONIC_FRAMES_SPEC:
        fr = extract_dual_layer_sonic_frame(chr4, off, sw, sh, sonic_pal12)
        fr["name"] = name
        sonic_frames.append(fr)
        total_specks_pruned += fr["specks_pruned"]
        if len(fr["cells"]) > max_sonic_cells:
            max_sonic_cells = len(fr["cells"])
        for scan_y in range(-64, 64):
            cnt = sum(1 for c in fr["cells"] if c["dy"] <= scan_y < c["dy"] + 8)
            if cnt > max_sonic_per_scanline:
                max_sonic_per_scanline = cnt

    # Pre-rotated 90-degree CCW wall-run frames (indices 17..20) for 360-degree round loops:
    # Flip raw facing-left run frame horizontally -> facing-right, then rotate 90 deg CCW ->
    # feet flush on +X right wall, nose pointing UP (-Y). Hardware H/V flips cover all 4 wall directions.
    for wi, off in enumerate((0x00A180, 0x00A980, 0x00B180, 0x00B980)):
        raw_r = decode_sprite_frame_4bpp(chr4, off, 64, 64)
        right_grid = [row[::-1] for row in raw_r]
        # 90 deg CCW: out[new_y][new_x] = right_grid[new_x][63 - new_y]
        wall_grid = [[right_grid[nx][63 - ny] for nx in range(64)] for ny in range(64)]
        fr = extract_dual_layer_sonic_grid(wall_grid, sonic_pal12, anchor_mode="wall_right")
        fr["name"] = f"wall_run_{wi}"
        sonic_frames.append(fr)
        total_specks_pruned += fr["specks_pruned"]
        if len(fr["cells"]) > max_sonic_cells:
            max_sonic_cells = len(fr["cells"])
        for scan_y in range(-64, 64):
            cnt = sum(1 for c in fr["cells"] if c["dy"] <= scan_y < c["dy"] + 8)
            if cnt > max_sonic_per_scanline:
                max_sonic_per_scanline = cnt

    # Expanded Sonic frames (67 total) decoded directly from canonical sonicn.app OAM tables.
    # Every single aid/var/fi below was visually verified on contact sheets from sonicn.app.
    extra_sonic_spec = [
        ("peelout_0",     5,  0, 0),  # 21: top-speed peel-out / figure-8 run 0
        ("peelout_1",     5,  0, 1),  # 22: top-speed peel-out / figure-8 run 1
        ("peelout_2",     5,  0, 2),  # 23: top-speed peel-out / figure-8 run 2
        ("peelout_3",     5,  0, 3),  # 24: top-speed peel-out / figure-8 run 3
        ("idle_excl",     1,  0, 2),  # 25: impatient idle '!' alert pop
        ("idle_tap0",     1,  0, 3),  # 26: impatient idle foot tap 0
        ("idle_tap1",     1,  0, 5),  # 27: impatient idle foot tap 1
        ("crouch",        3,  0, 2),  # 28: full low crouch
        ("lookup",        2,  0, 2),  # 29: look up with raised fist
        ("spindash_0",   18,  0, 0),  # 30: authentic squashed spindash rev 0
        ("spindash_1",   18,  0, 2),  # 31: authentic squashed spindash rev 1
        ("somersault_0", 51,  0, 0),  # 32: ground somersault roll 0
        ("somersault_1", 51,  0, 1),  # 33: ground somersault roll 1
        ("slide_0",      53,  0, 0),  # 34: ground fast slide kick 0
        ("slide_1",      53,  0, 1),  # 35: ground fast slide kick 1
        ("airdash_0",    52,  0, 0),  # 36: forward air-dash lunge 0
        ("airdash_1",    52,  0, 1),  # 37: forward air-dash lunge 1
        ("instashield_0",55,  0, 0),  # 38: mid-air insta-shield spin slash 0
        ("instashield_1",55,  0, 1),  # 39: mid-air insta-shield spin slash 1
        ("skid_0",        7,  0, 0),  # 40: authentic brake/skid 0
        ("skid_1",        7,  0, 1),  # 41: authentic brake/skid 1
        ("spring_up_0",  10,  0, 0),  # 42: vertical spring launch up 0
        ("spring_up_1",  10,  0, 2),  # 43: vertical spring launch up 1
        ("spring_flip_0",11,  0, 0),  # 44: mid-air spring/ramp flip 0
        ("spring_flip_1",11,  0, 1),  # 45: mid-air spring/ramp flip 1
        ("spring_flip_2",11,  0, 2),  # 46: mid-air spring/ramp flip 2
        ("spring_flip_3",11,  0, 3),  # 47: mid-air spring/ramp flip 3
        ("spring_spin_0",25,  0, 0),  # 48: 360-deg spring twirl 0
        ("spring_spin_1",25,  0, 1),  # 49: 360-deg spring twirl 1
        ("spring_spin_2",25,  0, 2),  # 50: 360-deg spring twirl 2
        ("spring_spin_3",25,  0, 3),  # 51: 360-deg spring twirl 3
        ("air_fall_0",    9,  0, 1),  # 52: authentic air fall 0
        ("air_fall_1",    9,  0, 2),  # 53: authentic air fall 1
        ("grind_0",      44,  0, 0),  # 54: grind rail 0
        ("grind_1",      44,  0, 1),  # 55: grind rail 1
        ("balance_fwd0", 13,  0, 1),  # 56: forward edge balance 0
        ("balance_fwd1", 13,  0, 2),  # 57: forward edge balance 1
        ("balance_bwd0", 14,  0, 1),  # 58: backward edge balance 0
        ("balance_bwd1", 14,  0, 2),  # 59: backward edge balance 1
        ("push_0",       12,  0, 1),  # 60: authentic wall push 0
        ("push_1",       12,  0, 3),  # 61: authentic wall push 1
        ("hurt_0",       19,  0, 0),  # 62: hurt knockback 0
        ("hurt_1",       19,  0, 1),  # 63: hurt knockback 1
        ("victory_0",    22,  0, 6),  # 64: authentic act clear peace-sign victory 0
        ("victory_1",    22,  0, 7),  # 65: authentic act clear peace-sign victory 1
        ("death",        21,  0, 0),  # 66: death shock
        ("hang_0",       38,  0, 0),  # 67: retail CHARSTATE_38 arms-up hang 0 (Hook Rail / Swing / Crane)
        ("hang_1",       43,  0, 0),  # 68: retail arms-up hang sway 1
    ]
    for name, aid, var, fi in extra_sonic_spec:
        sgrid, _spal = decode_sonicn_oam_sprite(app, app_code_off, chr4, aid, var, fi)
        fr = extract_dual_layer_sonic_grid(sgrid, sonic_pal12)
        fr["name"] = name
        sonic_frames.append(fr)
        total_specks_pruned += fr["specks_pruned"]
        if len(fr["cells"]) > max_sonic_cells:
            max_sonic_cells = len(fr["cells"])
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
        sonic_frames[0]["pal_a"],         # PAL_SPR  0: Sonic Navy / Blue / White
        sonic_frames[0]["pal_b"],         # PAL_SPR  1: Sonic Brown / Peach / Red
        ring_frames[0]["pal"],            # PAL_SPR  2: Gold Rings / Warm Wood Bounce Block
        (0, 0x0222, 0x00BF, 0x0FFF),      # PAL_SPR  3: HUD & Pause UI text/digits
        (0, 0x0112, 0x012F, 0x0FFF),      # PAL_SPR  4: Springs / Boosters / Red ItemBox / Red Flash
        (0, 0x0521, 0x0F92, 0x0FFF),      # PAL_SPR  5: Shield / Blue ItemBox (1-UP & Shield)
        (0, 0x0112, 0x017F, 0x0EEE),      # PAL_SPR  6: Kiki & Gamigami (Black outline / Orange / White)
        (0, 0x0112, 0x01BF, 0x0FFF),      # PAL_SPR  7: Buzzer & Stinger (Black outline / Wasp Gold / White wings)
        (0, 0x0117, 0x017F, 0x04FF),      # PAL_SPR  8: Explosion & Kiki Bomb (Dark Red / Orange / Yellow)
        (0, 0x0112, 0x0B4E, 0x0EEF),      # PAL_SPR  9: Kerokero frog (Black outline / Magenta / Cream)
        (0, 0x0112, 0x01AF, 0x0CCC),      # PAL_SPR 10: Egg Hammer Tank II body (Black / Hazard Orange / Silver)
        (0, 0x0112, 0x022F, 0x07DF),      # PAL_SPR 11: Eggman cockpit (Black / Red suit / Peach-Gold)
        (0, 0x0112, 0x0777, 0x0EEE),      # PAL_SPR 12: Steel / Spikes / Goal Signpost / Boss Hammer
        (0, 0x0142, 0x02B4, 0x07FD),      # PAL_SPR 13: NGHZ floating grassy platform & crumble block
        (0, 0x0521, 0x0D62, 0x02DF),      # PAL_SPR 14: Trampoline & Checkpoint (Navy / Royal Blue / Gold)
        (0, 0x0112, 0x0AA2, 0x0FFE),      # PAL_SPR 15: Rhinotank (Black treads / Teal armor / Bright Mint)
    ]

    # Authentic native-proportion Object & Badnik sprite frames (PAL_SPR 2..15).
    # dw=0, dh=0 keeps unscaled retail pixel art (zero distortion!). Larger objects use strict
    # aspect-preserving scales to stay crisp within K2GE's 64-sprite OAM & 112-tile object cache.
    obj_sprite_specs = [
        ("spring_up",    455, 0, 0,  4, "bottom",  0,  0),  # 0: unscaled 26x17
        ("spring_right", 455, 2, 0,  4, "bottom",  0,  0),  # 1: unscaled 19x26 (bottom-anchored on floor)
        ("spring_diag",  455, 4, 0,  4, "bottom",  0,  0),  # 2: unscaled 21x24
        ("booster",      471, 0, 0,  4, "bottom",  0,  0),  # 3: unscaled 32x14 (red drums + black/white)
        ("spikes_up",    454, 2, 0, 12, "bottom", 24, 24),  #  4: TRUE retail vertical UP spikes (steel)
        ("spikes_left",  454, 3, 0, 12, "center", 24, 24),  #  5: retail horizontal spikes mirrored left
        ("checkpoint",   452, 0, 0, 14, "bottom", 15, 38),  #  6: tall royal-blue + gold star lamppost
        ("itembox",      705, 0, 0,  4, "bottom", 24, 24),  #  7: composited below with 706 v10 (10-Ring)
        ("goal",         453, 0, 0, 12, "bottom", 32, 32),  #  8: crisp steel Eggman signpost
        ("kiki",         401, 0, 0,  6, "bottom",  0,  0),  # 9: unscaled 23x33 orange/white/black monkey
        ("buzzer",       403, 0, 0,  7, "center", 25, 32),  # 10: aspect-true wasp (black/gold/white)
        ("gamigami",     404, 0, 0,  6, "bottom", 32, 24),  # 11: aspect-true crab (black/orange/white)
        ("rhinotank",    405, 0, 0, 15, "bottom", 32, 28),  # 12: aspect-true teal/black rhino tank
        ("kerokero",     406, 0, 0,  9, "bottom",  0,  0),  # 13: unscaled 25x26 magenta/black/white frog
        ("proj_bomb",    408, 0, 0,  8, "center",  0,  0),  # 14: unscaled 8x11
        ("proj_sting",   409, 0, 0,  7, "center",  0,  0),  # 15: unscaled 6x6
        ("explosion",    402, 0, 0,  8, "center",  0,  0),  # 16: unscaled 25x22
    ]
    obj_frames = []
    obj_cell_dx: List[int] = []
    obj_cell_dy: List[int] = []
    obj_cell_pal: List[int] = []
    obj_tile_words: List[int] = []
    obj_frame_start: List[int] = []
    obj_frame_count: List[int] = []
    item_shell_grid, item_shell_pal = decode_sonicn_oam_sprite(app, app_code_off, chr4, 705, 0, 0)
    for oname, aid, var, fi, pal_slot, anchor, dw, dh in obj_sprite_specs:
        if oname == "itembox":
            ic_grid, ic_pal = decode_sonicn_oam_sprite(app, app_code_off, chr4, 706, 10, 0)
            ofr = composite_itembox_rgb(item_shell_grid, item_shell_pal, ic_grid, ic_pal, spr_pals[pal_slot], pal_slot, 24, 24)
        else:
            ogrid, opal16 = decode_sonicn_oam_sprite(app, app_code_off, chr4, aid, var, fi)
            if oname == "spikes_left":
                ogrid = [row[::-1] for row in ogrid]
            if dw > 0 and dh > 0:
                ogrid = downsample_grid_nearest(ogrid, dw, dh)
            ofr = extract_single_layer_obj_frame(ogrid, opal16, spr_pals[pal_slot], pal_slot, anchor)
        ofr["name"] = oname
        obj_frames.append(ofr)
        obj_frame_start.append(len(obj_cell_dx))
        obj_frame_count.append(len(ofr["cells"]))
        for cell in ofr["cells"]:
            obj_cell_dx.append(cell["dx"])
            obj_cell_dy.append(cell["dy"])
            obj_cell_pal.append(cell["pal"])
            obj_tile_words.extend(cell["words"])

    # Add a compact 16x16 shield/insta-shield spark ring (OBJ_SPR_SHIELD = 17, 4 cells, pal 5)
    shield_grid = [[0] * 16 for _ in range(16)]
    for sy in range(16):
        for sx in range(16):
            dx = sx - 7.5
            dy = sy - 7.5
            d2 = dx * dx + dy * dy
            if 38.0 <= d2 <= 60.0:
                shield_grid[sy][sx] = 3 if ((sx + sy) & 1) else 2
            elif 30.0 <= d2 < 38.0:
                shield_grid[sy][sx] = 1
    obj_frame_start.append(len(obj_cell_dx))
    sh_cells = 0
    for ty in (0, 8):
        for tx in (0, 8):
            idx = [shield_grid[ty + r][tx + c] for r in range(8) for c in range(8)]
            obj_cell_dx.append(tx - 8)
            obj_cell_dy.append(ty - 8)
            obj_cell_pal.append(5)
            obj_tile_words.extend(encode_k2ge_tile(idx))
            sh_cells += 1
    obj_frame_count.append(sh_cells)
    obj_frames.append({"name": "shield", "cells": [{}] * sh_cells})

    # Phase 5 Egg Hammer Tank II boss sprites (aspect-preserving, zero-flicker within 64-sprite OAM cap)
    boss_sprite_specs = [
        ("boss_body",   607, 0, 10, "bottom", 32, 24),  # 12 cells (exact 1.33 aspect of 72x55)
        ("boss_eggman", 610, 0, 11, "bottom", 24, 15),  #  6 cells (exact 1.60 aspect of 26x16)
        ("boss_hammer", 609, 0, 12, "center", 22, 23),  #  9 cells (exact 0.96 aspect of 42x44)
        ("boss_seg",    608, 0, 12, "center",  8,  8),  #  1 cell
    ]
    boss_total_cells = 0
    for bname, aid, var, pal_slot, anchor, dw, dh in boss_sprite_specs:
        bgrid, bpal16 = decode_sonicn_oam_sprite(app, app_code_off, chr4, aid, var, 0)
        sgrid = downsample_grid_nearest(bgrid, dw, dh)
        bfr = extract_single_layer_obj_frame(sgrid, bpal16, spr_pals[pal_slot], pal_slot, anchor)
        bfr["name"] = bname
        obj_frames.append(bfr)
        obj_frame_start.append(len(obj_cell_dx))
        obj_frame_count.append(len(bfr["cells"]))
        boss_total_cells += len(bfr["cells"])
        for cell in bfr["cells"]:
            obj_cell_dx.append(cell["dx"])
            obj_cell_dy.append(cell["dy"])
            obj_cell_pal.append(cell["pal"])
            obj_tile_words.extend(cell["words"])
    assert boss_total_cells <= 34, f"Boss 1 total cells {boss_total_cells} exceeds K2GE zero-flicker budget (34)!"
    print(f"[extract] Phase 5 Boss 1 (Egg Hammer Tank II): {boss_total_cells} total cells across 4 parts")

    # 2nd animation frames for Zone 1 badniks + animated stage objects/gimmicks (OBJ_SPR 22..47)
    extra_obj_specs = [
        ("buzzer_1",         403, 0, 1,  7, "center", 25, 32),  # 22
        ("gamigami_1",       404, 0, 2,  6, "bottom", 32, 24),  # 23
        ("rhinotank_1",      405, 0, 1, 15, "bottom", 32, 28),  # 24
        ("kerokero_1",       406, 0, 2,  9, "bottom", 27, 32),  # 25
        ("platform",         463, 0, 0, 13, "center", 32, 16),  # 26: SA1_ANIM_PLATFORM_HORZ_1
        ("bounce_block",     462, 0, 0,  2, "center", 28, 17),  # 27: warm wood/tan/gold bounce block
        ("crumble",          462, 1, 0, 13, "center", 24, 18),  # 28: NGHZ crumbling block
        ("trampoline",       461, 0, 0, 14, "bottom", 40, 15),  # 29: blue frame + gold canvas trampoline
        ("kiki_1",           401, 0, 1,  6, "bottom",  0,  0),  # 30: unscaled Kiki throw frame
        ("spring_up_ext",    455, 1, 1,  4, "bottom", 26, 32),  # 31: TRUE full extended up spring
        ("spring_right_ext", 455, 3, 1,  4, "bottom",  0,  0),  # 32: TRUE full extended right spring (v3 f1!)
        ("spring_diag_ext",  455, 5, 1,  4, "bottom",  0,  0),  # 33: TRUE full extended diag spring (v5 f1!)
        ("checkpoint_on0",   452, 2, 0, 14, "bottom", 15, 38),  # 34: Activated Checkpoint blue orb
        ("checkpoint_on1",   452, 2, 1,  4, "bottom", 15, 38),  # 35: Activated Checkpoint bright flash
        ("goal_spin1",       453, 1, 1, 12, "bottom", 16, 32),  # 36: Goal Signpost spinning narrow
        ("goal_spin2",       453, 1, 2, 12, "bottom", 32, 32),  # 37: Goal Signpost spinning backplate
        ("booster_1",        471, 0, 1,  4, "bottom",  0,  0),  # 38: unscaled Booster animated roller 1
        ("booster_2",        471, 0, 2,  4, "bottom",  0,  0),  # 39: unscaled Booster animated roller 2
        ("trampoline_1",     461, 1, 1, 14, "bottom", 40, 24),  # 40: Stretched/flexed blue+gold trampoline
        ("explosion_1",      402, 0, 1,  8, "center",  0,  0),  # 41: unscaled Badnik explosion frame 1
        ("explosion_2",      402, 0, 2,  8, "center",  0,  0),  # 42: unscaled Badnik explosion frame 2
        ("explosion_3",      402, 0, 3,  8, "center",  0,  0),  # 43: unscaled Badnik explosion frame 3
        ("goal_sonic",       453, 2, 0, 12, "bottom", 30, 37),  # 44: Sonic peace-sign victory goalpost (aspect-true)
    ]
    for oname, aid, var, fi, pal_slot, anchor, dw, dh in extra_obj_specs:
        ogrid, opal16 = decode_sonicn_oam_sprite(app, app_code_off, chr4, aid, var, fi)
        if dw > 0 and dh > 0:
            ogrid = downsample_grid_nearest(ogrid, dw, dh)
        ofr = extract_single_layer_obj_frame(ogrid, opal16, spr_pals[pal_slot], pal_slot, anchor)
        ofr["name"] = oname
        obj_frames.append(ofr)
        obj_frame_start.append(len(obj_cell_dx))
        obj_frame_count.append(len(ofr["cells"]))
        for cell in ofr["cells"]:
            obj_cell_dx.append(cell["dx"])
            obj_cell_dy.append(cell["dy"])
            obj_cell_pal.append(cell["pal"])
            obj_tile_words.extend(cell["words"])

    # Dedicated power-up ItemBox icons composited inside the hexagonal retail capsule (OBJ_SPR 45..47)
    for iname, icon_var, pal_slot in [
        ("itembox_shield", 4, 5),  # 45: Shield / Magnetic monitor (blue capsule)
        ("itembox_shoes",  7, 4),  # 46: Speed Shoes / Invincibility monitor (red capsule)
        ("itembox_1up",    0, 5),  # 47: Sonic 1-UP monitor (blue capsule)
    ]:
        ic_grid, ic_pal = decode_sonicn_oam_sprite(app, app_code_off, chr4, 706, icon_var, 0)
        ofr = composite_itembox_rgb(item_shell_grid, item_shell_pal, ic_grid, ic_pal, spr_pals[pal_slot], pal_slot, 24, 24)
        ofr["name"] = iname
        obj_frames.append(ofr)
        obj_frame_start.append(len(obj_cell_dx))
        obj_frame_count.append(len(ofr["cells"]))
        for cell in ofr["cells"]:
            obj_cell_dx.append(cell["dx"])
            obj_cell_dy.append(cell["dy"])
            obj_cell_pal.append(cell["pal"])
            obj_tile_words.extend(cell["words"])

    # Zone 1 retail level-design gimmicks & Gamigami projectile (OBJ_SPR 48..55)
    z1_level_specs = [
        ("rock",          458, 0, 0,  2, "bottom", 32, 22),  # 48: SA1_ANIM_ROCK (IA 16 breakable rock)
        ("bouncy_bar",    468, 0, 0,  4, "center",  0,  0),  # 49: SA1_ANIM_BOUNCY_BAR (IA 44/45 wall pole)
        ("water_splash",  464, 0, 0,  5, "center", 32, 16),  # 50: SA1_ANIM_WATER_SPLASH f0 (IA 27/40)
        ("water_splash1", 464, 0, 1,  5, "center", 32, 16),  # 51: SA1_ANIM_WATER_SPLASH f1
        ("water_arch",    473, 0, 0,  5, "bottom", 32, 32),  # 52: SA1_ANIM_WATER_BRIDGE_SPLASH f0 (IA 43)
        ("water_arch1",   473, 0, 1,  5, "bottom", 32, 32),  # 53: SA1_ANIM_WATER_BRIDGE_SPLASH f1
        ("shrub_leaf",    467, 0, 1, 13, "center", 24, 24),  # 54: SA1_ANIM_SHRUBBERY leaves (IA 30)
        ("proj_claw",     410, 0, 0,  8, "center",  0,  0),  # 55: SA1_ANIM_GAMIGAMI_PROJ
        ("eggmobile",     693, 0, 0, 10, "bottom", 32, 26),  # 56: SA1_ANIM_EGGMOBILE (Boss 1 intro & escape)
        ("eggman_shock",  694, 2, 0, 11, "bottom", 24, 18),  # 57: SA1_ANIM_EGGMAN startled/laughing
        ("capsule",       575, 0, 0, 10, "bottom", 36, 32),  # 58: SA1_ANIM_BOSS_CAPSULE_LARGE closed
        ("capsule_open",  575, 2, 0, 10, "bottom", 36, 32),  # 59: SA1_ANIM_BOSS_CAPSULE_LARGE popped open
        ("capsule_btn",   576, 0, 0, 10, "bottom", 16, 10),  # 60: SA1_ANIM_BOSS_CAPSULE_SWITCH top button
    ]
    for oname, aid, var, fi, pal_slot, anchor, dw, dh in z1_level_specs:
        ogrid, opal16 = decode_sonicn_oam_sprite(app, app_code_off, chr4, aid, var, fi)
        if dw > 0 and dh > 0:
            ogrid = downsample_grid_nearest(ogrid, dw, dh)
        ofr = extract_single_layer_obj_frame(ogrid, opal16, spr_pals[pal_slot], pal_slot, anchor)
        ofr["name"] = oname
        obj_frames.append(ofr)
        obj_frame_start.append(len(obj_cell_dx))
        obj_frame_count.append(len(ofr["cells"]))
        for cell in ofr["cells"]:
            obj_cell_dx.append(cell["dx"])
            obj_cell_dy.append(cell["dy"])
            obj_cell_pal.append(cell["pal"])
            obj_tile_words.extend(cell["words"])

    sbz_spr_pals = [
        sonic_frames[0]["pal_a"],         # PAL_SPR  0: Sonic Navy / Blue / White
        sonic_frames[0]["pal_b"],         # PAL_SPR  1: Sonic Brown / Peach / Red
        ring_frames[0]["pal"],            # PAL_SPR  2: Gold Rings
        (0, 0x0222, 0x00BF, 0x0FFF),      # PAL_SPR  3: HUD & Pause UI text/digits
        (0, 0x0112, 0x012F, 0x0FFF),      # PAL_SPR  4: Springs / Boosters / Red ItemBox
        (0, 0x0521, 0x0F92, 0x0FFF),      # PAL_SPR  5: Shield / Blue ItemBox
        (0, 0x0112, 0x015F, 0x0FFF),      # PAL_SPR  6: Senbon (Black / Red-Orange spikes / White)
        (0, 0x0112, 0x012F, 0x0FFF),      # PAL_SPR  7: Tentou ladybug (Black / Crimson / White)
        (0, 0x0117, 0x017F, 0x04FF),      # PAL_SPR  8: Fireball & Explosion (Dark Red / Orange / Yellow)
        (0, 0x0112, 0x0A64, 0x0AEF),      # PAL_SPR  9: Mole (Black / Steel-Blue helmet / Tan-Cream)
        (0, 0x0112, 0x01CF, 0x0DDD),      # PAL_SPR 10: Boss 2 Egg Press (Black / Hazard Yellow / Silver)
        (0, 0x0112, 0x022F, 0x07DF),      # PAL_SPR 11: Eggman cockpit (Black / Red suit / Peach-Gold)
        (0, 0x0112, 0x0777, 0x0EEE),      # PAL_SPR 12: Steel / Spikes / Gates / Pipes / Crane
        (0, 0x0244, 0x05B8, 0x0DEE),      # PAL_SPR 13: SBZ Industrial Steel Platform & Crumble Block
        (0, 0x0521, 0x0D62, 0x02DF),      # PAL_SPR 14: Trampoline / Checkpoint / Special Spring
        (0, 0x0112, 0x01AF, 0x0FFF),      # PAL_SPR 15: Steam / Hook Rail / Bounce Block
    ]

    # Zone 2 (Secret Base Zone) badniks, gimmicks, & Boss 2 Egg Press sprites (OBJ_SPR 61..90)
    def mirror_half_grid_h(grid: List[List[int]]) -> List[List[int]]:
        """Composite a retail half-width symmetrical SA1 sprite (drawn twice with X_FLIP)."""
        h = len(grid)
        w = len(grid[0])
        min_x, max_x, min_y, max_y = w, -1, h, -1
        for y in range(h):
            for x in range(w):
                if grid[y][x] != 0:
                    if x < min_x: min_x = x
                    if x > max_x: max_x = x
                    if y < min_y: min_y = y
                    if y > max_y: max_y = y
        if max_x < min_x:
            return grid
        crop = [row[min_x : max_x + 1] for row in grid[min_y : max_y + 1]]
        return [r + r[::-1] for r in crop]

    z2_specs = [
        ("sbz_senbon_0",       411, 0, 0,  6, "bottom",  0,  0, False),  # 61: unscaled 18x14
        ("sbz_senbon_1",       411, 0, 1,  6, "bottom",  0,  0, False),  # 62: unscaled 18x14
        ("sbz_senbon_spike",   411, 1, 0,  6, "bottom",  0,  0, False),  # 63: unscaled 27x26
        ("sbz_tentou_0",       412, 0, 0,  7, "center",  0,  0, True),   # 64: mirrored 22x16
        ("sbz_tentou_1",       412, 1, 0,  7, "center",  0,  0, True),   # 65: mirrored 32x19
        ("sbz_fireball_0",     413, 0, 0,  8, "center",  0,  0, True),   # 66: mirrored 16x25
        ("sbz_fireball_1",     413, 0, 1,  8, "center",  0,  0, True),   # 67: mirrored 14x26
        ("sbz_fireball_spark", 414, 0, 0,  8, "center",  0,  0, False),  # 68: unscaled 8x8
        ("sbz_mole_hatch",     434, 0, 0,  9, "bottom",  0,  0, False),  # 69: unscaled 24x5
        ("sbz_mole_up",        434, 1, 1,  9, "bottom",  0,  0, False),  # 70: unscaled 24x19
        ("sbz_platform",       506, 0, 0,  4, "center", 32, 14, False),  # 71: SBZ red-steel platform
        ("sbz_crumble",        502, 0, 0, 13, "center", 32, 16, False),  # 72: SBZ crumble block
        ("sbz_bounce_blk",     499, 0, 0, 15, "center", 28, 17, False),  # 73: SBZ bounce block
        ("sbz_trampoline",     505, 0, 0, 14, "bottom", 40, 15, False),  # 74: SBZ trampoline
        ("sbz_hook_rail",      504, 0, 0, 15, "center",  0,  0, False),  # 75: unscaled 14x24 hook rail
        ("sbz_swing_hook",     504, 1, 0, 15, "center",  0,  0, False),  # 76: unscaled 14x24 swing hook
        ("sbz_sec_gate",       534, 0, 0, 12, "bottom", 16, 40, False),  # 77: security gate
        ("sbz_steam_lid",      501, 2, 0, 12, "bottom",  0,  0, False),  # 78: unscaled 22x7 steam lid
        ("sbz_steam_jet",      567, 0, 0, 15, "bottom", 22, 34, False),  # 79: steam exhaust jet
        ("sbz_crane_claw",     498, 0, 0, 12, "center", 26, 29, False),  # 80: crane claw
        ("sbz_spec_spring",    572, 0, 0, 14, "bottom", 24, 28, False),  # 81: special spring
        ("sbz_pipe_h",         588, 0, 0, 12, "center", 24, 18, False),  # 82: pipe gate H
        ("sbz_pipe_v",         589, 0, 0, 12, "center", 18, 24, False),  # 83: pipe gate V
        ("boss2_stand",        620, 0, 0, 10, "bottom", 32, 46, False),  # 84: Egg Press stand
        ("boss2_coil",         620, 1, 2, 10, "bottom", 32, 33, False),  # 85: Egg Press coiled
        ("boss2_jump",         620, 1, 0, 10, "bottom", 32, 48, False),  # 86: Egg Press jump
        ("boss2_nospr",        621, 0, 0, 10, "bottom", 32, 25, False),  # 87: Egg Press defeated pod
        ("boss2_eggman",       618, 0, 0, 11, "bottom", 24, 15, False),  # 88: Boss 2 Eggman normal
        ("boss2_eggman_laugh", 618, 1, 0, 11, "bottom", 24, 14, False),  # 89: Boss 2 Eggman laugh
        ("boss2_eggman_hurt",  618, 2, 0, 11, "bottom", 24, 15, False),  # 90: Boss 2 Eggman hurt
    ]
    for oname, aid, var, fi, pal_slot, anchor, dw, dh, do_mirror in z2_specs:
        ogrid, opal16 = decode_sonicn_oam_sprite(app, app_code_off, chr4, aid, var, fi)
        if do_mirror:
            ogrid = mirror_half_grid_h(ogrid)
        if dw > 0 and dh > 0:
            ogrid = downsample_grid_nearest(ogrid, dw, dh)
        ofr = extract_single_layer_obj_frame(ogrid, opal16, sbz_spr_pals[pal_slot], pal_slot, anchor)
        ofr["name"] = oname
        obj_frames.append(ofr)
        obj_frame_start.append(len(obj_cell_dx))
        obj_frame_count.append(len(ofr["cells"]))
        for cell in ofr["cells"]:
            obj_cell_dx.append(cell["dx"])
            obj_cell_dy.append(cell["dy"])
            obj_cell_pal.append(cell["pal"])
            obj_tile_words.extend(cell["words"])

    # Add distinct electric-gold Magnetic Shield orb (OBJ_SPR_MAG_SHIELD = 91, 4 cells, pal 2)
    mag_grid = [[0] * 16 for _ in range(16)]
    for sy in range(16):
        for sx in range(16):
            dx = sx - 7.5
            dy = sy - 7.5
            d2 = dx * dx + dy * dy
            if 40.0 <= d2 <= 62.0:
                mag_grid[sy][sx] = 3 if ((sx ^ sy) & 2) else 2
            elif (abs(sx - 7 - (1 if (sy & 2) else -1)) <= 0 and 2 <= sy <= 13) or \
                 (abs(sy - 7 - (1 if (sx & 2) else -1)) <= 0 and 2 <= sx <= 13):
                mag_grid[sy][sx] = 3
            elif 30.0 <= d2 < 40.0 and ((sx + sy) & 3) == 0:
                mag_grid[sy][sx] = 1
    obj_frame_start.append(len(obj_cell_dx))
    mg_cells = 0
    for ty in (0, 8):
        for tx in (0, 8):
            idx = [mag_grid[ty + r][tx + c] for r in range(8) for c in range(8)]
            obj_cell_dx.append(tx - 8)
            obj_cell_dy.append(ty - 8)
            obj_cell_pal.append(2)
            obj_tile_words.extend(encode_k2ge_tile(idx))
            mg_cells += 1
    obj_frame_count.append(mg_cells)
    obj_frames.append({"name": "mag_shield", "cells": [{}] * mg_cells})

    cpz_spr_pals = [
        sonic_frames[0]["pal_a"],         # PAL_SPR  0: Sonic Navy / Blue / White
        sonic_frames[0]["pal_b"],         # PAL_SPR  1: Sonic Brown / Peach / Red
        ring_frames[0]["pal"],            # PAL_SPR  2: Gold Rings / Yellow Balloon / Slot Token
        (0, 0x0222, 0x00BF, 0x0FFF),      # PAL_SPR  3: HUD & Pause UI text/digits
        (0, 0x0112, 0x012F, 0x0FFF),      # PAL_SPR  4: Springs / Red Bumper / Flipper / Red Balloon
        (0, 0x0521, 0x0F92, 0x0FFF),      # PAL_SPR  5: Shield / Blue Flipper / Blue Balloon
        (0, 0x0112, 0x016F, 0x0FFF),      # PAL_SPR  6: Hanabii / Egg Ball Spike Ball (Black / Orange-Red / White)
        (0, 0x0112, 0x00BF, 0x0FFF),      # PAL_SPR  7: Slot Machine badnik (Black / Casino Gold / White)
        (0, 0x0117, 0x017F, 0x04FF),      # PAL_SPR  8: Explosion & Firework Burst (Dark Red / Orange / Yellow)
        (0, 0x0112, 0x0C3F, 0x0FFF),      # PAL_SPR  9: Pierrot clown (Black / Neon Magenta / White)
        (0, 0x0112, 0x00DF, 0x0EEF),      # PAL_SPR 10: Boss 3 Egg Ball pod / Hex Bumper / Ship (Black / Gold / Cream)
        (0, 0x0112, 0x022F, 0x07DF),      # PAL_SPR 11: Eggman cockpit (Black / Red suit / Peach-Gold)
        (0, 0x0112, 0x0777, 0x0EEE),      # PAL_SPR 12: Steel / Spikes / Panel Gates / Boss 3 Pipes
        (0, 0x0416, 0x0B4F, 0x0FFF),      # PAL_SPR 13: CPZ Neon Purple/Pink Casino Platforms
        (0, 0x0521, 0x0D62, 0x02DF),      # PAL_SPR 14: Checkpoint / Tri Bumpers / Casino Bowl (Navy / Blue / Gold)
        (0, 0x0142, 0x02C6, 0x07FE),      # PAL_SPR 15: Casino Barrel / Carousel / Emerald Felt
    ]

    # Zone 3 (Casino Paradise Zone) badniks, pinball/casino gimmicks, & Boss 3 Egg Ball (OBJ_SPR 92..125)
    z3_specs = [
        ("cpz_hanabii_0",      415, 0, 0,  6, "bottom", 24, 24, False),  #  92: Hanabii idle
        ("cpz_hanabii_1",      415, 1, 0,  6, "bottom", 24, 30, False),  #  93: Hanabii firing
        ("cpz_hanabii_proj",   419, 0, 0,  8, "center",  0,  0, False),  # 94: unscaled 16x16 firework shot
        ("cpz_slot_0",         417, 0, 0,  7, "bottom", 32, 22, True),   #  95: Slot bat idle (mirrored full wings)
        ("cpz_slot_1",         417, 1, 0,  7, "bottom", 32, 16, True),   #  96: Slot bat bomb drop (mirrored full wings)
        ("cpz_slot_proj",      420, 0, 0,  2, "center",  0,  0, False),  # 97: unscaled 16x16 slot coin shot
        ("cpz_pierrot_0",      418, 0, 0,  9, "bottom", 28, 28, False),  #  98: Pierrot rolling 0
        ("cpz_pierrot_1",      418, 0, 2,  9, "bottom", 24, 32, False),  #  99: Pierrot rolling 1
        ("cpz_bumper_hex",     484, 0, 0, 10, "center", 32, 26, False),  # 100: Big hexagon bumper
        ("cpz_bumper_round",   485, 0, 0,  4, "center", 24, 24, False),  # 101: Round pinball bumper
        ("cpz_bumper_tri_h",   476, 0, 0, 14, "center", 32, 12, False),  # 102: Horizontal triangle bumper
        ("cpz_bumper_tri_v",   477, 0, 0, 14, "center", 12, 32, False),  # 103: Vertical triangle bumper
        ("cpz_bumper_tri_big", 475, 0, 0, 10, "center", 28, 28, False),  # 104: Big right-angle triangle bumper
        ("cpz_flipper",        478, 0, 0,  4, "center", 32, 16, False),  # 105: Horizontal flipper rest
        ("cpz_flipper_up",     478, 1, 0,  4, "center", 32, 22, False),  # 106: Horizontal flipper flick
        ("cpz_flipper_blue",   522, 0, 0,  5, "center", 24, 24, False),  # 107: Small blue launcher flipper
        ("cpz_balloon_red",    480, 0, 0,  4, "center", 16, 28, False),  # 108: Party balloon red
        ("cpz_balloon_blue",   479, 0, 0,  5, "center", 16, 28, False),  # 109: Party balloon blue
        ("cpz_balloon_yel",    481, 0, 0,  2, "center", 16, 28, False),  # 110: Party balloon yellow
        ("cpz_barrel",         493, 0, 0, 15, "center", 24, 30, False),  # 111: Mini Barrel of Doom
        ("cpz_plat_sq",        494, 0, 0, 13, "center", 32, 32, False),  # 112: CPZ square moving platform
        ("cpz_plat_horz",      495, 0, 0, 13, "center", 32, 16, False),  # 113: CPZ thin/ferris platform
        ("cpz_plat_spiked",    521, 0, 0, 12, "center", 24, 30, False),  # 114: CPZ spiked platform
        ("cpz_gate_v",         496, 0, 0, 12, "center", 16, 32, False),  # 115: Panel gate vertical
        ("cpz_gate_h",         497, 0, 0, 12, "center", 32, 16, False),  # 116: Panel gate horizontal
        ("cpz_bowl",           486, 0, 0, 14, "center", 40, 18, False),  # 117: Casino spinning bowl
        ("cpz_carousel",       487, 0, 0, 15, "center", 40, 18, False),  # 118: Casino carousel ride
        ("cpz_ship",           491, 0, 0, 10, "center", 40, 16, True),   # 119: Pirate ship swing (mirrored full hull)
        ("boss3_pipe",         593, 0, 0, 14, "center", 16,  8, False),  # 120: Egg Ball floor/ceil pipe (royal blue & gold, 2 cells)
        ("boss3_mobile",       624, 0, 0, 10, "center", 24, 24, False),  # 121: Egg Ball pod (9 cells)
        ("boss3_eggman",       622, 0, 0, 11, "bottom", 16, 14, False),  # 122: Boss 3 Eggman normal (4 cells)
        ("boss3_eggman_laugh", 622, 1, 0, 11, "bottom", 16, 14, False),  # 123: Boss 3 Eggman laugh (4 cells)
        ("boss3_eggman_hurt",  622, 2, 0, 11, "bottom", 16, 14, False),  # 124: Boss 3 Eggman hurt (4 cells)
        ("boss3_spikeball",    625, 0, 0,  6, "center", 16, 16, False),  # 125: Boss 3 spiked decoy ball (4 cells)
        ("cpz_bowl_1",         486, 0, 1, 14, "center", 40, 18, False),  # 126: Casino spinning bowl frame 1
        ("boss3_pipe_v",       593, 1, 0, 14, "center",  8, 16, False),  # 127: Egg Ball left/right wall pipe (royal blue & gold, 2 cells)
    ]
    for oname, aid, var, fi, pal_slot, anchor, dw, dh, do_mirror in z3_specs:
        ogrid, opal16 = decode_sonicn_oam_sprite(app, app_code_off, chr4, aid, var, fi)
        if do_mirror:
            ogrid = mirror_half_grid_h(ogrid)
        if dw > 0 and dh > 0:
            ogrid = downsample_grid_nearest(ogrid, dw, dh)
        ofr = extract_single_layer_obj_frame(ogrid, opal16, cpz_spr_pals[pal_slot], pal_slot, anchor)
        ofr["name"] = oname
        obj_frames.append(ofr)
        obj_frame_start.append(len(obj_cell_dx))
        obj_frame_count.append(len(ofr["cells"]))
        for cell in ofr["cells"]:
            obj_cell_dx.append(cell["dx"])
            obj_cell_dy.append(cell["dy"])
            obj_cell_pal.append(cell["pal"])
            obj_tile_words.extend(cell["words"])

    assert len(obj_frames) <= 160, f"Object sprite count {len(obj_frames)} exceeds 160-entry seen_flag!"

    assert max_sonic_cells <= 32, f"Sonic dual-layer sprite count {max_sonic_cells} exceeds 32-tile slot!"
    assert max_sonic_per_scanline <= 16, f"Sonic per-scanline sprites {max_sonic_per_scanline} exceeds 16!"
    print(
        f"[extract] Peak simultaneous FG tiles across full act: {peak_screen_fg} / {VRAM_FG_CACHE_SIZE} cache slots "
        f"| Sonic: {len(sonic_frames)} frames (peak {max_sonic_cells} cells, {max_sonic_per_scanline}/16 scanline, {total_specks_pruned} dust px pruned)"
    )
    print(
        f"[extract] Phase 4 entities: {len(act1_ias)} interactables, {len(act1_items)} itemboxes, "
        f"{len(act1_enems)} enemies | {len(obj_frames)} object/badnik sprites ({len(obj_cell_dx)} cells total)"
    )

    # 5. Emit build/gen_assets/nghz_act1_coll.{h,c}
    with open(out_gen / "nghz_act1_coll.h", "w", encoding="utf-8", newline="\n") as f:
        f.write(f"""#ifndef NGHZ_ACT1_COLL_H
#define NGHZ_ACT1_COLL_H

/*
 * Generated by tools/extract_nghz_assets.py from canonical SonicN Retail v1.0.14.
 *   etcdata.bin SHA-256: {sha_etc}
 *   sonicn.app  SHA-256: {sha_app}
 * Do NOT edit by hand. Do NOT commit generated data to public Git.
 */
#include "../../src/core/sn_terrain.h"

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
""")

    with open(out_gen / "nghz_act1_coll.c", "w", encoding="utf-8", newline="\n") as f:
        f.write("\n\n".join([
            '#include "nghz_act1_coll.h"',
            format_c_array_s8("g_nghz1_height_map", coll_hmap),
            format_c_array_u8("g_nghz1_tile_rot", coll_rot),
            format_c_array_u16("g_nghz1_metatiles", metatiles_u16),
            format_c_array_u8("g_nghz1_map_front", map_front),
            format_c_array_u8("g_nghz1_map_back", map_back),
            format_c_array_u16("g_nghz1_coll_flags", coll_flags_u16),
            """const SnCollisionMap g_nghz1_coll_map = {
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
};
""",
        ]))

    # 6. Emit build/gen_assets/nghz_act1_gfx.{h,c}
    flat_rom_fg_words = [w for tile in rom_fg_pool.tiles for w in tile]
    flat_scr1_pals = [c for p in SCR1_MATERIAL_PALS for c in p]
    flat_spr_pals  = [c for p in spr_pals for c in p]
    flat_sbz_spr_pals = [c for p in sbz_spr_pals for c in p]
    flat_cpz_spr_pals = [c for p in cpz_spr_pals for c in p]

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

    with open(out_gen / "nghz_act1_gfx.h", "w", encoding="utf-8", newline="\n") as f:
        f.write(f"""#ifndef NGHZ_ACT1_GFX_H
#define NGHZ_ACT1_GFX_H

/*
 * Generated by tools/extract_nghz_assets.py (Option A: Solid Sky + Dynamic FG).
 *   etcdata.bin      SHA-256: {sha_etc}
 *   action_char4.bin SHA-256: {sha_chr4}
 *   sonicn.app       SHA-256: {sha_app}
 * Do NOT edit by hand. Do NOT commit generated data to public Git.
 */
#include "../../src/core/sn_types.h"

#define NGHZ1_BG_BACKDROP_COLOR 0x{BG_SKY_BACKDROP_K2GE:04X}u
#define NGHZ1_ROM_FG_TILE_COUNT {rom_fg_tile_count}u
#define NGHZ1_SCR1_PAL_COUNT    {len(SCR1_MATERIAL_PALS)}u
#define NGHZ1_SPR_PAL_COUNT     {len(spr_pals)}u
#define NGHZ1_COMP_META_COUNT   {len(pair_list)}u

/* Dynamic K2GE 512-tile VRAM layout (Option A: 0 BG tiles) */
#define NGHZ1_FG_CACHE_BASE     {VRAM_FG_CACHE_BASE}u
#define NGHZ1_FG_CACHE_SIZE     {VRAM_FG_CACHE_SIZE}u
#define NGHZ1_SONIC_VRAM_BASE   {VRAM_SONIC_BASE}u
#define NGHZ1_SONIC_MAX_CELLS   {max_sonic_cells}u
#define NGHZ1_SONIC_FRAME_COUNT {len(sonic_frames)}u
#define NGHZ1_OBJ_VRAM_BASE     {VRAM_OBJ_BASE}u
#define NGHZ1_OBJ_VRAM_SIZE     {VRAM_OBJ_SIZE}u
#define NGHZ1_RING_VRAM_BASE    {VRAM_RING_BASE}u
#define NGHZ1_HUD_VRAM_BASE     {VRAM_HUD_BASE}u
#define NGHZ1_RING_SPAWN_COUNT  {len(ring_coords)}u

extern const sn_u16 g_nghz1_rom_fg_tiles[{len(flat_rom_fg_words)}];
extern const sn_u16 g_nghz1_scr1_pals[{len(flat_scr1_pals)}];
extern const sn_u16 g_nghz1_spr_pals[{len(flat_spr_pals)}];
extern const sn_u16 g_sbz_spr_pals[{len(flat_sbz_spr_pals)}];
extern const sn_u16 g_cpz_spr_pals[{len(flat_cpz_spr_pals)}];
extern const sn_u16 g_nghz1_fg_meta_tid[{len(fg_meta_tid_u16)}];
extern const sn_u8  g_nghz1_rom_to_slot[{len(nghz1_rom_to_slot)}];
extern const sn_u16 g_nghz1_comp_map[{len(comp_map)}];

extern const sn_u16 g_nghz1_sonic_frame_start[{len(sonic_frame_start)}];
extern const sn_u8  g_nghz1_sonic_frame_count[{len(sonic_frame_count)}];
extern const sn_s8  g_nghz1_sonic_cell_dx[{len(sonic_cell_dx)}];
extern const sn_s8  g_nghz1_sonic_cell_dy[{len(sonic_cell_dy)}];
extern const sn_u8  g_nghz1_sonic_cell_pal[{len(sonic_cell_pal)}];
extern const sn_u16 g_nghz1_sonic_tiles[{len(sonic_tile_words)}];
extern const sn_u16 g_nghz1_ring_tiles[{len(ring_tile_words)}];
extern const sn_u16 g_nghz1_ring_spawn_x[{len(ring_x_u16)}];
extern const sn_u16 g_nghz1_ring_spawn_y[{len(ring_y_u16)}];

#endif /* NGHZ_ACT1_GFX_H */
""")

    with open(out_gen / "nghz_act1_gfx.c", "w", encoding="utf-8", newline="\n") as f:
        f.write("\n\n".join([
            '#include "nghz_act1_gfx.h"',
            format_c_array_u16("g_nghz1_rom_fg_tiles", flat_rom_fg_words),
            format_c_array_u16("g_nghz1_scr1_pals", flat_scr1_pals, 4),
            format_c_array_u16("g_nghz1_spr_pals", flat_spr_pals, 4),
            format_c_array_u16("g_sbz_spr_pals", flat_sbz_spr_pals, 4),
            format_c_array_u16("g_cpz_spr_pals", flat_cpz_spr_pals, 4),
            format_c_array_u16("g_nghz1_fg_meta_tid", fg_meta_tid_u16),
            format_c_array_u8("g_nghz1_rom_to_slot", nghz1_rom_to_slot),
            format_c_array_u16("g_nghz1_comp_map", comp_map),
            format_c_array_u16("g_nghz1_sonic_frame_start", sonic_frame_start),
            format_c_array_u8("g_nghz1_sonic_frame_count", sonic_frame_count),
            format_c_array_s8("g_nghz1_sonic_cell_dx", struct.pack(f"<{len(sonic_cell_dx)}b", *sonic_cell_dx)),
            format_c_array_s8("g_nghz1_sonic_cell_dy", struct.pack(f"<{len(sonic_cell_dy)}b", *sonic_cell_dy)),
            format_c_array_u8("g_nghz1_sonic_cell_pal", sonic_cell_pal),
            format_c_array_u16("g_nghz1_sonic_tiles", sonic_tile_words),
            format_c_array_u16("g_nghz1_ring_tiles", ring_tile_words),
            format_c_array_u16("g_nghz1_ring_spawn_x", ring_x_u16),
            format_c_array_u16("g_nghz1_ring_spawn_y", ring_y_u16),
        ]) + "\n")

    # 6b. Emit build/gen_assets/nghz_act1_entities.{h,c}
    ia_x_u16 = [e[0] for e in act1_ias]
    ia_y_u16 = [e[1] for e in act1_ias]
    ia_type_u8 = [e[2][0] for e in act1_ias]
    ia_d0_s8 = bytes([e[2][1] for e in act1_ias])
    ia_d1_s8 = bytes([e[2][2] for e in act1_ias])
    ia_d2_u8 = [e[2][3] for e in act1_ias]
    ia_d3_u8 = [e[2][4] for e in act1_ias]

    item_x_u16 = [e[0] for e in act1_items]
    item_y_u16 = [e[1] for e in act1_items]
    item_type_u8 = [e[2][0] for e in act1_items]

    en_x_u16 = [e[0] for e in act1_enems]
    en_y_u16 = [e[1] for e in act1_enems]
    en_type_u8 = [e[2][0] for e in act1_enems]
    en_d0_s8 = bytes([e[2][1] for e in act1_enems])
    en_d1_s8 = bytes([e[2][2] for e in act1_enems])
    en_d2_u8 = [e[2][3] for e in act1_enems]
    en_d3_u8 = [e[2][4] for e in act1_enems]

    with open(out_gen / "nghz_act1_entities.h", "w", encoding="utf-8", newline="\n") as f:
        f.write(f"""#ifndef NGHZ_ACT1_ENTITIES_H
#define NGHZ_ACT1_ENTITIES_H

/*
 * Generated by tools/extract_nghz_assets.py from canonical SonicN Retail v1.0.14.
 *   etcdata.bin      SHA-256: {sha_etc}
 *   action_char4.bin SHA-256: {sha_chr4}
 *   sonicn.app       SHA-256: {sha_app}
 * Do NOT edit by hand. Do NOT commit generated data to public Git.
 */
#include "../../src/core/sn_types.h"

#define NGHZ1_IA_COUNT          {len(act1_ias)}u
#define NGHZ1_ITEMBOX_COUNT     {len(act1_items)}u
#define NGHZ1_ENEMY_COUNT       {len(act1_enems)}u
#define NGHZ1_OBJ_SPR_COUNT     {len(obj_frames)}u

#define OBJ_SPR_SPRING_UP       0u
#define OBJ_SPR_SPRING_RIGHT    1u
#define OBJ_SPR_SPRING_DIAG     2u
#define OBJ_SPR_BOOSTER         3u
#define OBJ_SPR_SPIKES_UP       4u
#define OBJ_SPR_SPIKES_LEFT     5u
#define OBJ_SPR_CHECKPOINT      6u
#define OBJ_SPR_ITEMBOX         7u
#define OBJ_SPR_GOAL            8u
#define OBJ_SPR_KIKI            9u
#define OBJ_SPR_BUZZER          10u
#define OBJ_SPR_GAMIGAMI        11u
#define OBJ_SPR_RHINOTANK       12u
#define OBJ_SPR_KEROKERO        13u
#define OBJ_SPR_PROJ_BOMB       14u
#define OBJ_SPR_PROJ_STING      15u
#define OBJ_SPR_EXPLOSION       16u
#define OBJ_SPR_SHIELD          17u
#define OBJ_SPR_BOSS_BODY       18u
#define OBJ_SPR_BOSS_EGGMAN     19u
#define OBJ_SPR_BOSS_HAMMER     20u
#define OBJ_SPR_BOSS_SEG        21u
#define OBJ_SPR_BUZZER_1        22u
#define OBJ_SPR_GAMIGAMI_1      23u
#define OBJ_SPR_RHINOTANK_1     24u
#define OBJ_SPR_KEROKERO_1      25u
#define OBJ_SPR_PLATFORM        26u
#define OBJ_SPR_BOUNCE_BLOCK    27u
#define OBJ_SPR_CRUMBLE         28u
#define OBJ_SPR_TRAMPOLINE      29u
#define OBJ_SPR_KIKI_1          30u
#define OBJ_SPR_SPRING_UP_EXT   31u
#define OBJ_SPR_SPRING_RIGHT_EXT 32u
#define OBJ_SPR_SPRING_DIAG_EXT 33u
#define OBJ_SPR_CHECKPOINT_ON0  34u
#define OBJ_SPR_CHECKPOINT_ON1  35u
#define OBJ_SPR_GOAL_SPIN1      36u
#define OBJ_SPR_GOAL_SPIN2      37u
#define OBJ_SPR_BOOSTER_1       38u
#define OBJ_SPR_BOOSTER_2       39u
#define OBJ_SPR_TRAMPOLINE_1    40u
#define OBJ_SPR_EXPLOSION_1     41u
#define OBJ_SPR_EXPLOSION_2     42u
#define OBJ_SPR_EXPLOSION_3     43u
#define OBJ_SPR_GOAL_SONIC      44u
#define OBJ_SPR_ITEMBOX_SHIELD  45u
#define OBJ_SPR_ITEMBOX_SHOES   46u
#define OBJ_SPR_ITEMBOX_1UP     47u
#define OBJ_SPR_ROCK            48u
#define OBJ_SPR_BOUNCY_BAR      49u
#define OBJ_SPR_WATER_SPLASH    50u
#define OBJ_SPR_WATER_SPLASH1   51u
#define OBJ_SPR_WATER_ARCH      52u
#define OBJ_SPR_WATER_ARCH1     53u
#define OBJ_SPR_SHRUB_LEAF      54u
#define OBJ_SPR_PROJ_CLAW       55u
#define OBJ_SPR_EGGMOBILE       56u
#define OBJ_SPR_EGGMAN_SHOCK    57u
#define OBJ_SPR_CAPSULE         58u
#define OBJ_SPR_CAPSULE_OPEN    59u
#define OBJ_SPR_CAPSULE_BTN     60u
#define OBJ_SPR_SBZ_SENBON_0    61u
#define OBJ_SPR_SBZ_SENBON_1    62u
#define OBJ_SPR_SBZ_SENBON_SPK  63u
#define OBJ_SPR_SBZ_TENTOU_0    64u
#define OBJ_SPR_SBZ_TENTOU_1    65u
#define OBJ_SPR_SBZ_FIREBALL_0  66u
#define OBJ_SPR_SBZ_FIREBALL_1  67u
#define OBJ_SPR_SBZ_FIRE_SPARK  68u
#define OBJ_SPR_SBZ_MOLE_HATCH  69u
#define OBJ_SPR_SBZ_MOLE_UP     70u
#define OBJ_SPR_SBZ_PLATFORM    71u
#define OBJ_SPR_SBZ_CRUMBLE     72u
#define OBJ_SPR_SBZ_BOUNCE_BLK  73u
#define OBJ_SPR_SBZ_TRAMPOLINE  74u
#define OBJ_SPR_SBZ_HOOK_RAIL   75u
#define OBJ_SPR_SBZ_SWING_HOOK  76u
#define OBJ_SPR_SBZ_SEC_GATE    77u
#define OBJ_SPR_SBZ_STEAM_LID   78u
#define OBJ_SPR_SBZ_STEAM_JET   79u
#define OBJ_SPR_SBZ_CRANE_CLAW  80u
#define OBJ_SPR_SBZ_SPEC_SPRING 81u
#define OBJ_SPR_SBZ_PIPE_H      82u
#define OBJ_SPR_SBZ_PIPE_V      83u
#define OBJ_SPR_BOSS2_STAND     84u
#define OBJ_SPR_BOSS2_COIL      85u
#define OBJ_SPR_BOSS2_JUMP      86u
#define OBJ_SPR_BOSS2_NOSPR     87u
#define OBJ_SPR_BOSS2_EGGMAN    88u
#define OBJ_SPR_BOSS2_EGG_LAUGH 89u
#define OBJ_SPR_BOSS2_EGG_HURT  90u
#define OBJ_SPR_MAG_SHIELD      91u
#define OBJ_SPR_CPZ_HANABII_0   92u
#define OBJ_SPR_CPZ_HANABII_1   93u
#define OBJ_SPR_CPZ_HANABII_PRJ 94u
#define OBJ_SPR_CPZ_SLOT_0      95u
#define OBJ_SPR_CPZ_SLOT_1      96u
#define OBJ_SPR_CPZ_SLOT_PRJ    97u
#define OBJ_SPR_CPZ_PIERROT_0   98u
#define OBJ_SPR_CPZ_PIERROT_1   99u
#define OBJ_SPR_CPZ_BUMPER_HEX  100u
#define OBJ_SPR_CPZ_BUMPER_RND  101u
#define OBJ_SPR_CPZ_BUMPER_TH   102u
#define OBJ_SPR_CPZ_BUMPER_TV   103u
#define OBJ_SPR_CPZ_BUMPER_TB   104u
#define OBJ_SPR_CPZ_FLIPPER     105u
#define OBJ_SPR_CPZ_FLIPPER_UP  106u
#define OBJ_SPR_CPZ_FLIPPER_BLU 107u
#define OBJ_SPR_CPZ_BALLOON_R   108u
#define OBJ_SPR_CPZ_BALLOON_B   109u
#define OBJ_SPR_CPZ_BALLOON_Y   110u
#define OBJ_SPR_CPZ_BARREL      111u
#define OBJ_SPR_CPZ_PLAT_SQ     112u
#define OBJ_SPR_CPZ_PLAT_HORZ   113u
#define OBJ_SPR_CPZ_PLAT_SPK    114u
#define OBJ_SPR_CPZ_GATE_V      115u
#define OBJ_SPR_CPZ_GATE_H      116u
#define OBJ_SPR_CPZ_BOWL        117u
#define OBJ_SPR_CPZ_CAROUSEL    118u
#define OBJ_SPR_CPZ_SHIP        119u
#define OBJ_SPR_BOSS3_PIPE      120u
#define OBJ_SPR_BOSS3_MOBILE    121u
#define OBJ_SPR_BOSS3_EGGMAN    122u
#define OBJ_SPR_BOSS3_EGG_LAUGH 123u
#define OBJ_SPR_BOSS3_EGG_HURT  124u
#define OBJ_SPR_BOSS3_SPIKEBALL 125u
#define OBJ_SPR_CPZ_BOWL_1      126u
#define OBJ_SPR_BOSS3_PIPE_V    127u

extern const sn_u16 g_nghz1_ia_x[{len(ia_x_u16)}];
extern const sn_u16 g_nghz1_ia_y[{len(ia_y_u16)}];
extern const sn_u8  g_nghz1_ia_type[{len(ia_type_u8)}];
extern const sn_s8  g_nghz1_ia_d0[{len(ia_d0_s8)}];
extern const sn_s8  g_nghz1_ia_d1[{len(ia_d1_s8)}];
extern const sn_u8  g_nghz1_ia_d2[{len(ia_d2_u8)}];
extern const sn_u8  g_nghz1_ia_d3[{len(ia_d3_u8)}];

extern const sn_u16 g_nghz1_item_x[{len(item_x_u16)}];
extern const sn_u16 g_nghz1_item_y[{len(item_y_u16)}];
extern const sn_u8  g_nghz1_item_type[{len(item_type_u8)}];

extern const sn_u16 g_nghz1_enemy_x[{len(en_x_u16)}];
extern const sn_u16 g_nghz1_enemy_y[{len(en_y_u16)}];
extern const sn_u8  g_nghz1_enemy_type[{len(en_type_u8)}];
extern const sn_s8  g_nghz1_enemy_d0[{len(en_d0_s8)}];
extern const sn_s8  g_nghz1_enemy_d1[{len(en_d1_s8)}];
extern const sn_u8  g_nghz1_enemy_d2[{len(en_d2_u8)}];
extern const sn_u8  g_nghz1_enemy_d3[{len(en_d3_u8)}];

extern const sn_u16 g_nghz1_obj_frame_start[{len(obj_frame_start)}];
extern const sn_u8  g_nghz1_obj_frame_count[{len(obj_frame_count)}];
extern const sn_s8  g_nghz1_obj_cell_dx[{len(obj_cell_dx)}];
extern const sn_s8  g_nghz1_obj_cell_dy[{len(obj_cell_dy)}];
extern const sn_u8  g_nghz1_obj_cell_pal[{len(obj_cell_pal)}];
extern const sn_u16 g_nghz1_obj_tiles[{len(obj_tile_words)}];

#endif /* NGHZ_ACT1_ENTITIES_H */
""")

    with open(out_gen / "nghz_act1_entities.c", "w", encoding="utf-8", newline="\n") as f:
        f.write("\n\n".join([
            '#include "nghz_act1_entities.h"',
            format_c_array_u16("g_nghz1_ia_x", ia_x_u16),
            format_c_array_u16("g_nghz1_ia_y", ia_y_u16),
            format_c_array_u8("g_nghz1_ia_type", ia_type_u8),
            format_c_array_s8("g_nghz1_ia_d0", ia_d0_s8),
            format_c_array_s8("g_nghz1_ia_d1", ia_d1_s8),
            format_c_array_u8("g_nghz1_ia_d2", ia_d2_u8),
            format_c_array_u8("g_nghz1_ia_d3", ia_d3_u8),
            format_c_array_u16("g_nghz1_item_x", item_x_u16),
            format_c_array_u16("g_nghz1_item_y", item_y_u16),
            format_c_array_u8("g_nghz1_item_type", item_type_u8),
            format_c_array_u16("g_nghz1_enemy_x", en_x_u16),
            format_c_array_u16("g_nghz1_enemy_y", en_y_u16),
            format_c_array_u8("g_nghz1_enemy_type", en_type_u8),
            format_c_array_s8("g_nghz1_enemy_d0", en_d0_s8),
            format_c_array_s8("g_nghz1_enemy_d1", en_d1_s8),
            format_c_array_u8("g_nghz1_enemy_d2", en_d2_u8),
            format_c_array_u8("g_nghz1_enemy_d3", en_d3_u8),
            format_c_array_u16("g_nghz1_obj_frame_start", obj_frame_start),
            format_c_array_u8("g_nghz1_obj_frame_count", obj_frame_count),
            format_c_array_s8("g_nghz1_obj_cell_dx", struct.pack(f"<{len(obj_cell_dx)}b", *obj_cell_dx)),
            format_c_array_s8("g_nghz1_obj_cell_dy", struct.pack(f"<{len(obj_cell_dy)}b", *obj_cell_dy)),
            format_c_array_u8("g_nghz1_obj_cell_pal", obj_cell_pal),
            format_c_array_u16("g_nghz1_obj_tiles", obj_tile_words),
        ]) + "\n")

    # 6c. Emit build/gen_assets/nghz_act2_coll.{h,c}, nghz_act2_gfx.{h,c}, nghz_act2_entities.{h,c}
    with open(out_gen / "nghz_act2_coll.h", "w", encoding="utf-8", newline="\n") as f:
        f.write(f"""#ifndef NGHZ_ACT2_COLL_H
#define NGHZ_ACT2_COLL_H

/*
 * Generated by tools/extract_nghz_assets.py from canonical SonicN Retail v1.0.14.
 *   etcdata.bin SHA-256: {sha_etc}
 *   sonicn.app  SHA-256: {sha_app}
 * Do NOT edit by hand. Do NOT commit generated data to public Git.
 */
#include "../../src/core/sn_terrain.h"

#define NGHZ2_MAP_W_META  {ACT2_MAP_W_META}u
#define NGHZ2_MAP_H_META  {ACT2_MAP_H_META}u
#define NGHZ2_PX_WIDTH    {ACT2_PX_WIDTH}u
#define NGHZ2_PX_HEIGHT   {ACT2_PX_HEIGHT}u
#define NGHZ2_NUM_META    {a2_num_metatiles}u

extern const sn_s8  g_nghz2_height_map[{len(a2_coll_hmap)}];
extern const sn_u8  g_nghz2_tile_rot[{len(a2_coll_rot)}];
extern const sn_u16 g_nghz2_metatiles[{len(a2_metatiles_u16)}];
extern const sn_u8  g_nghz2_map_front[{len(a2_map_front)}];
extern const sn_u8  g_nghz2_map_back[{len(a2_map_back)}];
extern const sn_u16 g_nghz2_coll_flags[{len(a2_coll_flags_u16)}];
extern const SnCollisionMap g_nghz2_coll_map;

#endif /* NGHZ_ACT2_COLL_H */
""")

    with open(out_gen / "nghz_act2_coll.c", "w", encoding="utf-8", newline="\n") as f:
        f.write("\n\n".join([
            '#include "nghz_act2_coll.h"',
            format_c_array_s8("g_nghz2_height_map", a2_coll_hmap),
            format_c_array_u8("g_nghz2_tile_rot", a2_coll_rot),
            format_c_array_u16("g_nghz2_metatiles", a2_metatiles_u16),
            format_c_array_u8("g_nghz2_map_front", a2_map_front),
            format_c_array_u8("g_nghz2_map_back", a2_map_back),
            format_c_array_u16("g_nghz2_coll_flags", a2_coll_flags_u16),
            """const SnCollisionMap g_nghz2_coll_map = {
    g_nghz2_height_map,
    g_nghz2_tile_rot,
    g_nghz2_metatiles,
    g_nghz2_map_front,
    g_nghz2_map_back,
    g_nghz2_coll_flags,
    NGHZ2_MAP_W_META,
    NGHZ2_MAP_H_META,
    NGHZ2_PX_WIDTH,
    NGHZ2_PX_HEIGHT
};
""",
        ]))

    a2_flat_rom_fg_words = [w for tile in a2_rom_fg_pool.tiles for w in tile]
    a2_ring_x_u16 = [p[0] for p in a2_ring_coords]
    a2_ring_y_u16 = [p[1] for p in a2_ring_coords]
    with open(out_gen / "nghz_act2_gfx.h", "w", encoding="utf-8", newline="\n") as f:
        f.write(f"""#ifndef NGHZ_ACT2_GFX_H
#define NGHZ_ACT2_GFX_H

/*
 * Generated by tools/extract_nghz_assets.py (Act 2 lossless 2bpp ROM FG tile bank).
 * Do NOT edit by hand. Do NOT commit generated data to public Git.
 */
#include "../../src/core/sn_types.h"

#define NGHZ2_ROM_FG_TILE_COUNT {a2_rom_fg_tile_count}u
#define NGHZ2_COMP_META_COUNT   {len(a2_pair_list)}u
#define NGHZ2_RING_SPAWN_COUNT  {len(a2_ring_coords)}u

extern const sn_u16 g_nghz2_rom_fg_tiles[{len(a2_flat_rom_fg_words)}];
extern const sn_u16 g_nghz2_fg_meta_tid[{len(a2_fg_meta_tid_u16)}];
extern const sn_u8  g_nghz2_rom_to_slot[{len(nghz2_rom_to_slot)}];
extern const sn_u16 g_nghz2_comp_map[{len(a2_comp_map)}];
extern const sn_u16 g_nghz2_ring_spawn_x[{len(a2_ring_x_u16)}];
extern const sn_u16 g_nghz2_ring_spawn_y[{len(a2_ring_y_u16)}];

#endif /* NGHZ_ACT2_GFX_H */
""")

    with open(out_gen / "nghz_act2_gfx.c", "w", encoding="utf-8", newline="\n") as f:
        f.write("\n\n".join([
            '#include "nghz_act2_gfx.h"',
            format_c_array_u16("g_nghz2_rom_fg_tiles", a2_flat_rom_fg_words),
            format_c_array_u16("g_nghz2_fg_meta_tid", a2_fg_meta_tid_u16),
            format_c_array_u8("g_nghz2_rom_to_slot", nghz2_rom_to_slot),
            format_c_array_u16("g_nghz2_comp_map", a2_comp_map),
            format_c_array_u16("g_nghz2_ring_spawn_x", a2_ring_x_u16),
            format_c_array_u16("g_nghz2_ring_spawn_y", a2_ring_y_u16),
        ]) + "\n")

    a2_ia_x_u16 = [e[0] for e in act2_ias]
    a2_ia_y_u16 = [e[1] for e in act2_ias]
    a2_ia_type_u8 = [e[2][0] for e in act2_ias]
    a2_ia_d0_s8 = bytes([e[2][1] for e in act2_ias])
    a2_ia_d1_s8 = bytes([e[2][2] for e in act2_ias])
    a2_ia_d2_u8 = [e[2][3] for e in act2_ias]
    a2_ia_d3_u8 = [e[2][4] for e in act2_ias]

    a2_item_x_u16 = [e[0] for e in act2_items]
    a2_item_y_u16 = [e[1] for e in act2_items]
    a2_item_type_u8 = [e[2][0] for e in act2_items]

    a2_en_x_u16 = [e[0] for e in act2_enems]
    a2_en_y_u16 = [e[1] for e in act2_enems]
    a2_en_type_u8 = [e[2][0] for e in act2_enems]
    a2_en_d0_s8 = bytes([e[2][1] for e in act2_enems])
    a2_en_d1_s8 = bytes([e[2][2] for e in act2_enems])
    a2_en_d2_u8 = [e[2][3] for e in act2_enems]
    a2_en_d3_u8 = [e[2][4] for e in act2_enems]

    with open(out_gen / "nghz_act2_entities.h", "w", encoding="utf-8", newline="\n") as f:
        f.write(f"""#ifndef NGHZ_ACT2_ENTITIES_H
#define NGHZ_ACT2_ENTITIES_H

/*
 * Generated by tools/extract_nghz_assets.py from canonical SonicN Retail v1.0.14.
 * Do NOT edit by hand. Do NOT commit generated data to public Git.
 */
#include "../../src/core/sn_types.h"

#define NGHZ2_IA_COUNT          {len(act2_ias)}u
#define NGHZ2_ITEMBOX_COUNT     {len(act2_items)}u
#define NGHZ2_ENEMY_COUNT       {len(act2_enems)}u

extern const sn_u16 g_nghz2_ia_x[{len(a2_ia_x_u16)}];
extern const sn_u16 g_nghz2_ia_y[{len(a2_ia_y_u16)}];
extern const sn_u8  g_nghz2_ia_type[{len(a2_ia_type_u8)}];
extern const sn_s8  g_nghz2_ia_d0[{len(a2_ia_d0_s8)}];
extern const sn_s8  g_nghz2_ia_d1[{len(a2_ia_d1_s8)}];
extern const sn_u8  g_nghz2_ia_d2[{len(a2_ia_d2_u8)}];
extern const sn_u8  g_nghz2_ia_d3[{len(a2_ia_d3_u8)}];

extern const sn_u16 g_nghz2_item_x[{len(a2_item_x_u16)}];
extern const sn_u16 g_nghz2_item_y[{len(a2_item_y_u16)}];
extern const sn_u8  g_nghz2_item_type[{len(a2_item_type_u8)}];

extern const sn_u16 g_nghz2_enemy_x[{len(a2_en_x_u16)}];
extern const sn_u16 g_nghz2_enemy_y[{len(a2_en_y_u16)}];
extern const sn_u8  g_nghz2_enemy_type[{len(a2_en_type_u8)}];
extern const sn_s8  g_nghz2_enemy_d0[{len(a2_en_d0_s8)}];
extern const sn_s8  g_nghz2_enemy_d1[{len(a2_en_d1_s8)}];
extern const sn_u8  g_nghz2_enemy_d2[{len(a2_en_d2_u8)}];
extern const sn_u8  g_nghz2_enemy_d3[{len(a2_en_d3_u8)}];

#endif /* NGHZ_ACT2_ENTITIES_H */
""")

    with open(out_gen / "nghz_act2_entities.c", "w", encoding="utf-8", newline="\n") as f:
        f.write("\n\n".join([
            '#include "nghz_act2_entities.h"',
            format_c_array_u16("g_nghz2_ia_x", a2_ia_x_u16),
            format_c_array_u16("g_nghz2_ia_y", a2_ia_y_u16),
            format_c_array_u8("g_nghz2_ia_type", a2_ia_type_u8),
            format_c_array_s8("g_nghz2_ia_d0", a2_ia_d0_s8),
            format_c_array_s8("g_nghz2_ia_d1", a2_ia_d1_s8),
            format_c_array_u8("g_nghz2_ia_d2", a2_ia_d2_u8),
            format_c_array_u8("g_nghz2_ia_d3", a2_ia_d3_u8),
            format_c_array_u16("g_nghz2_item_x", a2_item_x_u16),
            format_c_array_u16("g_nghz2_item_y", a2_item_y_u16),
            format_c_array_u8("g_nghz2_item_type", a2_item_type_u8),
            format_c_array_u16("g_nghz2_enemy_x", a2_en_x_u16),
            format_c_array_u16("g_nghz2_enemy_y", a2_en_y_u16),
            format_c_array_u8("g_nghz2_enemy_type", a2_en_type_u8),
            format_c_array_s8("g_nghz2_enemy_d0", a2_en_d0_s8),
            format_c_array_s8("g_nghz2_enemy_d1", a2_en_d1_s8),
            format_c_array_u8("g_nghz2_enemy_d2", a2_en_d2_u8),
            format_c_array_u8("g_nghz2_enemy_d3", a2_en_d3_u8),
        ]) + "\n")

    # 7. Write audit manifest JSON
    manifest = {
        "mode": "option_a_solid_sky_dynamic_fg",
        "sources": {
            "sonicn.app":       sha_app,
            "etcdata.bin":      sha_etc,
            "action_char4.bin": sha_chr4,
        },
        "vram_budget": {
            "max_tiles": K2GE_MAX_TILES,
            "bg_tiles": 0,
            "fg_cache_slots": VRAM_FG_CACHE_SIZE,
            "peak_fg_tiles_on_160x152_screen": peak_screen_fg,
            "rom_fg_tiles_lossless": rom_fg_tile_count,
            "lossy_tile_merges": 0,
            "sonic_slot_size": 32,
            "sonic_peak_cells_per_frame": max_sonic_cells,
            "sonic_peak_per_scanline": max_sonic_per_scanline,
            "sonic_dust_px_pruned": total_specks_pruned,
            "obj_slot_tiles": VRAM_OBJ_SIZE,
            "ring_slot_tiles": 16,
            "hud_slot_tiles": 32,
        },
        "palettes": {
            "scr1_count": len(SCR1_MATERIAL_PALS),
            "scr2_count": 0,
            "spr_count": len(spr_pals),
            "backdrop_k2ge": f"0x{BG_SKY_BACKDROP_K2GE:04X}",
        },
        "sonic_frames": [
            {
                "name": fr["name"],
                "cells": len(fr["cells"]),
                "specks_pruned": fr["specks_pruned"],
                "bbox": fr["bbox"],
            }
            for fr in sonic_frames
        ],
    }
    with open(out_gen / "nghz_act1_manifest.json", "w", encoding="utf-8", newline="\n") as f:
        f.write(json.dumps(manifest, indent=2) + "\n")

    # 8. Render offline Option A K2GE native 160x152 previews
    def find_surface_y(wx: int, start_y: int = 280) -> int:
        for wy in range(start_y, PX_HEIGHT - 8):
            tx, ty = wx >> 3, wy >> 3
            mx, rx = divmod(tx, 12)
            my, ry = divmod(ty, 12)
            for layer_map in (map_back, map_front):
                mid = layer_map[my * MAP_W_META + mx]
                e = metatiles_u16[mid * 144 + ry * 12 + rx]
                tid = e & 0x3FF
                if tid < FG_STATIC_TILES:
                    col = (7 - (wx & 7)) if (e & 0x400) else (wx & 7)
                    h = struct.unpack_from("<b", coll_hmap, tid * 8 + col)[0] >> 4
                    if h == -8:
                        h = 8
                    if h != 0:
                        return wy
        return 440

    # Preview Sonic with extended lookahead framing (X = 48 on 160x152 screen -> 112px forward visibility!)
    y_spawn = find_surface_y(112, 280)
    cam_x0 = 112 - 48
    cam_y0 = max(0, y_spawn - 92)
    u0 = render_k2ge_preview(
        out_prev / "nghz_act1_spawn_160x152.png",
        cam_x0, cam_y0, BG_SKY_BACKDROP_K2GE, rom_fg_pool.tiles,
        SCR1_MATERIAL_PALS, spr_pals, fg_meta_tuples, comp_map,
        sonic_frames[0], 112 - cam_x0, (y_spawn - 16) - cam_y0,
        ring_frames[0], [(164 - cam_x0, y_spawn - 12 - cam_y0), (184 - cam_x0, y_spawn - 12 - cam_y0)],
    )

    y_hill = find_surface_y(680, 280)
    cam_x1 = 680 - 48
    cam_y1 = max(0, y_hill - 92)
    u1 = render_k2ge_preview(
        out_prev / "nghz_act1_run_160x152.png",
        cam_x1, cam_y1, BG_SKY_BACKDROP_K2GE, rom_fg_pool.tiles,
        SCR1_MATERIAL_PALS, spr_pals, fg_meta_tuples, comp_map,
        sonic_frames[5], 680 - cam_x1, (y_hill - 16) - cam_y1,
        ring_frames[1], [(736 - cam_x1, y_hill - 16 - cam_y1), (756 - cam_x1, y_hill - 24 - cam_y1)],
    )

    print(f"[extract] Previews rendered (spawn active FG tiles={u0}, run active FG tiles={u1})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
