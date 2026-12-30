#!/usr/bin/env python3
"""
extract_tails_assets.py - Extract playable Tails dual-layer 6-color K2GE
sprites (105 frames) and 16x16 dual-palette HUD life icon directly from canonical
hash-verified sources into Chip 1 (f_const2).

Inputs (verified against manifests/canonical_sonicn_v1.0.14.sha256 & SHA-256):
  - reference/sonicn/retail_v1.0.14/system/apps/sonicn/sonicn.app
  - reference/sonicn/retail_v1.0.14/system/apps/sonicn/action_char4.bin
  - reference/sonic_advance/sa2-main.zip (strictly in memory for Tails.png life icon)

Outputs (generated locally under build/, placed in Chip 1 f_const2):
  - build/gen_assets/tails_gfx.h
  - build/gen_assets/tails_gfx.c
  - build/ngpc_preview/tails_sprites_3x.png
"""
from __future__ import annotations

import io
import pathlib
import struct
import sys
import zipfile
from typing import Dict, List, Sequence, Tuple

from PIL import Image

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_ROOT / "tools"))

import extract_nghz_assets as ex
import provenance

SA2_ZIP = REPO_ROOT / "reference" / "sonic_advance" / "sa2-main.zip"
GEN_DIR = REPO_ROOT / "build" / "gen_assets"
PREV_DIR = REPO_ROOT / "build" / "ngpc_preview"

CHIP1_PRAGMA_BEGIN = """#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
#pragma section const f_const2
#endif"""

CHIP1_PRAGMA_END = """#if !defined(__GNUC__) && !defined(_MSC_VER) && !defined(SN_HOST_BUILD) && !defined(SN_HOST_TEST)
#pragma section const f_const
#endif"""

TAILS_MAX_CELLS_BUDGET = 31  # Matches NGHZ1_SONIC_MAX_CELLS (VRAM 320..350)
TAILS_MAX_PER_SCANLINE = 16  # K2GE per-scanline sprite limit


def decode_sonicn_oam_with_origin(
    app: bytes,
    code_off: int,
    chr4: bytes,
    aid: int,
    variant: int = 0,
    frame_idx: int = 0,
) -> Tuple[List[List[int]], List[int], int, int]:
    """Decode retail SonicN OAM sprite frame (full 160-word script) plus canonical SpriteOffset (ox, oy)."""
    def rd_va(va: int, fmt: str):
        return struct.unpack_from(fmt, app, code_off + (va - 0x10000000))

    vtab_va = rd_va(ex.VA_SPR_ANIMS + aid * 4, "<I")[0]
    scr_va = rd_va(vtab_va + variant * 4, "<I")[0]
    cmds = rd_va(scr_va, "<512I")
    tile_idx = 0
    pal_id = 0
    frames: List[Tuple[int, int, int]] = []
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
    dim_tab_va = rd_va(ex.VA_SPR_DIMS + aid * 4, "<I")[0]
    oam_idx_f, num_sub, w, h, ox, oy = rd_va(dim_tab_va + oam_fi * 12, "<4H2h")
    oam_idx = (oam_idx_f >> 8) & 0xFF
    oam_tab_va = rd_va(ex.VA_SPR_OAM + aid * 4, "<I")[0]

    grid = [[0] * w for _ in range(h)]
    for s in range(num_sub):
        a0, a1, a2 = rd_va(oam_tab_va + (oam_idx + s) * 6, "<3H")
        sw, sh = ex.OAM_DIMS_TABLE[((a0 >> 14) & 3, (a1 >> 14) & 3)]
        soy = a0 & 0xFF
        sox = a1 & 0x1FF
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
                            gx, gy = sox + lx, soy + ly
                            if 0 <= gx < w and 0 <= gy < h:
                                grid[gy][gx] = ci

    pal_raw = rd_va(ex.VA_SPR_PALS + p_id * 32, "<16H")
    pal16_k2ge = [ex.bgr555_to_k2ge(c) for c in pal_raw]
    return grid, pal16_k2ge, ox, oy


