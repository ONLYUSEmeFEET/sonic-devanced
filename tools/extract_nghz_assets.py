#!/usr/bin/env python3
"""
extract_nghz_assets.py - Script-extracted Neo Green Hill Zone Act 1 & Act 2
collision and K2GE 2bpp graphics pipeline for Sonic Devanced (NGPC).

Visual Architecture (Option A - Native 160x152 NGPC):
  - Backdrop (HW_PAL_BG): Derived from canonical etcdata.bin palette[0] via k2ge_palette_from_gba.py.
  - SCR1 (FG Terrain):    Lossless 2bpp flip-deduplicated tile ROM bank streamed on
                          scroll into a 255-slot K2GE VRAM cache (offline graph-colored).
                          Uses 16 algorithmically derived K2GE palettes from canonical
                          etcdata.bin @ 0x064340 (with DV-007 overrides JSON).
  - SPR (Characters):     Dual-layer 6-color Sonic (69 frames) with detached dust pruned,
                          4-frame Gold Ring sprites, and retail OAM object/badnik/boss/shield
                          sprites with algorithmically derived K2GE sprite palettes.

Inputs (verified against manifests/canonical_sonicn_v1.0.14.sha256):
  - reference/sonicn/retail_v1.0.14/system/apps/sonicn/sonicn.app
  - reference/sonicn/retail_v1.0.14/system/apps/sonicn/etcdata.bin
  - reference/sonicn/retail_v1.0.14/system/apps/sonicn/action_char4.bin

Outputs (generated locally under build/, never committed to public Git):
  - build/gen_assets/nghz_act{1,2}_{coll,gfx,entities}.{h,c}
  - build/gen_assets/nghz_act1_manifest.json (budget & provenance audit)
  - build/ngpc_preview/*.png                 (offline K2GE 160x152 previews)
"""

from __future__ import annotations

import hashlib
import io
import json
import pathlib
import struct
import sys
import zipfile
from collections import Counter
from typing import Dict, List, Sequence, Tuple

from PIL import Image

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
if str(REPO_ROOT / "tools") not in sys.path:
    sys.path.insert(0, str(REPO_ROOT / "tools"))

import k2ge_art_standard as kstd
import k2ge_palette_from_gba as kpal
import provenance
from k2ge_slot_color import color_fg_slots, pack_fg_meta_word


def load_canonical_manifest(repo: pathlib.Path) -> Dict[str, str]:
    entries, _ = provenance.load_manifest("sonicn")
    return entries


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


def verify_and_load(retail_root: pathlib.Path, rel_path: str, manifest: Dict[str, str]) -> Tuple[bytes, str]:
    p = retail_root / rel_path
    return provenance.verify_and_read(p, "sonicn")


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


bgr555_to_k2ge = kstd.bgr555_to_k2ge
k2ge_to_rgb8 = kstd.k2ge_to_rgb8
k2ge_dist2 = kstd.k2ge_dist2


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
    anchor_xy: Optional[Tuple[int, int]] = None,
) -> Dict:
    """
    Split a decoded 4bpp Sonic pixel grid into K2GE Dual-Layer 6-Color sprites:
      - Layer A (PAL_SPR 0): Navy/Outline (idx 1), Sonic Blue (idx 2), White gloves/eyes (idx 3)
      - Layer B (PAL_SPR 1): Dark brown/shadow (idx 1), Peach skin (idx 2), Red shoe (idx 3)
    Prunes disconnected <= 3px speed-blur dust specks and anchors feet at y = +14 px
    (or y = +9 px for off_y=9 roll/spindash frames, x = +14 px for 90-degree CCW wall-run frames).
    """
    pal_a = (0, sonic_pal12[4], sonic_pal12[3], sonic_pal12[13])
    pal_b = (0, sonic_pal12[8], sonic_pal12[9], sonic_pal12[11])

    layer_a_map = {
        1: 3, 2: 1, 3: 2, 4: 1, 5: 2, 12: 1, 13: 3, 14: 1, 15: 2,
    }
    layer_b_map = {
        6: 2, 7: 2, 8: 1, 9: 2, 10: 3, 11: 3,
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
    if anchor_xy is not None:
        anchor_x, anchor_y = anchor_xy
    elif anchor_mode == "wall_right":
        anchor_x = (max_x + 1) - 15
        anchor_y = (min_y + max_y + 1) // 2
    elif anchor_mode == "floor_roll":
        anchor_x = (min_x + max_x + 1) // 2
        anchor_y = (max_y + 1) - 10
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


def extract_dual_layer_supersonic_grid(
    grid: List[List[int]],
    ss_pal12: Sequence[int],
    anchor_mode: str = "center",
    use_normal_sonic_map: bool = False,
) -> Dict:
    """
    Split a decoded 4bpp Super Sonic pixel grid into K2GE Dual-Layer 6-Color sprites:
      - Layer A (PAL_SPR 0): Dark Amber outline (idx 1), Super Sonic Gold (idx 2), White/Light Gold (idx 3)
      - Layer B (PAL_SPR 1): Dark brown/shadow (idx 1), Peach skin (idx 2), Red shoe (idx 3)
    Super Sonic's retail OAM palette (pal_id=11) maps 2/3/7 to gold, 6 to bright pale gold,
    4/12/14 to dark amber/grey outline, and 8/9/10/11 identically to normal Sonic's Layer B.
    """
    pal_a = (0, ss_pal12[12], ss_pal12[3], ss_pal12[13])
    pal_b = (0, ss_pal12[8], ss_pal12[9], ss_pal12[11])

    if use_normal_sonic_map:
        layer_a_map = {
            1: 3, 2: 1, 3: 2, 4: 1, 5: 2, 12: 1, 13: 3, 14: 1, 15: 2,
        }
        layer_b_map = {
            6: 2, 7: 2, 8: 1, 9: 2, 10: 1, 11: 3,
        }
    else:
        layer_a_map = {
            1: 3, 2: 2, 3: 2, 4: 1, 5: 1, 6: 3, 7: 2, 12: 1, 13: 3, 14: 1, 15: 2,
        }
        layer_b_map = {
            8: 1, 9: 2, 10: 3, 11: 3,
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
    if anchor_mode == "floor":
        anchor_x = (min_x + max_x + 1) // 2
        anchor_y = (max_y + 1) - 15
    else:
        anchor_x = (min_x + max_x + 1) // 2
        anchor_y = (min_y + max_y + 1) // 2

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
    anchor_mode: str = "floor",
) -> Dict:
    grid = decode_sprite_frame_4bpp(chr4, off, w, h)
    return extract_dual_layer_sonic_grid(grid, sonic_pal12, anchor_mode=anchor_mode)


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
    return_origin: bool = False,
    apply_frame_flip: bool = False,
):
    """
    Assemble a retail SonicN GBA OAM sprite frame directly from canonical sonicn.app
    (gRefSpriteTables) and action_char4.bin. Returns (4bpp pixel grid, 16-entry K2GE palette)
    or (grid, palette, ox, oy) when return_origin=True.
    """
    def rd_va(va: int, fmt: str):
        return struct.unpack_from(fmt, app, code_off + (va - 0x10000000))

    vtab_va = rd_va(VA_SPR_ANIMS + aid * 4, "<I")[0]
    scr_va = rd_va(vtab_va + variant * 4, "<I")[0]
    cmds = rd_va(scr_va, "<512I")
    tile_idx = 0
    pal_id = 0
    frames = []
    i = 0
    while i < 504:
        c = cmds[i]
        if c == 0xFFFFFFFF:
            tile_idx = cmds[i + 1]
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
    t_idx, p_id, oam_fi = frames[min(frame_idx, len(frames) - 1)]

    dim_tab_va = rd_va(VA_SPR_DIMS + aid * 4, "<I")[0]
    # Canonical SpriteOffset entry is 12 bytes: (u8 flip, u8 oam_idx, u16 num_sub, u16 w, u16 h, s16 ox, s16 oy)
    oam_idx_f, num_sub, w, h, spr_ox, spr_oy = rd_va(dim_tab_va + oam_fi * 12, "<4H2h")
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

    if apply_frame_flip:
        frame_flip = oam_idx_f & 0xFF
        if frame_flip & 1:
            grid = [row[::-1] for row in grid]
        if frame_flip & 2:
            grid = grid[::-1]

    pal_raw = rd_va(VA_SPR_PALS + p_id * 32, "<16H")
    pal16_k2ge = [bgr555_to_k2ge(c) for c in pal_raw]
    if return_origin:
        assert frame_idx < len(frames), f"aid {aid} v{variant} frame_idx {frame_idx} >= {len(frames)}"
        return grid, pal16_k2ge, spr_ox, spr_oy
    return grid, pal16_k2ge


def decode_sonicn_oam_sprite_8bpp(
    app: bytes,
    code_off: int,
    chr8: bytes,
    aid: int,
    variant: int = 0,
    frame_idx: int = 0,
    apply_frame_flip: bool = False,
) -> Tuple[List[List[int]], List[int]]:
    """
    Assemble a retail SonicN 8bpp GBA OAM/BG sprite frame (e.g. aid 666 Super Egg Robo torso)
    directly from canonical sonicn.app and action_char8.bin. Pixel low-nibble maps into the
    16-color sprite palette referenced by the animation command stream.
    """
    def rd_va(va: int, fmt: str):
        return struct.unpack_from(fmt, app, code_off + (va - 0x10000000))

    vtab_va = rd_va(VA_SPR_ANIMS + aid * 4, "<I")[0]
    scr_va = rd_va(vtab_va + variant * 4, "<I")[0]
    cmds = rd_va(scr_va, "<512I")
    tile_idx = 0
    pal_id = 0
    frames = []
    i = 0
    while i < 504:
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
    t_idx, p_id, oam_fi = frames[min(frame_idx, len(frames) - 1)]

    dim_tab_va = rd_va(VA_SPR_DIMS + aid * 4, "<I")[0]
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
                toff = ti * 64
                for r in range(8):
                    for c in range(8):
                        ci = chr8[toff + r * 8 + c]
                        if ci != 0 and (ci & 0xF) != 0:
                            lx = tx * 8 + c
                            ly = ty * 8 + r
                            if hflip:
                                lx = sw - 1 - lx
                            if vflip:
                                ly = sh - 1 - ly
                            gx, gy = ox + lx, oy + ly
                            if 0 <= gx < w and 0 <= gy < h:
                                grid[gy][gx] = ci & 0xF

    if apply_frame_flip:
        frame_flip = oam_idx_f & 0xFF
        if frame_flip & 1:
            grid = [row[::-1] for row in grid]
        if frame_flip & 2:
            grid = grid[::-1]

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

    col_map = {0: 0}
    for ci in range(1, 16):
        best_i, _ = kstd.nearest_k2ge_index(src_pal12[ci], dst_pal4)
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


def composite_itembox_1up_char(
    shell_grid: List[List[int]],
    shell_pal12: Sequence[int],
    icon_grid: List[List[int]],
    icon_pal12: Sequence[int],
    char_pal_a: Tuple[int, int, int, int],
    char_pal_b: Tuple[int, int, int, int],
    shell_pal4: Tuple[int, int, int, int],
    char_name: str,
    shell_pal_slot: int = 5,
    dst_w: int = 24,
    dst_h: int = 24,
) -> Dict:
    """
    Composite a retail SonicN 706 character 1-UP head (v0 Sonic, v1 Tails, v2 Knuckles,
    v3 Amy) in dual-layer active-character PAL 0 + PAL 1 inside the retail 705 steel-blue
    ItemBox shell (PAL 5, outer 8 cells with transparent center screen).
    """
    sh = downsample_grid_nearest(shell_grid, dst_w, dst_h)
    ic_w = min(14, dst_w - 8)
    ic_h = min(14, dst_h - 8)
    ic = downsample_grid_nearest(icon_grid, ic_w, ic_h)
    ox = (dst_w - ic_w) // 2
    oy = (dst_h - ic_h) // 2
    ax = dst_w // 2
    ay = dst_h

    def best_in_pal(c12: int, pal4: Sequence[int]) -> Tuple[int, int]:
        sr, sg, sb = k2ge_to_rgb8(c12)
        bi, bd = 1, 10**9
        for di in (1, 2, 3):
            pr, pg, pb = k2ge_to_rgb8(pal4[di])
            d = (sr - pr) ** 2 + (sg - pg) ** 2 + (sb - pb) ** 2
            if d < bd:
                bd = d
                bi = di
        return bi, bd

    g_sh = [[0] * dst_w for _ in range(dst_h)]
    g_a = [[0] * dst_w for _ in range(dst_h)]
    g_b = [[0] * dst_w for _ in range(dst_h)]

    for y in range(dst_h):
        for x in range(dst_w):
            ix, iy = x - ox, y - oy
            if 0 <= ix < ic_w and 0 <= iy < ic_h and ic[iy][ix] != 0:
                ci_raw = ic[iy][ix]
                c12 = icon_pal12[ci_raw]
                if char_name == "amy":
                    if ci_raw in (4, 5, 12):
                        g_a[y][x] = 1  # dark hair shadow, eyes, outline -> black (PAL 0)
                        continue
                    if ci_raw in (2, 3):
                        g_a[y][x] = 2  # pink hair -> pink (PAL 0)
                        continue
                    if ci_raw in (10, 11):
                        g_b[y][x] = 2  # red headband -> red (PAL 1)
                        continue
                    if ci_raw in (8, 9, 14):
                        g_b[y][x] = 1  # peach face -> peach (PAL 1)
                        continue
                ia, da = best_in_pal(c12, char_pal_a)
                ib, db = best_in_pal(c12, char_pal_b)
                if db + 400 < da:
                    g_b[y][x] = ib
                else:
                    g_a[y][x] = ia
            else:
                sv = sh[y][x]
                if sv != 0:
                    g_sh[y][x] = best_in_pal(shell_pal12[sv], shell_pal4)[0]

    def pack_tight(grid: List[List[int]], pal_slot: int) -> List[Dict]:
        ys = [yy for yy in range(dst_h) for xx in range(dst_w) if grid[yy][xx] != 0]
        if not ys:
            return []
        xs = [xx for yy in range(dst_h) for xx in range(dst_w) if grid[yy][xx] != 0]
        x0, x1 = min(xs), max(xs)
        y0, y1 = min(ys), max(ys)
        out_cells: List[Dict] = []
        for ty in range(y0, y1 + 1, 8):
            for tx in range(x0, x1 + 1, 8):
                idx = [0] * 64
                nz = False
                for r in range(8):
                    gy = ty + r
                    if gy >= dst_h:
                        continue
                    for c in range(8):
                        gx = tx + c
                        if gx >= dst_w:
                            continue
                        v = grid[gy][gx]
                        if v != 0:
                            idx[r * 8 + c] = v
                            nz = True
                if nz:
                    out_cells.append({
                        "dx": tx - ax,
                        "dy": ty - ay,
                        "pal": pal_slot,
                        "words": encode_k2ge_tile(idx),
                    })
        return out_cells

    # K2GE draws lower OAM indices in front: PAL 1 accent -> PAL 0 head -> PAL 5 shell
    cells: List[Dict] = []
    cells.extend(pack_tight(g_b, 1))
    cells.extend(pack_tight(g_a, 0))
    for ty in range(0, dst_h, 8):
        for tx in range(0, dst_w, 8):
            idx = [g_sh[ty + r][tx + c] for r in range(8) for c in range(8)]
            if any(idx):
                cells.append({
                    "dx": tx - ax,
                    "dy": ty - ay,
                    "pal": shell_pal_slot,
                    "words": encode_k2ge_tile(idx),
                })
    return {"cells": cells, "pal": shell_pal_slot}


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

    def best_idx(c12: int) -> int:
        bi, _ = kstd.nearest_k2ge_index(c12, dst_pal4)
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


def composite_itembox_1up_char(
    shell_grid: List[List[int]],
    shell_pal12: Sequence[int],
    icon_grid: List[List[int]],
    icon_pal12: Sequence[int],
    char_pal_a: Tuple[int, int, int, int],
    char_pal_b: Tuple[int, int, int, int],
    shell_pal4: Tuple[int, int, int, int],
    char_name: str,
    shell_pal_slot: int = 5,
    dst_w: int = 24,
    dst_h: int = 24,
) -> Dict:
    """
    Composite a retail SonicN 706 character 1-UP head (v0 Sonic, v1 Tails, v2 Knuckles,
    v3 Amy) in dual-layer active-character PAL 0 + PAL 1 inside the retail 705 steel-blue
    ItemBox shell (PAL 5, outer 8 cells with transparent center screen).
    """
    sh = downsample_grid_nearest(shell_grid, dst_w, dst_h)
    ic_w = min(14, dst_w - 8)
    ic_h = min(14, dst_h - 8)
    ic = downsample_grid_nearest(icon_grid, ic_w, ic_h)
    ox = (dst_w - ic_w) // 2
    oy = (dst_h - ic_h) // 2
    ax = dst_w // 2
    ay = dst_h

    def best_in_pal(c12: int, pal4: Sequence[int]) -> Tuple[int, int]:
        sr, sg, sb = k2ge_to_rgb8(c12)
        bi, bd = 1, 10**9
        for di in (1, 2, 3):
            pr, pg, pb = k2ge_to_rgb8(pal4[di])
            d = (sr - pr) ** 2 + (sg - pg) ** 2 + (sb - pb) ** 2
            if d < bd:
                bd = d
                bi = di
        return bi, bd

    g_sh = [[0] * dst_w for _ in range(dst_h)]
    g_a = [[0] * dst_w for _ in range(dst_h)]
    g_b = [[0] * dst_w for _ in range(dst_h)]

    for y in range(dst_h):
        for x in range(dst_w):
            ix, iy = x - ox, y - oy
            if 0 <= ix < ic_w and 0 <= iy < ic_h and ic[iy][ix] != 0:
                ci_raw = ic[iy][ix]
                c12 = icon_pal12[ci_raw]
                if char_name == "amy":
                    if ci_raw in (4, 5, 12):
                        g_a[y][x] = 1  # dark hair shadow, eyes, outline -> black (PAL 0)
                        continue
                    if ci_raw in (2, 3):
                        g_a[y][x] = 2  # pink hair -> pink (PAL 0)
                        continue
                    if ci_raw in (10, 11):
                        g_b[y][x] = 2  # red headband -> red (PAL 1)
                        continue
                    if ci_raw in (8, 9, 14):
                        g_b[y][x] = 1  # peach face -> peach (PAL 1)
                        continue
                ia, da = best_in_pal(c12, char_pal_a)
                ib, db = best_in_pal(c12, char_pal_b)
                if db + 400 < da:
                    g_b[y][x] = ib
                else:
                    g_a[y][x] = ia
            else:
                sv = sh[y][x]
                if sv != 0:
                    g_sh[y][x] = best_in_pal(shell_pal12[sv], shell_pal4)[0]

    def pack_tight(grid: List[List[int]], pal_slot: int) -> List[Dict]:
        ys = [yy for yy in range(dst_h) for xx in range(dst_w) if grid[yy][xx] != 0]
        if not ys:
            return []
        xs = [xx for yy in range(dst_h) for xx in range(dst_w) if grid[yy][xx] != 0]
        x0, x1 = min(xs), max(xs)
        y0, y1 = min(ys), max(ys)
        out_cells: List[Dict] = []
        for ty in range(y0, y1 + 1, 8):
            for tx in range(x0, x1 + 1, 8):
                idx = [0] * 64
                nz = False
                for r in range(8):
                    gy = ty + r
                    if gy >= dst_h:
                        continue
                    for c in range(8):
                        gx = tx + c
                        if gx >= dst_w:
                            continue
                        v = grid[gy][gx]
                        if v != 0:
                            idx[r * 8 + c] = v
                            nz = True
                if nz:
                    out_cells.append({
                        "dx": tx - ax,
                        "dy": ty - ay,
                        "pal": pal_slot,
                        "words": encode_k2ge_tile(idx),
                    })
        return out_cells

    # K2GE draws lower OAM indices in front: PAL 1 accent -> PAL 0 head -> PAL 5 shell
    cells: List[Dict] = []
    cells.extend(pack_tight(g_b, 1))
    cells.extend(pack_tight(g_a, 0))
    for ty in range(0, dst_h, 8):
        for tx in range(0, dst_w, 8):
            idx = [g_sh[ty + r][tx + c] for r in range(8) for c in range(8)]
            if any(idx):
                cells.append({
                    "dx": tx - ax,
                    "dy": ty - ay,
                    "pal": shell_pal_slot,
                    "words": encode_k2ge_tile(idx),
                })
    return {"cells": cells, "pal": shell_pal_slot}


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