def extract_dual_layer_tails_grid(
    grid: List[List[int]],
    tails_pal12: Sequence[int],
    anchor_x: int,
    anchor_y: int,
) -> Dict:
    """
    Split a decoded 4bpp Tails pixel grid into K2GE Dual-Layer 6-Color sprites:
      - Layer A (PAL_SPR 0): Dark outline/pupils (idx 1 = 0x111),
                             Golden-orange fur   (idx 2 = 0x2BF),
                             White muzzle/tails  (idx 3 = 0xFFF)
      - Layer B (PAL_SPR 1): Warm dark orange    (idx 1 = 0x15B),
                             Bright red sneakers (idx 2 = 0x22F),
                             Sky-blue eyes       (idx 3 = 0xF90)

    Searches optimal 8x8 tile phase (0..7 x 0..7) to minimize total cells. If a wide
    frame still exceeds 31 cells, demotes only the sparsest non-eye/non-shoe Layer B
    shading cells into Layer A idx 1 so eye/pupil pixels and shoes are never dropped.
    """
    pal_a = (0, tails_pal12[12], tails_pal12[3], tails_pal12[13])
    pal_b = (0, tails_pal12[4], tails_pal12[11], tails_pal12[6])

    layer_a_map = {
        1: 3, 2: 2, 3: 2, 5: 3, 8: 3, 9: 1, 12: 1, 13: 3, 14: 1, 15: 2,
    }
    layer_b_map = {
        4: 1, 6: 3, 7: 3, 10: 2, 11: 2,
    }
    protected_b = (6, 7, 10, 11)

    h = len(grid)
    w = len(grid[0])
    g = [row[:] for row in grid]
    specks_pruned = ex.prune_detached_specks(g, max_speck_px=3)

    min_x, max_x, min_y, max_y = w, -1, h, -1
    for y in range(h):
        for x in range(w):
            if g[y][x] != 0:
                if x < min_x: min_x = x
                if x > max_x: max_x = x
                if y < min_y: min_y = y
                if y > max_y: max_y = y

    best = None
    for oy in range(8):
        for ox in range(8):
            sy = min_y - oy
            sx = min_x - ox
            ca = []
            cb = []
            for ty in range(sy, max_y + 1, 8):
                for tx in range(sx, max_x + 1, 8):
                    idx_a = [0] * 64
                    idx_b = [0] * 64
                    has_a = False
                    has_b = False
                    nb_px = 0
                    has_key_b = False
                    for r in range(8):
                        gy = ty + r
                        if not (0 <= gy < h):
                            continue
                        for c in range(8):
                            gx = tx + c
                            if not (0 <= gx < w):
                                continue
                            p = g[gy][gx]
                            if p in layer_a_map:
                                idx_a[r * 8 + c] = layer_a_map[p]
                                has_a = True
                            elif p in layer_b_map:
                                idx_b[r * 8 + c] = layer_b_map[p]
                                has_b = True
                                nb_px += 1
                                if p in protected_b:
                                    has_key_b = True
                    if has_a:
                        ca.append((tx, ty, idx_a))
                    if has_b:
                        cb.append((tx, ty, idx_b, nb_px, has_key_b))
            tot = len(ca) + len(cb)
            # Also track worst scanline sprite count for tie-breaking
            sl_max = 0
            for y_check in range(min_y, max_y + 1):
                cnt = 0
                for tx, ty, _ in ca:
                    if ty <= y_check < ty + 8:
                        cnt += 1
                for tx, ty, _, _, _ in cb:
                    if ty <= y_check < ty + 8:
                        cnt += 1
                if cnt > sl_max:
                    sl_max = cnt
            score = (1 if sl_max > TAILS_MAX_PER_SCANLINE else 0, tot, sl_max)
            if best is None or score < best[0]:
                best = (score, ca, cb)

    assert best is not None
    _score, ca, cb = best

    # Budget guard: keep strictly <= 31 cells and <= 16 sprites/scanline
    # by folding lowest-pixel non-eye/non-shoe Layer B shading tiles into Layer A idx 1.
    amap = {(tx, ty): ia for tx, ty, ia in ca}

    def max_scanline() -> int:
        m = 0
        for y_check in range(min_y, max_y + 1):
            cnt = 0
            for tx, ty, _ in ca:
                if ty <= y_check < ty + 8:
                    cnt += 1
            for tx, ty, _, _, _ in cb:
                if ty <= y_check < ty + 8:
                    cnt += 1
            if cnt > m:
                m = cnt
        return m

    while (len(ca) + len(cb) > TAILS_MAX_CELLS_BUDGET or max_scanline() > TAILS_MAX_PER_SCANLINE) and cb:
        # Prefer folding cells that already share a Layer A tile at (tx, ty) so total drops by 1
        cb.sort(key=lambda t: (1 if t[4] else 0, 0 if (t[0], t[1]) in amap else 1, t[3]))
        tx, ty, ib, _nb, _key = cb.pop(0)
        if (tx, ty) not in amap:
            ia = [0] * 64
            ca.append((tx, ty, ia))
            amap[(tx, ty)] = ia
        ia = amap[(tx, ty)]
        for k in range(64):
            if ib[k] != 0 and ia[k] == 0:
                # Fold warm orange fur shadow (Layer B idx 1) into orange fur (Layer A idx 2),
                # never into near-black outline (idx 1), so wide frames keep clean fur contours.
                ia[k] = 2 if ib[k] == 1 else 1

    # Emit in row-major order (Layer A + Layer B interleaved per tile, matching Sonic/Knuckles)
    bmap = {(tx, ty): ib for tx, ty, ib, _, _ in cb}
    coords = sorted(set(amap.keys()) | set(bmap.keys()), key=lambda t: (t[1], t[0]))
    cells = []
    for tx, ty in coords:
        if (tx, ty) in amap:
            cells.append({
                "dx": tx - anchor_x,
                "dy": ty - anchor_y,
                "pal": 0,
                "words": ex.encode_k2ge_tile(amap[(tx, ty)]),
            })
        if (tx, ty) in bmap:
            cells.append({
                "dx": tx - anchor_x,
                "dy": ty - anchor_y,
                "pal": 1,
                "words": ex.encode_k2ge_tile(bmap[(tx, ty)]),
            })

    return {
        "pal_a": pal_a,
        "pal_b": pal_b,
        "cells": cells,
        "specks_pruned": specks_pruned,
        "max_scanline": max_scanline(),
    }


def extract_tails_life_icon_5tiles(zf: zipfile.ZipFile) -> List[int]:
    """
    Extract Tails' 16x16 dual-palette HUD life icon from
    sa2-main/graphics/sa1/ui/icon_lives/Tails.png into the exact 5-tile layout
    at VRAM 459..463 used by _ngpc_emit_hud_oam:
      - Tiles 0..3 (PAL 0): 16x16 golden fur + white muzzle/cheeks + crisp dark ear/face outline
      - Tile 4     (PAL 1): 8x8 overlay at (x=+6, y=+8) for bright sky-blue eyes + warm fur shading
    Flipped horizontally to face right (matching Sonic's and Knuckles' life icons).
    """
    im = Image.open(io.BytesIO(zf.read("sa2-main/graphics/sa1/ui/icon_lives/Tails.png")))
    px = im.load()
    grid = [[px[15 - x, y] for x in range(16)] for y in range(16)]

    # Tails.png indices: 0=bg, 2=mid orange, 3=bright yellow-orange, 4=dark orange-brown outline,
    # 5=light blue-white muzzle shade, 6=bright blue eyes, 9=mid grey shade, 12=dark outline/pupil, 13=white
    # On Tiles 0..3 (PAL 0), map idx 4 to outline (1) outside Tile 4's overlay so ears stay cleanly outlined.
    # Inside Tile 4's overlay (x=6..13, y=8..15), move blue eyes (6) and warm shade (4) to PAL 1.
    la_map = {2: 2, 3: 2, 4: 1, 5: 3, 9: 1, 12: 1, 13: 3}
    lb_map = {4: 1, 6: 3, 7: 3, 10: 2, 11: 2}

    words: List[int] = []
    # Tiles 0..3: Layer A (PAL 0) in 2x2 order (TL, TR, BL, BR)
    for ty in (0, 8):
        for tx in (0, 8):
            idx64 = [0] * 64
            for r in range(8):
                gy = ty + r
                for c in range(8):
                    gx = tx + c
                    p = grid[gy][gx]
                    # Leave Layer B blue eyes / overlay-zone warm shade transparent in Layer A
                    # so PAL 1 tile 4 renders cleanly without fighting Layer A.
                    if 6 <= gx < 14 and 8 <= gy < 16 and p in lb_map:
                        continue
                    if p in la_map:
                        idx64[r * 8 + c] = la_map[p]
            words.extend(ex.encode_k2ge_tile(idx64))

    # Tile 4: Layer B (PAL 1) overlay anchored at (x=+6, y=+8), matching _ngpc_emit_hud_oam slot (12, 106)
    idx_b = [0] * 64
    for r in range(8):
        gy = 8 + r
        for c in range(8):
            gx = 6 + c
            if gx < 16 and gy < 16:
                p = grid[gy][gx]
                if p in lb_map:
                    idx_b[r * 8 + c] = lb_map[p]
    words.extend(ex.encode_k2ge_tile(idx_b))
    assert len(words) == 40
    return words