def downsample_grid_clean(
    grid: List[List[int]],
    src_pal12: Sequence[int],
    dst_w: int,
    dst_h: int,
    dark_thresh: int = 260,
    dark_ratio: float = 0.30,
    op_thresh: float = 0.38,
) -> List[List[int]]:
    """Area-box downsampler with dark-outline preservation via k2ge_art_standard (2:4:3)."""
    dark_luma = max(0, (dark_thresh * 135 + 750) // 1500)
    return kstd.downsample_indexed_grid_outline_preserving(
        grid,
        src_pal12,
        dst_w,
        dst_h,
        crop_tight=True,
        dark_luma_thresh=dark_luma,
        dark_ratio=dark_ratio,
        op_thresh=op_thresh,
    )


def extract_sonic_life_icon_5tiles(zf: zipfile.ZipFile) -> List[int]:
    """
    Extract Sonic's 16x16 dual-palette HUD life icon from
    sa2-main/graphics/sa1/ui/icon_lives/Sonic.png into the exact 5-tile layout
    at VRAM 459..463 used by _ngpc_emit_hud_oam:
      - Tiles 0..3 (PAL 0): 16x16 cobalt quills, navy outline, white eyes + inner ear
      - Tile 4     (PAL 1): 8x8 overlay at (x=+6, y=+8) for peach muzzle/cheek + brown chin shade
    Flipped horizontally to face right (matching Tails/Knuckles/Amy life icons).
    """
    im = Image.open(io.BytesIO(zf.read("sa2-main/graphics/sa1/ui/icon_lives/Sonic.png")))
    px = im.load()
    grid = [[px[15 - x, y] for x in range(16)] for y in range(16)]

    la_map = {2: 2, 3: 2, 4: 1, 5: 1, 12: 1, 13: 3}
    lb_map = {6: 2, 8: 1, 9: 2}

    words: List[int] = []
    for ty in (0, 8):
        for tx in (0, 8):
            idx64 = [0] * 64
            for r in range(8):
                gy = ty + r
                for c in range(8):
                    gx = tx + c
                    p = grid[gy][gx]
                    if 6 <= gx < 14 and 8 <= gy < 16 and p in lb_map:
                        continue
                    if p in la_map:
                        idx64[r * 8 + c] = la_map[p]
                    elif p in (6, 9):
                        idx64[r * 8 + c] = 3
            words.extend(encode_k2ge_tile(idx64))

    ov_idx64 = [0] * 64
    for r in range(8):
        gy = 8 + r
        for c in range(8):
            gx = 6 + c
            p = grid[gy][gx]
            if p in lb_map:
                ov_idx64[r * 8 + c] = lb_map[p]
    words.extend(encode_k2ge_tile(ov_idx64))
    assert len(words) == 40
    return words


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


# DV-001: Retail SA1 IA__SPECIAL_SPRING (ID 102) coordinates are restored across
# Z1A1, Z2A2, Z3A1, Z4A1, Z4A2, Z5A2, and Z6A2 as direct collectible Hidden Chaos Emeralds.
DV001_REMOVED_IA_IDS = ()


def filter_dv001_interactables(ias):
    """Preserve all retail SA1 interactables including IA 102 Hidden Chaos Emeralds (DV-001).

    Returns (kept_ias, removed_records, provenance_notes).
    """
    kept = []
    removed = []
    emeralds = []
    for e in ias:
        ia_id = int(e[2][0])
        if ia_id in DV001_REMOVED_IA_IDS:
            removed.append({"ia_id": ia_id, "x": int(e[0]), "y": int(e[1])})
        else:
            kept.append(e)
            if ia_id == 102:
                emeralds.append({"ia_id": ia_id, "x": int(e[0]), "y": int(e[1])})
    if emeralds:
        pos_list = ", ".join(f"IA {r['ia_id']} @ ({r['x']},{r['y']})" for r in emeralds)
        notes = [f"DV-001 hidden Chaos Emerald placements ({len(emeralds)}): {pos_list}"]
    else:
        notes = ["DV-001 hidden Chaos Emerald placements (0): none in act"]
    return kept, removed, notes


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
    chr8, sha_chr8 = verify_and_load(retail_root, "system/apps/sonicn/action_char8.bin", canon)
    app_code_off = struct.unpack_from("<I", app, 25 * 4)[0]
    print("[extract] Canonical SHA-256 verified (sonicn.app, etcdata.bin, action_char4.bin, action_char8.bin)")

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
    act1_ias, act1_removed_ias, act1_ent_notes = filter_dv001_interactables(act1_ias)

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

    # Collect composite FG tile RGB cells across Act 1 & Act 2 first so SCR1 palettes
    # are derived algorithmically from the full zone's retail BGR555 tile pixel data.
    a1_cid_weights = Counter(comp_map)
    a1_comp_cells: List[Tuple[int, ...]] = []
    zone_tile_weights: Dict[Tuple[int, ...], int] = {}
    floor_props_stripped = 0
    for cid, (mf_id, mb_id) in enumerate(pair_list):
        cw = a1_cid_weights[cid]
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
                comb = rb
                floor_props_stripped += 1
            else:
                comb = tuple(rf[k] if rf[k] >= 0 else rb[k] for k in range(64))
            a1_comp_cells.append(comb)
            if comb != empty_rgb:
                zone_tile_weights[comb] = zone_tile_weights.get(comb, 0) + cw

    # 3b. Also decompress & collect NGHZ Act 2 FG terrain cells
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
    act2_ias, act2_removed_ias, act2_ent_notes = filter_dv001_interactables(act2_ias)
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

    a2_cid_weights = Counter(a2_comp_map)
    a2_comp_cells: List[Tuple[int, ...]] = []
    a2_props_stripped = 0
    for cid, (mf_id, mb_id) in enumerate(a2_pair_list):
        cw = a2_cid_weights[cid]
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
            a2_comp_cells.append(comb)
            if comb != empty_rgb:
                zone_tile_weights[comb] = zone_tile_weights.get(comb, 0) + cw

    # Algorithmic K2GE SCR1 palette derivation + backdrop from retail etcdata.bin BGR555
    bg_backdrop_k2ge = kpal.derive_backdrop_k2ge(pal256_k2ge, "nghz")
    nghz_scr1_pals, nghz_scr1_meta = kpal.build_scr1_palettes_from_tiles(
        list(zone_tile_weights.items()), pal256_k2ge, "nghz"
    )
    print(
        f"[extract] NGHZ SCR1 palettes derived: {nghz_scr1_meta['algo_slots']} algo, "
        f"{len(nghz_scr1_meta['overridden_slots'])} overrides, backdrop=0x{bg_backdrop_k2ge:04X}, "
        f"hash={nghz_scr1_meta['palette_hash16']}"
    )

    rom_fg_pool = TilePool()
    rgb_to_rom_entry: Dict[Tuple[int, ...], Tuple[int, int, int, int]] = {}
    fg_meta_tuples: List[Tuple[int, int, int, int]] = []
    for comb in a1_comp_cells:
        if comb == empty_rgb:
            fg_meta_tuples.append((0, 0, 0, 0))
        else:
            if comb not in rgb_to_rom_entry:
                kpal_i, idx64 = quantize_tile_to_best_pal(comb, nghz_scr1_pals)
                rtid, hf, vf = rom_fg_pool.add_or_find(idx64)
                rgb_to_rom_entry[comb] = (rtid, kpal_i, hf, vf)
            fg_meta_tuples.append(rgb_to_rom_entry[comb])

    a2_rom_fg_pool = TilePool()
    a2_rgb_to_rom_entry: Dict[Tuple[int, ...], Tuple[int, int, int, int]] = {}
    a2_fg_meta_tuples: List[Tuple[int, int, int, int]] = []
    for comb in a2_comp_cells:
        if comb == empty_rgb:
            a2_fg_meta_tuples.append((0, 0, 0, 0))
        else:
            if comb not in a2_rgb_to_rom_entry:
                kpal_i, idx64 = quantize_tile_to_best_pal(comb, nghz_scr1_pals)
                rtid, hf, vf = a2_rom_fg_pool.add_or_find(idx64)
                a2_rgb_to_rom_entry[comb] = (rtid, kpal_i, hf, vf)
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
        s_anchor = "floor_roll" if name.startswith("spin_") else "floor"
        fr = extract_dual_layer_sonic_frame(chr4, off, sw, sh, sonic_pal12, anchor_mode=s_anchor)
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
        ("air_fall_0",   10,  2, 0),  # 52: SA1 CHARSTATE_19 air fall 0
        ("air_fall_1",   10,  2, 1),  # 53: SA1 CHARSTATE_19 air fall 1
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
        ("victory_0",    22,  0, 7),  # 64: authentic SA1 peace-sign victory hold (grin)
        ("victory_1",    22,  0, 9),  # 65: authentic SA1 peace-sign victory hold (wink)
        ("death",        21,  0, 0),  # 66: death shock
        ("hang_0",       38,  0, 0),  # 67: retail CHARSTATE_38 arms-up hang 0 (Hook Rail / Swing / Crane)
        ("hang_1",       43,  0, 0),  # 68: retail arms-up hang sway 1
    ]
    for name, aid, var, fi in extra_sonic_spec:
        sgrid, _spal = decode_sonicn_oam_sprite(app, app_code_off, chr4, aid, var, fi)
        s_anchor = "floor_roll" if name.startswith("spindash_") else "floor"
        fr = extract_dual_layer_sonic_grid(sgrid, sonic_pal12, anchor_mode=s_anchor)
        fr["name"] = name
        sonic_frames.append(fr)
        total_specks_pruned += fr["specks_pruned"]
        if len(fr["cells"]) > max_sonic_cells:
            max_sonic_cells = len(fr["cells"])
        for scan_y in range(-64, 64):
            cnt = sum(1 for c in fr["cells"] if c["dy"] <= scan_y < c["dy"] + 8)
            if cnt > max_sonic_per_scanline:
                max_sonic_per_scanline = cnt

    # Super Sonic dual-layer golden frames (indices 69..79) from canonical sonicn.app OAM tables.
    # Retail SA1_ANIM_SUPER_SONIC_MOVE (399 v0/v1/v2) uses pal_id=11; SA1_ANIM_SUPER_SONIC_TRANSFORM (398 v0)
    # uses normal Sonic index layout mapped onto Super Sonic's golden PAL 0 + PAL 1.
    _ss_ref_grid, ss_pal12 = decode_sonicn_oam_sprite(app, app_code_off, chr4, 399, 0, 0)
    supersonic_spec = [
        ("super_fly_0",   399, 0, 0, "center", False,  0,  0),  # 69: Super Sonic fly idle 0
        ("super_fly_1",   399, 0, 1, "center", False,  0,  0),  # 70: Super Sonic fly idle 1
        ("super_fly_2",   399, 0, 2, "center", False,  0,  0),  # 71: Super Sonic fly idle 2
        ("super_fly_3",   399, 0, 3, "center", False,  0,  0),  # 72: Super Sonic fly idle 3
        ("super_fast_0",  399, 1, 0, "center", False,  0,  0),  # 73: Super Sonic boost/fast 0
        ("super_fast_1",  399, 1, 1, "center", False,  0,  0),  # 74: Super Sonic boost/fast 1
        ("super_fast_2",  399, 1, 2, "center", False,  0,  0),  # 75: Super Sonic boost/fast 2
        ("super_fast_3",  399, 1, 3, "center", False,  0,  0),  # 76: Super Sonic boost/fast 3
        ("super_hurt",    399, 2, 0, "center", False, 30, 32),  # 77: Super Sonic hurt recoil (36x38 -> 30x32, <= 31 cells)
        ("super_trans_0", 398, 0, 6, "center", True,   0,  0),  # 78: Super Sonic transform/victory 0
        ("super_trans_1", 398, 0, 7, "center", True,   0,  0),  # 79: Super Sonic transform/victory 1
    ]
    supersonic_frames = []
    for name, aid, var, fi, anchor, use_norm_map, dw, dh in supersonic_spec:
        sgrid, _spal = decode_sonicn_oam_sprite(app, app_code_off, chr4, aid, var, fi)
        if dw > 0 and dh > 0:
            sgrid = downsample_grid_nearest(sgrid, dw, dh)
        fr = extract_dual_layer_supersonic_grid(sgrid, ss_pal12, anchor_mode=anchor, use_normal_sonic_map=use_norm_map)
        fr["name"] = name
        sonic_frames.append(fr)
        supersonic_frames.append(fr)
        total_specks_pruned += fr["specks_pruned"]
        if len(fr["cells"]) > max_sonic_cells:
            max_sonic_cells = len(fr["cells"])
        for scan_y in range(-64, 64):
            cnt = sum(1 for c in fr["cells"] if c["dy"] <= scan_y < c["dy"] + 8)
            if cnt > max_sonic_per_scanline:
                max_sonic_per_scanline = cnt

    supersonic_pal_a = supersonic_frames[0]["pal_a"]
    supersonic_pal_b = supersonic_frames[0]["pal_b"]

    # Normal Sonic act-clear spin-around into peace-sign victory intro (indices 80..85, aid 22 f0..f6)
    victory_spin_spec = [
        ("victory_spin0", 22, 0, 0),  # 80: victory spin intro 0
        ("victory_spin1", 22, 0, 2),  # 81: victory spin intro 1
        ("victory_spin2", 22, 0, 3),  # 82: victory spin intro 2
        ("victory_spin3", 22, 0, 4),  # 83: victory spin intro 3
        ("victory_spin4", 22, 0, 5),  # 84: victory spin intro 4
        ("victory_spin5", 22, 0, 6),  # 85: victory spin intro 5 (lands into peace sign)
    ]
    for name, aid, var, fi in victory_spin_spec:
        sgrid, _spal = decode_sonicn_oam_sprite(app, app_code_off, chr4, aid, var, fi)
        fr = extract_dual_layer_sonic_grid(sgrid, sonic_pal12, anchor_mode="floor")
        fr["name"] = name
        sonic_frames.append(fr)
        total_specks_pruned += fr["specks_pruned"]
        if len(fr["cells"]) > max_sonic_cells:
            max_sonic_cells = len(fr["cells"])
        for scan_y in range(-64, 64):
            cnt = sum(1 for c in fr["cells"] if c["dy"] <= scan_y < c["dy"] + 8)
            if cnt > max_sonic_per_scanline:
                max_sonic_per_scanline = cnt

    # Retail SA1 Sonic standing idle animation (aid 0, oam 1..12 -> indices 86..97)
    # Full 35-cel loop: bounce (oam 0..7), eye blink (oam 8..9), heel tap (oam 10..12).
    sonic_idle_spec = [
        ("idle_1",  0, 0,  1),  # 86: oam 1 bounce
        ("idle_2",  0, 0,  2),  # 87: oam 2 bounce
        ("idle_3",  0, 0,  3),  # 88: oam 3 bounce
        ("idle_4",  0, 0,  4),  # 89: oam 4 bounce
        ("idle_5",  0, 0,  5),  # 90: oam 5 bounce
        ("idle_6",  0, 0,  6),  # 91: oam 6 bounce
        ("idle_7",  0, 0,  7),  # 92: oam 7 bounce
        ("idle_8",  0, 0, 10),  # 93: oam 8 blink 0
        ("idle_9",  0, 0, 11),  # 94: oam 9 blink 1
        ("idle_10", 0, 0, 24),  # 95: oam 10 heel-tap windup
        ("idle_11", 0, 0, 25),  # 96: oam 11 heel-tap up
        ("idle_12", 0, 0, 26),  # 97: oam 12 heel-tap down
    ]
    for name, aid, var, fi in sonic_idle_spec:
        sgrid, _spal, sox, soy = decode_sonicn_oam_sprite(
            app, app_code_off, chr4, aid, var, fi, return_origin=True
        )
        # Align all 12 idle frames to idle_0's (ox, oy) coordinate space (+2, +1)
        # so Sonic's standing foot never shifts horizontally during bounce or heel-kick cels.
        fr = extract_dual_layer_sonic_grid(
            sgrid, sonic_pal12, anchor_mode="floor", anchor_xy=(sox + 2, soy + 1)
        )
        fr["name"] = name
        sonic_frames.append(fr)
        total_specks_pruned += fr["specks_pruned"]
        if len(fr["cells"]) > max_sonic_cells:
            max_sonic_cells = len(fr["cells"])
        for scan_y in range(-64, 64):
            cnt = sum(1 for c in fr["cells"] if c["dy"] <= scan_y < c["dy"] + 8)
            if cnt > max_sonic_per_scanline:
                max_sonic_per_scanline = cnt

    # Retail SA1 Sonic HalfPipe wall-run animations (aid 36 v0/v1/v2 x 8 frames -> indices 98..121)
    # CHARSTATE_WALLRUN_INIT (v0: 98..105), WALLRUN_TO_WALL (v1: 106..113), WALLRUN_ON_WALL (v2: 114..121).
    sonic_hp_spec = [
        (f"hp_{stage}_{fi}", 36, var, fi)
        for var, stage in ((0, "init"), (1, "towall"), (2, "onwall"))
        for fi in range(8)
    ]
    for name, aid, var, fi in sonic_hp_spec:
        sgrid, _spal, sox, soy = decode_sonicn_oam_sprite(
            app, app_code_off, chr4, aid, var, fi, return_origin=True
        )
        fr = extract_dual_layer_sonic_grid(
            sgrid, sonic_pal12, anchor_mode="floor", anchor_xy=(sox, soy)
        )
        fr["name"] = name
        assert len(fr["cells"]) <= 31, f"Sonic frame '{name}' exceeds 31 cells ({len(fr['cells'])})"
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

    fixed_spr_slots: Dict[int, Tuple[int, int, int, int]] = {
        0: sonic_frames[0]["pal_a"],  # PAL_SPR 0: Sonic Navy / Blue / White
        1: sonic_frames[0]["pal_b"],  # PAL_SPR 1: Sonic Brown / Peach / Red
        2: ring_frames[0]["pal"],     # PAL_SPR 2: Gold Rings
    }
    moon_fixed_spr_slots: Dict[int, Tuple[int, int, int, int]] = {
        0: supersonic_pal_a,          # PAL_SPR 0: Super Sonic Dark Amber / Gold / White
        1: supersonic_pal_b,          # PAL_SPR 1: Super Sonic Brown / Peach / Red
        2: ring_frames[0]["pal"],     # PAL_SPR 2: Gold Rings
    }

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

    def mirror_half_grid_v(grid: List[List[int]]) -> List[List[int]]:
        """Composite a retail half-height symmetrical SA1 sprite (drawn twice with Y_FLIP)."""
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
        return crop[::-1] + crop

    # Native-proportion Object, Badnik, Shield, and Boss sprite frames (PAL_SPR 2..15).
    # Two-pass pipeline: decode all retail OAM frames first, derive K2GE 3-color sprite
    # palettes algorithmically via k2ge_palette_from_gba.py, then quantize all frames.
    obj_sprite_specs = [
        ("spring_up",    455, 0, 0,  4, "bottom",  0,  0),  #  0: unscaled 26x17
        ("spring_right", 455, 2, 0,  4, "bottom",  0,  0),  #  1: unscaled 19x26
        ("spring_diag",  455, 4, 0,  4, "bottom",  0,  0),  #  2: unscaled 21x24
        ("booster",      471, 0, 0,  4, "bottom",  0,  0),  #  3: unscaled 32x14
        ("spikes_up",    454, 2, 0, 12, "bottom", 24, 24),  #  4: retail vertical UP spikes
        ("spikes_left",  454, 3, 0, 12, "center", 24, 24),  #  5: retail horizontal spikes mirrored left
        ("checkpoint",   452, 0, 0, 14, "bottom", 15, 38),  #  6: retail lamppost checkpoint
        ("itembox",      705, 0, 0,  4, "bottom", 24, 24),  #  7: composited with 706 v10 (10-Ring)
        ("goal",         453, 0, 0, 12, "bottom", 32, 32),  #  8: retail Eggman signpost
        ("kiki",         401, 0, 0,  6, "bottom",  0,  0),  #  9: unscaled 23x33 monkey
        ("buzzer",       403, 0, 0,  2, "center", 25, 32),  # 10: wasp badnik (PAL 2 gold/bronze)
        ("gamigami",     404, 0, 0,  6, "bottom", 32, 24),  # 11: crab badnik
        ("rhinotank",    405, 0, 0, 15, "bottom", 32, 28),  # 12: rhino tank badnik
        ("kerokero",     406, 0, 0,  9, "bottom",  0,  0),  # 13: unscaled 25x26 frog badnik
        ("proj_bomb",    408, 0, 0,  8, "center",  0,  0),  # 14: unscaled 8x11
        ("proj_sting",   409, 0, 0,  2, "center",  0,  0),  # 15: unscaled 6x6 (PAL 2 gold)
        ("explosion",    402, 0, 0,  8, "center",  0,  0),  # 16: unscaled 25x22
        ("shield",       750, 0, 0,  7, "center", 24, 24),  # 17: SA1_ANIM_SHIELD_NORMAL (PAL 7 green)
    ]

    boss_sprite_specs = [
        ("boss_body",   607, 0, 0, 10, "bottom", 40, 24),  # 18: Legacy OAM ID kept for ABI/test compat (SCR2 chassis = 0 OAM)
        ("boss_eggman", 610, 0, 0, 11, "bottom", 24, 15),  # 19: 6 cells
        ("boss_hammer", 609, 0, 0, 12, "center", 32, 32),  # 20: Upscaled 32x32 (16 cells) with SCR2 chassis
        ("boss_seg",    608, 0, 0, 12, "center",  8,  8),  # 21: 1 cell (5x = 5 cells)
    ]

    extra_obj_specs = [
        ("buzzer_1",         403, 0, 1,  2, "center", 25, 32),  # 22
        ("gamigami_1",       404, 0, 2,  6, "bottom", 32, 24),  # 23
        ("rhinotank_1",      405, 0, 1, 15, "bottom", 32, 28),  # 24
        ("kerokero_1",       406, 0, 2,  9, "bottom",  0,  0),  # 25: unscaled to match kerokero (no scale pop)
        ("platform",         463, 0, 0, 13, "center", 32, 16),  # 26
        ("bounce_block",     462, 0, 0,  2, "center", 28, 17),  # 27
        ("crumble",          462, 1, 0, 13, "center", 24, 18),  # 28
        ("trampoline",       461, 0, 0, 14, "bottom", 40, 15),  # 29
        ("kiki_1",           401, 1, 0,  6, "bottom",  0,  0),  # 30: real bomb-throw frame (aid 401 v1 f0)
        ("spring_up_ext",    455, 1, 1,  4, "bottom", 26, 32),  # 31
        ("spring_right_ext", 455, 3, 1,  4, "bottom",  0,  0),  # 32
        ("spring_diag_ext",  455, 5, 1,  4, "bottom",  0,  0),  # 33
        ("checkpoint_on0",   452, 2, 0, 14, "bottom", 15, 38),  # 34
        ("checkpoint_on1",   452, 2, 1,  4, "bottom", 15, 38),  # 35
        ("goal_spin1",       453, 1, 1, 12, "bottom", 16, 32),  # 36
        ("goal_spin2",       453, 1, 2, 12, "bottom", 32, 32),  # 37
        ("booster_1",        471, 0, 1,  4, "bottom",  0,  0),  # 38
        ("booster_2",        471, 0, 2,  4, "bottom",  0,  0),  # 39
        ("trampoline_1",     461, 1, 1, 14, "bottom", 40, 24),  # 40
        ("explosion_1",      402, 0, 1,  8, "center",  0,  0),  # 41
        ("explosion_2",      402, 0, 2,  8, "center",  0,  0),  # 42
        ("explosion_3",      402, 0, 3,  8, "center",  0,  0),  # 43
        ("goal_sonic",       453, 2, 0, 12, "bottom", 30, 37),  # 44
    ]

    itembox_specs = [
        ("itembox_shield", 4, 7),  # 45: Normal Shield monitor (PAL 7 green)
        ("itembox_shoes",  7, 4),  # 46: Speed Shoes monitor (PAL 4 red)
        ("itembox_1up",    0, 5),  # 47: 1-UP monitor (PAL 5 blue)
    ]

    z1_level_specs = [
        ("rock",          458, 0, 0,  2, "bottom", 32, 22),  # 48
        ("bouncy_bar",    468, 0, 0,  4, "center",  0,  0),  # 49
        ("water_splash",  464, 0, 0,  5, "center", 32, 16),  # 50
        ("water_splash1", 464, 0, 1,  5, "center", 32, 16),  # 51
        ("water_arch",    473, 0, 0,  5, "bottom", 32, 32),  # 52
        ("water_arch1",   473, 0, 1,  5, "bottom", 32, 32),  # 53
        ("shrub_leaf",    467, 0, 1, 13, "center", 24, 24),  # 54
        ("proj_claw",     410, 0, 0,  8, "center",  0,  0),  # 55
        ("eggmobile",     693, 0, 0, 12, "bottom", 32, 26),  # 56: locked metallic PAL 12 (0 cross-zone bleeds)
        ("eggman_shock",  694, 2, 0, 11, "bottom", 24, 18),  # 57
        ("capsule",       575, 0, 0, 12, "bottom", 36, 32),  # 58: locked metallic PAL 12
        ("capsule_open",  575, 2, 0, 12, "bottom", 36, 32),  # 59: locked metallic PAL 12
        ("capsule_btn",   576, 0, 0, 12, "bottom", 16, 10),  # 60: locked metallic PAL 12
    ]

    z2_specs = [
        ("sbz_senbon_0",       411, 0, 0,  6, "bottom",  0,  0, False),  # 61
        ("sbz_senbon_1",       411, 0, 1,  6, "bottom",  0,  0, False),  # 62
        ("sbz_senbon_spike",   411, 1, 0,  6, "bottom",  0,  0, False),  # 63
        ("sbz_tentou_0",       412, 0, 0,  6, "center",  0,  0, True),   # 64
        ("sbz_tentou_1",       412, 1, 0,  6, "center",  0,  0, True),   # 65
        ("sbz_fireball_0",     413, 0, 0,  8, "center",  0,  0, True),   # 66
        ("sbz_fireball_1",     413, 0, 1,  8, "center",  0,  0, True),   # 67
        ("sbz_fireball_spark", 414, 0, 0,  8, "center",  0,  0, False),  # 68
        ("sbz_mole_hatch",     434, 0, 0,  9, "bottom",  0,  0, False),  # 69
        ("sbz_mole_up",        434, 1, 1,  9, "bottom",  0,  0, False),  # 70
        ("sbz_platform",       506, 0, 0,  4, "center", 32, 14, False),  # 71
        ("sbz_crumble",        502, 0, 0, 13, "center", 32, 16, False),  # 72
        ("sbz_bounce_blk",     499, 0, 0, 15, "center", 28, 17, False),  # 73
        ("sbz_trampoline",     505, 0, 0, 14, "bottom", 40, 15, False),  # 74
        ("sbz_hook_rail",      504, 0, 0, 15, "center",  0,  0, False),  # 75
        ("sbz_swing_hook",     504, 1, 0, 15, "center",  0,  0, False),  # 76
        ("sbz_sec_gate",       534, 0, 0, 12, "bottom", 16, 40, False),  # 77
        ("sbz_steam_lid",      501, 2, 0, 12, "bottom",  0,  0, False),  # 78
        ("sbz_steam_jet",      567, 0, 0, 15, "bottom", 22, 34, False),  # 79
        ("sbz_crane_claw",     498, 0, 0, 12, "center", 26, 29, False),  # 80
        ("sbz_spec_spring",    572, 0, 0, 14, "bottom", 24, 28, False),  # 81
        ("sbz_pipe_h",         588, 0, 0, 12, "center", 24, 18, False),  # 82
        ("sbz_pipe_v",         589, 0, 0, 12, "center", 18, 24, False),  # 83
        ("boss2_stand",        620, 0, 0, 10, "bottom", 32, 46, False),  # 84: Legacy OAM ID kept (SCR2 chassis = 0 OAM)
        ("boss2_coil",         620, 1, 2, 10, "bottom", 32, 33, False),  # 85: Legacy OAM ID kept (SCR2 chassis = 0 OAM)
        ("boss2_jump",         620, 1, 0, 10, "bottom", 32, 48, False),  # 86: Legacy OAM ID kept (SCR2 chassis = 0 OAM)
        ("boss2_nospr",        621, 0, 0, 10, "bottom", 32, 25, False),  # 87: Legacy OAM ID kept (SCR2 chassis = 0 OAM)
        ("boss2_eggman",       618, 0, 0, 11, "bottom",  0,  0, False),  # 88: Native 27x16 (8 cells) with SCR2 chassis
        ("boss2_eggman_laugh", 618, 1, 0, 11, "bottom",  0,  0, False),  # 89: Native 27x15 (8 cells) with SCR2 chassis
        ("boss2_eggman_hurt",  618, 2, 0, 11, "bottom",  0,  0, False),  # 90: Native 27x16 (8 cells) with SCR2 chassis
        ("mag_shield",         751, 0, 0,  5, "center", 24, 24, False),  # 91: SA1_ANIM_SHIELD_MAGNETIC (retail 48x48 -> 24x24)
    ]

    z3_specs = [
        ("cpz_hanabii_0",      415, 0, 0,  6, "bottom", 24, 24, False),  #  92
        ("cpz_hanabii_1",      415, 1, 0,  6, "bottom", 24, 30, False),  #  93
        ("cpz_hanabii_proj",   419, 0, 0,  8, "center",  0,  0, False),  #  94
        ("cpz_slot_0",         417, 0, 0, 12, "bottom", 32, 22, True),   #  95
        ("cpz_slot_1",         417, 1, 0, 12, "bottom", 32, 16, True),   #  96
        ("cpz_slot_proj",      420, 0, 0,  2, "center",  0,  0, False),  #  97
        ("cpz_pierrot_0",      418, 0, 0,  9, "bottom", 28, 28, False),  #  98
        ("cpz_pierrot_1",      418, 0, 2,  9, "bottom", 24, 32, False),  #  99
        ("cpz_bumper_hex",     484, 0, 0, 10, "center", 32, 26, False),  # 100
        ("cpz_bumper_round",   485, 0, 0,  4, "center", 24, 24, False),  # 101
        ("cpz_bumper_tri_h",   476, 0, 0, 14, "center", 32, 12, False),  # 102
        ("cpz_bumper_tri_v",   477, 0, 0, 14, "center", 12, 32, False),  # 103
        ("cpz_bumper_tri_big", 475, 0, 0, 10, "center", 28, 28, False),  # 104
        ("cpz_flipper",        478, 0, 0,  4, "center", 32, 16, False),  # 105
        ("cpz_flipper_up",     478, 1, 0,  4, "center", 32, 22, False),  # 106
        ("cpz_flipper_blue",   522, 0, 0,  5, "center", 24, 24, False),  # 107
        ("cpz_balloon_red",    480, 0, 0,  4, "center", 16, 28, False),  # 108
        ("cpz_balloon_blue",   479, 0, 0,  5, "center", 16, 28, False),  # 109
        ("cpz_balloon_yel",    481, 0, 0,  2, "center", 16, 28, False),  # 110
        ("cpz_barrel",         493, 0, 0, 15, "center", 24, 30, False),  # 111
        ("cpz_plat_sq",        494, 0, 0, 13, "center", 32, 32, False),  # 112
        ("cpz_plat_horz",      495, 0, 0, 13, "center", 32, 16, False),  # 113
        ("cpz_plat_spiked",    521, 0, 0, 12, "center", 24, 30, False),  # 114
        ("cpz_gate_v",         496, 0, 0, 12, "center", 16, 32, False),  # 115
        ("cpz_gate_h",         497, 0, 0, 12, "center", 32, 16, False),  # 116
        ("cpz_bowl",           486, 0, 0, 14, "center", 40, 18, False),  # 117
        ("cpz_carousel",       487, 0, 0, 15, "center", 40, 18, False),  # 118
        ("cpz_ship",           491, 0, 0, 10, "center", 40, 16, True),   # 119
        ("boss3_pipe",         593, 0, 0, 14, "center", 16,  8, False),  # 120
        ("boss3_mobile",       624, 0, 0, 10, "center", 24, 24, False),  # 121: Legacy OAM ID kept (SCR2 chassis = 0 OAM)
        ("boss3_eggman",       622, 0, 0, 11, "bottom", 24, 14, False),  # 122: Upscaled 24x14 (6 cells) with SCR2 chassis
        ("boss3_eggman_laugh", 622, 1, 0, 11, "bottom", 24, 14, False),  # 123: Upscaled 24x14 (6 cells)
        ("boss3_eggman_hurt",  622, 2, 0, 11, "bottom", 24, 14, False),  # 124: Upscaled 24x14 (6 cells)
        ("boss3_spikeball",    625, 0, 0,  6, "center", 40, 40, False),  # 125: Upscaled 40x40 (25 cells) skull/spikes with SCR2 chassis
        ("cpz_bowl_1",         486, 0, 1, 14, "center", 40, 18, False),  # 126
        ("boss3_pipe_v",       593, 1, 0, 14, "center",  8, 16, False),  # 127
    ]

    # Zone 4 (Ice Mountain Zone) badniks, projectiles, interactables, and Boss 4 (Egg Spider)
    # mirror mode: False=none, "h"=horizontal half-mirror (X_FLIP), "v"=vertical half-mirror (Y_FLIP)
    z4_specs = [
        ("imz_yukimaru_0",     422, 1, 0,  6, "bottom", 18, 24, "h"),    # 128: SA1_ANIM_YUKIMARU patrol
        ("imz_yukimaru_1",     422, 0, 2,  6, "bottom", 18, 24, "h"),    # 129: SA1_ANIM_YUKIMARU shoot
        ("imz_yukimaru_w",     423, 1, 0,  6, "center", 24, 18, "v"),    # 130: SA1_ANIM_YUKIMARU_SIDEWAYS
        ("imz_snowball",       427, 0, 0,  5, "center",  0,  0, False),  # 131: SA1_ANIM_PEN_PROJ_1 (Yukimaru snowball)
        ("imz_drisame_0",      424, 0, 0, 15, "center", 32, 16, False),  # 132: SA1_ANIM_DRISAME swim 0
        ("imz_drisame_1",      424, 0, 2, 15, "center", 32, 16, False),  # 133: SA1_ANIM_DRISAME swim 1
        ("imz_drisame_ice",    573, 0, 0, 13, "center", 32, 20, False),  # 134: SA1_ANIM_DRISAME_ICEBLOCK
        ("imz_kuraa_0",        425, 0, 0,  9, "center", 18, 22, "h"),    # 135: SA1_ANIM_KURAA swim 0
        ("imz_kuraa_1",        425, 0, 1,  9, "center", 20, 24, "h"),    # 136: SA1_ANIM_KURAA swim 1
        ("imz_kuraa_zap",      425, 1, 0,  9, "center", 24, 24, "h"),    # 137: SA1_ANIM_KURAA electric shock
        ("imz_pen_0",          426, 0, 0, 15, "bottom", 16, 24, False),  # 138: SA1_ANIM_PEN walk
        ("imz_pen_1",          426, 1, 0, 15, "bottom", 16, 24, False),  # 139: SA1_ANIM_PEN shoot
        ("imz_pen_proj",       428, 0, 0,  5, "center", 16, 14, False),  # 140: SA1_ANIM_PEN_PROJ_2 rolling snowball
        ("imz_plat_horz",      523, 0, 0, 13, "center", 32, 16, False),  # 141: SA1_ANIM_PLATFORM_HORZ_4
        ("imz_plat_sq",        524, 0, 0, 13, "center", 24, 24, False),  # 142: SA1_ANIM_PLATFORM_SQU_4
        ("imz_skating_stone",  529, 0, 0, 13, "center", 32, 20, False),  # 143: SA1_ANIM_SKATING_STONE_4
        ("imz_ice_block",      555, 0, 0, 13, "center", 24, 24, False),  # 144: SA1_ANIM_ICE_BLOCK
        ("imz_air_bubble",     532, 0, 5,  5, "center", 16, 16, False),  # 145: SA1_ANIM_AIR_BUBBLES full breath bubble
        ("boss4_walk0",        628, 0, 0, 10, "center", 32, 30, False),  # 146: Legacy OAM ID kept (SCR2 chassis = 0 OAM)
        ("boss4_walk1",        628, 0, 2, 10, "center", 32, 30, False),  # 147: Legacy OAM ID kept (SCR2 chassis = 0 OAM)
        ("boss4_shake",        628, 1, 0, 10, "center", 32, 30, False),  # 148: Legacy OAM ID kept (SCR2 chassis = 0 OAM)
        ("boss4_body",         626, 0, 0, 10, "center", 32, 26, False),  # 149: Legacy OAM ID kept (SCR2 chassis = 0 OAM)
        ("boss4_eggman",       629, 0, 0, 11, "bottom", 24, 14, False),  # 150: SA1_ANIM_BOSS_4_EGGMAN normal (6 cells)
        ("boss4_eggman_laugh", 629, 1, 0, 11, "bottom", 24, 14, False),  # 151: SA1_ANIM_BOSS_4_EGGMAN laugh (6 cells)
        ("boss4_eggman_hurt",  629, 2, 0, 11, "bottom", 24, 14, False),  # 152: SA1_ANIM_BOSS_4_EGGMAN hurt (6 cells)
        ("boss4_icicle",       630, 0, 0, 13, "center", 16, 24, False),  # 153: SA1_ANIM_BOSS_4_ICICLE platform (6 cells)
    ]

    # Zone 5 (Angel Island Zone) badniks, interactables, and Boss 5 (Mecha Knuckles)
    # All Z5 and Boss 5 directional sprites face LEFT by default (hflip=0 = left, matching SA1).
    z5_specs = [
        ("aiz_leon_0",         430, 0, 0,  9, "bottom", 32, 16, False),  # 154: SA1_ANIM_LEON walk 0
        ("aiz_leon_1",         430, 0, 2,  9, "bottom", 32, 16, False),  # 155: SA1_ANIM_LEON walk 1
        ("aiz_leon_atk",       430, 1, 2,  9, "bottom", 40, 16, False),  # 156: SA1_ANIM_LEON tongue attack
        ("aiz_wamu_head",      431, 0, 0, 15, "center",  0,  0, False),  # 157: SA1_ANIM_WAMU head (14x14)
        ("aiz_wamu_body",      431, 1, 0, 15, "center",  0,  0, False),  # 158: SA1_ANIM_WAMU body (14x16)
        ("aiz_wamu_tail",      431, 2, 0, 15, "center",  0,  0, False),  # 159: SA1_ANIM_WAMU tail (10x11)
        ("aiz_plat_horz",      535, 0, 0, 13, "center", 32, 16, False),  # 160: SA1_ANIM_PLATFORM_HORZ_5
        ("aiz_plat_long_v",    536, 0, 0, 13, "center", 16, 40, False),  # 161: SA1_ANIM_PLATFORM_LONG_V_5
        ("aiz_plat_long_h",    537, 0, 0, 13, "center", 40, 16, False),  # 162: SA1_ANIM_PLATFORM_LONG_H_5
        ("aiz_plat_spk_up",    538, 0, 0, 13, "center", 24, 24, False),  # 163: SA1_ANIM_PLATFORM_SPIKED_5_UP
        ("aiz_plat_spk_dn",    539, 0, 0, 13, "center", 24, 24, False),  # 164: SA1_ANIM_PLATFORM_SPIKED_5_DOWN
        ("aiz_spr_plat",       540, 0, 0,  4, "bottom", 16, 28, False),  # 165: SA1_ANIM_SPRING_PLATFORM_5 idle
        ("aiz_spr_plat_ext",   540, 1, 2,  4, "bottom", 16, 34, False),  # 166: SA1_ANIM_SPRING_PLATFORM_5 ext
        ("aiz_iron_ball",      541, 0, 0, 12, "center", 24, 24, False),  # 167: SA1_ANIM_IRON_BALL_5
        ("aiz_run_wheel_0",    542, 0, 0,  2, "center", 24, 24, False),  # 168: SA1_ANIM_RUN_WHEEL frame 0
        ("aiz_run_wheel_1",    542, 0, 1,  2, "center", 24, 24, False),  # 169: SA1_ANIM_RUN_WHEEL frame 1
        ("aiz_bounce_blk",     543, 0, 0, 13, "center", 24, 16, False),  # 170: SA1_ANIM_BOUNCE_BLOCK_5
        ("aiz_plat_arrow",     544, 0, 0, 13, "center", 24, 24, False),  # 171: SA1_ANIM_PLATFORM_SQU_ARROW (IA 85)
        ("aiz_lift_rope",      545, 0, 0, 13, "center",  0,  0, False),  # 172: SA1_ANIM_LIFT rope (4x32)
        ("aiz_lift_handle",    545, 1, 0, 13, "center", 24, 16, False),  # 173: SA1_ANIM_LIFT handle
        ("aiz_bowl_0",         546, 0, 0,  2, "center", 40, 18, False),  # 174: SA1_ANIM_BOWL_5 frame 0
        ("aiz_bowl_1",         546, 0, 1,  2, "center", 40, 18, False),  # 175: SA1_ANIM_BOWL_5 frame 1
        ("aiz_skating_stn",    547, 0, 0,  2, "center", 32, 20, False),  # 176: SA1_ANIM_SKATING_STONE (Z5)
        ("aiz_water_spl_0",    552, 0, 0,  2, "center", 32, 16, False),  # 177: SA1_ANIM_WATER_SPLASH_5 frame 0
        ("aiz_water_spl_1",    552, 0, 1,  2, "center", 32, 16, False),  # 178: SA1_ANIM_WATER_SPLASH_5 frame 1
        ("aiz_torch_0",        558, 0, 0,  8, "bottom", 16, 24, False),  # 179: SA1_ANIM_TORCH5 frame 0 (PAL 8 read-only)
        ("aiz_torch_1",        558, 0, 2,  8, "bottom", 16, 24, False),  # 180: SA1_ANIM_TORCH5 frame 2 (PAL 8 read-only)
        ("aiz_boulder",        457, 0, 0, 13, "center", 24, 24, False),  # 181: SA1_ANIM_FALLING_BOULDER
        ("aiz_break_wall",     595, 0, 0, 13, "center", 24, 48, False),  # 182: SA1_ANIM_BREAKABLE_WALL_5 (0x0253)
        ("aiz_boost_steep",    571, 0, 0,  4, "center", 24, 18, False),  # 183: SA1_ANIM_BOOSTER_STEEP_CCW (H-flip for CW)
        ("aiz_mud_splash",     568, 0, 0,  2, "bottom", 32, 12, False),  # 184: SA1_ANIM_MUD_SLIDE_SPLASH
        ("aiz_debris",         565, 0, 0, 13, "center",  0,  0, False),  # 185: SA1_ANIM_DEBRIS_B (IA 97, 8x10)
        ("boss5_p1_act",       631, 0, 0,  6, "bottom",  0,  0, False),  # 186: SA1_ANIM_BOSS_5_PHASE1_ACTIVATE (bowed head, native)
        ("boss5_p1_idle",      632, 0, 0,  6, "bottom",  0,  0, False),  # 187: SA1_ANIM_BOSS_5_PHASE1_IDLE f0 (native, zero eye shimmer)
        ("boss5_p1_spin",      636, 0, 0,  6, "center",  0,  0, False),  # 188: SA1_ANIM_BOSS_5_PHASE1_SPIN f0 (24x24)
        ("boss5_p1_glide",     638, 0, 0,  6, "center",  0,  0, False),  # 189: SA1_ANIM_BOSS_5_PHASE1_GLIDE f0 (native)
        ("boss5_p1_cover",     642, 0, 2,  6, "bottom",  0,  0, False),  # 190: SA1_ANIM_BOSS_5_PHASE1_COVER guard hold (native)
        ("boss5_p1_punch",     643, 0, 2,  6, "bottom", 34, 34, False),  # 191: SA1_ANIM_BOSS_5_PHASE1_PUNCH v0 full ext
        ("boss5_p1_hit",       634, 0, 2,  6, "bottom",  0,  0, False),  # 192: SA1_ANIM_BOSS_5_PHASE1_HIT airborne recoil (native)
        ("boss5_p1_ground",    635, 0, 3,  6, "bottom",  0,  0, False),  # 193: SA1_ANIM_BOSS_5_PHASE1_GROUND sit-up (native)
        ("boss5_p2_idle",      644, 0, 0, 10, "bottom", 24, 32, False),  # 194: SA1_ANIM_BOSS_5_PHASE2_IDLE
        ("boss5_p2_spin",      648, 0, 0, 10, "center",  0,  0, False),  # 195: SA1_ANIM_BOSS_5_PHASE2_SPIN (24x24)
        ("boss5_p2_glide",     650, 0, 0, 10, "center", 32, 18, False),  # 196: SA1_ANIM_BOSS_5_PHASE2_GLIDE
        ("boss5_p2_cover",     654, 0, 2, 10, "bottom", 24, 24, False),  # 197: SA1_ANIM_BOSS_5_PHASE2_COVER
        ("boss5_p2_launch",    655, 1, 0, 10, "bottom", 24, 32, False),  # 198: SA1_ANIM_BOSS_5_PHASE2_LAUNCH_ROCKET
        ("boss5_p2_hit",       646, 0, 0, 10, "bottom", 24, 28, False),  # 199: SA1_ANIM_BOSS_5_PHASE2_HIT
        ("boss5_p2_def0",      657, 0, 0, 10, "bottom", 24, 24, False),  # 200: SA1_ANIM_BOSS_5_PHASE2_DEFEATED v0
        ("boss5_p2_def1",      657, 1, 0, 10, "bottom", 32, 16, False),  # 201: SA1_ANIM_BOSS_5_PHASE2_DEFEATED v1
        ("boss5_rocket",       656, 0, 0,  4, "center", 32,  8, False),  # 202: SA1_ANIM_BOSS_5_PHASE2_ROCKET
        ("boss5_part",         658, 0, 0, 10, "center", 16, 16, False),  # 203: SA1_ANIM_BOSS_5_PHASE2_PARTS
    ]

    # Zone 6 (Egg Rocket / Cosmic Angel) badniks, projectiles, interactables, and Boss 6 (Egg Snake).
    # Mole reuses OBJ_SPR_SBZ_MOLE_HATCH (69) / OBJ_SPR_SBZ_MOLE_UP (70) with Z6 PAL 9 synced to Mole.
    # Trampoline reuses OBJ_SPR_SBZ_TRAMPOLINE (74, PAL 14); Steep Booster reuses OBJ_SPR_AIZ_BOOST_STEEP (183, PAL 4).
    # Mirror/Oct plasma projectile (435/436) is pixel-identical across both frames; Oct (433) and Boss 6 Laser (663)
    # are retail half-sprites composited via mirror_half_grid_h ("h").
    # Antigrav double unit (512) is pixel-identical to two 511 units side-by-side (drawn twice at x-8/+8).
    # Boss 6 Body v3 (spikes up) is exact V-flip of v2 (cockpit up); Eggman v3..v5 are pixel-identical to v0..v2.
    z6_specs = [
        ("z6_mirror_0",        432, 0, 0,  9, "bottom", 24, 24, False),  # 204: SA1_ANIM_MIRROR closed 0
        ("z6_mirror_1",        432, 0, 1,  9, "bottom", 16, 24, False),  # 205: SA1_ANIM_MIRROR rotating 1
        ("z6_mirror_atk",      432, 1, 0,  4, "bottom", 24, 24, False),  # 206: SA1_ANIM_MIRROR open laser (PAL 4 silver+red)
        ("z6_oct_0",           433, 0, 0,  6, "bottom", 16, 24, "h"),    # 207: SA1_ANIM_OCT float (half-mirrored)
        ("z6_oct_atk",         433, 1, 1,  6, "bottom", 16, 24, "h"),    # 208: SA1_ANIM_OCT shoot (half-mirrored)
        ("z6_plasma_0",        435, 0, 0,  6, "center",  0,  0, False),  # 209: SA1_ANIM_MIRROR_PROJ / OCT_PROJ f0 (10x10)
        ("z6_plasma_1",        435, 0, 1,  6, "center",  0,  0, False),  # 210: SA1_ANIM_MIRROR_PROJ / OCT_PROJ f1 (10x10)
        ("z6_boost_vert",      472, 0, 0,  4, "center",  0,  0, False),  # 211: SA1_ANIM_BOOSTER_VERT (IA 47, 14x32)
        ("z6_plat_h_a1",       517, 0, 0, 13, "center", 32, 16, False),  # 212: SA1_ANIM_PLATFORM_HORZ_6_1
        ("z6_plat_sq_a1",      518, 0, 0, 13, "center", 24, 24, False),  # 213: SA1_ANIM_PLATFORM_SQU_6_1
        ("z6_plat_lg_a1",      519, 0, 0, 13, "center", 40, 16, False),  # 214: SA1_ANIM_PLATFORM_LONG_6_1
        ("z6_bounce_a1",       507, 0, 0, 13, "center", 24, 16, False),  # 215: SA1_ANIM_BOUNCE_BLOCK_6_1 (0x1FB)
        ("z6_plat_h_a2",       598, 0, 0, 15, "center", 32, 16, False),  # 216: SA1_ANIM_PLATFORM_HORZ_6_2
        ("z6_plat_sq_a2",      599, 0, 0, 15, "center", 24, 24, False),  # 217: SA1_ANIM_PLATFORM_SQU_6_2
        ("z6_plat_lg_a2",      600, 0, 0, 15, "center", 40, 16, False),  # 218: SA1_ANIM_PLATFORM_LONG_6_2
        ("z6_bounce_a2",       601, 0, 0, 15, "center", 24, 16, False),  # 219: SA1_ANIM_BOUNCE_BLOCK_6_2
        ("z6_crumble_a2",      602, 0, 0, 15, "center", 32, 16, False),  # 220: SA1_ANIM_CRUMBLE_PLATFORM_6_2
        ("z6_spr_plat",        582, 0, 0,  4, "bottom", 16, 24, False),  # 221: SA1_ANIM_SPRING_PLATFORM_6 idle
        ("z6_spr_plat_ex",     582, 0, 2,  4, "bottom", 16, 32, False),  # 222: SA1_ANIM_SPRING_PLATFORM_6 extended
        ("z6_iron_ball",       510, 0, 0, 10, "center", 24, 24, False),  # 223: SA1_ANIM_IRON_BALL (Egg Rocket)
        ("z6_antigrav",        511, 0, 0,  5, "bottom",  0,  0, False),  # 224: SA1_ANIM_TORCH6_1 (16x13; x2 for 512)
        ("z6_ferris_hub",      530, 0, 0, 12, "center",  0,  0, False),  # 225: SA1_ANIM_FERRIS_WHEEL_HOOK (16x16)
        ("z6_ferris_seg",      531, 0, 0, 10, "center",  8,  8, False),  # 226: SA1_ANIM_FERRIS_WHEEL_SEGMENT (8x8)
        ("z6_spkbar_up",       516, 0, 0, 12, "center", 24, 20, False),  # 227: SA1_ANIM_SPIKED_BARREL v0 (V-flip for v2)
        ("z6_spkbar_mid",      516, 1, 0, 12, "center", 24, 16, False),  # 228: SA1_ANIM_SPIKED_BARREL v1 retracted
        ("z6_conv_w",          508, 0, 0, 13, "center", 48, 12, False),  # 229: SA1_ANIM_CONVEYOR_BELT_2_WIDE (IA 99)
        ("z6_conv_s",          509, 0, 0, 13, "center", 32, 12, False),  # 230: SA1_ANIM_CONVEYOR_BELT_2_SLIM (IA 99)
        ("z6_propeller_0",     515, 0, 0, 10, "center", 48, 12, False),  # 231: SA1_ANIM_PROPELLER wide (IA 103, PAL 10 gold+silver)
        ("z6_propeller_1",     515, 0, 2, 10, "center", 32, 12, False),  # 232: SA1_ANIM_PROPELLER angled (IA 103, PAL 10 gold+silver)
        ("z6_pipe_a1_env",     584, 0, 0,  4, "center", 24, 32, False),  # 233: SA1_ANIM_PIPE_ENTER_6_1_V
        ("z6_pipe_a1_exv",     585, 0, 0,  4, "center", 24, 32, False),  # 234: SA1_ANIM_PIPE_EXIT_6_1_V
        ("z6_pipe_a1_enh",     586, 0, 0,  4, "center", 32, 24, False),  # 235: SA1_ANIM_PIPE_ENTER_6_1_H
        ("z6_pipe_a1_exh",     587, 0, 0,  4, "center", 32, 24, False),  # 236: SA1_ANIM_PIPE_EXIT_6_1_H
        ("z6_pipe_a2_enh",     590, 0, 0, 15, "center", 32, 20, False),  # 237: SA1_ANIM_PIPE_ENTER_6_2_H
        ("z6_pipe_a2_exh",     590, 1, 0,  5, "center", 32, 20, False),  # 238: SA1_ANIM_PIPE_EXIT_6_2_H
        ("z6_pipe_a2_env",     591, 0, 0, 15, "center", 24, 32, False),  # 239: SA1_ANIM_PIPE_ENTER_6_2_V
        ("z6_pipe_a2_exv",     591, 1, 0,  5, "center", 24, 32, False),  # 240: SA1_ANIM_PIPE_EXIT_6_2_V
        ("z6_air_corner",      592, 0, 0, 12, "center", 16, 16, False),  # 241: SA1_ANIM_MAZE_AIR_CORNER (IA 112)
        ("z6_break_wall",      596, 0, 0, 13, "center", 24, 48, False),  # 242: SA1_ANIM_BREAKABLE_WALL_6 (0x254)
        ("z6_debris",          696, 0, 0, 12, "center", 16, 16, False),  # 243: Egg Rocket / Boss 6 metal strut debris
        ("boss6_body",         662, 2, 0, 10, "center", 24, 24, False),  # 244: Legacy OAM ID kept (SCR2 chassis = 0 OAM)
        ("boss6_flip_arm",     662, 0, 0, 10, "center", 24, 24, False),  # 245: Legacy OAM ID kept (SCR2 chassis = 0 OAM)
        ("boss6_flip_cock",    662, 1, 0, 10, "center", 24, 24, False),  # 246: Legacy OAM ID kept (SCR2 chassis = 0 OAM)
        ("boss6_eggman",       660, 0, 0, 11, "center", 24, 14, False),  # 247: SA1_ANIM_BOSS_6_EGGMAN normal (v0/v3, 6 cells)
        ("boss6_egg_laugh",    660, 1, 0, 11, "center", 24, 14, False),  # 248: SA1_ANIM_BOSS_6_EGGMAN laugh (v1/v4, 6 cells)
        ("boss6_egg_hurt",     660, 2, 0, 11, "center", 24, 14, False),  # 249: SA1_ANIM_BOSS_6_EGGMAN hurt (v2/v5, 6 cells)
        ("boss6_seg",          659, 0, 0, 10, "center", 16, 16, False),  # 250: SA1_ANIM_BOSS_6_SEGMENT (4 cells)
        ("boss6_spike",        661, 0, 0, 10, "center",  8,  8, False),  # 251: SA1_ANIM_BOSS_6_SPIKE defeat debris
        ("boss6_laser",        663, 0, 0, 10, "center", 24,  8, "h"),    # 252: SA1_ANIM_BOSS_6_LASER (half-mirrored)
        ("boss6_proj_0",       664, 0, 0,  5, "center",  8,  8, False),  # 253: SA1_ANIM_BOSS_6_PROJ f0 blue orb
        ("boss6_proj_1",       664, 0, 1,  4, "center",  8,  8, False),  # 254: SA1_ANIM_BOSS_6_PROJ f1 red-ring orb (PAL 4)
    ]

    # Deferred power-up monitor icons enabled by spr_id u8 -> u16 widening (indices 255..256)
    extra_itembox_specs = [
        ("item_mag_shield", 5, 5),  # 255: Magnetic Shield monitor (706 v5, PAL 5 blue)
        ("item_invinc",     6, 3),  # 256: Invincibility starburst monitor (706 v6, PAL 3 dark-grey/gold/white)
    ]

    # Zone 7 Act 1 (X-Zone): Small Fall Block + Boss X1 (Egg Wrecker) + Boss X2 (Egg Drillster) + Boss X3 (Egg X)
    # Indices 257..289 (33 sprites). All bosses fit strictly within the 36-cell simultaneous K2GE OAM cap.
    z7_specs = [
        ("z7_fall_block",      574, 0, 0, 13, "center",  0,  0, False),  # 257: SA1_ANIM_FALLING_BRICK_XZONE (16x24, 6 cells)
        # Boss X1: Egg Wrecker (SCR2 chassis = 0c; peak: eggman 6 + thrust 1 + mount 2 + 4*chain 4 + native ball 16 = 29/36 cells)
        ("bossx1_body",        684, 0, 0, 10, "center", 32, 24, False),  # 258: Legacy OAM ID kept (SCR2 chassis = 0 OAM)
        ("bossx1_eggman",      686, 0, 0, 11, "bottom", 24, 14, False),  # 259: SA1_ANIM_BOSS_X1_EGGMAN normal (6 cells)
        ("bossx1_egg_laugh",   686, 1, 0, 11, "bottom", 24, 14, False),  # 260: SA1_ANIM_BOSS_X1_EGGMAN laugh (6 cells)
        ("bossx1_egg_hurt",    686, 2, 0, 11, "bottom", 24, 14, False),  # 261: SA1_ANIM_BOSS_X1_EGGMAN hurt (6 cells)
        ("bossx1_thrust",      683, 0, 0,  8, "center",  8,  8, False),  # 262: SA1_ANIM_BOSS_X1_EGGMOBILE_DECO v0 flame (1 cell)
        ("bossx1_mount",       683, 1, 0, 12, "center", 12,  8, False),  # 263: SA1_ANIM_BOSS_X1_EGGMOBILE_DECO v1 hinge (2 cells)
        ("bossx1_chain",       683, 2, 0, 12, "center",  8,  8, False),  # 264: SA1_ANIM_BOSS_X1_EGGMOBILE_DECO v2 chain link (1 cell)
        ("bossx1_ball_0",      685, 0, 0,  6, "center",  0,  0, False),  # 265: SA1_ANIM_BOSS_X1_BALL f0 native 30x32 checkered ball (16 cells)
        ("bossx1_ball_1",      685, 0, 1,  6, "center",  0,  0, False),  # 266: SA1_ANIM_BOSS_X1_BALL f1 native 30x32 solid orange ball (16 cells)
        # Boss X2: Egg Drillster (SCR2 chassis = 0c; combat: eggman 6 + native drill 11 + 2 near wheels 18 = 35/36 cells; defeat: 4 wheels = 36/36)
        ("bossx2_body",        682, 0, 0, 15, "bottom", 40, 24, False),  # 267: Legacy OAM ID kept (SCR2 chassis = 0 OAM)
        ("bossx2_eggman",      680, 0, 0, 11, "bottom", 24, 15, False),  # 268: SA1_ANIM_BOSS_X2_EGGMAN normal (6 cells)
        ("bossx2_egg_laugh",   680, 1, 0, 11, "bottom", 24, 15, False),  # 269: SA1_ANIM_BOSS_X2_EGGMAN laugh (6 cells)
        ("bossx2_egg_hurt",    680, 2, 0, 11, "bottom", 24, 15, False),  # 270: SA1_ANIM_BOSS_X2_EGGMAN hurt (6 cells)
        ("bossx2_drill_0",     679, 0, 0, 12, "center",  0,  0, False),  # 271: SA1_ANIM_BOSS_X2_DRILL f0 native 27x21 (11 cells)
        ("bossx2_drill_1",     679, 0, 1, 12, "center",  0,  0, False),  # 272: SA1_ANIM_BOSS_X2_DRILL f1 native 27x21 (11 cells)
        ("bossx2_wheel_0",     681, 0, 0, 12, "center", 20, 22, False),  # 273: SA1_ANIM_BOSS_X2_WHEEL f0 20x22 (9 cells)
        ("bossx2_wheel_1",     681, 0, 1, 12, "center", 20, 22, False),  # 274: SA1_ANIM_BOSS_X2_WHEEL f1 20x22 (9 cells)
        # Boss X3: Egg X (SCR2 chassis = 0c; peak: eggman 6 + unified rotary 18 + hand 8 + 4*ring/orb 4 = 36/36 cells; 30/36 with Eggman culled)
        ("bossx3_body_0",      687, 0, 0,  9, "center", 24, 32, False),  # 275: Legacy OAM ID kept (SCR2 chassis = 0 OAM)
        ("bossx3_body_1",      687, 0, 1,  9, "center", 24, 32, False),  # 276: Legacy OAM ID kept (SCR2 chassis = 0 OAM)
        ("bossx3_eggman",      691, 0, 0, 11, "bottom", 24, 15, False),  # 277: SA1_ANIM_EGGX_EGGMAN v0 normal (6 cells)
        ("bossx3_egg_grin",    691, 1, 0, 11, "bottom", 24, 15, False),  # 278: SA1_ANIM_EGGX_EGGMAN v1 grin (6 cells)
        ("bossx3_egg_hurt",    691, 2, 0, 11, "bottom", 24, 15, False),  # 279: SA1_ANIM_EGGX_EGGMAN v2 hurt (6 cells)
        ("bossx3_egg_laugh",   691, 3, 0, 11, "bottom", 24, 15, False),  # 280: SA1_ANIM_EGGX_EGGMAN v3 laugh (6 cells)
        ("bossx3_rot_idle",    688, 8, 0,  4, "center", 48, 20, ("pair_h", 11)), # 281: SA1_ANIM_EGGX_ROTARY v8+v11 unified idle drum (18 cells)
        ("bossx3_rot_laser",   688, 2, 0,  4, "center", 48, 20, ("pair_h", 3)),  # 282: SA1_ANIM_EGGX_ROTARY v2+v3 unified laser+exhaust (18 cells)
        ("bossx3_rot_port",    688, 9, 0,  4, "center", 48, 20, ("pair_h", 12)), # 283: SA1_ANIM_EGGX_ROTARY v9+v12 unified spin drum (18 cells)
        ("bossx3_rot_spike",   688, 4, 0,  4, "center", 48, 20, ("pair_h", 5)),  # 284: SA1_ANIM_EGGX_ROTARY v4+v5 unified spike+vent (18 cells)
        ("bossx3_rot_orb",     688, 6, 0,  4, "center", 48, 20, ("pair_h", 7)),  # 285: SA1_ANIM_EGGX_ROTARY v6+v7 unified orb+turbine (18 cells)
        ("bossx3_hand_0",      689, 0, 0, 12, "center", 32, 16, False),  # 286: SA1_ANIM_EGGX_HAND v0 open claw (8 cells)
        ("bossx3_hand_1",      689, 1, 0, 12, "center", 32, 16, False),  # 287: SA1_ANIM_EGGX_HAND v1 closed claw (8 cells)
        ("bossx3_ring",        690, 0, 0, 12, "center",  8,  8, False),  # 288: SA1_ANIM_EGGX_BALL v0 arm link/ring (1 cell)
        ("bossx3_orb",         690, 1, 0,  8, "center",  8,  8, False),  # 289: SA1_ANIM_EGGX_BALL v1 energy orb (1 cell)
    ]

    # Zone 7 Act 2 (The Moon Zone): Super Sonic VFX + Extra Boss Super Egg Robo
    # Indices 290..308 (19 sprites). Peak Boss Xtra simultaneous OAM <= 36 cells.
    # aid 666 (SA1_ANIM_BOSS_XTRA_PALETTE torso) is 8bpp in action_char8.bin (flagged via is_8bpp="8bpp").
    moon_specs = [
        ("super_dash_0",       400, 0, 0,  2, "center", 24, 16, False),  # 290: SA1_ANIM_SUPER_SONIC_DASH v0 boost aura (6 cells)
        ("super_dash_1",       400, 1, 0,  2, "center", 24, 16, False),  # 291: SA1_ANIM_SUPER_SONIC_DASH v1 boost trail (6 cells)
        ("super_sparkle",      775, 0, 3,  5, "center",  8,  8, False),  # 292: SA1_ANIM_SUPER_SONIC_SPARKLE (8x8, 1 cell)
        ("xtra_torso_0",       666, 0, 0, 10, "center", 24, 24, "8bpp"), # 293: SA1_ANIM_BOSS_XTRA_PALETTE f0 8bpp torso+thruster (9 cells)
        ("xtra_torso_1",       666, 0, 1, 10, "center", 24, 24, "8bpp"), # 294: SA1_ANIM_BOSS_XTRA_PALETTE f1 8bpp torso chest pulse (9 cells)
        ("xtra_head_0",        665, 0, 0,  9, "center", 24, 16, False),  # 295: SA1_ANIM_BOSS_XTRA_HEAD v0 normal (6 cells, PAL 9)
        ("xtra_head_1",        665, 1, 0,  9, "center", 24, 16, False),  # 296: SA1_ANIM_BOSS_XTRA_HEAD v1 glowing attack (6 cells, PAL 9)
        ("xtra_arm_0",         673, 0, 0,  6, "center", 16, 14, False),  # 297: SA1_ANIM_BOSS_XTRA_ARM f0 claw arm (4 cells, PAL 6)
        ("xtra_arm_1",         673, 0, 2,  6, "center", 16, 14, False),  # 298: SA1_ANIM_BOSS_XTRA_ARM f2 claw open (4 cells, PAL 6)
        ("xtra_arm_joint",     674, 0, 0,  6, "center",  8,  8, False),  # 299: SA1_ANIM_BOSS_XTRA_ARM_BEARING (1 cell, PAL 6)
        ("xtra_leg",           668, 0, 0, 15, "center", 16, 16, False),  # 300: SA1_ANIM_BOSS_XTRA_PROPULSION leg/thruster (4 cells, PAL 15)
        ("xtra_capsule",       670, 0, 0, 10, "center", 16,  8, False),  # 301: SA1_ANIM_BOSS_XTRA_CAPSULE v0 missile (2 cells)
        ("xtra_cap_open",      670, 1, 0,  8, "center", 16, 12, False),  # 302: SA1_ANIM_BOSS_XTRA_CAPSULE v1 open energy pod (4 cells)
        ("xtra_cap_part",      671, 0, 0,  8, "center",  8,  8, False),  # 303: SA1_ANIM_BOSS_XTRA_CAPSULE_PART debris (1 cell)
        ("xtra_laser",         672, 0, 1,  5, "center",  8, 24, False),  # 304: SA1_ANIM_BOSS_XTRA_LASER cyan beam (3 cells)
        ("xtra_charge",        675, 0, 1,  5, "center",  8,  8, False),  # 305: SA1_ANIM_BOSS_XTRA_LIGHT_CHARGE orb (1 cell)
        ("xtra_rock_lg",       676, 0, 0, 13, "center", 16, 16, False),  # 306: SA1_ANIM_BOSS_XTRA_ROCK0 asteroid lg (4 cells)
        ("xtra_rock_md",       677, 0, 0, 13, "center",  8,  8, False),  # 307: SA1_ANIM_BOSS_XTRA_ROCK1 asteroid md (1 cell)
        ("xtra_rock_sm",       678, 0, 0, 13, "center",  8,  8, False),  # 308: SA1_ANIM_BOSS_XTRA_ROCK2 asteroid sm (1 cell)
    ]

    item_shell_grid, item_shell_pal = decode_sonicn_oam_sprite(app, app_code_off, chr4, 705, 0, 0)

    # Pass 1: Decode all retail OAM sprites and collect per-slot K2GE color histograms
    decoded_items: List[Dict] = []
    nghz_hists: Dict[int, Dict[int, int]] = {s: {} for s in range(16)}
    sbz_hists: Dict[int, Dict[int, int]] = {s: {} for s in range(16)}
    cpz_hists: Dict[int, Dict[int, int]] = {s: {} for s in range(16)}
    imz_hists: Dict[int, Dict[int, int]] = {s: {} for s in range(16)}
    aiz_hists: Dict[int, Dict[int, int]] = {s: {} for s in range(16)}
    z6_hists: Dict[int, Dict[int, int]] = {s: {} for s in range(16)}
    z7_hists: Dict[int, Dict[int, int]] = {s: {} for s in range(16)}
    moon_hists: Dict[int, Dict[int, int]] = {s: {} for s in range(16)}
    all_zone_hists = [nghz_hists, sbz_hists, cpz_hists, imz_hists, aiz_hists, z6_hists, z7_hists, moon_hists]
    # Preserve shared slots (4, 5, 8, 12, 14) and dedicate PAL 7 to green Normal Shield across all zones
    SHARED_SLOTS = (4, 5, 7, 8, 12, 14)

    def key_out_gba_alpha_fill(grid: List[List[int]]) -> List[List[int]]:
        """
        GBA SA1 shields (aid 750/751) use hardware 50% alpha blending on a uniform
        flat interior fill (>55% of non-zero pixels). NGPC K2GE has no alpha blend,
        so convert that single dominant interior fill index to transparent (0), keeping
        all retail rim, specular crescent, and lightning-arc pixels intact.
        """
        cnt = Counter(v for row in grid for v in row if v != 0)
        if not cnt:
            return grid
        total = sum(cnt.values())
        top_ci, top_n = cnt.most_common(1)[0]
        if top_n * 100 >= total * 55:
            return [[0 if v == top_ci else v for v in row] for row in grid]
        return grid

    CLEAN_DOWNSAMPLE_NAMES = frozenset({
        "bossx2_body", "bossx2_eggman", "bossx2_egg_laugh", "bossx2_egg_hurt",
        "bossx2_drill_0", "bossx2_drill_1", "bossx2_wheel_0", "bossx2_wheel_1",
        "bossx3_eggman", "bossx3_egg_grin", "bossx3_egg_hurt", "bossx3_egg_laugh",
        "super_dash_0", "super_dash_1", "super_sparkle",
        "xtra_torso_0", "xtra_torso_1", "xtra_head_0", "xtra_head_1",
        "xtra_arm_0", "xtra_arm_1",
    })
    bossx2_body_pal16: List[int] = []
    boss5_p1_pal16: List[int] = []

    def extract_dual_layer_boss5_p1(
        grid: List[List[int]],
        pal_a_slot: int,
        pal_b_slot: int,
        anchor_mode: str = "bottom",
    ) -> Dict:
        """
        Split a decoded 4bpp Boss 5 Phase 1 Mecha Knuckles frame (retail pal_id=98) into
        6-color dual-layer K2GE cells:
          - Layer A (PAL 6): Dark maroon/black outline (1), Magenta-pink body (2), Pure white eyes/shoes (3)
          - Layer B (PAL 2, resident Ring Gold): Brown shadow (1), Yellow-gold gloves/shoes (2), Peach muzzle (3)
        """
        la_map = {1: 3, 2: 2, 3: 2, 4: 1, 5: 1, 12: 1, 13: 3, 14: 1, 15: 2}
        lb_map = {6: 3, 7: 2, 8: 1, 9: 3, 10: 1, 11: 2}
        h, w = len(grid), len(grid[0])
        prune_detached_specks(grid, max_speck_px=2)
        xs = [x for y in range(h) for x in range(w) if grid[y][x] != 0]
        ys = [y for y in range(h) for x in range(w) if grid[y][x] != 0]
        cx0, cx1 = min(xs), max(xs) + 1
        cy0, cy1 = min(ys), max(ys) + 1
        ax = (cx0 + cx1) // 2
        ay = cy1 if anchor_mode == "bottom" else (cy0 + cy1) // 2
        cells = []
        for ty in range(cy0, cy1, 8):
            for tx in range(cx0, cx1, 8):
                ia = [0] * 64
                ib = [0] * 64
                ha = False
                hb = False
                for r in range(8):
                    gy = ty + r
                    if gy >= h:
                        continue
                    for c in range(8):
                        gx = tx + c
                        if gx >= w:
                            continue
                        p = grid[gy][gx]
                        if p in la_map:
                            ia[r * 8 + c] = la_map[p]
                            ha = True
                        elif p in lb_map:
                            ib[r * 8 + c] = lb_map[p]
                            hb = True
                if ha:
                    cells.append({"dx": tx - ax, "dy": ty - ay, "pal": pal_a_slot, "words": encode_k2ge_tile(ia)})
                if hb:
                    cells.append({"dx": tx - ax, "dy": ty - ay, "pal": pal_b_slot, "words": encode_k2ge_tile(ib)})
        return {"cells": cells}

    def decode_and_record(
        zone_tag: str,
        oname: str,
        aid: int,
        var: int,
        fi: int,
        pal_slot: int,
        anchor: str,
        dw: int,
        dh: int,
        do_mirror: object = False,
        is_itembox_icon_var: int = -1,
    ) -> None:
        if is_itembox_icon_var >= 0:
            ic_grid, ic_pal = decode_sonicn_oam_sprite(app, app_code_off, chr4, 706, is_itembox_icon_var, 0)
            decoded_items.append({
                "zone": zone_tag, "name": oname, "pal_slot": pal_slot, "anchor": anchor,
                "kind": "itembox", "ic_grid": ic_grid, "ic_pal": ic_pal,
            })
            target_hists = all_zone_hists if pal_slot in SHARED_SLOTS else [nghz_hists]
            for hmap in target_hists:
                kpal.collect_sprite_color_hist(ic_grid, ic_pal, hmap[pal_slot], weight=1)
            return

        if do_mirror == "8bpp":
            ogrid, opal16 = decode_sonicn_oam_sprite_8bpp(app, app_code_off, chr8, aid, var, fi)
        elif isinstance(do_mirror, tuple) and do_mirror[0] == "pair_h":
            ogrid, opal16 = decode_sonicn_oam_sprite(app, app_code_off, chr4, aid, var, fi, apply_frame_flip=True)
            rgrid, _ = decode_sonicn_oam_sprite(app, app_code_off, chr4, aid, int(do_mirror[1]), fi, apply_frame_flip=True)
            ph = max(len(ogrid), len(rgrid))
            lw = len(ogrid[0]) if ogrid else 0
            rw = len(rgrid[0]) if rgrid else 0
            ogrid = [
                (ogrid[y] if y < len(ogrid) else [0] * lw) + (rgrid[y] if y < len(rgrid) else [0] * rw)
                for y in range(ph)
            ]
        else:
            ogrid, opal16 = decode_sonicn_oam_sprite(app, app_code_off, chr4, aid, var, fi)
        if oname == "bossx2_body":
            bossx2_body_pal16[:] = opal16
        if oname == "boss5_p1_idle":
            boss5_p1_pal16[:] = opal16
        if oname == "spikes_left":
            ogrid = [row[::-1] for row in ogrid]
        if oname in ("shield", "mag_shield"):
            ogrid = key_out_gba_alpha_fill(ogrid)
        if do_mirror == "v":
            ogrid = mirror_half_grid_v(ogrid)
        elif do_mirror is True or do_mirror == "h":
            ogrid = mirror_half_grid_h(ogrid)
        if dw > 0 and dh > 0:
            if oname in CLEAN_DOWNSAMPLE_NAMES or oname.startswith("boss5_p1_"):
                dt = 240 if oname != "bossx2_body" else 260
                dr = 0.28 if ("egg" in oname or oname.startswith("boss5_p1_")) else (0.32 if ("drill" in oname or "wheel" in oname) else 0.30)
                ogrid = downsample_grid_clean(ogrid, opal16, dw, dh, dark_thresh=dt, dark_ratio=dr)
            else:
                ogrid = kstd.downsample_indexed_grid_outline_preserving(ogrid, opal16, dw, dh)
        decoded_items.append({
            "zone": zone_tag, "name": oname, "pal_slot": pal_slot, "anchor": anchor,
            "kind": "sprite", "grid": ogrid, "pal16": opal16,
        })
        if zone_tag == "nghz":
            kpal.collect_sprite_color_hist(ogrid, opal16, nghz_hists[pal_slot])
            if pal_slot in SHARED_SLOTS:
                for hmap in all_zone_hists[1:]:
                    kpal.collect_sprite_color_hist(ogrid, opal16, hmap[pal_slot])
            elif oname in ("rhinotank", "rhinotank_1", "eggmobile", "capsule", "capsule_open", "capsule_btn"):
                # Z5 reuses Z1 Rhinotank (PAL 15) and post-boss Eggmobile/Capsule (PAL 10)
                kpal.collect_sprite_color_hist(ogrid, opal16, aiz_hists[pal_slot])
        elif zone_tag == "sbz":
            if pal_slot not in SHARED_SLOTS:
                kpal.collect_sprite_color_hist(ogrid, opal16, sbz_hists[pal_slot])
            if oname == "mag_shield":
                for hmap in all_zone_hists:
                    if hmap is not sbz_hists:
                        kpal.collect_sprite_color_hist(ogrid, opal16, hmap[pal_slot])
            elif oname in ("sbz_mole_hatch", "sbz_mole_up"):
                # Z6 reuses Mole (OBJ_SPR 69/70, PAL 9)
                kpal.collect_sprite_color_hist(ogrid, opal16, z6_hists[pal_slot])
        elif zone_tag == "cpz":
            if pal_slot not in SHARED_SLOTS:
                kpal.collect_sprite_color_hist(ogrid, opal16, cpz_hists[pal_slot])
        elif zone_tag == "imz":
            if pal_slot not in SHARED_SLOTS:
                kpal.collect_sprite_color_hist(ogrid, opal16, imz_hists[pal_slot])
        elif zone_tag == "aiz":
            # Keep SHARED_SLOTS (especially PAL 7 green shield and PAL 8 explosions) untouched by Z5 histograms
            if pal_slot not in SHARED_SLOTS:
                kpal.collect_sprite_color_hist(ogrid, opal16, aiz_hists[pal_slot])
        elif zone_tag == "z6":
            # Keep SHARED_SLOTS untouched by Z6 histograms
            if pal_slot not in SHARED_SLOTS:
                kpal.collect_sprite_color_hist(ogrid, opal16, z6_hists[pal_slot])
        elif zone_tag == "z7":
            if pal_slot not in SHARED_SLOTS:
                kpal.collect_sprite_color_hist(ogrid, opal16, z7_hists[pal_slot])
        elif zone_tag == "moon":
            if pal_slot not in SHARED_SLOTS:
                kpal.collect_sprite_color_hist(ogrid, opal16, moon_hists[pal_slot])

    for oname, aid, var, fi, pal_slot, anchor, dw, dh in obj_sprite_specs:
        if oname == "itembox":
            decode_and_record("nghz", oname, aid, var, fi, pal_slot, anchor, dw, dh, is_itembox_icon_var=10)
        else:
            decode_and_record("nghz", oname, aid, var, fi, pal_slot, anchor, dw, dh)

    for bname, aid, var, fi, pal_slot, anchor, dw, dh in boss_sprite_specs:
        decode_and_record("nghz", bname, aid, var, fi, pal_slot, anchor, dw, dh)

    for oname, aid, var, fi, pal_slot, anchor, dw, dh in extra_obj_specs:
        decode_and_record("nghz", oname, aid, var, fi, pal_slot, anchor, dw, dh)

    for iname, icon_var, pal_slot in itembox_specs:
        decode_and_record("nghz", iname, 705, 0, 0, pal_slot, "bottom", 24, 24, is_itembox_icon_var=icon_var)

    for oname, aid, var, fi, pal_slot, anchor, dw, dh in z1_level_specs:
        decode_and_record("nghz", oname, aid, var, fi, pal_slot, anchor, dw, dh)

    for oname, aid, var, fi, pal_slot, anchor, dw, dh, do_mirror in z2_specs:
        decode_and_record("sbz", oname, aid, var, fi, pal_slot, anchor, dw, dh, do_mirror=do_mirror)

    for oname, aid, var, fi, pal_slot, anchor, dw, dh, do_mirror in z3_specs:
        decode_and_record("cpz", oname, aid, var, fi, pal_slot, anchor, dw, dh, do_mirror=do_mirror)

    for oname, aid, var, fi, pal_slot, anchor, dw, dh, do_mirror in z4_specs:
        decode_and_record("imz", oname, aid, var, fi, pal_slot, anchor, dw, dh, do_mirror=do_mirror)

    for oname, aid, var, fi, pal_slot, anchor, dw, dh, do_mirror in z5_specs:
        decode_and_record("aiz", oname, aid, var, fi, pal_slot, anchor, dw, dh, do_mirror=do_mirror)

    for oname, aid, var, fi, pal_slot, anchor, dw, dh, do_mirror in z6_specs:
        decode_and_record("z6", oname, aid, var, fi, pal_slot, anchor, dw, dh, do_mirror=do_mirror)

    for iname, icon_var, pal_slot in extra_itembox_specs:
        decode_and_record("nghz", iname, 705, 0, 0, pal_slot, "bottom", 24, 24, is_itembox_icon_var=icon_var)

    for oname, aid, var, fi, pal_slot, anchor, dw, dh, do_mirror in z7_specs:
        decode_and_record("z7", oname, aid, var, fi, pal_slot, anchor, dw, dh, do_mirror=do_mirror)

    for oname, aid, var, fi, pal_slot, anchor, dw, dh, do_mirror in moon_specs:
        decode_and_record("moon", oname, aid, var, fi, pal_slot, anchor, dw, dh, do_mirror=do_mirror)

    # Derive 16-entry K2GE sprite palettes for NGHZ..Z7 + Moon Zone algorithmically from retail OAM samples.
    # For Z7 PAL 15 (exclusive to Boss X2 Egg Drillster car body, retail pal_id=108), pull the 3 core
    # retail hues directly from aid 682 pal_id=108: dark outline [5], crimson red [8], bright white [6]
    # so 3-color k-means does not drop the dark outline or bright red body into greyscale.
    z7_fixed_spr_slots = dict(fixed_spr_slots)
    if len(bossx2_body_pal16) >= 14:
        z7_fixed_spr_slots[15] = (0, bossx2_body_pal16[5], bossx2_body_pal16[8], bossx2_body_pal16[6])
    aiz_fixed_spr_slots = dict(fixed_spr_slots)
    if len(boss5_p1_pal16) >= 14:
        # Boss 5 Phase 1 exclusive PAL 6 (retail pal_id=98): dark maroon outline [4], magenta body [3], pure white [13]
        aiz_fixed_spr_slots[6] = (0, boss5_p1_pal16[4], boss5_p1_pal16[3], boss5_p1_pal16[13])
    spr_pals, nghz_spr_meta = kpal.build_spr_palettes_from_samples("nghz", fixed_spr_slots, nghz_hists)
    sbz_spr_pals, sbz_spr_meta = kpal.build_spr_palettes_from_samples("sbz", fixed_spr_slots, sbz_hists)
    cpz_spr_pals, cpz_spr_meta = kpal.build_spr_palettes_from_samples("cpz", fixed_spr_slots, cpz_hists)
    imz_spr_pals, imz_spr_meta = kpal.build_spr_palettes_from_samples("imz", fixed_spr_slots, imz_hists)
    aiz_spr_pals, aiz_spr_meta = kpal.build_spr_palettes_from_samples("aiz", aiz_fixed_spr_slots, aiz_hists)
    z6_spr_pals, z6_spr_meta = kpal.build_spr_palettes_from_samples("z6", fixed_spr_slots, z6_hists)
    z7_spr_pals, z7_spr_meta = kpal.build_spr_palettes_from_samples("z7", z7_fixed_spr_slots, z7_hists)
    moon_spr_pals, moon_spr_meta = kpal.build_spr_palettes_from_samples("moon", moon_fixed_spr_slots, moon_hists)
    print(
        f"[extract] Sprite palettes derived: "
        f"NGHZ={nghz_spr_meta['palette_hash16']} ({nghz_spr_meta['algo_slots']} algo), "
        f"SBZ={sbz_spr_meta['palette_hash16']} ({sbz_spr_meta['algo_slots']} algo), "
        f"CPZ={cpz_spr_meta['palette_hash16']} ({cpz_spr_meta['algo_slots']} algo), "
        f"IMZ={imz_spr_meta['palette_hash16']} ({imz_spr_meta['algo_slots']} algo), "
        f"AIZ={aiz_spr_meta['palette_hash16']} ({aiz_spr_meta['algo_slots']} algo), "
        f"Z6={z6_spr_meta['palette_hash16']} ({z6_spr_meta['algo_slots']} algo), "
        f"Z7={z7_spr_meta['palette_hash16']} ({z7_spr_meta['algo_slots']} algo), "
        f"MOON={moon_spr_meta['palette_hash16']} ({moon_spr_meta['algo_slots']} algo)"
    )

    zone_spr_pal_map = {
        "nghz": spr_pals, "sbz": sbz_spr_pals, "cpz": cpz_spr_pals,
        "imz": imz_spr_pals, "aiz": aiz_spr_pals, "z6": z6_spr_pals,
        "z7": z7_spr_pals, "moon": moon_spr_pals,
    }

    # Pass 2: Quantize all decoded retail sprites onto their zone's derived K2GE sprite palettes
    obj_frames = []
    obj_cell_dx: List[int] = []
    obj_cell_dy: List[int] = []
    obj_cell_pal: List[int] = []
    obj_tile_words: List[int] = []
    obj_frame_start: List[int] = []
    obj_frame_count: List[int] = []
    boss_total_cells = 0

    for item in decoded_items:
        zpals = zone_spr_pal_map[item["zone"]]
        pal_slot = item["pal_slot"]
        if item["kind"] == "itembox":
            if item["name"] == "itembox_1up":
                ofr = composite_itembox_1up_char(
                    item_shell_grid, item_shell_pal, item["ic_grid"], item["ic_pal"],
                    sonic_frames[0]["pal_a"], sonic_frames[0]["pal_b"],
                    zpals[pal_slot], "sonic", pal_slot, 24, 24
                )
            else:
                ofr = composite_itembox_rgb(
                    item_shell_grid, item_shell_pal, item["ic_grid"], item["ic_pal"],
                    zpals[pal_slot], pal_slot, 24, 24
                )
        elif item["name"].startswith("boss5_p1_"):
            ofr = extract_dual_layer_boss5_p1(item["grid"], 6, 2, item["anchor"])
        else:
            ofr = extract_single_layer_obj_frame(
                item["grid"], item["pal16"], zpals[pal_slot], pal_slot, item["anchor"]
            )
            if item["name"] in ("imz_yukimaru_0", "imz_yukimaru_1", "imz_yukimaru_w"):
                # ART-18: Overlay Yukimaru's glowing yellow eyes (retail 0x00EF) on resident PAL 2
                # (Ring Gold 0x00CF) ahead of PAL 6 body cells (K2GE draws lower OAM indices in front).
                yg = item["grid"]
                ypal = item["pal16"]
                yh, yw = len(yg), len(yg[0])
                y_xs = [x for y in range(yh) for x in range(yw) if yg[y][x] != 0]
                y_ys = [y for y in range(yh) for x in range(yw) if yg[y][x] != 0]
                if y_xs and y_ys:
                    y_ax = (min(y_xs) + max(y_xs) + 1) // 2
                    y_ay = (max(y_ys) + 1) if item["anchor"] == "bottom" else (min(y_ys) + max(y_ys) + 1) // 2
                    eye_pts = []
                    for yy in range(yh):
                        for xx in range(yw):
                            ci = yg[yy][xx]
                            if ci != 0:
                                kc = ypal[ci]
                                if (kc & 0xF) >= 13 and ((kc >> 4) & 0xF) >= 12 and ((kc >> 8) & 0xF) <= 3:
                                    eye_pts.append((xx, yy))
                    if eye_pts:
                        ex0 = min(x for x, _ in eye_pts)
                        ex1 = max(x for x, _ in eye_pts) + 1
                        ey0 = min(y for _, y in eye_pts)
                        ey1 = max(y for _, y in eye_pts) + 1
                        eye_set = set(eye_pts)
                        eye_cells = []
                        for ty in range(ey0, ey1, 8):
                            for tx in range(ex0, ex1, 8):
                                idx64 = [0] * 64
                                any_px = False
                                for r in range(8):
                                    for c in range(8):
                                        if (tx + c, ty + r) in eye_set:
                                            idx64[r * 8 + c] = 2  # PAL 2 index 2 = 0x00CF bright yellow
                                            any_px = True
                                if any_px:
                                    eye_cells.append({
                                        "dx": tx - y_ax,
                                        "dy": ty - y_ay,
                                        "pal": 2,
                                        "words": encode_k2ge_tile(idx64),
                                    })
                        ofr["cells"] = eye_cells + ofr["cells"]
            elif item["name"] == "bossx2_body":
                # Place cells occluded by Eggman/wheels/drill last so tight OAM frames keep 100% of visible chassis
                occluded = {(-4, -24), (-20, -8), (-12, -8), (12, -8)}
                ofr["cells"].sort(
                    key=lambda c: (1 if (c["dx"], c["dy"]) in occluded else 0, c["dy"], c["dx"])
                )
        ofr["name"] = item["name"]
        obj_frames.append(ofr)
        obj_frame_start.append(len(obj_cell_dx))
        obj_frame_count.append(len(ofr["cells"]))
        if item["name"] in ("boss_body", "boss_eggman", "boss_hammer", "boss_seg"):
            boss_total_cells += len(ofr["cells"])
        for cell in ofr["cells"]:
            obj_cell_dx.append(cell["dx"])
            obj_cell_dy.append(cell["dy"])
            obj_cell_pal.append(cell["pal"])
            obj_tile_words.extend(cell["words"])

    # Extract SA1 Chaos Emerald sprite strictly in memory from sa2-main.zip (DV-001, OBJ_SPR_CHAOS_EMERALD = 309)
    sa2_zip_path = REPO_ROOT / "reference" / "sonic_advance" / "sa2-main.zip"
    if not sa2_zip_path.is_file():
        raise FileNotFoundError(f"Missing sa2-main.zip for ChaosEmerald.png: {sa2_zip_path}")
    with zipfile.ZipFile(sa2_zip_path, "r") as zf_em:
        em_im = Image.open(io.BytesIO(zf_em.read("sa2-main/graphics/sa1/ui/special_stage/ChaosEmerald.png")))
        em_px = em_im.load()
        # Band 0 (y=0..31): find exact non-zero bbox (retail 22x16 emerald at (9,8)..(30,23))
        em_xs = [x for y in range(32) for x in range(em_im.width) if em_px[x, y] != 0]
        em_ys = [y for y in range(32) for x in range(em_im.width) if em_px[x, y] != 0]
        bx0, bx1 = min(em_xs), max(em_xs) + 1
        by0, by1 = min(em_ys), max(em_ys) + 1
        src_w, src_h = bx1 - bx0, by1 - by0
        # Map 22x16 -> 16x16 preserving dark faceted outline (ci=1), emerald body (ci=2), and bright gleam (ci=3)
        em_grid = [[0] * 16 for _ in range(16)]
        for dy_i in range(16):
            sy0 = by0 + (dy_i * src_h) // 16
            sy1 = max(sy0 + 1, by0 + ((dy_i + 1) * src_h) // 16)
            for dx_i in range(16):
                sx0 = bx0 + (dx_i * src_w) // 16
                sx1 = max(sx0 + 1, bx0 + ((dx_i + 1) * src_w) // 16)
                vals = [em_px[sx, sy] for sy in range(sy0, sy1) for sx in range(sx0, sx1) if em_px[sx, sy] != 0]
                if not vals:
                    continue
                if 6 in vals or 5 in vals:
                    em_grid[dy_i][dx_i] = 3
                elif 1 in vals and all(v <= 2 for v in vals):
                    em_grid[dy_i][dx_i] = 1
                else:
                    em_grid[dy_i][dx_i] = 2
        # Reinforce 1px dark silhouette rim on outer non-zero border pixels where source had dark edge
        em_out = [row[:] for row in em_grid]
        for dy_i in range(16):
            for dx_i in range(16):
                if em_grid[dy_i][dx_i] == 2:
                    is_edge = (
                        dy_i == 0 or dy_i == 15 or dx_i == 0 or dx_i == 15
                        or em_grid[dy_i - 1][dx_i] == 0 or em_grid[dy_i + 1][dx_i] == 0
                        or em_grid[dy_i][dx_i - 1] == 0 or em_grid[dy_i][dx_i + 1] == 0
                    )
                    if is_edge:
                        em_out[dy_i][dx_i] = 1
        em_cells = []
        for ty in range(2):
            for tx in range(2):
                words = []
                any_nz = False
                for ly in range(8):
                    w16 = 0
                    for lx in range(8):
                        ci = em_out[ty * 8 + ly][tx * 8 + lx]
                        if ci:
                            any_nz = True
                        w16 |= (ci & 3) << (14 - lx * 2)
                    words.append(w16)
                if any_nz:
                    em_cells.append({
                        "dx": tx * 8 - 8,
                        "dy": ty * 8 - 16,
                        "pal": 11,  # Boss-only Eggman slot; spr_render swaps in act's SA1 emerald color
                        "words": words,
                    })
        assert len(em_cells) == 4, f"Expected 4 cells for Chaos Emerald, got {len(em_cells)}"
        em_ofr = {"name": "chaos_emerald", "cells": em_cells}
        assert len(obj_frames) == 309, f"Expected OBJ_SPR_CHAOS_EMERALD at 309, got {len(obj_frames)}"
        obj_frames.append(em_ofr)
        obj_frame_start.append(len(obj_cell_dx))
        obj_frame_count.append(len(em_cells))
        for cell in em_cells:
            obj_cell_dx.append(cell["dx"])
            obj_cell_dy.append(cell["dy"])
            obj_cell_pal.append(cell["pal"])
            obj_tile_words.extend(cell["words"])

    # Extract SA1 Spindash Dust/Sparks (aid 746 normal, aid 747 big/max-rev), Rail Grind Sparks (aid 749),
    # Invincibility white sparkles (aid 775 v0 f1/f2 on shared PAL 3), and CPZ Vertical Flipper (aid 478 v2/v3 on CPZ PAL 4)
    # directly from sonicn.app + action_char4.bin.
    vfx_specs = [
        ("spindash_dust_0",  746, 0, 1, 8, "bottom", 24, 16, spr_pals),     # 310: SA1_ANIM_SPINDASH_DUST_EFFECT f1
        ("spindash_dust_1",  746, 0, 3, 8, "bottom", 24, 16, spr_pals),     # 311: SA1_ANIM_SPINDASH_DUST_EFFECT f3
        ("spindash_big_0",   747, 0, 0, 8, "bottom", 24, 28, spr_pals),     # 312: SA1_ANIM_SPINDASH_DUST_EFFECT_BIG f0
        ("spindash_big_1",   747, 0, 2, 8, "bottom", 24, 28, spr_pals),     # 313: SA1_ANIM_SPINDASH_DUST_EFFECT_BIG f2
        ("grind_spark_0",    749, 0, 3, 8, "bottom", 16, 16, spr_pals),     # 314: SA1_ANIM_GRIND_EFFECT f3
        ("grind_spark_1",    749, 0, 5, 8, "bottom", 20, 20, spr_pals),     # 315: SA1_ANIM_GRIND_EFFECT f5
        ("invinc_sparkle_0", 775, 0, 1, 3, "center",  0,  0, spr_pals),     # 316: SA1_ANIM_SUPER_SONIC_SPARKLE f1 (7x7 -> 1 cell)
        ("invinc_sparkle_1", 775, 0, 2, 3, "center",  8,  8, spr_pals),     # 317: SA1_ANIM_SUPER_SONIC_SPARKLE f2 (11x11 -> 8x8 1 cell)
        ("cpz_flipper_v",    478, 2, 0, 4, "center", 16, 48, cpz_spr_pals), # 318: SA1_ANIM_FLIPPER v2 vertical idle
        ("cpz_flipper_v_kick", 478, 3, 0, 4, "center", 32, 44, cpz_spr_pals), # 319: SA1_ANIM_FLIPPER v3 vertical kick
    ]
    for vname, aid, var, fi, pal_slot, anchor, dw, dh, pal_tbl in vfx_specs:
        vgrid, vpal16 = decode_sonicn_oam_sprite(app, app_code_off, chr4, aid, var, fi)
        if dw > 0 and dh > 0:
            vgrid = downsample_grid_nearest(vgrid, dw, dh)
        vofr = extract_single_layer_obj_frame(vgrid, vpal16, pal_tbl[pal_slot], pal_slot, anchor)
        vofr["name"] = vname
        assert len(vofr["cells"]) > 0, f"Empty VFX sprite {vname}"
        obj_frames.append(vofr)
        obj_frame_start.append(len(obj_cell_dx))
        obj_frame_count.append(len(vofr["cells"]))
        for cell in vofr["cells"]:
            obj_cell_dx.append(cell["dx"])
            obj_cell_dy.append(cell["dy"])
            obj_cell_pal.append(cell["pal"])
            obj_tile_words.extend(cell["words"])

    # Reworked multi-frame dual-layer 6-color Boss 5 Mecha Knuckles Phase 1 sprites (320..345)
    # Companion animation frames for SN_B5_ACTIVATE_2, IDLE, SPIN, SPINDASH, GLIDE, LAND, LAND_2,
    # COVER, PUNCH, PUNCH_2, HIT, and HIT_2 (GROUND) extracted from sonicn.app aid 631..643.
    boss5_p1_extra_specs = [
        ("boss5_p1_act2_0",   631, 1, 0, "bottom",  0,  0),  # 320: activate_2 stand up (native)
        ("boss5_p1_act2_1",   631, 1, 2, "bottom",  0,  0),  # 321: activate_2 arm raised beckon (native)
        ("boss5_p1_act2_2",   631, 1, 5, "bottom",  0,  0),  # 322: activate_2 turn front (native)
        ("boss5_p1_act2_3",   631, 1, 7, "bottom",  0,  0),  # 323: activate_2 fists ready (native)
        ("boss5_p1_idle_1",   632, 0, 2, "bottom",  0,  0),  # 324: idle bob mid (native, zero eye shimmer)
        ("boss5_p1_idle_2",   632, 0, 4, "bottom",  0,  0),  # 325: idle bob high (native, zero eye shimmer)
        ("boss5_p1_spin_1",   636, 0, 1, "center",  0,  0),  # 326: spin ball 1
        ("boss5_p1_spin_2",   636, 0, 2, "center",  0,  0),  # 327: spin ball 2
        ("boss5_p1_spin_3",   636, 0, 3, "center",  0,  0),  # 328: spin ball 3
        ("boss5_p1_sdash_0",  637, 0, 0, "center",  0,  0),  # 329: spindash rev 0
        ("boss5_p1_sdash_1",  637, 0, 2, "center",  0,  0),  # 330: spindash rev 1
        ("boss5_p1_glide_1",  638, 0, 1, "center",  0,  0),  # 331: glide stream 1 (native)
        ("boss5_p1_land_0",   640, 0, 0, "bottom",  0,  0),  # 332: glide landing skid 0 (native)
        ("boss5_p1_land_1",   640, 0, 4, "bottom", 32, 34),  # 333: glide landing skid 1
        ("boss5_p1_land2_0",  640, 1, 1, "bottom",  0,  0),  # 334: crouch impact 0 (native)
        ("boss5_p1_land2_1",  640, 1, 3, "bottom",  0,  0),  # 335: crouch impact recovery 1 (native)
        ("boss5_p1_cover_0",  642, 0, 0, "bottom",  0,  0),  # 336: cover raise/lower (native)
        ("boss5_p1_punch_0",  643, 0, 0, "bottom",  0,  0),  # 337: punch 1 windup (native)
        ("boss5_p1_punch_1",  643, 0, 1, "bottom", 30, 34),  # 338: punch 1 strike lead
        ("boss5_p1_punch2_0", 643, 1, 0, "bottom",  0,  0),  # 339: punch 2 windup (native)
        ("boss5_p1_punch2_1", 643, 1, 1, "bottom",  0,  0),  # 340: punch 2 body twist (native)
        ("boss5_p1_punch2_2", 643, 1, 2, "bottom", 34, 34),  # 341: punch 2 heavy lunge
        ("boss5_p1_hit_0",    634, 0, 0, "bottom",  0,  0),  # 342: hit initial stagger (native)
        ("boss5_p1_hit_2",    634, 0, 4, "bottom",  0,  0),  # 343: hit tumble back (native)
        ("boss5_p1_ground_0", 635, 0, 0, "bottom",  0,  0),  # 344: ground bounce impact (native)
        ("boss5_p1_ground_2", 635, 0, 5, "bottom",  0,  0),  # 345: ground kip-up stand (native)
    ]
    assert len(obj_frames) == 320, f"Expected Boss 5 P1 extra sprites at 320, got {len(obj_frames)}"
    for bname, aid, var, fi, anchor, dw, dh in boss5_p1_extra_specs:
        bgrid, bpal16 = decode_sonicn_oam_sprite(app, app_code_off, chr4, aid, var, fi)
        if dw > 0 and dh > 0:
            bgrid = downsample_grid_clean(bgrid, bpal16, dw, dh, dark_thresh=240, dark_ratio=0.28)
        bofr = extract_dual_layer_boss5_p1(bgrid, 6, 2, anchor)
        bofr["name"] = bname
        assert 0 < len(bofr["cells"]) <= 28, f"Boss 5 P1 sprite {bname} cells={len(bofr['cells'])} out of budget"
        obj_frames.append(bofr)
        obj_frame_start.append(len(obj_cell_dx))
        obj_frame_count.append(len(bofr["cells"]))
        for cell in bofr["cells"]:
            obj_cell_dx.append(cell["dx"])
            obj_cell_dy.append(cell["dy"])
            obj_cell_pal.append(cell["pal"])
            obj_tile_words.extend(cell["words"])
        # Render 3x preview of the extracted Chaos Emerald on dark and light backdrops
        em_prev = Image.new("RGBA", (48, 24), (32, 48, 88, 255))
        epx = em_prev.load()
        for py_i in range(24):
            for px_i in range(24, 48):
                epx[px_i, py_i] = (180, 210, 240, 255)
        for ox_base in (12, 36):
            for cell in em_cells:
                cpal = spr_pals[cell["pal"]]
                bx = ox_base + cell["dx"]
                by = 20 + cell["dy"]
                for ly in range(8):
                    for lx in range(8):
                        ci = (cell["words"][ly] >> (14 - lx * 2)) & 3
                        if ci != 0 and 0 <= bx + lx < 48 and 0 <= by + ly < 24:
                            r, g, b = k2ge_to_rgb8(cpal[ci])
                            epx[bx + lx, by + ly] = (r, g, b, 255)
        em_prev.resize((144, 72), Image.NEAREST).save(out_prev / "chaos_emerald_3x.png")

    # Character-specific 1-UP monitors (indices 346..348: Tails, Knuckles, Amy).
    # Runtime HW_PAL_SPR[0..7] holds the active character's dual-layer PAL 0 + PAL 1,
    # while PAL 5 holds the shared steel-blue ItemBox shell across all zones.
    char_1up_specs = [
        ("itembox_1up_tails", "tails",    1, (0x0000, 0x0111, 0x02BF, 0x0FFF), (0x0000, 0x015B, 0x022F, 0x0F90)),  # 346
        ("itembox_1up_knux",  "knuckles", 2, (0x0000, 0x0007, 0x002F, 0x0FFF), (0x0000, 0x0059, 0x05AF, 0x00F7)),  # 347
        ("itembox_1up_amy",   "amy",      3, (0x0000, 0x0000, 0x0B9F, 0x0FFF), (0x0000, 0x05AF, 0x000F, 0x00FF)),  # 348
    ]
    assert len(obj_frames) == 346, f"Expected character 1-UP monitors at 346, got {len(obj_frames)}"
    for iname, cname, ic_var, cpal_a, cpal_b in char_1up_specs:
        ic_grid, ic_pal = decode_sonicn_oam_sprite(app, app_code_off, chr4, 706, ic_var, 0)
        iofr = composite_itembox_1up_char(
            item_shell_grid, item_shell_pal, ic_grid, ic_pal,
            cpal_a, cpal_b, spr_pals[5], cname, 5, 24, 24
        )
        iofr["name"] = iname
        assert 0 < len(iofr["cells"]) <= 20, f"1-UP monitor {iname} cells={len(iofr['cells'])} out of budget"
        obj_frames.append(iofr)
        obj_frame_start.append(len(obj_cell_dx))
        obj_frame_count.append(len(iofr["cells"]))
        for cell in iofr["cells"]:
            obj_cell_dx.append(cell["dx"])
            obj_cell_dy.append(cell["dy"])
            obj_cell_pal.append(cell["pal"])
            obj_tile_words.extend(cell["words"])

    # IMZ Moving Spring on Ice Platform (indices 349..350: SA1_ANIM_SPRING_PLATFORM_4 aid 526).
    # Split cleanly at the retail origin row y=oy so the spring top uses IMZ PAL 4 (red/silver)
    # and the ice-crystal platform block beneath uses IMZ PAL 13 (deep blue/cyan/snow white).
    assert len(obj_frames) == 349, f"Expected IMZ spring platforms at 349, got {len(obj_frames)}"
    imz_pal_spr = zone_spr_pal_map["imz"][4]
    imz_pal_ice = zone_spr_pal_map["imz"][13]
    for sname, svar, sfi, top_h in (
        ("imz_spr_plat",     1, 0, 16),  # 349: SA1_ANIM_SPRING_PLATFORM_4 v1 retracted on ice platform
        ("imz_spr_plat_ext", 0, 2, 24),  # 350: SA1_ANIM_SPRING_PLATFORM_4 v0 extended on ice platform
    ):
        sgrid, spal12, _sox, soy = decode_sonicn_oam_sprite(
            app, app_code_off, chr4, 526, svar, sfi, return_origin=True
        )
        top_src = sgrid[:soy]
        bot_src = sgrid[soy:]
        top_ds = downsample_grid_clean(top_src, spal12, 24, top_h)
        bot_ds = downsample_grid_clean(bot_src, spal12, 24, 16)
        tot_h = top_h + 16
        ms_cells = []
        for part_grid, part_pal, part_slot, y_off in (
            (top_ds, imz_pal_spr, 4, -tot_h),
            (bot_ds, imz_pal_ice, 13, -16),
        ):
            ph = len(part_grid)
            pw = len(part_grid[0])
            for ty in range(0, ph, 8):
                for tx in range(0, pw, 8):
                    cols64 = []
                    has_px = False
                    for r in range(8):
                        for c in range(8):
                            ci = part_grid[ty + r][tx + c]
                            if ci == 0:
                                cols64.append(-1)
                            else:
                                cols64.append(spal12[ci])
                                has_px = True
                    if not has_px:
                        continue
                    _, idx64 = quantize_tile_to_best_pal(cols64, [part_pal])
                    ms_cells.append({
                        "dx": tx - 12,
                        "dy": y_off + ty,
                        "pal": part_slot,
                        "words": encode_k2ge_tile(idx64),
                    })
        ms_fr = {"name": sname, "cells": ms_cells}
        assert 0 < len(ms_cells) <= 15, f"IMZ spring platform {sname} cells={len(ms_cells)} out of budget"
        obj_frames.append(ms_fr)
        obj_frame_start.append(len(obj_cell_dx))
        obj_frame_count.append(len(ms_cells))
        for cell in ms_cells:
            obj_cell_dx.append(cell["dx"])
            obj_cell_dy.append(cell["dy"])
            obj_cell_pal.append(cell["pal"])
            obj_tile_words.extend(cell["words"])

    # Dedicated 5-Ring (351) and Random ?-Ring (352) monitors (SA1 aid 705 shell + 706 v9/v8 icons).
    # Base extraction emits canonical placeholders; sprite_studio overrides layer the red-trimmed shell on top.
    assert len(obj_frames) == 351, f"Expected ring monitor variants at 351, got {len(obj_frames)}"
    for rname, icon_var in (("item_rings_5", 9), ("item_rings_rand", 8)):
        rgrid, rpal = decode_sonicn_oam_sprite(app, app_code_off, chr4, 706, icon_var, 0)
        rofr = composite_itembox_rgb(
            item_shell_grid, item_shell_pal, rgrid, rpal,
            spr_pals[4], 4, 24, 24
        )
        rofr["name"] = rname
        obj_frames.append(rofr)
        obj_frame_start.append(len(obj_cell_dx))
        obj_frame_count.append(len(rofr["cells"]))
        for cell in rofr["cells"]:
            obj_cell_dx.append(cell["dx"])
            obj_cell_dy.append(cell["dy"])
            obj_cell_pal.append(cell["pal"])
            obj_tile_words.extend(cell["words"])

    # Sonic Insta-Shield mid-air attack crescent flash (indices 353..356: SA1_CHAR_ANIM_50 v1 f1/f2/f3/f4).
    # Extracted directly from sonicn.app; map bright flash core (idx 1..3) strictly to pure white (px=3, 0xFFF)
    # on shared PAL 5 and drop faint trailing shadow pixels (idx >= 4) so zero dark-blue wisps trail Sonic.
    assert len(obj_frames) == 353, f"Expected Sonic instashield flash at 353, got {len(obj_frames)}"
    for iname, ifi in (
        ("instashield_0", 1),  # 353: initial crescent slash whip
        ("instashield_1", 2),  # 354: full bright crescent flash
        ("instashield_2", 3),  # 355: wrapping bright crescent arc
        ("instashield_3", 4),  # 356: sweeping follow-through crescent
    ):
        igrid, _ipal12 = decode_sonicn_oam_sprite(app, app_code_off, chr4, 50, 1, ifi)
        ih = len(igrid)
        iw = len(igrid[0])
        ox_c = iw // 2
        oy_c = ih // 2
        icells = []
        for ty in range(0, ih, 8):
            for tx in range(0, iw, 8):
                idx64 = []
                has_px = False
                for r in range(8):
                    for c in range(8):
                        ci = igrid[ty + r][tx + c] if (ty + r < ih and tx + c < iw) else 0
                        if 1 <= ci <= 3:
                            idx64.append(3)  # pure white 0xFFF in shared PAL 5
                            has_px = True
                        else:
                            idx64.append(0)
                if not has_px:
                    continue
                icells.append({
                    "dx": tx - ox_c,
                    "dy": ty - oy_c,
                    "pal": 5,
                    "words": encode_k2ge_tile(idx64),
                })
        iofr = {"name": iname, "cells": icells}
        assert 0 < len(iofr["cells"]) <= 16, f"Insta-shield flash {iname} cells={len(iofr['cells'])} out of budget"
        obj_frames.append(iofr)
        obj_frame_start.append(len(obj_cell_dx))
        obj_frame_count.append(len(iofr["cells"]))
        for cell in iofr["cells"]:
            obj_cell_dx.append(cell["dx"])
            obj_cell_dy.append(cell["dy"])
            obj_cell_pal.append(cell["pal"])
            obj_tile_words.extend(cell["words"])

    boss1_oam_cells = (
        len(obj_frames[19]["cells"])
        + len(obj_frames[20]["cells"])
        + 5 * len(obj_frames[21]["cells"])
    )
    assert boss1_oam_cells <= 36, f"Boss 1 simultaneous OAM cells {boss1_oam_cells} exceeds K2GE zero-flicker budget (36)!"
    print(
        f"[extract] Boss 1 (Egg Hammer Tank II): SCR2 chassis=0 + eggman={len(obj_frames[19]['cells'])} + "
        f"hammer={len(obj_frames[20]['cells'])} + 5*seg={5 * len(obj_frames[21]['cells'])} = {boss1_oam_cells}/36 cells"
    )

    boss2_egg_cells = max(len(obj_frames[i]["cells"]) for i in range(88, 91))
    assert boss2_egg_cells <= 36, f"Boss 2 simultaneous cells {boss2_egg_cells} exceeds K2GE zero-flicker budget (36)!"
    print(f"[extract] Boss 2 (Egg Press): SCR2 chassis=0 + eggman={boss2_egg_cells} = {boss2_egg_cells}/36 cells")

    boss3_egg_cells = max(len(obj_frames[i]["cells"]) for i in range(122, 125))
    boss3_ball_cells = len(obj_frames[125]["cells"])
    boss3_cells = boss3_egg_cells + boss3_ball_cells
    assert boss3_cells <= 36, f"Boss 3 simultaneous cells {boss3_cells} exceeds K2GE zero-flicker budget (36)!"
    print(
        f"[extract] Boss 3 (Egg Ball): SCR2 chassis=0 + eggman={boss3_egg_cells} + "
        f"spikeball={boss3_ball_cells} = {boss3_cells}/36 cells"
    )

    boss4_egg_cells = max(len(obj_frames[i]["cells"]) for i in range(150, 153))
    boss4_cells = boss4_egg_cells + 2 * len(obj_frames[153]["cells"])
    assert boss4_cells <= 36, f"Boss 4 simultaneous cells {boss4_cells} exceeds K2GE zero-flicker budget (36)!"
    print(
        f"[extract] Boss 4 (Egg Spider): SCR2 chassis=0 + eggman={boss4_egg_cells} + "
        f"2*icicle={2 * len(obj_frames[153]['cells'])} = {boss4_cells}/36 cells"
    )

    # Render contact sheet preview of extracted Zone 4 badniks, IAs, and Boss 4 sprites
    z4_cols = 6
    z4_rows = (len(z4_specs) + z4_cols - 1) // z4_cols
    z4_sheet = Image.new("RGBA", (z4_cols * 44, z4_rows * 44), (24, 36, 56, 255))
    z4_px = z4_sheet.load()
    for idx_off in range(len(z4_specs)):
        ofr = obj_frames[128 + idx_off]
        cx = (idx_off % z4_cols) * 44 + 22
        cy = (idx_off // z4_cols) * 44 + 28
        for cell in ofr["cells"]:
            cpal = imz_spr_pals[cell["pal"]]
            bx = cx + cell["dx"]
            by = cy + cell["dy"]
            for ly in range(8):
                for lx in range(8):
                    ci = (cell["words"][ly] >> (14 - lx * 2)) & 3
                    if ci != 0 and 0 <= bx + lx < z4_sheet.width and 0 <= by + ly < z4_sheet.height:
                        r, g, b = k2ge_to_rgb8(cpal[ci])
                        z4_px[bx + lx, by + ly] = (r, g, b, 255)
    z4_sheet.resize((z4_sheet.width * 3, z4_sheet.height * 3), Image.NEAREST).save(out_prev / "imz_z4_sprites_3x.png")

    boss5_body_max = max(len(obj_frames[i]["cells"]) for i in list(range(186, 202)) + list(range(320, 346)))
    boss5_rocket_cells = len(obj_frames[202]["cells"])
    boss5_cells = boss5_body_max + 2 * boss5_rocket_cells
    assert boss5_cells <= 36, f"Boss 5 simultaneous cells {boss5_cells} exceeds K2GE zero-flicker budget (36)!"
    print(
        f"[extract] Boss 5 (Mecha Knuckles): peak_body={boss5_body_max} + "
        f"2*rocket={2 * boss5_rocket_cells} = {boss5_cells} cells (budget 36)"
    )

    # Render dedicated 3x preview of all 34 reworked dual-layer Boss 5 Phase 1 sprites
    b5p1_ids = list(range(186, 194)) + list(range(320, 346))
    b5_cols = 9
    b5_rows = (len(b5p1_ids) + b5_cols - 1) // b5_cols
    b5_cw, b5_ch = 48, 48
    b5_sheet = Image.new("RGBA", (b5_cols * b5_cw, b5_rows * b5_ch), (24, 36, 56, 255))
    b5_px = b5_sheet.load()
    for pi_i, sid in enumerate(b5p1_ids):
        ofr = obj_frames[sid]
        cx = (pi_i % b5_cols) * b5_cw + b5_cw // 2
        cy = (pi_i // b5_cols) * b5_ch + b5_ch - 6
        if "spin" in ofr["name"] or "sdash" in ofr["name"] or "glide" in ofr["name"]:
            cy = (pi_i // b5_cols) * b5_ch + b5_ch // 2
        for cell in ofr["cells"]:
            cpal = aiz_spr_pals[cell["pal"]]
            bx = cx + cell["dx"]
            by = cy + cell["dy"]
            for ly in range(8):
                for lx in range(8):
                    ci = (cell["words"][ly] >> (14 - lx * 2)) & 3
                    if ci != 0 and 0 <= bx + lx < b5_sheet.width and 0 <= by + ly < b5_sheet.height:
                        r, g, b = k2ge_to_rgb8(cpal[ci])
                        b5_px[bx + lx, by + ly] = (r, g, b, 255)
    b5_sheet.resize((b5_sheet.width * 3, b5_sheet.height * 3), Image.NEAREST).save(out_prev / "boss5_p1_rework_3x.png")

    # Render 3x contact sheet preview of extracted Zone 5 badniks, IAs, and Boss 5 sprites
    z5_cols = 8
    z5_rows = (len(z5_specs) + z5_cols - 1) // z5_cols
    z5_cell_w, z5_cell_h = 52, 56
    z5_sheet = Image.new("RGBA", (z5_cols * z5_cell_w, z5_rows * z5_cell_h), (24, 36, 56, 255))
    z5_px = z5_sheet.load()
    for idx_off in range(len(z5_specs)):
        ofr = obj_frames[154 + idx_off]
        x0 = (idx_off % z5_cols) * z5_cell_w
        y0 = (idx_off // z5_cols) * z5_cell_h
        for gx in range(x0, x0 + z5_cell_w):
            z5_px[gx, y0] = (44, 62, 90, 255)
        for gy in range(y0, y0 + z5_cell_h):
            z5_px[x0, gy] = (44, 62, 90, 255)
        cx = x0 + z5_cell_w // 2
        anchor = z5_specs[idx_off][5]
        cy = y0 + (z5_cell_h - 4) if anchor == "bottom" else (y0 + z5_cell_h // 2)
        for cell in ofr["cells"]:
            cpal = aiz_spr_pals[cell["pal"]]
            bx = cx + cell["dx"]
            by = cy + cell["dy"]
            for ly in range(8):
                for lx in range(8):
                    ci = (cell["words"][ly] >> (14 - lx * 2)) & 3
                    if ci != 0 and 0 <= bx + lx < z5_sheet.width and 0 <= by + ly < z5_sheet.height:
                        r, g, b = k2ge_to_rgb8(cpal[ci])
                        z5_px[bx + lx, by + ly] = (r, g, b, 255)
    z5_sheet.resize((z5_sheet.width * 3, z5_sheet.height * 3), Image.NEAREST).save(out_prev / "aiz_sprites_3x.png")

    boss6_egg_cells = max(len(obj_frames[i]["cells"]) for i in range(247, 250))
    boss6_seg_cells = len(obj_frames[250]["cells"])
    boss6_laser_cells = len(obj_frames[252]["cells"])
    # Chassis moves to SCR2 (0 OAM cells); on 160px wide NGPC screen, at most 5 visible segments (20 cells)
    boss6_cells = boss6_egg_cells + boss6_laser_cells + 5 * boss6_seg_cells
    assert boss6_cells <= 36, f"Boss 6 simultaneous cells {boss6_cells} exceeds K2GE zero-flicker budget (36)!"
    print(
        f"[extract] Boss 6 (Egg Snake): SCR2 chassis=0 + eggman={boss6_egg_cells} + "
        f"laser={boss6_laser_cells} + 5*seg={5 * boss6_seg_cells} = {boss6_cells}/36 cells"
    )

    # Render 3x contact sheet preview of extracted Zone 6 badniks, IAs, and Boss 6 sprites
    z6_cols = 8
    z6_rows = (len(z6_specs) + z6_cols - 1) // z6_cols
    z6_cell_w, z6_cell_h = 56, 56
    z6_sheet = Image.new("RGBA", (z6_cols * z6_cell_w, z6_rows * z6_cell_h), (24, 36, 56, 255))
    z6_px = z6_sheet.load()
    for idx_off in range(len(z6_specs)):
        ofr = obj_frames[204 + idx_off]
        x0 = (idx_off % z6_cols) * z6_cell_w
        y0 = (idx_off // z6_cols) * z6_cell_h
        for gx in range(x0, x0 + z6_cell_w):
            z6_px[gx, y0] = (44, 62, 90, 255)
        for gy in range(y0, y0 + z6_cell_h):
            z6_px[x0, gy] = (44, 62, 90, 255)
        cx = x0 + z6_cell_w // 2
        anchor = z6_specs[idx_off][5]
        cy = y0 + (z6_cell_h - 4) if anchor == "bottom" else (y0 + z6_cell_h // 2)
        for cell in ofr["cells"]:
            cpal = z6_spr_pals[cell["pal"]]
            bx = cx + cell["dx"]
            by = cy + cell["dy"]
            for ly in range(8):
                for lx in range(8):
                    ci = (cell["words"][ly] >> (14 - lx * 2)) & 3
                    if ci != 0 and 0 <= bx + lx < z6_sheet.width and 0 <= by + ly < z6_sheet.height:
                        r, g, b = k2ge_to_rgb8(cpal[ci])
                        z6_px[bx + lx, by + ly] = (r, g, b, 255)
    z6_sheet.resize((z6_sheet.width * 3, z6_sheet.height * 3), Image.NEAREST).save(out_prev / "z6_sprites_3x.png")

    # Verify peak simultaneous OAM budgets (<= 36 cells) for all Zone 7 & Moon Zone bosses
    z7_base = 257
    moon_base = 290
    bossx1_cells = (
        max(len(obj_frames[i]["cells"]) for i in range(259, 262))
        + len(obj_frames[262]["cells"])
        + len(obj_frames[263]["cells"])
        + 4 * len(obj_frames[264]["cells"])
        + max(len(obj_frames[265]["cells"]), len(obj_frames[266]["cells"]))
    )
    assert bossx1_cells <= 36, f"Boss X1 simultaneous cells {bossx1_cells} exceeds 36!"
    print(f"[extract] Boss X1 (Egg Wrecker): SCR2 chassis=0, peak simultaneous = {bossx1_cells}/36 cells")

    bossx2_combat_cells = (
        max(len(obj_frames[i]["cells"]) for i in range(268, 271))
        + max(len(obj_frames[271]["cells"]), len(obj_frames[272]["cells"]))
        + 2 * max(len(obj_frames[273]["cells"]), len(obj_frames[274]["cells"]))
    )
    bossx2_defeat_wheels = 4 * max(len(obj_frames[273]["cells"]), len(obj_frames[274]["cells"]))
    assert bossx2_combat_cells <= 36, f"Boss X2 combat cells {bossx2_combat_cells} exceeds 36!"
    assert bossx2_defeat_wheels <= 36, f"Boss X2 defeat detached wheels {bossx2_defeat_wheels} exceeds 36!"
    print(
        f"[extract] Boss X2 (Egg Drillster): SCR2 chassis=0, combat (eggman + drill + 2 near wheels) = "
        f"{bossx2_combat_cells}/36 cells, defeat (4 detached wheels) = {bossx2_defeat_wheels}/36 cells"
    )

    bossx3_cells = (
        max(len(obj_frames[i]["cells"]) for i in range(277, 281))
        + max(len(obj_frames[i]["cells"]) for i in range(281, 286))
        + max(len(obj_frames[286]["cells"]), len(obj_frames[287]["cells"]))
        + 4 * max(len(obj_frames[288]["cells"]), len(obj_frames[289]["cells"]))
    )
    assert bossx3_cells <= 36, f"Boss X3 simultaneous cells {bossx3_cells} exceeds 36!"
    print(
        f"[extract] Boss X3 (Egg X): SCR2 chassis=0, peak simultaneous = {bossx3_cells}/36 cells "
        f"({bossx3_cells - max(len(obj_frames[i]['cells']) for i in range(277, 281))}/36 with Eggman culled)"
    )

    bossxtra_cells = (
        max(len(obj_frames[293]["cells"]), len(obj_frames[294]["cells"]))
        + max(len(obj_frames[295]["cells"]), len(obj_frames[296]["cells"]))
        + max(len(obj_frames[297]["cells"]), len(obj_frames[298]["cells"]))
        + 2 * len(obj_frames[299]["cells"])
        + len(obj_frames[300]["cells"])
        + max(len(obj_frames[302]["cells"]), len(obj_frames[304]["cells"]) + len(obj_frames[305]["cells"]), len(obj_frames[306]["cells"]))
    )
    assert bossxtra_cells <= 36, f"Extra Boss Super Egg Robo simultaneous cells {bossxtra_cells} exceeds 36!"
    print(f"[extract] Extra Boss (Super Egg Robo): peak simultaneous = {bossxtra_cells}/36 cells")

    # Render 3x contact sheet preview of extracted Zone 7 X-Zone sprites (257..289)
    z7_cols = 8
    z7_rows = (len(z7_specs) + z7_cols - 1) // z7_cols
    z7_cw, z7_ch = 56, 56
    z7_sheet = Image.new("RGBA", (z7_cols * z7_cw, z7_rows * z7_ch), (24, 36, 56, 255))
    z7_px = z7_sheet.load()
    for idx_off in range(len(z7_specs)):
        ofr = obj_frames[z7_base + idx_off]
        x0 = (idx_off % z7_cols) * z7_cw
        y0 = (idx_off // z7_cols) * z7_ch
        for gx in range(x0, x0 + z7_cw):
            z7_px[gx, y0] = (44, 62, 90, 255)
        for gy in range(y0, y0 + z7_ch):
            z7_px[x0, gy] = (44, 62, 90, 255)
        cx = x0 + z7_cw // 2
        anchor = z7_specs[idx_off][5]
        cy = y0 + (z7_ch - 6) if anchor == "bottom" else (y0 + z7_ch // 2)
        for cell in ofr["cells"]:
            cpal = z7_spr_pals[cell["pal"]]
            bx = cx + cell["dx"]
            by = cy + cell["dy"]
            for ly in range(8):
                for lx in range(8):
                    ci = (cell["words"][ly] >> (14 - lx * 2)) & 3
                    if ci != 0 and 0 <= bx + lx < z7_sheet.width and 0 <= by + ly < z7_sheet.height:
                        r, g, b = k2ge_to_rgb8(cpal[ci])
                        z7_px[bx + lx, by + ly] = (r, g, b, 255)
    z7_sheet.resize((z7_sheet.width * 3, z7_sheet.height * 3), Image.NEAREST).save(out_prev / "z7_sprites_3x.png")

    # Render 3x contact sheet preview of Moon Zone sprites (290..308) + Super Sonic frames (69..79)
    moon_entries = [(obj_frames[moon_base + i], moon_specs[i][5]) for i in range(len(moon_specs))]
    moon_entries += [(fr, "center") for fr in supersonic_frames]
    m_cols = 8
    m_rows = (len(moon_entries) + m_cols - 1) // m_cols
    m_cw, m_ch = 56, 56
    m_sheet = Image.new("RGBA", (m_cols * m_cw, m_rows * m_ch), (16, 20, 38, 255))
    m_px = m_sheet.load()
    for idx_off, (ofr, anchor) in enumerate(moon_entries):
        x0 = (idx_off % m_cols) * m_cw
        y0 = (idx_off // m_cols) * m_ch
        for gx in range(x0, x0 + m_cw):
            m_px[gx, y0] = (40, 48, 82, 255)
        for gy in range(y0, y0 + m_ch):
            m_px[x0, gy] = (40, 48, 82, 255)
        cx = x0 + m_cw // 2
        cy = y0 + (m_ch - 6) if anchor == "bottom" else (y0 + m_ch // 2)
        for cell in ofr["cells"]:
            cpal = moon_spr_pals[cell["pal"]]
            bx = cx + cell["dx"]
            by = cy + cell["dy"]
            for ly in range(8):
                for lx in range(8):
                    ci = (cell["words"][ly] >> (14 - lx * 2)) & 3
                    if ci != 0 and 0 <= bx + lx < m_sheet.width and 0 <= by + ly < m_sheet.height:
                        r, g, b = k2ge_to_rgb8(cpal[ci])
                        m_px[bx + lx, by + ly] = (r, g, b, 255)
    m_sheet.resize((m_sheet.width * 3, m_sheet.height * 3), Image.NEAREST).save(out_prev / "moon_sprites_3x.png")

    # Render 3x contact sheet of all 6 power-up monitors, both shields, and reassigned former-PAL-7 sprites
    pw_items = [
        (7, spr_pals, "bottom"),       # itembox 10-ring
        (45, spr_pals, "bottom"),      # itembox normal shield (green)
        (255, spr_pals, "bottom"),     # itembox magnetic shield (blue)
        (256, spr_pals, "bottom"),     # itembox invincibility (gold)
        (46, spr_pals, "bottom"),      # itembox speed shoes (red)
        (47, spr_pals, "bottom"),      # itembox 1-up (blue)
        (17, spr_pals, "center"),      # normal shield aura (PAL 7 green)
        (91, spr_pals, "center"),      # magnetic shield aura (PAL 5 blue)
        (10, spr_pals, "center"),      # buzzer (PAL 2)
        (64, sbz_spr_pals, "center"),  # sbz_tentou (PAL 6)
        (95, cpz_spr_pals, "bottom"),  # cpz_slot (PAL 12)
        (132, imz_spr_pals, "center"), # imz_drisame (PAL 15)
        (168, aiz_spr_pals, "center"), # aiz_run_wheel (PAL 2)
        (231, z6_spr_pals, "center"),  # z6_propeller (PAL 10)
        (252, z6_spr_pals, "center"),  # boss6_laser (PAL 10)
        (16, spr_pals, "center"),      # explosion (PAL 8 intact check)
    ]
    pw_cols = 8
    pw_rows = (len(pw_items) + pw_cols - 1) // pw_cols
    pw_cw, pw_ch = 52, 48
    pw_sheet = Image.new("RGBA", (pw_cols * pw_cw, pw_rows * pw_ch), (24, 36, 56, 255))
    pw_px = pw_sheet.load()
    for idx_off, (sidx, zpals, anchor) in enumerate(pw_items):
        ofr = obj_frames[sidx]
        x0 = (idx_off % pw_cols) * pw_cw
        y0 = (idx_off // pw_cols) * pw_ch
        for gx in range(x0, x0 + pw_cw):
            pw_px[gx, y0] = (44, 62, 90, 255)
        for gy in range(y0, y0 + pw_ch):
            pw_px[x0, gy] = (44, 62, 90, 255)
        cx = x0 + pw_cw // 2
        cy = y0 + (pw_ch - 6) if anchor == "bottom" else (y0 + pw_ch // 2)
        for cell in ofr["cells"]:
            cpal = zpals[cell["pal"]]
            bx = cx + cell["dx"]
            by = cy + cell["dy"]
            for ly in range(8):
                for lx in range(8):
                    ci = (cell["words"][ly] >> (14 - lx * 2)) & 3
                    if ci != 0 and 0 <= bx + lx < pw_sheet.width and 0 <= by + ly < pw_sheet.height:
                        r, g, b = k2ge_to_rgb8(cpal[ci])
                        pw_px[bx + lx, by + ly] = (r, g, b, 255)
    pw_sheet.resize((pw_sheet.width * 3, pw_sheet.height * 3), Image.NEAREST).save(out_prev / "powerup_monitors_shields_3x.png")

    # Render quick preview of extracted retail shields (OBJ_SPR_SHIELD & OBJ_SPR_MAG_SHIELD)
    for sh_idx, sh_fn in ((17, "shield_normal_k2ge_3x.png"), (91, "shield_magnetic_k2ge_3x.png")):
        sh_img = Image.new("RGBA", (32, 32), (0, 0, 0, 0))
        spx = sh_img.load()
        for cell in obj_frames[sh_idx]["cells"]:
            cpal = spr_pals[cell["pal"]]
            bx = 16 + cell["dx"]
            by = 16 + cell["dy"]
            for ly in range(8):
                for lx in range(8):
                    ci = (cell["words"][ly] >> (14 - lx * 2)) & 3
                    if ci != 0 and 0 <= bx + lx < 32 and 0 <= by + ly < 32:
                        r, g, b = k2ge_to_rgb8(cpal[ci])
                        spx[bx + lx, by + ly] = (r, g, b, 255)
        sh_img.resize((96, 96), Image.NEAREST).save(out_prev / sh_fn)

    assert len(obj_frames) <= 1024, f"Object sprite count {len(obj_frames)} exceeds 1024 (sn_u16 spr_id sanity cap)!"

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
    flat_scr1_pals = [c for p in nghz_scr1_pals for c in p]
    flat_spr_pals  = [c for p in spr_pals for c in p]
    flat_sbz_spr_pals = [c for p in sbz_spr_pals for c in p]
    flat_cpz_spr_pals = [c for p in cpz_spr_pals for c in p]
    flat_imz_spr_pals = [c for p in imz_spr_pals for c in p]
    flat_aiz_spr_pals = [c for p in aiz_spr_pals for c in p]
    flat_z6_spr_pals  = [c for p in z6_spr_pals for c in p]
    flat_z7_spr_pals  = [c for p in z7_spr_pals for c in p]
    flat_moon_spr_pals = [c for p in moon_spr_pals for c in p]
    flat_supersonic_pal_a = list(supersonic_pal_a)
    flat_supersonic_pal_b = list(supersonic_pal_b)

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
    with zipfile.ZipFile(sa2_zip_path, "r") as zf_life:
        sonic_life_icon_words = extract_sonic_life_icon_5tiles(zf_life)

    with open(out_gen / "nghz_act1_gfx.h", "w", encoding="utf-8", newline="\n") as f:
        f.write(f"""#ifndef NGHZ_ACT1_GFX_H
#define NGHZ_ACT1_GFX_H

#include "../../src/core/sn_types.h"

#define NGHZ1_BG_BACKDROP_COLOR 0x{bg_backdrop_k2ge:04X}u
#define NGHZ1_ROM_FG_TILE_COUNT {rom_fg_tile_count}u
#define NGHZ1_SCR1_PAL_COUNT    {len(nghz_scr1_pals)}u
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
extern const sn_u16 g_imz_spr_pals[{len(flat_imz_spr_pals)}];
extern const sn_u16 g_aiz_spr_pals[{len(flat_aiz_spr_pals)}];
extern const sn_u16 g_z6_spr_pals[{len(flat_z6_spr_pals)}];
extern const sn_u16 g_z7_spr_pals[{len(flat_z7_spr_pals)}];
extern const sn_u16 g_moon_spr_pals[{len(flat_moon_spr_pals)}];
extern const sn_u16 g_supersonic_pal_a[{len(flat_supersonic_pal_a)}];
extern const sn_u16 g_supersonic_pal_b[{len(flat_supersonic_pal_b)}];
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
extern const sn_u16 g_sonic_life_icon_tiles[{len(sonic_life_icon_words)}];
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
            format_c_array_u16("g_imz_spr_pals", flat_imz_spr_pals, 4),
            format_c_array_u16("g_aiz_spr_pals", flat_aiz_spr_pals, 4),
            format_c_array_u16("g_z6_spr_pals", flat_z6_spr_pals, 4),
            format_c_array_u16("g_z7_spr_pals", flat_z7_spr_pals, 4),
            format_c_array_u16("g_moon_spr_pals", flat_moon_spr_pals, 4),
            format_c_array_u16("g_supersonic_pal_a", flat_supersonic_pal_a, 4),
            format_c_array_u16("g_supersonic_pal_b", flat_supersonic_pal_b, 4),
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
            format_c_array_u16("g_sonic_life_icon_tiles", sonic_life_icon_words, 8),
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
#define OBJ_SPR_IMZ_YUKIMARU_0  128u
#define OBJ_SPR_IMZ_YUKIMARU_1  129u
#define OBJ_SPR_IMZ_YUKIMARU_W  130u
#define OBJ_SPR_IMZ_SNOWBALL    131u
#define OBJ_SPR_IMZ_DRISAME_0   132u
#define OBJ_SPR_IMZ_DRISAME_1   133u
#define OBJ_SPR_IMZ_DRISAME_ICE 134u
#define OBJ_SPR_IMZ_KURAA_0     135u
#define OBJ_SPR_IMZ_KURAA_1     136u
#define OBJ_SPR_IMZ_KURAA_ZAP   137u
#define OBJ_SPR_IMZ_PEN_0       138u
#define OBJ_SPR_IMZ_PEN_1       139u
#define OBJ_SPR_IMZ_PEN_PROJ    140u
#define OBJ_SPR_IMZ_PLAT_HORZ   141u
#define OBJ_SPR_IMZ_PLAT_SQ     142u
#define OBJ_SPR_IMZ_SKATING_STN 143u
#define OBJ_SPR_IMZ_ICE_BLOCK   144u
#define OBJ_SPR_IMZ_AIR_BUBBLE  145u
#define OBJ_SPR_BOSS4_WALK0     146u
#define OBJ_SPR_BOSS4_WALK1     147u
#define OBJ_SPR_BOSS4_SHAKE     148u
#define OBJ_SPR_BOSS4_BODY      149u
#define OBJ_SPR_BOSS4_EGGMAN    150u
#define OBJ_SPR_BOSS4_EGG_LAUGH 151u
#define OBJ_SPR_BOSS4_EGG_HURT  152u
#define OBJ_SPR_BOSS4_ICICLE    153u
#define OBJ_SPR_AIZ_LEON_0      154u
#define OBJ_SPR_AIZ_LEON_1      155u
#define OBJ_SPR_AIZ_LEON_ATK    156u
#define OBJ_SPR_AIZ_WAMU_HEAD   157u
#define OBJ_SPR_AIZ_WAMU_BODY   158u
#define OBJ_SPR_AIZ_WAMU_TAIL   159u
#define OBJ_SPR_AIZ_PLAT_HORZ   160u
#define OBJ_SPR_AIZ_PLAT_LONG_V 161u
#define OBJ_SPR_AIZ_PLAT_LONG_H 162u
#define OBJ_SPR_AIZ_PLAT_SPK_UP 163u
#define OBJ_SPR_AIZ_PLAT_SPK_DN 164u
#define OBJ_SPR_AIZ_SPR_PLAT    165u
#define OBJ_SPR_AIZ_SPR_PLAT_EX 166u
#define OBJ_SPR_AIZ_IRON_BALL   167u
#define OBJ_SPR_AIZ_RUN_WHEEL_0 168u
#define OBJ_SPR_AIZ_RUN_WHEEL_1 169u
#define OBJ_SPR_AIZ_BOUNCE_BLK  170u
#define OBJ_SPR_AIZ_PLAT_ARROW  171u
#define OBJ_SPR_AIZ_LIFT_ROPE   172u
#define OBJ_SPR_AIZ_LIFT_HANDLE 173u
#define OBJ_SPR_AIZ_BOWL_0      174u
#define OBJ_SPR_AIZ_BOWL_1      175u
#define OBJ_SPR_AIZ_SKATING_STN 176u
#define OBJ_SPR_AIZ_WATER_SPL_0 177u
#define OBJ_SPR_AIZ_WATER_SPL_1 178u
#define OBJ_SPR_AIZ_TORCH_0     179u
#define OBJ_SPR_AIZ_TORCH_1     180u
#define OBJ_SPR_AIZ_BOULDER     181u
#define OBJ_SPR_AIZ_BREAK_WALL  182u
#define OBJ_SPR_AIZ_BOOST_STEEP 183u
#define OBJ_SPR_AIZ_MUD_SPLASH  184u
#define OBJ_SPR_AIZ_DEBRIS      185u
#define OBJ_SPR_BOSS5_P1_ACT    186u
#define OBJ_SPR_BOSS5_P1_IDLE   187u
#define OBJ_SPR_BOSS5_P1_SPIN   188u
#define OBJ_SPR_BOSS5_P1_GLIDE  189u
#define OBJ_SPR_BOSS5_P1_COVER  190u
#define OBJ_SPR_BOSS5_P1_PUNCH  191u
#define OBJ_SPR_BOSS5_P1_HIT    192u
#define OBJ_SPR_BOSS5_P1_GROUND 193u
#define OBJ_SPR_BOSS5_P2_IDLE   194u
#define OBJ_SPR_BOSS5_P2_SPIN   195u
#define OBJ_SPR_BOSS5_P2_GLIDE  196u
#define OBJ_SPR_BOSS5_P2_COVER  197u
#define OBJ_SPR_BOSS5_P2_LAUNCH 198u
#define OBJ_SPR_BOSS5_P2_HIT    199u
#define OBJ_SPR_BOSS5_P2_DEF0   200u
#define OBJ_SPR_BOSS5_P2_DEF1   201u
#define OBJ_SPR_BOSS5_ROCKET    202u
#define OBJ_SPR_BOSS5_PART      203u
#define OBJ_SPR_Z6_MIRROR_0     204u
#define OBJ_SPR_Z6_MIRROR_1     205u
#define OBJ_SPR_Z6_MIRROR_ATK   206u
#define OBJ_SPR_Z6_OCT_0        207u
#define OBJ_SPR_Z6_OCT_ATK      208u
#define OBJ_SPR_Z6_PLASMA_0     209u
#define OBJ_SPR_Z6_PLASMA_1     210u
#define OBJ_SPR_Z6_BOOST_VERT   211u
#define OBJ_SPR_Z6_PLAT_H_A1    212u
#define OBJ_SPR_Z6_PLAT_SQ_A1   213u
#define OBJ_SPR_Z6_PLAT_LG_A1   214u
#define OBJ_SPR_Z6_BOUNCE_A1    215u
#define OBJ_SPR_Z6_PLAT_H_A2    216u
#define OBJ_SPR_Z6_PLAT_SQ_A2   217u
#define OBJ_SPR_Z6_PLAT_LG_A2   218u
#define OBJ_SPR_Z6_BOUNCE_A2    219u
#define OBJ_SPR_Z6_CRUMBLE_A2   220u
#define OBJ_SPR_Z6_SPR_PLAT     221u
#define OBJ_SPR_Z6_SPR_PLAT_EX  222u
#define OBJ_SPR_Z6_IRON_BALL    223u
#define OBJ_SPR_Z6_ANTIGRAV     224u
#define OBJ_SPR_Z6_FERRIS_HUB   225u
#define OBJ_SPR_Z6_FERRIS_SEG   226u
#define OBJ_SPR_Z6_SPKBAR_UP    227u
#define OBJ_SPR_Z6_SPKBAR_MID   228u
#define OBJ_SPR_Z6_CONV_W       229u
#define OBJ_SPR_Z6_CONV_S       230u
#define OBJ_SPR_Z6_PROPELLER_0  231u
#define OBJ_SPR_Z6_PROPELLER_1  232u
#define OBJ_SPR_Z6_PIPE_A1_ENV  233u
#define OBJ_SPR_Z6_PIPE_A1_EXV  234u
#define OBJ_SPR_Z6_PIPE_A1_ENH  235u
#define OBJ_SPR_Z6_PIPE_A1_EXH  236u
#define OBJ_SPR_Z6_PIPE_A2_ENH  237u
#define OBJ_SPR_Z6_PIPE_A2_EXH  238u
#define OBJ_SPR_Z6_PIPE_A2_ENV  239u
#define OBJ_SPR_Z6_PIPE_A2_EXV  240u
#define OBJ_SPR_Z6_AIR_CORNER   241u
#define OBJ_SPR_Z6_BREAK_WALL   242u
#define OBJ_SPR_Z6_DEBRIS       243u
#define OBJ_SPR_BOSS6_BODY      244u
#define OBJ_SPR_BOSS6_FLIP_ARM  245u
#define OBJ_SPR_BOSS6_FLIP_COCK 246u
#define OBJ_SPR_BOSS6_EGGMAN    247u
#define OBJ_SPR_BOSS6_EGG_LAUGH 248u
#define OBJ_SPR_BOSS6_EGG_HURT  249u
#define OBJ_SPR_BOSS6_SEG       250u
#define OBJ_SPR_BOSS6_SPIKE     251u
#define OBJ_SPR_BOSS6_LASER     252u
#define OBJ_SPR_BOSS6_PROJ_0    253u
#define OBJ_SPR_BOSS6_PROJ_1    254u
#define OBJ_SPR_ITEM_MAG_SHIELD 255u
#define OBJ_SPR_ITEM_INVINC     256u
#define OBJ_SPR_Z7_FALL_BLOCK   257u
#define OBJ_SPR_BOSSX1_BODY     258u
#define OBJ_SPR_BOSSX1_EGGMAN   259u
#define OBJ_SPR_BOSSX1_EGG_LAUGH 260u
#define OBJ_SPR_BOSSX1_EGG_HURT 261u
#define OBJ_SPR_BOSSX1_THRUST   262u
#define OBJ_SPR_BOSSX1_MOUNT    263u
#define OBJ_SPR_BOSSX1_CHAIN    264u
#define OBJ_SPR_BOSSX1_BALL_0   265u
#define OBJ_SPR_BOSSX1_BALL_1   266u
#define OBJ_SPR_BOSSX2_BODY     267u
#define OBJ_SPR_BOSSX2_EGGMAN   268u
#define OBJ_SPR_BOSSX2_EGG_LAUGH 269u
#define OBJ_SPR_BOSSX2_EGG_HURT 270u
#define OBJ_SPR_BOSSX2_DRILL_0  271u
#define OBJ_SPR_BOSSX2_DRILL_1  272u
#define OBJ_SPR_BOSSX2_WHEEL_0  273u
#define OBJ_SPR_BOSSX2_WHEEL_1  274u
#define OBJ_SPR_BOSSX3_BODY_0   275u
#define OBJ_SPR_BOSSX3_BODY_1   276u
#define OBJ_SPR_BOSSX3_EGGMAN   277u
#define OBJ_SPR_BOSSX3_EGG_GRIN 278u
#define OBJ_SPR_BOSSX3_EGG_HURT 279u
#define OBJ_SPR_BOSSX3_EGG_LAUGH 280u
#define OBJ_SPR_BOSSX3_ROT_IDLE 281u
#define OBJ_SPR_BOSSX3_ROT_LASER 282u
#define OBJ_SPR_BOSSX3_ROT_PORT 283u
#define OBJ_SPR_BOSSX3_ROT_SPIKE 284u
#define OBJ_SPR_BOSSX3_ROT_ORB  285u
#define OBJ_SPR_BOSSX3_HAND_0   286u
#define OBJ_SPR_BOSSX3_HAND_1   287u
#define OBJ_SPR_BOSSX3_RING     288u
#define OBJ_SPR_BOSSX3_ORB      289u
#define OBJ_SPR_SUPER_DASH_0    290u
#define OBJ_SPR_SUPER_DASH_1    291u
#define OBJ_SPR_SUPER_SPARKLE   292u
#define OBJ_SPR_XTRA_TORSO_0    293u
#define OBJ_SPR_XTRA_TORSO_1    294u
#define OBJ_SPR_XTRA_HEAD_0     295u
#define OBJ_SPR_XTRA_HEAD_1     296u
#define OBJ_SPR_XTRA_ARM_0      297u
#define OBJ_SPR_XTRA_ARM_1      298u
#define OBJ_SPR_XTRA_ARM_JOINT  299u
#define OBJ_SPR_XTRA_LEG        300u
#define OBJ_SPR_XTRA_CAPSULE    301u
#define OBJ_SPR_XTRA_CAP_OPEN   302u
#define OBJ_SPR_XTRA_CAP_PART   303u
#define OBJ_SPR_XTRA_LASER      304u
#define OBJ_SPR_XTRA_CHARGE     305u
#define OBJ_SPR_XTRA_ROCK_LG    306u
#define OBJ_SPR_XTRA_ROCK_MD    307u
#define OBJ_SPR_XTRA_ROCK_SM    308u
#define OBJ_SPR_CHAOS_EMERALD   309u
#define OBJ_SPR_SPINDASH_DUST_0 310u
#define OBJ_SPR_SPINDASH_DUST_1 311u
#define OBJ_SPR_SPINDASH_BIG_0  312u
#define OBJ_SPR_SPINDASH_BIG_1  313u
#define OBJ_SPR_GRIND_SPARK_0   314u
#define OBJ_SPR_GRIND_SPARK_1   315u
#define OBJ_SPR_INVINC_SPARKLE_0 316u
#define OBJ_SPR_INVINC_SPARKLE_1 317u
#define OBJ_SPR_CPZ_FLIPPER_V   318u
#define OBJ_SPR_CPZ_FLIPPER_V_KICK 319u
#define OBJ_SPR_BOSS5_P1_ACT2_0 320u
#define OBJ_SPR_BOSS5_P1_ACT2_1 321u
#define OBJ_SPR_BOSS5_P1_ACT2_2 322u
#define OBJ_SPR_BOSS5_P1_ACT2_3 323u
#define OBJ_SPR_BOSS5_P1_IDLE_1 324u
#define OBJ_SPR_BOSS5_P1_IDLE_2 325u
#define OBJ_SPR_BOSS5_P1_SPIN_1 326u
#define OBJ_SPR_BOSS5_P1_SPIN_2 327u
#define OBJ_SPR_BOSS5_P1_SPIN_3 328u
#define OBJ_SPR_BOSS5_P1_SDASH_0 329u
#define OBJ_SPR_BOSS5_P1_SDASH_1 330u
#define OBJ_SPR_BOSS5_P1_GLIDE_1 331u
#define OBJ_SPR_BOSS5_P1_LAND_0 332u
#define OBJ_SPR_BOSS5_P1_LAND_1 333u
#define OBJ_SPR_BOSS5_P1_LAND2_0 334u
#define OBJ_SPR_BOSS5_P1_LAND2_1 335u
#define OBJ_SPR_BOSS5_P1_COVER_0 336u
#define OBJ_SPR_BOSS5_P1_PUNCH_0 337u
#define OBJ_SPR_BOSS5_P1_PUNCH_1 338u
#define OBJ_SPR_BOSS5_P1_PUNCH2_0 339u
#define OBJ_SPR_BOSS5_P1_PUNCH2_1 340u
#define OBJ_SPR_BOSS5_P1_PUNCH2_2 341u
#define OBJ_SPR_BOSS5_P1_HIT_0  342u
#define OBJ_SPR_BOSS5_P1_HIT_2  343u
#define OBJ_SPR_BOSS5_P1_GROUND_0 344u
#define OBJ_SPR_BOSS5_P1_GROUND_2 345u
#define OBJ_SPR_ITEMBOX_1UP_TAILS 346u
#define OBJ_SPR_ITEMBOX_1UP_KNUX  347u
#define OBJ_SPR_ITEMBOX_1UP_AMY   348u
#define OBJ_SPR_IMZ_SPR_PLAT      349u
#define OBJ_SPR_IMZ_SPR_PLAT_EX   350u
#define OBJ_SPR_ITEM_RINGS_5      351u
#define OBJ_SPR_ITEM_RINGS_RAND   352u
#define OBJ_SPR_INSTASHIELD_0     353u
#define OBJ_SPR_INSTASHIELD_1     354u
#define OBJ_SPR_INSTASHIELD_2     355u
#define OBJ_SPR_INSTASHIELD_3     356u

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
            "scr1_count": len(nghz_scr1_pals),
            "scr1_hash16": nghz_scr1_meta["palette_hash16"],
            "scr2_count": 0,
            "spr_count": len(spr_pals),
            "spr_hash16": nghz_spr_meta["palette_hash16"],
            "backdrop_k2ge": f"0x{bg_backdrop_k2ge:04X}",
        },
        "dv001_removed_interactables": {
            "nghz_act1": act1_removed_ias,
            "nghz_act2": act2_removed_ias,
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

    # Stamp standardized SHA-256 provenance headers onto all 12 generated files
    app_path = retail_root / "system/apps/sonicn/sonicn.app"
    etc_path = retail_root / "system/apps/sonicn/etcdata.bin"
    chr4_path = retail_root / "system/apps/sonicn/action_char4.bin"
    chr8_path = retail_root / "system/apps/sonicn/action_char8.bin"
    coll_srcs = [(etc_path, sha_etc), (app_path, sha_app)]
    gfx_srcs = [(etc_path, sha_etc), (chr4_path, sha_chr4), (chr8_path, sha_chr8), (app_path, sha_app), kpal.DEFAULT_OVERRIDES_PATH, sa2_zip_path]
    ent_srcs = [(etc_path, sha_etc), (chr4_path, sha_chr4), (chr8_path, sha_chr8), (app_path, sha_app), kpal.DEFAULT_OVERRIDES_PATH, sa2_zip_path]
    for fn, srcs, notes in [
        ("nghz_act1_coll.h", coll_srcs, None),
        ("nghz_act1_coll.c", coll_srcs, None),
        ("nghz_act2_coll.h", coll_srcs, None),
        ("nghz_act2_coll.c", coll_srcs, None),
        ("nghz_act1_gfx.h", gfx_srcs, None),
        ("nghz_act1_gfx.c", gfx_srcs, None),
        ("nghz_act2_gfx.h", gfx_srcs, None),
        ("nghz_act2_gfx.c", gfx_srcs, None),
        ("nghz_act1_entities.h", ent_srcs, act1_ent_notes),
        ("nghz_act1_entities.c", ent_srcs, act1_ent_notes),
        ("nghz_act2_entities.h", ent_srcs, act2_ent_notes),
        ("nghz_act2_entities.c", ent_srcs, act2_ent_notes),
    ]:
        provenance.stamp(out_gen / fn, srcs, generator="tools/extract_nghz_assets.py", notes=notes)

    # Preview Sonic with extended lookahead framing (X = 48 on 160x152 screen -> 112px forward visibility!)
    y_spawn = find_surface_y(112, 280)
    cam_x0 = 112 - 48
    cam_y0 = max(0, y_spawn - 92)
    u0 = render_k2ge_preview(
        out_prev / "nghz_act1_spawn_160x152.png",
        cam_x0, cam_y0, bg_backdrop_k2ge, rom_fg_pool.tiles,
        nghz_scr1_pals, spr_pals, fg_meta_tuples, comp_map,
        sonic_frames[0], 112 - cam_x0, (y_spawn - 16) - cam_y0,
        ring_frames[0], [(164 - cam_x0, y_spawn - 12 - cam_y0), (184 - cam_x0, y_spawn - 12 - cam_y0)],
    )

    y_hill = find_surface_y(680, 280)
    cam_x1 = 680 - 48
    cam_y1 = max(0, y_hill - 92)
    u1 = render_k2ge_preview(
        out_prev / "nghz_act1_run_160x152.png",
        cam_x1, cam_y1, bg_backdrop_k2ge, rom_fg_pool.tiles,
        nghz_scr1_pals, spr_pals, fg_meta_tuples, comp_map,
        sonic_frames[5], 680 - cam_x1, (y_hill - 16) - cam_y1,
        ring_frames[1], [(736 - cam_x1, y_hill - 16 - cam_y1), (756 - cam_x1, y_hill - 24 - cam_y1)],
    )

    print(f"[extract] Previews rendered (spawn active FG tiles={u0}, run active FG tiles={u1})")
    try:
        import sprite_studio
        sprite_studio.apply_saved_overrides(("nghz_gfx", "nghz_ent", "hud_life"))
    except Exception as exc:
        print(f"[extract] Warning: sprite_studio override pass skipped: {exc}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