def main() -> int:
    retail_root = REPO_ROOT / "reference" / "sonicn" / "retail_v1.0.14"
    canon = ex.load_canonical_manifest(REPO_ROOT)
    app, sha_app = ex.verify_and_load(retail_root, "system/apps/sonicn/sonicn.app", canon)
    chr4, sha_chr4 = ex.verify_and_load(retail_root, "system/apps/sonicn/action_char4.bin", canon)
    app_code_off = struct.unpack_from("<I", app, 25 * 4)[0]

    if not SA2_ZIP.is_file():
        raise FileNotFoundError(f"Missing {SA2_ZIP}")
    zip_sha = provenance.sha256_file(SA2_ZIP)

    # Read canonical Tails palette (pal_id = 2) directly from sonicn.app
    pal_raw = struct.unpack_from("<16H", app, app_code_off + (ex.VA_SPR_PALS + 2 * 32 - 0x10000000))
    tails_pal12 = [ex.bgr555_to_k2ge(c) for c in pal_raw]

    # Frame layout matches Sonic/Knuckles SN_FRAME_* indices 0..31, 40..68, and 80..85,
    # placing Ground Tail Swipe at 32..39 + 79, Propeller Flight/Turn/Tired at 69..78,
    # Underwater Swim/Turn/Tired at 86..95, and Standing Idle wag/blink loop at 96..104.
    # Each tuple: (name, aid, var, fi, anchor_mode)
    tails_specs: List[Tuple[str, int, int, int, str]] = [
        ("idle_0",         99, 0, 0, "retail"),      #   0: SN_FRAME_IDLE (wag 0)
        ("walk_0",        103, 0, 0, "retail"),      #   1: SN_FRAME_WALK0
        ("walk_1",        103, 0, 1, "retail"),      #   2
        ("walk_2",        103, 0, 2, "retail"),      #   3
        ("walk_3",        103, 0, 3, "retail"),      #   4
        ("walk_4",        103, 0, 4, "retail"),      #   5
        ("walk_5",        103, 0, 5, "retail"),      #   6
        ("walk_6",        103, 0, 6, "retail"),      #   7
        ("walk_7",        103, 0, 7, "retail"),      #   8
        ("run_0",         104, 0, 0, "retail"),      #   9: SN_FRAME_RUN0
        ("run_1",         104, 0, 2, "retail"),      #  10
        ("run_2",         104, 0, 4, "retail"),      #  11
        ("run_3",         104, 0, 6, "retail"),      #  12
        ("spin_0",        107, 0, 0, "retail"),      #  13: SN_FRAME_SPIN0
        ("spin_1",        107, 0, 1, "retail"),      #  14
        ("spin_2",        107, 0, 2, "retail"),      #  15
        ("spin_3",        107, 0, 3, "retail"),      #  16
        ("wall_run_0",    104, 0, 0, "wall_right"),  #  17: SN_FRAME_WALL_RUN0 (rotated 90 CCW)
        ("wall_run_1",    104, 0, 2, "wall_right"),  #  18
        ("wall_run_2",    104, 0, 4, "wall_right"),  #  19
        ("wall_run_3",    104, 0, 6, "wall_right"),  #  20
        ("peelout_0",     104, 0, 1, "retail"),      #  21: SN_FRAME_PEELOUT0
        ("peelout_1",     104, 0, 3, "retail"),      #  22
        ("peelout_2",     104, 0, 5, "retail"),      #  23
        ("peelout_3",     104, 0, 7, "retail"),      #  24
        ("idle_excl",     100, 0, 1, "retail"),      #  25: SN_FRAME_IDLE_EXCL (yawn windup)
        ("idle_tap0",     100, 0, 3, "retail"),      #  26: SN_FRAME_IDLE_TAP0 (yawn open)
        ("idle_tap1",     100, 0, 6, "retail"),      #  27: SN_FRAME_IDLE_TAP1 (sleepy blink)
        ("crouch",        102, 0, 2, "retail"),      #  28: SN_FRAME_CROUCH
        ("lookup",        101, 0, 2, "retail"),      #  29: SN_FRAME_LOOKUP
        ("spindash_0",    117, 0, 0, "retail"),      #  30: SN_FRAME_SPINDASH
        ("spindash_1",    117, 0, 2, "retail"),      #  31: SN_FRAME_SPINDASH1
        ("swipe_0",       149, 0, 0, "retail"),      #  32: SN_TFRAME_SWIPE0 (tail swipe windup 0)
        ("swipe_1",       149, 0, 1, "retail"),      #  33: SN_TFRAME_SWIPE1 (windup 1)
        ("swipe_2",       149, 0, 2, "retail"),      #  34: SN_TFRAME_SWIPE2 (turn back)
        ("swipe_3",       149, 0, 3, "retail"),      #  35: SN_TFRAME_SWIPE3 (hb1 active: -20..-6)
        ("swipe_4",       149, 0, 4, "retail"),      #  36: SN_TFRAME_SWIPE4 (hb1 active: -48..-12)
        ("swipe_5",       149, 0, 5, "retail"),      #  37: SN_TFRAME_SWIPE5 (hb1 active: -40..-14)
        ("swipe_6",       149, 0, 6, "retail"),      #  38: SN_TFRAME_SWIPE6 (recovery 0)
        ("swipe_7",       149, 0, 7, "retail"),      #  39: SN_TFRAME_SWIPE7 (recovery 1)
        ("skid_0",        106, 0, 0, "retail"),      #  40: SN_FRAME_SKID
        ("skid_1",        106, 0, 2, "retail"),      #  41: SN_FRAME_SKID1
        ("spring_up_0",   109, 0, 0, "retail"),      #  42: SN_FRAME_SPRING_UP0
        ("spring_up_1",   109, 0, 2, "retail"),      #  43: SN_FRAME_SPRING_UP1
        ("spring_flip_0", 110, 0, 0, "retail"),      #  44: SN_FRAME_SPRING_FLIP0
        ("spring_flip_1", 110, 0, 2, "retail"),      #  45
        ("spring_flip_2", 110, 0, 4, "retail"),      #  46
        ("spring_flip_3", 110, 0, 6, "retail"),      #  47
        ("spring_spin_0", 124, 0, 0, "retail"),      #  48: SN_FRAME_SPRING_SPIN0
        ("spring_spin_1", 124, 0, 1, "retail"),      #  49
        ("spring_spin_2", 124, 0, 2, "retail"),      #  50
        ("spring_spin_3", 124, 0, 3, "retail"),      #  51
        ("air_fall_0",    109, 2, 0, "retail"),      #  52: SN_FRAME_AIR_FALL0 (SA1 CHARSTATE_19)
        ("air_fall_1",    109, 2, 2, "retail"),      #  53: SN_FRAME_AIR_FALL1 (SA1 CHARSTATE_19)
        ("grind_0",       106, 0, 1, "retail"),      #  54: SN_FRAME_GRIND
        ("grind_1",       106, 0, 3, "retail"),      #  55: SN_FRAME_GRIND1
        ("balance_fwd0",  112, 0, 1, "retail"),      #  56: SN_FRAME_BALANCE_FWD0
        ("balance_fwd1",  112, 0, 3, "retail"),      #  57: SN_FRAME_BALANCE_FWD1
        ("balance_bwd0",  113, 0, 1, "retail"),      #  58: SN_FRAME_BALANCE_BWD0
        ("balance_bwd1",  113, 0, 3, "retail"),      #  59: SN_FRAME_BALANCE_BWD1
        ("push_0",        111, 0, 1, "retail"),      #  60: SN_FRAME_PUSH0
        ("push_1",        111, 0, 3, "retail"),      #  61: SN_FRAME_PUSH1
        ("hurt_0",        118, 0, 0, "retail"),      #  62: SN_FRAME_HURT0
        ("hurt_1",        118, 0, 2, "retail"),      #  63: SN_FRAME_HURT1
        ("victory_0",     121, 0, 6, "retail"),      #  64: SN_FRAME_VICTORY0
        ("victory_1",     121, 0, 8, "retail"),      #  65: SN_FRAME_VICTORY1
        ("death",         120, 0, 0, "retail"),      #  66: SN_FRAME_DEATH
        ("hang_0",        142, 0, 0, "retail"),      #  67: SN_FRAME_HANG0
        ("hang_1",        142, 0, 2, "retail"),      #  68: SN_FRAME_HANG1
        ("fly_0",         155, 0, 0, "retail"),      #  69: SN_TFRAME_FLY0 (propeller flight 0)
        ("fly_1",         155, 0, 1, "retail"),      #  70: SN_TFRAME_FLY1
        ("fly_2",         155, 0, 2, "retail"),      #  71: SN_TFRAME_FLY2
        ("fly_3",         155, 0, 3, "retail"),      #  72: SN_TFRAME_FLY3
        ("fly_turn_0",    156, 0, 0, "retail"),      #  73: SN_TFRAME_FLY_TURN0
        ("fly_turn_1",    156, 0, 1, "retail"),      #  74: SN_TFRAME_FLY_TURN1
        ("fly_tired_0",   157, 0, 0, "retail"),      #  75: SN_TFRAME_FLY_TIRED0
        ("fly_tired_1",   157, 0, 2, "retail"),      #  76: SN_TFRAME_FLY_TIRED1
        ("fly_tired_2",   157, 0, 4, "retail"),      #  77: SN_TFRAME_FLY_TIRED2
        ("fly_tired_3",   157, 0, 6, "retail"),      #  78: SN_TFRAME_FLY_TIRED3
        ("swipe_8",       149, 0, 8, "retail"),      #  79: SN_TFRAME_SWIPE8 (recovery 2)
        ("victory_spin0", 121, 0, 0, "retail"),      #  80: SN_FRAME_VICTORY_SPIN0
        ("victory_spin1", 121, 0, 1, "retail"),      #  81
        ("victory_spin2", 121, 0, 2, "retail"),      #  82
        ("victory_spin3", 121, 0, 3, "retail"),      #  83
        ("victory_spin4", 121, 0, 4, "retail"),      #  84
        ("victory_spin5", 121, 0, 5, "retail"),      #  85: SN_FRAME_VICTORY_SPIN5
        ("swim_0",        145, 0, 0, "retail"),      #  86: SN_TFRAME_SWIM0
        ("swim_1",        145, 0, 2, "retail"),      #  87: SN_TFRAME_SWIM1
        ("swim_2",        145, 0, 4, "retail"),      #  88: SN_TFRAME_SWIM2
        ("swim_3",        145, 0, 6, "retail"),      #  89: SN_TFRAME_SWIM3
        ("swim_turn_0",   146, 0, 0, "retail"),      #  90: SN_TFRAME_SWIM_TURN0
        ("swim_turn_1",   146, 0, 1, "retail"),      #  91: SN_TFRAME_SWIM_TURN1
        ("swim_tired_0",  147, 0, 0, "retail"),      #  92: SN_TFRAME_SWIM_TIRED0
        ("swim_tired_1",  147, 0, 2, "retail"),      #  93: SN_TFRAME_SWIM_TIRED1
        ("swim_tired_2",  147, 0, 4, "retail"),      #  94: SN_TFRAME_SWIM_TIRED2
        ("swim_tired_3",  147, 0, 6, "retail"),      #  95: SN_TFRAME_SWIM_TIRED3
        ("idle_1",         99, 0, 1, "retail"),      #  96: SN_TFRAME_IDLE1 (wag 1)
        ("idle_2",         99, 0, 2, "retail"),      #  97: SN_TFRAME_IDLE2 (wag 2)
        ("idle_3",         99, 0, 3, "retail"),      #  98: SN_TFRAME_IDLE3 (wag 3)
        ("idle_4",         99, 0, 4, "retail"),      #  99: SN_TFRAME_IDLE4 (wag 4)
        ("idle_5",         99, 0, 5, "retail"),      # 100: SN_TFRAME_IDLE5 (wag 5)
        ("idle_6",         99, 0, 6, "retail"),      # 101: SN_TFRAME_IDLE6 (wag 6)
        ("idle_7",         99, 0, 7, "retail"),      # 102: SN_TFRAME_IDLE7 (wag 7)
        ("idle_blink0",    99, 0, 9, "retail"),      # 103: SN_TFRAME_IDLE_BLINK0 (oam_fi 8)
        ("idle_blink1",    99, 0, 10, "retail"),     # 104: SN_TFRAME_IDLE_BLINK1 (oam_fi 9)
        # Retail SA1 HalfPipe wall-run animations (aid 135 v0/v1/v2 x 8 frames -> indices 105..128)
        ("hp_init_0",     135, 0, 0, "retail"),      # 105: SN_TFRAME_HP_INIT0
        ("hp_init_1",     135, 0, 1, "retail"),      # 106
        ("hp_init_2",     135, 0, 2, "retail"),      # 107
        ("hp_init_3",     135, 0, 3, "retail"),      # 108
        ("hp_init_4",     135, 0, 4, "retail"),      # 109
        ("hp_init_5",     135, 0, 5, "retail"),      # 110
        ("hp_init_6",     135, 0, 6, "retail"),      # 111
        ("hp_init_7",     135, 0, 7, "retail"),      # 112
        ("hp_towall_0",   135, 1, 0, "retail"),      # 113: SN_TFRAME_HP_TOWALL0
        ("hp_towall_1",   135, 1, 1, "retail"),      # 114
        ("hp_towall_2",   135, 1, 2, "retail"),      # 115
        ("hp_towall_3",   135, 1, 3, "retail"),      # 116
        ("hp_towall_4",   135, 1, 4, "retail"),      # 117
        ("hp_towall_5",   135, 1, 5, "retail"),      # 118
        ("hp_towall_6",   135, 1, 6, "retail"),      # 119
        ("hp_towall_7",   135, 1, 7, "retail"),      # 120
        ("hp_onwall_0",   135, 2, 0, "retail"),      # 121: SN_TFRAME_HP_ONWALL0
        ("hp_onwall_1",   135, 2, 1, "retail"),      # 122
        ("hp_onwall_2",   135, 2, 2, "retail"),      # 123
        ("hp_onwall_3",   135, 2, 3, "retail"),      # 124
        ("hp_onwall_4",   135, 2, 4, "retail"),      # 125
        ("hp_onwall_5",   135, 2, 5, "retail"),      # 126
        ("hp_onwall_6",   135, 2, 6, "retail"),      # 127
        ("hp_onwall_7",   135, 2, 7, "retail"),      # 128
    ]

    frames: List[Dict] = []
    max_cells = 0
    max_sl = 0
    for name, aid, var, fi, anchor in tails_specs:
        grid, _pal16, ox, oy = decode_sonicn_oam_with_origin(app, app_code_off, chr4, aid, var, fi)
        if anchor == "wall_right":
            # Flip facing-left run frame to facing-right, then rotate 90 deg CCW -> feet on +X wall
            gh, gw = len(grid), len(grid[0])
            right_grid = [row[::-1] for row in grid]
            grid = [[right_grid[nx][gw - 1 - ny] for nx in range(gh)] for ny in range(gw)]
            ys = [y for y in range(len(grid)) for x in range(len(grid[0])) if grid[y][x] != 0]
            xs = [x for y in range(len(grid)) for x in range(len(grid[0])) if grid[y][x] != 0]
            ax = (max(xs) + 1) - 15
            ay = (min(ys) + max(ys) + 1) // 2
        else:
            ax, ay = ox, oy
        fr = extract_dual_layer_tails_grid(grid, tails_pal12, anchor_x=ax, anchor_y=ay)
        fr["name"] = name
        n_cells = len(fr["cells"])
        if n_cells > max_cells:
            max_cells = n_cells
        if fr["max_scanline"] > max_sl:
            max_sl = fr["max_scanline"]
        assert n_cells <= TAILS_MAX_CELLS_BUDGET, (
            f"Tails frame '{name}' has {n_cells} cells > {TAILS_MAX_CELLS_BUDGET} VRAM budget!"
        )
        assert fr["max_scanline"] <= TAILS_MAX_PER_SCANLINE, (
            f"Tails frame '{name}' has {fr['max_scanline']} sprites/scanline > {TAILS_MAX_PER_SCANLINE}!"
        )
        frames.append(fr)

    with zipfile.ZipFile(SA2_ZIP, "r") as zf:
        life_icon_words = extract_tails_life_icon_5tiles(zf)

    pal_a = frames[0]["pal_a"]
    pal_b = frames[0]["pal_b"]

    frame_start: List[int] = []
    frame_count: List[int] = []
    cell_dx: List[int] = []
    cell_dy: List[int] = []
    cell_pal: List[int] = []
    tile_words: List[int] = []
    for fr in frames:
        frame_start.append(len(cell_dx))
        frame_count.append(len(fr["cells"]))
        for cell in fr["cells"]:
            cell_dx.append(cell["dx"])
            cell_dy.append(cell["dy"])
            cell_pal.append(cell["pal"])
            tile_words.extend(cell["words"])

    # Render 3x visual verification sheet (all 105 frames + 16x16 dual-palette life icon)
    PREV_DIR.mkdir(parents=True, exist_ok=True)
    cols = 10
    cw, ch = 64, 56
    rows = (len(frames) + 1 + cols - 1) // cols
    prev = Image.new("RGB", (cols * cw, rows * ch), (24, 36, 56))
    ppx = prev.load()
    for fi, fr in enumerate(frames):
        cx = (fi % cols) * cw + cw // 2
        cy = (fi // cols) * ch + ch // 2 + 4
        for cell in fr["cells"]:
            cp = pal_a if cell["pal"] == 0 else pal_b
            bx = cx + cell["dx"]
            by = cy + cell["dy"]
            for ly in range(8):
                for lx in range(8):
                    ci = (cell["words"][ly] >> (14 - lx * 2)) & 3
                    if ci and 0 <= bx + lx < prev.width and 0 <= by + ly < prev.height:
                        ppx[bx + lx, by + ly] = ex.k2ge_to_rgb8(cp[ci])
    # Draw 5-tile dual-palette Tails life icon in the last cell
    li_idx = len(frames)
    lx0 = (li_idx % cols) * cw + (cw - 16) // 2
    ly0 = (li_idx // cols) * ch + (ch - 16) // 2
    for ti, (ox, oy, cp) in enumerate((
        (0, 0, pal_a), (8, 0, pal_a), (0, 8, pal_a), (8, 8, pal_a), (6, 8, pal_b)
    )):
        tw = life_icon_words[ti * 8 : (ti + 1) * 8]
        for ly in range(8):
            for lx in range(8):
                ci = (tw[ly] >> (14 - lx * 2)) & 3
                if ci:
                    ppx[lx0 + ox + lx, ly0 + oy + ly] = ex.k2ge_to_rgb8(cp[ci])
    prev.resize((prev.width * 3, prev.height * 3), Image.NEAREST).save(PREV_DIR / "tails_sprites_3x.png")

    GEN_DIR.mkdir(parents=True, exist_ok=True)
    h_path = GEN_DIR / "tails_gfx.h"
    c_path = GEN_DIR / "tails_gfx.c"

    h_text = f"""#ifndef TAILS_GFX_H
#define TAILS_GFX_H

#include "../../src/core/sn_types.h"

#define TAILS_FRAME_COUNT   {len(frames)}u
#define TAILS_MAX_CELLS     {max_cells}u
#define TAILS_TOTAL_CELLS   {len(cell_dx)}u
#define TAILS_TOTAL_WORDS   {len(tile_words)}u

extern const sn_u16 g_tails_pal_a[4];
extern const sn_u16 g_tails_pal_b[4];
extern const sn_u16 g_tails_life_icon_tiles[40];
extern const sn_u16 g_tails_frame_start[{len(frame_start)}];
extern const sn_u8  g_tails_frame_count[{len(frame_count)}];
extern const sn_s8  g_tails_cell_dx[{len(cell_dx)}];
extern const sn_s8  g_tails_cell_dy[{len(cell_dy)}];
extern const sn_u8  g_tails_cell_pal[{len(cell_pal)}];
extern const sn_u16 g_tails_tiles[{len(tile_words)}];

#endif /* TAILS_GFX_H */
"""
    h_path.write_text(h_text, encoding="utf-8", newline="\n")

    def fmt_s8_list(name: str, vals: Sequence[int], per_line: int = 16) -> str:
        lines = [f"const sn_s8 {name}[{len(vals)}] = {{"]
        for i in range(0, len(vals), per_line):
            chunk = vals[i : i + per_line]
            row = ", ".join(f"{v:4d}" for v in chunk)
            comma = "," if i + per_line < len(vals) else ""
            lines.append(f"    {row}{comma}")
        lines.append("};")
        return "\n".join(lines)

    c_parts = [
        '#include "tails_gfx.h"',
        CHIP1_PRAGMA_BEGIN,
        ex.format_c_array_u16("g_tails_pal_a", list(pal_a), 4),
        ex.format_c_array_u16("g_tails_pal_b", list(pal_b), 4),
        ex.format_c_array_u16("g_tails_life_icon_tiles", life_icon_words, 8),
        ex.format_c_array_u16("g_tails_frame_start", frame_start, 16),
        ex.format_c_array_u8("g_tails_frame_count", frame_count, 16),
        fmt_s8_list("g_tails_cell_dx", cell_dx, 16),
        fmt_s8_list("g_tails_cell_dy", cell_dy, 16),
        ex.format_c_array_u8("g_tails_cell_pal", cell_pal, 16),
        ex.format_c_array_u16("g_tails_tiles", tile_words, 8),
        CHIP1_PRAGMA_END,
    ]
    c_path.write_text("\n\n".join(c_parts) + "\n", encoding="utf-8", newline="\n")

    total_b = (
        8 + 8 + 80 + len(frame_start) * 2 + len(frame_count)
        + len(cell_dx) * 3 + len(tile_words) * 2
    )
    sources = [
        (retail_root / "system/apps/sonicn/sonicn.app", sha_app),
        (retail_root / "system/apps/sonicn/action_char4.bin", sha_chr4),
        (SA2_ZIP, zip_sha),
    ]
    notes = [
        f"chip1:f_const2 frames={len(frames)} max_cells={max_cells}/{TAILS_MAX_CELLS_BUDGET} max_scanline={max_sl}/{TAILS_MAX_PER_SCANLINE} total={total_b} B",
        f"pal_a=({','.join(f'0x{c:04X}' for c in pal_a)}) pal_b=({','.join(f'0x{c:04X}' for c in pal_b)})",
    ]
    provenance.stamp(h_path, sources, generator="tools/extract_tails_assets.py", notes=notes)
    provenance.stamp(c_path, sources, generator="tools/extract_tails_assets.py", notes=notes)
    print(
        f"[tails] {len(frames)} dual-layer frames (peak {max_cells}/{TAILS_MAX_CELLS_BUDGET} cells, "
        f"max {max_sl}/{TAILS_MAX_PER_SCANLINE}/scanline, {len(cell_dx)} total cells) "
        f"+ 5-tile life icon -> {total_b} B [chip1:f_const2]"
    )
    try:
        import sprite_studio
        sprite_studio.apply_saved_overrides(("tails_gfx",))
    except Exception as exc:
        print(f"[tails] Warning: sprite_studio override pass skipped: {exc}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
